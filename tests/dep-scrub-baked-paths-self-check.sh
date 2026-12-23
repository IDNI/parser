#!/bin/bash
# Hermetic self-check for dep_scrub_baked_paths in scripts/dep-build.
set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
FIXTURES="$HERE/fixtures/dep-scrub-baked-paths"

fail() {
	echo "dep-scrub-baked-paths self-check: $*" >&2
	exit 1
}

# shellcheck source=/dev/null
source "${PARSER_ROOT}/scripts/dep-build"
# shellcheck source=/dev/null
source "${PARSER_ROOT}/scripts/devrc"

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/dep-scrub.XXXXXX")" || exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT
export TAU_SHARED_PREFIX="$SCRATCH/shared"
mkdir -p "$TAU_SHARED_PREFIX/store"

assert_bytes() {
	local got="$1" want="$2" label="$3"
	if ! cmp -s "$got" "$want"; then
		echo "dep-scrub-baked-paths self-check: ${label} mismatch" >&2
		diff -u "$want" "$got" >&2 || true
		fail "${label}"
	fi
}

helper_build_hash_for() {
	DEP_RECIPE="$1"
	DEP_RECIPE_COMMON="$2"
	dep_common_fields | sed -n 's/^helper_build_hash=//p'
}

DEP_BUILD_ORIG="$PARSER_ROOT/scripts/dep-build"
DEP_BUILD_COPY="$SCRATCH/dep-build"
cp "$DEP_BUILD_ORIG" "$DEP_BUILD_COPY" || fail "cannot copy dep-build"
export TAU_DEP_BUILD_HELPER="$DEP_BUILD_COPY"
# shellcheck source=/dev/null
source "$DEP_BUILD_COPY"
__devrc_dir="$PARSER_ROOT/scripts"

ftxui_recipe="$PARSER_ROOT/scripts/dep/linux-x86_64/ftxui.sh"
ftxui_common="$PARSER_ROOT/scripts/dep/common/ftxui.sh"
parser_recipe="$PARSER_ROOT/scripts/dep/linux-x86_64/parser-sdk.sh"
parser_common="$PARSER_ROOT/scripts/dep/common/parser-sdk.sh"
boost_recipe="$PARSER_ROOT/scripts/dep/linux-x86_64/boost-headers.sh"
boost_common="$PARSER_ROOT/scripts/dep/common/boost-headers.sh"
boringssl_msvc_recipe="$PARSER_ROOT/scripts/dep/windows-x86_64-msvc/boringssl.sh"
boringssl_common="$PARSER_ROOT/scripts/dep/common/boringssl.sh"
argon2_msvc_recipe="$PARSER_ROOT/scripts/dep/windows-x86_64-msvc/argon2.sh"
argon2_common="$PARSER_ROOT/scripts/dep/common/argon2.sh"

hash_ftxui_before="$(helper_build_hash_for "$ftxui_recipe" "$ftxui_common")"
hash_parser_before="$(helper_build_hash_for "$parser_recipe" "$parser_common")"
hash_boost_before="$(helper_build_hash_for "$boost_recipe" "$boost_common")"
hash_boringssl_before="$(helper_build_hash_for "$boringssl_msvc_recipe" \
	"$boringssl_common")"
hash_argon2_before="$(helper_build_hash_for "$argon2_msvc_recipe" "$argon2_common")"

sed 's/b"@" \* len(old)/b"#" * len(old)/' "$DEP_BUILD_ORIG" > "$DEP_BUILD_COPY" \
	|| fail "cannot tamper dep_scrub_baked_paths"

# shellcheck source=/dev/null
source "$DEP_BUILD_COPY"
__devrc_dir="$PARSER_ROOT/scripts"

hash_ftxui_after="$(helper_build_hash_for "$ftxui_recipe" "$ftxui_common")"
hash_parser_after="$(helper_build_hash_for "$parser_recipe" "$parser_common")"
hash_boost_after="$(helper_build_hash_for "$boost_recipe" "$boost_common")"
hash_boringssl_after="$(helper_build_hash_for "$boringssl_msvc_recipe" \
	"$boringssl_common")"
hash_argon2_after="$(helper_build_hash_for "$argon2_msvc_recipe" "$argon2_common")"

[ "$hash_ftxui_before" != "$hash_ftxui_after" ] \
	|| fail "ftxui helper_build_hash did not move"
[ "$hash_parser_before" != "$hash_parser_after" ] \
	|| fail "parser-sdk helper_build_hash did not move"
[ "$hash_boost_before" != "$hash_boost_after" ] \
	|| fail "boost-headers helper_build_hash did not move"
[ "$hash_boringssl_before" != "$hash_boringssl_after" ] \
	|| fail "boringssl helper_build_hash did not move"
[ "$hash_argon2_before" != "$hash_argon2_after" ] \
	|| fail "argon2 helper_build_hash did not move"

# shellcheck source=/dev/null
source "$DEP_BUILD_ORIG"
__devrc_dir="$PARSER_ROOT/scripts"
unset TAU_DEP_BUILD_HELPER

# Usage and missing-target errors.
dep_scrub_baked_paths 2> "$SCRATCH/usage.err" && fail "usage should fail"
grep -q 'usage: dep_scrub_baked_paths' "$SCRATCH/usage.err" \
	|| fail "usage message missing"
dep_scrub_baked_paths -- "/tmp/x" 2> "$SCRATCH/notarget.err" && fail "no target"
grep -q 'usage: dep_scrub_baked_paths' "$SCRATCH/notarget.err" \
	|| fail "no-target usage missing"
dep_scrub_baked_paths "$SCRATCH/missing-file" -- "/x" \
	2> "$SCRATCH/missing.err" && fail "missing target should fail"
grep -qx "dep_scrub_baked_paths: cannot rewrite ${SCRATCH}/missing-file" \
	"$SCRATCH/missing.err" || fail "missing-target message"

printf 'data %s\n' "$SCRATCH" > "$SCRATCH/readonly.bin"
chmod a-w "$SCRATCH/readonly.bin"
if [ -w "$SCRATCH/readonly.bin" ]; then
	echo "dep-scrub-baked-paths self-check: skip readonly write test (chmod a-w did not remove write permission)" >&2
else
	dep_scrub_baked_paths "$SCRATCH/readonly.bin" -- "$SCRATCH" \
		2> "$SCRATCH/readonly.err" && fail "readonly should fail"
	grep -q 'dep_scrub_baked_paths: cannot rewrite' "$SCRATCH/readonly.err" \
		|| fail "readonly error message"
fi
chmod u+w "$SCRATCH/readonly.bin" 2>/dev/null || true

printf 'keep\n' > "$SCRATCH/unchanged.bin"
chmod a-w "$SCRATCH/unchanged.bin"
if [ -w "$SCRATCH/unchanged.bin" ]; then
	echo "dep-scrub-baked-paths self-check: skip unchanged file test (chmod a-w did not remove write permission)" >&2
else
	dep_scrub_baked_paths "$SCRATCH/unchanged.bin" -- "/no/such/path" \
		|| fail "unchanged scrub failed"
fi
chmod u+w "$SCRATCH/unchanged.bin" 2>/dev/null || true

# Fixture: slash, backslash, MSYS-style path, prefix paths, tree walk and
# empty path.
LONG="/scratch/build/work/staging"
SHORT="/scratch/build"
MSYS="/c/build/work/staging"
mkdir -p "$SCRATCH/tree/sub"
printf 'prefix %s/tail\nalso %s\\tail\nmsys %s\\tail\n' "$LONG" "$LONG" "$MSYS" \
	> "$SCRATCH/single.bin"
printf 'root %s/leaf\n' "$SHORT" > "$SCRATCH/tree/sub/leaf.bin"
cp "$SCRATCH/single.bin" "$SCRATCH/single.got"
cp -r "$SCRATCH/tree" "$SCRATCH/tree.got"

dep_scrub_baked_paths "$SCRATCH/single.got" -- "$LONG" "" "$SHORT" "$MSYS" \
	|| fail "single scrub failed"
dep_scrub_baked_paths "$SCRATCH/tree.got" -- "$LONG" "$SHORT" \
	|| fail "tree scrub failed"

assert_bytes "$SCRATCH/single.got" "$FIXTURES/single.expected" "single"
assert_bytes "$SCRATCH/tree.got/sub/leaf.bin" \
	"$FIXTURES/tree/leaf.expected" "tree leaf"

printf 'x %s/extra\n' "$LONG" > "$SCRATCH/prefix-order.bin"
cp "$SCRATCH/prefix-order.bin" "$SCRATCH/prefix-order.got"
dep_scrub_baked_paths "$SCRATCH/prefix-order.got" -- "$SHORT" "$LONG" \
	|| fail "prefix-order scrub failed"
grep -q '@' "$SCRATCH/prefix-order.got" \
	|| fail "prefix-order produced no mask"
grep -qF "$LONG" "$SCRATCH/prefix-order.got" \
	&& fail "prefix-order left the longer path visible"

# Git Bash rewrites each argument of a native Python that looks like a POSIX
# path. The fake Python does the same to each such argument that names no file.
mkdir -p "$SCRATCH/argconv"
REAL_PYTHON="$(dep_python)" || fail "no python"
cat > "$SCRATCH/argconv/python" <<EOF
#!/bin/bash
args=()
for a in "\$@"; do
	if [ "\${a:0:1}" = / ] && [ ! -e "\$a" ]; then
		a="C:/msys\$a"
	fi
	args+=("\$a")
done
exec "${REAL_PYTHON}" "\${args[@]}"
EOF
chmod +x "$SCRATCH/argconv/python"
printf 'msys %s/tail\n' "$LONG" > "$SCRATCH/argconv.got"
DEP_PYTHON="$SCRATCH/argconv/python" \
	dep_scrub_baked_paths "$SCRATCH/argconv.got" -- "$LONG" \
	|| fail "argconv scrub failed"
grep -qF "$LONG" "$SCRATCH/argconv.got" \
	&& fail "argconv left a POSIX path that the argument rewrite changed"

# The reference scrubs take their paths in hex, as dep_scrub_baked_paths does,
# so that Git Bash does not rewrite them on Windows.
hex_args() {
	local p
	for p in "$@"; do
		printf '%s' "$p" | od -An -v -tx1 | tr -d ' \n'
		printf ' '
	done
}

scrub_ftxui_old() {
	local archive="$1"
	shift
	"$DEP_PYTHON" - "$archive" $(hex_args "$@") <<'PY'
import sys
path, *olds = sys.argv[1:]
olds = [bytes.fromhex(h).decode() for h in olds]
data = open(path, 'rb').read()
for old in sorted({p for p in olds if p}, key=len, reverse=True):
	for b in {old.encode(), old.replace('/', '\\').encode()}:
		if b in data:
			data = data.replace(b, b'@' * len(b))
open(path, 'wb').write(data)
PY
}

scrub_parser_sdk_old() {
	local archive="$1"
	shift
	"$DEP_PYTHON" - "$archive" $(hex_args "$@") <<'PY'
import sys
path, *olds = sys.argv[1:]
olds = [bytes.fromhex(h).decode() for h in olds]
data = open(path, 'rb').read()
for old in sorted(olds, key=len, reverse=True):
	if not old:
		continue
	for b in {old.encode(), old.replace('/', '\\').encode()}:
		if b in data:
			data = data.replace(b, b'@' * len(b))
open(path, 'wb').write(data)
PY
}

embed_paths() {
	local file="$1"
	shift
	local p
	for p in "$@"; do
		printf 'PATH:%s\n' "$p" >> "$file"
		printf 'PATH:%s\n' "${p//\//\\}" >> "$file"
	done
}

paths_left() {
	local file="$1"
	shift
	local p
	for p in "$@"; do
		grep -qF "$p" "$file" && return 0
	done
	return 1
}

compare_recipe() {
	local label="$1" old_fn="$2" archive="$3"
	shift 3
	local copy_old="$SCRATCH/${label}-old.bin"
	local copy_new="$SCRATCH/${label}-new.bin"
	cp "$archive" "$copy_old" || fail "cannot copy ${label} archive"
	cp "$archive" "$copy_new" || fail "cannot copy ${label} archive"
	embed_paths "$copy_old" "$@"
	embed_paths "$copy_new" "$@"
	paths_left "$copy_old" "$@" || fail "${label}: paths missing before scrub"
	$old_fn "$copy_old" "$@" || fail "${label} old scrub failed"
	dep_scrub_baked_paths "$copy_new" -- "$@" \
		|| fail "${label} new scrub failed"
	assert_bytes "$copy_old" "$copy_new" "${label} recipe parity"
	paths_left "$copy_old" "$@" && fail "${label}: path bytes remain after scrub"
}

printf 'SYNTH\n' > "$SCRATCH/synth-archive.bin"

FAKE_BUILD="$SCRATCH/fake-build"
FAKE_WORK="$SCRATCH/fake-work"
FAKE_STAGING="$SCRATCH/.staging-id"
FAKE_PREFIX="$SCRATCH/fake-prefix"
mkdir -p "$FAKE_BUILD" "$FAKE_WORK" "$FAKE_STAGING/prefix/lib" \
	"$FAKE_PREFIX/lib"
PATHS=( "$FAKE_BUILD" "$FAKE_WORK" "$FAKE_STAGING" "$FAKE_PREFIX" )

DEP_PYTHON="$(dep_python)" || fail "no python"
export DEP_PYTHON

mkdir -p "$SCRATCH/bin"
cat > "$SCRATCH/bin/cygpath" <<'EOF'
#!/bin/bash
case "$1" in
	-w) shift; printf 'W:%s' "$1" ;;
	-m) shift; printf 'M:%s' "$1" ;;
	-wl) shift; printf 'WL:%s' "$1" ;;
	-ml) shift; printf 'ML:%s' "$1" ;;
	*) printf '%s' "$1" ;;
esac
EOF
chmod +x "$SCRATCH/bin/cygpath"
export PATH="$SCRATCH/bin:$PATH"

compare_recipe ftxui scrub_ftxui_old "$SCRATCH/synth-archive.bin" \
	"${PATHS[@]}"

PARSER_PATHS=( "$FAKE_BUILD" "$FAKE_PREFIX" "$PARSER_ROOT" "$FAKE_WORK" \
	"$FAKE_STAGING" "$FAKE_PREFIX/extra1" "$FAKE_PREFIX/extra2" \
	"$FAKE_PREFIX/extra3" "$FAKE_PREFIX/extra4" )
compare_recipe parser-sdk scrub_parser_sdk_old "$SCRATCH/synth-archive.bin" \
	"${PARSER_PATHS[@]}"

echo "dep-scrub-baked-paths self-check passed" >&2
