# Read-only self-check of cmake/emsdk-node.cmake. A fake emscripten checks
# the plumbing. An existing <emscripten-dir> also checks the scalar, list,
# $CFGDIR and EM_NODE_JS forms with the configuration reader of emcc.

# cmake -P emsdk-node-self-check.cmake <module> <temp-dir> [<emscripten-dir>]
# Exits zero on success. Any mismatch is a FATAL_ERROR.

cmake_minimum_required(VERSION 3.21...3.31)

if(CMAKE_ARGC LESS 5)
	message(FATAL_ERROR "usage: cmake -P emsdk-node-self-check.cmake "
		"<module> <temp-dir> [<emscripten-dir>]")
endif()
include("${CMAKE_ARGV3}")
string(RANDOM LENGTH 12 _token)
get_filename_component(_root
	"${CMAKE_ARGV4}/emsdk-node-self-check-${_token}" ABSOLUTE)
set(_emscripten "")
if(CMAKE_ARGC GREATER 5)
	set(_emscripten "${CMAKE_ARGV5}")
endif()
file(MAKE_DIRECTORY "${_root}")

macro(check_equal what got expected)
	if(NOT "${got}" STREQUAL "${expected}")
		file(REMOVE_RECURSE "${_root}")
		message(FATAL_ERROR "emsdk-node self-check: ${what}: "
			"got '${got}', expected '${expected}'")
	endif()
endmacro()

set(_node "${_root}/bin/node")
file(WRITE "${_node}" "")
set(_missing "${_root}/missing/node")

# the emulator choice
tau_parser_select_wasm_emulator(_e "" "/usr/bin/node" "" "${_node};--a")
check_equal("no emulator" "${_e}" "${_node};--a")
tau_parser_select_wasm_emulator(_e "/usr/bin/node" "/usr/bin/node" ""
	"${_node}")
check_equal("the toolchain default" "${_e}" "${_node}")
tau_parser_select_wasm_emulator(_e "/old/node" "/usr/bin/node" "/old/node"
	"${_node}")
check_equal("an earlier emsdk command" "${_e}" "${_node}")
tau_parser_select_wasm_emulator(_e "/opt/wrap;--x" "/usr/bin/node"
	"/old/node" "${_node}")
check_equal("an explicit emulator" "${_e}" "/opt/wrap;--x")
tau_parser_select_wasm_emulator(_e "/usr/bin/node" "/usr/bin/node" "" "")
check_equal("no emsdk command" "${_e}" "/usr/bin/node")

# a usable command names an existing file first
tau_parser_node_command_usable(_ok "${_node};--a")
check_equal("an existing program" "${_ok}" "TRUE")
tau_parser_node_command_usable(_ok "${_root}/bin")
check_equal("a directory" "${_ok}" "FALSE")
tau_parser_node_command_usable(_ok "")
check_equal("an empty command" "${_ok}" "FALSE")

# the JSPI probe, with fake nodes that answer by exit code
if(NOT CMAKE_HOST_WIN32)
	set(_yes "${_root}/bin/jspi-yes")
	set(_flag "${_root}/bin/jspi-flag")
	set(_no "${_root}/bin/jspi-no")
	file(WRITE "${_yes}" "#!/bin/sh\nexit 0\n")
	file(WRITE "${_flag}" "#!/bin/sh\nfor a do\n"
		"\t[ \"$a\" = --experimental-wasm-jspi ] && exit 0\ndone\nexit 1\n")
	file(WRITE "${_no}" "#!/bin/sh\nexit 1\n")
	execute_process(COMMAND chmod +x "${_yes}" "${_flag}" "${_no}")
	tau_parser_wasm_jspi(_e _ok "${_yes};--a")
	check_equal("jspi by default" "${_e}|${_ok}" "${_yes};--a|TRUE")
	tau_parser_wasm_jspi(_e _ok "${_flag}")
	check_equal("jspi by a flag" "${_e}|${_ok}"
		"${_flag};--experimental-wasm-jspi|TRUE")
	tau_parser_wasm_jspi(_e _ok "${_flag};--experimental-wasm-jspi")
	check_equal("the flag once" "${_e}|${_ok}"
		"${_flag};--experimental-wasm-jspi|TRUE")
	tau_parser_wasm_jspi(_e _ok "${_no}")
	check_equal("no jspi" "${_e}|${_ok}" "${_no}|FALSE")
endif()
tau_parser_wasm_jspi(_e _ok "")
check_equal("no node" "${_e}|${_ok}" "|FALSE")

# a fake emscripten whose configuration gives FAKE_NODE_JS split at '|'
set(_fake "${_root}/fake")
file(WRITE "${_fake}/tools/__init__.py" "")
file(WRITE "${_fake}/tools/config.py"
	"import os\n"
	"v = os.environ.get('FAKE_NODE_JS')\n"
	"NODE_JS = v.split('|') if v else None\n")
set(ENV{FAKE_NODE_JS} "${_node}|--stack-size=8000")
tau_parser_emsdk_node_command(_c "${_fake}")
check_equal("a list with an argument" "${_c}" "${_node};--stack-size=8000")
set(ENV{FAKE_NODE_JS} "${_missing}")
tau_parser_emsdk_node_command(_c "${_fake}")
check_equal("a missing program" "${_c}" "")
unset(ENV{FAKE_NODE_JS})
tau_parser_emsdk_node_command(_c "${_fake}")
check_equal("no NODE_JS" "${_c}" "")
tau_parser_emsdk_node_command(_c "${_root}/none")
check_equal("no emscripten" "${_c}" "")

# emcc's own reader, when an emscripten is given
if(_emscripten AND EXISTS "${_emscripten}/tools/config.py")
	get_filename_component(_upstream "${_emscripten}/.." ABSOLUTE)
	set(_cfg "${_root}/cfg/.emscripten")
	file(WRITE "${_root}/cfg/node" "")
	set(_roots "LLVM_ROOT = '${_upstream}/bin'\n"
		"BINARYEN_ROOT = '${_upstream}'\n")
	set(ENV{EM_CONFIG} "${_cfg}")
	unset(ENV{EM_NODE_JS})
	file(WRITE "${_cfg}" ${_roots} "NODE_JS = '${_node}'\n")
	tau_parser_emsdk_node_command(_c "${_emscripten}")
	check_equal("a scalar NODE_JS" "${_c}" "${_node}")
	file(WRITE "${_cfg}" ${_roots}
		"NODE_JS = ['${_node}', '--stack-size=8000']\n")
	tau_parser_emsdk_node_command(_c "${_emscripten}")
	check_equal("a list NODE_JS" "${_c}" "${_node};--stack-size=8000")
	file(WRITE "${_cfg}" ${_roots} "NODE_JS = '$CFGDIR/node'\n")
	tau_parser_emsdk_node_command(_c "${_emscripten}")
	check_equal("a $CFGDIR NODE_JS" "${_c}" "${_root}/cfg/node")
	set(ENV{EM_NODE_JS} "${_node}")
	tau_parser_emsdk_node_command(_c "${_emscripten}")
	check_equal("EM_NODE_JS" "${_c}" "${_node}")
	unset(ENV{EM_NODE_JS})
	unset(ENV{EM_CONFIG})
endif()

# the node command that a wasm build tree recorded
set(_tree "${_root}/release-wasm")
tau_parser_wasm_tree_node(_c "${_tree}")
check_equal("no wasm tree" "${_c}" "")
file(WRITE "${_tree}/CMakeCache.txt"
	"TAU_PARSER_WASM_NODE:STRING=${_node};--a\n")
tau_parser_wasm_tree_node(_c "${_tree}")
check_equal("a fresh wasm cache" "${_c}" "${_node};--a")
file(WRITE "${_tree}/CMakeCache.txt"
	"NODE_EXECUTABLE:FILEPATH=${_node}\n")
tau_parser_wasm_tree_node(_c "${_tree}")
check_equal("an old wasm cache" "${_c}" "")
file(WRITE "${_tree}/CMakeCache.txt"
	"TAU_PARSER_WASM_NODE:STRING=${_missing}\n")
tau_parser_wasm_tree_node(_c "${_tree}")
check_equal("a stale wasm cache" "${_c}" "")

file(REMOVE_RECURSE "${_root}")
