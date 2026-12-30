#!/bin/bash
# A static Argon2 library of the reference implementation. Each target builds
# the same portable C code, so each target gives the same hash bytes.

set -u

DEV_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
source "${DEV_ROOT}/scripts/devrc"

DEP_RECIPE_COMMON="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
ARGON2_DEFAULT_REPO="https://github.com/P-H-C/phc-winner-argon2"
# The tag 20190702.
ARGON2_DEFAULT_COMMIT="62358ba2123abd17fccf2a108a301d4b52c01a7c"

# A target file sets these before it sources this file.
DEP_ARGON2_LIB="${DEP_ARGON2_LIB:-libargon2.a}"

# ref.c is the portable fill of the memory blocks, and opt.c is the SSE fill.
# thread.c stays out, because ARGON2_NO_THREADS fills the lanes one by one.
DEP_ARGON2_SOURCES="src/argon2.c src/core.c src/encoding.c src/ref.c src/blake2/blake2b.c"
DEP_ARGON2_KAT_FILES="argon2id argon2id_v16"

# The project of the library. GENKAT builds genkat, which prints the blocks
# of the known answer tests.
_dep_argon2_cmake_project() {
	cat <<-'EOF'
	cmake_minimum_required(VERSION 3.16)
	project(argon2 C)
	set(CMAKE_C_STANDARD 90)
	set(CMAKE_C_EXTENSIONS OFF)
	set(ARGON2_SOURCE "" CACHE PATH "The phc-winner-argon2 source tree")
	set(ARGON2_SOURCES "" CACHE STRING "The library sources in ARGON2_SOURCE")
	option(ARGON2_GENKAT "Build genkat" OFF)
	list(TRANSFORM ARGON2_SOURCES PREPEND "${ARGON2_SOURCE}/")
	# With _MSC_VER, argon2.h exports its API from each DLL that links the
	# library. Only A2_VISCTL turns this off.
	if(MSVC)
		add_compile_definitions(A2_VISCTL)
	endif()
	# A2_VISCTL needs __attribute__, which cl does not have. clang-cl has it,
	# and its own headers use it.
	if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
		file(WRITE "${CMAKE_BINARY_DIR}/no_attribute.h"
			"#define __attribute__(x)\n")
		add_compile_options("/FI${CMAKE_BINARY_DIR}/no_attribute.h")
	endif()
	add_library(argon2 STATIC ${ARGON2_SOURCES})
	target_include_directories(argon2 PRIVATE
		"${ARGON2_SOURCE}/include" "${ARGON2_SOURCE}/src")
	target_compile_definitions(argon2 PRIVATE ARGON2_NO_THREADS)
	if(ARGON2_GENKAT)
		add_executable(genkat ${ARGON2_SOURCES} "${ARGON2_SOURCE}/src/genkat.c")
		target_include_directories(genkat PRIVATE
			"${ARGON2_SOURCE}/include" "${ARGON2_SOURCE}/src")
		target_compile_definitions(genkat PRIVATE ARGON2_NO_THREADS GENKAT)
	endif()
	EOF
}

_dep_argon2_field_block() {
	{
		printf '%s\n' \
			"dep=argon2" \
			"target=${DEP_ARGON2_TARGET}" \
			"repo=${ARGON2_DEFAULT_REPO}" \
			"commit=${ARGON2_COMMIT}" \
			"sources=${DEP_ARGON2_SOURCES}" \
			"libs=${DEP_ARGON2_LIB}"
		dep_common_fields || return 1
		printf '%s\n' \
			"provenance.source=${ARGON2_SOURCE:-${ARGON2_REPO}}" \
			"configure_args=${_DEP_ARGON2_CONFIGURE_ARGS[*]}" \
			"cflags=${DEP_ARGON2_CFLAGS}" \
			"cmake_path=${DEP_ARGON2_CMAKE}" \
			"cmake_version=$("$DEP_ARGON2_CMAKE" --version | head -n 1)" \
			"generator=Ninja" \
			"ninja_path=${DEP_ARGON2_NINJA}" \
			"ninja_version=$("$DEP_ARGON2_NINJA" --version)" \
			"compiler_id=$(dep_compiler_id "$DEP_ARGON2_CC")" \
			"compiler_version=$(dep_compiler_version "$DEP_ARGON2_CC")" \
			"target_triple=$(dep_compiler_triple "$DEP_ARGON2_CC" "$DEP_ARGON2_TARGET")"
		dep_common_host_fields
		printf '%s\n' \
			"build_type=Release" \
			"pic=ON" \
			"lto=OFF" \
			"sanitizer=OFF" \
			"deps=none"
	}
}

# Run genkat for Argon2id and compare its output with each known answer file.
# Windows writes CRLF to stdout, and the files have LF.
_dep_argon2_check_kats() {
	local src="$1" build="$2" genkat kat version out
	genkat="${build}/genkat"
	[ -x "$genkat" ] || genkat="${build}/genkat.exe"
	for kat in $DEP_ARGON2_KAT_FILES; do
		version=19
		[ "$kat" = "argon2id_v16" ] && version=16
		out="${build}/${kat}.out"
		"$genkat" id "$version" > "$out" \
			|| { echo "dep-argon2: genkat id ${version} failed" >&2; return 1; }
		if ! tr -d '\r' < "$out" | cmp -s - "${src}/kats/${kat}"; then
			echo "dep-argon2: genkat id ${version} differs from kats/${kat}" >&2
			return 1
		fi
		dep_note "dep-argon2: kats/${kat} OK"
	done
	return 0
}

# An /EXPORT directive in the library exports the symbol from each DLL that
# links it. The directives are plain text in the .drectve sections.
_dep_argon2_check_no_exports() {
	local lib="$1" rc=0
	grep -a -i -q '[/-]export:' "$lib" || rc=$?
	case "$rc" in
		1) dep_note "dep-argon2: no /EXPORT directive in ${DEP_ARGON2_LIB}" ;;
		0) echo "dep-argon2: ${DEP_ARGON2_LIB} holds an /EXPORT directive" >&2
			return 1 ;;
		*) echo "dep-argon2: cannot read ${lib}" >&2
			return 1 ;;
	esac
}

# Producer callback. $1 is the staging prefix. The source and build trees live
# beside it, outside the package prefix, and are removed before success.
_dep_argon2_producer() {
	local staging_prefix="$1"
	local staging work src project build prefix_map="" targets=(argon2) genkat=OFF
	staging="$(dirname "$staging_prefix")"
	work="${staging}/work"
	src="${work}/argon2"
	project="${work}/project"
	build="${work}/build"
	rm -rf "$work"
	mkdir -p "$work" "$project" "$staging_prefix"
	dep_fetch_commit dep-argon2 "$src" "$ARGON2_REPO" "$ARGON2_COMMIT" "$ARGON2_SOURCE" \
		|| { echo "dep-argon2: fetch failed" >&2; rm -rf "$work"; return 1; }
	_dep_argon2_cmake_project > "${project}/CMakeLists.txt" \
		|| { echo "dep-argon2: cannot write the project" >&2; rm -rf "$work"; return 1; }
	# The work tree is random per build, so the map stays out of the identity.
	if ! dep_compiler_takes_msvc_options "$DEP_ARGON2_CC"; then
		prefix_map="-ffile-prefix-map=${src}=argon2-src -ffile-prefix-map=${build}=argon2-build"
	fi
	if [ "$DEP_ARGON2_RUN_KATS" = ON ]; then
		genkat=ON
		targets+=(genkat)
	fi
	env -u CPPFLAGS -u CFLAGS -u LDFLAGS \
		"$DEP_ARGON2_CMAKE" -S "$project" -B "$build" \
		"$(dep_cmake_no_unused_cli "$DEP_ARGON2_CMAKE")" \
		"${_DEP_ARGON2_CONFIGURE_ARGS[@]}" \
		${_DEP_ARGON2_TOOLCHAIN_ARGS[@]+"${_DEP_ARGON2_TOOLCHAIN_ARGS[@]}"} \
		-DCMAKE_C_COMPILER="$DEP_ARGON2_CC" \
		-DCMAKE_C_FLAGS="${DEP_ARGON2_CFLAGS}${prefix_map:+ ${prefix_map}}" \
		-DARGON2_SOURCE="$src" \
		-DARGON2_SOURCES="${DEP_ARGON2_SOURCES// /;}" \
		-DARGON2_GENKAT="$genkat" \
		|| { echo "dep-argon2: configure failed" >&2; rm -rf "$work"; return 1; }
	env -u CPPFLAGS -u CFLAGS -u LDFLAGS \
		"$DEP_ARGON2_CMAKE" --build "$build" --target "${targets[@]}" \
		-- -j "$ARGON2_JOBS" \
		|| { echo "dep-argon2: build failed" >&2; rm -rf "$work"; return 1; }
	if [ "$genkat" = ON ]; then
		_dep_argon2_check_kats "$src" "$build" || { rm -rf "$work"; return 1; }
	else
		dep_note "dep-argon2: ${DEP_ARGON2_TARGET} is a cross build: no known answer tests"
	fi
	if dep_compiler_takes_msvc_options "$DEP_ARGON2_CC"; then
		_dep_argon2_check_no_exports "${build}/${DEP_ARGON2_LIB}" \
			|| { rm -rf "$work"; return 1; }
	fi
	mkdir -p "$staging_prefix/lib" "$staging_prefix/include" \
		"$staging_prefix/share/licenses/argon2"
	cp "${build}/${DEP_ARGON2_LIB}" "$staging_prefix/lib/" \
		|| { echo "dep-argon2: no ${DEP_ARGON2_LIB} in ${build}" >&2; rm -rf "$work"; return 1; }
	cp "${src}/include/argon2.h" "$staging_prefix/include/" \
		&& cp "${src}/LICENSE" "$staging_prefix/share/licenses/argon2/" \
		|| { echo "dep-argon2: install failed" >&2; rm -rf "$work"; return 1; }
	# AddressSanitizer keeps the source path that the compiler gets, and
	# -ffile-prefix-map does not change it. MSVC has no such map.
	dep_scrub_baked_paths "$staging_prefix/lib" -- "$src" "$build" "$work" \
		"$staging" "$staging_prefix" \
		|| { echo "dep-argon2: cannot rewrite the baked paths" >&2; rm -rf "$work"; return 1; }
	rm -rf "$work"
	return 0
}

dep_entry "$@"

dep_require_file_target argon2
DEP_ARGON2_TARGET="${DEP_TARGET:-$(dep_host_target)}"
dep_require_target_host dep-argon2 "$DEP_ARGON2_TARGET"

mode="$(dep_var TAU_DEP_MODE producer)"
dep_require_mode dep-argon2 "$mode" || exit 2

ARGON2_REPO="$(dep_var ARGON2_REPO "$ARGON2_DEFAULT_REPO")"
ARGON2_COMMIT="$(dep_var ARGON2_COMMIT "$ARGON2_DEFAULT_COMMIT")"
dep_require_commit dep-argon2 ARGON2_COMMIT "$ARGON2_COMMIT" || exit 2
ARGON2_SOURCE="$(dep_var ARGON2_SOURCE "")"
ARGON2_JOBS="$(dep_jobs)"

DEP_ARGON2_CMAKE="$(command -v "${CMAKE:-cmake}")" \
	|| { echo "dep-argon2: cmake not found" >&2; exit 2; }
DEP_ARGON2_NINJA="$(command -v ninja)" \
	|| { echo "dep-argon2: ninja not found" >&2; exit 2; }
DEP_ARGON2_CC="$(dep_var TAU_DEP_CC "")"
if [ -z "$DEP_ARGON2_CC" ]; then
	echo "dep-argon2: no compiler. Pass -DTAU_DEP_CC" >&2
	exit 2
fi
DEP_ARGON2_CFLAGS="$(dep_var TAU_DEP_CFLAGS "")"
DEP_ARGON2_TOOLCHAIN="$(dep_var TAU_DEP_TOOLCHAIN "")"
_DEP_ARGON2_TOOLCHAIN_ARGS=()
# The host runs genkat only for a target with no toolchain file.
DEP_ARGON2_RUN_KATS=ON
if dep_target_needs_toolchain "$DEP_ARGON2_TARGET"; then
	if [ -z "$DEP_ARGON2_TOOLCHAIN" ]; then
		echo "dep-argon2: ${DEP_ARGON2_TARGET} needs -DTAU_DEP_TOOLCHAIN" >&2
		exit 2
	fi
	_DEP_ARGON2_TOOLCHAIN_ARGS=(-DCMAKE_TOOLCHAIN_FILE="$DEP_ARGON2_TOOLCHAIN")
	DEP_ARGON2_RUN_KATS=OFF
fi

# -g0 keeps the debug data, and the build paths in it, out of the library.
_DEP_ARGON2_RELEASE_ARGS=()
if ! dep_compiler_takes_msvc_options "$DEP_ARGON2_CC"; then
	_DEP_ARGON2_RELEASE_ARGS=(-DCMAKE_C_FLAGS_RELEASE="-O3 -DNDEBUG -g0")
fi
_DEP_ARGON2_CONFIGURE_ARGS=(
	-G Ninja
	-DCMAKE_BUILD_TYPE=Release
	-DBUILD_SHARED_LIBS=OFF
	-DCMAKE_POSITION_INDEPENDENT_CODE=ON
	-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF
	${_DEP_ARGON2_RELEASE_ARGS[@]+"${_DEP_ARGON2_RELEASE_ARGS[@]}"}
)

block="$(_dep_argon2_field_block)" || {
	echo "dep-argon2: cannot build the identity field block" >&2
	exit 1
}

out=""
if ! dep_ensure out "$mode" argon2 "$block" _dep_argon2_producer; then
	echo "dep-argon2: ${mode} failed" >&2
	exit 1
fi

echo "dep-argon2: package prefix: ${out}"
