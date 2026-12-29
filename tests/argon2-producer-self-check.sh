#!/bin/bash
# Hermetic self-check for the option guards, the known answer check and the
# /EXPORT refusal of the Argon2 producer. A fake cmake, ninja and compiler drive
# the real target scripts. Each source is local, so no run downloads anything.

set -u
unset TAU_STORE_REMOTE

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
# shellcheck source=/dev/null
source "$PARSER_ROOT/scripts/dep-build"

fail() {
	echo "argon2-producer self-check: $*" >&2
	exit 1
}

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/argon2-producer.XXXXXX")" || exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT
export TAU_SHARED_PREFIX="$SCRATCH/shared"
export TMPDIR="$SCRATCH/tmp"
mkdir -p "$TMPDIR"

# The store path and the job count come from a cmake -P script.
REAL_CMAKE="$(command -v cmake)" || fail "no cmake"
FAKE_BIN="$SCRATCH/bin"
mkdir -p "$FAKE_BIN"
# With TAU_FAKE_GENKAT_EXIT, the configure passes and the build writes a
# genkat with that exit code, so the run reaches the known answer check.
# genkat ends its line with CRLF, as on Windows. The library of the build
# holds an /EXPORT directive.
cat > "$FAKE_BIN/cmake" <<EOF
#!/bin/sh
[ "\$1" = "-P" ] && exec "$REAL_CMAKE" "\$@"
[ "\$1" = "--version" ] && { echo "cmake version 3.28.0"; exit 0; }
if [ -n "\${TAU_FAKE_GENKAT_EXIT:-}" ]; then
	[ "\$1" = "--build" ] || exit 0
	mkdir -p "\$2"
	cat > "\$2/genkat" <<'GENKAT'
#!/bin/sh
printf 'Hash function: Argon2id\r\n'
exit "\$TAU_FAKE_GENKAT_EXIT"
GENKAT
	chmod +x "\$2/genkat"
	for lib in libargon2.a argon2.lib; do
		printf ' /EXPORT:argon2_ctx' > "\$2/\$lib"
	done
	exit 0
fi
echo "fake cmake: no build" >&2
exit 1
EOF
cat > "$FAKE_BIN/ninja" <<'EOF'
#!/bin/sh
echo "1.11.1"
EOF
cat > "$FAKE_BIN/cc" <<'EOF'
#!/bin/sh
case "$1" in
	--version) echo "gcc (fake) 13.2.0" ;;
	-dumpmachine) echo "x86_64-pc-linux-gnu" ;;
esac
exit 0
EOF
chmod +x "$FAKE_BIN/cmake" "$FAKE_BIN/ninja" "$FAKE_BIN/cc"
cp "$FAKE_BIN/cc" "$FAKE_BIN/clang-cl"
export PATH="$FAKE_BIN:$PATH"
unset CMAKE

# The producer reads the pinned commit from this folder, which has none. So a
# run that passes each guard stops at the fetch.
NO_SOURCE="$SCRATCH/no-source"
mkdir -p "$NO_SOURCE"
FETCH_STOP="has no commit"

# run_producer <target> [options...]: run the target script, keep its stderr
# in $SCRATCH/err and its exit code in $rc.
run_producer() {
	local target="$1"
	shift
	bash "$PARSER_ROOT/scripts/dep/${target}/argon2.sh" \
		"-DTAU_DEP_TARGET=${target}" "-DARGON2_SOURCE=${NO_SOURCE}" "$@" \
		> "$SCRATCH/out" 2> "$SCRATCH/err"
	rc=$?
}

# expect_guard <case> <text>: the run stopped with exit code 2 and <text>.
expect_guard() {
	[ "$rc" -eq 2 ] || fail "$1: exit code ${rc}, expected 2: $(cat "$SCRATCH/err")"
	grep -qxF "$2" "$SCRATCH/err" || fail "$1: no guard text: $(cat "$SCRATCH/err")"
}

# expect_past_guards <case>: the run passed each guard and stopped at the fetch.
expect_past_guards() {
	[ "$rc" -ne 0 ] || fail "$1: the run passed with no source"
	grep -qF "$FETCH_STOP" "$SCRATCH/err" \
		|| fail "$1: the run did not reach the fetch: $(cat "$SCRATCH/err")"
}

# A native target of this host: Git Bash on Windows reports a MinGW host, but
# only Linux builds that target.
HOST_TARGET=""
for target in linux-x86_64 linux-arm64 darwin-arm64 darwin-x86_64 \
		windows-x86_64-msvc windows-arm64-msvc; do
	if [ "$(dep_target_host "$target")" = "$(dep_host_os)" ] \
			&& [ "$(dep_target_arch "$target")" = "$(dep_host_arch)" ] \
			&& ! dep_target_needs_toolchain "$target"; then
		HOST_TARGET="$target"
		break
	fi
done
[ -n "$HOST_TARGET" ] || fail "this host has no native target"

run_producer "$HOST_TARGET" "-DTAU_DEP_CC=$FAKE_BIN/cc"
expect_past_guards "all options"

run_producer "$HOST_TARGET"
expect_guard "no TAU_DEP_CC" "dep-argon2: no compiler. Pass -DTAU_DEP_CC"

run_producer "$HOST_TARGET" "-DTAU_DEP_CC=$FAKE_BIN/cc" -DTAU_DEP_MODE=build
expect_guard "a bad TAU_DEP_MODE" \
	"dep-argon2: -DTAU_DEP_MODE must be producer, consumer or id, got 'build'"

# A local source with a commit passes the fetch. kats/argon2id holds the
# answer of genkat, and kats/argon2id_v16 is missing.
GENKAT_SOURCE="$SCRATCH/genkat-source"
mkdir -p "$GENKAT_SOURCE/kats"
printf 'Hash function: Argon2id\n' > "$GENKAT_SOURCE/kats/argon2id"
git -C "$GENKAT_SOURCE" init -q \
	&& git -C "$GENKAT_SOURCE" add kats \
	&& git -C "$GENKAT_SOURCE" -c user.name=check -c user.email=check@invalid \
		commit -q -m kats \
	|| fail "cannot make the genkat source"
GENKAT_COMMIT="$(git -C "$GENKAT_SOURCE" rev-parse HEAD)"
TAU_FAKE_GENKAT_EXIT=3 run_producer "$HOST_TARGET" "-DTAU_DEP_CC=$FAKE_BIN/cc" \
	"-DARGON2_SOURCE=$GENKAT_SOURCE" "-DARGON2_COMMIT=$GENKAT_COMMIT"
[ "$rc" -ne 0 ] || fail "a failed genkat: the run passed"
grep -qxF "dep-argon2: genkat id 19 failed" "$SCRATCH/err" \
	|| fail "a failed genkat: no genkat error: $(cat "$SCRATCH/err")"

TAU_FAKE_GENKAT_EXIT=0 run_producer "$HOST_TARGET" "-DTAU_DEP_CC=$FAKE_BIN/cc" \
	"-DARGON2_SOURCE=$GENKAT_SOURCE" "-DARGON2_COMMIT=$GENKAT_COMMIT"
[ "$rc" -ne 0 ] || fail "a missing known answer: the run passed"
grep -qF "dep-argon2: kats/argon2id OK" "$SCRATCH/err" \
	|| fail "a CRLF answer: no match of kats/argon2id: $(cat "$SCRATCH/err")"
grep -qxF "dep-argon2: genkat id 16 differs from kats/argon2id_v16" "$SCRATCH/err" \
	|| fail "a missing known answer: no difference error: $(cat "$SCRATCH/err")"

# With a compiler that takes MSVC options, the producer refuses a library with
# an /EXPORT directive.
cp "$GENKAT_SOURCE/kats/argon2id" "$GENKAT_SOURCE/kats/argon2id_v16"
git -C "$GENKAT_SOURCE" add kats \
	&& git -C "$GENKAT_SOURCE" -c user.name=check -c user.email=check@invalid \
		commit -q -m kats_v16 \
	|| fail "cannot add the second known answer"
GENKAT_COMMIT="$(git -C "$GENKAT_SOURCE" rev-parse HEAD)"
TAU_FAKE_GENKAT_EXIT=0 run_producer "$HOST_TARGET" "-DTAU_DEP_CC=$FAKE_BIN/clang-cl" \
	"-DARGON2_SOURCE=$GENKAT_SOURCE" "-DARGON2_COMMIT=$GENKAT_COMMIT"
[ "$rc" -ne 0 ] || fail "an /EXPORT directive: the run passed"
grep -qE '^dep-argon2: (libargon2\.a|argon2\.lib) holds an /EXPORT directive$' "$SCRATCH/err" \
	|| fail "an /EXPORT directive: no error: $(cat "$SCRATCH/err")"

# Each target with a toolchain file needs a Linux host.
if [ "$(dep_host_os)" = "linux" ]; then
	for target in wasm32-emscripten windows-x86_64-mingw; do
		run_producer "$target" "-DTAU_DEP_CC=$FAKE_BIN/cc"
		expect_guard "${target} with no toolchain file" \
			"dep-argon2: ${target} needs -DTAU_DEP_TOOLCHAIN"
		printf '# toolchain\n' > "$SCRATCH/toolchain.cmake"
		run_producer "$target" "-DTAU_DEP_CC=$FAKE_BIN/cc" \
			"-DTAU_DEP_TOOLCHAIN=$SCRATCH/toolchain.cmake"
		expect_past_guards "${target} with a toolchain file"
	done
else
	echo "argon2-producer self-check: no toolchain target on this host"
fi

echo "argon2-producer self-check: OK"
