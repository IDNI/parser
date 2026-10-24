# To view the license please visit
# https://github.com/IDNI/parser/blob/main/LICENSE.md

# A consumer adds the parser with add_subdirectory and runs a fake producer
# with tau_deps_ensure_prefix from its own folder, with no TAU_BASH.

cmake_minimum_required(VERSION 3.22)

foreach(_v IN ITEMS SOURCE WORK GENERATOR CXX)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "tau-deps subdirectory: -D${_v}= is required")
	endif()
endforeach()

set(_consumer "${WORK}/consumer")
set(_prefix "${WORK}/entry/prefix")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${_consumer}" "${_prefix}")

# The fake producer prints a prefix as a store producer does.
file(WRITE "${_consumer}/producer.sh" "echo 'package prefix: ${_prefix}'\n")

file(WRITE "${_consumer}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(tau_deps_subdirectory_consumer CXX)

set(TAU_PARSER_BUILD_HEADER_ONLY ON CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_STATIC_LIBRARY OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(TAU_PARSER_BUILD_TGF OFF CACHE BOOL "" FORCE)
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

include("${PARSER_SOURCE}/cmake/tau-deps.cmake")
tau_deps_ensure_prefix(fake "${CMAKE_CURRENT_SOURCE_DIR}/producer.sh" _prefix)
message(STATUS "tau-deps subdirectory: prefix ${_prefix}")
]=])

set(_args "-DCMAKE_CXX_COMPILER=${CXX}" -DCMAKE_BUILD_TYPE=Release
	-DFETCHCONTENT_FULLY_DISCONNECTED=ON "-DPARSER_SOURCE=${SOURCE}")
if(CC)
	list(APPEND _args "-DCMAKE_C_COMPILER=${CC}")
endif()
# In store mode the source is empty, and only the prefix keeps the network out.
if(UNORDERED_DENSE_PREFIX AND EXISTS "${UNORDERED_DENSE_PREFIX}")
	list(APPEND _args
		"-DTAU_PARSER_UNORDERED_DENSE_PREFIX=${UNORDERED_DENSE_PREFIX}")
elseif(UNORDERED_DENSE_SOURCE AND EXISTS "${UNORDERED_DENSE_SOURCE}")
	list(APPEND _args "-DUNORDERED_DENSE_SOURCE=${UNORDERED_DENSE_SOURCE}")
endif()

execute_process(
	COMMAND "${CMAKE_COMMAND}" -S "${_consumer}" -B "${_consumer}/build"
		-G "${GENERATOR}" ${_args}
	RESULT_VARIABLE _rc
	OUTPUT_VARIABLE _out
	ERROR_VARIABLE _out)
if(NOT _rc EQUAL 0)
	message(FATAL_ERROR "tau-deps subdirectory: the consumer configure "
		"failed (${_rc}):\n${_out}")
endif()
string(FIND "${_out}" "tau-deps subdirectory: prefix ${_prefix}" _at)
if(_at EQUAL -1)
	message(FATAL_ERROR "tau-deps subdirectory: the consumer got another "
		"prefix:\n${_out}")
endif()

file(REMOVE_RECURSE "${WORK}")
message(STATUS "tau-deps subdirectory: passed")
