# Self-check of cmake/tau-toolchain-guard.cmake: a kept cache with the same
# toolchain file configures, another file stops the configure, and a fresh
# configure takes the new file. A mismatch is a FATAL_ERROR.

cmake_minimum_required(VERSION 3.24...3.31)

if(CMAKE_ARGC LESS 5)
	message(FATAL_ERROR "usage: cmake -P tau-toolchain-guard-self-check.cmake "
		"<module> <temp-dir>")
endif()
set(_module "${CMAKE_ARGV3}")
string(RANDOM LENGTH 12 _token)
get_filename_component(_root
	"${CMAKE_ARGV4}/tau-toolchain-guard-self-check-${_token}" ABSOLUTE)
file(MAKE_DIRECTORY "${_root}/src")
file(WRITE "${_root}/src/one.cmake" "")
file(WRITE "${_root}/src/two.cmake" "")
file(WRITE "${_root}/src/CMakeLists.txt"
	"cmake_minimum_required(VERSION 3.10...3.31)\n"
	"include(\"${_module}\")\n"
	"project(guard NONE)\n")

# Configure with the toolchain file @p toolchain and the extra @p ARGN.
function(configure toolchain out_rc out_text)
	execute_process(COMMAND "${CMAKE_COMMAND}" ${ARGN}
			-S "${_root}/src" -B "${_root}/build"
			"-DCMAKE_TOOLCHAIN_FILE=${toolchain}"
		RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
	set(${out_rc} "${_rc}" PARENT_SCOPE)
	set(${out_text} "${_out}" PARENT_SCOPE)
endfunction()

macro(fail what)
	file(REMOVE_RECURSE "${_root}")
	message(FATAL_ERROR "toolchain guard self-check: ${what}:\n${_text}")
endmacro()

configure(one.cmake _rc _text)
if(NOT _rc EQUAL 0)
	fail("the first configure failed")
endif()
configure(one.cmake _rc _text)
if(NOT _rc EQUAL 0)
	fail("a kept cache with the same toolchain file failed")
endif()
configure("${_root}/src/one.cmake" _rc _text)
if(NOT _rc EQUAL 0)
	fail("the absolute path of the same toolchain file failed")
endif()
configure(two.cmake _rc _text)
if(_rc EQUAL 0 OR NOT _text MATCHES "--keep-cache")
	fail("a kept cache with another toolchain file did not stop")
endif()
configure(two.cmake _rc _text --fresh)
if(NOT _rc EQUAL 0)
	fail("a fresh configure with another toolchain file failed")
endif()

file(REMOVE_RECURSE "${_root}")
message(STATUS "toolchain guard self-check: passed")
