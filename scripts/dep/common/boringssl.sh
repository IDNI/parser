#!/bin/bash
# Native consumers share one static BoringSSL package. The browser uses
# libcrypto only, because its WebSocket API supplies TLS.

set -u

DEV_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
source "${DEV_ROOT}/scripts/devrc"

DEP_RECIPE_COMMON="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
BORINGSSL_DEFAULT_REPO="https://boringssl.googlesource.com/boringssl"
# The tag 0.20261105.0.
BORINGSSL_DEFAULT_COMMIT="3dc4b63808921e914a3fb1fa61869abc3938781b"

# A target file sets these before it sources this file.
DEP_BORINGSSL_TARGETS="${DEP_BORINGSSL_TARGETS:-crypto ssl}"
DEP_BORINGSSL_LIBS="${DEP_BORINGSSL_LIBS:-libcrypto.a libssl.a}"
DEP_BORINGSSL_TARGET_ARGS="${DEP_BORINGSSL_TARGET_ARGS:-}"

_dep_boringssl_field_block() {
	{
		printf '%s\n' \
			"dep=boringssl" \
			"target=${DEP_BORINGSSL_TARGET}" \
			"repo=${BORINGSSL_DEFAULT_REPO}" \
			"commit=${BORINGSSL_COMMIT}" \
			"build_targets=${DEP_BORINGSSL_TARGETS}" \
			"libs=${DEP_BORINGSSL_LIBS}"
		dep_common_fields || return 1
		printf '%s\n' \
			"provenance.source=${BORINGSSL_SOURCE:-${BORINGSSL_REPO}}" \
			"configure_args=${_DEP_BORINGSSL_CONFIGURE_ARGS[*]}" \
			"cflags=${DEP_BORINGSSL_CFLAGS}" \
			"cxxflags=${DEP_BORINGSSL_CXXFLAGS}" \
			"cmake_path=${DEP_BORINGSSL_CMAKE}" \
			"cmake_version=$("$DEP_BORINGSSL_CMAKE" --version | head -n 1)" \
			"generator=Ninja" \
			"ninja_path=${DEP_BORINGSSL_NINJA}" \
			"ninja_version=$("$DEP_BORINGSSL_NINJA" --version)" \
			"compiler_id=$(dep_compiler_id "$DEP_BORINGSSL_CC")" \
			"compiler_version=$(dep_compiler_version "$DEP_BORINGSSL_CC")" \
			"target_triple=$(dep_compiler_triple "$DEP_BORINGSSL_CC" "$DEP_BORINGSSL_TARGET")"
		dep_common_host_fields
		printf '%s\n' \
			"build_type=Release" \
			"pic=ON" \
			"lto=OFF" \
			"sanitizer=OFF" \
			"deps=none"
	}
}

# Producer callback. $1 is the staging prefix. The source and build trees live
# beside it, outside the package prefix, and are removed before success.
_dep_boringssl_producer() {
	local staging_prefix="$1"
	local staging work src build lib prefix_map=""
	staging="$(dirname "$staging_prefix")"
	work="${staging}/work"
	src="${work}/boringssl"
	build="${work}/build"
	rm -rf "$work"
	mkdir -p "$work" "$staging_prefix"
	dep_fetch_commit dep-boringssl "$src" "$BORINGSSL_REPO" "$BORINGSSL_COMMIT" "$BORINGSSL_SOURCE" \
		|| { echo "dep-boringssl: fetch failed" >&2; rm -rf "$work"; return 1; }
	# The work tree is random per build, so the map stays out of the identity.
	if ! dep_compiler_takes_msvc_options "$DEP_BORINGSSL_CC"; then
		prefix_map="-ffile-prefix-map=${src}=boringssl-src -ffile-prefix-map=${build}=boringssl-build"
	fi
	# shellcheck disable=SC2086 # the target arguments split into words
	env -u CPPFLAGS -u CXXFLAGS -u CFLAGS -u LDFLAGS -u ASFLAGS \
		"$DEP_BORINGSSL_CMAKE" -S "$src" -B "$build" \
		"$(dep_cmake_no_unused_cli "$DEP_BORINGSSL_CMAKE")" \
		"${_DEP_BORINGSSL_CONFIGURE_ARGS[@]}" \
		${_DEP_BORINGSSL_TOOLCHAIN_ARGS[@]+"${_DEP_BORINGSSL_TOOLCHAIN_ARGS[@]}"} \
		-DCMAKE_C_COMPILER="$DEP_BORINGSSL_CC" \
		-DCMAKE_CXX_COMPILER="$DEP_BORINGSSL_CXX" \
		-DCMAKE_C_FLAGS="${DEP_BORINGSSL_CFLAGS}${prefix_map:+ ${prefix_map}}" \
		-DCMAKE_CXX_FLAGS="${DEP_BORINGSSL_CXXFLAGS}${prefix_map:+ ${prefix_map}}" \
		-DCMAKE_ASM_FLAGS="${prefix_map}" \
		|| { echo "dep-boringssl: configure failed" >&2; rm -rf "$work"; return 1; }
	# shellcheck disable=SC2086 # the target list splits into words
	env -u CPPFLAGS -u CXXFLAGS -u CFLAGS -u LDFLAGS -u ASFLAGS \
		"$DEP_BORINGSSL_CMAKE" --build "$build" --target $DEP_BORINGSSL_TARGETS \
		-- -j "$BORINGSSL_JOBS" \
		|| { echo "dep-boringssl: build failed" >&2; rm -rf "$work"; return 1; }
	mkdir -p "$staging_prefix/lib" "$staging_prefix/include/openssl" \
		"$staging_prefix/share/licenses/boringssl/fiat"
	for lib in $DEP_BORINGSSL_LIBS; do
		cp "${build}/${lib}" "$staging_prefix/lib/" \
			|| { echo "dep-boringssl: no ${lib} in ${build}" >&2; rm -rf "$work"; return 1; }
	done
	# libpki is not built, so its headers in include/openssl/pki stay out.
	cp "${src}"/include/openssl/*.h "$staging_prefix/include/openssl/" \
		&& cp "${src}/LICENSE" "$staging_prefix/share/licenses/boringssl/" \
		&& cp "${src}/third_party/fiat/LICENSE" "${src}/third_party/fiat/AUTHORS" \
			"$staging_prefix/share/licenses/boringssl/fiat/" \
		|| { echo "dep-boringssl: install failed" >&2; rm -rf "$work"; return 1; }
	if dep_compiler_takes_msvc_options "$DEP_BORINGSSL_CC"; then
		dep_scrub_baked_paths "$staging_prefix/lib" -- "$src" "$build" "$work" \
			"$staging" "$staging_prefix" \
			|| { echo "dep-boringssl: cannot rewrite the baked paths" >&2; rm -rf "$work"; return 1; }
	fi
	rm -rf "$work"
	return 0
}

dep_entry "$@"

dep_require_file_target boringssl
DEP_BORINGSSL_TARGET="${DEP_TARGET:-$(dep_host_target)}"
dep_require_target_host dep-boringssl "$DEP_BORINGSSL_TARGET"

mode="$(dep_var TAU_DEP_MODE producer)"
case "$mode" in
	producer|consumer) ;;
	*)
		echo "dep-boringssl: -DTAU_DEP_MODE must be producer or consumer, got '${mode}'" >&2
		exit 2
		;;
esac

BORINGSSL_REPO="$(dep_var BORINGSSL_REPO "$BORINGSSL_DEFAULT_REPO")"
BORINGSSL_COMMIT="$(dep_var BORINGSSL_COMMIT "$BORINGSSL_DEFAULT_COMMIT")"
dep_require_commit dep-boringssl BORINGSSL_COMMIT "$BORINGSSL_COMMIT" || exit 2
BORINGSSL_SOURCE="$(dep_var BORINGSSL_SOURCE "")"
BORINGSSL_JOBS="$(dep_jobs)"

DEP_BORINGSSL_CMAKE="$(command -v "${CMAKE:-cmake}")" \
	|| { echo "dep-boringssl: cmake not found" >&2; exit 2; }
DEP_BORINGSSL_NINJA="$(command -v ninja)" \
	|| { echo "dep-boringssl: ninja not found" >&2; exit 2; }
DEP_BORINGSSL_CC="$(dep_var TAU_DEP_CC "")"
DEP_BORINGSSL_CXX="$(dep_var TAU_DEP_CXX "")"
if [ -z "$DEP_BORINGSSL_CC" ] || [ -z "$DEP_BORINGSSL_CXX" ]; then
	echo "dep-boringssl: no compiler. Pass -DTAU_DEP_CC and -DTAU_DEP_CXX" >&2
	exit 2
fi
DEP_BORINGSSL_CFLAGS="$(dep_var TAU_DEP_CFLAGS "")"
DEP_BORINGSSL_CXXFLAGS="$(dep_var TAU_DEP_CXXFLAGS "")"
DEP_BORINGSSL_TOOLCHAIN="$(dep_var TAU_DEP_TOOLCHAIN "")"
_DEP_BORINGSSL_TOOLCHAIN_ARGS=()
if dep_target_needs_toolchain "$DEP_BORINGSSL_TARGET"; then
	if [ -z "$DEP_BORINGSSL_TOOLCHAIN" ]; then
		echo "dep-boringssl: ${DEP_BORINGSSL_TARGET} needs -DTAU_DEP_TOOLCHAIN" >&2
		exit 2
	fi
	_DEP_BORINGSSL_TOOLCHAIN_ARGS=(-DCMAKE_TOOLCHAIN_FILE="$DEP_BORINGSSL_TOOLCHAIN")
fi

# BoringSSL always adds -ggdb. The release flags come after it, so -g0 keeps
# the debug data, and the build paths in it, out of the libraries.
_DEP_BORINGSSL_RELEASE_ARGS=()
if ! dep_compiler_takes_msvc_options "$DEP_BORINGSSL_CC"; then
	_DEP_BORINGSSL_RELEASE_ARGS=(-DCMAKE_C_FLAGS_RELEASE="-O3 -DNDEBUG -g0"
		-DCMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG -g0")
fi
# shellcheck disable=SC2206 # the target arguments split into words
_DEP_BORINGSSL_CONFIGURE_ARGS=(
	-G Ninja
	-DCMAKE_BUILD_TYPE=Release
	-DBUILD_SHARED_LIBS=OFF
	-DBUILD_TESTING=OFF
	-DGO_EXECUTABLE=GO_EXECUTABLE-NOTFOUND
	-DCMAKE_POSITION_INDEPENDENT_CODE=ON
	-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF
	${_DEP_BORINGSSL_RELEASE_ARGS[@]+"${_DEP_BORINGSSL_RELEASE_ARGS[@]}"}
	$DEP_BORINGSSL_TARGET_ARGS
)

block="$(_dep_boringssl_field_block)" || {
	echo "dep-boringssl: cannot build the identity field block" >&2
	exit 1
}

out=""
if ! dep_ensure out "$mode" boringssl "$block" _dep_boringssl_producer; then
	echo "dep-boringssl: ${mode} failed" >&2
	exit 1
fi

echo "dep-boringssl: package prefix: ${out}"
