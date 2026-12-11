# License files of the libraries that the parser packages compile in or
# link, by the source of each library. A package that the build was given
# must hold one. A system package can lack it, and then the resolver gives "".

include_guard(GLOBAL)
include(FetchContent)

# Sets <out> to the first existing file of ARGN and keeps the answer, so a
# second package of the same build reads it without a second status line.
function(tauparser_license_file out name required)
	get_property(_known GLOBAL PROPERTY "TAU_PARSER_LICENSE_${name}" SET)
	if(_known)
		get_property(_file GLOBAL PROPERTY "TAU_PARSER_LICENSE_${name}")
		set(${out} "${_file}" PARENT_SCOPE)
		return()
	endif()
	set(_found "")
	foreach(_file IN LISTS ARGN)
		if(EXISTS "${_file}")
			set(_found "${_file}")
			break()
		endif()
	endforeach()
	if(_found STREQUAL "")
		if(required)
			message(FATAL_ERROR
				"The ${name} package has no license file: ${ARGN}")
		endif()
		message(STATUS
			"${name}: the system package has no license file to install")
	endif()
	set_property(GLOBAL PROPERTY "TAU_PARSER_LICENSE_${name}" "${_found}")
	set(${out} "${_found}" PARENT_SCOPE)
endfunction()

function(tauparser_unordered_dense_license out)
	FetchContent_GetProperties(unordered_dense)
	if(NOT TAU_PARSER_UNORDERED_DENSE_PREFIX STREQUAL "")
		tauparser_license_file(_file unordered_dense ON
			"${TAU_PARSER_UNORDERED_DENSE_PREFIX}/share/licenses/unordered_dense/LICENSE")
	elseif(EXISTS "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../external/ankerl/unordered_dense.h")
		tauparser_license_file(_file unordered_dense ON
			"${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../external/ankerl/LICENSE")
	elseif(unordered_dense_POPULATED)
		tauparser_license_file(_file unordered_dense ON
			"${unordered_dense_SOURCE_DIR}/LICENSE")
	else()
		tauparser_license_file(_file unordered_dense OFF
			"${TAU_PARSER_UNORDERED_DENSE_HEADER_ROOT}/../share/licenses/unordered_dense/LICENSE"
			"${TAU_PARSER_UNORDERED_DENSE_HEADER_ROOT}/../share/doc/unordered_dense/LICENSE")
	endif()
	set(${out} "${_file}" PARENT_SCOPE)
endfunction()

function(tauparser_ftxui_license out)
	FetchContent_GetProperties(ftxui)
	if(TAU_PARSER_FTXUI_PREFIX)
		tauparser_license_file(_file FTXUI ON
			"${TAU_PARSER_FTXUI_PREFIX}/share/licenses/FTXUI/LICENSE")
	elseif(ftxui_POPULATED)
		tauparser_license_file(_file FTXUI ON "${ftxui_SOURCE_DIR}/LICENSE")
	else()
		# ftxui_DIR is <prefix>/lib/cmake/ftxui
		tauparser_license_file(_file FTXUI OFF
			"${ftxui_DIR}/../../../share/licenses/FTXUI/LICENSE"
			"${ftxui_DIR}/../../../share/doc/ftxui/LICENSE")
	endif()
	set(${out} "${_file}" PARENT_SCOPE)
endfunction()

function(tauparser_boost_license out)
	set(_given OFF)
	if(TAU_BOOST_INCLUDE_DIR OR (TAU_PARSER_DEPS_FROM_STORE
			AND TAU_PARSER_BOOST_HEADERS_PREFIX))
		set(_given ON)
	endif()
	# A store package keeps the file under share, a Boost source tree at
	# its root, which is also its include folder.
	# The include folder of a store package is a link in the build folder,
	# and Windows resolves its "/.." as text, so use the prefix.
	if(TAU_PARSER_DEPS_FROM_STORE AND TAU_PARSER_BOOST_HEADERS_PREFIX
			AND NOT TAU_BOOST_INCLUDE_DIR)
		tauparser_license_file(_file boost ON
			"${TAU_PARSER_BOOST_HEADERS_PREFIX}/share/licenses/boost/LICENSE_1_0.txt")
	else()
		tauparser_license_file(_file boost ${_given}
			"${TAU_BOOST_INCLUDE_DIR_RESOLVED}/../share/licenses/boost/LICENSE_1_0.txt"
			"${TAU_BOOST_INCLUDE_DIR_RESOLVED}/LICENSE_1_0.txt"
			"${TAU_BOOST_INCLUDE_DIR_RESOLVED}/../share/doc/boost/LICENSE_1_0.txt")
	endif()
	set(${out} "${_file}" PARENT_SCOPE)
endfunction()

# Installs the license files of the BoringSSL package of
# TAU_PARSER_BORINGSSL_PREFIX, else of the OpenSSL::SSL target of an outer
# project, for each component in ARGN.
function(tauparser_install_tls_licenses)
	set(_dir "")
	if(TAU_PARSER_BORINGSSL_PREFIX)
		set(_dir "${TAU_PARSER_BORINGSSL_PREFIX}/share/licenses/boringssl")
	elseif(TARGET OpenSSL::SSL)
		get_target_property(_includes OpenSSL::SSL INTERFACE_INCLUDE_DIRECTORIES)
		if(TARGET OpenSSL::Crypto)
			get_target_property(_crypto OpenSSL::Crypto
				INTERFACE_INCLUDE_DIRECTORIES)
			list(APPEND _includes ${_crypto})
		endif()
		foreach(_include IN LISTS _includes)
			if(EXISTS "${_include}/../share/licenses/boringssl/LICENSE")
				get_filename_component(_dir
					"${_include}/../share/licenses/boringssl" ABSOLUTE)
				break()
			endif()
		endforeach()
		if(_dir STREQUAL "")
			message(STATUS
				"boringssl: the package of the outer project has no license file to install")
			return()
		endif()
	else()
		return()
	endif()
	# libcrypto compiles the fiat code, and its license names AUTHORS.
	foreach(_file IN ITEMS LICENSE fiat/LICENSE fiat/AUTHORS)
		if(NOT EXISTS "${_dir}/${_file}")
			message(FATAL_ERROR
				"The boringssl package has no license file: ${_dir}/${_file}")
		endif()
	endforeach()
	foreach(_component IN LISTS ARGN)
		install(DIRECTORY "${_dir}/"
			DESTINATION "${TAU_PARSER_DOC_DESTINATION}/boringssl"
			COMPONENT "${_component}")
		install(DIRECTORY "${_dir}/"
			DESTINATION "share/licenses/boringssl" COMPONENT "${_component}")
	endforeach()
endfunction()

function(tauparser_unicode_tables_license out)
	tauparser_license_file(_file unicode_tables ON
		"${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/utility/unicode/LICENSE")
	set(${out} "${_file}" PARENT_SCOPE)
endfunction()

# Installs <file> into share/licenses/<name> and the doc folder of each
# component in ARGN. An empty <file> installs nothing.
function(tauparser_install_license name file)
	if(file STREQUAL "")
		return()
	endif()
	foreach(_component IN LISTS ARGN)
		install(FILES "${file}"
			DESTINATION "${TAU_PARSER_DOC_DESTINATION}/${name}"
			RENAME LICENSE COMPONENT "${_component}")
		install(FILES "${file}"
			DESTINATION "share/licenses/${name}" COMPONENT "${_component}")
	endforeach()
endfunction()

# The target <target> writes <dir>/<name>/ with the license file of each
# library in the wasm package. The folder of the parser also holds NOTICE.txt,
# so a copy of the npm package keeps the notices of the included software.
function(tauparser_wasm_licenses target dir node_modules_dir)
	set(_names tauparser tauparser)
	set(_files "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../LICENSE.md"
		"${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../NOTICE.txt")
	tauparser_unicode_tables_license(_file)
	list(APPEND _names unicode_tables)
	list(APPEND _files "${_file}")
	tauparser_unordered_dense_license(_file)
	if(NOT _file STREQUAL "")
		list(APPEND _names unordered_dense)
		list(APPEND _files "${_file}")
	endif()
	if(TARGET tgf_standalone)
		tauparser_ftxui_license(_file)
		if(NOT _file STREQUAL "")
			list(APPEND _names FTXUI)
			list(APPEND _files "${_file}")
		endif()
	endif()
	if(TAU_PARSER_BUILD_BROWSER_PAGE)
		foreach(_pkg IN ITEMS xterm addon-fit addon-webgl)
			list(APPEND _names "${_pkg}")
			list(APPEND _files "${node_modules_dir}/@xterm/${_pkg}/LICENSE")
		endforeach()
	endif()
	list(APPEND _names emscripten musl)
	list(APPEND _files "${EMSCRIPTEN_ROOT_PATH}/LICENSE"
		"${EMSCRIPTEN_ROOT_PATH}/system/lib/libc/musl/COPYRIGHT")
	foreach(_lib IN ITEMS libcxx libcxxabi libunwind compiler-rt llvm-libc)
		list(APPEND _names "${_lib}")
		list(APPEND _files "${EMSCRIPTEN_ROOT_PATH}/system/lib/${_lib}/LICENSE.TXT")
	endforeach()

	set(_commands COMMAND ${CMAKE_COMMAND} -E rm -rf "${dir}")
	foreach(_name _file IN ZIP_LISTS _names _files)
		if(NOT EXISTS "${_file}")
			message(FATAL_ERROR "The ${_name} license file is missing: '${_file}'")
		endif()
		list(APPEND _commands
			COMMAND ${CMAKE_COMMAND} -E make_directory "${dir}/${_name}"
			COMMAND ${CMAKE_COMMAND} -E copy "${_file}" "${dir}/${_name}/")
	endforeach()
	add_custom_target(${target} ALL ${_commands}
		COMMENT "Copying the license files of the wasm package")
endfunction()
