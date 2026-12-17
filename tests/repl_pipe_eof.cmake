function(check_pipe text expected)
	set(path "${CMAKE_CURRENT_BINARY_DIR}/repl-pipe-eof.in")
	file(WRITE "${path}" "${text}")
	execute_process(COMMAND ${EMULATOR} "${FIXTURE}" INPUT_FILE "${path}"
		OUTPUT_VARIABLE actual RESULT_VARIABLE rc TIMEOUT 10)
	file(REMOVE "${path}")
	# A Windows program writes a newline to a text-mode stdout as CR LF.
	string(REPLACE "\r\n" "\n" actual "${actual}")
	if(NOT rc STREQUAL "0" OR NOT actual STREQUAL expected)
		message(SEND_ERROR "Piped input '${text}' gave '${actual}' (exit ${rc}), expected '${expected}'")
	endif()
endfunction()

check_pipe("" "")
check_pipe("one" "[one]")
check_pipe("one\ntwo" "[one][two]")
check_pipe("one\ntwo\n" "[one][two]")
check_pipe("more\n" "[more]")
check_pipe("more" "[more]")
check_pipe("more\ntwo" "[more][more\ntwo]")
check_pipe("quit\nignored" "[quit]")
# The edit can precede the retained newline, so the last byte alone
# does not indicate whether the evaluator has seen this text.
string(ASCII 27 escape)
check_pipe("more\n${escape}[D" "[more]")
check_pipe("more\n${escape}[D!" "[more][more!\n]")
