#!/bin/bash
# Hermetic self-check for dep_cmake_package and dep_resolve_package in
# scripts/dep-build. It builds two fixture libraries into a scratch store.
set -u
unset TAU_STORE_REMOTE

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
FIXTURES="$HERE/fixtures/dep-cmake-package"

fail() {
	echo "dep-cmake-package self-check: $*" >&2
	exit 1
}

skip() {
	echo "dep-cmake-package self-check: skipped: $*"
	exit 0
}

for tool in git cmake ninja; do
	command -v "$tool" > /dev/null 2>&1 || skip "no ${tool}"
done
CC_PATH="$(command -v cc.exe 2> /dev/null || command -v cc)" \
	|| skip "no cc"
if command -v cygpath > /dev/null 2>&1; then
	CC_PATH="$(cygpath -m "$CC_PATH")" || fail "cannot convert the C compiler path"
fi
[ -f "$CC_PATH" ] || fail "the C compiler file does not exist: ${CC_PATH}"

DEV_ROOT="$PARSER_ROOT"
# shellcheck source=/dev/null
source "$PARSER_ROOT/scripts/devrc"
HOST_TARGET="$(dep_host_target)"
[ -n "$HOST_TARGET" ] || skip "no store target for this host"

# The emsdk stays in the shared prefix of the host, not in the scratch store.
EMSCRIPTEN_DIR="$(dep_shared_prefix)/emsdk/upstream/emscripten"

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/dep-cmake-package.XXXXXX")" || exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT
export TAU_SHARED_PREFIX="$SCRATCH/shared"
mkdir -p "$TAU_SHARED_PREFIX/store"

# One git repository with one commit for each fixture library.
make_repo() {
	local name="$1" repo
	repo="$SCRATCH/repos/$name"
	mkdir -p "$repo"
	cp -R "$FIXTURES/$name/." "$repo/" || return 1
	git -C "$repo" init -q || return 1
	git -C "$repo" config uploadpack.allowAnySHA1InWant true || return 1
	git -C "$repo" add -A || return 1
	git -C "$repo" -c user.name=fixture -c user.email=fixture@invalid \
		commit -q -m fixture || return 1
	git -C "$repo" rev-parse HEAD
}
FIXTURE_COMMIT="$(make_repo fixture)" || fail "cannot make the fixture repository"
DEPENDENT_COMMIT="$(make_repo dependent)" || fail "cannot make the dependent repository"
git clone -q --bare "$SCRATCH/repos/fixture" "$SCRATCH/repos/fixture-mirror.git" \
	|| fail "cannot clone the fixture repository"
git -C "$SCRATCH/repos/fixture-mirror.git" config uploadpack.allowAnySHA1InWant true
export FIXTURE_PARSER_ROOT="$PARSER_ROOT"
export FIXTURE_DEFAULT_REPO="file://$SCRATCH/repos/fixture"
export FIXTURE_DEFAULT_COMMIT="$FIXTURE_COMMIT"
export DEPENDENT_DEFAULT_REPO="file://$SCRATCH/repos/dependent"
export DEPENDENT_DEFAULT_COMMIT="$DEPENDENT_COMMIT"

RECIPES="$SCRATCH/recipes"
mkdir -p "$RECIPES/common"
cat > "$RECIPES/common/fixture.sh" <<'EOF'
#!/bin/bash
set -u
DEV_ROOT="$FIXTURE_PARSER_ROOT"
source "${FIXTURE_PARSER_ROOT}/scripts/devrc"

DEP_RECIPE_COMMON="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
DEP_CMAKE_DEP=fixture
DEP_CMAKE_OPTION=FIXTURE
DEP_CMAKE_REPO="$FIXTURE_DEFAULT_REPO"
DEP_CMAKE_COMMIT="$FIXTURE_DEFAULT_COMMIT"
DEP_CMAKE_LANGS="${FIXTURE_LANGS:-c}"
DEP_CMAKE_ARGS=(${FIXTURE_EXTRA_ARG:+"$FIXTURE_EXTRA_ARG"})
DEP_CMAKE_LICENSES=(LICENSE)
DEP_CMAKE_CHECK=(lib/libfixture.a include/fixture.h lib/cmake/fixture/fixtureConfig.cmake
	${FIXTURE_CHECK_EXTRA:+"$FIXTURE_CHECK_EXTRA"})

_fixture_patch() {
	[ "${FIXTURE_PATCH:-ok}" = ok ] || return 1
	dep_sed_inplace "$1/fixture.h" -e 's/FIXTURE_VALUE 1/FIXTURE_VALUE 2/'
}
_fixture_post_install() {
	mkdir -p "$1/share/fixture" && printf 'post-install\n' > "$1/share/fixture/post-install.txt"
}
DEP_CMAKE_PATCH_HOOK=_fixture_patch
DEP_CMAKE_POST_INSTALL_HOOK=_fixture_post_install

dep_cmake_package "$@"
EOF
cat > "$RECIPES/common/dependent.sh" <<'EOF'
#!/bin/bash
set -u
DEV_ROOT="$FIXTURE_PARSER_ROOT"
source "${FIXTURE_PARSER_ROOT}/scripts/devrc"

DEP_RECIPE_COMMON="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
DEP_CMAKE_DEP=dependent
DEP_CMAKE_OPTION=DEPENDENT
DEP_CMAKE_REPO="$DEPENDENT_DEFAULT_REPO"
DEP_CMAKE_COMMIT="$DEPENDENT_DEFAULT_COMMIT"
DEP_CMAKE_LANGS=c
DEP_CMAKE_LICENSES=(LICENSE)
DEP_CMAKE_CHECK=(lib/libdependent.a include/dependent.h)
DEP_CMAKE_DEPS=("${DEPENDENT_DEP_SCRIPT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../${DEP_FILE_TARGET}" && pwd)/fixture.sh}")

dep_cmake_package "$@"
EOF
write_target() {
	local target="$1" dep="$2"
	mkdir -p "$RECIPES/$target"
	cat > "$RECIPES/$target/$dep.sh" <<EOF
#!/bin/bash
set -u
DEP_FILE_TARGET=$target
DEP_RECIPE="\$(cd "\$(dirname "\${BASH_SOURCE[0]}")" && pwd)/\$(basename "\${BASH_SOURCE[0]}")"
source "\$(dirname "\${BASH_SOURCE[0]}")/../common/$dep.sh"
EOF
}
for target in "$HOST_TARGET" windows-x86_64-mingw wasm32-emscripten; do
	write_target "$target" fixture
	write_target "$target" dependent
done
FIXTURE_SCRIPT="$RECIPES/$HOST_TARGET/fixture.sh"
DEPENDENT_SCRIPT="$RECIPES/$HOST_TARGET/dependent.sh"

# Runs a recipe. The output goes to $SCRATCH/run.out and $SCRATCH/run.err.
# A later -D wins, so an argument can replace the default compiler.
run_recipe() {
	bash "$1" -DTAU_DEP_CC="$CC_PATH" -DTAU_BUILD_JOBS=1 "${@:2}" \
		> "$SCRATCH/run.out" 2> "$SCRATCH/run.err"
}
run_prefix() {
	sed -n 's/.*package prefix: //p' "$SCRATCH/run.out" | tail -n 1
}
show_err() {
	tail -n 30 "$SCRATCH/run.err" >&2
}
# dep_ensure removes its staging folder and its claim folder after a failed
# build, so a failed run leaves no entry, no staging folder and no claim folder.
folder_count() {
	local dir="$TAU_SHARED_PREFIX/store/$1"
	[ -d "$dir" ] || { echo 0; return; }
	find "$dir" -mindepth 1 -maxdepth 1 -type d | wc -l | tr -d ' '
}

# 1: a build from the local source.
run_recipe "$FIXTURE_SCRIPT" -DFIXTURE_SOURCE="$SCRATCH/repos/fixture" \
	|| { show_err; fail "1: the build from the local source failed"; }
PREFIX="$(run_prefix)"
[ -d "$PREFIX" ] || fail "1: no package prefix in the output"
FIXTURE_ID="$(basename "$(dirname "$PREFIX")")"

# 3: the installed files.
for f in lib/libfixture.a include/fixture.h lib/cmake/fixture/fixtureConfig.cmake; do
	[ -f "$PREFIX/$f" ] || fail "3: the package has no ${f}"
done

# 4: the removed folders.
for d in lib/pkgconfig share/doc share/man; do
	[ ! -e "$PREFIX/$d" ] || fail "4: the package holds ${d}"
done

# 5: the license.
cmp -s "$PREFIX/share/licenses/fixture/LICENSE" "$FIXTURES/fixture/LICENSE" \
	|| fail "5: the license file is not equal to the fixture license"

# 6: the identity fields.
for field in '"dep" : "fixture"' "\"commit\" : \"$FIXTURE_COMMIT\"" \
		"\"repo\" : \"$FIXTURE_DEFAULT_REPO\"" '"generator" : "Ninja"' \
		'"pic" : "ON"' '"lto" : "OFF"' '"langs" : "c"' '"deps" : "none"' \
		"\"provenance.source\" : \"$SCRATCH/repos/fixture\""; do
	grep -F "$field" "$PREFIX/../manifest.json" > /dev/null \
		|| fail "6: the manifest has no ${field}"
done

# 7: the patch hook.
grep -F 'FIXTURE_VALUE 2' "$PREFIX/include/fixture.h" > /dev/null \
	|| fail "7: the patch hook did not change fixture.h"

# 8: the post-install hook.
[ -f "$PREFIX/share/fixture/post-install.txt" ] || fail "8: the post-install hook did not run"

# 12: a second run is a local hit.
run_recipe "$FIXTURE_SCRIPT" -DFIXTURE_SOURCE="$SCRATCH/repos/fixture" \
	|| { show_err; fail "12: the second run failed"; }
grep -F 'local hit' "$SCRATCH/run.err" > /dev/null || fail "12: the second run is not a local hit"
grep -F 'building from source' "$SCRATCH/run.err" > /dev/null && fail "12: the second run built again"

# 13: another repository URL keeps the id.
run_recipe "$FIXTURE_SCRIPT" -DFIXTURE_REPO="file://$SCRATCH/repos/fixture-mirror.git" \
	|| { show_err; fail "13: the run with another repository failed"; }
[ "$(basename "$(dirname "$(run_prefix)")")" = "$FIXTURE_ID" ] \
	|| fail "13: another repository URL changed the id"

# 13: a change of the CMake arguments changes the id.
FIXTURE_EXTRA_ARG=-DFIXTURE_UNUSED=ON run_recipe "$FIXTURE_SCRIPT" \
	-DFIXTURE_SOURCE="$SCRATCH/repos/fixture" \
	|| { show_err; fail "13: the run with another argument failed"; }
[ "$(basename "$(dirname "$(run_prefix)")")" != "$FIXTURE_ID" ] \
	|| fail "13: a change of DEP_CMAKE_ARGS kept the id"

# 2: a build by a fetch of the repository, in a new store.
export TAU_SHARED_PREFIX="$SCRATCH/shared-fetch"
run_recipe "$FIXTURE_SCRIPT" || { show_err; fail "2: the build by a fetch failed"; }
grep -F 'building from source' "$SCRATCH/run.err" > /dev/null || fail "2: the fetch run did not build"
[ "$(basename "$(dirname "$(run_prefix)")")" = "$FIXTURE_ID" ] \
	|| fail "2: the fetch build has another id than the local source build"

# 9: a patch hook that fails.
export TAU_SHARED_PREFIX="$SCRATCH/shared-patch"
FIXTURE_PATCH=fail run_recipe "$FIXTURE_SCRIPT" && fail "9: a failed patch hook passed"
grep -F 'dep-fixture: patch hook failed' "$SCRATCH/run.err" > /dev/null \
	|| fail "9: no patch hook message"
[ "$(folder_count fixture)" -eq 0 ] || fail "9: the store has a folder after a failed patch hook"

# 10: a check path that the install does not make.
FIXTURE_CHECK_EXTRA=include/missing.h run_recipe "$FIXTURE_SCRIPT" \
	&& fail "10: a missing check file passed"
grep -F 'dep-fixture: the install has no include/missing.h' "$SCRATCH/run.err" > /dev/null \
	|| fail "10: the message does not name the missing file"
[ "$(folder_count fixture)" -eq 0 ] || fail "10: the store has a folder after a failed check"

# 11: a short commit id.
run_recipe "$FIXTURE_SCRIPT" -DFIXTURE_COMMIT=abc123
rc=$?
[ "$rc" -eq 2 ] || fail "11: a short commit id exits with ${rc}, not 2"
grep -F "FIXTURE_COMMIT must be 40 lowercase hex characters, got 'abc123'" "$SCRATCH/run.err" \
	> /dev/null || fail "11: no commit id message"

# 14: a package with one dependency.
export TAU_SHARED_PREFIX="$SCRATCH/shared-deps"
run_recipe "$DEPENDENT_SCRIPT" || { show_err; fail "14: the build with a dependency failed"; }
PREFIX="$(run_prefix)"
for f in lib/libdependent.a include/dependent.h share/licenses/dependent/LICENSE; do
	[ -f "$PREFIX/$f" ] || fail "14: the package has no ${f}"
done
for field in '"deps" : "fixture"' "\"fixture_package_id\" : \"$FIXTURE_ID\""; do
	grep -F "$field" "$PREFIX/../manifest.json" > /dev/null \
		|| fail "14: the manifest has no ${field}"
done

# 15: a package with one dependency on a toolchain target.
# cross_case <label> <target> <compiler> <toolchain file>
cross_case() {
	local label="$1" target="$2" cc="$3" toolchain="$4" prefix field f fixture_id
	run_recipe "$RECIPES/$target/dependent.sh" -DTAU_DEP_CC="$cc" \
		-DTAU_DEP_TARGET="$target" -DTAU_DEP_TOOLCHAIN="$toolchain" \
		|| { show_err; fail "15: ${label}: the build with a dependency failed"; }
	prefix="$(run_prefix)"
	CROSS_ID="$(basename "$(dirname "$prefix")")"
	for f in lib/libdependent.a include/dependent.h share/licenses/dependent/LICENSE; do
		[ -f "$prefix/$f" ] || fail "15: ${label}: the package has no ${f}"
	done
	run_recipe "$RECIPES/$target/fixture.sh" -DTAU_DEP_CC="$cc" -DTAU_DEP_MODE=id \
		-DTAU_DEP_TARGET="$target" -DTAU_DEP_TOOLCHAIN="$toolchain" \
		|| { show_err; fail "15: ${label}: the identity probe of the dependency failed"; }
	fixture_id="$(basename "$(dirname "$(run_prefix)")")"
	for field in "\"target\" : \"$target\"" '"deps" : "fixture"' \
			"\"fixture_package_id\" : \"$fixture_id\""; do
		grep -F "$field" "$prefix/../manifest.json" > /dev/null \
			|| fail "15: ${label}: the manifest has no ${field}"
	done
}
MINGW_CC="$(command -v x86_64-w64-mingw32-gcc 2> /dev/null)"
if [ "$(dep_host_os)" = linux ] && [ -n "$MINGW_CC" ]; then
	export TAU_SHARED_PREFIX="$SCRATCH/shared-mingw"
	cross_case mingw windows-x86_64-mingw "$MINGW_CC" "$PARSER_ROOT/cmake/mingw-w64-x86_64.cmake"
	mingw_id="$CROSS_ID"

	# The dependency prefix has a space.
	spaced="$SCRATCH/with space/store"
	mkdir -p "$spaced"
	cp -R "$TAU_SHARED_PREFIX/store/fixture" "$spaced/" || fail "15: cannot copy the dependency"
	spaced_prefix="$(find "$spaced/fixture" -mindepth 2 -maxdepth 2 -type d -name prefix)"
	[ -d "$spaced_prefix" ] || fail "15: no single dependency prefix with a space"
	printf '#!/bin/bash\necho "dep-fixture: package prefix: %s"\n' "$spaced_prefix" \
		> "$SCRATCH/spaced-fixture.sh"
	export TAU_SHARED_PREFIX="$SCRATCH/shared-mingw-space"
	DEPENDENT_DEP_SCRIPT="$SCRATCH/spaced-fixture.sh" cross_case "mingw, a prefix with a space" \
		windows-x86_64-mingw "$MINGW_CC" "$PARSER_ROOT/cmake/mingw-w64-x86_64.cmake"

	# A relative toolchain path starts at the working folder of the caller.
	export TAU_SHARED_PREFIX="$SCRATCH/shared-mingw-relative"
	cd "$PARSER_ROOT/cmake" || fail "15: no cmake folder"
	cross_case "mingw, a relative toolchain path" \
		windows-x86_64-mingw "$MINGW_CC" mingw-w64-x86_64.cmake
	cd "$OLDPWD" || fail "15: cannot leave the cmake folder"
	[ "$CROSS_ID" = "$mingw_id" ] || fail "15: a relative toolchain path changed the id"
else
	echo "dep-cmake-package self-check: case 15 skipped for MinGW: no x86_64-w64-mingw32-gcc on a Linux host"
fi
if [ "$(dep_host_os)" = linux ] && [ -x "$EMSCRIPTEN_DIR/emcc" ]; then
	export TAU_SHARED_PREFIX="$SCRATCH/shared-wasm"
	cross_case wasm32 wasm32-emscripten "$EMSCRIPTEN_DIR/emcc" \
		"$EMSCRIPTEN_DIR/cmake/Modules/Platform/Emscripten.cmake"
else
	echo "dep-cmake-package self-check: case 15 skipped for wasm32: no emsdk on a Linux host"
fi

# 16: dep_resolve_package gives the prefix of a direct recipe run, and
# parser-sdk.sh has no copy of it.
export TAU_SHARED_PREFIX="$SCRATCH/shared-deps"
run_recipe "$FIXTURE_SCRIPT" -DTAU_DEP_TARGET="$HOST_TARGET" \
	|| { show_err; fail "16: the direct recipe run failed"; }
direct="$(run_prefix)"
resolved="$(dep_resolve_package "$FIXTURE_SCRIPT" producer 1 "$CC_PATH" "" "" "" \
	"$HOST_TARGET" "" 2> /dev/null)" || fail "16: dep_resolve_package failed"
[ -n "$resolved" ] && [ "$resolved" = "$direct" ] \
	|| fail "16: dep_resolve_package gives '${resolved}', the recipe gives '${direct}'"
sdk_recipe="$PARSER_ROOT/scripts/dep/common/parser-sdk.sh"
! grep -E '_dep_parser_resolve_dep|package prefix: //p' "$sdk_recipe" > /dev/null \
	|| fail "16: parser-sdk.sh has its own resolve function"
[ "$(grep -c 'dep_resolve_package "\$' "$sdk_recipe")" -eq 5 ] \
	|| fail "16: parser-sdk.sh does not resolve its 5 packages with dep_resolve_package"

# 17: a change of the C compiler alone changes the id of a c cxx recipe.
CXX_PATH="$(command -v c++.exe 2> /dev/null || command -v c++ 2> /dev/null)"
if [ -n "$CXX_PATH" ]; then
	if command -v cygpath > /dev/null 2>&1; then
		CXX_PATH="$(cygpath -m "$CXX_PATH")" || fail "cannot convert the C++ compiler path"
	fi
	[ -f "$CXX_PATH" ] || fail "the C++ compiler file does not exist: ${CXX_PATH}"
	export TAU_SHARED_PREFIX="$SCRATCH/shared-langs"
	CC_WRAP="$SCRATCH/bin/cc-wrap"
	mkdir -p "$SCRATCH/bin"
	printf '%s\n' '#!/bin/bash' \
		'[ "${1:-}" = --version ] && { echo "cc-wrap 1.0"; exit 0; }' \
		"exec \"$CC_PATH\" \"\$@\"" > "$CC_WRAP"
	chmod +x "$CC_WRAP"
	FIXTURE_LANGS="c cxx" run_recipe "$FIXTURE_SCRIPT" -DTAU_DEP_CXX="$CXX_PATH" \
		-DFIXTURE_SOURCE="$SCRATCH/repos/fixture" \
		|| { show_err; fail "17: the c cxx build failed"; }
	cc_id="$(basename "$(dirname "$(run_prefix)")")"
	FIXTURE_LANGS="c cxx" run_recipe "$FIXTURE_SCRIPT" -DTAU_DEP_MODE=id \
		-DTAU_DEP_CXX="$CXX_PATH" -DFIXTURE_SOURCE="$SCRATCH/repos/fixture" \
		|| { show_err; fail "17: the identity probe failed"; }
	[ "$(basename "$(dirname "$(run_prefix)")")" = "$cc_id" ] \
		|| fail "17: the identity probe differs from the build"
	# Native CMake cannot execute a Bash compiler wrapper on Windows.
	FIXTURE_LANGS="c cxx" run_recipe "$FIXTURE_SCRIPT" -DTAU_DEP_MODE=id -DTAU_DEP_CXX="$CXX_PATH" \
		-DTAU_DEP_CC="$CC_WRAP" -DFIXTURE_SOURCE="$SCRATCH/repos/fixture" \
		|| { show_err; fail "17: the c cxx build with another C compiler failed"; }
	wrap_id="$(basename "$(dirname "$(run_prefix)")")"
	[ -n "$cc_id" ] && [ "$cc_id" != "$wrap_id" ] \
		|| fail "17: a change of the C compiler kept the id of a c cxx recipe"
fi

# 18: a compiler cache and its log inside the parser tree do not move the tree
# hash, and a source file still does.
declare -F _dep_parser_cache_paths > /dev/null || fail "18: no _dep_parser_cache_paths in devrc"
eval "$(sed -n '/^_dep_parser_tree_hash() {/,/^}/p' "$PARSER_ROOT/scripts/dep/common/parser-sdk.sh")"
declare -F _dep_parser_tree_hash > /dev/null || fail "18: no _dep_parser_tree_hash in parser-sdk.sh"
tree="$SCRATCH/tree"
mkdir -p "$tree/src" "$tree/ccache/a"
printf 'int x;\n' > "$tree/src/x.cpp"
printf 'one\n' > "$tree/ccache/a/entry"
tree_hash() {
	CCACHE_DIR="$tree/ccache" CCACHE_LOGFILE="$tree/ccache.log" \
		_dep_parser_tree_hash "$tree" 2> /dev/null
}
first="$(tree_hash)" || fail "18: the tree hash failed"
printf 'two\n' > "$tree/ccache/a/other"
printf 'log\n' > "$tree/ccache.log"
[ "$(tree_hash)" = "$first" ] || fail "18: the compiler cache moved the tree hash"
[ "$(_dep_parser_tree_hash "$tree" 2> /dev/null)" != "$first" ] \
	|| fail "18: without CCACHE_DIR the cache files do not count"
printf 'int y;\n' >> "$tree/src/x.cpp"
[ "$(tree_hash)" != "$first" ] || fail "18: a source change kept the tree hash"

# 19: the same for the tree hash of the wasm package. That hash uses the NUL
# options of GNU sort, grep and xargs, so a host without them skips the case.
if printf 'a\0' | LC_ALL=C sort -z 2> /dev/null | grep -zvE '^b$' 2> /dev/null \
		| xargs -0 -r printf '%s' 2> /dev/null | grep -qx a; then
	eval "$(sed -n '/^_dep_parser_wasm_tree_hash() {/,/^}/p' \
		"$PARSER_ROOT/scripts/dep/common/parser-wasm.sh")"
	declare -F _dep_parser_wasm_tree_hash > /dev/null \
		|| fail "19: no _dep_parser_wasm_tree_hash in parser-wasm.sh"
	tree="$SCRATCH/wasm-tree"
	mkdir -p "$tree/src" "$tree/ccache/a"
	printf 'int x;\n' > "$tree/src/x.cpp"
	printf 'one\n' > "$tree/ccache/a/entry"
	wasm_hash() {
		CCACHE_DIR="$tree/ccache" CCACHE_LOGFILE="$tree/ccache.log" \
			_dep_parser_wasm_tree_hash "$tree" 2> /dev/null
	}
	first="$(wasm_hash)" || fail "19: the wasm tree hash failed"
	printf 'two\n' > "$tree/ccache/a/other"
	printf 'log\n' > "$tree/ccache.log"
	[ "$(wasm_hash)" = "$first" ] || fail "19: the compiler cache moved the wasm tree hash"
	[ "$(_dep_parser_wasm_tree_hash "$tree" 2> /dev/null)" != "$first" ] \
		|| fail "19: without CCACHE_DIR the cache files do not count"
	printf 'int y;\n' >> "$tree/src/x.cpp"
	[ "$(wasm_hash)" != "$first" ] || fail "19: a source change kept the wasm tree hash"
else
	echo "dep-cmake-package self-check: case 19 skipped: no NUL options in sort, grep or xargs"
fi

echo "dep-cmake-package self-check: passed"
