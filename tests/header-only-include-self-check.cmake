# To view the license please visit
# https://github.com/IDNI/parser/blob/main/LICENSE.md

# Configures a header-only tauparser consumer that calls generate_parser() and
# includes parser.h through the library that generate_parser() makes.

cmake_minimum_required(VERSION 3.22)

set(_required SOURCE WORK GENERATOR CXX)
foreach(_v IN LISTS _required)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "header-only include: -D${_v}= is required")
	endif()
endforeach()
if(NOT JOBS)
	set(JOBS 1)
endif()

set(_consumer "${WORK}/consumer")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${_consumer}/src")
file(COPY "${SOURCE}/tests/fixtures/header_only_consumer.tgf"
	DESTINATION "${_consumer}")

function(run what)
	execute_process(COMMAND ${ARGN}
		RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out
		ERROR_VARIABLE _out)
	if(NOT _rc EQUAL 0)
		message(FATAL_ERROR "header-only include: ${what} failed (${_rc}):\n"
			"${_out}")
	endif()
endfunction()

set(_dense_arg "")
# In store mode the source is empty, and only the prefix keeps the network out.
if(UNORDERED_DENSE_PREFIX AND EXISTS "${UNORDERED_DENSE_PREFIX}")
	set(_dense_arg
		"-DTAU_PARSER_UNORDERED_DENSE_PREFIX=${UNORDERED_DENSE_PREFIX}")
elseif(UNORDERED_DENSE_SOURCE AND EXISTS "${UNORDERED_DENSE_SOURCE}")
	set(_dense_arg
		"-DUNORDERED_DENSE_SOURCE=${UNORDERED_DENSE_SOURCE}")
endif()

file(WRITE "${_consumer}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(header_only_include_consumer CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(TAU_PARSER_BUILD_HEADER_ONLY ON CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_STATIC_LIBRARY OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_TGF ON CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_DOC OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_DONT_USE_FTXUI ON CACHE BOOL "" FORCE)
set(TAU_PARSER_LTO OFF CACHE BOOL "" FORCE)
if(UNORDERED_DENSE_SOURCE)
	set(FETCHCONTENT_SOURCE_DIR_UNORDERED_DENSE
		"${UNORDERED_DENSE_SOURCE}" CACHE PATH "" FORCE)
endif()

add_subdirectory("${PARSER_SOURCE}" "${CMAKE_BINARY_DIR}/tauparser"
	EXCLUDE_FROM_ALL)

include("${PARSER_SOURCE}/cmake/host-tools.cmake")
# a tgf of the test build saves the tgf build of this consumer
if(PREBUILT_TGF)
	set(TAU_TGF_EXECUTABLE "${PREBUILT_TGF}")
	set(TAU_TGF_DEPEND "")
endif()
include("${PARSER_SOURCE}/cmake/generate-parser.cmake")

set(_grammar "${CMAKE_CURRENT_SOURCE_DIR}/header_only_consumer.tgf")
generate_parser("${_grammar}")

add_executable(consumer src/main.cpp)
target_link_libraries(consumer PRIVATE header_only_consumer_parser)
]=])

file(WRITE "${_consumer}/src/main.cpp" [=[
#include "parser.h"
#include "header_only_consumer_parser.generated.h"

int main() {
	header_only_consumer_parser p;
	auto r = p.parse("x", 1);
	return r.found ? 0 : 1;
}
]=])

# The outer build gives the unordered_dense source or prefix, so a fetch is a
# fault.
set(_compilers "-DCMAKE_CXX_COMPILER=${CXX}" -DFETCHCONTENT_FULLY_DISCONNECTED=ON)
if(CC)
	list(APPEND _compilers "-DCMAKE_C_COMPILER=${CC}")
endif()
if(CXX_COMPILER_LAUNCHER)
	list(APPEND _compilers
		"-DCMAKE_CXX_COMPILER_LAUNCHER=${CXX_COMPILER_LAUNCHER}")
endif()
set(_tgf_arg "")
if(TGF)
	if(NOT EXISTS "${TGF}")
		message(FATAL_ERROR "header-only include: no tgf '${TGF}'")
	endif()
	set(_tgf_arg "-DPREBUILT_TGF=${TGF}")
endif()

run("consumer configure"
	"${CMAKE_COMMAND}"
	-S "${_consumer}"
	-B "${_consumer}/build"
	-G "${GENERATOR}"
	${_compilers}
	# the parser build type with no optimization halves the compile of parser.h
	-DCMAKE_BUILD_TYPE=Devel
	"-DPARSER_SOURCE=${SOURCE}"
	"-DTAU_BUILD_JOBS=${JOBS}"
	${_dense_arg}
	${_tgf_arg})
run("consumer build"
	"${CMAKE_COMMAND}"
	--build "${_consumer}/build"
	--target consumer
	--parallel "${JOBS}")
find_program(_exe consumer PATHS "${_consumer}/build" NO_DEFAULT_PATH
	NO_CACHE)
if(NOT _exe)
	message(FATAL_ERROR "header-only include: no consumer executable")
endif()
run("consumer run" "${_exe}")

file(REMOVE_RECURSE "${WORK}")
message(STATUS "header-only include: passed")
