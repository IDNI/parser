#!/bin/bash
# Store identity of the dep recipes. Each recipe runs in consumer mode on an
# empty scratch store with fake tools. Its miss names the store id, so nothing
# builds and the real ~/.tau stays untouched.

set -u
unset TAU_STORE_REMOTE

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
DEV_ROOT="$PARSER_ROOT"
# shellcheck source=/dev/null
source "$PARSER_ROOT/scripts/devrc"

fail() {
	echo "store-identity self-check: $*" >&2
	exit 1
}

REAL_CMAKE="$(command -v cmake)" || fail "cmake not found"

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/store-identity.XXXXXX")" || exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT
export TAU_SHARED_PREFIX="$SCRATCH/shared"
export TMPDIR="$SCRATCH/tmp"
mkdir -p "$TMPDIR" "$SCRATCH/bin" || fail "cannot make the scratch folders"

# Each fake tool prints the version that the environment of the run names.
printf '%s\n' '#!/bin/bash' \
	'case "${1:-}" in' \
	'	--version) echo "g++ (GCC) ${FAKE_CC_VERSION}" ;;' \
	'	-dumpmachine) echo "x86_64-pc-linux-gnu" ;;' \
	'	*) exit 1 ;;' \
	'esac' > "$SCRATCH/bin/fake-cc"
printf '%s\n' '#!/bin/bash' \
	'if [ "${1:-}" = --version ]; then' \
	'	echo "cmake version ${FAKE_CMAKE_VERSION}"' \
	'	exit 0' \
	'fi' \
	"exec \"${REAL_CMAKE}\" \"\$@\"" > "$SCRATCH/bin/fake-cmake"
printf '%s\n' '#!/bin/bash' 'echo "${FAKE_NINJA_VERSION}"' > "$SCRATCH/bin/ninja"
chmod +x "$SCRATCH/bin/fake-cc" "$SCRATCH/bin/fake-cmake" "$SCRATCH/bin/ninja" \
	|| fail "cannot make the fake tools executable"

TARGET="$(dep_host_target)" || fail "no host target"

# store_id <dep> <cc version> <cmake version> <ninja version> [-D...]
store_id() {
	local dep="$1" script err id
	script="$PARSER_ROOT/scripts/dep/${TARGET}/${dep}.sh"
	[ -f "$script" ] || fail "no recipe ${script}"
	err="$SCRATCH/${dep}.err"
	if FAKE_CC_VERSION="$2" FAKE_CMAKE_VERSION="$3" FAKE_NINJA_VERSION="$4" \
			PATH="$SCRATCH/bin:$PATH" CMAKE="$SCRATCH/bin/fake-cmake" \
			bash "$script" -DTAU_DEP_MODE=consumer \
			-DTAU_DEP_CC="$SCRATCH/bin/fake-cc" -DTAU_DEP_CXX="$SCRATCH/bin/fake-cc" \
			"${@:5}" > /dev/null 2> "$err"; then
		fail "${dep} found an entry in the empty scratch store"
	fi
	id="$(sed -n 's/^dep_ensure: [a-z_]* \([0-9a-f]*\) is not in the LOCAL store.*/\1/p' \
		"$err" | sed -n '1p')"
	[ -n "$id" ] || { cat "$err" >&2; fail "${dep} printed no store id"; }
	printf '%s' "$id"
}

same() {
	[ "$2" = "$3" ] || fail "$1: expected one id, got $2 and $3"
}

differ() {
	[ "$2" != "$3" ] || fail "$1: expected two ids, got $2 twice"
}

# 1. A header-only package keeps one id over compiler, cmake and ninja versions.
for dep in unordered-dense boost-headers; do
	a="$(store_id "$dep" 13.1.0 3.31.0 1.12.1)" || exit 1
	b="$(store_id "$dep" 14.2.0 4.1.0 1.13.0)" || exit 1
	same "${dep} with two tool versions" "$a" "$b"
done

# 2. A header-only package changes its id with its source version.
a="$(store_id unordered-dense 13.1.0 3.31.0 1.12.1)" || exit 1
b="$(store_id unordered-dense 13.1.0 3.31.0 1.12.1 \
	-DUNORDERED_DENSE_COMMIT=0123456789abcdef0123456789abcdef01234567)" || exit 1
differ "unordered-dense with two commits" "$a" "$b"
a="$(store_id boost-headers 13.1.0 3.31.0 1.12.1)" || exit 1
b="$(store_id boost-headers 13.1.0 3.31.0 1.12.1 \
	-DBOOST_SHA256=0000000000000000000000000000000000000000000000000000000000000000)" \
	|| exit 1
differ "boost-headers with two archive digests" "$a" "$b"

# 3. A compiled package changes its id with each tool version.
for dep in ftxui boringssl; do
	base="$(store_id "$dep" 13.1.0 3.31.0 1.12.1)" || exit 1
	cc="$(store_id "$dep" 14.2.0 3.31.0 1.12.1)" || exit 1
	differ "${dep} with two compiler versions" "$base" "$cc"
	cm="$(store_id "$dep" 13.1.0 4.1.0 1.12.1)" || exit 1
	differ "${dep} with two cmake versions" "$base" "$cm"
	nj="$(store_id "$dep" 13.1.0 3.31.0 1.13.0)" || exit 1
	differ "${dep} with two ninja versions" "$base" "$nj"
done

echo "store-identity self-check: ok"
