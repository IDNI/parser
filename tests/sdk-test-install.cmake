# To view the license please visit
# https://github.com/IDNI/parser/blob/main/LICENSE.md

# Installs the SDK with tgf that the SDK consumer tests read, so that a test
# builds only its consumer. The target tau_test_sdk runs it.

cmake_minimum_required(VERSION 3.22)

set(_required SOURCE WORK GENERATOR CXX)
foreach(_v IN LISTS _required)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "test sdk: -D${_v}= is required")
	endif()
endforeach()
if(NOT JOBS)
	set(JOBS 1)
endif()
# Without the launcher of the outer build, the SDK compiles each object again.
foreach(_v C_COMPILER_LAUNCHER CXX_COMPILER_LAUNCHER)
	if(NOT DEFINED ${_v})
		message(FATAL_ERROR "test sdk: -D${_v}= is required, empty for none")
	endif()
endforeach()

# tgf goes to a folder outside the SDK, so a test can take it away.
set(SDK_BUILD_TGF ON)
set(SDK_BUILD_TARGETS tauparser_static tgf)
set(SDK_ERROR_PREFIX "test sdk")
set(SDK_BINDIR "${WORK}/tools")
# The value of serve stays in the cache of an earlier SDK build, so the default
# gives it too.
set(SDK_EXTRA_ARGS "-DCMAKE_INSTALL_BINDIR=${SDK_BINDIR}"
	-DTAU_PARSER_BUILD_SERVE=OFF)
# The default SDK has no FTXUI and no serve. SDK_MAIN_SETTINGS takes the values
# of the outer build. TAU_PARSER_BUILD_CONNECT stays off, because the install
# needs each program and the SDK builds only tgf.
if(SDK_MAIN_SETTINGS)
	list(APPEND SDK_EXTRA_ARGS -DTAU_PARSER_DEPS_FROM_STORE=ON
		"-DTAU_PARSER_DONT_USE_FTXUI=${DONT_USE_FTXUI}"
		"-DTAU_PARSER_BUILD_SERVE=${BUILD_SERVE}"
		"-DTAU_PARSER_FTXUI_PREFIX=${FTXUI_PREFIX}"
		"-DTAU_BOOST_INCLUDE_DIR=${BOOST_INCLUDE_DIR}"
		"-DTAU_PARSER_BOOST_HEADERS_PREFIX=${BOOST_HEADERS_PREFIX}"
		"-DTAU_PARSER_BORINGSSL_PREFIX=${BORINGSSL_PREFIX}")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/sdk-consumer-install.inc.cmake")

if(NOT CXX_COMPILER_LAUNCHER STREQUAL "")
	file(STRINGS "${WORK}/parser-build/CMakeCache.txt" _launcher
		REGEX "^CMAKE_CXX_COMPILER_LAUNCHER:")
	string(REGEX REPLACE "^[^=]*=" "" _launcher "${_launcher}")
	if(NOT _launcher STREQUAL CXX_COMPILER_LAUNCHER)
		message(FATAL_ERROR "test sdk: the SDK build has the launcher "
			"'${_launcher}', not '${CXX_COMPILER_LAUNCHER}'")
	endif()
endif()

# Another SDK passes the same tests, so only this check shows a wrong setting.
set(_wanted_TAU_PARSER_DONT_USE_FTXUI ON)
set(_wanted_TAU_PARSER_BUILD_SERVE OFF)
if(SDK_MAIN_SETTINGS)
	set(_wanted_TAU_PARSER_DONT_USE_FTXUI "${DONT_USE_FTXUI}")
	set(_wanted_TAU_PARSER_BUILD_SERVE "${BUILD_SERVE}")
endif()
foreach(_v TAU_PARSER_DONT_USE_FTXUI TAU_PARSER_BUILD_SERVE)
	file(STRINGS "${WORK}/parser-build/CMakeCache.txt" _value REGEX "^${_v}:")
	string(REGEX REPLACE "^[^=]*=" "" _value "${_value}")
	if(NOT _value STREQUAL _wanted_${_v})
		message(FATAL_ERROR "test sdk: the SDK build has ${_v}="
			"'${_value}', not '${_wanted_${_v}}'")
	endif()
endforeach()
