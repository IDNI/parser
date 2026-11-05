# Each example runs once on a small input, and its stdout must equal the
# expected output. json_parser reads a file that it gets as an argument.
include("${CMAKE_CURRENT_LIST_DIR}/example_tests_list.cmake")
set(_dir "${PROJECT_SOURCE_DIR}/tests/examples")
foreach(X IN LISTS EXAMPLE_TESTS)
	set(_input "${_dir}/${X}.in")
	set(_arg "")
	if(X STREQUAL "json_parser")
		set(_input "${_dir}/${X}.json")
		set(_arg "${_input}")
	endif()
	add_test(NAME example_${X}
		COMMAND ${CMAKE_COMMAND}
			-DEXE=$<TARGET_FILE:${X}>
			"-DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR}"
			-DINPUT=${_input}
			-DEXPECTED=${_dir}/${X}.out
			-DARG=${_arg}
			-P ${_dir}/run_example.cmake)
	set_tests_properties(example_${X} PROPERTIES TIMEOUT 120 LABELS examples)
endforeach()
