# Install an SDK of the parser and build a consumer of it.

# cmake -DSOURCE=<parser source> -DWORK=<scratch dir> -DGENERATOR=<gen>
#   -DCXX=<compiler> [-DCC=<compiler>] [-DJOBS=<n>]
#   [-DUNORDERED_DENSE_SOURCE=<dir>] -P sdk-consumer-self-check.cmake

# The SDK has no net library. Its consumer includes net/line_transport.h.

# line_server_asio.h includes Boost, so the SDK does not install it.

cmake_minimum_required(VERSION 3.22)

foreach(_v SOURCE WORK GENERATOR CXX)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "sdk-consumer: -D${_v}= is required")
	endif()
endforeach()
if(NOT JOBS)
	set(JOBS 1)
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

set(_compilers "-DCMAKE_CXX_COMPILER=${CXX}")
if(CC)
	list(APPEND _compilers "-DCMAKE_C_COMPILER=${CC}")
endif()
set(_deps "")
# The test build fetched unordered_dense already, so the SDK needs no network.
if(UNORDERED_DENSE_SOURCE AND EXISTS "${UNORDERED_DENSE_SOURCE}")
	list(APPEND _deps
		"-DFETCHCONTENT_SOURCE_DIR_UNORDERED_DENSE=${UNORDERED_DENSE_SOURCE}")
endif()

run("the SDK configure" "${CMAKE_COMMAND}" -S "${SOURCE}" -B "${_build}"
	-G "${GENERATOR}" ${_compilers} ${_deps}
	-DCMAKE_BUILD_TYPE=Release
	"-DCMAKE_INSTALL_PREFIX=${_sdk}"
	-DTAU_PARSER_INSTALL=ON
	-DTAU_PARSER_BUILD_STATIC_LIBRARY=ON
	-DTAU_PARSER_BUILD_NET=OFF
	-DTAU_PARSER_BUILD_TGF=OFF
	-DTAU_PARSER_BUILD_TESTS=OFF
	-DTAU_PARSER_BUILD_EXAMPLES=OFF
	-DTAU_PARSER_DONT_USE_FTXUI=ON
	-DTAU_PARSER_LTO=OFF)
run("the SDK build" "${CMAKE_COMMAND}" --build "${_build}"
	--target tauparser_static --parallel "${JOBS}")
run("the SDK install" "${CMAKE_COMMAND}" --install "${_build}")

set(_include "${_sdk}/include/tauparser/net")
if(NOT EXISTS "${_include}/line_transport.h")
	message(FATAL_ERROR "sdk-consumer: net/line_transport.h is not installed")
endif()
if(EXISTS "${_include}/line_server_asio.h")
	message(FATAL_ERROR "sdk-consumer: net/line_server_asio.h is installed")
endif()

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
run("the consumer configure" "${CMAKE_COMMAND}" -S "${_consumer}"
	-B "${_consumer}/build" -G "${GENERATOR}" ${_compilers}
	-DCMAKE_BUILD_TYPE=Release "-DSDK=${_sdk}")
run("the consumer build" "${CMAKE_COMMAND}" --build "${_consumer}/build")

file(REMOVE_RECURSE "${WORK}")
message(STATUS "sdk-consumer: the SDK without net builds its consumer")
