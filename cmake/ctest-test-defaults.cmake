include_guard(GLOBAL)

# A test with no TIMEOUT property has no time limit, so a hang holds the whole
# ctest run until the job is cancelled. One cache variable keeps a plain ctest
# run and every preset on the same limit.
set(TAU_TEST_TIMEOUT 600 CACHE STRING
	"Default time limit in seconds for a ctest test")

# A test that builds a sub-project compiles the parser headers again, so one
# cold build needs more time than the default limit.
set(TAU_SUBPROJECT_TEST_TIMEOUT 1800 CACHE STRING
	"Time limit in seconds for a ctest test that builds a sub-project")

# Each sub-project build uses the full job count, so parallel builds share one
# job budget and reach the time limit. One lock runs them one at a time.
# A test that compiles no target gives its own lower limit with TIMEOUT.
function(tau_set_subproject_tests)
	cmake_parse_arguments(PARSE_ARGV 0 _arg "" "TIMEOUT" "")
	if(NOT DEFINED _arg_TIMEOUT)
		set(_arg_TIMEOUT "${TAU_SUBPROJECT_TEST_TIMEOUT}")
	endif()
	set_tests_properties(${_arg_UNPARSED_ARGUMENTS} PROPERTIES
		RESOURCE_LOCK tau_subproject_build
		TIMEOUT "${_arg_TIMEOUT}")
endfunction()

# The Windows arm64 cl job takes too long with these tests, so one more job runs
# them. That job builds no target, so a test here reads no output of the build.
function(tau_set_script_job_tests)
	set_property(TEST ${ARGN} APPEND PROPERTY LABELS script_job)
endfunction()

# set_tests_properties reaches only the calling directory, so call this after the
# last add_test() of every directory that adds tests. A cross binary started
# from a script reaches binfmt, where qemu takes the loader path from QEMU_LD_PREFIX.
function(tau_set_test_defaults)
	get_property(_tests DIRECTORY PROPERTY TESTS)
	if(NOT _tests)
		return()
	endif()
	foreach(_test IN LISTS _tests)
		get_test_property("${_test}" TIMEOUT _timeout)
		if(_timeout STREQUAL "NOTFOUND")
			set_tests_properties("${_test}" PROPERTIES
				TIMEOUT "${TAU_TEST_TIMEOUT}")
		endif()
		if(DEFINED TAU_AARCH64_SYSROOT AND CMAKE_CROSSCOMPILING_EMULATOR)
			set_property(TEST "${_test}" APPEND PROPERTY ENVIRONMENT
				"QEMU_LD_PREFIX=${TAU_AARCH64_SYSROOT}")
		endif()
	endforeach()
endfunction()
