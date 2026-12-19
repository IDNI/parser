# Keep Boost in this library so the parser core needs no Boost headers.
# The browser client uses the browser WebSocket API.
if(EMSCRIPTEN)
	add_library(tauparser_net STATIC
		"${CMAKE_CURRENT_SOURCE_DIR}/line_transport_browser.cpp")
else()
	add_library(tauparser_net STATIC
		"${CMAKE_CURRENT_SOURCE_DIR}/line_transport.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/line_server.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/line_client.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/line_support.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/tls_trust.cpp")
endif()
tauparser_setup(tauparser_net PUBLIC tauparser)
if(NOT WIN32)
	target_compile_options(tauparser_net PRIVATE -fPIC)
endif()
include(GNUInstallDirs)
target_include_directories(tauparser_net PUBLIC
	$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
	$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME}>
)
if(EMSCRIPTEN)
	# JSPI needs the wasm exceptions, so each consumer also takes them.
	target_compile_options(tauparser_net PUBLIC
		-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0)
	target_link_options(tauparser_net INTERFACE
		-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0 -sJSPI -Wno-experimental)
else()
	# Only the private line_server_asio.h includes Boost, and a program
	# outside this repository uses line_server_post, so only this build
	# reads Boost.
	target_include_directories(tauparser_net SYSTEM PUBLIC
		$<BUILD_INTERFACE:${TAU_BOOST_INCLUDE_DIR_RESOLVED}>)
	find_package(Threads REQUIRED)
	target_link_libraries(tauparser_net PUBLIC Threads::Threads)
	tau_parser_use_boringssl(tauparser_net PRIVATE)
endif()
if(WIN32)
	# crypt32 gives the Windows ROOT store to the TLS trust store.
	target_link_libraries(tauparser_net PUBLIC ws2_32 mswsock bcrypt advapi32
		crypt32)
endif()

if(TAU_PARSER_INSTALL)
	install(TARGETS tauparser_net
		EXPORT "${PROJECT_NAME}Targets"
		ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
		COMPONENT "Library")
endif()
