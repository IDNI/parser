# Include before project(). CMake reads a toolchain file on the first
# configure of a build folder only, so a kept cache with another toolchain
# file stops the configure.

include_guard(GLOBAL)

# The absolute path of the toolchain file @p in. CMake looks for a relative
# path in the build folder first, then in the source folder.
function(_tau_toolchain_path in out)
	if(in STREQUAL "" OR IS_ABSOLUTE "${in}")
		set(${out} "${in}" PARENT_SCOPE)
		return()
	endif()
	set(_base "${CMAKE_SOURCE_DIR}")
	if(EXISTS "${CMAKE_BINARY_DIR}/${in}")
		set(_base "${CMAKE_BINARY_DIR}")
	endif()
	get_filename_component(_path "${in}" ABSOLUTE BASE_DIR "${_base}")
	set(${out} "${_path}" PARENT_SCOPE)
endfunction()

_tau_toolchain_path("${CMAKE_TOOLCHAIN_FILE}" _tau_toolchain)
if(NOT DEFINED TAU_TOOLCHAIN_LOADED)
	set(TAU_TOOLCHAIN_LOADED "${_tau_toolchain}" CACHE INTERNAL
		"The toolchain file of the first configure of this build folder")
elseif(NOT TAU_TOOLCHAIN_LOADED STREQUAL _tau_toolchain)
	message(FATAL_ERROR "This build folder uses the toolchain file "
		"\"${TAU_TOOLCHAIN_LOADED}\", not \"${_tau_toolchain}\". CMake "
		"reads a toolchain file on the first configure only. Configure "
		"again without --keep-cache.")
endif()
unset(_tau_toolchain)
