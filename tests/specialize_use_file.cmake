# Checks a specialized binary of a grammar with a used file. Run with cmake -P.
# MODE gen: BINARY runs gen into OUT_DIR, and the header has the used rule.
# MODE rebuild: after a build of TARGET, a touch of USED makes ninja run gen.
cmake_minimum_required(VERSION 3.20)
if(MODE STREQUAL "gen")
	file(REMOVE_RECURSE "${OUT_DIR}")
	file(MAKE_DIRECTORY "${OUT_DIR}")
	execute_process(
		COMMAND "${BINARY}" gen --name use_file_spec_parser
			--output-dir "${OUT_DIR}"
		OUTPUT_VARIABLE out ERROR_VARIABLE out
		RESULT_VARIABLE rc)
	if(NOT rc EQUAL 0)
		message(FATAL_ERROR "gen failed: ${rc}\n${out}")
	endif()
	file(READ "${OUT_DIR}/use_file_spec_parser.generated.h" header)
	if(NOT header MATCHES "\"word\"")
		message(FATAL_ERROR "the header has no rule of the used file")
	endif()
elseif(MODE STREQUAL "rebuild")
	function(run_ninja)
		execute_process(
			COMMAND "${NINJA}" -C "${BUILD_DIR}" -j 1 ${ARGN} "${TARGET}"
			OUTPUT_VARIABLE out ERROR_VARIABLE out
			RESULT_VARIABLE rc)
		if(NOT rc EQUAL 0)
			message(FATAL_ERROR "ninja ${ARGN} failed: ${rc}\n${out}")
		endif()
		set(out "${out}" PARENT_SCOPE)
	endfunction()
	# a touch of an earlier run leaves the target out of date
	run_ninja()
	# an edge that is always out of date also runs gen after a touch
	run_ninja(-n)
	if(NOT out MATCHES "ninja: no work to do")
		message(FATAL_ERROR "the target is out of date after a build:\n${out}")
	endif()
	file(TOUCH "${USED}")
	run_ninja(-n)
	if(NOT out MATCHES "specialize: generating ")
		message(FATAL_ERROR "a change of ${USED} runs no gen:\n${out}")
	endif()
else()
	message(FATAL_ERROR "unknown MODE: ${MODE}")
endif()
