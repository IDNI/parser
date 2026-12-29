# Resolve parser-sdk with the real producer. A fake cmake replaces its build,
# and fake packages replace its dependencies, so no package compiles.

cmake_minimum_required(VERSION 3.22)

set(_required SOURCE WORK GENERATOR CXX)
foreach(_v IN LISTS _required)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "tau-deps parser-sdk: -D${_v}= is required")
	endif()
endforeach()
if(NOT JOBS)
	set(JOBS 1)
endif()

set(_stub "${WORK}/stub-root")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${_stub}")
file(COPY "${SOURCE}/scripts" "${SOURCE}/cmake" "${SOURCE}/LICENSE.md"
	"${SOURCE}/NOTICE.txt" DESTINATION "${_stub}")
file(GLOB _dep_dirs LIST_DIRECTORIES true "${_stub}/scripts/dep/*")
foreach(_dir IN LISTS _dep_dirs)
	foreach(_dep IN ITEMS ftxui unordered-dense boost-headers boringssl argon2)
		if(EXISTS "${_dir}/${_dep}.sh")
			configure_file("${SOURCE}/tests/fake-dep-producer.sh"
				"${_dir}/${_dep}.sh" COPYONLY)
		endif()
	endforeach()
endforeach()
foreach(_dep IN ITEMS ftxui unordered-dense boost-headers boringssl argon2)
	file(WRITE
		"${_stub}/fake-packages/${_dep}/fake-${_dep}/prefix/include/${_dep}.h"
		"fake\n")
endforeach()

function(run what)
	execute_process(COMMAND ${ARGN}
		RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out
		ERROR_VARIABLE _out)
	if(NOT _rc EQUAL 0)
		message(FATAL_ERROR "tau-deps parser-sdk: ${what} failed (${_rc}):\n"
			"${_out}")
	endif()
endfunction()

set(_compilers "-DCMAKE_CXX_COMPILER=${CXX}")
if(CC)
	list(APPEND _compilers "-DCMAKE_C_COMPILER=${CC}")
endif()

# The stub root has no .git, so the producer takes the commit from
# TAU_PARSER_COMMIT, as in a Docker build.
file(WRITE "${WORK}/probe/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
# The producer target of MSVC needs an enabled compiler. C is enabled too, so
# that the parser configure can load the facts of both compilers.
project(tau_deps_parser_sdk_probe C CXX)
include("${PARSER_SOURCE}/cmake/tau-deps.cmake")
unset(ENV{TAU_STORE_REMOTE})
set(ENV{TAU_PARSER_COMMIT} 0123456789abcdef0123456789abcdef01234567)
set(ENV{CMAKE} "${PARSER_SOURCE}/tests/fake-cmake.sh")
set(ENV{TAU_FAKE_CMAKE_REAL} "${CMAKE_COMMAND}")
# The CI test jobs set a ccache base folder for the outer build.
set(ENV{CCACHE_BASEDIR} "${OUT}/outer-base")
foreach(_lang IN ITEMS C CXX)
	file(WRITE "${OUT}/main-${_lang}-flags"
		"${CMAKE_${_lang}_FLAGS} ${CMAKE_${_lang}_FLAGS_RELEASE}")
endforeach()
if(PROBE_LEAK)
	set(ENV{TAU_FAKE_CMAKE_LOG} "${OUT}/leak.args")
	set(ENV{TAU_FAKE_CMAKE_LEAK_SOURCE} 1)
	tau_deps_producer_script(_script "${PARSER_STUB_ROOT}" parser-sdk)
	tau_deps_ensure_prefix(tgf "${_script}" _tgf -DTAU_PARSER_PACKAGE=tgf)
	return()
endif()
function(probe name lto lto_fat)
	set(ENV{TAU_FAKE_CMAKE_LOG} "${OUT}/${name}.args")
	tau_deps_resolve_parser_sdk(_sdk
		PARSER_DIR "${PARSER_STUB_ROOT}"
		UNICODE_VERSION 16.0.0
		LTO ${lto}
		LTO_FAT ${lto_fat})
	get_filename_component(_entry "${_sdk}" DIRECTORY)
	file(READ "${_entry}/manifest.json" _manifest)
	file(WRITE "${OUT}/${name}" "${_manifest}")
	file(WRITE "${OUT}/${name}.entry" "${_entry}")
endfunction()
probe(unicode16 OFF ON)
probe(lto_thin ON OFF)
set(ENV{TAU_FAKE_CMAKE_LOG} "${OUT}/tgf.args")
tau_deps_producer_script(_script "${PARSER_STUB_ROOT}" parser-sdk)
tau_deps_ensure_prefix(tgf "${_script}" _tgf -DTAU_PARSER_PACKAGE=tgf)
get_filename_component(_entry "${_tgf}" DIRECTORY)
file(WRITE "${OUT}/tgf.entry" "${_entry}")
]=])

# One configure runs both resolves, so the compiler detection runs once.
set(_probe_build "${WORK}/probe-build")
file(MAKE_DIRECTORY "${WORK}/resolve")
run("the resolve probe"
	"${CMAKE_COMMAND}" -S "${WORK}/probe" -B "${_probe_build}"
	-G "${GENERATOR}" ${_compilers}
	"-DTAU_SHARED_PREFIX=${WORK}/tau store"
	"-DTAU_BUILD_JOBS=${JOBS}"
	"-DPARSER_SOURCE=${SOURCE}"
	"-DPARSER_STUB_ROOT=${_stub}"
	"-DOUT=${WORK}/resolve")

# resolve(<name>): sets <name>_manifest and <name>_args, the manifest of the
# package and the configure arguments of the producer.
function(resolve name)
	set(_out "${WORK}/resolve/${name}")
	file(READ "${_out}" _manifest)
	file(STRINGS "${_out}.args" _args)
	set(${name}_manifest "${_manifest}" PARENT_SCOPE)
	set(${name}_args "${_args}" PARENT_SCOPE)
endfunction()

function(expect what got want)
	if(NOT got STREQUAL want)
		message(FATAL_ERROR
			"tau-deps parser-sdk: ${what} is '${got}', expected '${want}'")
	endif()
endfunction()

function(expect_arg args name want)
	set(_got "")
	foreach(_arg IN LISTS ${args})
		if(_arg MATCHES "^-D${name}=(.*)$")
			set(_got "${CMAKE_MATCH_1}")
		endif()
	endforeach()
	expect("the producer configure value ${name}" "${_got}" "${want}")
endfunction()

# C1: the resolve gives Unicode 16.0.0 to the producer.
resolve(unicode16)
expect_arg(unicode16_args TAU_PARSER_UNICODE_VERSION 16.0.0)
string(JSON _value GET "${unicode16_manifest}" fields unicode_version)
expect("the manifest field unicode_version" "${_value}" 16.0.0)
string(JSON _value GET "${unicode16_manifest}" fields lto_fat)
expect("the manifest field lto_fat with LTO OFF" "${_value}" OFF)

# C4: the identity and the configure give the standard of the compile feature.
file(STRINGS "${SOURCE}/cmake/target_setup.cmake" _feature
	REGEX "target_compile_features\\(.*cxx_std_[0-9]+")
if(NOT _feature MATCHES "^[^;]*cxx_std_([0-9]+)[^;]*$")
	message(FATAL_ERROR "tau-deps parser-sdk: target_setup.cmake has no "
		"single cxx_std_<n> compile feature")
endif()
set(_std "${CMAKE_MATCH_1}")
string(JSON _value GET "${unicode16_manifest}" fields cxx_standard)
expect("the manifest field cxx_standard" "${_value}" "${_std}")
expect_arg(unicode16_args CMAKE_CXX_STANDARD "${_std}")

# C3: LTO ON with LTO_FAT OFF gives thin LTO.
resolve(lto_thin)
string(JSON _value GET "${lto_thin_manifest}" fields lto_fat)
expect("the manifest field lto_fat with LTO_FAT OFF" "${_value}" OFF)
expect_arg(lto_thin_args CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
if(lto_thin_args MATCHES "-ffat-lto-objects")
	message(FATAL_ERROR "tau-deps parser-sdk: the producer configure got "
		"-ffat-lto-objects, expected no fat LTO flag")
endif()

# C4: the tgf producer compiles with its staging folder as the ccache base
# folder. The SDK producer gets no base folder, because it changes the package.
# The base folder of the outer build reaches none of them.
file(READ "${WORK}/resolve/tgf.entry" _entry)
file(STRINGS "${WORK}/resolve/tgf.args.ccache" _bases)
expect("the ccache base folders of the tgf configure and build"
	"${_bases}"
	"configure ${_entry}.staging-claimed;build ${_entry}.staging-claimed")
file(STRINGS "${WORK}/resolve/unicode16.args.ccache" _bases)
expect("the ccache base folders of the SDK configure and build"
	"${_bases}" "configure ;build ")

# C7: the tgf producer refuses a package that holds the parser source folder.
# The leak probe uses its own store, so its producer runs.
execute_process(
	COMMAND "${CMAKE_COMMAND}" -S "${WORK}/probe" -B "${WORK}/leak-build"
	-G "${GENERATOR}" ${_compilers}
	"-DTAU_SHARED_PREFIX=${WORK}/tau leak"
	"-DTAU_BUILD_JOBS=${JOBS}"
	"-DPARSER_SOURCE=${SOURCE}"
	"-DPARSER_STUB_ROOT=${_stub}"
	"-DOUT=${WORK}/resolve"
	-DPROBE_LEAK=ON
	RESULT_VARIABLE _rc
	OUTPUT_VARIABLE _out
	ERROR_VARIABLE _out)
if(_rc EQUAL 0 OR NOT _out MATCHES
		"the tgf package holds the parser source folder")
	message(FATAL_ERROR "tau-deps parser-sdk: the tgf producer took a package "
		"with the parser source folder (${_rc}):\n${_out}")
endif()

# C6: the store path has a space, and each path map of the producer stays one
# argument. cl and clang-cl get no path map.
set(_flags "")
foreach(_arg IN LISTS unicode16_args)
	if(_arg MATCHES "^-DCMAKE_CXX_FLAGS=(.*)$")
		set(_flags "${CMAKE_MATCH_1}")
	endif()
endforeach()
separate_arguments(_flags NATIVE_COMMAND "${_flags}")
foreach(_flag IN LISTS _flags)
	if(NOT _flag MATCHES "^[-/]"
			OR (_flag MATCHES "^-ffile-prefix-map="
			AND NOT _flag MATCHES "=(parser-build|parser-src|staging)$"))
		message(FATAL_ERROR "tau-deps parser-sdk: the producer flag "
			"'${_flag}' is a part of a path map; all flags: '${_flags}'")
	endif()
endforeach()

# C5: the producer compiles with the release flags of the outer build, each
# one time, so that its objects can be the objects of the outer build. A
# missing release value means the CMake default, which equals the outer one.
foreach(_lang IN ITEMS C CXX)
	file(READ "${WORK}/resolve/main-${_lang}-flags" _main)
	separate_arguments(_main NATIVE_COMMAND "${_main}")
	set(_flags "")
	set(_release "")
	set(_release_given FALSE)
	foreach(_arg IN LISTS unicode16_args)
		if(_arg MATCHES "^-DCMAKE_${_lang}_FLAGS=(.*)$")
			set(_flags "${CMAKE_MATCH_1}")
		elseif(_arg MATCHES "^-DCMAKE_${_lang}_FLAGS_RELEASE=(.*)$")
			set(_release "${CMAKE_MATCH_1}")
			set(_release_given TRUE)
		endif()
	endforeach()
	if(NOT _release_given)
		file(STRINGS "${_probe_build}/CMakeCache.txt" _release
			REGEX "^CMAKE_${_lang}_FLAGS_RELEASE:")
		string(REGEX REPLACE "^[^=]*=" "" _release "${_release}")
	endif()
	separate_arguments(_producer NATIVE_COMMAND "${_flags} ${_release}")
	list(FILTER _producer EXCLUDE REGEX "^-ffile-prefix-map=")
	expect("the ${_lang} flags in effect of the producer" "${_producer}"
		"${_main}")
endforeach()

# C2: the parser configure with the Unicode version of the producer exports
# the macro to a consumer of the SDK. It builds no target.
set(_unicode "")
foreach(_arg IN LISTS unicode16_args)
	if(_arg MATCHES "^-DTAU_PARSER_UNICODE_VERSION=(.*)$")
		set(_unicode "${CMAKE_MATCH_1}")
	endif()
endforeach()
# The outer build gives the unordered_dense package or source, so a fetch is a
# fault.
set(_sdk_args -DFETCHCONTENT_FULLY_DISCONNECTED=ON)
foreach(_lang IN ITEMS C CXX)
	if(${_lang}_COMPILER_LAUNCHER)
		list(APPEND _sdk_args
			"-DCMAKE_${_lang}_COMPILER_LAUNCHER=${${_lang}_COMPILER_LAUNCHER}")
	endif()
endforeach()
# The package of the test build or its source keeps the network out.
if(UNORDERED_DENSE_DIR AND EXISTS "${UNORDERED_DENSE_DIR}")
	list(APPEND _sdk_args "-Dunordered_dense_DIR=${UNORDERED_DENSE_DIR}")
elseif(UNORDERED_DENSE_SOURCE AND EXISTS "${UNORDERED_DENSE_SOURCE}")
	list(APPEND _sdk_args
		"-DFETCHCONTENT_SOURCE_DIR_UNORDERED_DENSE=${UNORDERED_DENSE_SOURCE}")
endif()
set(_build "${WORK}/parser-build")
# The probe used the same compilers and generator, so the parser configure
# loads its compiler facts and skips the detection. A new cache drops the
# facts unless CMAKE_PLATFORM_INFO_INITIALIZED is set.
set(_facts "${_probe_build}/CMakeFiles/${CMAKE_VERSION}")
if(IS_DIRECTORY "${_facts}")
	file(COPY "${_facts}" DESTINATION "${_build}/CMakeFiles")
	list(APPEND _sdk_args "-DCMAKE_PLATFORM_INFO_INITIALIZED:INTERNAL=1")
endif()
run("the parser configure" "${CMAKE_COMMAND}" -S "${SOURCE}" -B "${_build}"
	-G "${GENERATOR}" ${_compilers} ${_sdk_args}
	-DCMAKE_BUILD_TYPE=Release
	"-DCMAKE_INSTALL_PREFIX=${WORK}/sdk"
	-DTAU_PARSER_INSTALL=ON
	-DTAU_PARSER_BUILD_STATIC_LIBRARY=ON
	-DTAU_PARSER_BUILD_TGF=OFF
	-DTAU_PARSER_BUILD_NET=OFF
	-DTAU_PARSER_BUILD_TESTS=OFF
	-DTAU_PARSER_BUILD_EXAMPLES=OFF
	-DTAU_PARSER_DONT_USE_FTXUI=ON
	-DTAU_PARSER_LTO=OFF
	"-DTAU_PARSER_UNICODE_VERSION=${_unicode}")
file(STRINGS "${_build}/src/tauparserConfig.cmake" _line
	REGEX "^set\\(_tau_parser_package_unicode_version ")
expect("the Unicode line of tauparserConfig.cmake" "${_line}"
	"set(_tau_parser_package_unicode_version \"16.0.0\")")
file(GLOB _targets "${_build}/src/CMakeFiles/Export/*/tauparserTargets.cmake")
if(NOT _targets)
	message(FATAL_ERROR "tau-deps parser-sdk: no installed tauparserTargets.cmake")
endif()
# MSVC adds its own definitions, so the check reads the value as a list.
set(_all_lines "")
set(_versions "")
foreach(_file IN LISTS _targets)
	file(STRINGS "${_file}" _lines REGEX "INTERFACE_COMPILE_DEFINITIONS")
	foreach(_line IN LISTS _lines)
		list(APPEND _all_lines "${_line}")
		if(NOT _line MATCHES "INTERFACE_COMPILE_DEFINITIONS \"(.*)\"$")
			message(FATAL_ERROR "tau-deps parser-sdk: the definitions line "
				"'${_line}' of the installed targets has no quoted value")
		endif()
		set(_definitions "${CMAKE_MATCH_1}")
		foreach(_definition IN LISTS _definitions)
			if(_definition MATCHES "^TAU_PARSER_UNICODE_VERSION=")
				list(APPEND _versions "${_definition}")
			endif()
		endforeach()
	endforeach()
endforeach()
if(NOT _versions STREQUAL "TAU_PARSER_UNICODE_VERSION=160000")
	message(FATAL_ERROR "tau-deps parser-sdk: the macro of the installed "
		"targets is '${_versions}' in '${_all_lines}', expected exactly one "
		"'TAU_PARSER_UNICODE_VERSION=160000'")
endif()

file(REMOVE_RECURSE "${WORK}")
message(STATUS "tau-deps parser-sdk: resolve probes passed")
