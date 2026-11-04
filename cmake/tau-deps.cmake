# cmake/tau-deps.cmake
# Resolve store producer commands and parser SDK prefixes for parser builds
# and external consumers.

include_guard(GLOBAL)

include(CMakeParseArguments)
# tau-store.cmake also stops a CMake before 3.22.1, which this file needs.
include("${CMAKE_CURRENT_LIST_DIR}/tau-store.cmake")

# The producer commands need both resolved values, so a consumer
# includes this module alone. tau-resolve.cmake has an include guard.
if(NOT DEFINED TAU_SHARED_PREFIX_RESOLVED OR NOT DEFINED TAU_BUILD_JOBS_RESOLVED)
	include("${CMAKE_CURRENT_LIST_DIR}/tau-resolve.cmake")
endif()

# Resolve the producer script target from TAU_DEPS_TARGET or this configure.
function(tau_deps_target out)
	if(DEFINED TAU_DEPS_TARGET AND NOT TAU_DEPS_TARGET STREQUAL "")
		set(${out} "${TAU_DEPS_TARGET}" PARENT_SCOPE)
		return()
	endif()
	set(_t "")
	if((DEFINED TAU_PARSER_BUILD_EMSCRIPTEN AND TAU_PARSER_BUILD_EMSCRIPTEN)
			OR EMSCRIPTEN)
		set(_t "wasm32-emscripten")
	elseif(APPLE)
		if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
			set(_t "darwin-arm64")
		else()
			set(_t "darwin-x86_64")
		endif()
	elseif(CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_NAME STREQUAL "Windows")
		set(_t "windows-x86_64-mingw")
	elseif(WIN32 AND MSVC)
		string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _proc)
		if(_proc MATCHES "^(arm64|aarch64)$")
			set(_t "windows-arm64-msvc")
		else()
			set(_t "windows-x86_64-msvc")
		endif()
	elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
			set(_t "linux-arm64")
		else()
			set(_t "linux-x86_64")
		endif()
	endif()
	set(${out} "${_t}" PARENT_SCOPE)
endfunction()

# A gcc configure on Linux takes clang-built packages: both share libstdc++,
# and parser-sdk carries fat LTO objects gcc can link. tau-lang has the same
# rule, so both configures share one store package.
function(tau_deps_gcc_takes_clang_packages out)
	tau_deps_target(_target)
	if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND _target MATCHES "^linux-")
		set(${out} TRUE PARENT_SCOPE)
	else()
		set(${out} FALSE PARENT_SCOPE)
	endif()
endfunction()

# Every producer gets compiler and flags through -D, not the environment.
# Every build type passes release flags, so devel/debug share release packages.
# An optional target overrides the default from tau_deps_target.
function(_tau_deps_toolchain_args out)
	tau_deps_target(_target)
	if(ARGC GREATER 1)
		set(_target "${ARGV1}")
	endif()
	# Stripped, so an empty flag join gives the same store id. With clang
	# packages these flags go to clang, so they must be valid for both.
	string(STRIP "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_RELEASE}" _cflags)
	string(STRIP "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_RELEASE}" _cxxflags)
	set(_cc "${CMAKE_C_COMPILER}")
	set(_cxx "${CMAKE_CXX_COMPILER}")
	tau_deps_gcc_takes_clang_packages(_clang_packages)
	if(_clang_packages)
		find_program(_clang clang NO_CACHE)
		find_program(_clangxx clang++ NO_CACHE)
		if(NOT _clang OR NOT _clangxx)
			message(FATAL_ERROR "a gcc configure on Linux builds its packages "
				"with clang and clang++")
		endif()
		set(_cc "${_clang}")
		set(_cxx "${_clangxx}")
	endif()
	set(_args
		"-DTAU_DEP_CC=${_cc}"
		"-DTAU_DEP_CXX=${_cxx}"
		"-DTAU_DEP_CFLAGS=${_cflags}"
		"-DTAU_DEP_CXXFLAGS=${_cxxflags}"
		"-DTAU_DEP_TARGET=${_target}")
	# Cross toolchains are passed as a file path; native/macOS/MSVC use the
	# compiler pair selected by configure and pass no toolchain file.
	if(CMAKE_TOOLCHAIN_FILE)
		list(APPEND _args "-DTAU_DEP_TOOLCHAIN=${CMAKE_TOOLCHAIN_FILE}")
	endif()
	set(${out} "${_args}" PARENT_SCOPE)
endfunction()

# Cross targets build host tgf natively because target binaries cannot run on
# this build machine; native arm64 builds are not cross.
function(_tau_deps_target_is_cross_toolchain out)
	tau_deps_target(_target)
	if(CMAKE_CROSSCOMPILING
			OR _target STREQUAL "windows-x86_64-mingw"
			OR _target STREQUAL "wasm32-emscripten")
		set(${out} TRUE PARENT_SCOPE)
	else()
		set(${out} FALSE PARENT_SCOPE)
	endif()
endfunction()

# Host tgf runs on the build machine, so use native compilers and release
# flags; target-only flags may be invalid there.
function(_tau_deps_host_toolchain_args out)
	string(STRIP "${CMAKE_C_FLAGS_RELEASE}" _cflags)
	string(STRIP "${CMAKE_CXX_FLAGS_RELEASE}" _cxxflags)
	set(_args
		"-DTAU_DEP_CC=${TAU_HOST_C_COMPILER}"
		"-DTAU_DEP_CXX=${TAU_HOST_CXX_COMPILER}"
		"-DTAU_DEP_CFLAGS=${_cflags}"
		"-DTAU_DEP_CXXFLAGS=${_cxxflags}")
	set(${out} "${_args}" PARENT_SCOPE)
endfunction()

# Host target mapping follows the same platform rule as dep_host_target.
function(_tau_deps_host_target out)
	set(_t "")
	if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
		set(_arch "arm64")
	elseif(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
		set(_arch "x86_64")
	else()
		set(_arch "")
	endif()
	if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND _arch)
		set(_t "linux-${_arch}")
	elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin" AND _arch)
		set(_t "darwin-${_arch}")
	elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows"
			AND _arch STREQUAL "x86_64")
		set(_t "windows-x86_64-mingw")
	endif()
	set(${out} "${_t}" PARENT_SCOPE)
endfunction()

# Resolve scripts/dep/<target>/<dep>.sh under <root>; on a miss, list the
# targets that do provide a producer for the requested dependency.
function(tau_deps_producer_script out root dep)
	tau_deps_target(_target)
	if(ARGC GREATER 3)
		set(_target "${ARGV3}")
	endif()
	set(_script "${root}/scripts/dep/${_target}/${dep}.sh")
	if(_target STREQUAL "" OR NOT EXISTS "${_script}")
		file(GLOB _scripts "${root}/scripts/dep/*/${dep}.sh")
		set(_targets "")
		foreach(_s IN LISTS _scripts)
			get_filename_component(_d "${_s}" DIRECTORY)
			get_filename_component(_d "${_d}" NAME)
			if(NOT _d STREQUAL "common")
				list(APPEND _targets "${_d}")
			endif()
		endforeach()
		list(SORT _targets)
		string(REPLACE ";" " " _targets "${_targets}")
		if(_targets STREQUAL "")
			set(_targets "none")
		endif()
		message(FATAL_ERROR "dep-${dep}: no producer for target '${_target}'. "
			"Targets with a producer: ${_targets}.")
	endif()
	set(${out} "${_script}" PARENT_SCOPE)
endfunction()

# TAU_BASH, else the bash of parser-bash.cmake. A plain bash on Windows can be
# the WSL launcher, which cannot see Windows paths.
function(_tau_deps_require_bash)
	if(DEFINED TAU_BASH AND NOT TAU_BASH STREQUAL "")
		return()
	endif()
	get_property(_tau_deps_bash GLOBAL PROPERTY TAU_DEPS_BASH)
	if(_tau_deps_bash)
		set(TAU_BASH "${_tau_deps_bash}" PARENT_SCOPE)
		return()
	endif()
	include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/parser-bash.cmake")
	if(NOT TAU_PARSER_BASH)
		message(FATAL_ERROR "running a dependency producer needs bash. On "
			"Windows, install Git for Windows or set TAU_BASH.")
	endif()
	set_property(GLOBAL PROPERTY TAU_DEPS_BASH "${TAU_PARSER_BASH}")
	set(TAU_BASH "${TAU_PARSER_BASH}" PARENT_SCOPE)
endfunction()

function(tau_deps_producer_command out script)
	_tau_deps_require_bash()
	_tau_deps_toolchain_args(_toolchain ${ARGN})
	# Git Bash rewrites /D-style flag arguments and exported CFLAGS/CXXFLAGS.
	# Exclude those rewrites and pass TAU_BUILD_JOBS as -D so env cannot shadow.
	set(${out}
		"${CMAKE_COMMAND}" -E env
			--unset=CPPFLAGS --unset=CFLAGS --unset=CXXFLAGS --unset=LDFLAGS
			"MSYS2_ARG_CONV_EXCL=-DTAU_DEP_CFLAGS=\;-DTAU_DEP_CXXFLAGS=\;-DCMAKE_C_FLAGS=\;-DCMAKE_CXX_FLAGS="
			"MSYS2_ENV_CONV_EXCL=CXXFLAGS\;CFLAGS"
			"TAU_SHARED_PREFIX=${TAU_SHARED_PREFIX_RESOLVED}"
			"TAU_BUILD_JOBS=${TAU_BUILD_JOBS_RESOLVED}"
			"${TAU_BASH}" "${script}" ${_toolchain}
				"-DTAU_BUILD_JOBS=${TAU_BUILD_JOBS_RESOLVED}"
		PARENT_SCOPE)
endfunction()

function(tau_deps_host_producer_command out script)
	_tau_deps_require_bash()
	_tau_deps_host_toolchain_args(_toolchain)
	# Git Bash rewrites /D-style flag arguments and exported CFLAGS/CXXFLAGS.
	# Exclude rewrites here too, because host producers also call nested cmake.
	set(${out}
		"${CMAKE_COMMAND}" -E env
			--unset=CPPFLAGS --unset=CFLAGS --unset=CXXFLAGS --unset=LDFLAGS
			"MSYS2_ARG_CONV_EXCL=-DTAU_DEP_CFLAGS=\;-DTAU_DEP_CXXFLAGS=\;-DCMAKE_C_FLAGS=\;-DCMAKE_CXX_FLAGS="
			"MSYS2_ENV_CONV_EXCL=CXXFLAGS\;CFLAGS"
			"TAU_SHARED_PREFIX=${TAU_SHARED_PREFIX_RESOLVED}"
			"TAU_BUILD_JOBS=${TAU_BUILD_JOBS_RESOLVED}"
			"${TAU_BASH}" "${script}" ${_toolchain}
				"-DTAU_BUILD_JOBS=${TAU_BUILD_JOBS_RESOLVED}"
		PARENT_SCOPE)
endfunction()

function(_tau_deps_run_producer dep producer_cmd out_var)
	# Stream producer output live; each producer also keeps an entry log copy.
	execute_process(
		COMMAND ${producer_cmd} ${ARGN}
		RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out
		ERROR_VARIABLE _err
		ECHO_ERROR_VARIABLE)
	if(NOT _rc EQUAL 0)
		message(FATAL_ERROR "cannot resolve the ${dep} package; see the output "
			"and the entry log above.\n${_out}")
	endif()
	if(NOT _out MATCHES "package prefix: (.*)")
		message(FATAL_ERROR "no prefix in the ${dep} producer output:\n${_out}")
	endif()
	set(_prefix "${CMAKE_MATCH_1}")
	string(STRIP "${_prefix}" _prefix)
	if(NOT IS_DIRECTORY "${_prefix}")
		message(FATAL_ERROR "the ${dep} prefix is not a directory: "
			"'${_prefix}'")
	endif()
	get_filename_component(_entry "${_prefix}" DIRECTORY)
	tau_store_use("${_entry}")
	set(${out_var} "${_prefix}" PARENT_SCOPE)
endfunction()

function(tau_deps_ensure_prefix dep script out_prefix)
	tau_deps_producer_command(_cmd "${script}")
	_tau_deps_run_producer("${dep}" "${_cmd}" _prefix ${ARGN})
	set(${out_prefix} "${_prefix}" PARENT_SCOPE)
endfunction()

function(tau_deps_ensure_host_prefix dep script out_prefix)
	tau_deps_host_producer_command(_cmd "${script}")
	_tau_deps_run_producer("${dep}" "${_cmd}" _prefix ${ARGN})
	set(${out_prefix} "${_prefix}" PARENT_SCOPE)
endfunction()

# Sets <out_id> to the store id that <script> gives for this configure. The
# mode id computes it with no lookup, no build, no network and no store write.
function(tau_deps_store_id dep script out_id)
	tau_deps_producer_command(_cmd "${script}")
	execute_process(
		COMMAND ${_cmd} ${ARGN} -DTAU_DEP_MODE=id
		RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out
		ERROR_VARIABLE _err)
	if(NOT _rc EQUAL 0 OR NOT _out MATCHES "package prefix: ([^\n]*)")
		message(FATAL_ERROR "cannot compute the store id of the ${dep} "
			"package:\n${_err}${_out}")
	endif()
	string(STRIP "${CMAKE_MATCH_1}" _prefix)
	get_filename_component(_entry "${_prefix}" DIRECTORY)
	get_filename_component(_id "${_entry}" NAME)
	set(${out_id} "${_id}" PARENT_SCOPE)
endfunction()

# find_package takes a cached <pkg>_DIR first, and a kept cache names an
# older package.
function(tau_deps_drop_stale_dirs prefix regex)
	get_cmake_property(_vars CACHE_VARIABLES)
	foreach(_var IN LISTS _vars)
		if(NOT _var MATCHES "${regex}")
			continue()
		endif()
		cmake_path(IS_PREFIX prefix "$CACHE{${_var}}" NORMALIZE _inside)
		if(NOT _inside)
			unset(${_var} CACHE)
		endif()
	endforeach()
endfunction()

# The given compilers win, then TAU_HOST_*_COMPILER, then clang from PATH.
function(_tau_deps_host_compilers out_c out_cxx given_c given_cxx)
	set(_host_c "${given_c}")
	set(_host_cxx "${given_cxx}")
	if(_host_c STREQUAL "")
		set(_host_c "${TAU_HOST_C_COMPILER}")
	endif()
	if(_host_cxx STREQUAL "")
		set(_host_cxx "${TAU_HOST_CXX_COMPILER}")
	endif()
	if(_host_c STREQUAL "")
		find_program(_tau_deps_host_clang clang NO_CACHE)
		set(_host_c "${_tau_deps_host_clang}")
	endif()
	if(_host_cxx STREQUAL "")
		find_program(_tau_deps_host_clangxx clang++ NO_CACHE)
		set(_host_cxx "${_tau_deps_host_clangxx}")
	endif()
	# a miss of find_program gives <var>-NOTFOUND, which is false
	if(NOT _host_c OR NOT _host_cxx)
		message(FATAL_ERROR "the native host tgf needs clang and clang++")
	endif()
	set(${out_c} "${_host_c}" PARENT_SCOPE)
	set(${out_cxx} "${_host_cxx}" PARENT_SCOPE)
endfunction()

# Resolve parser-sdk with the same package-id order as its producer.
function(tau_deps_resolve_parser_sdk out_prefix)
	set(_options "")
	set(_one_value
		PARSER_DIR
		UNICODE_VERSION
		LTO
		LTO_FAT
		HOST_C_COMPILER
		HOST_CXX_COMPILER
		OUT_UNORDERED_DENSE_PREFIX
		OUT_FTXUI_PREFIX)
	cmake_parse_arguments(TAU_DEP_SDK "${_options}" "${_one_value}" "" ${ARGN})
	if(TAU_DEP_SDK_UNPARSED_ARGUMENTS)
		message(FATAL_ERROR "tau_deps_resolve_parser_sdk: unexpected arguments: "
			"${TAU_DEP_SDK_UNPARSED_ARGUMENTS}")
	endif()
	if(TAU_DEP_SDK_PARSER_DIR)
		set(_root "${TAU_DEP_SDK_PARSER_DIR}")
	else()
		get_filename_component(_root
			"${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
	endif()
	set(_unicode "17.0.0")
	if(TAU_DEP_SDK_UNICODE_VERSION)
		set(_unicode "${TAU_DEP_SDK_UNICODE_VERSION}")
	endif()
	set(_lto "OFF")
	if(DEFINED TAU_DEP_SDK_LTO)
		set(_lto "${TAU_DEP_SDK_LTO}")
	endif()
	set(_lto_fat "ON")
	if(DEFINED TAU_DEP_SDK_LTO_FAT)
		set(_lto_fat "${TAU_DEP_SDK_LTO_FAT}")
	endif()
	tau_deps_producer_script(_parser "${_root}" parser-sdk)
	tau_deps_producer_script(_unordered_dense "${_root}" unordered-dense)
	tau_deps_producer_script(_ftxui "${_root}" ftxui)
	tau_deps_ensure_prefix(unordered_dense "${_unordered_dense}" _unordered)
	tau_deps_ensure_prefix(ftxui "${_ftxui}" _ftxui)
	_tau_deps_target_is_cross_toolchain(_cross)
	if(_cross)
		_tau_deps_host_compilers(_host_c _host_cxx
			"${TAU_DEP_SDK_HOST_C_COMPILER}" "${TAU_DEP_SDK_HOST_CXX_COMPILER}")
	endif()
	set(_parser_args
		"-DTAU_PARSER_PACKAGE=sdk"
		"-DTAU_PARSER_UNICODE_VERSION=${_unicode}"
		"-DTAU_PARSER_LTO=${_lto}"
		"-DTAU_PARSER_LTO_FAT=${_lto_fat}")
	if(_cross)
		list(APPEND _parser_args
			"-DTAU_PARSER_HOST_C_COMPILER=${_host_c}"
			"-DTAU_PARSER_HOST_CXX_COMPILER=${_host_cxx}")
	endif()
	tau_deps_ensure_prefix(parser-sdk "${_parser}" _sdk ${_parser_args})
	list(APPEND CMAKE_PREFIX_PATH "${_ftxui}" "${_sdk}")
	set(CMAKE_PREFIX_PATH "${CMAKE_PREFIX_PATH}" PARENT_SCOPE)
	set(${out_prefix} "${_sdk}" PARENT_SCOPE)
	if(TAU_DEP_SDK_OUT_UNORDERED_DENSE_PREFIX)
		set(${TAU_DEP_SDK_OUT_UNORDERED_DENSE_PREFIX}
			"${_unordered}" PARENT_SCOPE)
	endif()
	if(TAU_DEP_SDK_OUT_FTXUI_PREFIX)
		set(${TAU_DEP_SDK_OUT_FTXUI_PREFIX} "${_ftxui}" PARENT_SCOPE)
	endif()
endfunction()

# A cross build generates parsers at build time and cannot run its own tgf,
# so it takes the tgf package of the host. A native build runs the tgf
# package of its own target.
function(tau_deps_resolve_host_tgf out_executable)
	set(_one_value
		PARSER_DIR
		UNICODE_VERSION
		HOST_C_COMPILER
		HOST_CXX_COMPILER)
	cmake_parse_arguments(TAU_DEP_TGF "" "${_one_value}" "" ${ARGN})
	if(TAU_DEP_TGF_UNPARSED_ARGUMENTS)
		message(FATAL_ERROR "tau_deps_resolve_host_tgf: unexpected arguments: "
			"${TAU_DEP_TGF_UNPARSED_ARGUMENTS}")
	endif()
	if(TAU_DEP_TGF_PARSER_DIR)
		set(_root "${TAU_DEP_TGF_PARSER_DIR}")
	else()
		get_filename_component(_root
			"${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
	endif()
	set(_unicode "17.0.0")
	if(TAU_DEP_TGF_UNICODE_VERSION)
		set(_unicode "${TAU_DEP_TGF_UNICODE_VERSION}")
	endif()
	set(_tgf_args
		"-DTAU_PARSER_PACKAGE=tgf"
		"-DTAU_PARSER_UNICODE_VERSION=${_unicode}"
		"-DTAU_PARSER_LTO=OFF")
	_tau_deps_target_is_cross_toolchain(_cross)
	if(_cross)
		_tau_deps_host_target(_host)
		if(_host STREQUAL "")
			message(FATAL_ERROR "tau_deps_resolve_host_tgf: no store target "
				"for the host ${CMAKE_HOST_SYSTEM_NAME} "
				"${CMAKE_HOST_SYSTEM_PROCESSOR}")
		endif()
		_tau_deps_host_compilers(TAU_HOST_C_COMPILER TAU_HOST_CXX_COMPILER
			"${TAU_DEP_TGF_HOST_C_COMPILER}" "${TAU_DEP_TGF_HOST_CXX_COMPILER}")
		tau_deps_producer_script(_script "${_root}" parser-sdk "${_host}")
		tau_deps_ensure_host_prefix(tgf "${_script}" _prefix ${_tgf_args})
	else()
		tau_deps_producer_script(_script "${_root}" parser-sdk)
		tau_deps_ensure_prefix(tgf "${_script}" _prefix ${_tgf_args})
	endif()
	set(_tgf "${_prefix}/bin/tgf")
	if(CMAKE_HOST_WIN32)
		set(_tgf "${_tgf}.exe")
	endif()
	if(NOT EXISTS "${_tgf}")
		message(FATAL_ERROR "tau_deps_resolve_host_tgf: the tgf package "
			"'${_prefix}' has no '${_tgf}'")
	endif()
	set(${out_executable} "${_tgf}" PARENT_SCOPE)
endfunction()
