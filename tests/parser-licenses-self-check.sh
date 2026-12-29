#!/bin/bash
# Hermetic self-check for the license texts of the parser packages. A fake
# cmake and a fake compiler drive the real producer functions, so nothing is
# compiled, downloaded or put into a store.
# Usage: parser-licenses-self-check.sh [<cmake> [<generator>]]

set -u
unset TAU_STORE_REMOTE

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
DEV_ROOT="$PARSER_ROOT"
SDK_RECIPE="$PARSER_ROOT/scripts/dep/common/parser-sdk.sh"
WASM_RECIPE="$PARSER_ROOT/scripts/dep/common/parser-wasm.sh"
LICENSES_RECIPE="$PARSER_ROOT/scripts/dep/common/parser-licenses.sh"
# shellcheck source=/dev/null
source "$PARSER_ROOT/scripts/devrc"
# shellcheck source=/dev/null
source "$LICENSES_RECIPE"

REAL_CMAKE="${1:-cmake}"
GENERATOR_ARGS=()
[ -z "${2:-}" ] || GENERATOR_ARGS=(-G "$2")

fail() {
	echo "parser-licenses self-check: $*" >&2
	exit 1
}

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/parser-licenses.XXXXXX")" || exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT

# The recipes run their main part when sourced, so take only the named function.
load_function() {
	local file="$1" name="$2" body
	body="$(awk -v n="$name" '
		index($0, n "() {") == 1 { p = 1 }
		p { print }
		p && /^}/ { exit }' "$file")"
	[ -n "$body" ] || fail "no function ${name} in ${file}"
	eval "$body" || fail "cannot load the function ${name} from ${file}"
}

expect_licenses() {
	local prefix="$1" name="$2" file
	for file in LICENSE.md NOTICE.txt; do
		[ -f "$prefix/share/licenses/$name/$file" ] \
			|| fail "$prefix has no share/licenses/$name/$file"
		cmp -s "$PARSER_ROOT/$file" "$prefix/share/licenses/$name/$file" \
			|| fail "share/licenses/$name/$file differs from $file of the source"
	done
}

FAKE_BIN="$SCRATCH/bin"
mkdir -p "$FAKE_BIN"
# The fake install makes a license folder for each library in
# FAKE_INSTALL_LICENSES, in the install prefix of the configure.
cat > "$FAKE_BIN/cmake" <<'EOF'
#!/bin/sh
case "$1" in
	--version) echo "cmake version 3.28.0"; exit 0 ;;
	--build) exit 0 ;;
	--install)
		prefix="$(cat "$2/fake-install-prefix")" || exit 1
		for lib in ${FAKE_INSTALL_LICENSES:-}; do
			mkdir -p "$prefix/share/licenses/$lib" || exit 1
		done
		exit 0 ;;
esac
build=""
prefix=""
while [ $# -gt 0 ]; do
	case "$1" in
		-B) build="$2"; shift ;;
		-DCMAKE_INSTALL_PREFIX=*) prefix="${1#*=}" ;;
	esac
	shift
done
[ -n "$build" ] || exit 0
mkdir -p "$build" && printf '%s\n' "$prefix" > "$build/fake-install-prefix"
EOF
cat > "$FAKE_BIN/ninja" <<'EOF'
#!/bin/sh
echo "1.11.1"
EOF
cat > "$FAKE_BIN/c++" <<'EOF'
#!/bin/sh
case "$1" in
	--version) echo "g++ (fake) 13.2.0" ;;
	-dumpmachine) echo "x86_64-pc-linux-gnu" ;;
esac
exit 0
EOF
chmod +x "$FAKE_BIN/cmake" "$FAKE_BIN/ninja" "$FAKE_BIN/c++"

NO_NOTICE="$SCRATCH/src-no-notice"
NO_LICENSE="$SCRATCH/src-no-license"
mkdir -p "$NO_NOTICE" "$NO_LICENSE"
cp "$PARSER_ROOT/LICENSE.md" "$NO_NOTICE/LICENSE.md"
cp "$PARSER_ROOT/NOTICE.txt" "$NO_LICENSE/NOTICE.txt"

# --- the helper ---------------------------------------------------------------

dep_parser_install_licenses check "$PARSER_ROOT" "$SCRATCH/helper" pkg \
	|| fail "the helper failed on the parser source"
expect_licenses "$SCRATCH/helper" pkg

for case in "$NO_NOTICE:NOTICE.txt" "$NO_LICENSE:LICENSE.md"; do
	src="${case%%:*}"
	missing="${case#*:}"
	out="$SCRATCH/helper-$missing"
	if dep_parser_install_licenses check "$src" "$out" pkg 2> "$SCRATCH/err"; then
		fail "the helper accepted a source with no $missing"
	fi
	grep -q "^check: no $missing in the parser source$" "$SCRATCH/err" \
		|| fail "the helper did not name the missing $missing"
	[ ! -e "$out/share/licenses" ] || fail "the helper left a partial set for no $missing"
done

# --- the parser-sdk producer --------------------------------------------------

load_function "$SDK_RECIPE" _dep_parser_compiler_id
load_function "$SDK_RECIPE" _dep_parser_producer

DEP_PARSER_CMAKE="$FAKE_BIN/cmake"
DEP_PARSER_CC="$FAKE_BIN/c++"
DEP_PARSER_CXX="$FAKE_BIN/c++"
DEP_PARSER_JOBS=1
DEP_PYTHON=python3
PARSER_CONFIG_CXX_FLAGS=""
PARSER_BUILD_NET=ON
_DEP_PARSER_CONFIGURE_ARGS=(-G Ninja)
_DEP_PARSER_HOST_ARGS=()

for package in sdk:parser-sdk tgf:tgf; do
	PARSER_PACKAGE="${package%%:*}"
	DEP_PARSER_NAME="${package#*:}"
	PARSER_SOURCE="$PARSER_ROOT"
	prefix="$SCRATCH/$DEP_PARSER_NAME/staging/prefix"
	mkdir -p "$prefix"
	# A subshell keeps the test alive after a set -u stop, so fail can show
	# the output.
	( _dep_parser_producer "$prefix" "" "" "" "" "" ) > "$SCRATCH/out" 2>&1 \
		|| fail "the $DEP_PARSER_NAME producer failed: $(cat "$SCRATCH/out")"
	expect_licenses "$prefix" "$DEP_PARSER_NAME"

	PARSER_SOURCE="$NO_NOTICE"
	prefix="$SCRATCH/$DEP_PARSER_NAME-no-notice/staging/prefix"
	mkdir -p "$prefix"
	if ( _dep_parser_producer "$prefix" "" "" "" "" "" ) 2> "$SCRATCH/err"; then
		fail "the $DEP_PARSER_NAME producer accepted a source with no NOTICE.txt"
	fi
	grep -q "^dep-parser-sdk: no NOTICE.txt in the parser source$" "$SCRATCH/err" \
		|| fail "the $DEP_PARSER_NAME producer did not name the missing NOTICE.txt"
	[ ! -e "$SCRATCH/$DEP_PARSER_NAME-no-notice/staging/work" ] \
		|| fail "the $DEP_PARSER_NAME producer left its work tree"
done

# --- the NOTICE parts of the SDK ----------------------------------------------

# A part title counts only after a line of 100 or more dashes.
DASHES_99="$(printf '%.0s-' $(seq 1 99))"
mkdir -p "$SCRATCH/notice-rule/share/licenses/boringssl"
for case in "${DASHES_99}-:0" "${DASHES_99}:1" "Title text:1"; do
	rule="${case%:*}"
	want="${case##*:}"
	printf '%s\r\nboringssl: text\r\n' "$rule" > "$SCRATCH/notice-rule.txt"
	dep_parser_check_notice check "$SCRATCH/notice-rule.txt" "$SCRATCH/notice-rule" pkg \
		2> /dev/null
	got=$?
	[ "$got" = "$want" ] || fail "a part after the line '${rule}' gives ${got}, not ${want}"
done
# A title names the folder in the same case.
printf '%s\r\nBoringSSL: text\r\n' "${DASHES_99}-" > "$SCRATCH/notice-case.txt"
if dep_parser_check_notice check "$SCRATCH/notice-case.txt" "$SCRATCH/notice-rule" pkg \
		2> /dev/null; then
	fail "the title 'BoringSSL:' counts as a part for the folder boringssl"
fi

# The fake install makes the license folder of each library that the SDK
# install copies.
SDK_LIBRARIES="$( {
	sed -n 's|^[[:space:]]*tauparser_install_license(\([^ )]*\).*|\1|p' \
		"$PARSER_ROOT/src/CMakeLists.txt"
	if grep -q 'tauparser_install_tls_licenses(' "$PARSER_ROOT/src/CMakeLists.txt"; then
		echo boringssl
	fi
} | sort -u | tr '\n' ' ')"
case " $SDK_LIBRARIES " in
	*" boringssl "*) ;;
	*) fail "the SDK install copies no boringssl license folder, got '${SDK_LIBRARIES}'" ;;
esac
export FAKE_INSTALL_LICENSES="$SDK_LIBRARIES"
PARSER_PACKAGE=sdk
DEP_PARSER_NAME=parser-sdk
PARSER_SOURCE="$PARSER_ROOT"
prefix="$SCRATCH/notice/staging/prefix"
mkdir -p "$prefix"
( _dep_parser_producer "$prefix" "" "" "" "" "" ) > "$SCRATCH/out" 2>&1 \
	|| fail "the SDK producer failed with the NOTICE.txt of the source: $(cat "$SCRATCH/out")"
for lib in $SDK_LIBRARIES; do
	[ -d "$prefix/share/licenses/$lib" ] || fail "the fake install made no share/licenses/$lib"
done

# A copy of NOTICE.txt with no part for one library stops the producer.
for lib in $SDK_LIBRARIES; do
	src="$SCRATCH/src-no-$lib"
	mkdir -p "$src"
	cp "$PARSER_ROOT/LICENSE.md" "$src/LICENSE.md"
	awk -v lib="$lib" '
		{ line = $0; sub(/\r$/, "", line) }
		held != "" {
			skip = (index(tolower(line), tolower(lib) ":") == 1)
			if (!skip) print held
			held = ""
		}
		line ~ /^-+$/ && length(line) >= 100 { skip = 0; held = $0; next }
		!skip { print }' "$PARSER_ROOT/NOTICE.txt" > "$src/NOTICE.txt"
	[ "$(wc -l < "$src/NOTICE.txt")" -lt "$(wc -l < "$PARSER_ROOT/NOTICE.txt")" ] \
		|| fail "the copy of NOTICE.txt still has the part for $lib"
	PARSER_SOURCE="$src"
	prefix="$SCRATCH/notice-no-$lib/staging/prefix"
	mkdir -p "$prefix"
	if ( _dep_parser_producer "$prefix" "" "" "" "" "" ) 2> "$SCRATCH/err"; then
		fail "the SDK producer accepted a NOTICE.txt with no part for $lib"
	fi
	grep -qxF "dep-parser-sdk: $src/NOTICE.txt has no part for $lib" "$SCRATCH/err" \
		|| fail "the SDK producer did not name the part for $lib: $(cat "$SCRATCH/err")"
	[ ! -e "$SCRATCH/notice-no-$lib/staging/work" ] \
		|| fail "the SDK producer left its work tree for no part for $lib"
done
unset FAKE_INSTALL_LICENSES

# --- the licenses folder of the wasm build ------------------------------------

# A project with no language and a fake emsdk drives the real target, so the
# test needs no emcc and no wasm build.
WASM_BUILD="$SCRATCH/wasm-build"
FAKE_EMSDK="$SCRATCH/fake-emscripten"
FAKE_DENSE="$SCRATCH/fake-dense"
for file in LICENSE system/lib/libc/musl/COPYRIGHT \
	system/lib/{libcxx,libcxxabi,libunwind,compiler-rt,llvm-libc}/LICENSE.TXT; do
	mkdir -p "$(dirname "$FAKE_EMSDK/$file")"
	printf '%s\n' "$file" > "$FAKE_EMSDK/$file"
done
mkdir -p "$FAKE_DENSE/share/licenses/unordered_dense"
printf 'dense\n' > "$FAKE_DENSE/share/licenses/unordered_dense/LICENSE"
mkdir -p "$SCRATCH/wasm-licenses"
cat > "$SCRATCH/wasm-licenses/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.17...3.31)
project(wasm_licenses_fixture NONE)
include("${TREE}/cmake/tauparser-licenses.cmake")
tauparser_wasm_licenses(wasm_licenses "${OUT}" "${CMAKE_BINARY_DIR}/node_modules")
EOF

configure_wasm_licenses() {
	local tree="$1" build="$2"
	"$REAL_CMAKE" -S "$SCRATCH/wasm-licenses" -B "$build" ${GENERATOR_ARGS[@]+"${GENERATOR_ARGS[@]}"} \
		"-DTREE=$tree" "-DOUT=$WASM_BUILD/licenses" \
		"-DEMSCRIPTEN_ROOT_PATH=$FAKE_EMSDK" \
		"-DTAU_PARSER_UNORDERED_DENSE_PREFIX=$FAKE_DENSE" > "$SCRATCH/out" 2>&1
}

configure_wasm_licenses "$PARSER_ROOT" "$SCRATCH/wasm-licenses-build" \
	|| fail "the licenses target does not configure: $(cat "$SCRATCH/out")"
"$REAL_CMAKE" --build "$SCRATCH/wasm-licenses-build" --target wasm_licenses \
	> "$SCRATCH/out" 2>&1 \
	|| fail "the licenses target does not build: $(cat "$SCRATCH/out")"
for file in LICENSE.md NOTICE.txt; do
	cmp "$PARSER_ROOT/$file" "$WASM_BUILD/licenses/tauparser/$file" \
		|| fail "licenses/tauparser/$file of the wasm build is missing or differs"
done

for missing in LICENSE.md NOTICE.txt; do
	tree="$SCRATCH/wasm-tree-no-$missing"
	mkdir -p "$tree/cmake" "$tree/src/utility/unicode"
	cp "$PARSER_ROOT/cmake/tauparser-licenses.cmake" "$tree/cmake/"
	cp "$PARSER_ROOT/src/utility/unicode/LICENSE" "$tree/src/utility/unicode/"
	for file in LICENSE.md NOTICE.txt; do
		[ "$file" = "$missing" ] || cp "$PARSER_ROOT/$file" "$tree/"
	done
	if configure_wasm_licenses "$tree" "$tree/build"; then
		fail "the licenses target accepted a source with no $missing"
	fi
	# CMake wraps the message, so match only the path.
	grep -q "/$missing'" "$SCRATCH/out" \
		|| fail "the licenses target did not name the missing $missing"
done

# --- the parser-wasm producer -------------------------------------------------

load_function "$WASM_RECIPE" _dep_parser_wasm_producer

# Each run names one missing file of the build directory, so the producer
# itself gives the file list.
TAU_PARSER_WASM_TREE="$PARSER_ROOT"
wasm_prefix="$SCRATCH/wasm/prefix"
for _ in $(seq 1 100); do
	rm -rf "$SCRATCH/wasm"
	mkdir -p "$wasm_prefix"
	if ( _dep_parser_wasm_producer "$wasm_prefix" "$WASM_BUILD" ) 2> "$SCRATCH/err"; then
		break
	fi
	rel="$(sed -n "s/^dep-parser-wasm: package is missing \(.*\) in '.*'$/\1/p" "$SCRATCH/err")"
	[ -n "$rel" ] || fail "the parser-wasm producer failed: $(cat "$SCRATCH/err")"
	mkdir -p "$(dirname "$WASM_BUILD/$rel")"
	printf '%s\n' "$rel" > "$WASM_BUILD/$rel"
done
expect_licenses "$wasm_prefix" parser-wasm
expect_licenses "$wasm_prefix" tauparser
cmp "$PARSER_ROOT/NOTICE.txt" "$wasm_prefix/licenses/tauparser/NOTICE.txt" \
	|| fail "the npm layout of parser-wasm has no NOTICE.txt of the parser"

TAU_PARSER_WASM_TREE="$NO_NOTICE"
rm -rf "$SCRATCH/wasm"
mkdir -p "$wasm_prefix"
if ( _dep_parser_wasm_producer "$wasm_prefix" "$WASM_BUILD" ) 2> "$SCRATCH/err"; then
	fail "the parser-wasm producer accepted a tree with no NOTICE.txt"
fi
grep -q "^dep-parser-wasm: no NOTICE.txt in the parser source$" "$SCRATCH/err" \
	|| fail "the parser-wasm producer did not name the missing NOTICE.txt"

# --- the package ids ----------------------------------------------------------

# A new license text or a new copy rule must give a new id, so no old store
# entry without the text stays in use.
TREE="$SCRATCH/tree"
mkdir -p "$TREE/src" "$TREE/scripts/dep/common"
printf 'license\n' > "$TREE/LICENSE.md"
printf 'notice\n' > "$TREE/NOTICE.txt"
printf 'int x;\n' > "$TREE/src/x.h"
printf '# helper\n' > "$TREE/scripts/dep/common/parser-licenses.sh"

load_function "$SDK_RECIPE" _dep_parser_tree_hash
load_function "$WASM_RECIPE" _dep_parser_wasm_tree_hash
sdk_before="$(_dep_parser_tree_hash "$TREE")" || fail "no sdk tree hash"
wasm_before="$(_dep_parser_wasm_tree_hash "$TREE")" || fail "no wasm tree hash"
printf 'notice 2\n' > "$TREE/NOTICE.txt"
[ "$(_dep_parser_tree_hash "$TREE")" != "$sdk_before" ] \
	|| fail "the parser-sdk tree hash ignores NOTICE.txt"
[ "$(_dep_parser_wasm_tree_hash "$TREE")" != "$wasm_before" ] \
	|| fail "the parser-wasm tree hash ignores NOTICE.txt"
wasm_before="$(_dep_parser_wasm_tree_hash "$TREE")"
printf '# helper 2\n' > "$TREE/scripts/dep/common/parser-licenses.sh"
[ "$(_dep_parser_wasm_tree_hash "$TREE")" != "$wasm_before" ] \
	|| fail "the parser-wasm tree hash ignores parser-licenses.sh"

load_function "$SDK_RECIPE" _dep_parser_field_block
DEP_RECIPE="$PARSER_ROOT/scripts/dep/linux-x86_64/parser-sdk.sh"
DEP_RECIPE_COMMON="$SDK_RECIPE"
DEP_PARSER_TARGET=linux-x86_64
DEP_PARSER_NINJA="$FAKE_BIN/ninja"
DEP_PARSER_CFLAGS=""
DEP_PARSER_CXXFLAGS=""
PARSER_COMMIT=0000000000000000000000000000000000000000
PARSER_TREE_HASH="$sdk_before"
PARSER_UNICODE_VERSION=17.0.0
PARSER_CXX_STANDARD=17
PARSER_LTO=OFF
PARSER_LTO_FAT_EFFECTIVE=OFF
DEP_RECIPE_LICENSES="$LICENSES_RECIPE"
block_before="$(_dep_parser_field_block parser-sdk a b c d e)" || fail "no sdk field block"
cp "$LICENSES_RECIPE" "$SCRATCH/parser-licenses.sh"
printf '# changed\n' >> "$SCRATCH/parser-licenses.sh"
DEP_RECIPE_LICENSES="$SCRATCH/parser-licenses.sh"
block_after="$(_dep_parser_field_block parser-sdk a b c d e)" || fail "no sdk field block"
changed="$(diff <(printf '%s\n' "$block_before") <(printf '%s\n' "$block_after") \
	| sed -n 's/^> \([^=]*\)=.*/\1/p')"
[ "$changed" = "recipe_licenses_hash" ] \
	|| fail "a change of parser-licenses.sh must change recipe_licenses_hash only, got '${changed}'"

# TAU_PARSER_WASM_TREE can name a tree with another helper than the one that
# the recipe sources, so the tree hash alone does not cover the helper.
load_function "$WASM_RECIPE" _parser_wasm_cache_value
load_function "$WASM_RECIPE" _parser_wasm_flags
load_function "$WASM_RECIPE" _parser_wasm_prefix_id
load_function "$WASM_RECIPE" _parser_wasm_emcc
load_function "$WASM_RECIPE" _dep_parser_wasm_field_block
EMSDK="$SCRATCH/emsdk/upstream/emscripten"
mkdir -p "$EMSDK/cmake/Modules/Platform"
cat > "$EMSDK/emcc" <<'EOF'
#!/bin/sh
echo "emcc (fake) 3.1.0"
EOF
chmod +x "$EMSDK/emcc"
TAU_PARSER_WASM_CMAKE_CACHE="$SCRATCH/wasm-cache/CMakeCache.txt"
mkdir -p "$(dirname "$TAU_PARSER_WASM_CMAKE_CACHE")"
cat > "$TAU_PARSER_WASM_CMAKE_CACHE" <<EOF
CMAKE_BUILD_TYPE:STRING=Release
CMAKE_TOOLCHAIN_FILE:FILEPATH=$EMSDK/cmake/Modules/Platform/Emscripten.cmake
CMAKE_C_FLAGS:STRING=
CMAKE_C_FLAGS_RELEASE:STRING=-O3
CMAKE_CXX_FLAGS:STRING=
CMAKE_CXX_FLAGS_RELEASE:STRING=-O3
TAU_PARSER_UNICODE_VERSION:STRING=17.0.0
TAU_PARSER_FTXUI_PREFIX:PATH=$SCRATCH/store/ftxui/id-ftxui/prefix
TAU_PARSER_UNORDERED_DENSE_PREFIX:PATH=$SCRATCH/store/unordered-dense/id-ud/prefix
EOF
DEP_RECIPE="$PARSER_ROOT/scripts/dep/wasm32-emscripten/parser-wasm.sh"
DEP_RECIPE_COMMON="$WASM_RECIPE"
TAU_PARSER_WASM_TREE="$TREE"
DEP_RECIPE_LICENSES="$LICENSES_RECIPE"
block_before="$(_dep_parser_wasm_field_block)" || fail "no parser-wasm field block"
DEP_RECIPE_LICENSES="$SCRATCH/parser-licenses.sh"
block_after="$(_dep_parser_wasm_field_block)" || fail "no parser-wasm field block"
changed="$(diff <(printf '%s\n' "$block_before") <(printf '%s\n' "$block_after") \
	| sed -n 's/^> \([^=]*\)=.*/\1/p')"
[ "$changed" = "recipe_licenses_hash" ] \
	|| fail "a change of parser-licenses.sh must change the parser-wasm recipe_licenses_hash only, got '${changed}'"

echo "parser-licenses self-check: OK"
