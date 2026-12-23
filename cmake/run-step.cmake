# Usage: cmake -P run-step.cmake -- <command>...
# Runs one build step and names the command and its exit code when it fails.
# The system can end a program that gives no text, so the build log needs both.

if(CMAKE_ARGC LESS 5 OR NOT CMAKE_ARGV3 STREQUAL "--")
	message(FATAL_ERROR "usage: cmake -P run-step.cmake -- <command>...")
endif()

set(_command "")
set(_text "")
math(EXPR _last "${CMAKE_ARGC} - 1")
foreach(_i RANGE 4 ${_last})
	# A semicolon in an argument must not split it into two.
	string(REPLACE ";" "\\;" _arg "${CMAKE_ARGV${_i}}")
	list(APPEND _command "${_arg}")
	string(APPEND _text " ${CMAKE_ARGV${_i}}")
endforeach()
execute_process(COMMAND ${_command} RESULT_VARIABLE _rc)
if(NOT _rc STREQUAL "0")
	message(FATAL_ERROR
		"build step: exit code ${_rc} of the command:\n ${_text}")
endif()
