# Install an SDK of the parser and build a consumer of it.

# cmake -DSOURCE=<parser source> -DWORK=<scratch dir> -DGENERATOR=<gen>
#   -DCXX=<compiler> [-DCC=<compiler>] [-DJOBS=<n>] [-DMODE=native|wasm]
#   [-DUNORDERED_DENSE_SOURCE=<dir>] [-DEMSCRIPTEN_DIR=<dir>] -P <this file>

# native: the SDK has no net library. Its consumer includes
# net/line_transport.h.

# line_server_asio.h includes Boost, so the SDK does not install it.

# wasm: the SDK exports tauparser_net with no Boost and no Threads, and its
# consumer links line_connect with the JSPI flags of the browser transport.

# The gate builds no wasm, so the wasm case runs only when the environment
# variable TAU_PARSER_SDK_WASM_CHECK is 1.

cmake_minimum_required(VERSION 3.22)

if(NOT MODE)
	set(MODE native)
endif()
if(NOT MODE STREQUAL "native" AND NOT MODE STREQUAL "wasm")
	message(FATAL_ERROR "sdk-consumer: -DMODE= must be native or wasm")
endif()
set(_required SOURCE WORK GENERATOR)
if(MODE STREQUAL "native")
	list(APPEND _required CXX)
endif()
foreach(_v IN LISTS _required)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "sdk-consumer: -D${_v}= is required")
	endif()
endforeach()
if(NOT JOBS)
	set(JOBS 1)
endif()

if(MODE STREQUAL "wasm")
	set(_toolchain
		"${EMSCRIPTEN_DIR}/cmake/Modules/Platform/Emscripten.cmake")
	if(NOT "$ENV{TAU_PARSER_SDK_WASM_CHECK}" STREQUAL "1")
		message(STATUS "sdk-consumer: skipped, "
			"set TAU_PARSER_SDK_WASM_CHECK=1 to build the wasm SDK")
		return()
	endif()
	if(NOT EXISTS "${_toolchain}")
		message(STATUS "sdk-consumer: skipped, no Emscripten in "
			"'${EMSCRIPTEN_DIR}'")
		return()
	endif()
endif()

set(_build "${WORK}/parser-build")
set(_sdk "${WORK}/sdk")
set(_consumer "${WORK}/consumer")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${_consumer}/src")

function(run what)
	execute_process(COMMAND ${ARGN} RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
	if(NOT _rc EQUAL 0)
		message(FATAL_ERROR "sdk-consumer: ${what} failed (${_rc}):\n${_out}")
	endif()
endfunction()

if(MODE STREQUAL "native")
	set(_compilers "-DCMAKE_CXX_COMPILER=${CXX}")
	if(CC)
		list(APPEND _compilers "-DCMAKE_C_COMPILER=${CC}")
	endif()
	set(_sdk_args -DTAU_PARSER_BUILD_NET=OFF)
	set(_targets tauparser_static)
	set(_consumer_args ${_compilers})
else()
	set(_compilers "")
	# as the SDK producer: the plain toolchain, not the wasm programs
	set(_sdk_args "-DCMAKE_TOOLCHAIN_FILE=${_toolchain}"
		-DTAU_PARSER_BUILD_NET=ON)
	set(_targets tauparser_static tauparser_net)
	set(_consumer_args "-DCMAKE_TOOLCHAIN_FILE=${_toolchain}")
endif()
# The test build fetched unordered_dense already, so the SDK needs no network.
if(UNORDERED_DENSE_SOURCE AND EXISTS "${UNORDERED_DENSE_SOURCE}")
	list(APPEND _sdk_args
		"-DFETCHCONTENT_SOURCE_DIR_UNORDERED_DENSE=${UNORDERED_DENSE_SOURCE}")
endif()

run("the SDK configure" "${CMAKE_COMMAND}" -S "${SOURCE}" -B "${_build}"
	-G "${GENERATOR}" ${_compilers} ${_sdk_args}
	-DCMAKE_BUILD_TYPE=Release
	"-DCMAKE_INSTALL_PREFIX=${_sdk}"
	-DTAU_PARSER_INSTALL=ON
	-DTAU_PARSER_BUILD_STATIC_LIBRARY=ON
	-DTAU_PARSER_BUILD_TGF=OFF
	-DTAU_PARSER_BUILD_TESTS=OFF
	-DTAU_PARSER_BUILD_EXAMPLES=OFF
	-DTAU_PARSER_DONT_USE_FTXUI=ON
	-DTAU_PARSER_LTO=OFF)
run("the SDK build" "${CMAKE_COMMAND}" --build "${_build}"
	--target ${_targets} --parallel "${JOBS}")
run("the SDK install" "${CMAKE_COMMAND}" --install "${_build}")
# unordered_dense is MIT, so the SDK that compiles it in ships its notice.
if(NOT EXISTS "${_sdk}/share/licenses/unordered_dense/LICENSE")
	message(FATAL_ERROR "sdk-consumer: the SDK has no unordered_dense license")
endif()
if(NOT EXISTS "${_sdk}/share/licenses/unicode_tables/LICENSE")
	message(FATAL_ERROR "sdk-consumer: the SDK has no unicode_tables license")
endif()
foreach(_name IN ITEMS unordered_dense unicode_tables)
	if(NOT EXISTS "${_sdk}/share/doc/tauparser/${_name}/LICENSE")
		message(FATAL_ERROR "sdk-consumer: the SDK doc folder has no ${_name} license")
	endif()
endforeach()

set(_include "${_sdk}/include/tauparser/net")
if(NOT EXISTS "${_include}/line_transport.h")
	message(FATAL_ERROR "sdk-consumer: net/line_transport.h is not installed")
endif()
if(EXISTS "${_include}/line_server_asio.h")
	message(FATAL_ERROR "sdk-consumer: net/line_server_asio.h is installed")
endif()

if(MODE STREQUAL "native")
	file(WRITE "${_consumer}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(sdk_consumer CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(tauparser CONFIG REQUIRED PATHS "${SDK}/cmake" NO_DEFAULT_PATH)
if(TARGET idni::tauparser_net)
	message(FATAL_ERROR "an SDK without net exports idni::tauparser_net")
endif()
add_executable(consumer src/main.cpp)
target_link_libraries(consumer PRIVATE idni::tauparser_static)
]=])
	file(WRITE "${_consumer}/src/main.cpp" [=[
#include "net/line_transport.h"

int main() {
	idni::line_limits limits;
	return limits.max_line == 0;
}
]=])
else()
	file(WRITE "${_consumer}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(sdk_consumer CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(tauparser CONFIG REQUIRED PATHS "${SDK}/cmake" NO_DEFAULT_PATH
	NO_CMAKE_FIND_ROOT_PATH)
if(NOT TARGET idni::tauparser_net)
	message(FATAL_ERROR "the wasm SDK exports no idni::tauparser_net")
endif()
foreach(_p INTERFACE_LINK_LIBRARIES INTERFACE_INCLUDE_DIRECTORIES)
	get_target_property(_v idni::tauparser_net ${_p})
	if(_v MATCHES "Threads|[Bb]oost")
		message(FATAL_ERROR "idni::tauparser_net ${_p} names '${_v}'")
	endif()
endforeach()
add_executable(consumer src/main.cpp)
target_link_libraries(consumer PRIVATE idni::tauparser_net)
]=])
	file(WRITE "${_consumer}/src/main.cpp" [=[
#include "net/line_transport.h"

int main() {
	auto r = idni::line_connect(idni::connect_target{});
	return r.has_value() ? 1 : 0;
}
]=])
endif()
run("the consumer configure" "${CMAKE_COMMAND}" -S "${_consumer}"
	-B "${_consumer}/build" -G "${GENERATOR}" ${_consumer_args}
	-DCMAKE_BUILD_TYPE=Release "-DSDK=${_sdk}")
if(MODE STREQUAL "native")
	run("the consumer build" "${CMAKE_COMMAND}" --build "${_consumer}/build")
else()
	execute_process(COMMAND "${CMAKE_COMMAND}" --build "${_consumer}/build"
		--verbose RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
	if(NOT _rc EQUAL 0)
		message(FATAL_ERROR
			"sdk-consumer: the consumer build failed (${_rc}):\n${_out}")
	endif()
	string(REGEX MATCH "[^\n]* -o consumer\\.js[^\n]*" _link "${_out}")
	foreach(_flag -sJSPI -fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0)
		string(FIND "${_link}" " ${_flag}" _at)
		if(_at EQUAL -1)
			message(FATAL_ERROR
				"sdk-consumer: the consumer link has no ${_flag}:\n${_out}")
		endif()
	endforeach()
	message(STATUS "sdk-consumer: the consumer link: ${_link}")
endif()

file(REMOVE_RECURSE "${WORK}")
message(STATUS "sdk-consumer: the ${MODE} SDK builds its consumer")
