# Resolve FTXUI, unordered_dense, the Boost headers, the TLS package and
# Argon2 from the dependency store at configure time. CI stages pass
# -DTAU_PARSER_DEPS_FROM_STORE=ON.

# OFF by default: a build that does not opt in (tau's parser SDK, a local
# build) keeps the system-package / FetchContent paths in cmake/ftxui.cmake
# and cmake/unordered-dense.cmake.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/parser-bash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/tau-deps.cmake")

option(TAU_PARSER_DEPS_FROM_STORE
	"Resolve FTXUI, unordered_dense, Boost headers, and the TLS package from the dependency store" OFF)

# Sets <out_id> to the store id of <path> when it has the form of a store
# prefix of <dep>, else to "". An entry of this store can be gone after an
# eviction, so only an entry of another store needs its manifest.
function(_parser_deps_store_path_id path dep out_id)
	set(_id "")
	if(path MATCHES "/${dep}/([0-9a-f]+)/prefix$")
		set(_candidate "${CMAKE_MATCH_1}")
		string(LENGTH "${_candidate}" _length)
		if(_length EQUAL 64)
			get_filename_component(_entry "${path}" DIRECTORY)
			tau_store_prefix(_own "${TAU_SHARED_PREFIX_RESOLVED}" "${dep}"
				"${_candidate}")
			if(path STREQUAL _own OR EXISTS "${_entry}/manifest.json")
				set(_id "${_candidate}")
			endif()
		endif()
	endif()
	set(${out_id} "${_id}" PARENT_SCOPE)
endfunction()

# Sets <out_id> to the store id of the value of <cache_var> when the store gave
# that value, else to "". With no record, the form of the path decides.
function(_parser_deps_store_prefix_id cache_var dep out_id)
	set(_record "_TAU_PARSER_STORE_${cache_var}")
	set(_value "${${cache_var}}")
	set(_id "")
	if(_value AND DEFINED CACHE{${_record}})
		if(_value STREQUAL "$CACHE{${_record}}")
			get_filename_component(_id "${_value}" DIRECTORY)
			get_filename_component(_id "${_id}" NAME)
		endif()
	elseif(_value)
		_parser_deps_store_path_id("${_value}" "${dep}" _id)
	endif()
	set(${out_id} "${_id}" PARENT_SCOPE)
endfunction()

# A cached store prefix of an older recipe holds an older package, for example
# one with no security patch, so its id is checked at each configure. The
# record tells a store prefix from a prefix of the user, which stays.
function(_parser_deps_cache_prefix dep producer cache_var)
	set(_record "_TAU_PARSER_STORE_${cache_var}")
	set(_old "${${cache_var}}")
	_parser_deps_store_prefix_id(${cache_var} "${dep}" _old_id)
	if(_old AND _old_id STREQUAL "")
		return()
	endif()
	tau_deps_producer_script(_script "${PROJECT_SOURCE_DIR}" "${producer}")
	if(_old)
		tau_deps_store_id("${dep}" "${_script}" _new_id ${ARGN})
		if(_new_id STREQUAL _old_id AND IS_DIRECTORY "${_old}")
			set(${_record} "${_old}" CACHE INTERNAL "")
			return()
		endif()
		message(STATUS "${dep}: cached store id ${_old_id}, recipe store id "
			"${_new_id}: the store prefix is resolved again")
	endif()
	tau_deps_ensure_prefix("${dep}" "${_script}" _prefix ${ARGN})
	set(${cache_var} "${_prefix}" CACHE PATH "" FORCE)
	set(${_record} "${_prefix}" CACHE INTERNAL "")
	tau_deps_drop_stale_dirs("${_prefix}" "^${dep}_DIR$")
endfunction()

# file(READ_SYMLINK) of a Windows junction gives an NT path such as \??\C:\x.
# file(TO_CMAKE_PATH) is not used: off Windows it splits a path at each colon.
function(_tau_parser_deps_link_path path out)
	string(REPLACE "\\" "/" _path "${path}")
	string(REGEX REPLACE "^(/[?][?]/|//[?]/)" "" _path "${_path}")
	set(${out} "${_path}" PARENT_SCOPE)
endfunction()

# Keep compiler arguments independent of the store identity.
# NO_MUTANT: alias removal and its guards protect the store headers.
function(tau_parser_deps_include dep prefix out)
	set(_source "${prefix}/include")
	set(_include "${CMAKE_BINARY_DIR}/_deps/${dep}/include")
	set(_state "${CMAKE_BINARY_DIR}/_deps/${dep}/include-source.txt")
	if(NOT IS_DIRECTORY "${_source}")
		message(FATAL_ERROR "The ${dep} prefix has no include folder: ${prefix}")
	endif()
	file(LOCK "${CMAKE_BINARY_DIR}/_deps/${dep}/include.lock" GUARD FUNCTION TIMEOUT 30)
	if(IS_SYMLINK "${_include}")
		file(READ_SYMLINK "${_include}" _old_source)
		_tau_parser_deps_link_path("${_old_source}" _old_source)
		_tau_parser_deps_link_path("${_source}" _new_source)
		if(_old_source STREQUAL _new_source)
			set(${out} "${_include}" PARENT_SCOPE)
			return()
		endif()
	endif()
	# A copy must also reflect content changes within an unchanged prefix.
	set(_signature "${_source}\n")
	if(IS_DIRECTORY "${_include}" AND NOT IS_SYMLINK "${_include}" AND EXISTS "${_state}")
		file(GLOB_RECURSE _headers LIST_DIRECTORIES false RELATIVE "${_source}" "${_source}/*")
		foreach(_header IN LISTS _headers)
			file(SHA256 "${_source}/${_header}" _hash)
			string(APPEND _signature "${_header} ${_hash}\n")
		endforeach()
		file(READ "${_state}" _old_signature)
		if(_old_signature STREQUAL _signature)
			set(${out} "${_include}" PARENT_SCOPE)
			return()
		endif()
	endif()
	if(IS_SYMLINK "${_include}")
		file(REMOVE "${_include}")
	elseif(EXISTS "${_include}")
		file(REMOVE_RECURSE "${_include}")
	endif()
	if(CMAKE_HOST_WIN32)
		file(TO_NATIVE_PATH "${_source}" _native_source)
		file(TO_NATIVE_PATH "${_include}" _native_include)
		execute_process(COMMAND cmd /c mklink /J "${_native_include}" "${_native_source}"
			RESULT_VARIABLE _link_result OUTPUT_QUIET ERROR_QUIET TIMEOUT 30)
	else()
		file(CREATE_LINK "${_source}" "${_include}" SYMBOLIC RESULT _link_result)
	endif()
	if(NOT _link_result STREQUAL "0")
		file(COPY "${_source}/" DESTINATION "${_include}")
		set(_signature "${_source}\n")
		file(GLOB_RECURSE _headers LIST_DIRECTORIES false RELATIVE "${_source}" "${_source}/*")
		foreach(_header IN LISTS _headers)
			file(SHA256 "${_source}/${_header}" _hash)
			string(APPEND _signature "${_header} ${_hash}\n")
		endforeach()
		file(WRITE "${_state}" "${_signature}")
	endif()
	set(${out} "${_include}" PARENT_SCOPE)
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
	# The SDK carries Argon2, so each test build checks the package.
	if(TAU_PARSER_BUILD_TESTS)
		_parser_deps_cache_prefix(argon2 argon2 TAU_PARSER_ARGON2_PREFIX)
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

foreach(_dep IN ITEMS unordered_dense boost_headers ftxui boringssl)
	string(TOUPPER "${_dep}" _dep_upper)
	if(TAU_PARSER_${_dep_upper}_PREFIX)
		tau_parser_deps_include("${_dep}" "${TAU_PARSER_${_dep_upper}_PREFIX}"
			TAU_PARSER_${_dep_upper}_INCLUDE_DIR)
	endif()
endforeach()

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
			INTERFACE_INCLUDE_DIRECTORIES "${TAU_PARSER_BORINGSSL_INCLUDE_DIR}"
			INTERFACE_LINK_LIBRARIES "${_crypto_deps}")
	endif()
	if(NOT TARGET OpenSSL::SSL)
		set(_ssl_lib "${TAU_PARSER_BORINGSSL_PREFIX}/lib/${_ssl_name}")
		add_library(OpenSSL::SSL STATIC IMPORTED GLOBAL)
		set_target_properties(OpenSSL::SSL PROPERTIES
			IMPORTED_LOCATION "${_ssl_lib}"
			INTERFACE_INCLUDE_DIRECTORIES "${TAU_PARSER_BORINGSSL_INCLUDE_DIR}"
			INTERFACE_LINK_LIBRARIES OpenSSL::Crypto)
	endif()
endif()

# Sets <out> to the archive name of Argon2. Its MSVC build drops the lib
# prefix.
function(tau_parser_argon2_archive out msvc)
	set(_archive libargon2.a)
	if(msvc)
		set(_archive argon2.lib)
	endif()
	set(${out} "${_archive}" PARENT_SCOPE)
endfunction()

# The parser does not call Argon2. The target serves a consumer of this build
# tree, as the installed config serves a consumer of the SDK.
if(TAU_PARSER_ARGON2_PREFIX)
	if(NOT EXISTS "${TAU_PARSER_ARGON2_PREFIX}/include/argon2.h")
		message(FATAL_ERROR
			"TAU_PARSER_ARGON2_PREFIX '${TAU_PARSER_ARGON2_PREFIX}' holds no "
			"argon2.h. Give the prefix of an Argon2 package (./dev dep-argon2).")
	endif()
	tau_parser_deps_include(argon2 "${TAU_PARSER_ARGON2_PREFIX}"
		TAU_PARSER_ARGON2_INCLUDE_DIR)
	if(NOT TARGET Argon2::Argon2)
		tau_parser_argon2_archive(_argon2_name "${MSVC}")
		add_library(Argon2::Argon2 STATIC IMPORTED GLOBAL)
		set_target_properties(Argon2::Argon2 PROPERTIES
			IMPORTED_LOCATION "${TAU_PARSER_ARGON2_PREFIX}/lib/${_argon2_name}"
			INTERFACE_INCLUDE_DIRECTORIES "${TAU_PARSER_ARGON2_INCLUDE_DIR}")
	endif()
endif()
