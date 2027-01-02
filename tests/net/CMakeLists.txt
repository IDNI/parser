# The standalone wasm build has no net library, so tests compile the
# browser source directly.
if(EMSCRIPTEN)
	set(N "doctest_line_address")
	add_executable(${N} "${N}.cpp")
	tauparser_emcc_setup(${N})
	target_include_directories(${N} PRIVATE "${PROJECT_SOURCE_DIR}/tests")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
	set(N "doctest_line_transport_wasm")
	add_executable(${N} "${N}.cpp"
		"${PROJECT_SOURCE_DIR}/src/net/line_transport_browser.cpp"
		"${PROJECT_SOURCE_DIR}/src/net/line_client.cpp")
	tauparser_emcc_setup(${N})
	target_compile_options(${N} PRIVATE
		-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0)
	target_link_options(${N} PRIVATE
		-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0
		-sJSPI -Wno-experimental
		"SHELL:--pre-js \"${CMAKE_CURRENT_SOURCE_DIR}/line_websocket_double.js\"")
	set_property(TARGET ${N} APPEND PROPERTY LINK_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/line_websocket_double.js")
	target_include_directories(${N} PRIVATE "${PROJECT_SOURCE_DIR}/tests")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
	set_tests_properties(${N} PROPERTIES TIMEOUT 120)
	set(N "doctest_line_websocket_wasm")
	add_executable(${N} "${N}.cpp"
		"${PROJECT_SOURCE_DIR}/src/net/line_transport_browser.cpp"
		"${PROJECT_SOURCE_DIR}/src/net/line_client.cpp")
	tauparser_emcc_setup(${N})
	target_compile_options(${N} PRIVATE
		-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0)
	target_link_options(${N} PRIVATE
		-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0
		-sJSPI -Wno-experimental)
	target_include_directories(${N} PRIVATE "${PROJECT_SOURCE_DIR}/tests")
	# The pthreads test presets select only the label "threads".
	if(TAU_PARSER_WASM_PTHREADS)
		tau_parser_thread_test(doctest_line_address)
		tau_parser_thread_test(doctest_line_transport_wasm)
	endif()
	return()
endif()

set(NET_DOCTESTS
	line_address
	fd_passing
	hmac
	line_transport ASAN
	line_websocket_read ASAN
	line_tls ASAN
	line_server ASAN
	line_server_limits ASAN
	line_client ASAN
	line_support
	tls_trust
)
tau_parser_test_marks(NET_DOCTESTS)

# The shipped net library must not hold the fault points of the pipe
# listener. This test copy shares its objects and links the fault unit in
# place of line_server_seam.cpp.
if(WIN32)
	set(NET_TEST_FAULTS tauparser_net_test_faults)
	add_library(${NET_TEST_FAULTS} STATIC
		"${CMAKE_CURRENT_SOURCE_DIR}/line_server_faults.cpp"
		$<TARGET_OBJECTS:tauparser_net_common>)
	tauparser_net_setup(${NET_TEST_FAULTS})
endif()

foreach(X IN LISTS NET_DOCTESTS)
	set(N "doctest_${X}")
	add_executable(${N} "${N}.cpp")
	if(WIN32 AND X STREQUAL "line_server")
		tauparser_setup(${N} PRIVATE ${NET_TEST_FAULTS})
	else()
		tauparser_setup(${N} PRIVATE tauparser_net)
	endif()
	if(TAU_PARSER_IS_GNU_OR_CLANG)
		target_compile_options(${N} PUBLIC "-Wno-parentheses")
	endif()
	target_link_libraries(${N} PRIVATE doctest)
	if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND
		CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
		target_link_libraries(${N} PRIVATE -static-libgcc -static-libstdc++)
	endif()
	target_include_directories(${N} PUBLIC
		$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/src>
	)
	target_include_directories(${N} PRIVATE "${PROJECT_SOURCE_DIR}/tests")
	add_test(NAME ${N} COMMAND ${N})
	if(X IN_LIST NET_DOCTESTS_ASAN)
		tau_parser_asan_test(${N} ${N})
	endif()
endforeach()

target_compile_definitions(doctest_tls_trust PRIVATE
	PROJECT_BINARY_DIR="${CMAKE_BINARY_DIR}")
tau_parser_use_boringssl(doctest_tls_trust PRIVATE)

tau_parser_use_boringssl(doctest_line_tls PRIVATE)
# The challenge tests compute an HMAC proof.
tau_parser_use_boringssl(doctest_line_server_limits PRIVATE)
tau_parser_use_boringssl(doctest_line_transport PRIVATE)
target_compile_definitions(doctest_line_transport PRIVATE
	LINE_TLS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tls")
tau_parser_use_boringssl(doctest_line_websocket_read PRIVATE)
target_compile_definitions(doctest_line_websocket_read PRIVATE
	LINE_TLS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tls")
if(WIN32)
	target_link_libraries(doctest_line_tls PRIVATE iphlpapi)
endif()
target_compile_definitions(doctest_line_tls PRIVATE
	LINE_TLS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tls")
set_tests_properties(doctest_line_tls PROPERTIES TIMEOUT 120)
# COST: the seconds on the slowest CI runner, as in tests/CMakeLists.txt.
set_tests_properties(doctest_line_tls PROPERTIES COST 51)
set_tests_properties(doctest_line_server PROPERTIES COST 32)
set_tests_properties(doctest_line_server_limits PROPERTIES COST 27)
set_tests_properties(doctest_line_transport PROPERTIES COST 24)

add_executable(line_tls_peer line_tls_peer.cpp)
tauparser_setup(line_tls_peer PRIVATE tauparser_net)
tau_parser_use_boringssl(line_tls_peer PRIVATE)

add_executable(line_websocket_peer line_websocket_peer.cpp)
tauparser_setup(line_websocket_peer PRIVATE tauparser_net)
if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND
	CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	target_link_libraries(line_websocket_peer PRIVATE -static-libgcc -static-libstdc++)
endif()

# The native peer runs the wasm output of another build with its emulator.
set(TAU_PARSER_WASM_TEST_DIR "" CACHE PATH
	"A wasm build folder with net, whose WebSocket test the native peer runs (empty adds no test)")
set(_websocket_wasm_dir "${TAU_PARSER_WASM_TEST_DIR}")
set(_websocket_wasm_net OFF)
if(_websocket_wasm_dir AND EXISTS "${_websocket_wasm_dir}/CMakeCache.txt")
	file(STRINGS "${_websocket_wasm_dir}/CMakeCache.txt"
		_websocket_wasm_net REGEX "^TAU_PARSER_BUILD_NET:[^=]*=")
	string(REGEX REPLACE "^[^=]*=" "" _websocket_wasm_net "${_websocket_wasm_net}")
endif()
# A wasm build without the net library has no websocket test to run.
if(_websocket_wasm_net)
	file(STRINGS "${_websocket_wasm_dir}/CMakeCache.txt"
		_websocket_emulator REGEX "^CMAKE_CROSSCOMPILING_EMULATOR:[^=]*=")
	string(REGEX REPLACE "^[^=]*=" "" _websocket_emulator "${_websocket_emulator}")
	# file(STRINGS) escapes the semicolons that separate emulator arguments.
	string(REPLACE "\\;" ";" _websocket_emulator "${_websocket_emulator}")
	if(NOT _websocket_emulator)
		message(FATAL_ERROR "The wasm cache does not name a test emulator.")
	endif()
	include("${PROJECT_SOURCE_DIR}/cmake/emsdk-node.cmake")
	tau_parser_wasm_jspi(_websocket_emulator _websocket_jspi
		"${_websocket_emulator}")
	execute_process(COMMAND ${_websocket_emulator} -e
		"process.exit(typeof WebAssembly.Suspending==='function' && typeof WebSocket==='function'?0:1)"
		RESULT_VARIABLE _websocket_probe TIMEOUT 5 OUTPUT_QUIET ERROR_QUIET)
	if(NOT _websocket_probe STREQUAL "0")
		message(FATAL_ERROR "The wasm test emulator needs JSPI and the browser-style WebSocket API.")
	endif()
	include("${PROJECT_SOURCE_DIR}/cmake/wasm-host-test.cmake")
	set(_websocket_wasm "${_websocket_wasm_dir}/tests/net/doctest_line_websocket_wasm.js")
	tau_wasm_host_skip_prefix(_wasm_skip_prefix "${_websocket_wasm}")
	add_test(NAME doctest_line_websocket_wasm
		COMMAND ${_wasm_skip_prefix}
			${_websocket_emulator}
			"${CMAKE_CURRENT_SOURCE_DIR}/run_websocket_test.cjs"
			--peer $<TARGET_FILE:line_websocket_peer>
			--wasm "${_websocket_wasm}" -- ${_websocket_emulator})
	tau_wasm_host_skip_properties(doctest_line_websocket_wasm)
	# The launcher gives 77 while the wasm build has no test output.
	set_tests_properties(doctest_line_websocket_wasm PROPERTIES TIMEOUT 120
		SKIP_RETURN_CODE 77)
endif()

include(ctest-test-defaults)
tau_set_test_defaults()
