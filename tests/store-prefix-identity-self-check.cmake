# To view the license please visit
# https://github.com/IDNI/parser/blob/main/LICENSE.md

# A cached store prefix stays only while its recipe gives the same store id. A
# stub recipe with the real dep_ensure uses a scratch store, never ~/.tau.

cmake_minimum_required(VERSION 3.22)

foreach(_v IN ITEMS SOURCE WORK GENERATOR)
	if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
		message(FATAL_ERROR "store prefix identity: -D${_v}= is required")
	endif()
endforeach()

set(_project "${WORK}/project")
set(_build "${WORK}/build")
set(_shared "${WORK}/shared")
set(_store "${_shared}/store/stub")
set(_calls "${WORK}/calls")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${_project}/scripts/dep/test-target" "${_calls}"
	"${WORK}/tmp" "${WORK}/user-prefix")

function(fail)
	string(JOIN "" _text ${ARGN})
	message(FATAL_ERROR "store prefix identity: ${_text}")
endfunction()

# The version file is the one input of the stub id. Each run of the recipe
# appends one line to the file of its mode.
function(write_stub script dep)
	file(WRITE "${_project}/scripts/dep/test-target/${script}.sh" "#!/bin/bash
set -u
source \"${SOURCE}/scripts/devrc\"
dep_entry \"\$@\"
mode=\"\$(dep_var TAU_DEP_MODE producer)\"
printf 'x\\n' >> \"${_calls}/\${mode}\"
_stub_producer() {
	printf 'x\\n' >> \"${_calls}/build\"
	mkdir -p \"\$1/include/openssl\" && cp \"${WORK}/version\" \"\$1/version.txt\"
	: > \"\$1/include/openssl/is_boringssl.h\"
}
block=\"\$(printf '%s\\n' dep=${dep} target=test-target \"version=\$(cat \"${WORK}/version\")\")\"
out=\"\"
dep_ensure out \"\$mode\" ${dep} \"\$block\" _stub_producer || exit 1
echo \"dep-${script}: package prefix: \${out}\"
")
endfunction()
write_stub(stub stub)
# The TLS block resolves this one in the TLS case.
write_stub(boringssl boringssl)

file(WRITE "${_project}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.22)
project(store_prefix_identity NONE)
if(TEST_TLS)
	enable_language(C)
endif()
include("${PARSER_SOURCE}/cmake/parser-deps.cmake")
if(TEST_TLS)
	message(STATUS "tls prefix: ${TAU_PARSER_BORINGSSL_PREFIX}")
else()
	_parser_deps_cache_prefix(stub stub TAU_TEST_STUB_PREFIX)
	message(STATUS "stub prefix: ${TAU_TEST_STUB_PREFIX}")
endif()
]=])

function(calls mode out)
	set(_n 0)
	if(EXISTS "${_calls}/${mode}")
		file(STRINGS "${_calls}/${mode}" _lines)
		list(LENGTH _lines _n)
	endif()
	set(${out} ${_n} PARENT_SCOPE)
endfunction()

# Sets configure_output and stub_prefix.
function(configure what)
	execute_process(
		COMMAND "${CMAKE_COMMAND}" -S "${_project}" -B "${_build}"
			-G "${GENERATOR}"
			"-DPARSER_SOURCE=${SOURCE}"
			"-DTAU_SHARED_PREFIX=${_shared}"
			-DTAU_DEPS_TARGET=test-target
			-DTAU_BUILD_JOBS=1
			${ARGN}
		RESULT_VARIABLE _rc
		OUTPUT_VARIABLE _out
		ERROR_VARIABLE _out)
	if(NOT _rc EQUAL 0)
		fail("${what}: the configure failed (${_rc}):\n${_out}")
	endif()
	if(NOT _out MATCHES "(stub|tls) prefix: ([^\n]*)")
		fail("${what}: no prefix line:\n${_out}")
	endif()
	set(configure_output "${_out}" PARENT_SCOPE)
	set(stub_prefix "${CMAKE_MATCH_2}" PARENT_SCOPE)
endfunction()

# Each file of the scratch store with its hash, also .last-used.
function(store_state out)
	file(GLOB_RECURSE _files LIST_DIRECTORIES true "${_shared}/*")
	list(SORT _files)
	set(_state "")
	foreach(_f IN LISTS _files)
		if(IS_DIRECTORY "${_f}")
			string(APPEND _state "${_f}/\n")
		else()
			file(SHA256 "${_f}" _h)
			string(APPEND _state "${_f} ${_h}\n")
		endif()
	endforeach()
	set(${out} "${_state}" PARENT_SCOPE)
endfunction()

function(id_of prefix out)
	get_filename_component(_entry "${prefix}" DIRECTORY)
	get_filename_component(_id "${_entry}" NAME)
	set(${out} "${_id}" PARENT_SCOPE)
endfunction()

set(ENV{TMPDIR} "${WORK}/tmp")

# 1. An empty cache resolves the prefix and builds the package once.
file(WRITE "${WORK}/version" "1\n")
configure("first configure")
set(_p1 "${stub_prefix}")
id_of("${_p1}" _id1)
calls(build _b)
if(NOT _b EQUAL 1 OR NOT _p1 MATCHES "^${_store}/[0-9a-f]+/prefix$")
	fail("the first configure gave '${_p1}' with ${_b} builds")
endif()

# 2. The same id keeps the prefix: the id mode runs, and no lookup or build.
store_state(_before)
calls(producer _producer_before)
configure("same id")
store_state(_after)
calls(id _id_runs)
calls(producer _producer_after)
if(NOT stub_prefix STREQUAL _p1)
	fail("the same id changed the prefix to '${stub_prefix}'")
endif()
if(NOT _id_runs EQUAL 1 OR NOT _producer_after EQUAL _producer_before)
	fail("the same id ran the id mode ${_id_runs} times and the producer mode "
		"${_producer_after} times")
endif()
if(NOT _before STREQUAL _after)
	fail("a configure with the same id changed the store:\n${_before}\n${_after}")
endif()

# 3. The id mode writes nothing to the store, also for an id with no entry.
file(WRITE "${WORK}/version" "3\n")
store_state(_before)
execute_process(
	COMMAND "${CMAKE_COMMAND}" -E env "TAU_SHARED_PREFIX=${_shared}"
		bash "${_project}/scripts/dep/test-target/stub.sh"
		-DTAU_DEP_MODE=id -DTAU_DEP_TARGET=test-target
	RESULT_VARIABLE _rc
	OUTPUT_VARIABLE _out
	ERROR_VARIABLE _err)
store_state(_after)
if(NOT _rc EQUAL 0 OR NOT _err MATCHES "stub \\[test-target\\]: store id: [0-9a-f]+"
		OR NOT _out MATCHES "package prefix: ${_store}/[0-9a-f]+/prefix")
	fail("the id mode failed (${_rc}):\n${_err}${_out}")
endif()
if(NOT _before STREQUAL _after)
	fail("the id mode changed the store:\n${_before}\n${_after}")
endif()

# 4. A new id resolves the prefix again, names both ids, and drops a stale
#    <dep>_DIR.
file(WRITE "${WORK}/version" "2\n")
configure("new id" "-Dstub_DIR=${_p1}/lib/cmake/stub")
set(_p2 "${stub_prefix}")
id_of("${_p2}" _id2)
file(READ "${_p2}/version.txt" _version)
if(_p2 STREQUAL _p1 OR NOT _version STREQUAL "2\n")
	fail("a new id kept '${_p1}' or gave the version '${_version}'")
endif()
if(NOT configure_output MATCHES "cached store id ${_id1}, recipe store id ${_id2}")
	fail("no status line with both ids:\n${configure_output}")
endif()
file(STRINGS "${_build}/CMakeCache.txt" _stale REGEX "^stub_DIR:")
if(_stale)
	fail("the stale stub_DIR stays: ${_stale}")
endif()

# 5. A store prefix with no record is checked by its form.
file(WRITE "${WORK}/version" "1\n")
configure("no record" -U_TAU_PARSER_STORE_TAU_TEST_STUB_PREFIX)
if(NOT stub_prefix STREQUAL _p1)
	fail("a store prefix with no record kept '${stub_prefix}'")
endif()

# 6. A prefix of the user stays, and the recipe does not run.
calls(id _id_before)
calls(producer _producer_before)
configure("user prefix" "-DTAU_TEST_STUB_PREFIX=${WORK}/user-prefix")
calls(id _id_after)
calls(producer _producer_after)
if(NOT stub_prefix STREQUAL "${WORK}/user-prefix")
	fail("the prefix of the user became '${stub_prefix}'")
endif()
if(NOT _id_after EQUAL _id_before OR NOT _producer_after EQUAL _producer_before)
	fail("a prefix of the user ran the recipe")
endif()

# 7. A store path that the user gives by hand also stays.
file(WRITE "${WORK}/version" "1\n")
configure("store path of the user" "-DTAU_TEST_STUB_PREFIX=${_p2}")
if(NOT stub_prefix STREQUAL _p2)
	fail("the store path of the user became '${stub_prefix}'")
endif()

# 8. A path of this store with no record and no entry, for example after an
#    eviction, is resolved again.
string(REPEAT "a" 64 _gone_id)
configure("gone entry" -U_TAU_PARSER_STORE_TAU_TEST_STUB_PREFIX
	"-DTAU_TEST_STUB_PREFIX=${_store}/${_gone_id}/prefix")
if(NOT stub_prefix STREQUAL _p1)
	fail("a gone entry of this store kept '${stub_prefix}'")
endif()

# 9. The TLS block resolves the BoringSSL store prefix and keeps a prefix of
#    the user. The other store packages get user prefixes.
set(_build "${WORK}/build-tls")
file(WRITE "${WORK}/user-tls/include/openssl/is_boringssl.h" "")
file(MAKE_DIRECTORY "${WORK}/user-prefix/include")
set(_tls -DTEST_TLS=ON -DTAU_PARSER_DEPS_FROM_STORE=ON
	-DTAU_PARSER_BUILD_NET=ON -DTAU_PARSER_DONT_USE_FTXUI=ON
	"-DTAU_PARSER_UNORDERED_DENSE_PREFIX=${WORK}/user-prefix"
	"-DTAU_PARSER_BOOST_HEADERS_PREFIX=${WORK}/user-prefix")
configure("tls store" ${_tls})
if(NOT stub_prefix MATCHES "^${_shared}/store/boringssl/[0-9a-f]+/prefix$")
	fail("the TLS store prefix is '${stub_prefix}'")
endif()
configure("tls user" ${_tls} "-DTAU_PARSER_BORINGSSL_PREFIX=${WORK}/user-tls")
configure("tls user, configured again" ${_tls})
if(NOT stub_prefix STREQUAL "${WORK}/user-tls")
	fail("a configure replaced the prefix of the user with '${stub_prefix}'")
endif()

file(REMOVE_RECURSE "${WORK}")
message(STATUS "store prefix identity: passed")
