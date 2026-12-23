#!/bin/bash
# Build and cache the parser packages sdk and tgf in the LOCAL store. Each
# scripts/dep/<target>/parser-sdk.sh sources this file for its own target.
# The part "Parser SDK" of scripts/README.md gives the options.

set -u

DEV_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
source "${DEV_ROOT}/scripts/devrc"

DEP_RECIPE_COMMON="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
DEP_RECIPE_LICENSES="$(dirname "$DEP_RECIPE_COMMON")/parser-licenses.sh"
source "$DEP_RECIPE_LICENSES"
PARSER_SOURCE_DEFAULT="${DEV_ROOT}"

# SHA-256 over the content of every file in the parser tree, in sorted order.
# The skip set matches .dockerignore plus the stale build outputs doctest.h and
# version_license.h in the source tree, so no .git directory is needed. The
# store package gives doctest.h, so a copy in src/ is never part of the SDK.
#
# Excluded, because each is hashed into the id separately or is provenance and
# cannot change the produced bytes:
#   scripts/devrc               the publish-side driver: accepts, records, places,
#                               and points at a finished tree; provenance
#   scripts/dep/*, dep-*.sh     the narrow build module (dep-build) is
#                               helper_build_hash; a dependency producer only
#                               moves its own package id or the recorded
#                               dependency id
#   cmake/tau-manifest.cmake    the manifest writer, provenance (runs after
#   cmake/tau-store.cmake       install); the store writer likewise
#   CCACHE_DIR, CCACHE_LOGFILE  inside the tree (CI keeps them in the checkout),
#                               they change with each compile, so a later
#                               resolve would get another id
_dep_parser_tree_hash() {
	local src="$1" value digest path
	local exclude='^\./(scripts/devrc|scripts/dep-build|scripts/dep-.*\.sh|scripts/dep/.*|cmake/tau-manifest\.cmake|cmake/tau-store\.cmake)$'
	local cache_prune=()
	while IFS= read -r path; do
		cache_prune+=(-o -path "$path")
	done < <(_dep_parser_cache_paths "$src")
	if command -v sha256sum > /dev/null 2>&1; then
		digest="sha256sum"
	elif command -v shasum > /dev/null 2>&1; then
		digest="shasum -a 256"
	else
		echo "dep-parser-sdk: neither sha256sum nor shasum is available" >&2
		return 1
	fi
	# BSD tools have no -z/--zero; NUL records become newline records for the
	# sort and back for xargs, which is exact for every path without a newline.
	value="$(cd "$src" && find . \
		\( -name .git -o -name .local -o -name .claude -o -name node_modules \
			-o -name __pycache__ -o -name tau-lang -o -name build -o -name 'build-*' \
			-o -name doctest.h -o -name version_license.h -o -name '.*_history' \
			${cache_prune[@]+"${cache_prune[@]}"} \) -prune -o \
		-type f -print0 \
		| tr '\0' '\n' | grep -vE "$exclude" | LC_ALL=C sort \
		| tr '\n' '\0' | xargs -0 -n 100 $digest | dep_sha256_stdin)"
	if [ -z "$value" ]; then
		echo "dep-parser-sdk: parser tree hash is empty" >&2
		return 1
	fi
	printf '%s' "$value"
}

_dep_parser_compiler_id() {
	dep_compiler_id "$DEP_PARSER_CXX"
}

# Resolve a dependency package through its own script and print its prefix. The
# dependency mode follows ours, so a consumer run never builds a dependency.
_dep_parser_resolve_dep() {
	local script="$1" mode="$2" out
	if ! out="$(bash "$script" -DTAU_DEP_MODE="$mode" -DTAU_BUILD_JOBS="$DEP_PARSER_JOBS" \
			-DTAU_DEP_CC="$DEP_PARSER_CC" -DTAU_DEP_CXX="$DEP_PARSER_CXX" \
			-DTAU_DEP_CFLAGS="$DEP_PARSER_CFLAGS" -DTAU_DEP_CXXFLAGS="$DEP_PARSER_CXXFLAGS" \
			-DTAU_DEP_TARGET="$DEP_PARSER_TARGET" -DTAU_DEP_TOOLCHAIN="$DEP_PARSER_TOOLCHAIN")"; then
		return 1
	fi
	printf '%s\n' "$out" | sed -n 's/.*package prefix: //p' | tail -n 1
}

_dep_parser_field_block() {
	local dep="$1" ftxui_id="$2" unordered_dense_id="$3" boost_headers_id="$4"
	local boringssl_id="$5" argon2_id="$6" recipe_licenses_hash
	recipe_licenses_hash="$(dep_sha256 "$DEP_RECIPE_LICENSES")" || return 1
	{
		printf '%s\n' \
			"dep=${dep}" \
			"target=${DEP_PARSER_TARGET:-$(dep_host_target)}" \
			"parser_commit=${PARSER_COMMIT}" \
			"parser_tree_hash=${PARSER_TREE_HASH}" \
			"unicode_version=${PARSER_UNICODE_VERSION}" \
			"recipe_licenses_hash=${recipe_licenses_hash}"
		dep_common_fields || return 1
		printf '%s\n' \
			"ftxui_package_id=${ftxui_id}" \
			"unordered_dense_package_id=${unordered_dense_id}" \
			"boost_headers_package_id=${boost_headers_id}" \
			"boringssl_package_id=${boringssl_id}" \
			"argon2_package_id=${argon2_id}" \
			"configure_args=${_DEP_PARSER_CONFIGURE_ARGS[*]}" \
			"cxx_standard=${PARSER_CXX_STANDARD}" \
			"cflags=${DEP_PARSER_CFLAGS}" \
			"cxxflags=${DEP_PARSER_CXXFLAGS}" \
			"cmake_path=${DEP_PARSER_CMAKE}" \
			"cmake_version=$("$DEP_PARSER_CMAKE" --version | head -n 1)" \
			"generator=Ninja" \
			"ninja_path=${DEP_PARSER_NINJA}" \
			"ninja_version=$("$DEP_PARSER_NINJA" --version)" \
			"compiler_id=$(_dep_parser_compiler_id)" \
			"compiler_version=$(dep_compiler_version "$DEP_PARSER_CXX")" \
			"target_triple=$(dep_compiler_triple "$DEP_PARSER_CXX" "${DEP_PARSER_TARGET:-$(dep_host_target)}")"
		dep_common_host_fields
		printf '%s\n' \
			"build_type=Release" \
			"pic=ON" \
			"lto=${PARSER_LTO}" \
			"lto_fat=${PARSER_LTO_FAT_EFFECTIVE}" \
			"sanitizer=OFF" \
			"file_prefix_map=parser-src;parser-build;staging"
	}
}

# Producer callback. The arguments are the prefixes of the locals below. The
# Boost headers prefix is empty without net, the BoringSSL and Argon2
# prefixes for tgf.

# The build is out of tree, but the generated parser files land in the
# source tree, which the install reads.
_dep_parser_producer() {
	local staging_prefix="$1" ftxui_prefix="$2" unordered_dense_prefix="$3"
	local boost_headers_prefix="$4" tls_prefix="$5" argon2_prefix="$6"
	local staging work build targets component prefix_map boost_args tls_args
	local argon2_args
	staging="$(dirname "$staging_prefix")"
	work="${staging}/work"
	build="${work}/build"
	# The staging work tree depends on the store folder, so it cannot enter the
	# identity.
	# The real paths go into the compiler flags; the identity records the fixed
	# placeholder each role maps to. cl and clang-cl have no flag-encoded path
	# map, so they rely on the install-time rewrite below instead.
	prefix_map=""
	if ! dep_compiler_takes_msvc_options "$DEP_PARSER_CXX"; then
		# CMAKE_CXX_FLAGS is a command line: a path with a space needs quotes.
		prefix_map="\"-ffile-prefix-map=${build}=parser-build\" \"-ffile-prefix-map=${work}=parser-src\" \"-ffile-prefix-map=${PARSER_SOURCE}=parser-src\" \"-ffile-prefix-map=${staging_prefix}=staging\" \"-ffile-prefix-map=${staging}=staging\""
	fi
	# The staging folder name holds the id. Relative to it, the compile commands
	# of each id are equal, so the compiler cache hits after a new commit. The
	# SDK gets no base: it changes the __FILE__ strings of the Boost headers.
	local ccache_base=""
	if [ "$PARSER_PACKAGE" = "tgf" ]; then
		ccache_base="$staging"
		if command -v cygpath > /dev/null 2>&1; then
			ccache_base="$(cygpath -m "$staging")"
		fi
	fi
	rm -rf "$work"
	mkdir -p "$work"
	boost_args=()
	tls_args=()
	if [ -n "$tls_prefix" ]; then
		tls_args=("-DTAU_PARSER_BORINGSSL_PREFIX=${tls_prefix}")
	fi
	argon2_args=()
	if [ -n "$argon2_prefix" ]; then
		argon2_args=("-DTAU_PARSER_ARGON2_PREFIX=${argon2_prefix}")
	fi
	if [ "$PARSER_PACKAGE" = "tgf" ]; then
		targets=(tgf)
		component=tgf
	elif [ "$PARSER_BUILD_NET" = "ON" ]; then
		targets=(tauparser_static tauparser_net)
		component=""
		if [ -n "$boost_headers_prefix" ]; then
			boost_args=("-DTAU_BOOST_INCLUDE_DIR=${boost_headers_prefix}/include")
		fi
	else
		targets=(tauparser_static)
		component=""
	fi
	# A producer passes a shared set of variables, and a project reads only some.
	env -u CPPFLAGS -u CXXFLAGS -u CFLAGS -u LDFLAGS CCACHE_BASEDIR="$ccache_base" \
		"$DEP_PARSER_CMAKE" -S "$PARSER_SOURCE" -B "$build" \
		"$(dep_cmake_no_unused_cli "$DEP_PARSER_CMAKE")" \
		"${_DEP_PARSER_CONFIGURE_ARGS[@]}" \
		${_DEP_PARSER_HOST_ARGS[@]+"${_DEP_PARSER_HOST_ARGS[@]}"} \
		"-DCMAKE_C_COMPILER=$DEP_PARSER_CC" \
		"-DCMAKE_CXX_COMPILER=$DEP_PARSER_CXX" \
		"-DCMAKE_CXX_FLAGS=${PARSER_CONFIG_CXX_FLAGS} ${prefix_map}" \
		"-DTAU_BUILD_JOBS=$DEP_PARSER_JOBS" \
		"-DTAU_PARSER_FTXUI_PREFIX=$ftxui_prefix" \
		"-DTAU_PARSER_UNORDERED_DENSE_PREFIX=$unordered_dense_prefix" \
		${boost_args[@]+"${boost_args[@]}"} \
		${tls_args[@]+"${tls_args[@]}"} \
		${argon2_args[@]+"${argon2_args[@]}"} \
		-DCMAKE_INSTALL_PREFIX="$staging_prefix" \
		|| { rm -rf "$work"; return 1; }
	env -u CPPFLAGS -u CXXFLAGS -u CFLAGS -u LDFLAGS CCACHE_BASEDIR="$ccache_base" \
		"$DEP_PARSER_CMAKE" --build "$build" --target "${targets[@]}" -- -j "$DEP_PARSER_JOBS" \
		|| { rm -rf "$work"; return 1; }
	if [ -n "$component" ]; then
		env -u CPPFLAGS -u CXXFLAGS -u CFLAGS -u LDFLAGS \
			"$DEP_PARSER_CMAKE" --install "$build" --component "$component" \
			|| { rm -rf "$work"; return 1; }
	else
		env -u CPPFLAGS -u CXXFLAGS -u CFLAGS -u LDFLAGS \
			"$DEP_PARSER_CMAKE" --install "$build" \
			|| { rm -rf "$work"; return 1; }
	fi
	# GCC's LTO metadata keeps a byte-length-prefixed copy of the build tree,
	# and lib.exe records each member under the full object path it was handed.
	# MSVC also keeps the path of each header an object reads, so the store
	# prefixes of the two header packages are in the archive too. Rewrite both
	# spellings to an equal-length placeholder in the archive, the only
	# installed file that can carry them.
	local archive
	for archive in "$staging_prefix/lib/libtauparser.a" \
			"$staging_prefix/lib/tauparser.lib" \
			"$staging_prefix/lib/tauparser_static.lib" \
			"$staging_prefix/lib/libtauparser_net.a" \
			"$staging_prefix/lib/tauparser_net.lib"; do
		[ -f "$archive" ] || continue
		if ! dep_scrub_baked_paths "$archive" -- "$build" "$staging_prefix" \
				"$PARSER_SOURCE" "$work" "$staging" "$ftxui_prefix" \
				"$unordered_dense_prefix" "$boost_headers_prefix" \
				"$tls_prefix"; then
			echo "dep-parser-sdk: cannot rewrite LTO build paths in ${archive}" >&2
			rm -rf "$work"
			return 1
		fi
	done
	# The parser install puts LICENSE.md under share/doc; also record the
	# license texts in share/licenses, like the other dependencies.
	if ! dep_parser_install_licenses dep-parser-sdk "$PARSER_SOURCE" \
			"$staging_prefix" "$DEP_PARSER_NAME"; then
		rm -rf "$work"
		return 1
	fi
	if ! dep_parser_check_notice dep-parser-sdk "$PARSER_SOURCE/NOTICE.txt" \
			"$staging_prefix" "$DEP_PARSER_NAME"; then
		rm -rf "$work"
		return 1
	fi
	# The linker can copy a path of the source or of the caller build below it,
	# and the store audit does not know a CI workspace such as D:\a\parser.
	if [ "$PARSER_PACKAGE" = "tgf" ] && ! "$DEV_ROOT/scripts/audit-store-paths.sh" \
			--root "$PARSER_SOURCE" "$staging_prefix" >&2; then
		echo "dep-parser-sdk: the tgf package holds the parser source folder" >&2
		rm -rf "$work"
		return 1
	fi
	rm -rf "$work"
	return 0
}

dep_entry "$@"

dep_require_file_target parser-sdk
dep_require_target_host dep-parser-sdk "${DEP_TARGET:-$(dep_host_target)}"

mode="$(dep_var TAU_DEP_MODE producer)"
dep_require_mode dep-parser-sdk "$mode" || exit 2

PARSER_PACKAGE="$(dep_var TAU_PARSER_PACKAGE sdk)"
case "$PARSER_PACKAGE" in
	sdk)  DEP_PARSER_NAME="parser-sdk" ;;
	tgf)  DEP_PARSER_NAME="tgf" ;;
	*)
		echo "dep-parser-sdk: -DTAU_PARSER_PACKAGE must be sdk or tgf, got '${PARSER_PACKAGE}'" >&2
		exit 2
		;;
esac

PARSER_SOURCE="$(dep_var PARSER_SOURCE "$PARSER_SOURCE_DEFAULT")"
PARSER_LTO="$(dep_var TAU_PARSER_LTO OFF)"
case "$PARSER_LTO" in
	ON|OFF) ;;
	*)
		echo "dep-parser-sdk: -DTAU_PARSER_LTO must be ON or OFF, got '${PARSER_LTO}'" >&2
		exit 2
		;;
esac
PARSER_LTO_FAT="$(dep_var TAU_PARSER_LTO_FAT ON)"
case "$PARSER_LTO_FAT" in
	ON|OFF) ;;
	*)
		echo "dep-parser-sdk: -DTAU_PARSER_LTO_FAT must be ON or OFF, got '${PARSER_LTO_FAT}'" >&2
		exit 2
		;;
esac
PARSER_UNICODE_VERSION="$(dep_var TAU_PARSER_UNICODE_VERSION 17.0.0)"
case "$PARSER_UNICODE_VERSION" in
	17.0.0|16.0.0) ;;
	*)
		echo "dep-parser-sdk: -DTAU_PARSER_UNICODE_VERSION must be 17.0.0 or 16.0.0, got '${PARSER_UNICODE_VERSION}'" >&2
		exit 2
		;;
esac
# Fat LTO objects only exist with LTO on. With LTO off the recorded value is
# OFF, because no LTO object is produced.
if [ "$PARSER_LTO" = "ON" ]; then
	PARSER_LTO_FAT_EFFECTIVE="$PARSER_LTO_FAT"
else
	PARSER_LTO_FAT_EFFECTIVE=OFF
fi
PARSER_SOURCE="$(cd "$PARSER_SOURCE" && pwd)"
# The compile feature of target_setup sets the standard of each parser target,
# so the identity and the configure read the standard there.
PARSER_CXX_STANDARD="$(sed -n 's/^[[:space:]]*target_compile_features(.*cxx_std_\([0-9][0-9]*\)).*$/\1/p' \
	"$PARSER_SOURCE/cmake/target_setup.cmake")"
case "$PARSER_CXX_STANDARD" in
	''|*[!0-9]*)
		echo "dep-parser-sdk: ${PARSER_SOURCE}/cmake/target_setup.cmake has no single cxx_std_<n> compile feature" >&2
		exit 1
		;;
esac

# Test for .git itself: a tree that is not its own work tree must not record
# the HEAD of a parent repository.
if [ -d "$PARSER_SOURCE/.git" ] || [ -f "$PARSER_SOURCE/.git" ]; then
	PARSER_COMMIT_DEFAULT="$(git -C "$PARSER_SOURCE" rev-parse HEAD)"
else
	PARSER_COMMIT_DEFAULT="${TAU_PARSER_COMMIT:-$(dep_var PARSER_COMMIT "")}"
fi
if [ -z "$PARSER_COMMIT_DEFAULT" ]; then
	echo "dep-parser-sdk: no parser commit: pass -DPARSER_COMMIT or set TAU_PARSER_COMMIT" >&2
	exit 2
fi
PARSER_COMMIT="$(dep_var PARSER_COMMIT "$PARSER_COMMIT_DEFAULT")"
dep_require_commit dep-parser-sdk PARSER_COMMIT "$PARSER_COMMIT" || exit 2
if [ "$PARSER_COMMIT" != "$PARSER_COMMIT_DEFAULT" ]; then
	echo "dep-parser-sdk: PARSER_COMMIT ${PARSER_COMMIT} is not the local parser HEAD ${PARSER_COMMIT_DEFAULT}" >&2
	exit 2
fi

PARSER_TREE_HASH="$(_dep_parser_tree_hash "$PARSER_SOURCE")" || exit 1
DEP_PARSER_JOBS="$(dep_jobs)"

DEP_PARSER_CMAKE="$(command -v "${CMAKE:-cmake}")" \
	|| { echo "dep-parser-sdk: cmake not found" >&2; exit 2; }
DEP_PARSER_NINJA="$(command -v ninja)" \
	|| { echo "dep-parser-sdk: ninja not found" >&2; exit 2; }
DEP_PARSER_CC="$(dep_var TAU_DEP_CC "")"
DEP_PARSER_CXX="$(dep_var TAU_DEP_CXX "")"
if [ -z "$DEP_PARSER_CC" ] || [ -z "$DEP_PARSER_CXX" ]; then
	echo "dep-parser-sdk: no compiler; pass -DTAU_DEP_CC and -DTAU_DEP_CXX" >&2
	exit 2
fi
DEP_PARSER_CFLAGS="$(dep_var TAU_DEP_CFLAGS "")"
DEP_PARSER_CXXFLAGS="$(dep_var TAU_DEP_CXXFLAGS "")"
DEP_PARSER_TARGET="${DEP_TARGET:-$(dep_host_target)}"
DEP_PARSER_TOOLCHAIN="$(dep_var TAU_DEP_TOOLCHAIN "")"
DEP_PYTHON="$(dep_python)" || exit 2
_DEP_PARSER_TOOLCHAIN_ARGS=()
if dep_target_needs_toolchain "$DEP_PARSER_TARGET"; then
	if [ -z "$DEP_PARSER_TOOLCHAIN" ]; then
		echo "dep-parser-sdk: ${DEP_PARSER_TARGET} needs -DTAU_DEP_TOOLCHAIN" >&2
		exit 2
	fi
	_DEP_PARSER_TOOLCHAIN_ARGS=(-DCMAKE_TOOLCHAIN_FILE="$DEP_PARSER_TOOLCHAIN")
fi
DEP_PARSER_HOST_CC="$(dep_var TAU_PARSER_HOST_C_COMPILER "")"
DEP_PARSER_HOST_CXX="$(dep_var TAU_PARSER_HOST_CXX_COMPILER "")"
_DEP_PARSER_HOST_ARGS=()
if [ -n "$DEP_PARSER_HOST_CC" ]; then
	_DEP_PARSER_HOST_ARGS+=("-DTAU_PARSER_HOST_C_COMPILER=$DEP_PARSER_HOST_CC")
fi
if [ -n "$DEP_PARSER_HOST_CXX" ]; then
	_DEP_PARSER_HOST_ARGS+=("-DTAU_PARSER_HOST_CXX_COMPILER=$DEP_PARSER_HOST_CXX")
fi

# Resolve the consumed dependency packages. The ids are part of this identity.
FTXUI_DEP_SCRIPT="$(dep_producer_script "$DEV_ROOT" ftxui "$DEP_PARSER_TARGET")" || exit 1
UNORDERED_DENSE_DEP_SCRIPT="$(dep_producer_script "$DEV_ROOT" unordered-dense "$DEP_PARSER_TARGET")" \
	|| exit 1
if ! FTXUI_PREFIX="$(_dep_parser_resolve_dep "$FTXUI_DEP_SCRIPT" "$mode")"; then
	echo "dep-parser-sdk: cannot resolve the ftxui package" >&2
	exit 1
fi
if ! UNORDERED_DENSE_PREFIX="$(_dep_parser_resolve_dep "$UNORDERED_DENSE_DEP_SCRIPT" "$mode")"; then
	echo "dep-parser-sdk: cannot resolve the unordered_dense package" >&2
	exit 1
fi
if [ -z "$FTXUI_PREFIX" ] || [ -z "$UNORDERED_DENSE_PREFIX" ]; then
	echo "dep-parser-sdk: a dependency package resolved to an empty prefix" >&2
	exit 1
fi
FTXUI_PACKAGE_ID="$(basename "$(dirname "$FTXUI_PREFIX")")"
UNORDERED_DENSE_PACKAGE_ID="$(basename "$(dirname "$UNORDERED_DENSE_PREFIX")")"

# Native net needs Boost. The browser API and the host tgf use no Boost.
PARSER_BUILD_NET=OFF
BOOST_HEADERS_PREFIX=""
BOOST_HEADERS_PACKAGE_ID=""
if [ "$PARSER_PACKAGE" = "sdk" ]; then
	PARSER_BUILD_NET=ON
fi
if [ "$PARSER_BUILD_NET" = "ON" ] && [ "$DEP_PARSER_TARGET" != "wasm32-emscripten" ]; then
	BOOST_HEADERS_DEP_SCRIPT="$(dep_producer_script "$DEV_ROOT" boost-headers "$DEP_PARSER_TARGET")" \
		|| exit 1
	if ! BOOST_HEADERS_PREFIX="$(_dep_parser_resolve_dep "$BOOST_HEADERS_DEP_SCRIPT" "$mode")" \
			|| [ -z "$BOOST_HEADERS_PREFIX" ]; then
		echo "dep-parser-sdk: cannot resolve the boost_headers package" >&2
		exit 1
	fi
	BOOST_HEADERS_PACKAGE_ID="$(basename "$(dirname "$BOOST_HEADERS_PREFIX")")"
fi

BORINGSSL_PREFIX=""
BORINGSSL_PACKAGE_ID=""
if [ "$PARSER_PACKAGE" = "sdk" ]; then
	BORINGSSL_DEP_SCRIPT="$(dep_producer_script "$DEV_ROOT" boringssl "$DEP_PARSER_TARGET")" \
		|| exit 1
	if ! BORINGSSL_PREFIX="$(_dep_parser_resolve_dep "$BORINGSSL_DEP_SCRIPT" "$mode")" \
			|| [ -z "$BORINGSSL_PREFIX" ]; then
		echo "dep-parser-sdk: cannot resolve the boringssl package" >&2
		exit 1
	fi
	BORINGSSL_PACKAGE_ID="$(basename "$(dirname "$BORINGSSL_PREFIX")")"
fi

# The SDK only carries Argon2 for its consumers. The parser does not call it.
ARGON2_PREFIX=""
ARGON2_PACKAGE_ID=""
if [ "$PARSER_PACKAGE" = "sdk" ]; then
	ARGON2_DEP_SCRIPT="$(dep_producer_script "$DEV_ROOT" argon2 "$DEP_PARSER_TARGET")" \
		|| exit 1
	if ! ARGON2_PREFIX="$(_dep_parser_resolve_dep "$ARGON2_DEP_SCRIPT" "$mode")" \
			|| [ -z "$ARGON2_PREFIX" ]; then
		echo "dep-parser-sdk: cannot resolve the argon2 package" >&2
		exit 1
	fi
	ARGON2_PACKAGE_ID="$(basename "$(dirname "$ARGON2_PREFIX")")"
fi

# Thin LTO comes from CMake's IPO flags, which force -fno-fat-lto-objects. Fat
# LTO comes from the parser's own -flto=auto plus -ffat-lto-objects in the CXX
# flags, with CMake IPO off so its -fno-fat-lto-objects cannot override it.
PARSER_LTO_IPO="$PARSER_LTO"
PARSER_LTO_FAT_FLAGS=""
if [ "$PARSER_LTO_FAT_EFFECTIVE" = "ON" ]; then
	PARSER_LTO_IPO=OFF
	# AppleClang and the MSVC front ends take no -ffat-lto-objects; the package
	# is then not fat, so the recorded lto_fat must say so or the id would lie.
	if [ "$(_dep_parser_compiler_id)" = "AppleClang" ] \
			|| dep_compiler_takes_msvc_options "$DEP_PARSER_CXX"; then
		PARSER_LTO_FAT_EFFECTIVE=OFF
	else
		PARSER_LTO_FAT_FLAGS="-ffat-lto-objects"
	fi
fi
PARSER_CONFIG_CXX_FLAGS="$(printf '%s %s' "$DEP_PARSER_CXXFLAGS" \
	"$PARSER_LTO_FAT_FLAGS" | sed 's/^ *//; s/ *$//')"

if [ "$PARSER_PACKAGE" = "tgf" ]; then
	PARSER_BUILD_OPTIONS=(
		-DTAU_PARSER_BUILD_STATIC_LIBRARY=ON
		-DTAU_PARSER_BUILD_TGF=ON
	)
else
	PARSER_BUILD_OPTIONS=(
		-DTAU_PARSER_BUILD_STATIC_LIBRARY=ON
		-DTAU_PARSER_BUILD_TGF=OFF
		-DTAU_PARSER_BUILD_NET="$PARSER_BUILD_NET"
	)
fi

# The flags of a caller hold its release flags already, so CMake must not add
# them again. With no flags, the release flags of CMake optimize the build.
_DEP_PARSER_RELEASE_FLAG_ARGS=()
if [ -n "$DEP_PARSER_CFLAGS" ]; then
	_DEP_PARSER_RELEASE_FLAG_ARGS+=(-DCMAKE_C_FLAGS_RELEASE=)
fi
if [ -n "$DEP_PARSER_CXXFLAGS" ]; then
	_DEP_PARSER_RELEASE_FLAG_ARGS+=(-DCMAKE_CXX_FLAGS_RELEASE=)
fi

_DEP_PARSER_CONFIGURE_ARGS=(
	-G Ninja
	-DCMAKE_BUILD_TYPE=Release
	-DCMAKE_CXX_STANDARD="$PARSER_CXX_STANDARD"
	-DCMAKE_CXX_STANDARD_REQUIRED=ON
	-DCMAKE_CXX_EXTENSIONS=OFF
	-DCMAKE_POSITION_INDEPENDENT_CODE=ON
	-DCMAKE_INTERPROCEDURAL_OPTIMIZATION="$PARSER_LTO_IPO"
	-DTAU_PARSER_LTO="$PARSER_LTO"
	-DTAU_PARSER_UNICODE_VERSION="$PARSER_UNICODE_VERSION"
	-DCMAKE_C_FLAGS="$DEP_PARSER_CFLAGS"
	-DCMAKE_CXX_FLAGS="$PARSER_CONFIG_CXX_FLAGS"
	${_DEP_PARSER_RELEASE_FLAG_ARGS[@]+"${_DEP_PARSER_RELEASE_FLAG_ARGS[@]}"}
	-DTAU_PARSER_INSTALL=ON
	-DTAU_PARSER_BUILD_TESTS=OFF
	-DTAU_PARSER_BUILD_EXAMPLES=OFF
	-DTAU_PARSER_BUILD_DOC=OFF
	# The parser packages never ship serve, so do not let BUILD_ALL pull it in.
	-DTAU_PARSER_BUILD_SERVE=OFF
	-DFETCHCONTENT_FULLY_DISCONNECTED=ON
	${_DEP_PARSER_TOOLCHAIN_ARGS[@]+"${_DEP_PARSER_TOOLCHAIN_ARGS[@]}"}
	"${PARSER_BUILD_OPTIONS[@]}"
)

block="$(_dep_parser_field_block "$DEP_PARSER_NAME" \
	"$FTXUI_PACKAGE_ID" "$UNORDERED_DENSE_PACKAGE_ID" \
	"$BOOST_HEADERS_PACKAGE_ID" "$BORINGSSL_PACKAGE_ID" \
	"$ARGON2_PACKAGE_ID")" || {
	echo "dep-parser-sdk: cannot build the identity field block" >&2
	exit 1
}

out=""
if ! dep_ensure out "$mode" "$DEP_PARSER_NAME" "$block" _dep_parser_producer \
		"$FTXUI_PREFIX" "$UNORDERED_DENSE_PREFIX" "$BOOST_HEADERS_PREFIX" \
		"$BORINGSSL_PREFIX" "$ARGON2_PREFIX"; then
	echo "dep-parser-sdk: ${mode} failed for ${DEP_PARSER_NAME}" >&2
	exit 1
fi

echo "dep-parser-sdk: ${DEP_PARSER_NAME} package prefix: ${out}"
