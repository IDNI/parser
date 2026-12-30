#!/bin/bash
# Hermetic self-check for --keep-going of ./dev preset and ./dev build.
# A fake cmake on PATH writes a cache with the wanted generator and records
# the build line, so nothing configures or builds.

set -u
unset TAU_BUILD_KEEP_GOING

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"

fail() {
	echo "dev-keep-going self-check: $*" >&2
	exit 1
}

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/tau-dev-keep-going.XXXXXX")" || exit 1
SCRATCH="$(cd "$SCRATCH" && pwd -P)"
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT

REAL_CMAKE="$(command -v cmake)" || fail "no cmake on PATH"
export REAL_CMAKE
export FAKE_BUILD_LOG="$SCRATCH/build.log"
export FAKE_ROOT="$SCRATCH/root"

mkdir -p "$SCRATCH/bin" "$FAKE_ROOT"
cat > "$SCRATCH/bin/cmake" <<'EOS'
#!/bin/bash
[ "${1-}" = "-P" ] && exec "$REAL_CMAKE" "$@"
if [ "${1-}" = "--build" ]; then
	echo "$*" >> "$FAKE_BUILD_LOG"
	exit "${FAKE_BUILD_RC:-0}"
fi
# The configure of ./dev build runs in the build folder.
dir="$FAKE_ROOT/build/release"
[ "${1-}" = ".." ] && dir="$PWD"
mkdir -p "$dir"
rm -f "$dir/CMakeCache.txt"
[ -z "$FAKE_GENERATOR" ] \
	|| printf 'CMAKE_GENERATOR:INTERNAL=%s%b' "$FAKE_GENERATOR" "$FAKE_EOL" \
		> "$dir/CMakeCache.txt"
EOS
cat > "$SCRATCH/bin/git" <<'EOS'
#!/bin/bash
[ "$1 $2" = "submodule status" ] && exit 0
echo "fake git: unexpected call: $*" >&2
exit 1
EOS
# The interpreter only has to pass the probe of dep_python.
for tool in python3 ninja make ctest; do
	printf '#!/bin/sh\nexit 0\n' > "$SCRATCH/bin/$tool"
done
chmod +x "$SCRATCH"/bin/*

export PATH="$SCRATCH/bin:$PATH"
export TAU_BUILD_JOBS=3
export TAU_PYTHON="$SCRATCH/bin/python3"
export FAKE_GENERATOR="" FAKE_EOL='\n'

# Run entry $1 of devrc with the other arguments in the fake root.
run_entry() {
	: > "$FAKE_BUILD_LOG"
	(cd "$FAKE_ROOT" && DEV_ROOT="$FAKE_ROOT" bash -c \
		'source "$0/scripts/devrc"; "$@"' "$PARSER_ROOT" "$@") \
		> "$SCRATCH/out" 2> "$SCRATCH/err"
}

assert_log() {
	local label="$1" want="$2"
	[ "$(cat "$FAKE_BUILD_LOG")" = "$want" ] \
		|| fail "${label}: want '${want}', got '$(cat "$FAKE_BUILD_LOG")'"
}

# Check the build line of both entries: $2 comes after the job count.
assert_builds() {
	local label="$1" want="$2"
	shift 2
	run_entry preset_entry release --target one,two "$@" \
		|| fail "${label}, preset: exit $?: $(cat "$SCRATCH/err")"
	assert_log "${label}, preset" \
		"--build --preset release --target one two -- -j 3${want}"
	assert_note "${label}, preset"
	run_entry build_entry Release --target one,two "$@" \
		|| fail "${label}, build: exit $?: $(cat "$SCRATCH/err")"
	assert_log "${label}, build" "--build . --target one two -- -j 3${want}"
	assert_note "${label}, build"
}

# NOTE is the text that the run prints, or empty for no text.
NOTE=""
assert_note() {
	local count want=0
	[ -z "$NOTE" ] || want=1
	count="$(grep -c 'has no effect' "$SCRATCH/out")"
	[ "$count" = "$want" ] || fail "$1: ${count} notes, want ${want}"
	[ -z "$NOTE" ] || grep -qF -- "$NOTE" "$SCRATCH/out" \
		|| fail "$1: no '${NOTE}' in: $(cat "$SCRATCH/out")"
}

FAKE_GENERATOR="Ninja"
assert_builds "Ninja" " -k 0" --keep-going
assert_builds "Ninja, no flag" ""
TAU_BUILD_KEEP_GOING=1 assert_builds "Ninja, environment" " -k 0"
TAU_BUILD_KEEP_GOING=0 assert_builds "Ninja, environment 0" ""
TAU_BUILD_KEEP_GOING=0 assert_builds "Ninja, flag over environment 0" " -k 0" \
	--keep-going
# CMake on Windows ends the cache lines with CR LF.
FAKE_EOL='\r\n' assert_builds "Ninja, CR LF" " -k 0" --keep-going

FAKE_GENERATOR="Unix Makefiles"
assert_builds "Make" " -k" --keep-going
assert_builds "Make, no flag" ""

FAKE_GENERATOR="Visual Studio 17 2022"
assert_builds "another generator, no flag" ""
NOTE="Visual Studio 17 2022"
assert_builds "another generator" "" --keep-going
FAKE_GENERATOR=""
NOTE="names no generator"
assert_builds "no cache" "" --keep-going
NOTE=""

# The verbose argument of a legacy build stays after the keep-going argument.
FAKE_GENERATOR="Ninja"
run_entry build_entry Release -v --keep-going || fail "verbose: exit $?"
assert_log "verbose" "--build . -- -j 3 -k 0 -v"

# A test run also builds tgf.js, in a folder with a generator of its own.
mkdir -p "$FAKE_ROOT/build/release-wasm"
printf '%s\n' "CMAKE_PROJECT_NAME:STATIC=tauparser" \
	"CMAKE_GENERATOR:INTERNAL=Unix Makefiles" \
	> "$FAKE_ROOT/build/release-wasm/CMakeCache.txt"
run_entry preset_entry release-tests run --keep-going \
	|| fail "tgf.js: exit $?: $(cat "$SCRATCH/err")"
assert_log "tgf.js" "--build --preset release-tests -- -j 3 -k 0
--build build/release-wasm --target tgf_node -- -j 3 -k"

# A failed build stays a failure.
export FAKE_BUILD_RC=7
for entry in preset_entry build_entry; do
	type=Release
	[ "$entry" = preset_entry ] && type=release
	run_entry "$entry" "$type" --keep-going
	rc=$?
	[ "$rc" -eq 7 ] || fail "${entry}, failed build: exit ${rc}, want 7"
done

echo "dev-keep-going self-check: ok"
