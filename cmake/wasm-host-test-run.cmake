# Usage: cmake -P wasm-host-test-run.cmake <skip code> <js file> -- <command>...
# CMake starts the test, so a host without a POSIX shell can run it too.

if(CMAKE_ARGC LESS 7 OR NOT CMAKE_ARGV5 STREQUAL "--")
	message(FATAL_ERROR
		"usage: cmake -P wasm-host-test-run.cmake <skip code> <js file> -- <command>...")
endif()
set(_skip_code "${CMAKE_ARGV3}")
set(_js "${CMAKE_ARGV4}")

if(NOT EXISTS "${_js}")
	message("TAU_WASM_HOST_TEST_SKIPPED: JavaScript file missing: ${_js}")
	# cmake_language(EXIT) is new in CMake 3.29. An older CMake skips through
	# the output line above.
	if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
		cmake_language(EXIT ${_skip_code})
	endif()
	return()
endif()

set(_command "")
math(EXPR _last "${CMAKE_ARGC} - 1")
foreach(_i RANGE 6 ${_last})
	# A semicolon in an argument must not split it into two.
	string(REPLACE ";" "\\;" _arg "${CMAKE_ARGV${_i}}")
	list(APPEND _command "${_arg}")
endforeach()
execute_process(COMMAND ${_command} RESULT_VARIABLE _rc)
if(_rc STREQUAL "0")
	return()
endif()
if(_rc MATCHES "^[0-9]+$" AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
	cmake_language(EXIT ${_rc})
endif()
message(FATAL_ERROR "wasm host test: the command exited with ${_rc}")
