# To view the license please visit
# https://github.com/IDNI/parser/blob/main/LICENSE.md

# Resolve the doctest package through cmake/tau-deps.cmake, check the header
# against the sha256 field of its manifest, and build and run one doctest case.

cmake_minimum_required(VERSION 3.22)

set(_required SOURCE WORK GENERATOR CXX)
foreach(_v IN LISTS _required)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "doctest consumer: -D${_v}= is required")
	endif()
endforeach()
if(NOT JOBS)
	set(JOBS 1)
endif()

set(_consumer "${WORK}/consumer")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${_consumer}")

function(run what)
	execute_process(COMMAND ${ARGN}
		RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out
		ERROR_VARIABLE _out)
	if(NOT _rc EQUAL 0)
		message(FATAL_ERROR "doctest consumer: ${what} failed (${_rc}):\n"
			"${_out}")
	endif()
	set(run_output "${_out}" PARENT_SCOPE)
endfunction()

file(WRITE "${_consumer}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(doctest_consumer CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include("${PARSER_SOURCE}/cmake/tau-deps.cmake")
tau_deps_producer_script(_script "${PARSER_SOURCE}" doctest)
tau_deps_ensure_prefix(doctest "${_script}" _prefix)
get_filename_component(_entry "${_prefix}" DIRECTORY)
file(READ "${_entry}/manifest.json" _manifest)
string(JSON _version GET "${_manifest}" fields version)
string(JSON _sha256 GET "${_manifest}" fields sha256)
file(SHA256 "${_prefix}/include/doctest/doctest.h" _actual)
if(NOT _version STREQUAL "2.4.11")
	message(FATAL_ERROR "doctest manifest version: ${_version}")
endif()
if(NOT _sha256 STREQUAL _actual)
	message(FATAL_ERROR "doctest header ${_actual}, manifest ${_sha256}")
endif()
if(NOT EXISTS "${_prefix}/share/licenses/doctest/LICENSE.txt")
	message(FATAL_ERROR "the doctest package has no license file")
endif()
add_executable(consumer main.cpp)
target_include_directories(consumer SYSTEM PRIVATE "${_prefix}/include")
]=])

file(WRITE "${_consumer}/main.cpp" [=[
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

TEST_CASE("the consumer reads the doctest package") {
	CHECK(1 + 1 == 2);
}
]=])

run("consumer configure"
	"${CMAKE_COMMAND}"
	-S "${_consumer}"
	-B "${_consumer}/build"
	-G "${GENERATOR}"
	"-DCMAKE_CXX_COMPILER=${CXX}"
	-DCMAKE_BUILD_TYPE=Release
	"-DPARSER_SOURCE=${SOURCE}"
	"-DTAU_BUILD_JOBS=${JOBS}")
run("consumer build"
	"${CMAKE_COMMAND}"
	--build "${_consumer}/build"
	--parallel "${JOBS}")
find_program(_exe consumer PATHS "${_consumer}/build" NO_DEFAULT_PATH
	NO_CACHE)
if(NOT _exe)
	message(FATAL_ERROR "doctest consumer: no consumer executable")
endif()
run("consumer run" "${_exe}")
if(NOT run_output MATCHES "1 passed")
	message(FATAL_ERROR "doctest consumer: the case did not pass:\n"
		"${run_output}")
endif()

file(REMOVE_RECURSE "${WORK}")
message(STATUS "doctest consumer: passed")
