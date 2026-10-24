# cmake/parser-bash.cmake
# TAU_PARSER_BASH: the bash that runs the parser scripts, or empty when none
# is found. On a Windows host the Git for Windows bash wins, because
# System32/bash.exe is the WSL launcher, which cannot see Windows paths.

# A global property keeps the result for each later include, also an include
# in a function or in the folder of a consumer project.
if(NOT TAU_PARSER_BASH)
	get_property(_tau_parser_bash_known GLOBAL PROPERTY TAU_PARSER_BASH SET)
	if(_tau_parser_bash_known)
		get_property(TAU_PARSER_BASH GLOBAL PROPERTY TAU_PARSER_BASH)
	else()
		if(CMAKE_HOST_WIN32)
			find_program(TAU_PARSER_BASH NAMES bash
				PATHS "$ENV{ProgramFiles}/Git/bin" "$ENV{ProgramFiles}/Git/usr/bin"
				NO_DEFAULT_PATH
				NO_CACHE)
		endif()
		if(NOT TAU_PARSER_BASH)
			find_program(TAU_PARSER_BASH NAMES bash NO_CACHE)
		endif()
		if(TAU_PARSER_BASH MATCHES "[Ss][Yy][Ss][Tt][Ee][Mm]32[/\\\\][Bb][Aa][Ss][Hh]\\.[Ee][Xx][Ee]$")
			set(TAU_PARSER_BASH "")
		endif()
		set_property(GLOBAL PROPERTY TAU_PARSER_BASH "${TAU_PARSER_BASH}")
	endif()
endif()
