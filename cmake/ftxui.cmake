include_guard(GLOBAL)

# FTXUI dependency resolution
#
# FTXUI is enabled by default.  Set TAU_PARSER_DONT_USE_FTXUI=ON to disable.
#
# Resolution takes a store prefix from TAU_PARSER_FTXUI_PREFIX, otherwise
# searches the toolchain root, and fetches the pinned source when neither finds
# a package.
#
# Sets TAU_PARSER_HAS_FTXUI_DEP=ON when the FTXUI targets are available.
# The tgf build (src/tgf/CMakeLists.txt) turns this into the TAU_PARSER_HAS_FTXUI
# compile definition once the source includes repl_ftxui.tmpl.h (see tgf_cli.cpp)

set(TAU_PARSER_HAS_FTXUI_DEP OFF)
set(TAU_PARSER_FTXUI_PREFIX "" CACHE PATH
	"Store prefix holding the ftxui package; empty to search the toolchain root and fetch")

if(TAU_PARSER_DONT_USE_FTXUI)
	message(STATUS "FTXUI: disabled (TAU_PARSER_DONT_USE_FTXUI=ON)")
else()
	if(TAU_PARSER_FTXUI_PREFIX)
		set(ftxui_DIR "ftxui_DIR-NOTFOUND")
		find_package(ftxui CONFIG REQUIRED
			PATHS "${TAU_PARSER_FTXUI_PREFIX}"
			NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
	else()
		find_package(ftxui QUIET)
	endif()
	if(ftxui_FOUND)
		if(TAU_PARSER_FTXUI_PREFIX)
			foreach(_target IN ITEMS ftxui::screen ftxui::dom ftxui::component)
				foreach(_property IN ITEMS INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)
					get_target_property(_includes ${_target} ${_property})
					if(_includes)
						string(REPLACE "${TAU_PARSER_FTXUI_PREFIX}/include"
							"${TAU_PARSER_FTXUI_INCLUDE_DIR}" _includes "${_includes}")
						set_property(TARGET ${_target} PROPERTY ${_property} "${_includes}")
					endif()
				endforeach()
			endforeach()
		endif()
		# imported targets are directory scoped, and tests/ links them too
		set_target_properties(ftxui::screen ftxui::dom ftxui::component
			PROPERTIES IMPORTED_GLOBAL TRUE)
		set(TAU_PARSER_HAS_FTXUI_DEP ON)
		message(STATUS "FTXUI: using installed package at ${ftxui_DIR}")
	else()
		include(FetchContent)
		# The Emscripten listener in v6.1.9 never checks the read result
		# and spins forever once stdin reaches EOF.
		# scripts/dep/common/ftxui.sh applies the signal-exit patch too.
		FetchContent_Declare(ftxui
			GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
			GIT_TAG        v6.1.9   # verified tag (commit 5cfed50)
			GIT_SHALLOW    TRUE
			PATCH_COMMAND ${CMAKE_COMMAND} -DPATCH=${CMAKE_CURRENT_LIST_DIR}/ftxui-emscripten-listener-eof.patch -P ${CMAKE_CURRENT_LIST_DIR}/ftxui-apply-patch.cmake
				COMMAND ${CMAKE_COMMAND} -DPATCH=${CMAKE_CURRENT_LIST_DIR}/ftxui-signal-exit.patch -P ${CMAKE_CURRENT_LIST_DIR}/ftxui-apply-patch.cmake)
		set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
		set(FTXUI_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
		set(FTXUI_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
		FetchContent_MakeAvailable(ftxui)
		set(TAU_PARSER_HAS_FTXUI_DEP ON)
		message(STATUS "FTXUI: fetched v6.1.9 from source")
	endif()
endif()

# Expose availability to other directory scopes (e.g. tests/).
set(TAU_PARSER_HAS_FTXUI_DEP ${TAU_PARSER_HAS_FTXUI_DEP} CACHE INTERNAL "FTXUI available")
