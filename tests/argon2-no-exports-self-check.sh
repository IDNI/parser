#!/bin/bash
# Hermetic self-check for the /EXPORT check of the Argon2 producer. Only a
# Windows host builds argon2.lib, so the check gets files with fixed bytes.

set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
RECIPE="$PARSER_ROOT/scripts/dep/common/argon2.sh"
# shellcheck source=/dev/null
source "$PARSER_ROOT/scripts/dep-build"

fail() {
	echo "argon2-no-exports self-check: $*" >&2
	exit 1
}

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/argon2-no-exports.XXXXXX")" || exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT

# The recipe runs the producer when a script sources it, so the test takes
# only the function.
sed -n '/^_dep_argon2_check_no_exports() {/,/^}/p' "$RECIPE" > "$SCRATCH/check.sh"
[ -s "$SCRATCH/check.sh" ] || fail "no _dep_argon2_check_no_exports in ${RECIPE}"
# shellcheck source=/dev/null
source "$SCRATCH/check.sh"
DEP_ARGON2_LIB="argon2.lib"

# expect_check <case> <file> <exit code> <text>: the check gives the exit code
# and one message that ends with the text.
expect_check() {
	local rc=0
	_dep_argon2_check_no_exports "$SCRATCH/$2" 2> "$SCRATCH/err" || rc=$?
	[ "$rc" -eq "$3" ] || fail "$1: exit code ${rc}, expected $3: $(cat "$SCRATCH/err")"
	grep -q "dep-argon2: $4\$" "$SCRATCH/err" || fail "$1: no message: $(cat "$SCRATCH/err")"
}

# The NUL bytes make grep see a binary file, as a real library is.
printf 'argon2.c.obj\0\0 /EXPORT:argon2_ctx /EXPORT:argon2_hash\0\0' > "$SCRATCH/msvc.lib"
printf 'argon2.c.obj\0\0 -export:argon2_ctx\0\0' > "$SCRATCH/gnu.lib"
printf 'argon2.c.obj\0\0 /DEFAULTLIB:libcmt.lib\0argon2_ctx\0' > "$SCRATCH/clean.lib"

expect_check "an /EXPORT directive" msvc.lib 1 "argon2.lib holds an /EXPORT directive"
expect_check "an -export directive" gnu.lib 1 "argon2.lib holds an /EXPORT directive"
expect_check "no directive" clean.lib 0 "no /EXPORT directive in argon2.lib"
expect_check "a missing library" none.lib 1 "cannot read .*/none.lib"

echo "argon2-no-exports self-check: OK"
