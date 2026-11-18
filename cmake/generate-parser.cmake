cmake_minimum_required(VERSION 3.22.1 FATAL_ERROR)

# One target per grammar: a static library, EXCLUDE_FROM_ALL, holding just
# that grammar's generated parser. Nothing here selects grammars -- the
# custom command that runs the tgf tool only fires once some other target
# actually links <stem>_parser, so an unlinked grammar never builds.
#
# `--header-only false` puts the grammar table in a .cpp compiled once,
# instead of in the header where every including TU pays for it. Linking
# <stem>_parser hands a consumer its include directory for free, so its
# bare #include "<stem>_parser.generated.h" keeps resolving unchanged.
#
# Not usable for a grammar the tgf tool itself needs to compile (tgf.tgf,
# and anything tgf_cli.cpp/.h pulls in): the custom command below depends
# on the tgf target, so linking its output back into tgf's own build is a
# cycle -- the tool cannot generate the parser it needs in order to exist.
# Those parsers' generated files stay committed in the source tree instead.

# generate_parser(<grammar.tgf> [UTF8] [TGF_ARGS <arg>...])
# UTF8 passes --utf8 to `tgf gen`, so the parser reads UTF-8 code points.
# Example: generate_parser(turtle.tgf UTF8 TGF_ARGS --namespace rdf)
# Example: generate_parser(x.tgf TGF_ARGS --unproductive-error)

# TGF_ARGS go to `tgf gen` as they are. Do not give --name, --output or
# --output-dir, because the target expects the default file names.
function(generate_parser tgf_filename)
	cmake_parse_arguments(PARSE_ARGV 1 _gp "UTF8" "" "TGF_ARGS")
	if(_gp_UNPARSED_ARGUMENTS)
		message(FATAL_ERROR
			"generate_parser(${tgf_filename}): unknown argument "
			"'${_gp_UNPARSED_ARGUMENTS}'")
	endif()
	set(_gen_args "")
	if(_gp_UTF8)
		list(APPEND _gen_args --utf8)
	endif()
	list(APPEND _gen_args ${_gp_TGF_ARGS})

	if(CMAKE_CROSSCOMPILING AND NOT TAU_TGF_EXECUTABLE)
		message(FATAL_ERROR
			"generate_parser(${tgf_filename}): set TAU_TGF_EXECUTABLE to a "
			"host tgf; resolve one with tau_deps_resolve_host_tgf() from "
			"cmake/tau-deps.cmake")
	endif()
	if(NOT TAU_TGF_EXECUTABLE AND NOT TAU_TGF_DEPEND)
		message(FATAL_ERROR
			"generate_parser(${tgf_filename}): the SDK has no tgf; set "
			"TAU_TGF_EXECUTABLE or install the SDK with tgf")
	endif()

	set(_tgf_cmd "${TAU_TGF_EXECUTABLE}")
	set(_tgf_depends "")
	if(TAU_TGF_EXECUTABLE AND NOT TAU_TGF_DEPEND)
		if(NOT IS_ABSOLUTE "${TAU_TGF_EXECUTABLE}")
			message(FATAL_ERROR
				"generate_parser(${tgf_filename}): TAU_TGF_EXECUTABLE "
				"must be an absolute path")
		endif()
		if(NOT EXISTS "${TAU_TGF_EXECUTABLE}")
			message(FATAL_ERROR
				"generate_parser(${tgf_filename}): TAU_TGF_EXECUTABLE "
				"'${TAU_TGF_EXECUTABLE}' is missing")
		endif()
		set(_tgf_depends "${TAU_TGF_EXECUTABLE}")
	elseif(TARGET ${TAU_TGF_DEPEND})
		if(NOT _tgf_cmd)
			set(_tgf_cmd "$<TARGET_FILE:${TAU_TGF_DEPEND}>")
		endif()
		set(_tgf_depends ${TAU_TGF_DEPEND})
	else()
		message(FATAL_ERROR
			"generate_parser(${tgf_filename}): no usable tgf; set "
			"TAU_TGF_EXECUTABLE or install the SDK with tgf")
	endif()

	get_filename_component(_stem "${tgf_filename}" NAME_WE)
	get_filename_component(_tgf_abs "${tgf_filename}" ABSOLUTE)
	get_filename_component(_tgf_dir "${_tgf_abs}" DIRECTORY)
	get_filename_component(_tgf_base "${_tgf_abs}" NAME)
	set(_out_dir "${CMAKE_BINARY_DIR}/generated/parser/${_stem}")
	set(_header "${_out_dir}/${_stem}_parser.generated.h")
	set(_source "${_out_dir}/${_stem}_parser.generated.cpp")

	add_custom_command(
		OUTPUT "${_header}" "${_source}"
		COMMAND ${CMAKE_COMMAND} -E make_directory "${_out_dir}"
		COMMAND ${_tgf_cmd} "${_tgf_base}" gen
			--header-only false --output-dir "${_out_dir}" ${_gen_args}
		DEPENDS ${_tgf_depends} "${_tgf_abs}"
		WORKING_DIRECTORY "${_tgf_dir}"
		COMMENT "Generating parser from ${_stem}.tgf"
		VERBATIM)

	add_library(${_stem}_parser STATIC EXCLUDE_FROM_ALL "${_source}")
	# grammar tables are data; optimizing them wastes build time. cl keeps its
	# /O2: a /Od of one source over it is a D9025 warning.
	if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
		set_source_files_properties("${_source}"
			PROPERTIES COMPILE_OPTIONS "-O0;-fno-lto")
	elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		set_source_files_properties("${_source}"
			PROPERTIES COMPILE_OPTIONS "/Od")
	endif()
	target_include_directories(${_stem}_parser PUBLIC "${_out_dir}")
	target_link_libraries(${_stem}_parser PUBLIC tauparser)
endfunction(generate_parser)
