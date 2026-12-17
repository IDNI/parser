# tgf serve and tgf connect need the Boost headers; the core library never
# does. BUILD_ALL and the tests turn them on unless the user chose a value of
# TAU_PARSER_BUILD_SERVE.
#
# Two internal cache markers tell a value of the user from one a rule wrote:
# _TAU_SERVE_AUTO holds the value a rule wrote last, and _TAU_SERVE_USER is
# set while the value is the user's.

# Before option(TAU_PARSER_BUILD_SERVE): whether its value is the user's, in
# _TAU_SERVE_USER_SET.
macro(tau_parser_serve_note_user_choice)
	if(NOT DEFINED TAU_PARSER_BUILD_SERVE)
		set(_TAU_SERVE_USER_SET OFF)
	elseif(DEFINED CACHE{_TAU_SERVE_AUTO})
		# a rule wrote the cached value; another value is the user's
		if("${TAU_PARSER_BUILD_SERVE}" STREQUAL "$CACHE{_TAU_SERVE_AUTO}")
			set(_TAU_SERVE_USER_SET OFF)
		else()
			set(_TAU_SERVE_USER_SET ON)
		endif()
	elseif(DEFINED CACHE{_TAU_SERVE_USER}
			OR NOT EXISTS "${CMAKE_BINARY_DIR}/CMakeCache.txt")
		# the user's value of an earlier configure, or a value given to the
		# first configure of this build tree (-D, -C or a preset): CMake
		# writes CMakeCache.txt only when that configure ends
		set(_TAU_SERVE_USER_SET ON)
	elseif(NOT TAU_PARSER_BUILD_SERVE)
		# a cache written before the markers existed holds the default
		set(_TAU_SERVE_USER_SET OFF)
	else()
		set(_TAU_SERVE_USER_SET ON)
	endif()
endmacro()

# After the final TAU_PARSER_BUILD_TGF value and before parser-deps: the value
# of TAU_PARSER_BUILD_SERVE.
macro(tau_parser_decide_serve)
	if(TAU_PARSER_BUILD_EMSCRIPTEN)
		# Emscripten has no sockets or processes.
		set(TAU_PARSER_BUILD_SERVE OFF
			CACHE BOOL "Build tgf serve and tgf connect (needs the Boost headers)" FORCE)
	elseif(NOT TAU_PARSER_BUILD_TGF)
		# Serve is part of tgf. A plain variable keeps the cached choice for a
		# later configure that turns tgf on.
		set(TAU_PARSER_BUILD_SERVE OFF)
	elseif(_TAU_SERVE_USER_SET)
		# the value of the user stays
	elseif(TAU_PARSER_BUILD_ALL OR TAU_PARSER_BUILD_TESTS)
		# the serve and connect tests need the server
		set(TAU_PARSER_BUILD_SERVE ON
			CACHE BOOL "Build tgf serve and tgf connect (needs the Boost headers)" FORCE)
	else()
		set(TAU_PARSER_BUILD_SERVE OFF
			CACHE BOOL "Build tgf serve and tgf connect (needs the Boost headers)" FORCE)
	endif()
	if(_TAU_SERVE_USER_SET)
		unset(_TAU_SERVE_AUTO CACHE)
		set(_TAU_SERVE_USER ON CACHE INTERNAL "")
	else()
		unset(_TAU_SERVE_USER CACHE)
		set(_TAU_SERVE_AUTO "$CACHE{TAU_PARSER_BUILD_SERVE}" CACHE INTERNAL "")
	endif()
	unset(_TAU_SERVE_USER_SET)
endmacro()
