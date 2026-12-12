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

	file(MAKE_DIRECTORY "${WORK_DIR}")

	# a header-only build resolves productions() inline, so only a library
	# build can compile the table as data in a source of its own
	set(GEN_OUTPUTS "${GEN_H}")
	set(GEN_HEADER_ONLY true)
	if(NOT TAU_PARSER_BUILD_HEADER_ONLY)
		list(APPEND GEN_OUTPUTS "${GEN_CPP}")
		set(GEN_HEADER_ONLY false)
	endif()
	add_custom_command(
		OUTPUT  ${GEN_OUTPUTS}
		COMMAND $<TARGET_FILE:tgf> "${TGF_FILE}" gen
			--name "${SPEC_GEN_NAME}" --output-dir "${WORK_DIR}"
			--utf8 --header-only ${GEN_HEADER_ONLY}
		DEPENDS "${TGF_FILE}" tgf
		COMMENT "specialize: generating ${SPEC_GEN_NAME}.generated.h"
		VERBATIM
	)
	set_source_files_properties(${GEN_OUTPUTS} PROPERTIES GENERATED TRUE)

	file(READ "${TGF_FILE}" SPEC_GRAMMAR_SOURCE)
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TGF_FILE}")
	set(SPEC_DELIM "TGF_GRAMMAR")
	set(_attempt 0)
	set(SPEC_END_MARKER ")${SPEC_DELIM}\"")
	string(FIND "${SPEC_GRAMMAR_SOURCE}" "${SPEC_END_MARKER}" _found)
	while(NOT _found EQUAL -1)
		math(EXPR _attempt "${_attempt} + 1")
		set(SPEC_DELIM "TGF_GRAMMAR_${_attempt}")
		if(_attempt GREATER 16)
			message(FATAL_ERROR "specialize: cannot find raw-string delimiter")
		endif()
		set(SPEC_END_MARKER ")${SPEC_DELIM}\"")
		string(FIND "${SPEC_GRAMMAR_SOURCE}" "${SPEC_END_MARKER}" _found)
	endwhile()

	# A compiler needs to accept only 65536 characters in one literal. A
	# cut at a line end, or else before the lead byte of a UTF-8 sequence,
	# keeps each part valid UTF-8.
	set(_part_max 60000)
	set(SPEC_GRAMMAR_PARTS "")
	set(_rest "${SPEC_GRAMMAR_SOURCE}")
	string(LENGTH "${_rest}" _len)
	while(_len GREATER 0)
		set(_cut ${_len})
		if(_len GREATER _part_max)
			string(SUBSTRING "${_rest}" 0 ${_part_max} _part)
			string(FIND "${_part}" "\n" _nl REVERSE)
			if(_nl GREATER -1)
				math(EXPR _cut "${_nl} + 1")
			else()
				set(_cut ${_part_max})
				# step back over the continuation bytes 10xxxxxx
				string(SUBSTRING "${_rest}" ${_cut} 1 _byte)
				string(HEX "${_byte}" _hex)
				while(_hex MATCHES "^[89ab]")
					math(EXPR _cut "${_cut} - 1")
					string(SUBSTRING "${_rest}" ${_cut} 1 _byte)
					string(HEX "${_byte}" _hex)
				endwhile()
			endif()
		endif()
		string(SUBSTRING "${_rest}" 0 ${_cut} _part)
		string(APPEND SPEC_GRAMMAR_PARTS
			"R\"${SPEC_DELIM}(${_part})${SPEC_DELIM}\",\n")
		string(SUBSTRING "${_rest}" ${_cut} -1 _rest)
		math(EXPR _len "${_len} - ${_cut}")
	endwhile()
	# an array needs one element
	if(SPEC_GRAMMAR_PARTS STREQUAL "")
		set(SPEC_GRAMMAR_PARTS "\"\",\n")
	endif()

	set(SPEC_PARSER_NAME      "${SPEC_GEN_NAME}")
	set(SPEC_GENERATED_HEADER "${SPEC_GEN_NAME}.generated.h")
	set(SPEC_DISPLAY_NAME     "${BASENAME}.tgf")
	configure_file(
		"${PROJECT_SOURCE_DIR}/cmake/specialize/specialized_main.cpp.in"
		"${MAIN_CPP}"
		@ONLY
	)

	add_executable(${SPEC_EXE_NAME} "${MAIN_CPP}" ${GEN_OUTPUTS})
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
