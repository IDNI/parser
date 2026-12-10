# public headers and sources
set(TAU_PARSER_HEADERS
	build_stamp.h
	defs.h
	devhelpers.h
	forest.h
	forest.tmpl.h
	grammar.tmpl.h
	grammar_regular.tmpl.h
	grammar_options.h
	grammar_options.tmpl.h
	parser.h
	parser_options.h
	parser_options.tmpl.h
	parser.tmpl.h
	parser_lr0.tmpl.h
	parse_defaults.h
	parser_result.tmpl.h
	parser_strings.h
	parser_strings.tmpl.h
	parser_term_color_macros.h
	recoders.h
	format/tgf/tgf.h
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
	utility/regular.h
	utility/regular.tmpl.h
	utility/measure.h
	utility/memory_map.h
	utility/memory_map.tmpl.h
	utility/options_types.h
	utility/options_types.tmpl.h
	utility/options.h
	utility/options.tmpl.h
	utility/program_args.h
	utility/program_args.tmpl.h
	utility/program_codes.h
	utility/program_codes.tmpl.h
	utility/repl.h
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
	net/line_address.h
	net/line_address.tmpl.h
	net/line_transport.h
	net/line_client.h
	net/line_reader.h
	net/line_server.h
	net/line_support.h
	CACHE STRING "Tau Parser headers files"
)

set(TAU_PARSER_SOURCES
	parser.cpp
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

if(TAU_PARSER_BUILD_HEADER_ONLY)
	add_library(tauparser INTERFACE)
	target_include_directories(tauparser INTERFACE
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
		$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
	)
	target_compile_definitions(tauparser INTERFACE TAU_PARSER_BUILD_HEADER_ONLY)
	tauparser_setup(tauparser INTERFACE "")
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
			$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
		)
		tauparser_setup(tauparser_static PUBLIC "")
		target_link_libraries(tauparser_static PUBLIC ${TAU_PARSER_LIBS})
	endif()

	if(TAU_PARSER_BUILD_SHARED_LIBRARY)
		add_library(tauparser_shared SHARED ${TAU_PARSER_SOURCES})
		set_target_properties(tauparser_shared PROPERTIES
			OUTPUT_NAME "tauparser"
		)
		target_include_directories(tauparser_shared PUBLIC
			$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
			$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
		)
		tauparser_setup(tauparser_shared PUBLIC "")
		target_link_libraries(tauparser_shared PUBLIC ${TAU_PARSER_LIBS})
	endif()

	# Create an alias target for backward compatibility
	if(TAU_PARSER_BUILD_STATIC_LIBRARY)
		add_library(tauparser ALIAS tauparser_static)
	elseif(TAU_PARSER_BUILD_SHARED_LIBRARY)
		add_library(tauparser ALIAS tauparser_shared)
	endif()
endif()

if(TAU_PARSER_BUILD_NET)
	add_subdirectory(net)
endif()

# install targets
#################
if(TAU_PARSER_INSTALL)
	include(GNUInstallDirs)
	if(DEFINED CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
		set(CMAKE_INSTALL_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/install"
			CACHE PATH "library installation dir" FORCE
		)
	endif()

	message(STATUS "installing library targets to ${CMAKE_INSTALL_BINDIR}, ${CMAKE_INSTALL_LIBDIR}, ${CMAKE_INSTALL_INCLUDEDIR}")
	# The SDK carries no Boost, so the header that includes it stays in the
	# build. The net headers go with the net library only.
	set(_tau_parser_header_excludes PATTERN "line_server_asio.h" EXCLUDE)
	if(NOT TARGET tauparser_net)
		list(APPEND _tau_parser_header_excludes PATTERN "net" EXCLUDE)
	endif()
	install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/
		DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME}
		COMPONENT "Library"
		FILES_MATCHING
			PATTERN "*.h"
			${_tau_parser_header_excludes}
			PATTERN "tgf" EXCLUDE
			PATTERN "doctest*.h" EXCLUDE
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
write_basic_package_version_file(
	"${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
	VERSION "${version}"
	COMPATIBILITY AnyNewerVersion
)
configure_package_config_file(${CMAKE_CURRENT_SOURCE_DIR}/Config.cmake.in
	"${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
	INSTALL_DESTINATION cmake
)

if(TAU_PARSER_INSTALL)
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
