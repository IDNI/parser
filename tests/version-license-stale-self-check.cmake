# To view the license please visit
# https://github.com/IDNI/parser/blob/main/LICENSE.md

# Builds a consumer of a parser copy that holds a stale src/version_license.h.
# The consumer must read the generated header, and the configure must warn.

cmake_minimum_required(VERSION 3.22)

foreach(_v IN ITEMS SOURCE WORK GENERATOR CXX)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "version-license-stale: -D${_v}= is required")
	endif()
endforeach()

function(run what out_var)
	execute_process(COMMAND ${ARGN}
		RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out
		ERROR_VARIABLE _out)
	if(NOT _rc EQUAL 0)
		message(FATAL_ERROR "version-license-stale: ${what} failed (${_rc}):\n"
			"${_out}")
	endif()
	set(${out_var} "${_out}" PARENT_SCOPE)
endfunction()

set(_parser "${WORK}/parser")
set(_consumer "${WORK}/consumer")
set(_build "${WORK}/build")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${_parser}" "${_consumer}")
file(COPY "${SOURCE}/CMakeLists.txt" "${SOURCE}/VERSION" "${SOURCE}/LICENSE.md"
	"${SOURCE}/README.md" "${SOURCE}/NOTICE.txt"
	"${SOURCE}/cmake" "${SOURCE}/src" DESTINATION "${_parser}")

set(_stale_version "0.0.0")
file(WRITE "${_parser}/src/version_license.h" "namespace idni::tauparser {
inline constexpr char version[] = \"${_stale_version}\";
}
")

file(WRITE "${_consumer}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(version_license_stale_consumer CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(TAU_PARSER_BUILD_HEADER_ONLY ON CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_STATIC_LIBRARY OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_TGF OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_DOC OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_DONT_USE_FTXUI ON CACHE BOOL "" FORCE)
set(TAU_PARSER_LTO OFF CACHE BOOL "" FORCE)
add_subdirectory("${PARSER_COPY}" "${CMAKE_BINARY_DIR}/tauparser" EXCLUDE_FROM_ALL)
add_executable(print_version main.cpp)
target_link_libraries(print_version PRIVATE tauparser)
# The header-only tauparser target gives no include folder of defs.h.
target_include_directories(print_version PRIVATE "${PARSER_COPY}/src")
]=])
file(WRITE "${_consumer}/main.cpp" [=[
#include <cstdio>
#include "defs.h"
int main() { std::puts(idni::tauparser::version); }
]=])

# The outer build gives the unordered_dense source or prefix, so a fetch is a
# fault.
set(_args -DFETCHCONTENT_FULLY_DISCONNECTED=ON)
if(CC)
	list(APPEND _args "-DCMAKE_C_COMPILER=${CC}")
endif()
# In store mode the source is empty, and only the prefix keeps the network out.
if(UNORDERED_DENSE_PREFIX AND EXISTS "${UNORDERED_DENSE_PREFIX}")
	list(APPEND _args
		"-DTAU_PARSER_UNORDERED_DENSE_PREFIX=${UNORDERED_DENSE_PREFIX}")
elseif(UNORDERED_DENSE_SOURCE AND EXISTS "${UNORDERED_DENSE_SOURCE}")
	list(APPEND _args
		"-DFETCHCONTENT_SOURCE_DIR_UNORDERED_DENSE=${UNORDERED_DENSE_SOURCE}")
endif()

run("the configure" _configure "${CMAKE_COMMAND}" -S "${_consumer}" -B "${_build}"
	-G "${GENERATOR}" "-DCMAKE_CXX_COMPILER=${CXX}" ${_args}
	-DCMAKE_BUILD_TYPE=Release "-DPARSER_COPY=${_parser}")
run("the build" _ignored "${CMAKE_COMMAND}" --build "${_build}"
	--target print_version --config Release)
find_program(_print_version NAMES print_version print_version.exe
	HINTS "${_build}" "${_build}/Release" NO_DEFAULT_PATH NO_CACHE)
if(NOT _print_version)
	message(FATAL_ERROR "version-license-stale: no print_version program")
endif()
run("the program" _version "${_print_version}")
string(STRIP "${_version}" _version)

if(_version STREQUAL _stale_version)
	message(FATAL_ERROR "version-license-stale: the build reads the stale "
		"src/version_license.h, version is ${_version}")
endif()
if(NOT _configure MATCHES "src/version_license.h")
	message(FATAL_ERROR "version-license-stale: the configure gives no "
		"warning about src/version_license.h:\n${_configure}")
endif()

# A stale copy holds a wrong version, so the SDK must not ship it.
set(_sdk_build "${WORK}/sdk-build")
set(_sdk "${WORK}/sdk")
run("the SDK configure" _ignored "${CMAKE_COMMAND}" -S "${_parser}"
	-B "${_sdk_build}" -G "${GENERATOR}" "-DCMAKE_CXX_COMPILER=${CXX}" ${_args}
	-DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=${_sdk}"
	-DTAU_PARSER_INSTALL=ON
	-DTAU_PARSER_BUILD_HEADER_ONLY=ON
	-DTAU_PARSER_BUILD_STATIC_LIBRARY=OFF
	-DTAU_PARSER_BUILD_SHARED_LIBRARY=OFF
	-DTAU_PARSER_BUILD_NET=OFF
	-DTAU_PARSER_BUILD_TGF=OFF
	-DTAU_PARSER_BUILD_TESTS=OFF
	-DTAU_PARSER_BUILD_EXAMPLES=OFF
	-DTAU_PARSER_BUILD_DOC=OFF
	-DTAU_PARSER_DONT_USE_FTXUI=ON
	-DTAU_PARSER_LTO=OFF)
run("the SDK install" _ignored "${CMAKE_COMMAND}" --install "${_sdk_build}"
	--config Release --component Library)
if(NOT EXISTS "${_sdk}/include/tauparser/tau_parser_version_license.h")
	message(FATAL_ERROR "version-license-stale: the SDK has no "
		"include/tauparser/tau_parser_version_license.h")
endif()
if(EXISTS "${_sdk}/include/tauparser/version_license.h")
	message(FATAL_ERROR "version-license-stale: the SDK installs the stale "
		"include/tauparser/version_license.h")
endif()
message(STATUS "version-license-stale: version is ${_version}")
