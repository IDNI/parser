# Resolve FTXUI, unordered_dense, the Boost headers and the TLS package from
# the dependency store at configure time. CI stages pass
# -DTAU_PARSER_DEPS_FROM_STORE=ON.

# OFF by default: a build that does not opt in (tau's parser SDK, a local
# build) keeps the system-package / FetchContent paths in cmake/ftxui.cmake
# and cmake/unordered-dense.cmake.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/parser-bash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/tau-deps.cmake")

option(TAU_PARSER_DEPS_FROM_STORE
	"Resolve FTXUI, unordered_dense, Boost headers, and the TLS package from the dependency store" OFF)

function(_parser_deps_cache_prefix dep producer cache_var)
	if(${cache_var})
		return()
	endif()
	tau_deps_producer_script(_script "${PROJECT_SOURCE_DIR}" "${producer}")
	tau_deps_ensure_prefix("${dep}" "${_script}" _prefix ${ARGN})
	set(${cache_var} "${_prefix}" CACHE PATH "" FORCE)
endfunction()

if(TAU_PARSER_DEPS_FROM_STORE)
	_parser_deps_cache_prefix(unordered_dense unordered-dense
		TAU_PARSER_UNORDERED_DENSE_PREFIX)
	if(NOT TAU_PARSER_DONT_USE_FTXUI)
		_parser_deps_cache_prefix(ftxui ftxui TAU_PARSER_FTXUI_PREFIX)
	endif()
	# The headers are identical on every target, so the producer needs no
	# compiler. Only serve, connect and the net library off Emscripten read
	# them.
	if(TAU_PARSER_BUILD_SERVE OR TAU_PARSER_BUILD_CONNECT
			OR (TAU_PARSER_BUILD_NET AND NOT EMSCRIPTEN))
		_parser_deps_cache_prefix(boost_headers boost-headers
			TAU_PARSER_BOOST_HEADERS_PREFIX)
	endif()
	# Browser WebSocket uses no TLS library.
	if(NOT EMSCRIPTEN AND (TAU_PARSER_BUILD_NET
			OR TAU_PARSER_BUILD_SERVE OR TAU_PARSER_BUILD_CONNECT))
		_parser_deps_cache_prefix(boringssl boringssl
			TAU_PARSER_BORINGSSL_PREFIX)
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
	tau_deps_target(_tls_target)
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
