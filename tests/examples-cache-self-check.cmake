# A test build must turn the examples on by itself, also with a kept cache,
# but a value OFF of the user must stay.

cmake_minimum_required(VERSION 3.24...3.31)

foreach(_v SOURCE TMPDIR Python3_EXECUTABLE GENERATOR CXX)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "examples-cache self-check: -D${_v}= is required")
	endif()
endforeach()

string(RANDOM LENGTH 12 _token)
get_filename_component(_root "${TMPDIR}/examples-cache-${_token}" ABSOLUTE)
set(_build "${_root}/build")
set(_user_build "${_root}/user-off")
set(_user_on_build "${_root}/user-on")
set(_fresh_off_build "${_root}/fresh-off")
set(_explicit_build "${_root}/explicit-off")
set(_explicit_first_build "${_root}/explicit-off-first")
file(MAKE_DIRECTORY "${_root}")

set(_common
	-G "${GENERATOR}"
	"-DPython3_EXECUTABLE=${Python3_EXECUTABLE}"
	"-DCMAKE_CXX_COMPILER=${CXX}"
	-DCMAKE_BUILD_TYPE=Release
	-DTAU_PARSER_DONT_USE_FTXUI=ON
	-DTAU_PARSER_BUILD_HEADER_ONLY=ON
	-DTAU_PARSER_BUILD_STATIC_LIBRARY=OFF
	-DTAU_PARSER_BUILD_SHARED_LIBRARY=OFF
	-DTAU_PARSER_BUILD_TGF=OFF
	# the tests turn tgf on, and serve with it, which needs the Boost headers
	-DTAU_PARSER_BUILD_SERVE=OFF
)
if(CC)
	list(APPEND _common "-DCMAKE_C_COMPILER=${CC}")
endif()

function(examples_cache_read cache_file out_var)
	if(NOT EXISTS "${cache_file}")
		set(${out_var} "" PARENT_SCOPE)
		return()
	endif()
	file(READ "${cache_file}" _text)
	if(_text MATCHES "TAU_PARSER_BUILD_EXAMPLES:BOOL=(ON|OFF)")
		set(${out_var} "${CMAKE_MATCH_1}" PARENT_SCOPE)
	else()
		set(${out_var} "" PARENT_SCOPE)
	endif()
endfunction()

function(configure_dir build_dir fresh tests examples out_rc out_text)
	set(_fresh --fresh)
	if(NOT fresh)
		unset(_fresh)
	endif()
	set(_args ${_common} -DTAU_PARSER_BUILD_TESTS=${tests})
	if(NOT examples STREQUAL "DEFAULT")
		list(APPEND _args -DTAU_PARSER_BUILD_EXAMPLES=${examples})
	endif()
	execute_process(
		COMMAND "${CMAKE_COMMAND}" ${_fresh} -S "${SOURCE}" -B "${build_dir}"
			${_args}
		RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
	set(${out_rc} "${_rc}" PARENT_SCOPE)
	set(${out_text} "${_out}${_err}" PARENT_SCOPE)
endfunction()

macro(fail msg)
	file(REMOVE_RECURSE "${_root}")
	message(FATAL_ERROR "examples-cache self-check: ${msg}")
endmacro()

include("${SOURCE}/tests/examples/example_tests_list.cmake")
list(TRANSFORM EXAMPLE_TESTS PREPEND "example_"
	OUTPUT_VARIABLE _expected_names)
string(JOIN ", " _expected_list ${_expected_names})
set(_expected_line "The example_* tests do not run (${_expected_list}): \
TAU_PARSER_BUILD_EXAMPLES is OFF")

macro(expect_missing_line what)
	string(FIND "${_text}" "${_expected_line}" _pos)
	if(_pos EQUAL -1)
		fail("${what} did not print the line:\n${_expected_line}\n"
			"Output:\n${_text}")
	endif()
endmacro()

configure_dir("${_fresh_off_build}" TRUE ON OFF _rc _text)
if(NOT _rc EQUAL 0)
	fail("fresh configure (tests ON, examples OFF) failed:\n${_text}")
endif()
examples_cache_read("${_fresh_off_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "OFF")
	fail("fresh configure with examples OFF gave '${_ex}', expected OFF")
endif()
expect_missing_line("fresh configure with examples OFF")

configure_dir("${_fresh_off_build}" FALSE ON DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("fresh OFF reconfigure failed:\n${_text}")
endif()
examples_cache_read("${_fresh_off_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "OFF")
	fail("fresh OFF reconfigure changed TAU_PARSER_BUILD_EXAMPLES to '${_ex}'")
endif()

configure_dir("${_build}" TRUE OFF DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("first configure (tests OFF) failed:\n${_text}")
endif()
examples_cache_read("${_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "OFF")
	fail("after tests OFF, TAU_PARSER_BUILD_EXAMPLES is '${_ex}', expected OFF")
endif()

configure_dir("${_build}" FALSE ON DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("second configure (tests ON, kept cache) failed:\n${_text}")
endif()
examples_cache_read("${_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "ON")
	fail("after tests ON with kept cache, TAU_PARSER_BUILD_EXAMPLES is "
		"'${_ex}', expected ON")
endif()

configure_dir("${_user_build}" TRUE ON DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("user path first configure failed:\n${_text}")
endif()
examples_cache_read("${_user_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "ON")
	fail("test build without user choice did not turn examples ON "
		"(got '${_ex}')")
endif()

configure_dir("${_user_build}" FALSE ON OFF _rc _text)
if(NOT _rc EQUAL 0)
	fail("user OFF configure failed:\n${_text}")
endif()
examples_cache_read("${_user_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "OFF")
	fail("user OFF configure left TAU_PARSER_BUILD_EXAMPLES '${_ex}'")
endif()
expect_missing_line("user OFF with tests ON")

configure_dir("${_user_build}" FALSE ON DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("user OFF reconfigure failed:\n${_text}")
endif()
examples_cache_read("${_user_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "OFF")
	fail("user OFF reconfigure changed TAU_PARSER_BUILD_EXAMPLES to '${_ex}'")
endif()

# An explicit OFF equals the value that the rule cached with tests OFF.
configure_dir("${_explicit_build}" TRUE OFF DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("explicit OFF path first configure failed:\n${_text}")
endif()
configure_dir("${_explicit_build}" FALSE ON OFF _rc _text)
if(NOT _rc EQUAL 0)
	fail("explicit OFF with tests ON failed:\n${_text}")
endif()
examples_cache_read("${_explicit_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "OFF")
	fail("explicit OFF with tests ON gave '${_ex}', expected OFF")
endif()
expect_missing_line("explicit OFF after a configure with tests OFF")
configure_dir("${_explicit_build}" FALSE ON DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("explicit OFF reconfigure failed:\n${_text}")
endif()
examples_cache_read("${_explicit_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "OFF")
	fail("explicit OFF reconfigure changed the value to '${_ex}'")
endif()

configure_dir("${_explicit_first_build}" TRUE OFF DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("explicit OFF with tests OFF, first configure failed:\n${_text}")
endif()
configure_dir("${_explicit_first_build}" FALSE OFF OFF _rc _text)
if(NOT _rc EQUAL 0)
	fail("explicit OFF with tests OFF failed:\n${_text}")
endif()
configure_dir("${_explicit_first_build}" FALSE ON DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("tests ON after explicit OFF failed:\n${_text}")
endif()
examples_cache_read("${_explicit_first_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "OFF")
	fail("tests ON after explicit OFF with tests OFF gave '${_ex}', "
		"expected OFF")
endif()

configure_dir("${_user_on_build}" TRUE OFF DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("user ON first configure failed:\n${_text}")
endif()
examples_cache_read("${_user_on_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "OFF")
	fail("user ON path expected OFF before user choice (got '${_ex}')")
endif()

configure_dir("${_user_on_build}" FALSE OFF ON _rc _text)
if(NOT _rc EQUAL 0)
	fail("user ON configure failed:\n${_text}")
endif()
examples_cache_read("${_user_on_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "ON")
	fail("user ON configure did not leave TAU_PARSER_BUILD_EXAMPLES ON "
		"(got '${_ex}')")
endif()

configure_dir("${_user_on_build}" FALSE OFF DEFAULT _rc _text)
if(NOT _rc EQUAL 0)
	fail("user ON reconfigure failed:\n${_text}")
endif()
examples_cache_read("${_user_on_build}/CMakeCache.txt" _ex)
if(NOT _ex STREQUAL "ON")
	fail("user ON reconfigure changed TAU_PARSER_BUILD_EXAMPLES to '${_ex}'")
endif()

file(REMOVE_RECURSE "${_root}")
message(STATUS "examples-cache self-check: passed")
