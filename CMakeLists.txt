cmake_minimum_required(VERSION 3.22.1 FATAL_ERROR)

message(STATUS "Adding ${CMAKE_CURRENT_SOURCE_DIR}/cmake to CMAKE_MODULE_PATH")
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

# resolve TAU_SHARED_PREFIX (and TAU_BUILD_JOBS) from -D, env, or defaults;
# needed this early because use-emscripten.cmake reads TAU_SHARED_PREFIX_RESOLVED
# before project() below
include(tau-resolve)

# Read version from file and strip prerelease information for cmake project VERSION property
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" TAU_PARSER_VERSION)
string(STRIP "${TAU_PARSER_VERSION}" TAU_PARSER_VERSION)
string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" TAU_PARSER_TARGET_VERSION "${TAU_PARSER_VERSION}")
message(STATUS "Parser version: ${TAU_PARSER_TARGET_VERSION} / ${TAU_PARSER_VERSION}")

# Load machine-local cmake settings
include(CMakeLocalLists.txt OPTIONAL)

if(TAU_PARSER_BUILD_EMSCRIPTEN)
	include(use-emscripten)
	set_emscripten_toolchain()
	include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/emsdk-node.cmake")
	tau_parser_resolve_emsdk_node()
endif()

# Before project(), so that the compiler checks of project() read it too.
if(WIN32 AND NOT DEFINED CMAKE_USER_MAKE_RULES_OVERRIDE)
	set(CMAKE_USER_MAKE_RULES_OVERRIDE
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/clang-cl-rules.cmake")
endif()
# try_compile builds Debug by default, and the Debug flags of cl hold /Zi,
# which ccache rejects. Debug and RelWithDebInfo builds keep /Zi.
if(WIN32 AND NOT DEFINED CMAKE_TRY_COMPILE_CONFIGURATION)
	set(CMAKE_TRY_COMPILE_CONFIGURATION Release)
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
	include(tau-toolchain-guard)
endif()

# Project name and version
set(namespace "idni")
set(PROJECT_SHORT_NAME tauparser)
project("tauparser"
	VERSION "${TAU_PARSER_TARGET_VERSION}"
	DESCRIPTION "Tau Parser Library"
)
if(TAU_PARSER_BUILD_EMSCRIPTEN)
	tau_parser_record_wasm_node()
endif()
option(TAU_PARSER_INSTALL "Install tauparser targets and files" OFF)

if(NOT CMAKE_PROJECT_NAME STREQUAL PROJECT_NAME)
	message(STATUS
		"${PROJECT_NAME} as a subproject of [${CMAKE_PROJECT_NAME}]")
	set(TAU_PARSER_INSTALL OFF)
else()
	message(STATUS "${PROJECT_NAME} as a top project")
	set(TAU_PARSER_INSTALL ON)
endif()

# auto_marker keeps the cached value that a rule or the default wrote, so a
# compare can find a user choice. user_off_marker keeps a user OFF.
# Call it before option(cache_var).
function(tau_parser_option_user_set cache_var auto_marker user_off_marker
		result_var)
	get_property(_help CACHE ${cache_var} PROPERTY HELPSTRING)
	if(DEFINED CACHE{${user_off_marker}})
		set(${result_var} ON PARENT_SCOPE)
	elseif(DEFINED CACHE{${cache_var}}
			AND NOT DEFINED CACHE{CMAKE_CACHE_MAJOR_VERSION})
		# The cache is not saved yet, so the value comes from the command line.
		set(${result_var} ON PARENT_SCOPE)
	elseif(_help STREQUAL "No help, variable specified on the command line.")
		# A -D that repeats the cached value differs only in this help text.
		set(${result_var} ON PARENT_SCOPE)
	elseif(NOT DEFINED ${cache_var})
		set(${result_var} OFF PARENT_SCOPE)
	elseif(DEFINED CACHE{${auto_marker}})
		if("${${cache_var}}" STREQUAL "$CACHE{${auto_marker}}")
			set(${result_var} OFF PARENT_SCOPE)
		else()
			set(${result_var} ON PARENT_SCOPE)
		endif()
	elseif(NOT ${cache_var})
		set(${result_var} OFF PARENT_SCOPE)
	else()
		set(${result_var} ON PARENT_SCOPE)
	endif()
endfunction()

# Call it after the rules that decide cache_var.
function(tau_parser_option_record cache_var auto_marker user_off_marker
		user_set)
	if(user_set)
		if($CACHE{${cache_var}})
			unset(${user_off_marker} CACHE)
		else()
			set(${user_off_marker} ON CACHE INTERNAL "")
		endif()
		unset(${auto_marker} CACHE)
	else()
		unset(${user_off_marker} CACHE)
		set(${auto_marker} "$CACHE{${cache_var}}" CACHE INTERNAL "")
	endif()
endfunction()

# Options
option(TAU_PARSER_MEASURE              "Allow performance measures (scopes+counters)" OFF)
option(TAU_PARSER_MEASURE_SCOPES       "Measure timed scopes in reports"    OFF)
option(TAU_PARSER_MEASURE_COUNTERS      "Measure parse counters and metrics" OFF)
option(TAU_PARSER_ADDRESS_SANITIZER    "Enable address sanitizer"           OFF)
option(TAU_PARSER_THREAD_SANITIZER     "Enable thread sanitizer"            OFF)
option(TAU_PARSER_BUILD_ALL            "Build all"                          OFF)
option(TAU_PARSER_BUILD_DOC            "Build documentation"                OFF)
option(TAU_PARSER_BUILD_HEADER_ONLY    "Build header only library"          OFF)
option(TAU_PARSER_BUILD_STATIC_LIBRARY "Build static library"               OFF)
option(TAU_PARSER_BUILD_SHARED_LIBRARY "Build shared library"               OFF)
option(TAU_PARSER_BUILD_EMSCRIPTEN     "Build for Emscripten"               OFF)
option(TAU_PARSER_BUILD_TESTS          "Build library tests"                OFF)
tau_parser_option_user_set(TAU_PARSER_BUILD_EXAMPLES _TAU_EXAMPLES_AUTO
	_TAU_EXAMPLES_USER_OFF _TAU_EXAMPLES_USER_SET)
option(TAU_PARSER_BUILD_EXAMPLES       "Build examples"                     OFF)
option(TAU_PARSER_BUILD_BENCH          "Build the bench_enhancements benchmark" ON)
option(TAU_PARSER_BUILD_TGF            "Build tgf tool"                     OFF)
# whether the user chose the serve option (cmake/serve-option.cmake)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/serve-option.cmake")
tau_parser_serve_note_user_choice()
option(TAU_PARSER_BUILD_SERVE          "Build tgf serve and tgf connect (needs the Boost headers)" OFF)
option(TAU_PARSER_BUILD_CONNECT        "Build the tgf-connect client (needs the Boost headers)" OFF)
option(TAU_PARSER_BUILD_NET            "Build the line server and client library (needs the Boost headers off Emscripten)" OFF)
option(TAU_PARSER_BUILD_FUZZ           "Build the libFuzzer targets (clang only)" OFF)
set(TAU_BOOST_INCLUDE_DIR "" CACHE PATH
	"Boost headers for TAU_PARSER_BUILD_SERVE, TAU_PARSER_BUILD_CONNECT and TAU_PARSER_BUILD_NET (empty tries the store, then the system)")
set(TAU_PARSER_BORINGSSL_PREFIX "" CACHE PATH
	"BoringSSL package prefix for the native net library and SDK")
set(TAU_PARSER_ARGON2_PREFIX "" CACHE PATH
	"Argon2 package prefix for the SDK")
option(TAU_RUN_GRAMMAR_TESTS           "Run the .tgf.test grammar suites"   OFF)
option(TAU_PARSER_TEST_PYTHON_REQUIRED "Fail the configure when the REPL and schema tests get no Python venv" OFF)
option(TAU_PARSER_BUILD_BROWSER_TESTS  "Run WASM tests in headless Chrome (Emscripten only)" OFF)
option(TAU_PARSER_BUILD_BROWSER_PAGE   "Build the browser page files (Emscripten only)" OFF)
option(TAU_PARSER_WASM_PTHREADS        "Build the wasm tests with -pthread, so their thread cases run (Emscripten only)" OFF)
option(TAU_PARSER_MSVC_TESTS_O1        "Build the test programs with /O1 in place of /O2 (cl and clang-cl only)" ON)
option(TAU_PARSER_TESTS_O1             "Build the test programs with -O1 in place of -O3 (gcc, clang and em++ only)" OFF)
option(TAU_PARSER_TEST_SDK_MEASURE     "Build the SDK of the test sdk_consumer_no_net with the measures" OFF)
option(TAU_PARSER_TEST_SDK_MAIN_SETTINGS "Build the SDK of the test sdk_generate_parser_consumer with the FTXUI and serve settings of this build" OFF)
option(TAU_PARSER_DONT_USE_FTXUI       "Disable FTXUI"                      OFF)
option(TAU_PARSER_BUILD_PIC            "Build position independent code"    OFF)
option(TAU_PARSER_WINDOWS_PACKAGE      "Build Windows package"              OFF)
option(TAU_PARSER_WINDOWS_ZIP_PACKAGE  "Build Windows zip package"          OFF)
option(TAU_PARSER_MACOS_PACKAGE        "Build macOS package"                OFF)
option(TAU_PARSER_LTO                  "Build with link time optimization"  OFF)
set(TAU_PARSER_SPECIALIZE "" CACHE FILEPATH
	"TGF grammar file to specialize into a _grammar executable")
set(TAU_PARSER_UNICODE_VERSION "17.0.0" CACHE STRING
	"Unicode tables for charclasses and unicode properties (17.0.0 or 16.0.0)")

# Feed the TAU_BUILD_JOBS resolved by include(tau-resolve) above into
# CMAKE_BUILD_PARALLEL_LEVEL, so `cmake --build`/ctest and anything else
# that reads that env var agree with TAU_BUILD_JOBS.
set(ENV{CMAKE_BUILD_PARALLEL_LEVEL} "${TAU_BUILD_JOBS_RESOLVED}")

# tau-resolve.cmake hands back TAU_BUILD_JOBS_REASON as plain text (empty
# unless the value came from auto-detection); wrap it into this status
# line's "(...)" suffix here rather than in the resolver, so the resolver
# doesn't need to know how its caller wants the reason formatted.
set(_tau_build_jobs_reason_suffix "")
if(TAU_BUILD_JOBS_REASON)
	set(_tau_build_jobs_reason_suffix " (${TAU_BUILD_JOBS_REASON})")
endif()
message(STATUS "TAU_BUILD_JOBS: ${TAU_BUILD_JOBS_RESOLVED}${_tau_build_jobs_reason_suffix}")
unset(_tau_build_jobs_reason_suffix)
message(STATUS "TAU_SHARED_PREFIX: ${TAU_SHARED_PREFIX_RESOLVED}")

set_property(CACHE TAU_PARSER_MEASURE               PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_MEASURE_SCOPES        PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_MEASURE_COUNTERS      PROPERTY STRINGS "OFF" "ON")

if(TAU_PARSER_MEASURE)
	set(TAU_PARSER_MEASURE_SCOPES ON CACHE BOOL "" FORCE)
	set(TAU_PARSER_MEASURE_COUNTERS ON CACHE BOOL "" FORCE)
endif()
set_property(CACHE TAU_PARSER_ADDRESS_SANITIZER     PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_THREAD_SANITIZER      PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_ALL             PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_DOC             PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_HEADER_ONLY     PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_STATIC_LIBRARY  PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_SHARED_LIBRARY  PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_EMSCRIPTEN      PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_TESTS           PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_EXAMPLES        PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_BENCH           PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_TGF             PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_SERVE           PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_CONNECT         PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_NET             PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_FUZZ            PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_RUN_GRAMMAR_TESTS            PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_TEST_PYTHON_REQUIRED  PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_BROWSER_TESTS   PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_BUILD_BROWSER_PAGE    PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_WASM_PTHREADS         PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_MSVC_TESTS_O1         PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_TESTS_O1              PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_TEST_SDK_MEASURE      PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_TEST_SDK_MAIN_SETTINGS PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_DONT_USE_FTXUI        PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_WINDOWS_PACKAGE       PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_WINDOWS_ZIP_PACKAGE   PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_MACOS_PACKAGE         PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_LTO                   PROPERTY STRINGS "OFF" "ON")
set_property(CACHE TAU_PARSER_UNICODE_VERSION
	PROPERTY STRINGS "17.0.0" "16.0.0")

if(NOT TAU_PARSER_UNICODE_VERSION STREQUAL "17.0.0"
		AND NOT TAU_PARSER_UNICODE_VERSION STREQUAL "16.0.0")
	message(FATAL_ERROR
		"TAU_PARSER_UNICODE_VERSION must be 17.0.0 or 16.0.0, got "
		"'${TAU_PARSER_UNICODE_VERSION}'")
endif()
if(TAU_PARSER_UNICODE_VERSION STREQUAL "17.0.0")
	set(TAU_PARSER_UNICODE_VERSION_NUMBER 170000)
else()
	set(TAU_PARSER_UNICODE_VERSION_NUMBER 160000)
endif()

# build all
if(TAU_PARSER_BUILD_ALL)
	# write the cache, so it reports what this configure actually built
	set(TAU_PARSER_BUILD_HEADER_ONLY OFF
		CACHE BOOL "Build header only library" FORCE)
	set(TAU_PARSER_BUILD_STATIC_LIBRARY ON
		CACHE BOOL "Build static library" FORCE)
	set(TAU_PARSER_BUILD_SHARED_LIBRARY ON
		CACHE BOOL "Build shared library" FORCE)
	set(TAU_PARSER_BUILD_TESTS ON
		CACHE BOOL "Build library tests" FORCE)
	set(TAU_PARSER_BUILD_TGF ON
		CACHE BOOL "Build tgf tool" FORCE)
	set(TAU_PARSER_BUILD_EXAMPLES ON
		CACHE BOOL "Build examples" FORCE)
	set(TAU_PARSER_BUILD_DOC ON
		CACHE BOOL "Build documentation" FORCE)
	set(TAU_RUN_GRAMMAR_TESTS ON
		CACHE BOOL "Run the .tgf.test grammar suites" FORCE)
endif()

# grammar test suites run through the tgf tool
if(TAU_RUN_GRAMMAR_TESTS)
	set(TAU_PARSER_BUILD_TGF ON
		CACHE BOOL "Build tgf tool" FORCE)
endif()

# some library tests link tgf_cli_core, which Emscripten does not build
if(TAU_PARSER_BUILD_TESTS AND NOT TAU_PARSER_BUILD_EMSCRIPTEN)
	set(TAU_PARSER_BUILD_TGF ON
		CACHE BOOL "Build tgf tool" FORCE)
endif()

# the browser tests run the tgf program in a page, so they need the page
if(TAU_PARSER_BUILD_BROWSER_TESTS)
	set(TAU_PARSER_BUILD_BROWSER_PAGE ON
		CACHE BOOL "Build the browser page files (Emscripten only)" FORCE)
endif()

# the browser page is a build output of the tgf program
if(TAU_PARSER_BUILD_BROWSER_PAGE)
	set(TAU_PARSER_BUILD_TGF ON
		CACHE BOOL "Build tgf tool" FORCE)
endif()

# TGF executable requires performance measures
if(TAU_PARSER_BUILD_TGF)
	set(TAU_PARSER_MEASURE ON CACHE BOOL "Allow performance measures (scopes+counters)" FORCE)
	set(TAU_PARSER_MEASURE_SCOPES ON CACHE BOOL "Measure timed scopes in reports" FORCE)
	set(TAU_PARSER_MEASURE_COUNTERS ON CACHE BOOL "Measure parse counters and metrics" FORCE)
endif()

# tgf serve and tgf connect need the Boost headers. BUILD_ALL and the tests
# turn them on unless the user chose a value (cmake/serve-option.cmake). This
# runs after the final TAU_PARSER_BUILD_TGF value and before parser-deps.
tau_parser_decide_serve()
message(STATUS "TAU_PARSER_BUILD_SERVE: ${TAU_PARSER_BUILD_SERVE}")
# Example programs are part of the test gate unless the user turned them off.
if(_TAU_EXAMPLES_USER_SET)
	if(TAU_PARSER_BUILD_TESTS AND NOT TAU_PARSER_BUILD_EXAMPLES)
		include("${CMAKE_CURRENT_SOURCE_DIR}/tests/examples/example_tests_list.cmake")
		list(TRANSFORM EXAMPLE_TESTS PREPEND "example_"
			OUTPUT_VARIABLE _example_test_names)
		string(JOIN ", " _example_test_list ${_example_test_names})
		message(STATUS "The example_* tests do not run "
			"(${_example_test_list}): TAU_PARSER_BUILD_EXAMPLES is OFF")
	endif()
elseif(TAU_PARSER_BUILD_ALL OR (TAU_PARSER_BUILD_TESTS
		AND NOT TAU_PARSER_BUILD_EMSCRIPTEN))
	set(TAU_PARSER_BUILD_EXAMPLES ON
		CACHE BOOL "Build examples" FORCE)
else()
	set(TAU_PARSER_BUILD_EXAMPLES OFF
		CACHE BOOL "Build examples" FORCE)
endif()
tau_parser_option_record(TAU_PARSER_BUILD_EXAMPLES _TAU_EXAMPLES_AUTO
	_TAU_EXAMPLES_USER_OFF "${_TAU_EXAMPLES_USER_SET}")
unset(_TAU_EXAMPLES_USER_SET)
# Emscripten has no sockets.
if(TAU_PARSER_BUILD_EMSCRIPTEN)
	set(TAU_PARSER_BUILD_CONNECT OFF
		CACHE BOOL "Build the tgf-connect client (needs the Boost headers)" FORCE)
endif()
message(STATUS "TAU_PARSER_BUILD_CONNECT: ${TAU_PARSER_BUILD_CONNECT}")
message(STATUS "TAU_PARSER_BUILD_NET: ${TAU_PARSER_BUILD_NET}")
message(STATUS "TAU_PARSER_BUILD_FUZZ: ${TAU_PARSER_BUILD_FUZZ}")

if(TAU_PARSER_BUILD_HEADER_ONLY AND (TAU_PARSER_BUILD_STATIC_LIBRARY OR TAU_PARSER_BUILD_SHARED_LIBRARY))
	message(FATAL_ERROR "Cannot build header-only library together with static or shared libraries")
endif()

if(NOT TAU_PARSER_BUILD_HEADER_ONLY AND NOT TAU_PARSER_BUILD_STATIC_LIBRARY AND NOT TAU_PARSER_BUILD_SHARED_LIBRARY)
	set(TAU_PARSER_BUILD_HEADER_ONLY ON)
endif()

# Only the test targets get -pthread, so the library flags and the store id
# of the parser package stay the same.
if(TAU_PARSER_WASM_PTHREADS AND NOT EMSCRIPTEN)
	message(FATAL_ERROR
		"TAU_PARSER_WASM_PTHREADS=ON requires the Emscripten toolchain "
		"(configure with -DTAU_PARSER_BUILD_EMSCRIPTEN=ON); it has no "
		"meaning for a native build.")
endif()

if(TAU_PARSER_WINDOWS_PACKAGE AND TAU_PARSER_WINDOWS_ZIP_PACKAGE)
	message(FATAL_ERROR
	  "Cannot build both Windows and Windows zip packages at the same time")
endif()

################################################################################

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_VERBOSE_MAKEFILE true CACHE BOOL "")
# clang-cl reports the Clang id with MSVC set, and it takes the MSVC flags
set(TAU_PARSER_IS_GNU_OR_CLANG OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
	set(TAU_PARSER_IS_GNU_OR_CLANG ON)
endif()
# Grammar tables are data, so their sources build without optimization. cl
# keeps its /O2: a /Od of one source over it is a D9025 warning.
set(TAU_PARSER_DATA_SOURCE_OPTIONS "")
if(TAU_PARSER_IS_GNU_OR_CLANG)
	set(TAU_PARSER_DATA_SOURCE_OPTIONS -O0 -fno-lto)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	set(TAU_PARSER_DATA_SOURCE_OPTIONS /Od)
endif()

set(TAU_PARSER_IS_WINDOWS_GNU OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Windows"
	AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	set(TAU_PARSER_IS_WINDOWS_GNU ON)
endif()

set(TAU_PARSER_IS_CROSS_WINDOWS OFF)
if(CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_NAME STREQUAL "Windows")
	set(TAU_PARSER_IS_CROSS_WINDOWS ON)
endif()

set(USED_CMAKE_GENERATOR
	"${CMAKE_GENERATOR}" CACHE STRING "Expose CMAKE_GENERATOR" FORCE
)
if(USED_CMAKE_GENERATOR MATCHES "Ninja" AND TAU_PARSER_IS_GNU_OR_CLANG)
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fdiagnostics-color=always")
endif()

# parallel processing
# cmake_host_system_information(RESULT CORE_COUNT QUERY NUMBER_OF_LOGICAL_CORES)
if(TAU_BUILD_JOBS_RESOLVED GREATER 1)
	if(NOT DEFINED CMAKE_BUILD_PARALLEL_LEVEL)
		set(CMAKE_BUILD_PARALLEL_LEVEL ${TAU_BUILD_JOBS_RESOLVED})
	endif()
	message(STATUS "Parallel processing enabled (${TAU_BUILD_JOBS_RESOLVED} cores)")
endif()

if(TAU_PARSER_ADDRESS_SANITIZER AND TAU_PARSER_THREAD_SANITIZER)
	message(FATAL_ERROR "TAU_PARSER_ADDRESS_SANITIZER and "
		"TAU_PARSER_THREAD_SANITIZER cannot be ON together. Turn one of "
		"them OFF.")
endif()
set(TAU_PARSER_SANITIZE "")
if(TAU_PARSER_ADDRESS_SANITIZER)
	set(TAU_PARSER_SANITIZE "address")
elseif(TAU_PARSER_THREAD_SANITIZER)
	set(TAU_PARSER_SANITIZE "thread")
endif()
if(TAU_PARSER_SANITIZE AND TAU_PARSER_IS_GNU_OR_CLANG)
	foreach(flags CMAKE_C_FLAGS CMAKE_CXX_FLAGS CMAKE_EXE_LINKER_FLAGS
			CMAKE_SHARED_LINKER_FLAGS)
		set(${flags} "${${flags}} -fsanitize=${TAU_PARSER_SANITIZE}")
	endforeach()
endif()

# allowed build types
if(CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_CONFIGURATION_TYPES Debug Release RelWithDebInfo)
	set(CMAKE_CONFIGURATION_TYPES
		"${CMAKE_CONFIGURATION_TYPES}" CACHE STRING "" FORCE
	)
endif()

# default build type
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE "Release")
endif()

# link options
set(TAU_PARSER_DEFINITIONS
	TAU_PARSER_MEASURE
	TAU_PARSER_MEASURE_SCOPES
	TAU_PARSER_MEASURE_COUNTERS)
# LTO needs the flag on BOTH sides. A link-only -flto finds no IR in the
# objects and does nothing, which is what this used to do.
if(EMSCRIPTEN OR MINGW OR NOT TAU_PARSER_LTO)
	set(TAU_PARSER_LINK_OPTIONS "")
	set(TAU_PARSER_LTO_COMPILE_OPTIONS "")
elseif(TAU_PARSER_IS_GNU_OR_CLANG)
	set(TAU_PARSER_LINK_OPTIONS "-flto=auto")
	set(TAU_PARSER_LTO_COMPILE_OPTIONS "-flto=auto")
# clang-cl sets MSVC too, but it ignores /GL with a warning.
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
	set(TAU_PARSER_LINK_OPTIONS "/LTCG")
	set(TAU_PARSER_LTO_COMPILE_OPTIONS "/GL")
else()
	set(TAU_PARSER_LINK_OPTIONS "")
	set(TAU_PARSER_LTO_COMPILE_OPTIONS "")
endif()

# compile options for different build types
if(TAU_PARSER_IS_GNU_OR_CLANG)
	set(TAU_PARSER_DEBUG_OPTIONS          "-O0;-DDEBUG;-ggdb3")
	set(TAU_PARSER_RELEASE_OPTIONS        "-O3;-DNDEBUG")
	set(TAU_PARSER_RELWITHDEBINFO_OPTIONS "-O3;-DNDEBUG;-ggdb3")
	set(TAU_PARSER_DEVEL_OPTIONS          "-O0;-DDEBUG;-g0")
elseif(MSVC)
	set(TAU_PARSER_DEBUG_OPTIONS          "/Od;/DDEBUG;/Zi")
	set(TAU_PARSER_RELEASE_OPTIONS        "/O2;/DNDEBUG")
	set(TAU_PARSER_RELWITHDEBINFO_OPTIONS "/O2;/DNDEBUG;/Zi")
	set(TAU_PARSER_DEVEL_OPTIONS          "/Od;/DDEBUG;/Zi")
else()
	set(TAU_PARSER_DEBUG_OPTIONS          "-DDEBUG")
	set(TAU_PARSER_RELEASE_OPTIONS        "-DNDEBUG")
	set(TAU_PARSER_RELWITHDEBINFO_OPTIONS "-DNDEBUG")
	set(TAU_PARSER_DEVEL_OPTIONS          "-DDEBUG")
endif()
if (CMAKE_BUILD_TYPE STREQUAL "Debug")
	set(TAU_PARSER_COMPILE_OPTIONS "${TAU_PARSER_DEBUG_OPTIONS}")
elseif (CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
	set(TAU_PARSER_COMPILE_OPTIONS "${TAU_PARSER_RELWITHDEBINFO_OPTIONS}")
elseif (CMAKE_BUILD_TYPE STREQUAL "Release")
	set(TAU_PARSER_COMPILE_OPTIONS "${TAU_PARSER_RELEASE_OPTIONS}")
elseif (CMAKE_BUILD_TYPE STREQUAL "Devel")
	set(TAU_PARSER_COMPILE_OPTIONS "${TAU_PARSER_DEVEL_OPTIONS}")
endif()

if(TAU_PARSER_LTO_COMPILE_OPTIONS)
	set(TAU_PARSER_COMPILE_OPTIONS "${TAU_PARSER_COMPILE_OPTIONS};${TAU_PARSER_LTO_COMPILE_OPTIONS}")
endif()

if(TAU_PARSER_BUILD_PIC AND TAU_PARSER_IS_GNU_OR_CLANG)
	set(TAU_PARSER_COMPILE_OPTIONS "${TAU_PARSER_COMPILE_OPTIONS};-fPIC")
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND NOT MSVC)
	set(TAU_PARSER_COMPILE_OPTIONS
		"${TAU_PARSER_COMPILE_OPTIONS};-Wno-gnu-line-marker")
endif()

# install destinations
set(TAU_PARSER_BIN_DESTINATION "bin")
set(TAU_PARSER_DOC_DESTINATION "share/doc/${PROJECT_NAME}")

################################################################################
message(STATUS "TAU_PARSER_INSTALL:              ${TAU_PARSER_INSTALL}")
message(STATUS "TAU_PARSER_BUILD_ALL:            ${TAU_PARSER_BUILD_ALL}")
message(STATUS "TAU_PARSER_BUILD_DOC:            ${TAU_PARSER_BUILD_DOC}")
message(STATUS "TAU_PARSER_BUILD_HEADER_ONLY:    ${TAU_PARSER_BUILD_HEADER_ONLY}")
message(STATUS "TAU_PARSER_BUILD_STATIC_LIBRARY: ${TAU_PARSER_BUILD_STATIC_LIBRARY}")
message(STATUS "TAU_PARSER_BUILD_SHARED_LIBRARY: ${TAU_PARSER_BUILD_SHARED_LIBRARY}")
message(STATUS "TAU_PARSER_BUILD_EMSCRIPTEN:     ${TAU_PARSER_BUILD_EMSCRIPTEN}")
message(STATUS "TAU_PARSER_BUILD_TESTS:          ${TAU_PARSER_BUILD_TESTS}")
message(STATUS "TAU_PARSER_BUILD_EXAMPLES:       ${TAU_PARSER_BUILD_EXAMPLES}")
message(STATUS "TAU_PARSER_BUILD_BENCH:          ${TAU_PARSER_BUILD_BENCH}")
message(STATUS "TAU_PARSER_BUILD_TGF:            ${TAU_PARSER_BUILD_TGF}")
message(STATUS "TAU_RUN_GRAMMAR_TESTS:           ${TAU_RUN_GRAMMAR_TESTS}")
message(STATUS "TAU_PARSER_BUILD_BROWSER_TESTS:  ${TAU_PARSER_BUILD_BROWSER_TESTS}")
message(STATUS "TAU_PARSER_BUILD_BROWSER_PAGE:   ${TAU_PARSER_BUILD_BROWSER_PAGE}")
message(STATUS "TAU_PARSER_WASM_PTHREADS:        ${TAU_PARSER_WASM_PTHREADS}")
message(STATUS "TAU_PARSER_MSVC_TESTS_O1:        ${TAU_PARSER_MSVC_TESTS_O1}")
message(STATUS "TAU_PARSER_TESTS_O1:             ${TAU_PARSER_TESTS_O1}")
message(STATUS "TAU_PARSER_TEST_SDK_MEASURE:     ${TAU_PARSER_TEST_SDK_MEASURE}")
message(STATUS "TAU_PARSER_TEST_SDK_MAIN_SETTINGS: ${TAU_PARSER_TEST_SDK_MAIN_SETTINGS}")
message(STATUS "TAU_PARSER_DONT_USE_FTXUI:       ${TAU_PARSER_DONT_USE_FTXUI}")
message(STATUS "TAU_PARSER_SPECIALIZE:           ${TAU_PARSER_SPECIALIZE}")
message(STATUS "TAU_PARSER_UNICODE_VERSION:      ${TAU_PARSER_UNICODE_VERSION}")
message(STATUS "TAU_PARSER_BUILD_PIC:            ${TAU_PARSER_BUILD_PIC}")
message(STATUS "TAU_PARSER_ADDRESS_SANITIZER:    ${TAU_PARSER_ADDRESS_SANITIZER}")
message(STATUS "TAU_PARSER_THREAD_SANITIZER:     ${TAU_PARSER_THREAD_SANITIZER}")
message(STATUS "TAU_PARSER_WINDOWS_PACKAGE:      ${TAU_PARSER_WINDOWS_PACKAGE}")
message(STATUS "TAU_PARSER_WINDOWS_ZIP_PACKAGE:  ${TAU_PARSER_WINDOWS_ZIP_PACKAGE}")
message(STATUS "TAU_PARSER_MACOS_PACKAGE:        ${TAU_PARSER_MACOS_PACKAGE}")
message(STATUS "TAU_PARSER_LTO:                  ${TAU_PARSER_LTO}")
message(STATUS "TAU_PARSER_BIN_DESTINATION:      ${TAU_PARSER_BIN_DESTINATION}")
message(STATUS "TAU_PARSER_DOC_DESTINATION:      ${TAU_PARSER_DOC_DESTINATION}")
message(STATUS "TAU_PARSER_DEFINITIONS:          ${TAU_PARSER_DEFINITIONS}")
message(STATUS "TAU_PARSER_COMPILE_OPTIONS:      ${TAU_PARSER_COMPILE_OPTIONS}")
message(STATUS "TAU_PARSER_LINK_OPTIONS:         ${TAU_PARSER_LINK_OPTIONS}")
message(STATUS "TAU_PARSER_MEASURE:              ${TAU_PARSER_MEASURE}")
message(STATUS "TAU_PARSER_MEASURE_SCOPES:       ${TAU_PARSER_MEASURE_SCOPES}")
message(STATUS "TAU_PARSER_MEASURE_COUNTERS:     ${TAU_PARSER_MEASURE_COUNTERS}")
################################################################################
message(STATUS "CMAKE_BUILD_TYPE:                ${CMAKE_BUILD_TYPE}")
message(STATUS "CMAKE_C_COMPILER_LAUNCHER:       ${CMAKE_C_COMPILER_LAUNCHER}")
message(STATUS "CMAKE_CXX_COMPILER_LAUNCHER:     ${CMAKE_CXX_COMPILER_LAUNCHER}")
message(STATUS "CMAKE_CXX_COMPILER_ID:           ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "CMAKE_CXX_COMPILER:              ${CMAKE_CXX_COMPILER}")
message(STATUS "CMAKE_GENERATOR:                 ${CMAKE_GENERATOR}")
message(STATUS "CMAKE_BUILD_PARALLEL_LEVEL:      ${CMAKE_BUILD_PARALLEL_LEVEL}")
message(STATUS "CMAKE_MODULE_PATH:               ${CMAKE_MODULE_PATH}")
################################################################################

include(target_git_definitions)

# setups a tauparser target
function(tauparser_setup target access libs)
	include(target_setup)
	target_setup(${target} ${access}
		"${TAU_PARSER_DEFINITIONS}"
		"${TAU_PARSER_COMPILE_OPTIONS}"
		"${TAU_PARSER_LINK_OPTIONS}"
		"${libs}")
	target_compile_definitions(${target} ${access}
		TAU_PARSER_UNICODE_VERSION=${TAU_PARSER_UNICODE_VERSION_NUMBER})
endfunction()

################################################################################

# Store-resolved dependencies (unordered_dense, and FTXUI off wasm). Opt-in:
# -DTAU_PARSER_DEPS_FROM_STORE=ON; otherwise the paths below keep the
# system-package / FetchContent fallbacks.
include(parser-deps)

# Resolve the Boost include directory for the serve and net targets. The store prefix
# wins over a system package, because a store build must use the headers it
# resolved. The check fails early with a fix instead of a compiler error.
set(TAU_BOOST_INCLUDE_DIR_RESOLVED "")
# The browser WebSocket API needs no Boost headers.
if(TAU_PARSER_BUILD_SERVE OR TAU_PARSER_BUILD_CONNECT
		OR (TAU_PARSER_BUILD_NET AND NOT EMSCRIPTEN))
	if(TAU_BOOST_INCLUDE_DIR)
		set(TAU_BOOST_INCLUDE_DIR_RESOLVED "${TAU_BOOST_INCLUDE_DIR}")
	elseif(TAU_PARSER_DEPS_FROM_STORE AND TAU_PARSER_BOOST_HEADERS_PREFIX)
		set(TAU_BOOST_INCLUDE_DIR_RESOLVED
			"${TAU_PARSER_BOOST_HEADERS_INCLUDE_DIR}")
	else()
		find_package(Boost 1.86 CONFIG QUIET)
		if(Boost_FOUND AND Boost_INCLUDE_DIRS)
			set(TAU_BOOST_INCLUDE_DIR_RESOLVED "${Boost_INCLUDE_DIRS}")
		endif()
	endif()
	if(NOT EXISTS "${TAU_BOOST_INCLUDE_DIR_RESOLVED}/boost/version.hpp")
		message(FATAL_ERROR
			"TAU_PARSER_BUILD_SERVE, TAU_PARSER_BUILD_CONNECT and "
			"TAU_PARSER_BUILD_NET need the Boost headers, but no "
			"boost/version.hpp was found. Set -DTAU_BOOST_INCLUDE_DIR=<dir>, "
			"enable -DTAU_PARSER_DEPS_FROM_STORE=ON, or install Boost 1.86.")
	endif()
	message(STATUS "TAU_BOOST_INCLUDE_DIR: ${TAU_BOOST_INCLUDE_DIR_RESOLVED}")
endif()

if(NOT EMSCRIPTEN AND (TAU_PARSER_BUILD_NET
		OR TAU_PARSER_BUILD_SERVE OR TAU_PARSER_BUILD_CONNECT)
		AND NOT TARGET OpenSSL::SSL)
	message(FATAL_ERROR
		"TAU_PARSER_BUILD_NET, TAU_PARSER_BUILD_SERVE and "
		"TAU_PARSER_BUILD_CONNECT need the BoringSSL package. Enable "
		"-DTAU_PARSER_DEPS_FROM_STORE=ON, so that the store producer "
		"(./dev dep-boringssl) builds it, or give its prefix with "
		"-DTAU_PARSER_BORINGSSL_PREFIX=<prefix>.")
endif()

# ankerl/unordered_dense — Robin Hood open-addressing hash map (MIT)
include(unordered-dense)

################################################################################

include(version_license)
# Generated headers live in the build tree so parallel configures do not race.
set(TAU_PARSER_GENERATED_INCLUDE_DIR
	"${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${TAU_PARSER_GENERATED_INCLUDE_DIR}")
version_license(
	"${CMAKE_CURRENT_SOURCE_DIR}/cmake/version_license.h.template"
	"${TAU_PARSER_GENERATED_INCLUDE_DIR}/tau_parser_version_license.h")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/version_license.h")
	message(WARNING "The file src/version_license.h is stale. "
		"The build does not read it. Remove the file.")
endif()
# Only this source file holds the git values, so a new commit changes no
# other compile command and ccache keeps its entries.
set(TAU_PARSER_BUILD_STAMP_SOURCE
	"${CMAKE_CURRENT_BINARY_DIR}/tau_parser_build_stamp.cpp")
tau_parser_build_stamp("${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_stamp.cpp.in"
	"${TAU_PARSER_BUILD_STAMP_SOURCE}")

if (TAU_PARSER_BUILD_EMSCRIPTEN)
	if (EMSCRIPTEN)
		# a frame larger than the default 64 KB wasm stack overwrites static
		# data with no error; this covers each wasm program below and the tests
		add_link_options("SHELL:-s STACK_SIZE=1MB")
		add_subdirectory("js")
		add_subdirectory("js/syntax_highlighting")
		if(TAU_PARSER_BUILD_TGF)
			add_subdirectory("js/tgf")
		endif()
		include(tauparser-licenses)
		tauparser_wasm_licenses(tauparser_wasm_licenses
			"${CMAKE_BINARY_DIR}/licenses"
			"${CMAKE_CURRENT_SOURCE_DIR}/js/tau-wasm-terminal/node_modules")
	endif()
else()
	add_subdirectory("src")
endif()

if((TAU_PARSER_BUILD_TGF OR TAU_PARSER_BUILD_CONNECT)
		AND NOT TAU_PARSER_BUILD_EMSCRIPTEN)
	add_subdirectory(src/tgf)
endif()

if(TAU_RUN_GRAMMAR_TESTS AND TARGET tgf)
	enable_testing()
	include(tests/grammar_tests.cmake)
endif()

if(TAU_PARSER_SPECIALIZE)
	if(NOT TAU_PARSER_BUILD_TGF)
		message(FATAL_ERROR
			"TAU_PARSER_SPECIALIZE requires TAU_PARSER_BUILD_TGF=ON")
	endif()
	include("specialize")
	add_tgf_specialization_for("${TAU_PARSER_SPECIALIZE}")
endif()

if(TAU_PARSER_BUILD_EXAMPLES)
	add_subdirectory(examples)
endif()

if(TAU_PARSER_BUILD_TESTS)
	enable_testing()
	if(TAU_PARSER_BUILD_EMSCRIPTEN AND EMSCRIPTEN)
		# WASM-only tests (Node.js)
		include("${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists_emcc.txt")
	endif()
	add_subdirectory(tests)
	if(TAU_PARSER_BUILD_EXAMPLES AND NOT TAU_PARSER_BUILD_EMSCRIPTEN)
		include(tests/examples/examples_tests.cmake)
	endif()
endif()

if(TAU_PARSER_BUILD_TESTS OR (TAU_RUN_GRAMMAR_TESTS AND TARGET tgf))
	include(ctest-test-defaults)
	tau_set_test_defaults()
endif()

# Documentation
if(TAU_PARSER_INSTALL)
	message(STATUS "Installing license and static docs to ${TAU_PARSER_DOC_DESTINATION}")
	install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.md" "${CMAKE_CURRENT_SOURCE_DIR}/NOTICE.txt" "${CMAKE_CURRENT_SOURCE_DIR}/README.md" "${CMAKE_CURRENT_SOURCE_DIR}/mainpage.md"
		DESTINATION "${TAU_PARSER_DOC_DESTINATION}"
		COMPONENT "Documentation")
	install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/docs"
		DESTINATION "${TAU_PARSER_DOC_DESTINATION}"
		COMPONENT "Documentation")
endif()

# Documentation
if(TAU_PARSER_BUILD_DOC)
	find_package(Doxygen OPTIONAL_COMPONENTS dot)
	if(DOXYGEN_FOUND)
		message("Doxygen build started")
		# The Doxyfile fails on a warning, as in the Pages workflow with
		# Doxygen 1.18 and dot. An older Doxygen or no dot gives warnings that
		# the pages do not have, so the copy then only shows them.
		if(TARGET Doxygen::dot)
			set(_tau_doxygen_dot YES)
		else()
			set(_tau_doxygen_dot NO)
		endif()
		if(DOXYGEN_VERSION VERSION_GREATER_EQUAL 1.18 AND _tau_doxygen_dot)
			set(_tau_doxygen_warn FAIL_ON_WARNINGS)
		else()
			set(_tau_doxygen_warn NO)
		endif()
		# The Doxyfile paths are relative to the source root, as for the Pages
		# workflow. A configure copy sends the pages to the build folder.
		file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile" _tau_doxyfile)
		file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile"
			"${_tau_doxyfile}\nOUTPUT_DIRECTORY = ${CMAKE_CURRENT_BINARY_DIR}/_site\n"
			"WARN_AS_ERROR = ${_tau_doxygen_warn}\n"
			"HAVE_DOT = ${_tau_doxygen_dot}\n")
		set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS Doxyfile)
		# note the option ALL which allows to build the docs together with the application
		add_custom_target(documentation ALL
			COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile
			WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
			COMMENT "Generating API documentation with Doxygen"
			VERBATIM
		)
		if(TAU_PARSER_INSTALL)
			message(STATUS "Installing generated docs to ${TAU_PARSER_DOC_DESTINATION}/api")
			install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/_site/
				DESTINATION ${TAU_PARSER_DOC_DESTINATION}/api
				COMPONENT "Documentation"
				OPTIONAL)
		endif()
	else()
		message(WARNING "Doxygen is not found, so the documentation is not built")
	endif()
endif()

# cpack configuration for building release packages
include(tauparser-packages)
