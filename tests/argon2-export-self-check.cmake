# Self-check for the Argon2 export: the prefix check and the target of
# cmake/parser-deps.cmake, the target of the installed config
# src/Config.cmake.in, and the package checks of the SDK install.

# cmake -DSOURCE=<parser source> -DGENERATOR=<gen> -DCC=<compiler>
#   -DCXX=<compiler> [-DUNORDERED_DENSE_SOURCE=<dir>]
#   [-DUNORDERED_DENSE_PREFIX=<dir>] -P argon2-export-self-check.cmake

# Each case configures a fixture project or the parser with a fake package.
# Nothing is built. Any mismatch is a FATAL_ERROR.

cmake_minimum_required(VERSION 3.22)

foreach(_v SOURCE GENERATOR CC CXX)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "argon2-export: -D${_v}= is required")
	endif()
endforeach()
get_filename_component(SOURCE "${SOURCE}" ABSOLUTE)
set(_module "${SOURCE}/cmake/parser-deps.cmake")
set(_config_in "${SOURCE}/src/Config.cmake.in")

# The temporary trees go to the temporary folder of the system, not to the
# build tree. The compares and the fixture sources need forward slashes.
if(DEFINED ENV{TMPDIR} AND NOT "$ENV{TMPDIR}" STREQUAL "")
	file(TO_CMAKE_PATH "$ENV{TMPDIR}" _tmp)
elseif(DEFINED ENV{TEMP} AND NOT "$ENV{TEMP}" STREQUAL "")
	file(TO_CMAKE_PATH "$ENV{TEMP}" _tmp)
else()
	set(_tmp "/tmp")
endif()
string(RANDOM LENGTH 16 _token)
set(_root_name "argon2-export-${_token}")
set(_root "${_tmp}/${_root_name}")

# A function, because a macro reads a backslash of the output as an escape.
function(export_fail msg)
	file(REMOVE_RECURSE "${_root}")
	message(FATAL_ERROR "argon2-export self-check: ${msg}")
endfunction()

# expect_location(<case> <text> <path>): the static Argon2 target of <text>
# lies at a path that holds <path>. The folders above the root stay out, as the
# SDK can print the long form of a Windows 8.3 name of the temporary folder.
function(expect_location what text path)
	set(_words "argon2 target: STATIC_LIBRARY _defs-NOTFOUND ")
	string(FIND "${text}" "${_words}" _at)
	if(_at EQUAL -1)
		export_fail("${what}: ${text}")
	endif()
	string(LENGTH "${_words}" _length)
	math(EXPR _at "${_at} + ${_length}")
	string(SUBSTRING "${text}" ${_at} -1 _location)
	# The next status line of CMake starts with " -- ".
	string(FIND "${_location}" " -- " _end)
	if(NOT _end EQUAL -1)
		string(SUBSTRING "${_location}" 0 ${_end} _location)
	endif()
	# run() makes each run of white space one space, so <path> gets that form.
	string(REGEX REPLACE "[ \t\r\n]+" " " _path "${path}")
	string(FIND "${_location}" "${_path}" _at)
	if(_at EQUAL -1)
		export_fail("${what}: ${text}")
	endif()
endfunction()

# run(<case> <source> <out-rc> <out-text> [cmake arguments...]): configure
# <source> in a fresh build tree
function(run what source out_rc out_text)
	string(MAKE_C_IDENTIFIER "${what}" _tree)
	execute_process(COMMAND "${CMAKE_COMMAND}" -G "${GENERATOR}"
			"-DCMAKE_C_COMPILER=${CC}" "-DCMAKE_CXX_COMPILER=${CXX}"
			-S "${source}" -B "${_root}/${_tree}" ${ARGN}
		RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
	# CMake wraps a long message, so the checks read one flat line.
	string(REGEX REPLACE "[ \t\r\n]+" " " _text "${_out}${_err}")
	set(${out_rc} "${_rc}" PARENT_SCOPE)
	set(${out_text} "${_text}" PARENT_SCOPE)
endfunction()

# An outer project can define the target before the parser or the SDK.
set(_outer "if(OUTER_ARGON2)
	add_library(Argon2::Argon2 INTERFACE IMPORTED)
	set_target_properties(Argon2::Argon2 PROPERTIES
		INTERFACE_COMPILE_DEFINITIONS OUTER_ARGON2)
endif()
")
set(_report "get_target_property(_type Argon2::Argon2 TYPE)
get_target_property(_defs Argon2::Argon2 INTERFACE_COMPILE_DEFINITIONS)
set(_location \"\")
if(NOT _type STREQUAL \"INTERFACE_LIBRARY\")
	get_target_property(_location Argon2::Argon2 IMPORTED_LOCATION)
endif()
message(STATUS \"argon2 target: \${_type} \${_defs} \${_location}\")
")

file(WRITE "${_root}/deps-src/CMakeLists.txt" "cmake_minimum_required(VERSION 3.22)
project(argon2_deps_fixture C)
${_outer}include(\"${_module}\")
${_report}")

# An installed SDK with a bundled Argon2, as src/CMakeLists.txt writes its
# config.
file(WRITE "${_root}/sdk-src/CMakeLists.txt" "cmake_minimum_required(VERSION 3.22)
project(argon2_sdk_fixture C)
include(CMakePackageConfigHelpers)
set(PROJECT_NAME tauparser)
set(TAU_PARSER_CONFIG_HAS_NET OFF)
set(TAU_PARSER_CONFIG_BUNDLED_TLS OFF)
set(TAU_PARSER_CONFIG_TLS_THREADS OFF)
set(TAU_PARSER_CONFIG_BUNDLED_ARGON2 ON)
set(TAU_PARSER_CONFIG_ARGON2_LIBRARY libargon2.a)
set(CMAKE_INSTALL_LIBDIR lib)
set(CMAKE_INSTALL_INCLUDEDIR include)
set(_sdk \"\${CMAKE_BINARY_DIR}/sdk\")
configure_package_config_file(\"${_config_in}\"
	\"\${_sdk}/cmake/tauparserConfig.cmake\"
	INSTALL_DESTINATION cmake INSTALL_PREFIX \"\${_sdk}\"
	PATH_VARS CMAKE_INSTALL_LIBDIR CMAKE_INSTALL_INCLUDEDIR)
file(WRITE \"\${_sdk}/cmake/tauparserTargets.cmake\" \"\")
file(WRITE \"\${_sdk}/cmake/generate-parser.cmake\" \"\")
${_outer}find_package(tauparser CONFIG REQUIRED PATHS \"\${_sdk}/cmake\"
	NO_DEFAULT_PATH)
${_report}")

# A package with each file, and copies that each lack one file.
set(_full "${_root}/argon2-full")
file(WRITE "${_full}/include/argon2.h" "")
file(WRITE "${_full}/lib/libargon2.a" "")
file(WRITE "${_full}/lib/argon2.lib" "")
file(WRITE "${_full}/share/licenses/argon2/LICENSE" "")
set(_no_header "${_root}/argon2-no-header")
file(WRITE "${_no_header}/lib/libargon2.a" "")
set(_no_archive "${_root}/argon2-no-archive")
file(WRITE "${_no_archive}/include/argon2.h" "")
file(WRITE "${_no_archive}/share/licenses/argon2/LICENSE" "")
set(_no_license "${_root}/argon2-no-license")
file(WRITE "${_no_license}/include/argon2.h" "")
file(WRITE "${_no_license}/lib/libargon2.a" "")
file(WRITE "${_no_license}/lib/argon2.lib" "")

# --- the build tree -----------------------------------------------------------

run("deps no header" "${_root}/deps-src" _rc _text
	"-DTAU_PARSER_ARGON2_PREFIX=${_no_header}")
if(_rc EQUAL 0)
	export_fail("a prefix with no argon2.h: the configure passed")
endif()
if(NOT _text MATCHES "holds no argon2.h")
	export_fail("a prefix with no argon2.h: no argon2.h error: ${_text}")
endif()

run("deps full" "${_root}/deps-src" _rc _text
	"-DTAU_PARSER_ARGON2_PREFIX=${_full}")
if(NOT _rc EQUAL 0)
	export_fail("a full prefix: the configure failed: ${_text}")
endif()
expect_location("a full prefix: no target of the prefix" "${_text}"
	"/${_root_name}/argon2-full/lib/")

run("deps outer" "${_root}/deps-src" _rc _text
	"-DTAU_PARSER_ARGON2_PREFIX=${_full}" -DOUTER_ARGON2=ON)
if(NOT _rc EQUAL 0)
	export_fail("an outer target in the build tree: the configure failed: ${_text}")
endif()
if(NOT _text MATCHES "argon2 target: INTERFACE_LIBRARY OUTER_ARGON2")
	export_fail("an outer target in the build tree: it did not stay: ${_text}")
endif()

# --- the installed config -----------------------------------------------------

run("sdk no outer" "${_root}/sdk-src" _rc _text)
if(NOT _rc EQUAL 0)
	export_fail("an SDK with no outer target: the configure failed: ${_text}")
endif()
string(MAKE_C_IDENTIFIER "sdk no outer" _tree)
expect_location("an SDK with no outer target: no target of the SDK" "${_text}"
	"/${_root_name}/${_tree}/sdk/lib/libargon2.a")

run("sdk outer" "${_root}/sdk-src" _rc _text -DOUTER_ARGON2=ON)
if(NOT _rc EQUAL 0)
	export_fail("an SDK after an outer target: the configure failed: ${_text}")
endif()
if(NOT _text MATCHES "argon2 target: INTERFACE_LIBRARY OUTER_ARGON2")
	export_fail("an SDK after an outer target: it did not stay: ${_text}")
endif()

# --- the SDK install ----------------------------------------------------------

set(_parser_args
	-DCMAKE_BUILD_TYPE=Release
	-DTAU_PARSER_DEPS_FROM_STORE=OFF
	-DTAU_PARSER_INSTALL=ON
	-DTAU_PARSER_BUILD_STATIC_LIBRARY=ON
	-DTAU_PARSER_BUILD_NET=OFF
	-DTAU_PARSER_BUILD_TGF=OFF
	-DTAU_PARSER_BUILD_TESTS=OFF
	-DTAU_PARSER_BUILD_EXAMPLES=OFF
	-DTAU_PARSER_DONT_USE_FTXUI=ON
	-DTAU_PARSER_LTO=OFF
	"-DCMAKE_INSTALL_PREFIX=${_root}/install")
# The test build has unordered_dense already, so the configure needs no network.
if(UNORDERED_DENSE_SOURCE AND EXISTS "${UNORDERED_DENSE_SOURCE}")
	list(APPEND _parser_args
		"-DFETCHCONTENT_SOURCE_DIR_UNORDERED_DENSE=${UNORDERED_DENSE_SOURCE}")
endif()
if(UNORDERED_DENSE_PREFIX AND EXISTS "${UNORDERED_DENSE_PREFIX}")
	list(APPEND _parser_args
		"-DTAU_PARSER_UNORDERED_DENSE_PREFIX=${UNORDERED_DENSE_PREFIX}")
endif()

run("sdk install full" "${SOURCE}" _rc _text ${_parser_args}
	"-DTAU_PARSER_ARGON2_PREFIX=${_full}")
if(NOT _rc EQUAL 0)
	export_fail("an SDK install of a full package: the configure failed: ${_text}")
endif()

run("sdk install no archive" "${SOURCE}" _rc _text ${_parser_args}
	"-DTAU_PARSER_ARGON2_PREFIX=${_no_archive}")
if(_rc EQUAL 0)
	export_fail("an SDK install with no archive: the configure passed")
endif()
if(NOT _text MATCHES "The Argon2 package has no archive")
	export_fail("an SDK install with no archive: no archive error: ${_text}")
endif()

run("sdk install no license" "${SOURCE}" _rc _text ${_parser_args}
	"-DTAU_PARSER_ARGON2_PREFIX=${_no_license}")
if(_rc EQUAL 0)
	export_fail("an SDK install with no license: the configure passed")
endif()
if(NOT _text MATCHES "The argon2 package has no license file")
	export_fail("an SDK install with no license: no license error: ${_text}")
endif()

file(REMOVE_RECURSE "${_root}")
