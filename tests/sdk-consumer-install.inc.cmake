# Shared setup keeps SDK options and process errors consistent across consumers.

if(NOT DEFINED SDK_ERROR_PREFIX OR SDK_ERROR_PREFIX STREQUAL "")
	message(FATAL_ERROR "sdk-consumer-install: SDK_ERROR_PREFIX is required")
endif()
if(NOT SDK_INSTALLED AND NOT SDK_BUILD_TARGETS)
	message(FATAL_ERROR "sdk-consumer-install: SDK_BUILD_TARGETS is required")
endif()

# SDK_WORK holds an SDK that more than one test reads. SDK_INSTALLED reads it
# and builds nothing.
if(NOT SDK_WORK)
	set(SDK_WORK "${WORK}")
endif()
set(_build "${SDK_WORK}/parser-build")
set(_sdk "${SDK_WORK}/sdk")

if(NOT COMMAND sdk_consumer_run)
	function(sdk_consumer_run what)
		execute_process(COMMAND ${ARGN} RESULT_VARIABLE _rc
			OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
		if(NOT _rc EQUAL 0)
			message(FATAL_ERROR "${SDK_ERROR_PREFIX}: ${what} failed "
				"(${_rc}):\n${_out}")
		endif()
	endfunction()
endif()

set(_compilers "")
if(DEFINED CXX AND NOT "${CXX}" STREQUAL "")
	list(APPEND _compilers "-DCMAKE_CXX_COMPILER=${CXX}")
endif()
if(DEFINED CC AND NOT "${CC}" STREQUAL "")
	list(APPEND _compilers "-DCMAKE_C_COMPILER=${CC}")
endif()
if(DEFINED C_COMPILER_LAUNCHER AND NOT C_COMPILER_LAUNCHER STREQUAL "")
	list(APPEND _compilers
		"-DCMAKE_C_COMPILER_LAUNCHER=${C_COMPILER_LAUNCHER}")
endif()
if(DEFINED CXX_COMPILER_LAUNCHER AND NOT CXX_COMPILER_LAUNCHER STREQUAL "")
	list(APPEND _compilers
		"-DCMAKE_CXX_COMPILER_LAUNCHER=${CXX_COMPILER_LAUNCHER}")
endif()

# The outer build gives the unordered_dense source or prefix, so a fetch is a
# fault. SDK_EXTRA_ARGS comes later, so its value of an option wins.
set(_sdk_args -DTAU_PARSER_BUILD_NET=OFF -DTAU_PARSER_DONT_USE_FTXUI=ON
	-DFETCHCONTENT_FULLY_DISCONNECTED=ON)
if(DEFINED SDK_EXTRA_ARGS)
	list(APPEND _sdk_args ${SDK_EXTRA_ARGS})
endif()
# The store prefix gives the include path of the outer build, so the compiler
# cache reuses its objects.
if(UNORDERED_DENSE_PREFIX AND EXISTS "${UNORDERED_DENSE_PREFIX}")
	list(APPEND _sdk_args
		"-DTAU_PARSER_UNORDERED_DENSE_PREFIX=${UNORDERED_DENSE_PREFIX}")
elseif(UNORDERED_DENSE_SOURCE AND EXISTS "${UNORDERED_DENSE_SOURCE}")
	list(APPEND _sdk_args
		"-DFETCHCONTENT_SOURCE_DIR_UNORDERED_DENSE=${UNORDERED_DENSE_SOURCE}")
endif()

set(_build_tgf OFF)
if(SDK_BUILD_TGF)
	set(_build_tgf ON)
endif()

if(SDK_INSTALLED)
	if(NOT EXISTS "${_sdk}/cmake/tauparserConfig.cmake")
		message(FATAL_ERROR "${SDK_ERROR_PREFIX}: no SDK in '${_sdk}'; "
			"build the target tau_test_sdk first")
	endif()
else()
	sdk_consumer_run("the SDK configure" "${CMAKE_COMMAND}" -S "${SOURCE}"
		-B "${_build}" -G "${GENERATOR}" ${_compilers} ${_sdk_args}
		-DCMAKE_BUILD_TYPE=Release
		"-DCMAKE_INSTALL_PREFIX=${_sdk}"
		-DTAU_PARSER_INSTALL=ON
		-DTAU_PARSER_BUILD_STATIC_LIBRARY=ON
		-DTAU_PARSER_BUILD_TGF=${_build_tgf}
		-DTAU_PARSER_BUILD_TESTS=OFF
		-DTAU_PARSER_BUILD_EXAMPLES=OFF
		-DTAU_PARSER_LTO=OFF)
	sdk_consumer_run("the SDK build" "${CMAKE_COMMAND}" --build "${_build}"
		--target ${SDK_BUILD_TARGETS} --config Release --parallel "${JOBS}")
	sdk_consumer_run("the SDK install" "${CMAKE_COMMAND}" --install "${_build}"
		--config Release)
endif()

if(NOT SDK_BINDIR)
	set(SDK_BINDIR "${_sdk}/bin")
endif()
find_program(_sdk_tgf NAMES tgf tgf.exe HINTS "${SDK_BINDIR}"
	NO_DEFAULT_PATH NO_CACHE)
if(_build_tgf AND NOT _sdk_tgf)
	message(FATAL_ERROR "${SDK_ERROR_PREFIX}: tgf is not installed")
endif()
