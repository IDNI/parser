# Adds an executable with the parser of TGF_FILE built in. The binary embeds
# the texts of the grammar and of its used files, and the depfile of gen makes
# a change of a used file run gen again.
function(add_tgf_specialization_for TGF_FILE)
	cmake_parse_arguments(SPEC "" "EXE_NAME;GEN_NAME" "" ${ARGN})

	get_filename_component(BASENAME "${TGF_FILE}" NAME_WE)
	if(NOT SPEC_EXE_NAME)
		set(SPEC_EXE_NAME "${BASENAME}_grammar")
	endif()
	if(NOT SPEC_GEN_NAME)
		set(SPEC_GEN_NAME "${BASENAME}_parser")
	endif()

	set(WORK_DIR  "${CMAKE_BINARY_DIR}/specialize/${SPEC_EXE_NAME}")
	set(GEN_H     "${WORK_DIR}/${SPEC_GEN_NAME}.generated.h")
	set(GEN_CPP   "${WORK_DIR}/${SPEC_GEN_NAME}.generated.cpp")
	set(MAIN_CPP  "${WORK_DIR}/main.cpp")
	set(SOURCE_DATA "${WORK_DIR}/${SPEC_GEN_NAME}.sources.inc")
	set(DEPFILE   "${WORK_DIR}/${SPEC_GEN_NAME}.d")

	file(MAKE_DIRECTORY "${WORK_DIR}")

	# a header-only build resolves productions() inline, so only a library
	# build can compile the table as data in a source of its own
	set(GEN_OUTPUTS "${GEN_H}")
	set(GEN_HEADER_ONLY true)
	if(NOT TAU_PARSER_BUILD_HEADER_ONLY)
		list(APPEND GEN_OUTPUTS "${GEN_CPP}")
		set(GEN_HEADER_ONLY false)
	endif()
	# gen reads the used files, so only its depfile names them
	add_custom_command(
		OUTPUT  ${GEN_OUTPUTS} "${SOURCE_DATA}"
		COMMAND $<TARGET_FILE:tgf> "${TGF_FILE}" gen
			--name "${SPEC_GEN_NAME}" --output-dir "${WORK_DIR}"
			--utf8 --header-only ${GEN_HEADER_ONLY}
			--source-data "${SOURCE_DATA}" --depfile "${DEPFILE}"
		DEPENDS "${TGF_FILE}" tgf
		DEPFILE "${DEPFILE}"
		COMMENT "specialize: generating ${SPEC_GEN_NAME}.generated.h"
		VERBATIM
	)
	set_source_files_properties(${GEN_OUTPUTS} "${SOURCE_DATA}"
		PROPERTIES GENERATED TRUE)

	set(SPEC_PARSER_NAME      "${SPEC_GEN_NAME}")
	set(SPEC_GENERATED_HEADER "${SPEC_GEN_NAME}.generated.h")
	set(SPEC_SOURCE_DATA      "${SPEC_GEN_NAME}.sources.inc")
	set(SPEC_DISPLAY_NAME     "${BASENAME}.tgf")
	configure_file(
		"${PROJECT_SOURCE_DIR}/cmake/specialize/specialized_main.cpp.in"
		"${MAIN_CPP}"
		@ONLY
	)

	add_executable(${SPEC_EXE_NAME} "${MAIN_CPP}" ${GEN_OUTPUTS}
		"${SOURCE_DATA}")
	if(NOT TAU_PARSER_BUILD_HEADER_ONLY)
		set_source_files_properties("${GEN_CPP}" PROPERTIES
			COMPILE_OPTIONS "${TAU_PARSER_DATA_SOURCE_OPTIONS}")
	endif()
	target_include_directories(${SPEC_EXE_NAME} PRIVATE
		"${WORK_DIR}"
		"${PROJECT_SOURCE_DIR}/src"
	)
	tauparser_setup(${SPEC_EXE_NAME} PRIVATE tgf_cli_core)
endfunction()
