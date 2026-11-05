# To view the license please visit
# https://github.com/IDNI/parser/blob/main/LICENSE.md

# Installs an SDK with tgf, then builds a consumer that calls generate_parser().

cmake_minimum_required(VERSION 3.22)

set(_required SOURCE WORK SDK_DIR GENERATOR CXX)
foreach(_v IN LISTS _required)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "sdk generate-parser: -D${_v}= is required")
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
file(RENAME "${_consumer}/header_only_consumer.tgf"
	"${_consumer}/sdk_generate_consumer.tgf")

# The target tau_test_sdk installs the SDK into SDK_DIR.
set(SDK_INSTALLED ON)
set(SDK_WORK "${SDK_DIR}")
set(SDK_BUILD_TGF ON)
set(SDK_ERROR_PREFIX "sdk generate-parser")
set(SDK_BINDIR "${SDK_DIR}/tools")
# a run that stopped before the rename back leaves the tgf away
foreach(_name IN ITEMS tgf tgf.exe)
	set(_away "${SDK_BINDIR}/${_name}.disabled")
	if(EXISTS "${_away}" AND NOT EXISTS "${SDK_BINDIR}/${_name}")
		file(RENAME "${_away}" "${SDK_BINDIR}/${_name}")
	endif()
endforeach()
include("${CMAKE_CURRENT_LIST_DIR}/sdk-consumer-install.inc.cmake")

if(NOT EXISTS "${_sdk}/cmake/generate-parser.cmake")
	message(FATAL_ERROR
		"sdk generate-parser: generate-parser.cmake is not installed")
endif()

file(WRITE "${_consumer}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(sdk_generate_parser_consumer CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(tauparser CONFIG REQUIRED PATHS "${SDK}/cmake" NO_DEFAULT_PATH)
set(_grammar "${CMAKE_CURRENT_SOURCE_DIR}/sdk_generate_consumer.tgf")
generate_parser("${_grammar}")
add_executable(consumer src/main.cpp)
target_link_libraries(consumer PRIVATE sdk_generate_consumer_parser)
add_custom_command(TARGET consumer POST_BUILD COMMAND consumer VERBATIM)
]=])

file(WRITE "${_consumer}/src/main.cpp" [=[
#include "parser.h"
#include "sdk_generate_consumer_parser.generated.h"

int main() {
	sdk_generate_consumer_parser p;
	auto r = p.parse("x", 1);
	return r.found ? 0 : 1;
}
]=])

sdk_consumer_run("the consumer configure" "${CMAKE_COMMAND}" -S "${_consumer}"
	-B "${_consumer}/build" -G "${GENERATOR}" ${_compilers}
	-DCMAKE_BUILD_TYPE=Release "-DSDK=${_sdk}")
sdk_consumer_run("the consumer build" "${CMAKE_COMMAND}" --build "${_consumer}/build"
	--target consumer --config Release --parallel "${JOBS}")

set(_grammar_dir "${_consumer}")
file(TO_CMAKE_PATH "${_grammar_dir}" _grammar_dir)
set(_gen_dir "${_consumer}/build/generated/parser/sdk_generate_consumer")
foreach(_suffix IN ITEMS .h .cpp)
	set(_gen "${_gen_dir}/sdk_generate_consumer_parser.generated${_suffix}")
	if(NOT EXISTS "${_gen}")
		message(FATAL_ERROR "sdk generate-parser: missing ${_gen}")
	endif()
	file(READ "${_gen}" _text)
	string(FIND "${_text}" "${_grammar_dir}" _pos)
	if(NOT _pos EQUAL -1)
		message(FATAL_ERROR "sdk generate-parser: absolute grammar dir in "
			"${_gen}")
	endif()
	if(NOT _text MATCHES "sdk_generate_consumer\\.tgf")
		message(FATAL_ERROR "sdk generate-parser: grammar file name missing "
			"from ${_gen}")
	endif()
endforeach()

set(_cases "${WORK}/cases")
file(MAKE_DIRECTORY "${_cases}")
file(WRITE "${_cases}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(sdk_generator_cases CXX)
if(CROSS_MODE)
	set(CMAKE_CROSSCOMPILING TRUE)
endif()
find_package(tauparser CONFIG REQUIRED PATHS "${SDK}/cmake" NO_DEFAULT_PATH)
if(GENERATE)
	generate_parser("${GRAMMAR}")
endif()
]=])
function(check_generator_case name expected)
	execute_process(COMMAND "${CMAKE_COMMAND}" -S "${_cases}"
		-B "${_cases}/${name}" -G "${GENERATOR}" ${_compilers}
		"-DSDK=${_sdk}" "-DGRAMMAR=${_consumer}/sdk_generate_consumer.tgf"
		${ARGN} RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
	string(FIND "${_out}" "${expected}" _pos)
	if(expected STREQUAL "pass")
		if(NOT _rc EQUAL 0)
			message(FATAL_ERROR "sdk generate-parser: ${name} failed:\n${_out}")
		endif()
	elseif(_rc EQUAL 0 OR _pos EQUAL -1)
		message(FATAL_ERROR "sdk generate-parser: ${name} needs '${expected}':\n${_out}")
	endif()
endfunction()
check_generator_case(executable-only pass -DGENERATE=ON
	"-DTAU_TGF_EXECUTABLE=${_sdk_tgf}")
check_generator_case(cross-explicit pass -DGENERATE=ON -DCROSS_MODE=ON
	"-DTAU_TGF_EXECUTABLE=${_sdk_tgf}")
check_generator_case(cross-missing "tau_deps_resolve_host_tgf" -DGENERATE=ON
	-DCROSS_MODE=ON)
file(RENAME "${_sdk_tgf}" "${_sdk_tgf}.disabled")
check_generator_case(library-only pass)
check_generator_case(generator-missing "TAU_TGF_EXECUTABLE" -DGENERATE=ON)
file(RENAME "${_sdk_tgf}.disabled" "${_sdk_tgf}")

file(REMOVE_RECURSE "${WORK}")
message(STATUS "sdk generate-parser: passed")
