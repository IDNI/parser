# Self-check for the BoringSSL checks of cmake/parser-deps.cmake and of the
# installed config src/Config.cmake.in: a prefix and an outer OpenSSL::SSL or
# OpenSSL::Crypto target.

# cmake -P boringssl-prefix-self-check.cmake <parser-deps-module>
#   [<temp-dir> [<generator> [<c-compiler>]]]

# Each case configures a fixture project, which includes the module with a
# fake prefix or finds a config made from the template. Exits zero and
# prints nothing on success. Any mismatch is a FATAL_ERROR.

cmake_minimum_required(VERSION 3.10...3.31)

if(CMAKE_ARGC LESS 4)
	message(FATAL_ERROR "usage: cmake -P boringssl-prefix-self-check.cmake "
		"<parser-deps-module> [<temp-dir> [<generator> [<c-compiler>]]]")
endif()
set(_module "${CMAKE_ARGV3}")
if(NOT EXISTS "${_module}")
	message(FATAL_ERROR "parser-deps module not found: ${_module}")
endif()
get_filename_component(_module "${_module}" ABSOLUTE)
if(CMAKE_ARGC GREATER 4 AND NOT CMAKE_ARGV4 STREQUAL "")
	set(_tmp "${CMAKE_ARGV4}")
elseif(DEFINED ENV{TMPDIR} AND NOT "$ENV{TMPDIR}" STREQUAL "")
	set(_tmp "$ENV{TMPDIR}")
else()
	set(_tmp ".")
endif()
set(_generator "")
if(CMAKE_ARGC GREATER 5 AND NOT CMAKE_ARGV5 STREQUAL "")
	set(_generator -G "${CMAKE_ARGV5}")
endif()
set(_compiler "")
if(CMAKE_ARGC GREATER 6 AND NOT CMAKE_ARGV6 STREQUAL "")
	set(_compiler "-DCMAKE_C_COMPILER=${CMAKE_ARGV6}")
endif()
file(MAKE_DIRECTORY "${_tmp}")
get_filename_component(_tmp "${_tmp}" ABSOLUTE)
string(RANDOM LENGTH 16 _token)
set(_root "${_tmp}/boringssl-prefix-${_token}")

get_filename_component(_config_in "${_module}" DIRECTORY)
set(_config_in "${_config_in}/../src/Config.cmake.in")
if(NOT EXISTS "${_config_in}")
	message(FATAL_ERROR "SDK config template not found: ${_config_in}")
endif()

# The outer targets of an outer project, before the parser or the SDK.
set(_outer "if(OUTER_TLS_INCLUDE OR OUTER_TLS_LINK_ONLY)
	add_library(OpenSSL::SSL INTERFACE IMPORTED)
endif()
if(OUTER_TLS_INCLUDE)
	set_target_properties(OpenSSL::SSL PROPERTIES
		INTERFACE_INCLUDE_DIRECTORIES \"\${OUTER_TLS_INCLUDE}\")
endif()
if(OUTER_TLS_LINK_ONLY)
	set_target_properties(OpenSSL::SSL PROPERTIES
		INTERFACE_LINK_LIBRARIES OpenSSL::Crypto)
endif()
if(OUTER_CRYPTO_INCLUDE)
	add_library(OpenSSL::Crypto INTERFACE IMPORTED)
	set_target_properties(OpenSSL::Crypto PROPERTIES
		INTERFACE_INCLUDE_DIRECTORIES \"\${OUTER_CRYPTO_INCLUDE}\")
endif()
")

# C is enabled, because a BoringSSL prefix makes the module look for Threads.
file(WRITE "${_root}/src/CMakeLists.txt" "cmake_minimum_required(VERSION 3.10...3.31)
project(boringssl_prefix_fixture C)
${_outer}include(\"${_module}\")
if(TARGET OpenSSL::SSL)
	message(STATUS \"tls target: OpenSSL::SSL\")
endif()
")

# An installed SDK with bundled BoringSSL, as src/CMakeLists.txt writes its
# config. Its consumer finds it after the outer targets.
file(WRITE "${_root}/sdk-src/CMakeLists.txt" "cmake_minimum_required(VERSION 3.10...3.31)
project(sdk_config_fixture C)
include(CMakePackageConfigHelpers)
set(PROJECT_NAME tauparser)
set(TAU_PARSER_CONFIG_HAS_NET ON)
set(TAU_PARSER_CONFIG_BUNDLED_TLS ON)
set(TAU_PARSER_CONFIG_TLS_HAS_SSL ON)
set(TAU_PARSER_CONFIG_TLS_THREADS OFF)
set(TAU_PARSER_CONFIG_CRYPTO_DEPS \"\")
set(TAU_PARSER_CONFIG_CRYPTO_LIBRARY libcrypto.a)
set(TAU_PARSER_CONFIG_SSL_LIBRARY libssl.a)
set(CMAKE_INSTALL_LIBDIR lib)
set(CMAKE_INSTALL_INCLUDEDIR include)
set(_sdk \"\${CMAKE_BINARY_DIR}/sdk\")
configure_package_config_file(\"${_config_in}\"
	\"\${_sdk}/cmake/tauparserConfig.cmake\"
	INSTALL_DESTINATION cmake INSTALL_PREFIX \"\${_sdk}\"
	PATH_VARS CMAKE_INSTALL_LIBDIR CMAKE_INSTALL_INCLUDEDIR)
file(WRITE \"\${_sdk}/cmake/tauparserTargets.cmake\" \"\")
file(WRITE \"\${_sdk}/cmake/generate-parser.cmake\" \"\")
${_outer}find_package(tauparser CONFIG REQUIRED PATHS \"\${_sdk}/cmake\"
	NO_DEFAULT_PATH)
message(STATUS \"sdk config: found\")
")

macro(prefix_fail msg)
	file(REMOVE_RECURSE "${_root}")
	message(FATAL_ERROR "boringssl-prefix self-check: ${msg}")
endmacro()

# configure(<case> <prefix> <out-rc> <out-text> [cmake arguments...]):
# configure the fixture in a fresh build tree with the prefix <prefix>
function(configure what prefix out_rc out_text)
	string(MAKE_C_IDENTIFIER "${what}" _tree)
	execute_process(COMMAND "${CMAKE_COMMAND}" ${_generator} ${_compiler}
			-S "${_root}/src" -B "${_root}/${_tree}"
			-DTAU_PARSER_DEPS_FROM_STORE=OFF
			"-DTAU_PARSER_BORINGSSL_PREFIX=${prefix}" ${ARGN}
		RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
	set(${out_rc} "${_rc}" PARENT_SCOPE)
	set(${out_text} "${_out}${_err}" PARENT_SCOPE)
endfunction()

# A plain TLS prefix has the TLS headers and no is_boringssl.h.
set(_plain "${_root}/plain-prefix")
file(WRITE "${_plain}/include/openssl/ssl.h" "")
configure("a prefix with no is_boringssl.h" "${_plain}" _rc _text)
if(_rc EQUAL 0)
	prefix_fail("a prefix with no is_boringssl.h: the configure passed")
endif()
if(NOT _text MATCHES "holds no BoringSSL package")
	prefix_fail("a prefix with no is_boringssl.h: no BoringSSL error: ${_text}")
endif()

set(_boringssl "${_root}/boringssl-prefix")
file(WRITE "${_boringssl}/include/openssl/ssl.h" "")
file(WRITE "${_boringssl}/include/openssl/is_boringssl.h" "")
configure("a BoringSSL prefix" "${_boringssl}" _rc _text)
if(NOT _rc EQUAL 0)
	prefix_fail("a BoringSSL prefix: the configure failed: ${_text}")
endif()
if(NOT _text MATCHES "tls target: OpenSSL::SSL")
	prefix_fail("a BoringSSL prefix: no OpenSSL::SSL target: ${_text}")
endif()

# An outer target replaces the target of the module, so the module checks its
# include folders.
configure("an outer target with no is_boringssl.h" "" _rc _text
	-DTAU_PARSER_BUILD_NET=ON "-DOUTER_TLS_INCLUDE=${_plain}/include")
if(_rc EQUAL 0)
	prefix_fail("an outer target with no is_boringssl.h: the configure passed")
endif()
if(NOT _text MATCHES "The target OpenSSL::SSL holds no BoringSSL package")
	prefix_fail("an outer target with no is_boringssl.h: no BoringSSL error: ${_text}")
endif()

configure("an outer crypto target with no is_boringssl.h" "" _rc _text
	-DTAU_PARSER_BUILD_NET=ON "-DOUTER_CRYPTO_INCLUDE=${_plain}/include")
if(_rc EQUAL 0)
	prefix_fail("an outer crypto target with no is_boringssl.h: the configure passed")
endif()
if(NOT _text MATCHES "The target OpenSSL::Crypto holds no BoringSSL package")
	prefix_fail("an outer crypto target with no is_boringssl.h: no BoringSSL error: ${_text}")
endif()

configure("an outer BoringSSL target" "" _rc _text -DTAU_PARSER_BUILD_NET=ON
	"-DOUTER_TLS_INCLUDE=${_boringssl}/include"
	"-DOUTER_CRYPTO_INCLUDE=${_boringssl}/include")
if(NOT _rc EQUAL 0)
	prefix_fail("an outer BoringSSL target: the configure failed: ${_text}")
endif()
if(NOT _text MATCHES "tls target: OpenSSL::SSL")
	prefix_fail("an outer BoringSSL target: no OpenSSL::SSL target: ${_text}")
endif()

configure("an outer ssl target that links crypto" "" _rc _text
	-DTAU_PARSER_BUILD_NET=ON -DOUTER_TLS_LINK_ONLY=ON
	"-DOUTER_CRYPTO_INCLUDE=${_boringssl}/include")
if(NOT _rc EQUAL 0)
	prefix_fail("an outer ssl target that links crypto: the configure failed: ${_text}")
endif()

# add_subdirectory(boringssl) gives the include folder in a BUILD_INTERFACE.
set(_build_interface "$<BUILD_INTERFACE:${_boringssl}/include>")
configure("an outer target of the same build" "" _rc _text
	-DTAU_PARSER_BUILD_NET=ON "-DOUTER_TLS_INCLUDE=${_build_interface}"
	"-DOUTER_CRYPTO_INCLUDE=${_build_interface}")
if(NOT _rc EQUAL 0)
	prefix_fail("an outer target of the same build: the configure failed: ${_text}")
endif()

# configure_sdk(<case> <out-rc> <out-text> [cmake arguments...]): configure
# the consumer of the SDK fixture in a fresh build tree
function(configure_sdk what out_rc out_text)
	string(MAKE_C_IDENTIFIER "sdk ${what}" _tree)
	execute_process(COMMAND "${CMAKE_COMMAND}" ${_generator} ${_compiler}
			-S "${_root}/sdk-src" -B "${_root}/${_tree}" ${ARGN}
		RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
	set(${out_rc} "${_rc}" PARENT_SCOPE)
	set(${out_text} "${_out}${_err}" PARENT_SCOPE)
endfunction()

configure_sdk("no outer target" _rc _text)
if(NOT _rc EQUAL 0 OR NOT _text MATCHES "sdk config: found")
	prefix_fail("an SDK with no outer target: not found: ${_text}")
endif()

configure_sdk("an outer target with no is_boringssl.h" _rc _text
	"-DOUTER_TLS_INCLUDE=${_plain}/include")
if(_rc EQUAL 0)
	prefix_fail("an SDK after an outer target with no is_boringssl.h: found")
endif()
if(NOT _text MATCHES "The target OpenSSL::SSL holds no BoringSSL package")
	prefix_fail("an SDK after an outer target with no is_boringssl.h: no BoringSSL error: ${_text}")
endif()

configure_sdk("an outer crypto target with no is_boringssl.h" _rc _text
	"-DOUTER_CRYPTO_INCLUDE=${_plain}/include")
if(NOT _text MATCHES "The target OpenSSL::Crypto holds no BoringSSL package")
	prefix_fail("an SDK after an outer crypto target with no is_boringssl.h: no BoringSSL error: ${_text}")
endif()

configure_sdk("an outer BoringSSL target" _rc _text
	-DOUTER_TLS_LINK_ONLY=ON "-DOUTER_CRYPTO_INCLUDE=${_boringssl}/include")
if(NOT _rc EQUAL 0 OR NOT _text MATCHES "sdk config: found")
	prefix_fail("an SDK after an outer BoringSSL target: not found: ${_text}")
endif()

configure_sdk("an outer target of the same build" _rc _text
	-DOUTER_TLS_LINK_ONLY=ON "-DOUTER_CRYPTO_INCLUDE=${_build_interface}")
if(NOT _rc EQUAL 0 OR NOT _text MATCHES "sdk config: found")
	prefix_fail("an SDK after an outer target of the same build: not found: ${_text}")
endif()

file(REMOVE_RECURSE "${_root}")
