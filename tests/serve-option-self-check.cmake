# tests/serve-option-self-check.cmake
#
# Self-check for cmake/serve-option.cmake: who decides TAU_PARSER_BUILD_SERVE
# over a series of configures. Run as:
#
#   cmake -P serve-option-self-check.cmake <serve-option-module> [<temp-dir> [<generator>]]
#
# Each case configures a fixture project, which calls the module the way the
# top-level CMakeLists.txt does, in a fresh or a reused build tree. Exits zero
# and prints nothing on success. Any mismatch is a FATAL_ERROR.

cmake_minimum_required(VERSION 3.10...3.31)

if(CMAKE_ARGC LESS 4)
	message(FATAL_ERROR "usage: cmake -P serve-option-self-check.cmake "
		"<serve-option-module> [<temp-dir> [<generator>]]")
endif()
set(_module "${CMAKE_ARGV3}")
if(NOT EXISTS "${_module}")
	message(FATAL_ERROR "serve-option module not found: ${_module}")
endif()
get_filename_component(_module "${_module}" ABSOLUTE)
if(CMAKE_ARGC GREATER 4 AND NOT CMAKE_ARGV4 STREQUAL "")
	set(_tmp "${CMAKE_ARGV4}")
elseif(DEFINED ENV{TMPDIR} AND NOT "$ENV{TMPDIR}" STREQUAL "")
	set(_tmp "$ENV{TMPDIR}")
else()
	set(_tmp ".")
endif()
set(_generator "")
if(CMAKE_ARGC GREATER 5 AND NOT CMAKE_ARGV5 STREQUAL "")
	set(_generator -G "${CMAKE_ARGV5}")
endif()
file(MAKE_DIRECTORY "${_tmp}")
get_filename_component(_tmp "${_tmp}" ABSOLUTE)
string(RANDOM LENGTH 16 _token)
set(_root "${_tmp}/serve-option-${_token}")

# the fixture: the option and the two calls, in the order of CMakeLists.txt
file(WRITE "${_root}/src/CMakeLists.txt" "cmake_minimum_required(VERSION 3.10...3.31)
project(serve_option_fixture NONE)
include(\"${_module}\")
tau_parser_serve_note_user_choice()
option(TAU_PARSER_BUILD_SERVE \"Build tgf serve and tgf connect\" OFF)
tau_parser_decide_serve()
message(STATUS \"serve=\${TAU_PARSER_BUILD_SERVE}\")
")

macro(serve_fail msg)
	file(REMOVE_RECURSE "${_root}")
	message(FATAL_ERROR "serve-option self-check: ${msg}")
endmacro()

# configure(<tree> <expected value> <case> [cmake arguments...]): configure
# the fixture in the build tree <tree>, which earlier cases of the same name
# left behind
function(configure tree expected what)
	execute_process(COMMAND "${CMAKE_COMMAND}" ${_generator}
			-S "${_root}/src" -B "${_root}/${tree}" ${ARGN}
		RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
	if(NOT _rc EQUAL 0)
		serve_fail("${what}: configure failed: ${_err}")
	endif()
	if(NOT _out MATCHES "serve=([A-Za-z]*)")
		serve_fail("${what}: no serve value in the output")
	endif()
	if(NOT CMAKE_MATCH_1 STREQUAL "${expected}")
		serve_fail("${what}: serve is ${CMAKE_MATCH_1}, expected ${expected}")
	endif()
endfunction()

set(_tests -DTAU_PARSER_BUILD_TGF=ON -DTAU_PARSER_BUILD_TESTS=ON)
set(_plain -DTAU_PARSER_BUILD_TGF=ON -DTAU_PARSER_BUILD_TESTS=OFF)

# the rules decide while the user chose no value
configure(auto ON "a test build" ${_tests})
configure(auto ON "a test build configured again")
configure(auto OFF "the tests turned off" -DTAU_PARSER_BUILD_TESTS=OFF)
configure(plain OFF "a build without tests" ${_plain})
configure(notgf OFF "a test build without tgf"
	-DTAU_PARSER_BUILD_TGF=OFF -DTAU_PARSER_BUILD_TESTS=ON)

# a value given to the first configure is the user's, OFF as well as ON
configure(off OFF "-D...SERVE=OFF on the first configure of a test build"
	${_tests} -DTAU_PARSER_BUILD_SERVE=OFF)
configure(off OFF "that build configured again")
configure(off OFF "that build with BUILD_ALL" -DTAU_PARSER_BUILD_ALL=ON)
configure(on ON "-D...SERVE=ON on the first configure of a build without tests"
	${_plain} -DTAU_PARSER_BUILD_SERVE=ON)
configure(on ON "that build configured again")

# a value given to a later configure is the user's when it differs from the
# value a rule wrote (an equal one leaves no trace in the cache)
configure(auto ON "-D...SERVE=ON on a later configure" -DTAU_PARSER_BUILD_SERVE=ON)
configure(auto ON "that build configured again, the tests still off")

# removing the value hands it back to the rules
configure(off ON "-U TAU_PARSER_BUILD_SERVE on a test build" -U TAU_PARSER_BUILD_SERVE)

# a cache written before the markers existed holds the default OFF
configure(legacy OFF "a build without tests, for an old cache" ${_plain})
configure(legacy ON "that cache without its marker, with the tests"
	-U _TAU_SERVE_AUTO -DTAU_PARSER_BUILD_TESTS=ON)

file(REMOVE_RECURSE "${_root}")
