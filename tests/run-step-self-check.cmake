# Checks that a failed build step names its command and its exit code.
# Usage: cmake -DRUN_STEP=<file> [-DBASH=<bash> -DROUNDTRIP=<script>]
#        -P run-step-self-check.cmake

function(expect_step want_rc want_text)
	execute_process(COMMAND "${CMAKE_COMMAND}" -P "${RUN_STEP}" ${ARGN}
		RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
	# CMake wraps the lines of an error message.
	string(REGEX REPLACE "[ \r\n]+" " " text "${out}${err}")
	if(want_rc STREQUAL "0" AND NOT rc STREQUAL "0")
		message(FATAL_ERROR "a good step failed with ${rc}: ${text}")
	elseif(NOT want_rc STREQUAL "0" AND rc STREQUAL "0")
		message(FATAL_ERROR "a failed step passed: ${ARGN}")
	endif()
	if(NOT text MATCHES "${want_text}")
		message(FATAL_ERROR "no \"${want_text}\" in: ${text}")
	endif()
endfunction()

expect_step(0 "two words" -- "${CMAKE_COMMAND}" -E echo "two words")
expect_step(1 "build step: exit code 1 of the command: .* -E false"
	-- "${CMAKE_COMMAND}" -E false)
expect_step(1 "build step: exit code .* of the command: no-such-program"
	-- no-such-program)
expect_step(1 "usage: cmake -P run-step.cmake" "${CMAKE_COMMAND}")

if(BASH)
	# mktemp fails without its folder, so the script ends before each check.
	execute_process(COMMAND "${CMAKE_COMMAND}" -E env
			"TMPDIR=${CMAKE_CURRENT_BINARY_DIR}/no-such-folder"
			"${BASH}" "${ROUNDTRIP}" "${CMAKE_COMMAND}"
		RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
	if(rc STREQUAL "0" OR NOT "${out}${err}" MATCHES
			"roundtrip: FAIL at line [0-9]+: exit code 1 of: .*mktemp")
		message(FATAL_ERROR "the script names no failed command: ${out}${err}")
	endif()
	execute_process(COMMAND "${BASH}" "${ROUNDTRIP}" "${CMAKE_COMMAND}"
		RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
	if(rc STREQUAL "0" OR NOT "${out}${err}" MATCHES
			"roundtrip: FAIL [a-z_]+: exit code [1-9][0-9]* of the generator")
		message(FATAL_ERROR "the script names no exit code: ${out}${err}")
	endif()
endif()
