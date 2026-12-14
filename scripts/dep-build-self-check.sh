#!/bin/bash
set -euo pipefail
TOP="$(cd "$(dirname "$0")/.." && pwd)"
source "$TOP/scripts/dep-build"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/dep-build-self-check.XXXXXX")"
# NO_MUTANT: cleanup removes only the directory that this test creates.
trap 'rm -rf -- "$TMP"' EXIT

make_compiler() {
	local name="$1" version="$2" macros="$3" status="${4:-0}"
	mkdir -p "$TMP/$name"
	printf '%s\n' "$version" > "$TMP/$name/version"
	printf '%s\n' "$macros" > "$TMP/$name/macros"
	cat > "$TMP/$name/compiler" <<'STUB'
#!/bin/sh
folder=${0%/*}
case "$*" in
	--version) cat "$folder/version" ;;
	'-dM -E -x c++ /dev/null') cat "$folder/macros"; exit "$(cat "$folder/status")" ;;
	*) exit 2 ;;
esac
STUB
	printf '%s\n' "$status" > "$TMP/$name/status"
	chmod +x "$TMP/$name/compiler"
}

checked=0
failed=0
check() {
	local name="$1" compiler="$2" expected="$3" actual
	actual="$(dep_compiler_id "$compiler")"
	checked=$((checked + 1))
	if [ "$actual" = "$expected" ]; then
		printf 'dep-build: PASS %s: %s\n' "$name" "$actual"
	else
		printf 'dep-build: FAIL %s: expected %s, got %s\n' "$name" "$expected" "$actual"
		failed=$((failed + 1))
	fi
}

make_compiler debian 'c++ (Debian 14.2.0-19) 14.2.0' '#define __GNUC__ 14'
make_compiler clang 'clang version 19.1.7' $'#define __clang__ 1\n#define __GNUC__ 4'
make_compiler apple 'Apple clang version 16.0.0' $'#define __apple_build_version__ 16000000\n#define __clang__ 1\n#define __GNUC__ 4'
make_compiler fallback 'g++ (GCC) 14.2.0' '#define __clang__ 1' 1
make_compiler unknown 'unrecognized compiler' ''
make_compiler macro-clang 'unrecognized compiler' $'#define __GNUC__ 4\n#define __clang__ 1'
make_compiler macro-apple 'clang version 16.0.0' $'#define __clang__ 1\n#define __apple_build_version__ 16000000'
make_compiler clang-cl 'clang version 19.1.7' '' 1
make_compiler empty-gnu 'g++ (GCC) 14.2.0' ''
make_compiler empty-apple 'Apple clang version 16.0.0' ''
make_compiler empty-clang 'clang version 19.1.7' ''
make_compiler 'with space' 'unrecognized compiler' '#define __GNUC__ 14'
# Git Bash maps cl to an existing cl.exe, so each name gets its own folder.
mkdir -p "$TMP/msvc-exe" "$TMP/msvc-bare"
cat > "$TMP/msvc-exe/cl.exe" <<'STUB'
#!/bin/sh
exit 2
STUB
chmod +x "$TMP/msvc-exe/cl.exe"
cp "$TMP/msvc-exe/cl.exe" "$TMP/msvc-bare/cl"
check debian "$TMP/debian/compiler" GNU
check clang "$TMP/clang/compiler" Clang
check apple "$TMP/apple/compiler" AppleClang
check cl.exe "$TMP/msvc-exe/cl.exe" MSVC
check cl "$TMP/msvc-bare/cl" MSVC
check failed-query "$TMP/fallback/compiler" GNU
check unknown "$TMP/unknown/compiler" unknown
check macro-clang "$TMP/macro-clang/compiler" Clang
check macro-apple "$TMP/macro-apple/compiler" AppleClang
check clang-cl-fallback "$TMP/clang-cl/compiler" Clang
check empty-gnu "$TMP/empty-gnu/compiler" GNU
check empty-apple "$TMP/empty-apple/compiler" AppleClang
check empty-clang "$TMP/empty-clang/compiler" Clang
check spaced-path "$TMP/with space/compiler" GNU
check missing "$TMP/missing" unknown
check missing-gnu "$TMP/aarch64-linux-gnu-g++" unknown
check missing-clang "$TMP/clang++-99" unknown
check empty '' unknown
printf 'dep-build: checked %s, failed %s\n' "$checked" "$failed"
[ "$failed" -eq 0 ]
