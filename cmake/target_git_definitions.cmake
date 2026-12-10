# Sets the TAU_PARSER_GIT_* values, and tau_parser_build_stamp() writes them
# into a source file.

# A submodule checkout gives .git as a file, not a directory, and EXISTS accepts both.
# A container build without .git supplies the same three values as env vars.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
execute_process(
	COMMAND git describe --tags --always
	WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
	OUTPUT_VARIABLE TAU_PARSER_GIT_DESCRIBED
	OUTPUT_STRIP_TRAILING_WHITESPACE
)
execute_process(
	COMMAND git rev-parse --abbrev-ref HEAD
	WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
	OUTPUT_VARIABLE TAU_PARSER_GIT_BRANCH
	OUTPUT_STRIP_TRAILING_WHITESPACE
)
execute_process(
	COMMAND git log -1 --format=%h
	WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
	OUTPUT_VARIABLE TAU_PARSER_GIT_COMMIT_HASH
	OUTPUT_STRIP_TRAILING_WHITESPACE
)
else()
	set(TAU_PARSER_GIT_DESCRIBED "$ENV{TAU_PARSER_GIT_DESCRIBED}")
	set(TAU_PARSER_GIT_BRANCH "$ENV{TAU_PARSER_GIT_BRANCH}")
	set(TAU_PARSER_GIT_COMMIT_HASH "$ENV{TAU_PARSER_GIT_COMMIT_HASH}")
endif()

execute_process(COMMAND git log -1 --format=%cs
	WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
	OUTPUT_VARIABLE TAU_PARSER_GIT_COMMIT_DATE
	OUTPUT_STRIP_TRAILING_WHITESPACE
	ERROR_QUIET)
if(NOT TAU_PARSER_GIT_COMMIT_DATE)
	string(TIMESTAMP TAU_PARSER_GIT_COMMIT_DATE "%Y-%m-%d" UTC)
endif()

# Writes the git values and the version into one C++ source file.
function(tau_parser_build_stamp template_file output_file)
	file(READ "${PROJECT_SOURCE_DIR}/VERSION" VERSION ENCODING UTF-8)
	string(STRIP "${VERSION}" VERSION)
	foreach(_var VERSION TAU_PARSER_GIT_DESCRIBED TAU_PARSER_GIT_BRANCH
			TAU_PARSER_GIT_COMMIT_HASH TAU_PARSER_GIT_COMMIT_DATE)
		string(REPLACE "\\" "\\\\" ${_var} "${${_var}}")
		string(REPLACE "\"" "\\\"" ${_var} "${${_var}}")
	endforeach()
	configure_file(${template_file} ${output_file} @ONLY)
endfunction()