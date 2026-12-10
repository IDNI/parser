# CMAKE_USER_MAKE_RULES_OVERRIDE file. CMake reads it after its platform
# files, also in each try_compile project. ccache rejects each -clang: option,
# so clang-cl gets /showIncludes depfiles and its own C++23 option.
foreach(_tau_lang C CXX)
	if(CMAKE_${_tau_lang}_COMPILER_ID STREQUAL "Clang"
			AND CMAKE_${_tau_lang}_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
		set(CMAKE_DEPFILE_FLAGS_${_tau_lang} "/showIncludes")
		set(CMAKE_${_tau_lang}_DEPFILE_FORMAT msvc)
	endif()
endforeach()
unset(_tau_lang)

# clang-cl 20 and later map /std:c++23preview to -std=c++23.
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
		AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
		AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 20)
	set(CMAKE_CXX23_STANDARD_COMPILE_OPTION "-std:c++23preview")
	set(CMAKE_CXX23_EXTENSION_COMPILE_OPTION "-std:c++23preview")
endif()
