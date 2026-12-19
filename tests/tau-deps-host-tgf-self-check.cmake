# To view the license please visit
# https://github.com/IDNI/tau-lang/blob/main/LICENSE.txt

# Resolve the host tgf through cmake/tau-deps.cmake, natively and with the
# Emscripten toolchain, and run it with --version.

cmake_minimum_required(VERSION 3.22)

set(_required SOURCE WORK GENERATOR CXX)
foreach(_v IN LISTS _required)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "tau-deps host-tgf: -D${_v}= is required")
	endif()
endforeach()
if(NOT JOBS)
	set(JOBS 1)
endif()

# Without the launcher of the outer build, the tgf producer compiles each
# object again.
foreach(_v C_COMPILER_LAUNCHER CXX_COMPILER_LAUNCHER)
	if(NOT DEFINED ${_v})
		message(FATAL_ERROR "tau-deps host-tgf: -D${_v}= is required, empty "
			"for none")
	endif()
endforeach()

file(REMOVE_RECURSE "${WORK}")

# The store producer of tgf configures its own build and reads the launcher
# from the environment, so the outer compiler cache reaches it.
foreach(_lang C CXX)
	if(${_lang}_COMPILER_LAUNCHER)
		set(ENV{CMAKE_${_lang}_COMPILER_LAUNCHER} "${${_lang}_COMPILER_LAUNCHER}")
	endif()
endforeach()

function(run what)
	execute_process(COMMAND ${ARGN}
		RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out
		ERROR_VARIABLE _out)
	if(NOT _rc EQUAL 0)
		message(FATAL_ERROR "tau-deps host-tgf: ${what} failed (${_rc}):\n"
			"${_out}")
	endif()
endfunction()

# Configure a consumer that writes the resolved tgf path to tgf-path.txt,
# then run that tgf with --version.
function(check_consumer name)
	set(_consumer "${WORK}/${name}")
	file(MAKE_DIRECTORY "${_consumer}")
	file(WRITE "${_consumer}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(tau_deps_host_tgf_consumer C CXX)
include("${PARSER_SOURCE}/cmake/tau-deps.cmake")
tau_deps_resolve_host_tgf(_tgf PARSER_DIR "${PARSER_SOURCE}")
file(WRITE "${CMAKE_BINARY_DIR}/tgf-path.txt" "${_tgf}")
]=])
	run("${name} configure"
		"${CMAKE_COMMAND}"
		-S "${_consumer}"
		-B "${_consumer}/build"
		-G "${GENERATOR}"
		${ARGN}
		-DCMAKE_BUILD_TYPE=Release
		"-DPARSER_SOURCE=${SOURCE}"
		"-DTAU_BUILD_JOBS=${JOBS}")
	file(READ "${_consumer}/build/tgf-path.txt" _tgf)
	run("${name} tgf --version" "${_tgf}" --version)
	message(STATUS "tau-deps host-tgf: ${name} tgf '${_tgf}' runs")
endfunction()

set(_native "-DCMAKE_CXX_COMPILER=${CXX}")
if(CC)
	list(APPEND _native "-DCMAKE_C_COMPILER=${CC}")
endif()
# The target tau_test_host_tgf fills the store at build time, so that the test
# resolves the tgf package and builds nothing.
if(FILL_ONLY)
	check_consumer(native ${_native})
	return()
endif()

# A skipped test hides its native result, and the build target already ran
# the native check, so the skip comes before any resolve.
set(_toolchain "${EMSCRIPTEN_DIR}/cmake/Modules/Platform/Emscripten.cmake")
if("${EMSCRIPTEN_DIR}" STREQUAL "" OR NOT EXISTS "${_toolchain}")
	file(REMOVE_RECURSE "${WORK}")
	message(STATUS "tau-deps host-tgf: cross skipped, no Emscripten in "
		"'${EMSCRIPTEN_DIR}'")
	return()
endif()
check_consumer(native ${_native})
set(_cross "-DCMAKE_TOOLCHAIN_FILE=${_toolchain}")
if(CC AND CXX)
	list(APPEND _cross
		"-DTAU_HOST_C_COMPILER=${CC}" "-DTAU_HOST_CXX_COMPILER=${CXX}")
endif()
check_consumer(cross ${_cross})

find_program(_path_clang clang)
find_program(_path_clangxx clang++)
if(NOT _path_clang OR NOT _path_clangxx)
	message(STATUS "tau-deps host-tgf: cross-path skipped, clang or clang++ "
		"not in PATH")
else()
	set(_cross_path "-DCMAKE_TOOLCHAIN_FILE=${_toolchain}")
	check_consumer(cross-path ${_cross_path})
endif()

file(REMOVE_RECURSE "${WORK}")
message(STATUS "tau-deps host-tgf: native and cross passed")
