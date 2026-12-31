# public headers and sources
set(TAU_PARSER_HEADERS
	build_stamp.h
	defs.h
	devhelpers.h
	forest.h
	forest.tmpl.h
	grammar.tmpl.h
	grammar_description.h
	grammar_inspector.h
	grammar_regular.tmpl.h
	grammar_options.h
	grammar_options.tmpl.h
	parser.h
	parser_options.h
	parser_options.tmpl.h
	parser.tmpl.h
	parser_lr0.tmpl.h
	parse_defaults.h
	prod_table.h
	parser_result.tmpl.h
	parser_strings.h
	parser_strings.tmpl.h
	parser_term_color_macros.h
	recoders.h
	recoders.impl.h
	shaping_projection.h
	tree_printer.h
	tree_printer.tmpl.h
	tgf/generator_names.h
	tgf/ast_gen.h
	format/tgf/tgf.h
	format/tgf/tgf_sources.h
	format/tgf/tgf_parser.generated.h
	format/json/json.h
	format/json/json.tmpl.h
	format/json/json_parser.generated.h
	format/iri/iri.h
	format/iri/iri_ip.h
	format/iri/punycode.h
	format/iri/idna.h
	format/iri/iri_idna.h
	format/iri/iri_parser.generated.h
	format/xml/xml.h
	format/xml/xml.tmpl.h
	format/xml/xml_options.h
	format/xml/xml_parser.generated.h
	format/xml/xml_tree.tmpl.h
	format/xml/xml_tree_builders.tmpl.h
	format/xml/xml_tree_from_parser.tmpl.h
	format/json/json_tree.tmpl.h
	format/json/json_tree_builders.tmpl.h
	format/json/json_tree_from_parser.tmpl.h
	format/json/json_tree_printers.tmpl.h
	version_license.h
	utility/characters.h
	utility/characters.impl.h
	utility/charclasses.h
	utility/charclasses.impl.h
	utility/unicode_properties.h
	utility/unicode_normalization.h
	utility/unicode_normalization.tmpl.h
	utility/bidi_class.h
	utility/idna_mapping.h
	utility/joining_type.h
	utility/unicode/17.0.0/charclasses_unicode.generated.h
	utility/unicode/17.0.0/unicode_properties.generated.h
	utility/unicode/17.0.0/bidi_class.generated.h
	utility/unicode/17.0.0/normalization.generated.h
	utility/unicode/17.0.0/idna_mapping.generated.h
	utility/unicode/17.0.0/joining_type.generated.h
	utility/unicode/16.0.0/charclasses_unicode.generated.h
	utility/unicode/16.0.0/unicode_properties.generated.h
	utility/unicode/16.0.0/bidi_class.generated.h
	utility/unicode/16.0.0/normalization.generated.h
	utility/unicode/16.0.0/idna_mapping.generated.h
	utility/unicode/16.0.0/joining_type.generated.h
	utility/python_charclasses.h
	utility/decimal.h
	utility/decimal.tmpl.h
	utility/dense_map.h
	utility/diagnostics.h
	utility/diagnostics.tmpl.h
	utility/environment.h
	utility/filesystem.h
	utility/filesystem.tmpl.h
	utility/graph.h
	utility/hex.h
	utility/line_break.h
	utility/regular.h
	utility/regular.tmpl.h
	utility/measure.h
	utility/memory_map.h
	utility/memory_map.tmpl.h
	utility/options_types.h
	utility/options_types.tmpl.h
	utility/options.h
	utility/options.tmpl.h
	utility/options.impl.h
	utility/program_args.h
	utility/program_args.tmpl.h
	utility/program_codes.h
	utility/program_codes.tmpl.h
	utility/repl.h
	utility/repl_client_evaluator_base.h
	utility/repl_client_evaluator_base.tmpl.h
	utility/repl_evaluator_base.h
	utility/repl_evaluator_base.tmpl.h
	utility/repl_ftxui.h
	utility/repl_ftxui.tmpl.h
	utility/repl_history_policy.h
	utility/repl_json.h
	utility/repl_json.tmpl.h
	utility/repl_result.h
	utility/repl_run.h
	utility/secret_bytes.h
	utility/secret_bytes.tmpl.h
	utility/os_random.h
	utility/os_random.tmpl.h
	utility/process_hardening.h
	utility/process_hardening.tmpl.h
	utility/secret_prompt.h
	utility/secret_prompt.tmpl.h
	utility/string_out.h
	utility/temp_file.h
	utility/temp_file.tmpl.h
	utility/term.h
	utility/term.impl.h
	utility/term_colors.h
	utility/terminal_traits.h
	utility/text_position.h
	utility/tree.h
	utility/tree.tmpl.h
	utility/tree_options.h
	utility/utf8_offsets.h
	utility/utf8char_traits.h
	utility/wait.h
	utility/wait.tmpl.h
	net/fd_passing.h
	net/hmac.h
	net/line_address.h
	net/line_address.tmpl.h
	net/line_transport.h
	net/line_client.h
	net/line_reader.h
	net/line_server.h
	net/line_support.h
	net/request_budget.h
	CACHE STRING "Tau Parser headers files"
)

set(TAU_PARSER_SOURCES
	parser.cpp
	format/tgf/tgf.cpp
	format/tgf/tgf_sources.cpp
	utility/options.cpp
	format/tgf/tgf_parser.generated.cpp
	format/json/json_parser.generated.cpp
	format/iri/iri_parser.generated.cpp
	format/xml/xml_parser.generated.cpp
	"${TAU_PARSER_BUILD_STAMP_SOURCE}"
)

set(TAU_PARSER_LIBS unordered_dense)
if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND
	CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	list(APPEND TAU_PARSER_LIBS psapi)
endif()
# os_random.h reads the entropy source of the system through BCryptGenRandom.
if(WIN32)
	list(APPEND TAU_PARSER_LIBS bcrypt)
endif()

# A translation unit that instantiates the parser templates has more sections
# than a COFF object takes, so each consumer with cl or clang-cl needs /bigobj.
function(tauparser_consumer_options target)
	if(MSVC)
		target_compile_options(${target} INTERFACE /bigobj)
	endif()
endfunction()

if(TAU_PARSER_BUILD_HEADER_ONLY)
	add_library(tauparser INTERFACE)
	target_include_directories(tauparser INTERFACE
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
		$<BUILD_INTERFACE:${TAU_PARSER_GENERATED_INCLUDE_DIR}>
		$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
	)
	target_compile_definitions(tauparser INTERFACE TAU_PARSER_BUILD_HEADER_ONLY)
	tauparser_setup(tauparser INTERFACE "")
	tauparser_consumer_options(tauparser)
	target_link_libraries(tauparser INTERFACE ${TAU_PARSER_LIBS})
else()
	if(TAU_PARSER_BUILD_STATIC_LIBRARY)
		add_library(tauparser_static STATIC ${TAU_PARSER_SOURCES})
		# On Windows the static archive and the import library of the DLL
		# are both <name>.lib, so the static archive takes its own name.
		if(WIN32)
			set_target_properties(tauparser_static PROPERTIES
				OUTPUT_NAME "tauparser_static"
			)
		else()
			set_target_properties(tauparser_static PROPERTIES
				OUTPUT_NAME "tauparser"
			)
		endif()
		target_include_directories(tauparser_static PUBLIC
			$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
			$<BUILD_INTERFACE:${TAU_PARSER_GENERATED_INCLUDE_DIR}>
			$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
		)
		tauparser_setup(tauparser_static PUBLIC "")
		tauparser_consumer_options(tauparser_static)
		target_link_libraries(tauparser_static PUBLIC ${TAU_PARSER_LIBS})
	endif()

	if(TAU_PARSER_BUILD_SHARED_LIBRARY)
		add_library(tauparser_shared SHARED ${TAU_PARSER_SOURCES})
		set_target_properties(tauparser_shared PROPERTIES
			OUTPUT_NAME "tauparser"
		)
		target_include_directories(tauparser_shared PUBLIC
			$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
			$<BUILD_INTERFACE:${TAU_PARSER_GENERATED_INCLUDE_DIR}>
			$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
		)
		tauparser_setup(tauparser_shared PUBLIC "")
		tauparser_consumer_options(tauparser_shared)
		target_link_libraries(tauparser_shared PUBLIC ${TAU_PARSER_LIBS})
	endif()

	# Create an alias target for backward compatibility
	if(TAU_PARSER_BUILD_STATIC_LIBRARY)
		add_library(tauparser ALIAS tauparser_static)
	elseif(TAU_PARSER_BUILD_SHARED_LIBRARY)
		add_library(tauparser ALIAS tauparser_shared)
	endif()
endif()

# The tgf core libraries and the tests share these parsers, so each one
# compiles one time. A build can have the tests and no tgf program.
if(NOT TAU_PARSER_BUILD_HEADER_ONLY AND (TAU_PARSER_BUILD_TGF
		OR TAU_PARSER_BUILD_CONNECT OR TAU_PARSER_BUILD_TESTS))
	set(_generated_parsers tgf/tgf_repl_parser.generated.cpp)
	# the tgf-connect client needs only the REPL parser
	if(TAU_PARSER_BUILD_TGF OR TAU_PARSER_BUILD_TESTS)
		list(APPEND _generated_parsers
			format/treemr/treemr_parser.generated.cpp
			format/tgf.test/tgf_test_parser.generated.cpp)
	endif()
	add_library(tgf_generated_parsers STATIC ${_generated_parsers})
	tauparser_setup(tgf_generated_parsers PUBLIC tauparser)
	set_source_files_properties(${_generated_parsers}
		PROPERTIES COMPILE_OPTIONS "${TAU_PARSER_DATA_SOURCE_OPTIONS}")
	if(NOT WIN32)
		target_compile_options(tgf_generated_parsers PRIVATE -fPIC)
	endif()
endif()

if(TAU_PARSER_BUILD_NET)
	add_subdirectory(net)
endif()

include(tauparser-licenses)

# install targets
#################
include(GNUInstallDirs)
if(TAU_PARSER_INSTALL)
	if(DEFINED CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
		set(CMAKE_INSTALL_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/install"
			CACHE PATH "library installation dir" FORCE
		)
	endif()

	message(STATUS "installing library targets to ${CMAKE_INSTALL_BINDIR}, ${CMAKE_INSTALL_LIBDIR}, ${CMAKE_INSTALL_INCLUDEDIR}")
	# The SDK carries no Boost, so the headers that include it stay in the
	# build. The other net headers need no Boost and go into every SDK.
	install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/
		DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME}
		COMPONENT "Library"
		FILES_MATCHING
			PATTERN "*.h"
			PATTERN "line_server_asio.h" EXCLUDE
			PATTERN "line_server_seam.h" EXCLUDE
			PATTERN "websocket_message.h" EXCLUDE
			PATTERN "tls_trust.h" EXCLUDE
			PATTERN "tgf" EXCLUDE
			PATTERN "doctest*.h" EXCLUDE
			# A stale copy holds a wrong version, so the SDK does not ship it.
			PATTERN "version_license.h" EXCLUDE
			PATTERN "CMakeFiles" EXCLUDE
			PATTERN "CMakeLists.txt" EXCLUDE
			PATTERN "*.cmake*" EXCLUDE
	)
	# `PATTERN "tgf" EXCLUDE` drops the whole format/tgf/ directory, but parser.h
	# includes format/tgf/tgf.h unless TAU_PARSER_NO_TGF is set, so the SDK must
	# carry it. Re-add just that directory's headers.
	install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/format/tgf
		DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME}/format
		COMPONENT "Library"
		FILES_MATCHING PATTERN "*.h"
	)
	install(FILES
		"${TAU_PARSER_GENERATED_INCLUDE_DIR}/tau_parser_version_license.h"
		DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME}
		COMPONENT "Library"
	)
	# Install targets based on what was built
	if(TAU_PARSER_BUILD_STATIC_LIBRARY)
		install(TARGETS tauparser_static
			EXPORT "${PROJECT_NAME}Targets"
			RUNTIME       DESTINATION ${CMAKE_INSTALL_BINDIR}
			LIBRARY       DESTINATION ${CMAKE_INSTALL_LIBDIR}
			ARCHIVE       DESTINATION ${CMAKE_INSTALL_LIBDIR}
			COMPONENT     "Library"
			INCLUDES      DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME}
		)
	endif()

	if(TAU_PARSER_BUILD_SHARED_LIBRARY)
		install(TARGETS tauparser_shared
			EXPORT "${PROJECT_NAME}Targets"
			RUNTIME       DESTINATION ${CMAKE_INSTALL_BINDIR}
			LIBRARY       DESTINATION ${CMAKE_INSTALL_LIBDIR}
			ARCHIVE       DESTINATION ${CMAKE_INSTALL_LIBDIR}
			COMPONENT     "Library"
			INCLUDES      DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME}
		)
	endif()

	# unordered_dense dependency
	install(TARGETS unordered_dense
		EXPORT "${PROJECT_NAME}Targets"
		COMPONENT "Library"
	)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../external/ankerl/unordered_dense.h")
		install(FILES
			"${CMAKE_CURRENT_SOURCE_DIR}/../external/ankerl/unordered_dense.h"
			DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/ankerl
			COMPONENT "Library"
		)
	elseif(DEFINED unordered_dense_SOURCE_DIR)
		install(DIRECTORY "${unordered_dense_SOURCE_DIR}/include/ankerl"
			DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
			COMPONENT "Library"
			FILES_MATCHING PATTERN "*.h"
		)
	elseif(NOT TAU_PARSER_UNORDERED_DENSE_HEADER_ROOT STREQUAL "")
		# Ship the header from the resolved package prefix, so the SDK stays
		# self-contained and no package path enters the export.
		install(DIRECTORY "${TAU_PARSER_UNORDERED_DENSE_HEADER_ROOT}/ankerl"
			DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
			COMPONENT "Library"
			FILES_MATCHING PATTERN "*.h"
		)
	endif()
	tauparser_unordered_dense_license(_license)
	tauparser_install_license(unordered_dense "${_license}" Documentation)
	tauparser_unicode_tables_license(_license)
	tauparser_install_license(unicode_tables "${_license}" Documentation)
	# tauparser_net compiles in the Boost headers.
	if(TARGET tauparser_net AND NOT EMSCRIPTEN)
		tauparser_boost_license(_license)
		tauparser_install_license(boost "${_license}" Documentation)
	endif()

	# install cmake configuration if not header-only
	if(NOT TAU_PARSER_BUILD_HEADER_ONLY)
		message(STATUS "installing cmake configuration to cmake/")
		install(EXPORT "${PROJECT_NAME}Targets"
			FILE "${PROJECT_NAME}Targets.cmake"
			NAMESPACE ${namespace}::
			DESTINATION cmake
		)
	endif()
endif()

include(CMakePackageConfigHelpers)
set(TAU_PARSER_CONFIG_HAS_NET OFF)
if(TARGET tauparser_net)
	set(TAU_PARSER_CONFIG_HAS_NET ON)
endif()
set(TAU_PARSER_CONFIG_UNICODE_VERSION "${TAU_PARSER_UNICODE_VERSION}")
set(TAU_PARSER_CONFIG_BUNDLED_TLS OFF)
set(TAU_PARSER_CONFIG_TLS_HAS_SSL OFF)
set(TAU_PARSER_CONFIG_TLS_THREADS OFF)
set(TAU_PARSER_CONFIG_CRYPTO_DEPS "")
tau_parser_tls_archives(TAU_PARSER_CONFIG_CRYPTO_LIBRARY
	TAU_PARSER_CONFIG_SSL_LIBRARY "${MSVC}")
if(TAU_PARSER_BORINGSSL_PREFIX)
	set(TAU_PARSER_CONFIG_BUNDLED_TLS ON)
	set(_tls_archives "${TAU_PARSER_CONFIG_CRYPTO_LIBRARY}")
	if(NOT EMSCRIPTEN)
		set(TAU_PARSER_CONFIG_TLS_HAS_SSL ON)
		list(APPEND _tls_archives "${TAU_PARSER_CONFIG_SSL_LIBRARY}")
		if(WIN32)
			set(TAU_PARSER_CONFIG_CRYPTO_DEPS
				ws2_32 crypt32 advapi32 user32 gdi32)
			# BoringSSL uses pthreads on MinGW.
			if(NOT MSVC)
				set(TAU_PARSER_CONFIG_TLS_THREADS ON)
				list(APPEND TAU_PARSER_CONFIG_CRYPTO_DEPS Threads::Threads)
			endif()
		else()
			set(TAU_PARSER_CONFIG_TLS_THREADS ON)
			set(TAU_PARSER_CONFIG_CRYPTO_DEPS Threads::Threads ${CMAKE_DL_LIBS})
		endif()
	endif()
	if(TAU_PARSER_INSTALL)
		# The installed targets must work without the dependency store.
		foreach(_archive IN LISTS _tls_archives)
			if(NOT EXISTS "${TAU_PARSER_BORINGSSL_PREFIX}/lib/${_archive}")
				message(FATAL_ERROR
					"The BoringSSL package has no archive: '${_archive}'")
			endif()
			install(FILES "${TAU_PARSER_BORINGSSL_PREFIX}/lib/${_archive}"
				DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT "Library")
		endforeach()
		if(NOT EXISTS "${TAU_PARSER_BORINGSSL_PREFIX}/include/openssl/crypto.h")
			message(FATAL_ERROR "The BoringSSL package has no headers")
		endif()
		install(DIRECTORY "${TAU_PARSER_BORINGSSL_PREFIX}/include/openssl"
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" COMPONENT "Library")
		tauparser_install_tls_licenses(Documentation)
	endif()
endif()
set(TAU_PARSER_CONFIG_BUNDLED_ARGON2 OFF)
tau_parser_argon2_archive(TAU_PARSER_CONFIG_ARGON2_LIBRARY "${MSVC}")
if(TAU_PARSER_ARGON2_PREFIX)
	set(TAU_PARSER_CONFIG_BUNDLED_ARGON2 ON)
	if(TAU_PARSER_INSTALL)
		set(_argon2_archive
			"${TAU_PARSER_ARGON2_PREFIX}/lib/${TAU_PARSER_CONFIG_ARGON2_LIBRARY}")
		if(NOT EXISTS "${_argon2_archive}")
			message(FATAL_ERROR
				"The Argon2 package has no archive: '${_argon2_archive}'")
		endif()
		install(FILES "${_argon2_archive}"
			DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT "Library")
		install(FILES "${TAU_PARSER_ARGON2_PREFIX}/include/argon2.h"
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" COMPONENT "Library")
		set(_argon2_license
			"${TAU_PARSER_ARGON2_PREFIX}/share/licenses/argon2/LICENSE")
		if(NOT EXISTS "${_argon2_license}")
			message(FATAL_ERROR
				"The argon2 package has no license file: ${_argon2_license}")
		endif()
		tauparser_install_license(argon2 "${_argon2_license}" Documentation)
	endif()
endif()
write_basic_package_version_file(
	"${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
	VERSION "${version}"
	COMPATIBILITY AnyNewerVersion
)
configure_package_config_file(${CMAKE_CURRENT_SOURCE_DIR}/Config.cmake.in
	"${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
	INSTALL_DESTINATION cmake
	PATH_VARS CMAKE_INSTALL_LIBDIR CMAKE_INSTALL_INCLUDEDIR
		CMAKE_INSTALL_BINDIR
)

if(TAU_PARSER_INSTALL)
	install(FILES "${PROJECT_SOURCE_DIR}/cmake/generate-parser.cmake"
		DESTINATION cmake
	)
	install(FILES
		"${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
		"${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
		DESTINATION cmake
	)

	if(NOT TAU_PARSER_BUILD_HEADER_ONLY)
		message(STATUS "Exporting ${PROJECT_NAME}Targets to ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Targets.cmake")
		export(EXPORT "${PROJECT_NAME}Targets"
			FILE "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Targets.cmake"
			NAMESPACE ${namespace}::
		)
	endif()
endif()
