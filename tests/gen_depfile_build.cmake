# Checks the depfile of tgf gen with the build tool of GENERATOR. The used
# file is in a folder with a space, a '#' and a '$'. Run with cmake -P.
# Variables: TGF, GENERATOR, MAKE_PROGRAM and WORK_DIR, an empty folder.
cmake_minimum_required(VERSION 3.22)
file(REMOVE_RECURSE "${WORK_DIR}")
set(src "${WORK_DIR}/src")
set(build "${WORK_DIR}/build")
set(used "${src}/a b#c$d/x.tgf")
file(WRITE "${src}/main.tgf" "@use \"a b#c$d/x.tgf\".\nstart => x.\n")
file(WRITE "${used}" "x => \"q\".\n")
file(WRITE "${src}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(gen_depfile NONE)
set(header "${CMAKE_BINARY_DIR}/m_parser.generated.h")
add_custom_command(
	OUTPUT  "${header}"
	COMMAND "${TGF}" "${CMAKE_SOURCE_DIR}/main.tgf" gen -n m_parser
		-O "${CMAKE_BINARY_DIR}" --depfile "${CMAKE_BINARY_DIR}/m.d"
	DEPENDS "${CMAKE_SOURCE_DIR}/main.tgf"
	DEPFILE "${CMAKE_BINARY_DIR}/m.d"
	COMMENT "gen-depfile: generating"
	VERBATIM)
add_custom_target(gen ALL DEPENDS "${header}")
]=])

if(GENERATOR STREQUAL "Ninja")
	# CMake 3.28 rewrites a depfile for Ninja and drops the escape of '#' and
	# '$', so Ninja reads the depfile of gen with no CMake between.
	file(MAKE_DIRECTORY "${build}")
	# the depfile names the real path of the header
	file(REAL_PATH "${build}" build)
	set(command "\"${TGF}\" \"${src}/main.tgf\" gen -n m_parser")
	string(APPEND command " -O \"${build}\" --depfile \"${build}/m.d\"")
	string(REPLACE "$" "$$" command "${command}")
	foreach(path IN ITEMS "${build}/m_parser.generated.h" "${src}/main.tgf")
		string(REGEX REPLACE "([$ :])" "$\\1" path "${path}")
		list(APPEND paths "${path}")
	endforeach()
	list(GET paths 0 header)
	list(GET paths 1 main)
	file(WRITE "${build}/build.ninja" "rule gen\n  command = ${command}\n"
		"  depfile = m.d\n  description = gen-depfile: generating\n"
		"build ${header}: gen ${main}\n")
	set(build_command "${MAKE_PROGRAM}" -C "${build}" -j 1)
else()
	execute_process(
		COMMAND "${CMAKE_COMMAND}" -S "${src}" -B "${build}" -G "${GENERATOR}"
			"-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}" "-DTGF=${TGF}"
		OUTPUT_VARIABLE out ERROR_VARIABLE out
		RESULT_VARIABLE rc)
	if(NOT rc EQUAL 0)
		message(FATAL_ERROR "configure failed: ${rc}\n${out}")
	endif()
	set(build_command "${CMAKE_COMMAND}" --build "${build}" -j 1)
endif()

# A build runs gen exactly when @p runs is true.
function(check_build runs)
	execute_process(
		COMMAND ${build_command}
		OUTPUT_VARIABLE out ERROR_VARIABLE out
		RESULT_VARIABLE rc)
	if(NOT rc EQUAL 0)
		message(FATAL_ERROR "build failed: ${rc}\n${out}")
	endif()
	string(FIND "${out}" "gen-depfile: generating" at)
	if(runs AND at EQUAL -1)
		message(FATAL_ERROR "the build runs no gen:\n${out}")
	elseif(NOT runs AND NOT at EQUAL -1)
		message(FATAL_ERROR "the build runs gen with no change:\n${out}")
	endif()
endfunction()

check_build(TRUE)
check_build(FALSE)
# An old make compares whole seconds, so the used file needs a later second
# than the header.
file(TIMESTAMP "${build}/m_parser.generated.h" header_time "%s" UTC)
set(used_time "${header_time}")
while(NOT used_time GREATER header_time)
	file(TOUCH "${used}")
	file(TIMESTAMP "${used}" used_time "%s" UTC)
endwhile()
check_build(TRUE)
check_build(FALSE)
