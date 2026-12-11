# Resolve FTXUI, unordered_dense, the Boost headers and the TLS package from
# the dependency store at configure time. CI stages pass
# -DTAU_PARSER_DEPS_FROM_STORE=ON.

# OFF by default: a build that does not opt in (tau's parser SDK, a local
# build) keeps the system-package / FetchContent paths in cmake/ftxui.cmake
# and cmake/unordered-dense.cmake.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/tau-store.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/parser-bash.cmake")

option(TAU_PARSER_DEPS_FROM_STORE
	"Resolve FTXUI, unordered_dense, Boost headers, and the TLS package from the dependency store" OFF)

# The producer scripts are bash; CMake must reach a bash that is not WSL's.
if(NOT DEFINED TAU_BASH OR TAU_BASH STREQUAL "")
	set(TAU_BASH "${TAU_PARSER_BASH}")
	if(NOT TAU_BASH)
		set(TAU_BASH bash)
	endif()
endif()

# The store target of this configure, by the same rules the dep scripts use
# for their -DTAU_DEP_TARGET default. Empty means "no store target"; the
# producer then falls back to its own host target.
function(_parser_deps_target out)
	set(_t "")
	if(TAU_PARSER_BUILD_EMSCRIPTEN)
		set(_t "wasm32-emscripten")
	elseif(APPLE)
		if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
			set(_t "darwin-arm64")
		else()
			set(_t "darwin-x86_64")
		endif()
	elseif(CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_NAME STREQUAL "Windows")
		set(_t "windows-x86_64-mingw")
	elseif(WIN32 AND MSVC)
		string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _proc)
		if(_proc MATCHES "^(arm64|aarch64)$")
			set(_t "windows-arm64-msvc")
		else()
			set(_t "windows-x86_64-msvc")
		endif()
	elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
			set(_t "linux-arm64")
		else()
			set(_t "linux-x86_64")
		endif()
	endif()
	set(${out} "${_t}" PARENT_SCOPE)
endfunction()

# The producer of <dep> for this configure's target,
# scripts/dep/<target>/<dep>.sh, by the same rule as devrc's dep_producer_script.
function(_parser_deps_producer_script out dep)
	_parser_deps_target(_target)
	set(_script "${PROJECT_SOURCE_DIR}/scripts/dep/${_target}/${dep}.sh")
	if(_target STREQUAL "" OR NOT EXISTS "${_script}")
		file(GLOB _scripts "${PROJECT_SOURCE_DIR}/scripts/dep/*/${dep}.sh")
		set(_targets "")
		foreach(_s IN LISTS _scripts)
			get_filename_component(_d "${_s}" DIRECTORY)
			get_filename_component(_d "${_d}" NAME)
			if(NOT _d STREQUAL "common")
				list(APPEND _targets "${_d}")
			endif()
		endforeach()
		list(SORT _targets)
		string(REPLACE ";" " " _targets "${_targets}")
		if(_targets STREQUAL "")
			set(_targets "none")
		endif()
		message(FATAL_ERROR "dep-${dep}: no producer for target '${_target}'. Targets with a producer: ${_targets}.")
	endif()
	set(${out} "${_script}" PARENT_SCOPE)
endfunction()

# The command that runs one producer with the flag environment cleared and
# this configure's compiler, flags, target and job count. Every build type
# passes the release flags, so all build types share one package.
function(_parser_deps_producer_command out script)
	_parser_deps_target(_target)
	# Stripped, so an empty CMAKE_<LANG>_FLAGS adds no space to the store id.
	string(STRIP "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_RELEASE}" _cflags)
	string(STRIP "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_RELEASE}" _cxxflags)
	set(_toolchain
		"-DTAU_DEP_CC=${CMAKE_C_COMPILER}"
		"-DTAU_DEP_CXX=${CMAKE_CXX_COMPILER}"
		"-DTAU_DEP_CFLAGS=${_cflags}"
		"-DTAU_DEP_CXXFLAGS=${_cxxflags}"
		"-DTAU_DEP_TARGET=${_target}")
	if(CMAKE_TOOLCHAIN_FILE)
		list(APPEND _toolchain "-DTAU_DEP_TOOLCHAIN=${CMAKE_TOOLCHAIN_FILE}")
	endif()
	# Git Bash rewrites an argument that starts with / as a path, which mangles
	# the /D flags in TAU_DEP_CFLAGS when a producer starts the nested cmake.
	# Exclude the flag arguments only: a real path, such as the toolchain file,
	# must still convert.
	set(${out}
		"${CMAKE_COMMAND}" -E env
			--unset=CPPFLAGS --unset=CFLAGS --unset=CXXFLAGS --unset=LDFLAGS
			"MSYS2_ARG_CONV_EXCL=-DTAU_DEP_CFLAGS=\;-DTAU_DEP_CXXFLAGS=\;-DCMAKE_C_FLAGS=\;-DCMAKE_CXX_FLAGS="
			"TAU_SHARED_PREFIX=${TAU_SHARED_PREFIX_RESOLVED}"
			"TAU_BUILD_JOBS=${TAU_BUILD_JOBS_RESOLVED}"
			"${TAU_BASH}" "${script}" ${_toolchain}
				"-DTAU_BUILD_JOBS=${TAU_BUILD_JOBS_RESOLVED}"
		PARENT_SCOPE)
endfunction()

# Run the producer <producer> of the store package <dep> and record its printed
# prefix in <cache_var>.
function(_parser_deps_ensure dep producer cache_var)
	if(${cache_var})
		return()
	endif()
	_parser_deps_producer_script(_script "${producer}")
	_parser_deps_producer_command(_cmd "${_script}")
	# ECHO_ERROR_VARIABLE needs 3.18, and the parser still allows 3.10. It
	# streams the producer output live, and the entry log keeps a copy.
	set(_echo_error "")
	if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.18)
		set(_echo_error ECHO_ERROR_VARIABLE)
	endif()
	execute_process(
		COMMAND ${_cmd}
		RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out
		ERROR_VARIABLE _err
		${_echo_error})
	if(NOT _rc EQUAL 0)
		# An echoed stream is on the terminal already.
		if(_echo_error)
			message(FATAL_ERROR "cannot resolve the ${dep} package; see the output above.\n${_out}")
		endif()
		message(FATAL_ERROR "cannot resolve the ${dep} package.\n${_err}\n${_out}")
	endif()
	if(NOT _out MATCHES "package prefix: (.*)")
		message(FATAL_ERROR "no prefix in the ${dep} producer output:\n${_out}")
	endif()
	set(_prefix "${CMAKE_MATCH_1}")
	string(STRIP "${_prefix}" _prefix)
	if(NOT IS_DIRECTORY "${_prefix}")
		message(FATAL_ERROR "the ${dep} prefix is not a directory: '${_prefix}'")
	endif()
	get_filename_component(_entry "${_prefix}" DIRECTORY)
	tau_store_use("${_entry}")
	set(${cache_var} "${_prefix}" CACHE PATH "" FORCE)
endfunction()

if(TAU_PARSER_DEPS_FROM_STORE)
	_parser_deps_ensure(unordered_dense unordered-dense
		TAU_PARSER_UNORDERED_DENSE_PREFIX)
	if(NOT TAU_PARSER_DONT_USE_FTXUI)
		_parser_deps_ensure(ftxui ftxui TAU_PARSER_FTXUI_PREFIX)
	endif()
	# The headers are identical on every target, so the producer needs no
	# compiler. Only serve, connect and the net library off Emscripten read
	# them.
	if(TAU_PARSER_BUILD_SERVE OR TAU_PARSER_BUILD_CONNECT
			OR (TAU_PARSER_BUILD_NET AND NOT EMSCRIPTEN))
		_parser_deps_ensure(boost_headers boost-headers
			TAU_PARSER_BOOST_HEADERS_PREFIX)
	endif()
	# Browser WebSocket uses no TLS library.
	if(NOT EMSCRIPTEN AND (TAU_PARSER_BUILD_NET
			OR TAU_PARSER_BUILD_SERVE OR TAU_PARSER_BUILD_CONNECT))
		_parser_deps_ensure(boringssl boringssl TAU_PARSER_BORINGSSL_PREFIX)
	endif()
endif()

# tau_parser_require_boringssl(<what> <fix> <include-dir>...): stops the
# configure when no include folder holds openssl/is_boringssl.h. Another TLS
# package has the same headers and links with no other sign.
function(tau_parser_require_boringssl what fix)
	foreach(_dir IN LISTS ARGN)
		# A target of the same build, as add_subdirectory makes it.
		if(_dir MATCHES "^\\$<BUILD_INTERFACE:(.*)>$")
			set(_dir "${CMAKE_MATCH_1}")
		endif()
		if(EXISTS "${_dir}/openssl/is_boringssl.h")
			return()
		endif()
	endforeach()
	message(FATAL_ERROR "${what} holds no BoringSSL package. ${fix}")
endfunction()

if(TAU_PARSER_BORINGSSL_PREFIX AND NOT EMSCRIPTEN)
	tau_parser_require_boringssl(
		"TAU_PARSER_BORINGSSL_PREFIX '${TAU_PARSER_BORINGSSL_PREFIX}'"
		"Clear it, so that -DTAU_PARSER_DEPS_FROM_STORE=ON takes the store \
producer (./dev dep-boringssl), or give the prefix of a BoringSSL package."
		"${TAU_PARSER_BORINGSSL_PREFIX}/include")
endif()

# An outer project can define the TLS targets before this module runs.
if(NOT EMSCRIPTEN AND (TAU_PARSER_BUILD_NET
		OR TAU_PARSER_BUILD_SERVE OR TAU_PARSER_BUILD_CONNECT))
	foreach(_tls_lib IN ITEMS OpenSSL::SSL OpenSSL::Crypto)
		if(TARGET ${_tls_lib})
			get_target_property(_tls_includes ${_tls_lib}
				INTERFACE_INCLUDE_DIRECTORIES)
			# OpenSSL::SSL can take its headers through OpenSSL::Crypto.
			if(_tls_lib STREQUAL "OpenSSL::SSL" AND TARGET OpenSSL::Crypto)
				get_target_property(_crypto_includes OpenSSL::Crypto
					INTERFACE_INCLUDE_DIRECTORIES)
				list(APPEND _tls_includes ${_crypto_includes})
			endif()
			tau_parser_require_boringssl("The target ${_tls_lib}"
				"The parser links only BoringSSL. Define OpenSSL::SSL and \
OpenSSL::Crypto from a BoringSSL package, or do not define them, so that \
-DTAU_PARSER_DEPS_FROM_STORE=ON takes the store producer (./dev dep-boringssl)."
				${_tls_includes})
		endif()
	endforeach()
endif()

# Sets <crypto_out> and <ssl_out> to the archive names of BoringSSL. Its MSVC
# builds drop the lib prefix.
function(tau_parser_tls_archives crypto_out ssl_out msvc)
	set(_crypto libcrypto.a)
	set(_ssl libssl.a)
	if(msvc)
		set(_crypto crypto.lib)
		set(_ssl ssl.lib)
	endif()
	set(${crypto_out} "${_crypto}" PARENT_SCOPE)
	set(${ssl_out} "${_ssl}" PARENT_SCOPE)
endfunction()

# tau_parser_use_boringssl(<target> <access>): links OpenSSL::SSL with
# <access>. The BoringSSL headers come as the first -I folder, because a host
# OpenSSL in CPATH or in a host include folder can win over an -isystem folder.
function(tau_parser_use_boringssl target access)
	target_link_libraries(${target} ${access} OpenSSL::SSL)
	set_property(TARGET ${target} PROPERTY NO_SYSTEM_FROM_IMPORTED ON)
	target_include_directories(${target} BEFORE PRIVATE
		$<TARGET_PROPERTY:OpenSSL::SSL,INTERFACE_INCLUDE_DIRECTORIES>)
endfunction()

# Use the same archives for every native TLS consumer.
if(TAU_PARSER_BORINGSSL_PREFIX AND NOT EMSCRIPTEN)
	_parser_deps_target(_tls_target)
	set(_tls_msvc OFF)
	if(_tls_target MATCHES "^windows-.*-msvc$")
		set(_tls_msvc ON)
	endif()
	tau_parser_tls_archives(_crypto_name _ssl_name ${_tls_msvc})
	if(NOT TARGET OpenSSL::Crypto)
		set(_crypto_lib "${TAU_PARSER_BORINGSSL_PREFIX}/lib/${_crypto_name}")
		if(_tls_target MATCHES "^windows-")
			set(_crypto_deps ws2_32 crypt32 advapi32 user32 gdi32)
			# BoringSSL uses pthreads on MinGW.
			if(NOT _tls_msvc)
				find_package(Threads REQUIRED)
				list(APPEND _crypto_deps Threads::Threads)
			endif()
		else()
			find_package(Threads REQUIRED)
			set(_crypto_deps Threads::Threads ${CMAKE_DL_LIBS})
		endif()
		add_library(OpenSSL::Crypto STATIC IMPORTED GLOBAL)
		set_target_properties(OpenSSL::Crypto PROPERTIES
			IMPORTED_LOCATION "${_crypto_lib}"
			INTERFACE_INCLUDE_DIRECTORIES "${TAU_PARSER_BORINGSSL_PREFIX}/include"
			INTERFACE_LINK_LIBRARIES "${_crypto_deps}")
	endif()
	if(NOT TARGET OpenSSL::SSL)
		set(_ssl_lib "${TAU_PARSER_BORINGSSL_PREFIX}/lib/${_ssl_name}")
		add_library(OpenSSL::SSL STATIC IMPORTED GLOBAL)
		set_target_properties(OpenSSL::SSL PROPERTIES
			IMPORTED_LOCATION "${_ssl_lib}"
			INTERFACE_INCLUDE_DIRECTORIES "${TAU_PARSER_BORINGSSL_PREFIX}/include"
			INTERFACE_LINK_LIBRARIES OpenSSL::Crypto)
	endif()
endif()
