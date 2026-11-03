#!/bin/bash
# Hermetic self-check for ./dev specialize --help and grammar path checks.
# A fake cmake on PATH records configure calls; invalid input must not reach it.

set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
SPECIALIZE_SCRIPT="${1:-$PARSER_ROOT/scripts/specialize.sh}"
[ -f "$SPECIALIZE_SCRIPT" ] || {
	echo "specialize-help self-check: missing ${SPECIALIZE_SCRIPT}" >&2
	exit 1
}

fail() {
	echo "specialize-help self-check: $*" >&2
	exit 1
}

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/tau-specialize-help.XXXXXX")" \
	|| exit 1
SCRATCH="$(realpath -- "$SCRATCH")" || exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT

REAL_CMAKE="$(command -v cmake)" || fail "no cmake on PATH"
export REAL_CMAKE
FAKE_CMAKE_LOG="$SCRATCH/cmake.log"
export FAKE_CMAKE_LOG

mkdir -p "$SCRATCH/bin"
cat > "$SCRATCH/bin/cmake" <<'EOF'
#!/bin/bash
[ "${1-}" = "-P" ] && exec "$REAL_CMAKE" "$@"
for arg in "$@"; do printf '%s\n' "$arg"; done >> "$FAKE_CMAKE_LOG"
echo "---" >> "$FAKE_CMAKE_LOG"
exit 0
EOF
cat > "$SCRATCH/bin/git" <<'EOF'
#!/bin/bash
[ "$1 $2" = "submodule status" ] && exit 0
echo "fake git: unexpected call: $*" >&2
exit 1
EOF
chmod +x "$SCRATCH/bin/cmake" "$SCRATCH/bin/git"

export PATH="$SCRATCH/bin:$PATH"
export TAU_BUILD_JOBS=1

clear_cmake_log() { : > "$FAKE_CMAKE_LOG"; }

run_specialize() {
	(cd "$SCRATCH" && bash "$SPECIALIZE_SCRIPT" "$@") \
		> "$SCRATCH/out" 2> "$SCRATCH/err"
	return $?
}

assert_rc() {
	local want="$1" got="$2" label="$3"
	[ "$got" -eq "$want" ] \
		|| fail "${label}: exit ${got}, expected ${want}"
}

assert_contains() {
	local file="$1" needle="$2" label="$3"
	grep -qF -- "$needle" "$file" \
		|| fail "${label}: missing expected text in ${file}"
}

assert_cmake_ran() {
	local label="$1"
	[ -s "$FAKE_CMAKE_LOG" ] \
		|| fail "${label}: cmake log empty"
	grep -qF -- "-DTAU_PARSER_SPECIALIZE=" "$FAKE_CMAKE_LOG" \
		|| fail "${label}: configure missing TAU_PARSER_SPECIALIZE"
}

assert_cmake_silent() {
	local label="$1"
	[ ! -s "$FAKE_CMAKE_LOG" ] \
		|| fail "${label}: cmake ran unexpectedly"
}

# No argument: usage on stderr, no cmake.
clear_cmake_log
run_specialize
assert_rc 1 $? "no argument"
assert_contains "$SCRATCH/err" \
	"usage: ./dev specialize <file>.tgf" "no argument"
assert_cmake_silent "no argument"

# --help and -h: extended help, exit 0, no cmake.
for flag in --help -h; do
	clear_cmake_log
	run_specialize "$flag"
	assert_rc 0 $? "$flag"
	assert_contains "$SCRATCH/out" \
		"usage: ./dev specialize <file>.tgf" "$flag"
	assert_contains "$SCRATCH/out" "CMake configure" "$flag"
	assert_cmake_silent "$flag"
done

# Missing .tgf path: error names the path, no cmake.
missing="$SCRATCH/does-not-exist.tgf"
clear_cmake_log
run_specialize "$missing"
assert_rc 1 $? "missing file"
assert_contains "$SCRATCH/err" "specialize: not a file: ${missing}" \
	"missing file"
assert_cmake_silent "missing file"

# Existing file with another extension.
echo x > "$SCRATCH/wrong.txt"
clear_cmake_log
run_specialize "$SCRATCH/wrong.txt"
assert_rc 1 $? "wrong extension"
assert_contains "$SCRATCH/err" \
	"specialize: not a .tgf file: ${SCRATCH}/wrong.txt" "wrong extension"
assert_cmake_silent "wrong extension"

# A directory is not a grammar file.
mkdir -p "$SCRATCH/not-a-file.tgf"
clear_cmake_log
run_specialize "$SCRATCH/not-a-file.tgf"
assert_rc 1 $? "directory"
assert_contains "$SCRATCH/err" \
	"specialize: not a file: ${SCRATCH}/not-a-file.tgf" "directory"
assert_cmake_silent "directory"

# A .tgf path with spaces reaches configure.
mkdir -p "$SCRATCH/path with spaces"
: > "$SCRATCH/path with spaces/g.tgf"
clear_cmake_log
expected="$(cd "$SCRATCH" && realpath -- "path with spaces/g.tgf")" \
	|| fail "path with spaces: cannot resolve expected path"
run_specialize "path with spaces/g.tgf"
assert_rc 0 $? "path with spaces"
assert_cmake_ran "path with spaces"
grep -qFx -- "-DTAU_PARSER_SPECIALIZE=${expected}" \
	"$FAKE_CMAKE_LOG" \
	|| {
		printf 'SCRATCH=%s\nexpected=%s\n' "$SCRATCH" "$expected" >&2
		cat "$FAKE_CMAKE_LOG" >&2
		fail "path with spaces: wrong TAU_PARSER_SPECIALIZE in log"
	}

# A grammar file named -x.tgf reaches configure (realpath --, not -e).
echo grammar > "$SCRATCH/-x.tgf"
clear_cmake_log
expected="$(cd "$SCRATCH" && realpath -- "-x.tgf")" \
	|| fail "dash-x.tgf: cannot resolve expected path"
run_specialize "-x.tgf"
assert_rc 0 $? "dash-x.tgf"
assert_cmake_ran "dash-x.tgf"
grep -qFx -- "-DTAU_PARSER_SPECIALIZE=${expected}" "$FAKE_CMAKE_LOG" \
	|| {
		printf 'SCRATCH=%s\nexpected=%s\n' "$SCRATCH" "$expected" >&2
		cat "$FAKE_CMAKE_LOG" >&2
		fail "dash-x.tgf: wrong TAU_PARSER_SPECIALIZE in log"
	}

echo "specialize-help self-check: ok"
