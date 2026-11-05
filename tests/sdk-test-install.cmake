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

# tgf goes to a folder outside the SDK, so a test can take it away.
set(SDK_BUILD_TGF ON)
set(SDK_BUILD_TARGETS tauparser_static tgf)
set(SDK_ERROR_PREFIX "test sdk")
set(SDK_BINDIR "${WORK}/tools")
set(SDK_EXTRA_ARGS "-DCMAKE_INSTALL_BINDIR=${SDK_BINDIR}")
include("${CMAKE_CURRENT_LIST_DIR}/sdk-consumer-install.inc.cmake")
