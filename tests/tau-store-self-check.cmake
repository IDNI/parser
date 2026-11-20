# tests/tau-store-self-check.cmake
#
# Hermetic self-check for cmake/tau-store.cmake. Run as:
#
#   cmake -P tau-store-self-check.cmake <store-module> [<temp-dir>]
#
# Exits zero and prints nothing on success. Any mismatch is a FATAL_ERROR.
# Fatal paths that would abort this process run through child `cmake -P` calls
# so their nonzero exit status can be asserted.
#
# Every path is under a random scratch namespace below the temp dir. The real
# ~/.tau is never touched.

cmake_minimum_required(VERSION 3.22.1...3.31)

if(CMAKE_ARGC LESS 4)
	message(FATAL_ERROR
		"usage: cmake -P tau-store-self-check.cmake <store-module> [<temp-dir>]")
endif()
set(_module "${CMAKE_ARGV3}")
if(NOT EXISTS "${_module}")
	message(FATAL_ERROR "tau-store module not found: ${_module}")
endif()
if(CMAKE_ARGC GREATER 4 AND NOT CMAKE_ARGV4 STREQUAL "")
	set(_tmp "${CMAKE_ARGV4}")
elseif(DEFINED ENV{TMPDIR} AND NOT "$ENV{TMPDIR}" STREQUAL "")
	set(_tmp "$ENV{TMPDIR}")
else()
	set(_tmp ".")
endif()
file(MAKE_DIRECTORY "${_tmp}")
get_filename_component(_tmp "${_tmp}" ABSOLUTE)
include("${_module}")

macro(tau_fail msg)
	file(REMOVE_RECURSE "${_root}")
	message(FATAL_ERROR "tau-store self-check: ${msg}")
endmacro()

function(tau_expect_fatal root what)
	execute_process(COMMAND ${ARGN}
		RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
	if(_rc EQUAL 0)
		file(REMOVE_RECURSE "${root}")
		message(FATAL_ERROR "tau-store self-check: ${what} was accepted")
	endif()
endfunction()

string(RANDOM LENGTH 16 _token)
set(_root "${_tmp}/tau-store-${_token}")
set(_prefix "${_root}/shared")
tau_input_id(_id "dep=demo\nsource=abc")
set(_dep_dir "${_prefix}/store/demo")

# a fresh store is a miss
tau_store_lookup("${_prefix}" "demo" "${_id}" _found _pfx)
if(_found)
	tau_fail("lookup on a fresh store was a hit")
endif()

# layout helpers
tau_store_entry(_entry "${_prefix}" "demo" "${_id}")
tau_store_prefix(_layout "${_prefix}" "demo" "${_id}")
if(NOT _layout STREQUAL "${_entry}/prefix")
	tau_fail("tau_store_prefix does not match the entry layout")
endif()
if(NOT _entry STREQUAL "${_dep_dir}/${_id}")
	tau_fail("tau_store_entry does not match the store layout")
endif()

# build a staging entry and publish it
set(_staging "${_dep_dir}/${_id}.staging-${_token}")
file(MAKE_DIRECTORY "${_staging}/prefix/lib")
file(WRITE "${_staging}/prefix/liba.so" "contents A")
file(WRITE "${_staging}/prefix/lib/b.so" "contents B")
tau_output_map(_map "${_staging}/prefix")
tau_manifest_write("${_staging}/manifest.json" "${_id}" "dep=demo\nsource=abc"
	"${_map}")
tau_store_publish(_published "${_prefix}" "demo" "${_id}" "${_staging}")
if(NOT _published STREQUAL "${_entry}/prefix")
	tau_fail("publish did not return the entry prefix")
endif()
if(EXISTS "${_staging}")
	tau_fail("publish did not move the staging entry")
endif()
if(NOT EXISTS "${_entry}/manifest.json" OR NOT IS_DIRECTORY "${_entry}/prefix")
	tau_fail("publish did not produce a complete final entry")
endif()

# a hit returns the prefix and exposes the package
tau_store_lookup("${_prefix}" "demo" "${_id}" _found2 _pfx2)
if(NOT _found2)
	tau_fail("lookup after publish was a miss")
endif()
if(NOT _pfx2 STREQUAL "${_entry}/prefix")
	tau_fail("hit prefix mismatch")
endif()
file(READ "${_pfx2}/liba.so" _content)
if(NOT _content STREQUAL "contents A")
	tau_fail("hit prefix does not expose the package")
endif()

# an identical second publish is accepted and does not replace the entry
set(_staging2 "${_dep_dir}/${_id}.staging-${_token}-same")
file(MAKE_DIRECTORY "${_staging2}/prefix/lib")
file(WRITE "${_staging2}/prefix/liba.so" "contents A")
file(WRITE "${_staging2}/prefix/lib/b.so" "contents B")
tau_output_map(_map2 "${_staging2}/prefix")
tau_manifest_write("${_staging2}/manifest.json" "${_id}"
	"source=abc\ndep=demo" "${_map2}")
tau_store_publish(_published2 "${_prefix}" "demo" "${_id}" "${_staging2}")
if(NOT _published2 STREQUAL "${_entry}/prefix")
	tau_fail("an identical publish returned a different prefix")
endif()

# a provenance-only difference is the same artifact and is accepted
set(_staging2b "${_dep_dir}/${_id}.staging-${_token}-prov")
file(MAKE_DIRECTORY "${_staging2b}/prefix/lib")
file(WRITE "${_staging2b}/prefix/liba.so" "contents A")
file(WRITE "${_staging2b}/prefix/lib/b.so" "contents B")
tau_output_map(_map2b "${_staging2b}/prefix")
tau_manifest_write("${_staging2b}/manifest.json" "${_id}"
	"source=abc\ndep=demo\nprovenance.manifest_writer_hash=changed" "${_map2b}")
tau_store_publish(_published2b "${_prefix}" "demo" "${_id}" "${_staging2b}")
if(NOT _published2b STREQUAL "${_entry}/prefix")
	tau_fail("a provenance-only publish returned a different prefix")
endif()

# relocation: a copy of the store under a new prefix is a hit
set(_moved "${_root}/moved")
file(COPY "${_prefix}/" DESTINATION "${_moved}")
tau_store_lookup("${_moved}" "demo" "${_id}" _found_moved _pfx_moved)
if(NOT _found_moved)
	tau_fail("lookup after relocation was a miss")
endif()
if(NOT _pfx_moved STREQUAL "${_moved}/store/demo/${_id}/prefix")
	tau_fail("relocated prefix mismatch")
endif()

# child dispatcher for the fatal paths
set(_child "${_root}/tau-store-child.cmake")
file(WRITE "${_child}"
	"cmake_minimum_required(VERSION 3.22.1...3.31)\n"
	"include(\"${_module}\")\n"
	"if(CMAKE_ARGV3 STREQUAL \"lookup\")\n"
	"\ttau_store_lookup(\"\${CMAKE_ARGV4}\" \"\${CMAKE_ARGV5}\" "
		"\"\${CMAKE_ARGV6}\" _f _p)\n"
	"elseif(CMAKE_ARGV3 STREQUAL \"publish\")\n"
	"\ttau_store_publish(_p \"\${CMAKE_ARGV4}\" \"\${CMAKE_ARGV5}\" "
		"\"\${CMAKE_ARGV6}\" \"\${CMAKE_ARGV7}\")\n"
	"else()\n"
	"\tmessage(FATAL_ERROR \"unknown store child command\")\n"
	"endif()\n")

# a corrupt output in a final entry is a hard error, not a miss
file(WRITE "${_entry}/prefix/liba.so" "corrupted")
tau_expect_fatal("${_root}" "a corrupt output"
	"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo" "${_id}")
file(WRITE "${_entry}/prefix/liba.so" "contents A")

# a partial entry is a hard error, not a miss
tau_input_id(_partial_id "dep=demo\nsource=partial")
set(_partial "${_dep_dir}/${_partial_id}")
file(MAKE_DIRECTORY "${_partial}/prefix")
tau_expect_fatal("${_root}" "a partial entry"
	"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo"
	"${_partial_id}")

# a malformed manifest is a hard error
file(WRITE "${_partial}/manifest.json" "not json")
tau_expect_fatal("${_root}" "a malformed manifest"
	"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo"
	"${_partial_id}")

# a second publish under the same id with different bytes is a hard error
set(_staging3 "${_dep_dir}/${_id}.staging-${_token}-conflict")
file(MAKE_DIRECTORY "${_staging3}/prefix")
file(WRITE "${_staging3}/prefix/liba.so" "different A")
tau_output_map(_map3 "${_staging3}/prefix")
tau_manifest_write("${_staging3}/manifest.json" "${_id}" "dep=demo\nsource=abc"
	"${_map3}")
tau_expect_fatal("${_root}" "a conflicting publish"
	"${CMAKE_COMMAND}" -P "${_child}" publish "${_prefix}" "demo" "${_id}"
	"${_staging3}")
# the final entry is unchanged and still complete
tau_store_lookup("${_prefix}" "demo" "${_id}" _found3 _pfx3)
if(NOT _found3)
	tau_fail("the final entry disappeared after a conflicting publish")
endif()
file(READ "${_entry}/prefix/liba.so" _still)
if(NOT _still STREQUAL "contents A")
	tau_fail("a conflicting publish changed the final entry")
endif()

# a tampered staging is rejected before publication
set(_staging4 "${_dep_dir}/${_id}.staging-${_token}-tampered")
file(MAKE_DIRECTORY "${_staging4}/prefix")
file(WRITE "${_staging4}/prefix/liba.so" "value")
tau_output_map(_map4 "${_staging4}/prefix")
tau_manifest_write("${_staging4}/manifest.json" "${_id}" "dep=demo\nsource=abc"
	"${_map4}")
file(WRITE "${_staging4}/prefix/liba.so" "tampered")
tau_expect_fatal("${_root}" "a tampered staging"
	"${CMAKE_COMMAND}" -P "${_child}" publish "${_prefix}" "demo" "${_id}"
	"${_staging4}")
if(NOT EXISTS "${_entry}/manifest.json" OR NOT IS_DIRECTORY "${_entry}/prefix")
	tau_fail("a failed publish left no complete final entry")
endif()
file(READ "${_entry}/prefix/liba.so" _after_failed)
if(NOT _after_failed STREQUAL "contents A")
	tau_fail("a failed publish altered the final entry")
endif()

# unsafe inputs are rejected
tau_expect_fatal("${_root}" "a relative dep with a separator"
	"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "../evil" "${_id}")
tau_expect_fatal("${_root}" "a short input id"
	"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo" "abc")
tau_expect_fatal("${_root}" "a non-hex input id"
	"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo"
	"zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
file(MAKE_DIRECTORY "${_root}/outside/prefix")
tau_expect_fatal("${_root}" "a staging outside the dependency directory"
	"${CMAKE_COMMAND}" -P "${_child}" publish "${_prefix}" "demo" "${_id}"
	"${_root}/outside")
set(_wrong_name "${_dep_dir}/wrong-name")
file(MAKE_DIRECTORY "${_wrong_name}/prefix")
tau_expect_fatal("${_root}" "a staging with the wrong name"
	"${CMAKE_COMMAND}" -P "${_child}" publish "${_prefix}" "demo" "${_id}"
	"${_wrong_name}")
tau_expect_fatal("${_root}" "an incomplete staging"
	"${CMAKE_COMMAND}" -P "${_child}" publish "${_prefix}" "demo" "${_id}"
	"${_dep_dir}/${_id}.staging-${_token}-missing")

# a rename never replaces an existing destination
set(_dr_src "${_dep_dir}/${_id}.staging-${_token}-dirnr")
set(_dr_dst "${_dep_dir}/dirnr-probe")
file(MAKE_DIRECTORY "${_dr_src}/prefix")
file(WRITE "${_dr_src}/prefix/x" "source")
file(MAKE_DIRECTORY "${_dr_dst}")
file(WRITE "${_dr_dst}/keep" "destination")
file(RENAME "${_dr_src}" "${_dr_dst}" RESULT _dr_rc NO_REPLACE)
if(_dr_rc EQUAL 0)
	tau_fail("NO_REPLACE renamed a directory onto a non-empty destination")
endif()
file(READ "${_dr_dst}/keep" _dr_keep)
if(NOT _dr_keep STREQUAL "destination")
	tau_fail("NO_REPLACE changed an existing destination")
endif()
if(NOT EXISTS "${_dr_src}/prefix/x")
	tau_fail("NO_REPLACE moved the source when the destination existed")
endif()
# a plain rename onto a non-empty directory fails and keeps both folders
file(RENAME "${_dr_src}" "${_dr_dst}" RESULT _plain_rc)
if(_plain_rc EQUAL 0)
	tau_fail("a plain rename replaced a non-empty destination directory")
endif()
file(READ "${_dr_dst}/keep" _plain_keep)
if(NOT _plain_keep STREQUAL "destination")
	tau_fail("a plain rename changed an existing destination")
endif()
if(NOT EXISTS "${_dr_src}/prefix/x")
	tau_fail("a plain rename moved the source when the destination existed")
endif()
file(REMOVE_RECURSE "${_dr_src}" "${_dr_dst}")
# a file destination reports NO_REPLACE and is not replaced
file(WRITE "${_dep_dir}/nr-src" "source")
file(WRITE "${_dep_dir}/nr-dst" "destination")
file(RENAME "${_dep_dir}/nr-src" "${_dep_dir}/nr-dst" RESULT _nr_rc NO_REPLACE)
if(NOT _nr_rc STREQUAL "NO_REPLACE")
	tau_fail("a file rename over an existing target returned '${_nr_rc}'")
endif()
file(READ "${_dep_dir}/nr-dst" _nr_keep)
if(NOT _nr_keep STREQUAL "destination")
	tau_fail("a file rename replaced an existing target")
endif()
file(REMOVE "${_dep_dir}/nr-src" "${_dep_dir}/nr-dst")

# a failed publish for a fresh id leaves no final entry
tau_input_id(_miss_id "dep=demo\nsource=miss")
set(_miss_stage "${_dep_dir}/${_miss_id}.staging-${_token}-miss")
file(MAKE_DIRECTORY "${_miss_stage}/prefix")
tau_expect_fatal("${_root}" "an incomplete staging for a fresh id"
	"${CMAKE_COMMAND}" -P "${_child}" publish "${_prefix}" "demo" "${_miss_id}"
	"${_miss_stage}")
tau_store_lookup("${_prefix}" "demo" "${_miss_id}" _miss_found _miss_pfx)
if(_miss_found)
	tau_fail("a failed publish left a final entry for a fresh id")
endif()
tau_store_entry(_miss_entry "${_prefix}" "demo" "${_miss_id}")
if(EXISTS "${_miss_entry}")
	tau_fail("a failed publish created the final entry path")
endif()

if(UNIX)
	# a package with a shared-library symlink chain publishes and verifies
	tau_input_id(_chain_id "dep=demo\nsource=chain")
	set(_chain_stage "${_dep_dir}/${_chain_id}.staging-${_token}-chain")
	file(MAKE_DIRECTORY "${_chain_stage}/prefix/lib")
	file(WRITE "${_chain_stage}/prefix/lib/liby.so.2.0.0" "ylib")
	file(CREATE_LINK "liby.so.2.0.0" "${_chain_stage}/prefix/lib/liby.so.2" SYMBOLIC)
	file(CREATE_LINK "liby.so.2" "${_chain_stage}/prefix/lib/liby.so" SYMBOLIC)
	tau_output_map(_chain_map "${_chain_stage}/prefix")
	tau_manifest_write("${_chain_stage}/manifest.json" "${_chain_id}" "dep=demo\nsource=chain" "${_chain_map}")
	tau_store_publish(_chain_pub "${_prefix}" "demo" "${_chain_id}" "${_chain_stage}")
	tau_store_lookup("${_prefix}" "demo" "${_chain_id}" _chain_found _chain_pfx)
	if(NOT _chain_found)
		tau_fail("a package with a symlink chain did not publish")
	endif()
	if(NOT IS_SYMLINK "${_chain_pfx}/lib/liby.so")
		tau_fail("the published symlink chain was not preserved")
	endif()
	# files and symlinks interleaved with different modes round-trip through
	# publish and lookup: the batched mode read must stay aligned past the links
	tau_input_id(_mix_id "dep=demo\nsource=mix")
	set(_mix_stage "${_dep_dir}/${_mix_id}.staging-${_token}-mix")
	file(MAKE_DIRECTORY "${_mix_stage}/prefix")
	file(WRITE "${_mix_stage}/prefix/00-plain" "plain")
	file(WRITE "${_mix_stage}/prefix/10-exec" "exec")
	file(CHMOD "${_mix_stage}/prefix/10-exec"
		PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
			GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
	file(CREATE_LINK "00-plain" "${_mix_stage}/prefix/05-link" SYMBOLIC)
	tau_output_map(_mix_map "${_mix_stage}/prefix")
	string(JSON _mix_mode GET "${_mix_map}" "10-exec" "mode")
	if(NOT _mix_mode STREQUAL "755")
		tau_fail("an interleaved package recorded mode ${_mix_mode} for "
			"10-exec")
	endif()
	tau_manifest_write("${_mix_stage}/manifest.json" "${_mix_id}"
		"dep=demo\nsource=mix" "${_mix_map}")
	tau_store_publish(_mix_pub "${_prefix}" "demo" "${_mix_id}"
		"${_mix_stage}")
	tau_store_lookup("${_prefix}" "demo" "${_mix_id}" _mix_found _mix_pfx)
	if(NOT _mix_found)
		tau_fail("an interleaved package did not publish")
	endif()
	if(NOT IS_SYMLINK "${_mix_pfx}/05-link")
		tau_fail("an interleaved package lost its symlink")
	endif()
	# a permission change on the published file is a hard error, not a miss
	file(CHMOD "${_mix_pfx}/10-exec"
		PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
	tau_expect_fatal("${_root}" "a mode change in a published entry"
		"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo"
		"${_mix_id}")
	# a staging root that is a symlink to outside the dependency directory
	set(_outside "${_root}/outside-target")
	file(MAKE_DIRECTORY "${_outside}/prefix")
	file(WRITE "${_outside}/prefix/x" "x")
	set(_sym_stage "${_dep_dir}/${_id}.staging-${_token}-symlink")
	file(CREATE_LINK "${_outside}" "${_sym_stage}" SYMBOLIC)
	tau_expect_fatal("${_root}" "a symlinked staging root"
		"${CMAKE_COMMAND}" -P "${_child}" publish "${_prefix}" "demo"
		"${_id}" "${_sym_stage}")
	if(NOT EXISTS "${_outside}/prefix/x")
		tau_fail("a symlinked staging was moved")
	endif()

	# a final entry root that is a symlink is rejected by lookup
	tau_input_id(_sym_id "dep=demo\nkind=sym-entry")
	set(_sym_entry "${_dep_dir}/${_sym_id}")
	file(CREATE_LINK "${_outside}" "${_sym_entry}" SYMBOLIC)
	tau_expect_fatal("${_root}" "a symlinked final entry root"
		"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo"
		"${_sym_id}")

	# a dangling final entry symlink is a hard error, not a clean miss
	tau_input_id(_dangling_id "dep=demo\nkind=dangling-entry")
	set(_dangling_entry "${_dep_dir}/${_dangling_id}")
	file(CREATE_LINK "${_root}/dangling-target" "${_dangling_entry}" SYMBOLIC)
	tau_expect_fatal("${_root}" "a dangling final entry symlink"
		"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo"
		"${_dangling_id}")

	# a symlinked manifest is rejected
	tau_input_id(_msym_id "dep=demo\nkind=manifest-sym")
	set(_msym_entry "${_dep_dir}/${_msym_id}")
	file(MAKE_DIRECTORY "${_msym_entry}/prefix")
	file(WRITE "${_outside}/m.json" "{}")
	file(CREATE_LINK "${_outside}/m.json" "${_msym_entry}/manifest.json"
		SYMBOLIC)
	tau_expect_fatal("${_root}" "a symlinked manifest"
		"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo"
		"${_msym_id}")

	# a symlinked prefix root is rejected
	tau_input_id(_psym_id "dep=demo\nkind=prefix-sym")
	set(_psym_entry "${_dep_dir}/${_psym_id}")
	file(MAKE_DIRECTORY "${_psym_entry}")
	file(WRITE "${_psym_entry}/manifest.json" "{}")
	file(CREATE_LINK "${_outside}" "${_psym_entry}/prefix" SYMBOLIC)
	tau_expect_fatal("${_root}" "a symlinked prefix root"
		"${CMAKE_COMMAND}" -P "${_child}" lookup "${_prefix}" "demo"
		"${_psym_id}")

	# the configured shared prefix itself may be a symlink
	set(_link_prefix "${_root}/shared-link")
	file(CREATE_LINK "${_prefix}" "${_link_prefix}" SYMBOLIC)
	tau_store_lookup("${_link_prefix}" "demo" "${_id}" _link_found _link_pfx)
	if(NOT _link_found)
		tau_fail("lookup through a symlinked shared prefix was a miss")
	endif()
endif()

# eviction keeps the newest 3 by last use and never removes an in-use entry
set(_evict_prefix "${_root}/evict-shared")
set(_evict_dep "${_evict_prefix}/store/evict")
file(MAKE_DIRECTORY "${_evict_dep}")
set(_evict_in_use "")
foreach(_rank 1 2 3 4 5)
	tau_input_id(_eid "dep=evict\nrank=${_rank}")
	set(_eentry "${_evict_dep}/${_eid}")
	file(MAKE_DIRECTORY "${_eentry}/prefix")
	file(WRITE "${_eentry}/prefix/f" "rank ${_rank}")
	tau_output_map(_emap "${_eentry}/prefix")
	tau_manifest_write("${_eentry}/manifest.json" "${_eid}"
		"dep=evict\nrank=${_rank}" "${_emap}")
	file(WRITE "${_eentry}/.last-used" "${_rank}\n")
	if(_rank EQUAL 1)
		set(_evict_in_use "${_eentry}")
	endif()
endforeach()
# a second dependency's in-use entries must not count toward the first's budget
set(_other_dep "${_evict_prefix}/store/other")
file(MAKE_DIRECTORY "${_other_dep}")
set(_other_in_use "")
foreach(_on 1 2)
	tau_input_id(_oid "dep=other\nn=${_on}")
	set(_oentry "${_other_dep}/${_oid}")
	file(MAKE_DIRECTORY "${_oentry}/prefix")
	file(WRITE "${_oentry}/prefix/f" "other ${_on}")
	tau_output_map(_omap "${_oentry}/prefix")
	tau_manifest_write("${_oentry}/manifest.json" "${_oid}"
		"dep=other\nn=${_on}" "${_omap}")
	file(WRITE "${_oentry}/.last-used" "${_on}\n")
	list(APPEND _other_in_use "${_oentry}")
endforeach()
tau_store_evict("${_evict_prefix}" 3 "${_evict_in_use}" ${_other_in_use})
file(GLOB _evict_left RELATIVE "${_evict_dep}" "${_evict_dep}/*")
set(_evict_count 0)
foreach(_e IN LISTS _evict_left)
	_tau_store_id_valid("${_e}" _evict_is_id)
	if(IS_DIRECTORY "${_evict_dep}/${_e}" AND _evict_is_id)
		math(EXPR _evict_count "${_evict_count} + 1")
	endif()
endforeach()
if(NOT _evict_count EQUAL 3)
	tau_fail("eviction kept ${_evict_count} entries, expected 3")
endif()
if(NOT IS_DIRECTORY "${_evict_in_use}")
	tau_fail("eviction removed the in-use entry")
endif()
tau_input_id(_evict_top "dep=evict\nrank=5")
tau_input_id(_evict_next "dep=evict\nrank=4")
tau_input_id(_evict_gone "dep=evict\nrank=2")
if(NOT IS_DIRECTORY "${_evict_dep}/${_evict_top}"
		OR NOT IS_DIRECTORY "${_evict_dep}/${_evict_next}")
	tau_fail("eviction dropped an entry newer than the in-use one")
endif()
if(IS_DIRECTORY "${_evict_dep}/${_evict_gone}")
	tau_fail("eviction kept an entry beyond the newest 3")
endif()

# Write a complete evict test entry of <dep> under <prefix> with the fields
# <fields> and last use <used>, and set <out> to its directory.
function(tau_evict_entry out prefix dep fields used)
	tau_input_id(_id "dep=${dep}\n${fields}")
	set(_entry "${prefix}/store/${dep}/${_id}")
	file(MAKE_DIRECTORY "${_entry}/prefix")
	file(WRITE "${_entry}/prefix/f" "${fields}")
	tau_output_map(_map "${_entry}/prefix")
	tau_manifest_write("${_entry}/manifest.json" "${_id}"
		"dep=${dep}\n${fields}" "${_map}")
	file(WRITE "${_entry}/.last-used" "${used}\n")
	set(${out} "${_entry}" PARENT_SCOPE)
endfunction()

# eviction keeps the newest <keep> entries of each variant: two targets with 3
# entries each and keep 2 keep the newest 2 of each target
set(_var_prefix "${_root}/evict-variant")
foreach(_rank 1 2 3)
	foreach(_target linux-x86_64 wasm32-emscripten)
		# the targets interleave in last use, so one global rank would mix them
		if(_target STREQUAL "linux-x86_64")
			math(EXPR _used "${_rank} * 2")
		else()
			math(EXPR _used "${_rank} * 2 + 1")
		endif()
		tau_evict_entry(_ventry "${_var_prefix}" variant
			"target=${_target}\ncompiler_id=Clang\ncxxflags=-O3\nrank=${_rank}"
			"${_used}")
		set(_var_${_target}_${_rank} "${_ventry}")
	endforeach()
endforeach()
tau_store_evict("${_var_prefix}" 2)
foreach(_target linux-x86_64 wasm32-emscripten)
	if(NOT IS_DIRECTORY "${_var_${_target}_3}"
			OR NOT IS_DIRECTORY "${_var_${_target}_2}")
		tau_fail("eviction dropped one of the newest 2 ${_target} entries")
	endif()
	if(IS_DIRECTORY "${_var_${_target}_1}")
		tau_fail("eviction kept a third ${_target} entry with keep 2")
	endif()
endforeach()

# an in-use entry counts toward its own variant only: it neither protects nor
# evicts an entry of another target
set(_cross_prefix "${_root}/evict-cross")
tau_evict_entry(_cross_a1 "${_cross_prefix}" cross
	"target=linux-x86_64\ncompiler_id=Clang\ncxxflags=-O3\nn=1" 1)
tau_evict_entry(_cross_a2 "${_cross_prefix}" cross
	"target=linux-x86_64\ncompiler_id=Clang\ncxxflags=-O3\nn=2" 2)
tau_evict_entry(_cross_a3 "${_cross_prefix}" cross
	"target=linux-x86_64\ncompiler_id=Clang\ncxxflags=-O3\nn=3" 3)
tau_evict_entry(_cross_b1 "${_cross_prefix}" cross
	"target=windows-x86_64-mingw\ncompiler_id=GNU\ncxxflags=-O2\nn=1" 4)
tau_evict_entry(_cross_b2 "${_cross_prefix}" cross
	"target=windows-x86_64-mingw\ncompiler_id=GNU\ncxxflags=-O2\nn=2" 5)
tau_evict_entry(_cross_b3 "${_cross_prefix}" cross
	"target=windows-x86_64-mingw\ncompiler_id=GNU\ncxxflags=-O2\nn=3" 6)
# an entry whose manifest does not parse is skipped, not removed
tau_evict_entry(_cross_bad "${_cross_prefix}" cross "n=bad" 0)
file(WRITE "${_cross_bad}/manifest.json" "not json")
tau_store_evict("${_cross_prefix}" 2 "${_cross_a1}")
if(NOT IS_DIRECTORY "${_cross_a1}")
	tau_fail("eviction removed the in-use entry of its variant")
endif()
if(NOT IS_DIRECTORY "${_cross_a3}" OR IS_DIRECTORY "${_cross_a2}")
	tau_fail("the in-use entry did not count toward its own variant")
endif()
if(NOT IS_DIRECTORY "${_cross_b3}" OR NOT IS_DIRECTORY "${_cross_b2}")
	tau_fail("an in-use entry of another target evicted a newest entry")
endif()
if(IS_DIRECTORY "${_cross_b1}")
	tau_fail("an in-use entry of another target protected an old entry")
endif()
if(NOT IS_DIRECTORY "${_cross_bad}")
	tau_fail("eviction removed an entry whose manifest does not parse")
endif()

# Only the parent is a root, so the new child cannot rely on its old rank.
set(_child_prefix "${_root}/evict-child")
tau_evict_entry(_old_child_1 "${_child_prefix}" boost_headers
	"target=linux-x86_64\nrank=1" 1)
tau_evict_entry(_old_child_2 "${_child_prefix}" boost_headers
	"target=linux-x86_64\nrank=2" 2)
tau_evict_entry(_new_child "${_child_prefix}" boost_headers
	"target=linux-x86_64\nrank=3" 0)
file(REMOVE "${_new_child}/.last-used")
file(WRITE "${_new_child}.log" "child log\n")
get_filename_component(_new_child_id "${_new_child}" NAME)
tau_evict_entry(_child_parent "${_child_prefix}" parent
	"boost_headers_package_id=${_new_child_id}" 1)
tau_store_evict("${_child_prefix}" 2 "${_child_parent}")
if(NOT IS_DIRECTORY "${_new_child}" OR NOT EXISTS "${_new_child}.log")
	tau_fail("eviction removed the parent's new child or its log")
endif()
if(IS_DIRECTORY "${_old_child_1}" OR NOT IS_DIRECTORY "${_old_child_2}")
	tau_fail("the protected child did not count toward its retention budget")
endif()
file(READ "${_new_child}/.last-used" _used)
if(NOT _used MATCHES "^[0-9]+\n$")
	tau_fail("the protected child has no epoch-seconds use marker")
endif()
string(STRIP "${_used}" _used)
if(_used LESS 1)
	tau_fail("the protected child's use marker is not positive")
endif()

# Shared children consume one retention slot, even with repeated roots.
tau_evict_entry(_old_child_1 "${_child_prefix}" boost_headers
	"target=linux-x86_64\nrank=1" 1)
tau_evict_entry(_other_parent "${_child_prefix}" parent
	"boost_headers_package_id=${_new_child_id}\nn=other" 1)
tau_store_evict("${_child_prefix}" 2
	"${_child_parent}" "${_other_parent}" "${_child_parent}")
if(NOT IS_DIRECTORY "${_new_child}" OR IS_DIRECTORY "${_old_child_1}"
		OR NOT IS_DIRECTORY "${_old_child_2}")
	tau_fail("shared child protection counted an entry more than once")
endif()

# Missing or empty references must not pin an unrelated package.
set(_no_child_prefix "${_root}/evict-no-child")
tau_evict_entry(_no_child_parent "${_no_child_prefix}" parent
	"target=wasm32-emscripten" 1)
tau_evict_entry(_empty_parent "${_no_child_prefix}" parent
	"target=wasm32-emscripten\nboost_headers_package_id=" 1)
tau_input_id(_missing_id "dep=absent\nsource=missing")
tau_evict_entry(_missing_parent "${_no_child_prefix}" parent
	"target=wasm32-emscripten\ncvc5_package_id=${_missing_id}" 1)
tau_evict_entry(_unused_child "${_no_child_prefix}" boost_headers "n=old" 0)
file(REMOVE "${_unused_child}/.last-used")
tau_evict_entry(_kept_child "${_no_child_prefix}" boost_headers "n=new" 10)
tau_store_evict("${_no_child_prefix}" 1
	"${_no_child_parent}" "${_empty_parent}" "${_missing_parent}")
if(IS_DIRECTORY "${_unused_child}" OR NOT IS_DIRECTORY "${_kept_child}")
	tau_fail("an absent child reference changed unrelated retention")
endif()
foreach(_entry "${_no_child_parent}" "${_empty_parent}" "${_missing_parent}")
	if(NOT IS_DIRECTORY "${_entry}")
		tau_fail("eviction removed an in-use parent without a present child")
	endif()
endforeach()
file(GLOB _missing_entries "${_no_child_prefix}/store/*/${_missing_id}")
if(_missing_entries)
	tau_fail("eviction created an entry for a missing child")
endif()

# Large ranks make protection independent of timestamp refreshes.
set(_chain_prefix "${_root}/evict-chain")
tau_evict_entry(_leaf "${_chain_prefix}" unordered_dense "n=leaf" 0)
get_filename_component(_leaf_id "${_leaf}" NAME)
tau_evict_entry(_middle "${_chain_prefix}" ftxui
	"unordered_dense_package_id=${_leaf_id}" 0)
get_filename_component(_middle_id "${_middle}" NAME)
tau_evict_entry(_chain_parent "${_chain_prefix}" parent
	"ftxui_package_id=${_middle_id}" 1)
foreach(_dep ftxui unordered_dense)
	tau_evict_entry(_old "${_chain_prefix}" "${_dep}" "n=old" 9999999999)
	set(_chain_old_${_dep} "${_old}")
endforeach()
tau_store_evict("${_chain_prefix}" 1 "${_chain_parent}")
foreach(_entry "${_middle}" "${_leaf}")
	if(NOT IS_DIRECTORY "${_entry}" OR NOT EXISTS "${_entry}/.last-used")
		tau_fail("eviction removed or did not mark a transitive child")
	endif()
endforeach()
if(IS_DIRECTORY "${_chain_old_ftxui}"
		OR IS_DIRECTORY "${_chain_old_unordered_dense}")
	tau_fail("a transitive child did not count toward its retention budget")
endif()

# Synthetic edges exercise a cycle without requiring hash fixed points.
file(READ "${_leaf}/manifest.json" _cycle_json)
_tau_manifest_json_string("${_middle_id}" _cycle_literal)
string(JSON _cycle_json SET "${_cycle_json}"
	fields ftxui_package_id "${_cycle_literal}")
file(WRITE "${_leaf}/manifest.json" "${_cycle_json}\n")
file(REMOVE "${_middle}/.last-used" "${_leaf}/.last-used")
foreach(_dep ftxui unordered_dense)
	tau_evict_entry(_old "${_chain_prefix}" "${_dep}" "n=old" 9999999999)
endforeach()
tau_store_evict("${_chain_prefix}" 1 "${_chain_parent}")
foreach(_entry "${_middle}" "${_leaf}")
	if(NOT IS_DIRECTORY "${_entry}" OR NOT EXISTS "${_entry}/.last-used")
		tau_fail("eviction did not preserve and mark a cyclic child graph")
	endif()
endforeach()

# The child id, not the field stem, identifies the dependency folder.
set(_alias_prefix "${_root}/evict-alias")
tau_evict_entry(_alias_child "${_alias_prefix}" parser-sdk "n=child" 0)
get_filename_component(_alias_id "${_alias_child}" NAME)
tau_evict_entry(_alias_old "${_alias_prefix}" parser-sdk "n=old" 9999999999)
tau_evict_entry(_alias_parent "${_alias_prefix}" parent
	"parser_sdk_package_id=${_alias_id}" 1)
tau_store_evict("${_alias_prefix}" 1 "${_alias_parent}")
if(NOT IS_DIRECTORY "${_alias_child}" OR IS_DIRECTORY "${_alias_old}")
	tau_fail("a child field did not protect its differently named dependency")
endif()

# An ambiguous id must fail before eviction can remove an entry.
set(_duplicate_prefix "${_root}/evict-duplicate")
tau_evict_entry(_duplicate_child "${_duplicate_prefix}" first "n=child" 0)
get_filename_component(_duplicate_id "${_duplicate_child}" NAME)
file(MAKE_DIRECTORY "${_duplicate_prefix}/store/second")
file(COPY "${_duplicate_child}" DESTINATION "${_duplicate_prefix}/store/second")
tau_evict_entry(_duplicate_parent "${_duplicate_prefix}" parent
	"boost_headers_package_id=${_duplicate_id}" 1)
file(WRITE "${_root}/duplicate-child.cmake"
	"include(\"${_module}\")\n"
	"tau_store_evict(\"${_duplicate_prefix}\" 1 \"${_duplicate_parent}\")\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -P "${_root}/duplicate-child.cmake"
	RESULT_VARIABLE _duplicate_rc OUTPUT_VARIABLE _duplicate_out
	ERROR_VARIABLE _duplicate_err)
if(_duplicate_rc EQUAL 0
		OR NOT _duplicate_err MATCHES "child input id is not unique")
	tau_fail("an ambiguous child id did not produce a store error")
endif()
set(_duplicate_copy "${_duplicate_prefix}/store/second/${_duplicate_id}")
if(NOT IS_DIRECTORY "${_duplicate_child}"
		OR NOT IS_DIRECTORY "${_duplicate_copy}")
	tau_fail("an ambiguous child id triggered an eviction")
endif()

# A lease. The old entry of two is out of a budget of 1, so only a lease keeps
# it. A second process holds the lease while this one evicts; the two meet
# through files, never through a fixed wait.
set(_lease_prefix "${_root}/evict-lease")
tau_evict_entry(_lease_old "${_lease_prefix}" lease "n=old" 1)
tau_evict_entry(_lease_new "${_lease_prefix}" lease "n=new" 2)
get_filename_component(_lease_id "${_lease_old}" NAME)
set(_lease_dir "${_lease_prefix}/store/lease")
set(_sync "${_root}/lease-sync")
file(MAKE_DIRECTORY "${_sync}")
# Waits until <file> exists, up to about 60 seconds.
file(WRITE "${_sync}/wait.cmake" "
macro(wait_for f)
	foreach(_i RANGE 1200)
		if(EXISTS \"\${f}\")
			break()
		endif()
		execute_process(COMMAND \"\${CMAKE_COMMAND}\" -E sleep 0.05)
	endforeach()
	if(NOT EXISTS \"\${f}\")
		message(FATAL_ERROR \"no \${f}\")
	endif()
endmacro()
")
file(WRITE "${_sync}/held.cmake"
	"include(\"${_sync}/wait.cmake\")\n"
	"file(WRITE \"${_sync}/ready\" \"\")\n"
	"wait_for(\"${_sync}/go\")\n")
file(WRITE "${_sync}/evictor.cmake"
	"include(\"${_sync}/wait.cmake\")\n"
	"include(\"${_module}\")\n"
	"wait_for(\"${_sync}/ready\")\n"
	"tau_store_evict(\"${_lease_prefix}\" 1)\n"
	"if(IS_DIRECTORY \"${_lease_old}\")\n"
	"	file(WRITE \"${_sync}/kept\" \"\")\n"
	"endif()\n"
	"file(WRITE \"${_sync}/go\" \"\")\n")
# the two commands of one execute_process run at the same time
execute_process(
	COMMAND "${CMAKE_COMMAND}" -P "${_module}" run-with-lease
		"${_lease_prefix}" "lease/${_lease_id}" --
		"${CMAKE_COMMAND}" -P "${_sync}/held.cmake"
	COMMAND "${CMAKE_COMMAND}" -P "${_sync}/evictor.cmake"
	RESULTS_VARIABLE _lease_rcs OUTPUT_VARIABLE _lease_out
	ERROR_VARIABLE _lease_err TIMEOUT 120)
if(NOT _lease_rcs STREQUAL "0;0")
	tau_fail("the lease run failed: ${_lease_rcs} ${_lease_err}")
endif()
if(NOT EXISTS "${_sync}/kept")
	tau_fail("eviction removed an entry with a live lease")
endif()
file(GLOB _lease_left "${_lease_dir}/${_lease_id}.lease-*")
if(_lease_left)
	tau_fail("run-with-lease left its lease file: ${_lease_left}")
endif()
tau_store_evict("${_lease_prefix}" 1)
if(IS_DIRECTORY "${_lease_old}" OR NOT IS_DIRECTORY "${_lease_new}")
	tau_fail("eviction kept an entry after its lease ended")
endif()

# A lease file that no process locks lost its holder: it blocks nothing, and
# eviction removes it.
set(_stale_prefix "${_root}/evict-stale")
tau_evict_entry(_stale_old "${_stale_prefix}" stale "n=old" 1)
tau_evict_entry(_stale_new "${_stale_prefix}" stale "n=new" 2)
get_filename_component(_stale_id "${_stale_old}" NAME)
set(_stale_lease "${_stale_prefix}/store/stale/${_stale_id}.lease-dead")
file(WRITE "${_stale_lease}" "")
tau_store_evict("${_stale_prefix}" 1)
if(IS_DIRECTORY "${_stale_old}")
	tau_fail("a stale lease blocked eviction")
endif()
if(EXISTS "${_stale_lease}")
	tau_fail("eviction kept a stale lease file")
endif()

# run-with-lease passes the output through and exits with the code of the
# command. CMake before 3.29 has no exit code of its own for a script.
file(WRITE "${_sync}/code.cmake"
	"message(\"lease output\")\n"
	"cmake_language(EXIT 3)\n")
file(WRITE "${_sync}/ok.cmake" "message(\"lease ok\")\n")
get_filename_component(_lease_new_id "${_lease_new}" NAME)
execute_process(COMMAND "${CMAKE_COMMAND}" -P "${_module}" run-with-lease
		"${_lease_prefix}" "lease/${_lease_new_id}" -- "${CMAKE_COMMAND}"
		-P "${_sync}/ok.cmake"
	RESULT_VARIABLE _code_rc OUTPUT_VARIABLE _code_out ERROR_VARIABLE _code_err)
if(NOT _code_rc EQUAL 0 OR NOT _code_err MATCHES "lease ok")
	tau_fail("run-with-lease did not run its command: ${_code_rc} ${_code_err}")
endif()
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
	execute_process(COMMAND "${CMAKE_COMMAND}" -P "${_module}" run-with-lease
			"${_lease_prefix}" "lease/${_lease_new_id}" -- "${CMAKE_COMMAND}"
			-P "${_sync}/code.cmake"
		RESULT_VARIABLE _code_rc OUTPUT_VARIABLE _code_out
		ERROR_VARIABLE _code_err)
	if(NOT _code_rc EQUAL 3 OR NOT _code_err MATCHES "lease output")
		tau_fail("run-with-lease did not exit with 3: ${_code_rc}")
	endif()
endif()
file(GLOB _lease_left "${_lease_dir}/${_lease_new_id}.lease-*")
if(_lease_left)
	tau_fail("run-with-lease left a lease file after its command")
endif()

# usage errors
tau_expect_fatal("${_root}" "run-with-lease without --"
	"${CMAKE_COMMAND}" -P "${_module}" run-with-lease "${_lease_prefix}"
	"lease/${_lease_new_id}" "${CMAKE_COMMAND}" -E true)
tau_expect_fatal("${_root}" "run-with-lease without a command"
	"${CMAKE_COMMAND}" -P "${_module}" run-with-lease "${_lease_prefix}"
	"lease/${_lease_new_id}" --)
tau_expect_fatal("${_root}" "run-with-lease of a missing entry"
	"${CMAKE_COMMAND}" -P "${_module}" run-with-lease "${_lease_prefix}"
	"lease/${_lease_id}" -- "${CMAKE_COMMAND}" -E true)
tau_expect_fatal("${_root}" "run-with-lease of an entry that is no <dep>/<id>"
	"${CMAKE_COMMAND}" -P "${_module}" run-with-lease "${_lease_prefix}"
	"${_lease_new_id}" -- "${CMAKE_COMMAND}" -E true)

# Each special argument must reach the command as one argument.
file(WRITE "${_sync}/semi.cmake" [=[
if(NOT CMAKE_ARGC EQUAL 7 OR NOT CMAKE_ARGV3 STREQUAL "a;b"
	OR NOT CMAKE_ARGV4 STREQUAL [[c\d]] OR NOT CMAKE_ARGV5 STREQUAL "x y"
	OR NOT CMAKE_ARGV6 STREQUAL "é ü")
	message(FATAL_ERROR "run-with-lease changed the command arguments")
endif()
]=])
execute_process(COMMAND "${CMAKE_COMMAND}" -P "${_module}" run-with-lease
		"${_lease_prefix}" "lease/${_lease_new_id}" -- "${CMAKE_COMMAND}"
		-P "${_sync}/semi.cmake" "a;b" "c\\d" "x y" "é ü"
	RESULT_VARIABLE _semi_rc ERROR_VARIABLE _semi_err)
if(NOT _semi_rc EQUAL 0)
	tau_fail("run-with-lease changed a command argument: ${_semi_rc} "
		"${_semi_err}")
endif()

# Caller variables must not become part of the child command.
file(WRITE "${_sync}/inherited.cmake"
	"set(_command \"${CMAKE_COMMAND};-E;false\")\n"
	"set(CMAKE_SCRIPT_MODE_FILE \"${_module}\")\n"
	"include(\"${_module}\")\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -P "${_sync}/inherited.cmake"
		run-with-lease "${_lease_prefix}" "lease/${_lease_new_id}" --
		"${CMAKE_COMMAND}" -P "${_sync}/ok.cmake"
	RESULT_VARIABLE _inherited_rc ERROR_VARIABLE _inherited_err)
if(NOT _inherited_rc EQUAL 0 OR NOT _inherited_err MATCHES "lease ok")
	tau_fail("run-with-lease used an inherited command: ${_inherited_rc} "
		"${_inherited_err}")
endif()

# Set <out> to the path of the root file of <tree> under <prefix>.
function(tau_root_file out prefix tree)
	get_filename_component(_real "${tree}" REALPATH)
	string(SHA256 _hash "${_real}")
	set(${out} "${prefix}/roots/${_hash}.json" PARENT_SCOPE)
endfunction()

# Two live roots in two trees: keep 1 still keeps both named entries.
set(_cross_prefix "${_root}/evict-cross-tree")
set(_cross_tree_a "${_root}/cross-a")
set(_cross_tree_b "${_root}/cross-b")
file(MAKE_DIRECTORY "${_cross_tree_a}" "${_cross_tree_b}")
file(WRITE "${_cross_tree_a}/CMakeCache.txt" "")
file(WRITE "${_cross_tree_b}/CMakeCache.txt" "")
tau_evict_entry(_cross_old "${_cross_prefix}" cross "n=old" 1)
tau_evict_entry(_cross_new "${_cross_prefix}" cross "n=new" 2)
tau_store_register_root("${_cross_prefix}" "${_cross_tree_a}" "${_cross_old}")
tau_store_register_root("${_cross_prefix}" "${_cross_tree_b}" "${_cross_new}")
tau_store_evict("${_cross_prefix}" 1)
if(NOT IS_DIRECTORY "${_cross_old}" OR NOT IS_DIRECTORY "${_cross_new}")
	tau_fail("eviction with keep 1 removed an entry that a live root names")
endif()

# A live root names an entry that has a dead lease file; the entry stays.
set(_rl_prefix "${_root}/evict-root-dead-lease")
set(_rl_tree "${_root}/tree-root-dead-lease")
file(MAKE_DIRECTORY "${_rl_tree}")
file(WRITE "${_rl_tree}/CMakeCache.txt" "")
tau_evict_entry(_rl_old "${_rl_prefix}" rl "n=old" 1)
tau_evict_entry(_rl_new "${_rl_prefix}" rl "n=new" 2)
get_filename_component(_rl_id "${_rl_old}" NAME)
file(WRITE "${_rl_prefix}/store/rl/${_rl_id}.lease-dead" "")
tau_store_register_root("${_rl_prefix}" "${_rl_tree}" "${_rl_old}")
tau_store_evict("${_rl_prefix}" 1)
if(NOT IS_DIRECTORY "${_rl_old}")
	tau_fail("eviction removed an entry that a live root names")
endif()
if(IS_DIRECTORY "${_rl_new}")
	tau_fail("eviction with keep 1 kept an entry that no root names")
endif()
if(NOT EXISTS "${_rl_prefix}/store/rl/${_rl_id}.lease-dead")
	tau_fail("eviction removed a dead lease file on a root entry")
endif()

# A locked lease and a live root protect two different entries at once.
set(_mix_prefix "${_root}/evict-root-lease-mix")
set(_mix_tree "${_root}/tree-root-lease-mix")
file(MAKE_DIRECTORY "${_mix_tree}")
file(WRITE "${_mix_tree}/CMakeCache.txt" "")
tau_evict_entry(_mix_leased "${_mix_prefix}" mix "n=leased" 2)
tau_evict_entry(_mix_rooted "${_mix_prefix}" mix "n=rooted" 1)
get_filename_component(_mix_lease_id "${_mix_leased}" NAME)
tau_store_register_root("${_mix_prefix}" "${_mix_tree}" "${_mix_rooted}")
file(WRITE "${_sync}/mix-held.cmake"
	"include(\"${_sync}/wait.cmake\")\n"
	"file(WRITE \"${_sync}/mix-ready\" \"\")\n"
	"wait_for(\"${_sync}/mix-go\")\n")
file(WRITE "${_sync}/mix-evictor.cmake"
	"include(\"${_sync}/wait.cmake\")\n"
	"include(\"${_module}\")\n"
	"wait_for(\"${_sync}/mix-ready\")\n"
	"tau_store_evict(\"${_mix_prefix}\" 1)\n"
	"if(IS_DIRECTORY \"${_mix_leased}\" AND IS_DIRECTORY \"${_mix_rooted}\")\n"
	"	file(WRITE \"${_sync}/mix-kept\" \"\")\n"
	"endif()\n"
	"file(WRITE \"${_sync}/mix-go\" \"\")\n")
execute_process(
	COMMAND "${CMAKE_COMMAND}" -P "${_module}" run-with-lease
		"${_mix_prefix}" "mix/${_mix_lease_id}" --
		"${CMAKE_COMMAND}" -P "${_sync}/mix-held.cmake"
	COMMAND "${CMAKE_COMMAND}" -P "${_sync}/mix-evictor.cmake"
	RESULTS_VARIABLE _mix_rcs OUTPUT_VARIABLE _mix_out
	ERROR_VARIABLE _mix_err TIMEOUT 120)
if(NOT _mix_rcs STREQUAL "0;0")
	tau_fail("the root and lease mix run failed: ${_mix_rcs} ${_mix_err}")
endif()
if(NOT EXISTS "${_sync}/mix-kept")
	tau_fail("eviction removed an entry with a live lease or a live root")
endif()

# A live root of another tree protects its entry, also the oldest one, and the
# children of that entry. A dead root is removed and protects nothing. A tree
# in its first configure has CMakeFiles/ but no CMakeCache.txt, and is live.
set(_sr_prefix "${_root}/evict-roots")
set(_sr_live "${_root}/tree-live")
set(_sr_dead "${_root}/tree-dead")
set(_sr_conf "${_root}/tree-configuring")
file(MAKE_DIRECTORY "${_sr_live}" "${_sr_dead}" "${_sr_conf}/CMakeFiles")
file(WRITE "${_sr_live}/CMakeCache.txt" "")
tau_evict_entry(_sr_child "${_sr_prefix}" boost "n=child" 1)
get_filename_component(_sr_child_id "${_sr_child}" NAME)
tau_evict_entry(_sr_child_older "${_sr_prefix}" boost "n=older" 0)
tau_evict_entry(_sr_child_newer "${_sr_prefix}" boost "n=newer" 5)
tau_evict_entry(_sr_old "${_sr_prefix}" cvc5
	"n=old\nboost_package_id=${_sr_child_id}" 1)
tau_evict_entry(_sr_mid "${_sr_prefix}" cvc5 "n=mid" 2)
tau_evict_entry(_sr_new "${_sr_prefix}" cvc5 "n=new" 3)
tau_evict_entry(_sr_conf_old "${_sr_prefix}" spot "n=old" 1)
tau_evict_entry(_sr_conf_a "${_sr_prefix}" spot "n=a" 2)
tau_evict_entry(_sr_conf_b "${_sr_prefix}" spot "n=b" 3)
tau_store_register_root("${_sr_prefix}" "${_sr_live}" "${_sr_old}")
tau_store_register_root("${_sr_prefix}" "${_sr_dead}" "${_sr_mid}")
tau_store_register_root("${_sr_prefix}" "${_sr_conf}" "${_sr_conf_old}")
tau_root_file(_sr_live_root "${_sr_prefix}" "${_sr_live}")
tau_root_file(_sr_dead_root "${_sr_prefix}" "${_sr_dead}")
tau_root_file(_sr_conf_root "${_sr_prefix}" "${_sr_conf}")
if(NOT EXISTS "${_sr_live_root}" OR NOT EXISTS "${_sr_dead_root}")
	tau_fail("tau_store_register_root wrote no root file")
endif()
tau_store_evict("${_sr_prefix}" 2)
if(NOT IS_DIRECTORY "${_sr_old}")
	tau_fail("eviction removed the oldest entry of a live root")
endif()
if(NOT EXISTS "${_sr_live_root}")
	tau_fail("eviction removed a live root")
endif()
if(NOT IS_DIRECTORY "${_sr_new}" OR IS_DIRECTORY "${_sr_mid}")
	tau_fail("a dead root protected its entry, or a live root entry did not "
		"count toward its budget")
endif()
if(EXISTS "${_sr_dead_root}")
	tau_fail("eviction kept a root whose build dir is gone")
endif()
if(NOT IS_DIRECTORY "${_sr_child}" OR NOT IS_DIRECTORY "${_sr_child_newer}"
		OR IS_DIRECTORY "${_sr_child_older}")
	tau_fail("a live root did not protect the child of its entry")
endif()
if(NOT EXISTS "${_sr_conf_root}" OR NOT IS_DIRECTORY "${_sr_conf_old}"
		OR NOT IS_DIRECTORY "${_sr_conf_b}" OR IS_DIRECTORY "${_sr_conf_a}")
	tau_fail("a tree in its first configure did not count as live")
endif()

# A root file that does not parse protects nothing, stays, and gives a warning,
# and the eviction goes on.
set(_bad_prefix "${_root}/evict-bad-root")
tau_evict_entry(_bad_old "${_bad_prefix}" ftxui "n=old" 1)
tau_evict_entry(_bad_a "${_bad_prefix}" ftxui "n=a" 2)
tau_evict_entry(_bad_b "${_bad_prefix}" ftxui "n=b" 3)
string(SHA256 _bad_hash_1 "bad root 1")
string(SHA256 _bad_hash_2 "bad root 2")
set(_bad_root_1 "${_bad_prefix}/roots/${_bad_hash_1}.json")
set(_bad_root_2 "${_bad_prefix}/roots/${_bad_hash_2}.json")
file(WRITE "${_bad_root_1}" "not json")
file(WRITE "${_bad_root_2}"
	"{\"build_dir\": \"${_sr_live}\", \"entries\": \"${_bad_old}\"}\n")
file(WRITE "${_root}/bad-root-child.cmake"
	"include(\"${_module}\")\n"
	"tau_store_evict(\"${_bad_prefix}\" 2)\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -P "${_root}/bad-root-child.cmake"
	RESULT_VARIABLE _bad_rc OUTPUT_VARIABLE _bad_out ERROR_VARIABLE _bad_err)
if(NOT _bad_rc EQUAL 0)
	tau_fail("a bad root file stopped the eviction: ${_bad_err}")
endif()
if(NOT _bad_err MATCHES "root file does not parse")
	tau_fail("a bad root file gave no warning")
endif()
if(IS_DIRECTORY "${_bad_old}" OR NOT IS_DIRECTORY "${_bad_a}"
		OR NOT IS_DIRECTORY "${_bad_b}")
	tau_fail("a bad root file protected an entry")
endif()
if(NOT EXISTS "${_bad_root_1}" OR NOT EXISTS "${_bad_root_2}")
	tau_fail("eviction removed a root file that does not parse")
endif()

# The hand script writes a root that eviction reads, and a new registration of
# the same tree replaces its entries.
set(_hand_prefix "${_root}/evict-hand-root")
tau_evict_entry(_hand_old "${_hand_prefix}" cvc5 "n=old" 1)
tau_evict_entry(_hand_new "${_hand_prefix}" cvc5 "n=new" 2)
get_filename_component(_module_dir "${_module}" DIRECTORY)
execute_process(COMMAND "${CMAKE_COMMAND}" "-DPREFIX=${_hand_prefix}"
		"-DBUILD_DIR=${_sr_live}" "-DENTRIES=${_hand_old}"
		-P "${_module_dir}/tau-store-root.cmake"
	RESULT_VARIABLE _hand_rc OUTPUT_VARIABLE _hand_out ERROR_VARIABLE _hand_err)
if(NOT _hand_rc EQUAL 0)
	tau_fail("the hand root script failed: ${_hand_err}")
endif()
tau_root_file(_hand_root "${_hand_prefix}" "${_sr_live}")
_tau_store_read_root("${_hand_root}" _hand_dir _hand_entries _hand_ok)
get_filename_component(_sr_live_real "${_sr_live}" REALPATH)
if(NOT _hand_ok OR NOT _hand_dir STREQUAL "${_sr_live_real}"
		OR NOT _hand_entries STREQUAL "${_hand_old}")
	tau_fail("the hand root script wrote a wrong root file")
endif()
tau_store_evict("${_hand_prefix}" 1)
if(NOT IS_DIRECTORY "${_hand_old}" OR IS_DIRECTORY "${_hand_new}")
	tau_fail("eviction did not keep the entry of a hand root")
endif()
tau_evict_entry(_hand_next "${_hand_prefix}" cvc5 "n=next" 3)
tau_store_register_root("${_hand_prefix}" "${_sr_live}" "${_hand_next}")
tau_store_evict("${_hand_prefix}" 1)
if(IS_DIRECTORY "${_hand_old}" OR NOT IS_DIRECTORY "${_hand_next}")
	tau_fail("a new registration did not replace the entries of its tree")
endif()
tau_expect_fatal("${_root}" "the hand root script without entries"
	"${CMAKE_COMMAND}" "-DPREFIX=${_hand_prefix}" "-DBUILD_DIR=${_sr_live}"
	-P "${_module_dir}/tau-store-root.cmake")

if(UNIX)
	# A root that names the store through a symlinked prefix still protects.
	set(_link_root_prefix "${_root}/evict-link-root")
	tau_evict_entry(_link_old "${_link_root_prefix}" cvc5 "n=old" 1)
	tau_evict_entry(_link_new "${_link_root_prefix}" cvc5 "n=new" 2)
	get_filename_component(_link_old_id "${_link_old}" NAME)
	file(CREATE_LINK "${_link_root_prefix}" "${_root}/evict-link-alias"
		SYMBOLIC)
	tau_store_register_root("${_root}/evict-link-alias" "${_sr_live}"
		"${_root}/evict-link-alias/store/cvc5/${_link_old_id}")
	tau_store_evict("${_link_root_prefix}" 1)
	if(NOT IS_DIRECTORY "${_link_old}" OR IS_DIRECTORY "${_link_new}")
		tau_fail("a root through a symlinked prefix did not protect its entry")
	endif()
endif()

# remove only the random scratch content this self-check created
file(REMOVE_RECURSE "${_root}")
