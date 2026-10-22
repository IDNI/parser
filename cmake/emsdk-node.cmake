# The node command of the wasm tests. emcc's configuration names the node
# that runs its output, so the tests do not take the node in PATH.

set(_TAU_PARSER_EMSDK_NODE_DIR "${CMAKE_CURRENT_LIST_DIR}")

# Set <out> to TRUE when the first entry of <command> is an existing program.
function(tau_parser_node_command_usable out command)
	set(_ok FALSE)
	if(NOT "${command}" STREQUAL "")
		list(GET command 0 _program)
		if(EXISTS "${_program}" AND NOT IS_DIRECTORY "${_program}")
			set(_ok TRUE)
		endif()
	endif()
	set(${out} ${_ok} PARENT_SCOPE)
endfunction()

# Set <out> to the NODE_JS list of the emsdk configuration that emcc of
# <emscripten-dir> reads. The list is empty when it names no program.
function(tau_parser_emsdk_node_command out emscripten_dir)
	set(${out} "" PARENT_SCOPE)
	if(DEFINED ENV{EMSDK_PYTHON} AND NOT "$ENV{EMSDK_PYTHON}" STREQUAL "")
		set(_python "$ENV{EMSDK_PYTHON}")
	else()
		find_program(_python NAMES python3 python NO_CACHE)
	endif()
	if(NOT _python)
		return()
	endif()
	execute_process(COMMAND "${_python}"
		"${_TAU_PARSER_EMSDK_NODE_DIR}/emsdk-node.py" "${emscripten_dir}"
		RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_QUIET)
	if(NOT _rc EQUAL 0)
		return()
	endif()
	string(REGEX REPLACE "\r?\n$" "" _out "${_out}")
	string(REGEX REPLACE "\r?\n" ";" _command "${_out}")
	tau_parser_node_command_usable(_ok "${_command}")
	if(_ok)
		set(${out} "${_command}" PARENT_SCOPE)
	endif()
endfunction()

# Set <out> to the emulator of the wasm tests. The <given> emulator of the
# caller stays. The <emsdk> command replaces only an empty one, the
# <toolchain> default node from PATH, or the <recorded> emsdk command.
function(tau_parser_select_wasm_emulator out given toolchain recorded emsdk)
	set(_emulator "${given}")
	if(NOT "${emsdk}" STREQUAL "" AND ("${given}" STREQUAL ""
			OR "${given}" STREQUAL "${toolchain}"
			OR "${given}" STREQUAL "${recorded}"))
		set(_emulator "${emsdk}")
	endif()
	set(${out} "${_emulator}" PARENT_SCOPE)
endfunction()

# Before project(): give the wasm tests the node of the emsdk configuration.
# With no such node, the toolchain takes the node in PATH.
function(tau_parser_resolve_emsdk_node)
	tau_parser_emsdk_node_command(_emsdk "${EMSCRIPTEN_DIR}")
	tau_parser_select_wasm_emulator(_emulator
		"${CMAKE_CROSSCOMPILING_EMULATOR}" "${NODE_JS_EXECUTABLE}"
		"${TAU_PARSER_EMSDK_EMULATOR}" "${_emsdk}")
	if(_emulator STREQUAL "" OR _emulator STREQUAL "${CMAKE_CROSSCOMPILING_EMULATOR}")
		return()
	endif()
	set(CMAKE_CROSSCOMPILING_EMULATOR "${_emulator}" CACHE STRING
		"Path to the emulator for the target system." FORCE)
	set(TAU_PARSER_EMSDK_EMULATOR "${_emulator}" CACHE INTERNAL
		"the emsdk node command that this configure set as the emulator")
endfunction()

# After project(): record the node command of the wasm tests, so a native
# configure runs the parity tests with it.
function(tau_parser_record_wasm_node)
	set(TAU_PARSER_WASM_NODE "${CMAKE_CROSSCOMPILING_EMULATOR}" CACHE STRING
		"the node command of the wasm tests" FORCE)
	message(STATUS "wasm tests run under ${CMAKE_CROSSCOMPILING_EMULATOR}")
endfunction()

# Set <out> to the node command that the wasm build tree <dir> recorded. It
# is empty when the cache names no existing program, for example an old
# cache, so a native configure does not fail on it.
function(tau_parser_wasm_tree_node out dir)
	set(${out} "" PARENT_SCOPE)
	if(NOT EXISTS "${dir}/CMakeCache.txt")
		return()
	endif()
	file(STRINGS "${dir}/CMakeCache.txt" _line
		REGEX "^TAU_PARSER_WASM_NODE:[A-Z]+=")
	if(_line STREQUAL "")
		return()
	endif()
	# file(STRINGS) escapes the separators of a list value
	string(REPLACE "\\;" ";" _line "${_line}")
	string(REGEX REPLACE "^TAU_PARSER_WASM_NODE:[A-Z]+=" "" _command
		"${_line}")
	tau_parser_node_command_usable(_ok "${_command}")
	if(_ok)
		set(${out} "${_command}" PARENT_SCOPE)
	endif()
endfunction()
