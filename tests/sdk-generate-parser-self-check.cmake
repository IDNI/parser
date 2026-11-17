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
file(WRITE "${_consumer}/sdk_generate_utf8.tgf" "start => '€' 'x'.\n")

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
generate_parser("${CMAKE_CURRENT_SOURCE_DIR}/sdk_generate_utf8.tgf" UTF8
	TGF_ARGS --namespace sdk_u8)
add_executable(consumer src/main.cpp)
target_link_libraries(consumer PRIVATE sdk_generate_consumer_parser
	sdk_generate_utf8_parser)
add_custom_command(TARGET consumer POST_BUILD COMMAND consumer VERBATIM)
]=])

file(WRITE "${_consumer}/src/main.cpp" [=[
#include <type_traits>

#include "parser.h"
#include "sdk_generate_consumer_parser.generated.h"
#include "sdk_generate_utf8_parser.generated.h"

static_assert(std::is_same_v<sdk_u8::sdk_generate_utf8_parser::terminal_type,
	char32_t>, "UTF8 gives a parser of code points");

int main() {
	sdk_generate_consumer_parser p;
	if (!p.parse("x", 1).found) return 1;
	sdk_u8::sdk_generate_utf8_parser u;
	const char euro_x[] = "\xE2\x82\xAC" "x";
	if (!u.parse(euro_x, 4).found) return 2;
	if (u.parse(euro_x, 3).found) return 3;
	return 0;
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

# A call with no option runs the plain command of the base form.
set(_ref_dir "${WORK}/reference")
file(MAKE_DIRECTORY "${_ref_dir}")
sdk_consumer_run("the reference tgf gen" "${CMAKE_COMMAND}" -E chdir
	"${_consumer}" "${_sdk_tgf}" sdk_generate_consumer.tgf gen
	--header-only false --output-dir "${_ref_dir}")
foreach(_suffix IN ITEMS .h .cpp)
	set(_name "sdk_generate_consumer_parser.generated${_suffix}")
	execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files
		"${_gen_dir}/${_name}" "${_ref_dir}/${_name}" RESULT_VARIABLE _rc)
	if(NOT _rc EQUAL 0)
		message(FATAL_ERROR "sdk generate-parser: ${_name} differs from "
			"the plain tgf gen output")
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
	generate_parser("${GRAMMAR}" ${GENERATE_ARGS})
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
check_generator_case(unknown-argument "unknown argument 'BOGUS'"
	-DGENERATE=ON -DGENERATE_ARGS=BOGUS "-DTAU_TGF_EXECUTABLE=${_sdk_tgf}")
file(RENAME "${_sdk_tgf}" "${_sdk_tgf}.disabled")
check_generator_case(library-only pass)
check_generator_case(generator-missing "TAU_TGF_EXECUTABLE" -DGENERATE=ON)
file(RENAME "${_sdk_tgf}.disabled" "${_sdk_tgf}")

file(REMOVE_RECURSE "${WORK}")
message(STATUS "sdk generate-parser: passed")
