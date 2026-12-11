set(NET_DOCTESTS
	line_address
	line_transport
	line_tls
	line_server
	line_client
	line_support
	tls_trust
)

foreach(X IN LISTS NET_DOCTESTS)
	set(N "doctest_${X}")
	add_executable(${N} "${N}.cpp")
	tauparser_setup(${N} PRIVATE tauparser_net)
	if(TAU_PARSER_IS_GNU_OR_CLANG)
		target_compile_options(${N} PUBLIC "-Wno-parentheses")
	endif()
	target_link_libraries(${N} PRIVATE tauparser_net doctest)
	if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND
		CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
		target_link_libraries(${N} PRIVATE -static-libgcc -static-libstdc++)
	endif()
	target_include_directories(${N} PUBLIC
		$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/src>
	)
	target_include_directories(${N} PRIVATE "${PROJECT_SOURCE_DIR}/tests")
	add_test(NAME ${N} COMMAND ${N})
endforeach()

target_compile_definitions(doctest_tls_trust PRIVATE
	PROJECT_BINARY_DIR="${CMAKE_BINARY_DIR}")
tau_parser_use_boringssl(doctest_tls_trust PRIVATE)

tau_parser_use_boringssl(doctest_line_tls PRIVATE)
if(WIN32)
	target_link_libraries(doctest_line_tls PRIVATE iphlpapi)
endif()
target_compile_definitions(doctest_line_tls PRIVATE
	LINE_TLS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tls")
set_tests_properties(doctest_line_tls PROPERTIES TIMEOUT 120)

add_executable(line_tls_peer line_tls_peer.cpp)
tauparser_setup(line_tls_peer PRIVATE tauparser_net)
tau_parser_use_boringssl(line_tls_peer PRIVATE)

include(ctest-test-defaults)
tau_set_test_defaults()
