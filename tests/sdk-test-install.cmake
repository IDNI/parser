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
set(SDK_EXTRA_ARGS "-DCMAKE_INSTALL_BINDIR=${SDK_BINDIR}")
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
