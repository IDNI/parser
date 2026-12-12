include_guard(GLOBAL)

# CTest treats this exit code as skipped for wasm host tests.
set(TAU_WASM_HOST_SKIP_CODE 125)

function(tau_wasm_host_skip_prefix out_var js_path)
	set("${out_var}"
		"${CMAKE_COMMAND}" -P
		"${PROJECT_SOURCE_DIR}/cmake/wasm-host-test-run.cmake"
		"${TAU_WASM_HOST_SKIP_CODE}"
		"${js_path}"
		--
		PARENT_SCOPE)
endfunction()

function(tau_wasm_host_skip_properties test_name)
	set_tests_properties("${test_name}" PROPERTIES
		SKIP_RETURN_CODE "${TAU_WASM_HOST_SKIP_CODE}"
		SKIP_REGULAR_EXPRESSION "TAU_WASM_HOST_TEST_SKIPPED: ")
endfunction()
