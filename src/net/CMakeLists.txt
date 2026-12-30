# Keep Boost in this library so the parser core needs no Boost headers.
# The browser client uses the browser WebSocket API.
if(EMSCRIPTEN)
	add_library(tauparser_net STATIC
		"${CMAKE_CURRENT_SOURCE_DIR}/line_transport_browser.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/line_client.cpp")
else()
	# The Windows test copy in tests/net shares these objects. It links its
	# own fault unit in place of line_server_seam.cpp, so the shipped library
	# holds no fault point.
	add_library(tauparser_net_common OBJECT
		"${CMAKE_CURRENT_SOURCE_DIR}/fd_passing.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/hmac.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/line_server.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/line_transport.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/line_client.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/line_support.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/tls_trust.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/boost_src.cpp")
	if(WIN32)
		add_library(tauparser_net STATIC
			"${CMAKE_CURRENT_SOURCE_DIR}/line_server_seam.cpp"
			$<TARGET_OBJECTS:tauparser_net_common>)
	else()
		add_library(tauparser_net STATIC
			$<TARGET_OBJECTS:tauparser_net_common>)
	endif()
endif()

# The test copy of the net library in tests/net must build with the same
# settings as the shipped library.
# CMAKE_CURRENT_FUNCTION_LIST_DIR needs CMake 3.17, and tests/net calls the
# function from another folder, so the folder is an internal cache entry.
set(TAUPARSER_NET_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "")
function(tauparser_net_setup target)
	tauparser_setup(${target} PUBLIC tauparser)
	include(GNUInstallDirs)
	target_include_directories(${target} PUBLIC
		$<BUILD_INTERFACE:${TAUPARSER_NET_SRC_DIR}/..>
		$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME}>
	)
	if(NOT EMSCRIPTEN)
		# Only the private headers include Boost, and a program outside this
		# repository uses line_server_post, so only this build reads Boost.
		target_include_directories(${target} SYSTEM PUBLIC
			$<BUILD_INTERFACE:${TAU_BOOST_INCLUDE_DIR_RESOLVED}>)
		# boost_src.cpp compiles Asio, Asio SSL and Beast one time. Each Asio
		# user links this library, so each one gets the same definitions.
		# No installed header includes Asio, so an SDK consumer gets none.
		target_compile_definitions(${target} PUBLIC
			$<BUILD_INTERFACE:BOOST_ASIO_SEPARATE_COMPILATION>
			$<BUILD_INTERFACE:BOOST_BEAST_SEPARATE_COMPILATION>)
		find_package(Threads REQUIRED)
		target_link_libraries(${target} PUBLIC Threads::Threads)
		tau_parser_use_boringssl(${target} PRIVATE)
	endif()
	if(WIN32)
		# crypt32 gives the Windows ROOT store to the TLS trust store.
		target_link_libraries(${target} PUBLIC ws2_32 mswsock advapi32
			crypt32)
	endif()
endfunction()

tauparser_net_setup(tauparser_net)
if(TARGET tauparser_net_common)
	tauparser_net_setup(tauparser_net_common)
endif()
if(NOT WIN32)
	target_compile_options(tauparser_net PRIVATE -fPIC)
	if(TARGET tauparser_net_common)
		target_compile_options(tauparser_net_common PRIVATE -fPIC)
	endif()
endif()
if(EMSCRIPTEN)
	# JSPI needs the wasm exceptions, so each consumer also takes them.
	target_compile_options(tauparser_net PUBLIC
		-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0)
	target_link_options(tauparser_net INTERFACE
		-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0 -sJSPI -Wno-experimental)
endif()

if(TAU_PARSER_INSTALL)
	install(TARGETS tauparser_net
		EXPORT "${PROJECT_NAME}Targets"
		ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
		COMPONENT "Library")
endif()
