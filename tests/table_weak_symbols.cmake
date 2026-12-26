# Fail when BINARY holds a weak lit function that an object of a generated
# table defines: that object builds with the data source options.
# Run with -DNM=<nm> -DBINARY=<program> -DOBJECTS=<objects separated by |>.

# A CMake list breaks a demangled name with brackets, so names stay mangled.
cmake_minimum_required(VERSION 3.20)
string(REPLACE "|" ";" objects "${OBJECTS}")
set(tables "")
foreach(object IN LISTS objects)
	if(object MATCHES "\\.generated\\.cpp\\.o(bj)?$")
		list(APPEND tables "${object}")
	endif()
endforeach()
if(tables STREQUAL "")
	message(FATAL_ERROR "no object of a generated table in: ${OBJECTS}")
endif()

function(defined_symbols file out)
	execute_process(COMMAND "${NM}" --defined-only "${file}"
		OUTPUT_VARIABLE text RESULT_VARIABLE rc)
	if(NOT rc EQUAL 0)
		message(FATAL_ERROR "nm failed on ${file}")
	endif()
	string(REGEX MATCHALL "[^\n]+" lines "${text}")
	set(${out} "${lines}" PARENT_SCOPE)
endfunction()

# A stripped file gives nm no symbol, and then the check proves nothing.
defined_symbols("${BINARY}" program_lines)
set(program "")
foreach(line IN LISTS program_lines)
	if(line MATCHES " ([^ ]+)$")
		list(APPEND program "${CMAKE_MATCH_1}")
	endif()
endforeach()
if(program STREQUAL "")
	message(FATAL_ERROR "nm gives no defined symbol for ${BINARY}, "
		"so the check cannot read it")
endif()

set(hits "")
foreach(table IN LISTS tables)
	defined_symbols("${table}" table_lines)
	if(table_lines STREQUAL "")
		message(FATAL_ERROR "nm gives no defined symbol for ${table}, "
			"so the check cannot read it")
	endif()
	foreach(line IN LISTS table_lines)
		# W and V are weak definitions. 4idni3litI is the mangled idni::lit<.
		if(line MATCHES " [WV] ([^ ]*4idni3litI[^ ]*)$")
			set(name "${CMAKE_MATCH_1}")
			if(name IN_LIST program)
				list(APPEND hits "${name}")
			endif()
		endif()
	endforeach()
endforeach()
list(LENGTH tables count)
if(NOT hits STREQUAL "")
	list(JOIN hits "\n  " text)
	message(FATAL_ERROR "${BINARY} holds weak lit functions that an object "
		"of a generated table defines:\n  ${text}")
endif()
message(STATUS "${BINARY}: no weak lit function of ${count} table objects")
