# cmake/tau-store.cmake
#
# The LOCAL dependency store primitive. It is pure CMake. Dependency builders
# call it through cmake -P script mode (lookup, publish, staging) and through
# tau_store_use and tau_store_evict during configure.
#
# Layout, under an explicit shared prefix:
#
#   <prefix>/store/<dep>/<input-id>/manifest.json
#   <prefix>/store/<dep>/<input-id>/prefix/
#   <prefix>/store/<dep>/<input-id>.lock
#   <prefix>/store/<dep>/<input-id>.claim/owner
#   <prefix>/store/<dep>/<input-id>.lease-<token>
#   <prefix>/roots/<sha256 of the build dir>.json
#
# The prefix is a function argument, not an environment read. Nothing here
# touches $HOME or ~/.tau.
#
# Lookup returns a clean miss for an absent entry. An entry that exists but is
# partial, malformed, or digest-invalid is a hard error, never a miss and never
# a fallback. A valid entry is a hit and returns its prefix directory.
#
# Publication takes a fully prepared staging entry that is a sibling of the
# final entry, under the same dependency directory, so the final rename is a
# same-filesystem operation. The staging manifest is verified before the
# rename, the input id is locked, and the entry is moved into place with
# file(RENAME). A partial final entry is never visible.
#
# If a valid final entry already exists under the lock, it must describe the
# same artifact as the staging manifest: the build-affecting fields and output
# digests must match, while a provenance-only difference is accepted. On a match
# the existing entry is returned and left untouched. On a mismatch the call is a
# hard error, so one input id is never re-tagged with different artifact bytes.
#
# Usage:
#   include(tau-store)
#     tau_store_entry(<out> <prefix> <dep> <input-id>)
#     tau_store_prefix(<out> <prefix> <dep> <input-id>)
#     tau_store_lookup(<prefix> <dep> <input-id> <out-found> <out-prefix>)
#     tau_store_publish(<out-prefix> <prefix> <dep> <input-id> <staging>
#       [<claim owner text>])

# Eviction keeps each entry that a registered build tree names:
#     tau_store_register_root(<prefix> <build-dir> <entry>...)
#     tau_store_evict(<prefix> <keep> <entry>...)

if(CMAKE_VERSION VERSION_LESS 3.22.1)
	message(FATAL_ERROR "tau-store requires CMake 3.22.1 or newer")
endif()

include_guard(GLOBAL)

# Functions record the policies in effect where they are defined, so the
# functions below need a current policy under `cmake -P` and under include(),
# while the file that includes this module keeps its own.
cmake_policy(PUSH)
cmake_policy(VERSION 3.10...3.31)

if(NOT COMMAND tau_manifest_verify)
	include("${CMAKE_CURRENT_LIST_DIR}/tau-manifest.cmake")
endif()

# A dependency id is one safe path component.
function(_tau_store_check_component name what)
	set(_n "${name}")
	if(_n STREQUAL "")
		message(FATAL_ERROR "tau-store: empty ${what}")
	endif()
	if(_n MATCHES "/" OR _n MATCHES "\\\\" OR _n MATCHES ";"
			OR _n MATCHES ":")
		message(FATAL_ERROR
			"tau-store: ${what} is not one path component: '${_n}'")
	endif()
	if(_n STREQUAL "." OR _n STREQUAL "..")
		message(FATAL_ERROR "tau-store: ${what} is not a usable name: '${_n}'")
	endif()
endfunction()

# An input id is exactly 64 lowercase hex characters.
function(_tau_store_check_id input_id)
	_tau_store_id_valid("${input_id}" _ok)
	if(NOT _ok)
		message(FATAL_ERROR
			"tau-store: input id is not 64 lowercase hex characters: "
			"'${input_id}'")
	endif()
endfunction()

# True when a store directory name is a well-formed input id. CMake's regex has
# no {n} repetition, so the length is checked separately.
function(_tau_store_id_valid name out)
	set(_ok FALSE)
	if(name MATCHES "^[0-9a-f]+$")
		string(LENGTH "${name}" _len)
		if(_len EQUAL 64)
			set(_ok TRUE)
		endif()
	endif()
	set(${out} "${_ok}" PARENT_SCOPE)
endfunction()

# A symlinked staging root, entry root, manifest, or prefix root is rejected. A
# symlink inside a package prefix is package content and is not this module's
# concern.
function(_tau_store_reject_symlink path what)
	if(IS_SYMLINK "${path}")
		message(FATAL_ERROR
			"tau-store: ${what} is a symbolic link: '${path}'")
	endif()
endfunction()

function(tau_store_entry out prefix dep input_id)
	_tau_store_check_component("${dep}" "dep")
	_tau_store_check_id("${input_id}")
	get_filename_component(_prefix "${prefix}" ABSOLUTE)
	set(${out} "${_prefix}/store/${dep}/${input_id}" PARENT_SCOPE)
endfunction()

function(tau_store_prefix out prefix dep input_id)
	tau_store_entry(_entry "${prefix}" "${dep}" "${input_id}")
	set(${out} "${_entry}/prefix" PARENT_SCOPE)
endfunction()

# Look up one entry. On a hit, set <out-found> to TRUE and <out-prefix> to the
# entry prefix. On a miss, set <out-found> to FALSE. A partial, malformed, or
# digest-invalid entry is a hard error.
function(tau_store_lookup prefix dep input_id out_found out_prefix)
	tau_store_entry(_entry "${prefix}" "${dep}" "${input_id}")
	# EXISTS follows a symlink, so a dangling entry link would read as a miss.
	_tau_store_reject_symlink("${_entry}" "entry")
	if(NOT EXISTS "${_entry}")
		set(${out_found} FALSE PARENT_SCOPE)
		set(${out_prefix} "" PARENT_SCOPE)
		return()
	endif()
	if(NOT IS_DIRECTORY "${_entry}")
		message(FATAL_ERROR
			"tau-store: entry is not a directory: '${_entry}'")
	endif()
	_tau_store_reject_symlink("${_entry}/manifest.json" "entry manifest")
	if(NOT EXISTS "${_entry}/manifest.json")
		message(FATAL_ERROR
			"tau-store: partial entry, manifest.json missing: '${_entry}'")
	endif()
	_tau_store_reject_symlink("${_entry}/prefix" "entry prefix")
	if(NOT IS_DIRECTORY "${_entry}/prefix")
		message(FATAL_ERROR
			"tau-store: partial entry, prefix/ missing: '${_entry}'")
	endif()
	tau_manifest_verify("${_entry}/manifest.json" "${_entry}/prefix"
		"${input_id}")
	set(${out_found} TRUE PARENT_SCOPE)
	set(${out_prefix} "${_entry}/prefix" PARENT_SCOPE)
endfunction()

# Require an existing final entry to be complete, non-symlinked, and to agree
# with the staging manifest bytes and digests. Sets <out-prefix> on agreement.
# A partial entry, a symlink, a manifest mismatch, or a digest mismatch is a
# hard error.
function(_tau_store_existing_prefix entry input_id staging out_prefix)
	_tau_store_reject_symlink("${entry}" "entry")
	if(NOT EXISTS "${entry}/manifest.json"
			OR NOT IS_DIRECTORY "${entry}/prefix")
		message(FATAL_ERROR "tau-store: existing entry is partial: '${entry}'")
	endif()
	_tau_store_reject_symlink("${entry}/manifest.json" "entry manifest")
	_tau_store_reject_symlink("${entry}/prefix" "entry prefix")
	# Compare what the two manifests say the artifact is (build-affecting fields
	# and output digests), not the raw manifest bytes: a provenance-only writer
	# change must not turn into a spurious conflict, while an id that maps to
	# different artifact bytes stays a hard error.
	tau_manifest_same_artifact("${entry}/manifest.json"
		"${staging}/manifest.json" _same_artifact)
	if(NOT _same_artifact)
		message(FATAL_ERROR "tau-store: input id '${input_id}' already exists "
			"with different artifact bytes")
	endif()
	tau_manifest_verify("${entry}/manifest.json" "${entry}/prefix"
		"${input_id}")
	set(${out_prefix} "${entry}/prefix" PARENT_SCOPE)
endfunction()

# Publish a fully prepared staging entry. The staging directory must be a
# sibling of the final entry, under the same dependency directory, and its name
# must start with "<input-id>.staging". With a claim owner text, the claim
# owner file must hold that text under the lock, else nothing is published.
function(tau_store_publish out_prefix prefix dep input_id staging)
	tau_store_entry(_entry "${prefix}" "${dep}" "${input_id}")
	get_filename_component(_entry "${_entry}" ABSOLUTE)
	get_filename_component(_dep_dir "${_entry}" DIRECTORY)
	get_filename_component(_staging "${staging}" ABSOLUTE)
	if(NOT IS_DIRECTORY "${_staging}")
		message(FATAL_ERROR
			"tau-store: staging is not a directory: '${staging}'")
	endif()
	get_filename_component(_staging_parent "${_staging}" DIRECTORY)
	get_filename_component(_staging_name "${_staging}" NAME)
	_tau_store_reject_symlink("${_staging}" "staging")
	get_filename_component(_staging_parent_real "${_staging_parent}" REALPATH)
	get_filename_component(_dep_dir_real "${_dep_dir}" REALPATH)
	if(NOT _staging_parent_real STREQUAL "${_dep_dir_real}")
		message(FATAL_ERROR "tau-store: staging is not a sibling of the final "
			"entry: '${_staging}' is not under '${_dep_dir}'")
	endif()
	if(NOT _staging_name MATCHES "^${input_id}\\.staging")
		message(FATAL_ERROR "tau-store: staging name must start with "
			"'${input_id}.staging': '${_staging_name}'")
	endif()
	_tau_store_reject_symlink("${_staging}/manifest.json" "staging manifest")
	_tau_store_reject_symlink("${_staging}/prefix" "staging prefix")
	if(NOT EXISTS "${_staging}/manifest.json"
			OR NOT IS_DIRECTORY "${_staging}/prefix")
		message(FATAL_ERROR "tau-store: staging is incomplete: '${_staging}'")
	endif()
	tau_manifest_verify("${_staging}/manifest.json" "${_staging}/prefix"
		"${input_id}")
	set(_lock "${_dep_dir}/${input_id}.lock")
	file(LOCK "${_lock}" RESULT_VARIABLE _lock_rc TIMEOUT 60)
	if(NOT _lock_rc EQUAL 0)
		message(FATAL_ERROR "tau-store: could not lock '${_lock}': "
			"${_lock_rc}")
	endif()
	# A take of the claim renames the claim folder under this lock, so no take
	# falls between this check and the rename of the staging folder.
	if(ARGC GREATER 5)
		set(_owner_file "${_dep_dir}/${input_id}.claim/owner")
		set(_owner_text "")
		if(EXISTS "${_owner_file}")
			file(READ "${_owner_file}" _owner_text)
			string(REGEX REPLACE "\n+$" "" _owner_text "${_owner_text}")
		endif()
		if(_owner_text STREQUAL "" OR NOT _owner_text STREQUAL "${ARGV5}")
			file(LOCK "${_lock}" RELEASE)
			message(FATAL_ERROR "tau-store: another run took the claim "
				"'${_dep_dir}/${input_id}.claim', nothing is published")
		endif()
	endif()
	if(EXISTS "${_entry}")
		_tau_store_existing_prefix("${_entry}" "${input_id}" "${_staging}"
			_existing_prefix)
		file(LOCK "${_lock}" RELEASE)
		set(${out_prefix} "${_existing_prefix}" PARENT_SCOPE)
		return()
	endif()
	file(RENAME "${_staging}" "${_entry}" RESULT _rename_rc NO_REPLACE)
	if(NOT _rename_rc EQUAL 0 AND NOT EXISTS "${_entry}")
		# The lock keeps other publishers out, and a rename never replaces a
		# non-empty directory, so a plain rename is safe where NO_REPLACE fails.
		file(RENAME "${_staging}" "${_entry}" RESULT _rename_rc)
	endif()
	if(NOT _rename_rc EQUAL 0)
		if(EXISTS "${_entry}")
			_tau_store_existing_prefix("${_entry}" "${input_id}"
				"${_staging}" _existing_prefix)
			file(LOCK "${_lock}" RELEASE)
			set(${out_prefix} "${_existing_prefix}" PARENT_SCOPE)
			return()
		endif()
		file(LOCK "${_lock}" RELEASE)
		message(FATAL_ERROR "tau-store: rename failed: ${_rename_rc}")
	endif()
	if(NOT EXISTS "${_entry}/manifest.json"
			OR NOT IS_DIRECTORY "${_entry}/prefix")
		file(LOCK "${_lock}" RELEASE)
		message(FATAL_ERROR "tau-store: publish did not produce a complete "
			"entry at '${_entry}'")
	endif()
	file(LOCK "${_lock}" RELEASE)
	set(${out_prefix} "${_entry}/prefix" PARENT_SCOPE)
endfunction()

# Record that an entry was used, so eviction keeps entries by last use. The
# marker sits beside the manifest, never inside the prefix a manifest verifies.
function(tau_store_use entry)
	if(IS_DIRECTORY "${entry}")
		string(TIMESTAMP _now "%s" UTC)
		file(WRITE "${entry}/.last-used" "${_now}\n")
	endif()
endfunction()

# The variant of an entry: a hash of its manifest fields target, compiler_id
# and cxxflags, where an absent field counts as empty. <out-ok> is false when
# the manifest does not parse.
function(_tau_store_variant entry out_key out_ok)
	set(${out_ok} FALSE PARENT_SCOPE)
	file(READ "${entry}/manifest.json" _json)
	string(JSON _type ERROR_VARIABLE _err TYPE "${_json}" "fields")
	if(_err OR NOT _type STREQUAL "OBJECT")
		return()
	endif()
	set(_variant "")
	foreach(_field target compiler_id cxxflags)
		string(JSON _value ERROR_VARIABLE _err GET "${_json}" "fields" "${_field}")
		if(_err)
			set(_value "")
		endif()
		string(APPEND _variant "${_field}=${_value}\n")
	endforeach()
	string(SHA256 _key "${_variant}")
	set(${out_key} "${_key}" PARENT_SCOPE)
	set(${out_ok} TRUE PARENT_SCOPE)
endfunction()

# True in <out> when an entry has a lease that a live process holds. A lease
# that is not locked lost its holder, so it is removed. The caller holds the
# lock of the entry, which a new lease also takes.
function(_tau_store_leased dep_dir input_id out)
	set(_leased FALSE)
	file(GLOB _leases "${dep_dir}/${input_id}.lease-*")
	foreach(_lease IN LISTS _leases)
		file(LOCK "${_lease}" RESULT_VARIABLE _rc TIMEOUT 0)
		if(_rc EQUAL 0)
			file(LOCK "${_lease}" RELEASE)
			file(REMOVE "${_lease}")
		else()
			set(_leased TRUE)
		endif()
	endforeach()
	set(${out} "${_leased}" PARENT_SCOPE)
endfunction()

# Record the entries a build tree links, so an eviction in another tree keeps
# them. Each tree has one root file, so a new registration replaces the
# entries the tree named before.
function(tau_store_register_root prefix build_dir)
	if("${build_dir}" STREQUAL "")
		message(FATAL_ERROR "tau-store: empty root build dir")
	endif()
	get_filename_component(_prefix "${prefix}" ABSOLUTE)
	get_filename_component(_dir "${build_dir}" REALPATH)
	string(SHA256 _hash "${_dir}")
	set(_base "${_prefix}/roots/${_hash}")
	_tau_manifest_json_string("${_dir}" _dir_literal)
	set(_items "")
	foreach(_entry IN LISTS ARGN)
		if(_entry STREQUAL "")
			continue()
		endif()
		get_filename_component(_entry "${_entry}" ABSOLUTE)
		_tau_manifest_json_string("${_entry}" _literal)
		list(APPEND _items "${_literal}")
	endforeach()
	list(REMOVE_DUPLICATES _items)
	set(_array "[]")
	if(_items)
		string(JOIN ",\n\t\t" _array ${_items})
		set(_array "[\n\t\t${_array}\n\t]")
	endif()
	set(_json "{\n\t\"build_dir\": ${_dir_literal},\n\t\"entries\": ${_array}\n}\n")
	file(MAKE_DIRECTORY "${_prefix}/roots")
	file(LOCK "${_base}.lock" RESULT_VARIABLE _lock_rc TIMEOUT 60)
	if(NOT _lock_rc EQUAL 0)
		message(FATAL_ERROR "tau-store: could not lock '${_base}.lock': "
			"${_lock_rc}")
	endif()
	string(RANDOM LENGTH 16 _token)
	set(_staging "${_base}.json.staging-${_token}")
	file(WRITE "${_staging}" "${_json}")
	file(RENAME "${_staging}" "${_base}.json" RESULT _rename_rc)
	if(NOT _rename_rc EQUAL 0)
		file(REMOVE "${_staging}")
		file(LOCK "${_base}.lock" RELEASE)
		message(FATAL_ERROR "tau-store: could not write root '${_base}.json': "
			"${_rename_rc}")
	endif()
	file(LOCK "${_base}.lock" RELEASE)
endfunction()

# Read a root file. <out-ok> is false when the file is not an object with an
# absolute "build_dir" string and an "entries" array of strings.
function(_tau_store_read_root root out_dir out_entries out_ok)
	set(${out_ok} FALSE PARENT_SCOPE)
	if(IS_DIRECTORY "${root}")
		return()
	endif()
	file(READ "${root}" _json)
	string(JSON _type ERROR_VARIABLE _err TYPE "${_json}" "build_dir")
	if(_err OR NOT _type STREQUAL "STRING")
		return()
	endif()
	string(JSON _dir GET "${_json}" "build_dir")
	if(NOT IS_ABSOLUTE "${_dir}")
		return()
	endif()
	string(JSON _type ERROR_VARIABLE _err TYPE "${_json}" "entries")
	if(_err OR NOT _type STREQUAL "ARRAY")
		return()
	endif()
	string(JSON _count LENGTH "${_json}" "entries")
	set(_entries "")
	if(_count GREATER 0)
		math(EXPR _last "${_count} - 1")
		foreach(_i RANGE 0 ${_last})
			string(JSON _type TYPE "${_json}" "entries" ${_i})
			if(NOT _type STREQUAL "STRING")
				return()
			endif()
			string(JSON _entry GET "${_json}" "entries" ${_i})
			list(APPEND _entries "${_entry}")
		endforeach()
	endif()
	set(${out_dir} "${_dir}" PARENT_SCOPE)
	set(${out_entries} "${_entries}" PARENT_SCOPE)
	set(${out_ok} TRUE PARENT_SCOPE)
endfunction()

# A first or fresh configure writes CMakeCache.txt only at its end, so a tree
# that is configuring right now counts as live through its CMakeFiles/.
function(_tau_store_root_live dir out)
	if(EXISTS "${dir}/CMakeCache.txt" OR IS_DIRECTORY "${dir}/CMakeFiles")
		set(${out} TRUE PARENT_SCOPE)
	else()
		set(${out} FALSE PARENT_SCOPE)
	endif()
endfunction()

# Remove a dead root file. The lock and the second check keep a root that its
# tree registers again at the same time.
function(_tau_store_drop_root root dir)
	string(REGEX REPLACE "\\.json$" ".lock" _lock "${root}")
	file(LOCK "${_lock}" RESULT_VARIABLE _lock_rc TIMEOUT 0)
	if(NOT _lock_rc EQUAL 0)
		return()
	endif()
	_tau_store_root_live("${dir}" _live)
	if(NOT _live)
		file(REMOVE "${root}")
		message(STATUS "tau-store: removed the dead root of '${dir}'")
	endif()
	file(LOCK "${_lock}" RELEASE)
endfunction()

# The entries of every live root, as paths under <store>. A dead root is
# removed. A root file that does not parse is kept and protects nothing.
function(_tau_store_root_entries prefix store out)
	set(_protected "")
	get_filename_component(_store_real "${store}" REALPATH)
	file(GLOB _roots "${prefix}/roots/*.json")
	foreach(_root IN LISTS _roots)
		_tau_store_read_root("${_root}" _dir _entries _ok)
		if(NOT _ok)
			message(WARNING "tau-store: root file does not parse and protects "
				"nothing: '${_root}'")
			continue()
		endif()
		_tau_store_root_live("${_dir}" _live)
		if(NOT _live)
			_tau_store_drop_root("${_root}" "${_dir}")
			continue()
		endif()
		foreach(_entry IN LISTS _entries)
			# A tree can name the store through another path, such as a
			# symlinked prefix, so the entry is matched by the real store path.
			get_filename_component(_id "${_entry}" NAME)
			get_filename_component(_dep_dir "${_entry}" DIRECTORY)
			get_filename_component(_dep "${_dep_dir}" NAME)
			get_filename_component(_entry_store "${_dep_dir}" DIRECTORY)
			get_filename_component(_entry_store "${_entry_store}" REALPATH)
			_tau_store_id_valid("${_id}" _is_id)
			if(NOT _is_id OR NOT _entry_store STREQUAL "${_store_real}")
				continue()
			endif()
			set(_mapped "${store}/${_dep}/${_id}")
			# The in-use walk stops on a symlinked entry, and the root of
			# another tree must not stop every eviction.
			if(IS_SYMLINK "${_mapped}")
				message(WARNING "tau-store: root '${_root}' names a symbolic "
					"link and does not protect it: '${_mapped}'")
				continue()
			endif()
			list(APPEND _protected "${_mapped}")
		endforeach()
	endforeach()
	set(${out} "${_protected}" PARENT_SCOPE)
endfunction()

# A parent can need children that only another producer resolved. Each kept
# entry counts in its own dependency and variant. The entries of live roots
# and locked, leased, claimed, staging, incomplete or unreadable entries stay.
function(tau_store_evict prefix keep)
	if(NOT keep MATCHES "^[0-9]+$" OR keep LESS 1)
		return()
	endif()
	get_filename_component(_prefix "${prefix}" ABSOLUTE)
	set(_store "${_prefix}/store")
	if(NOT IS_DIRECTORY "${_store}")
		return()
	endif()
	set(_in_use "")
	foreach(_entry IN LISTS ARGN)
		get_filename_component(_entry "${_entry}" ABSOLUTE)
		list(APPEND _in_use "${_entry}")
	endforeach()
	_tau_store_root_entries("${_prefix}" "${_store}" _root_entries)
	list(APPEND _in_use ${_root_entries})
	list(REMOVE_DUPLICATES _in_use)
	set(_pending "${_in_use}")
	while(_pending)
		list(POP_FRONT _pending _entry)
		if(NOT IS_DIRECTORY "${_entry}"
				OR NOT EXISTS "${_entry}/manifest.json")
			continue()
		endif()
		_tau_store_reject_symlink("${_entry}" "in-use entry")
		_tau_store_reject_symlink("${_entry}/manifest.json" "in-use manifest")
		file(READ "${_entry}/manifest.json" _json)
		string(JSON _fields ERROR_VARIABLE _err GET "${_json}" "fields")
		if(_err)
			continue()
		endif()
		string(JSON _count LENGTH "${_fields}")
		if(_count LESS 1)
			continue()
		endif()
		math(EXPR _field_last "${_count} - 1")
		foreach(_i RANGE 0 ${_field_last})
			string(JSON _key MEMBER "${_fields}" ${_i})
			if(NOT _key MATCHES "_package_id$")
				continue()
			endif()
			string(JSON _value GET "${_fields}" "${_key}")
			if(_value STREQUAL "")
				continue()
			endif()
			_tau_store_check_id("${_value}")
			file(GLOB _matches LIST_DIRECTORIES TRUE "${_store}/*/${_value}")
			set(_children "")
			foreach(_candidate IN LISTS _matches)
				if(IS_DIRECTORY "${_candidate}")
					list(APPEND _children "${_candidate}")
				endif()
			endforeach()
			list(LENGTH _children _child_count)
			if(_child_count GREATER 1)
				message(FATAL_ERROR
					"tau-store: child input id is not unique (id=${_value})")
			endif()
			if(_child_count EQUAL 0)
				continue()
			endif()
			list(GET _children 0 _child)
			get_filename_component(_dep_dir "${_child}" DIRECTORY)
			get_filename_component(_dep "${_dep_dir}" NAME)
			tau_store_entry(_child "${_prefix}" "${_dep}" "${_value}")
			_tau_store_reject_symlink("${_child}" "child entry")
			tau_store_use("${_child}")
			list(FIND _in_use "${_child}" _in_use_idx)
			if(_in_use_idx EQUAL -1)
				list(APPEND _in_use "${_child}")
				list(APPEND _pending "${_child}")
			endif()
		endforeach()
	endwhile()
	file(GLOB _deps RELATIVE "${_store}" "${_store}/*")
	foreach(_dep IN LISTS _deps)
		set(_dep_dir "${_store}/${_dep}")
		if(NOT IS_DIRECTORY "${_dep_dir}")
			continue()
		endif()
		# Only this dependency's in-use entries count, each toward the budget of
		# its own variant; a sibling dependency or another variant must not
		# inflate it.
		set(_dep_in_use "")
		set(_groups "")
		foreach(_u IN LISTS _in_use)
			get_filename_component(_u_dir "${_u}" DIRECTORY)
			if(NOT _u_dir STREQUAL "${_dep_dir}")
				continue()
			endif()
			list(APPEND _dep_in_use "${_u}")
			if(NOT EXISTS "${_u}/manifest.json")
				continue()
			endif()
			_tau_store_variant("${_u}" _key _ok)
			if(_ok)
				if(NOT DEFINED _kept_${_key})
					set(_kept_${_key} 0)
					list(APPEND _groups "${_key}")
				endif()
				math(EXPR _kept_${_key} "${_kept_${_key}} + 1")
			endif()
		endforeach()
		file(GLOB _entries RELATIVE "${_dep_dir}" "${_dep_dir}/*")
		set(_ranked "")
		foreach(_id IN LISTS _entries)
			_tau_store_id_valid("${_id}" _is_id)
			if(NOT _is_id)
				continue()
			endif()
			set(_entry "${_dep_dir}/${_id}")
			if(NOT IS_DIRECTORY "${_entry}"
					OR NOT EXISTS "${_entry}/manifest.json"
					OR NOT IS_DIRECTORY "${_entry}/prefix")
				continue()
			endif()
			_tau_store_variant("${_entry}" _key _ok)
			if(NOT _ok)
				continue()
			endif()
			set(_used 0)
			if(EXISTS "${_entry}/.last-used")
				file(READ "${_entry}/.last-used" _used)
				string(STRIP "${_used}" _used)
				if(NOT _used MATCHES "^[0-9]+$")
					set(_used 0)
				endif()
			endif()
			list(APPEND _ranked "${_used}|${_key}|${_id}")
		endforeach()
		if(_ranked STREQUAL "")
			foreach(_key IN LISTS _groups)
				unset(_kept_${_key})
			endforeach()
			continue()
		endif()
		list(SORT _ranked COMPARE NATURAL ORDER DESCENDING)
		foreach(_item IN LISTS _ranked)
			string(REPLACE "|" ";" _triple "${_item}")
			list(GET _triple 1 _key)
			list(GET _triple 2 _id)
			set(_entry "${_dep_dir}/${_id}")
			list(FIND _dep_in_use "${_entry}" _in_use_idx)
			if(NOT _in_use_idx EQUAL -1)
				continue()
			endif()
			if(NOT DEFINED _kept_${_key})
				set(_kept_${_key} 0)
				list(APPEND _groups "${_key}")
			endif()
			if(_kept_${_key} LESS keep)
				math(EXPR _kept_${_key} "${_kept_${_key}} + 1")
				continue()
			endif()
			if(EXISTS "${_dep_dir}/${_id}.claim")
				continue()
			endif()
			file(GLOB _staging "${_dep_dir}/${_id}.staging-*")
			if(_staging)
				continue()
			endif()
			file(LOCK "${_dep_dir}/${_id}.lock" RESULT_VARIABLE _lock_rc TIMEOUT 0)
			if(NOT _lock_rc EQUAL 0)
				continue()
			endif()
			_tau_store_leased("${_dep_dir}" "${_id}" _leased)
			if(_leased)
				file(LOCK "${_dep_dir}/${_id}.lock" RELEASE)
				continue()
			endif()
			file(REMOVE_RECURSE "${_entry}")
			# The step log sits beside the entry, so it goes with it.
			file(REMOVE "${_dep_dir}/${_id}.log")
			file(LOCK "${_dep_dir}/${_id}.lock" RELEASE)
			message(STATUS "tau-store: evicted ${_dep}/${_id}")
		endforeach()
		foreach(_key IN LISTS _groups)
			unset(_kept_${_key})
		endforeach()
	endforeach()
endfunction()

# Script mode. Runs only when this file is the top-level script, so an
# include() from tau-manifest (or a self-check) does not dispatch.
# Stdout carries only the requested value. Diagnostics go to stderr.

#   staging <prefix> <dep> <input id> [claimed]
#     prints a sibling staging entry path, with prefix/ created: unique,
#     or with "claimed" (claim holder only) fixed for the id and empty.

#   lookup <prefix> <dep> <input id>
#     prints "hit" then the prefix, or "miss"

#   id-lookup <prefix> <dep> <block file>
#     prints the input id of the field block, then the lookup result, and
#     removes the block file on a hit

#   publish <prefix> <dep> <input id> <staging> [<claim owner text>]
#     prints the final prefix

#   take-claim <claim> <to>
#     renames the claim folder <dir>/<input id>.claim to <to> under the lock
#     <dir>/<input id>.lock, so a take never falls inside a publish

#   run-with-lease <prefix> <dep>/<input id>... -- <command> [args...]
#     runs the command with a lease on each entry and exits with its code

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
	# One echo for both lines: each echo is one more process start.
	function(_tau_store_print_lookup found prefix)
		if(found)
			execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "hit\n${prefix}")
		else()
			execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "miss")
		endif()
	endfunction()

	if(CMAKE_ARGC LESS 4)
		message(FATAL_ERROR "usage: cmake -P tau-store.cmake "
			"<staging|lookup|id-lookup|publish|take-claim|run-with-lease> ...")
	endif()
	if(CMAKE_ARGV3 STREQUAL "staging")
		if(CMAKE_ARGC LESS 7)
			message(FATAL_ERROR
				"usage: cmake -P tau-store.cmake staging <prefix> <dep> <id> "
				"[claimed]")
		endif()
		tau_store_entry(_entry "${CMAKE_ARGV4}" "${CMAKE_ARGV5}"
			"${CMAKE_ARGV6}")
		get_filename_component(_dep_dir "${_entry}" DIRECTORY)
		file(MAKE_DIRECTORY "${_dep_dir}")
		if(CMAKE_ARGC GREATER 7)
			if(NOT CMAKE_ARGV7 STREQUAL "claimed")
				message(FATAL_ERROR "usage: cmake -P tau-store.cmake staging "
					"<prefix> <dep> <id> [claimed]")
			endif()
			# A killed build can leave this folder, and its files must not
			# reach the package.
			set(_staging "${_dep_dir}/${CMAKE_ARGV6}.staging-claimed")
			file(REMOVE_RECURSE "${_staging}")
		else()
			string(RANDOM LENGTH 16 _token)
			set(_staging "${_dep_dir}/${CMAKE_ARGV6}.staging-${_token}")
		endif()
		file(MAKE_DIRECTORY "${_staging}/prefix")
		execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${_staging}")
	elseif(CMAKE_ARGV3 STREQUAL "lookup")
		if(CMAKE_ARGC LESS 7)
			message(FATAL_ERROR
				"usage: cmake -P tau-store.cmake lookup <prefix> <dep> <id>")
		endif()
		tau_store_lookup("${CMAKE_ARGV4}" "${CMAKE_ARGV5}" "${CMAKE_ARGV6}"
			_found _prefix)
		_tau_store_print_lookup("${_found}" "${_prefix}")
	elseif(CMAKE_ARGV3 STREQUAL "id-lookup")
		if(CMAKE_ARGC LESS 7)
			message(FATAL_ERROR "usage: cmake -P tau-store.cmake id-lookup "
				"<prefix> <dep> <block file>")
		endif()
		file(READ "${CMAKE_ARGV6}" _block)
		tau_input_id(_id "${_block}")
		# The id goes out first, so the caller can tell a failed lookup from a
		# failed id.
		execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${_id}")
		tau_store_lookup("${CMAKE_ARGV4}" "${CMAKE_ARGV5}" "${_id}"
			_found _prefix)
		# Only a build reads the block file again. A remove here saves the rm
		# process of the caller on each hit.
		if(_found)
			file(REMOVE "${CMAKE_ARGV6}")
		endif()
		_tau_store_print_lookup("${_found}" "${_prefix}")
	elseif(CMAKE_ARGV3 STREQUAL "publish")
		if(CMAKE_ARGC LESS 8)
			message(FATAL_ERROR "usage: cmake -P tau-store.cmake publish "
				"<prefix> <dep> <id> <staging> [<claim owner text>]")
		endif()
		if(CMAKE_ARGC GREATER 8)
			tau_store_publish(_prefix "${CMAKE_ARGV4}" "${CMAKE_ARGV5}"
				"${CMAKE_ARGV6}" "${CMAKE_ARGV7}" "${CMAKE_ARGV8}")
		else()
			tau_store_publish(_prefix "${CMAKE_ARGV4}" "${CMAKE_ARGV5}"
				"${CMAKE_ARGV6}" "${CMAKE_ARGV7}")
		endif()
		execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${_prefix}")
	elseif(CMAKE_ARGV3 STREQUAL "take-claim")
		if(CMAKE_ARGC LESS 6 OR NOT CMAKE_ARGV4 MATCHES "^(.*)\\.claim$")
			message(FATAL_ERROR "usage: cmake -P tau-store.cmake take-claim "
				"<dir>/<id>.claim <to>")
		endif()
		set(_lock "${CMAKE_MATCH_1}.lock")
		file(LOCK "${_lock}" RESULT_VARIABLE _lock_rc TIMEOUT 60)
		if(NOT _lock_rc EQUAL 0)
			message(FATAL_ERROR "tau-store: could not lock '${_lock}': "
				"${_lock_rc}")
		endif()
		file(RENAME "${CMAKE_ARGV4}" "${CMAKE_ARGV5}" RESULT _rename_rc)
		file(LOCK "${_lock}" RELEASE)
		if(NOT _rename_rc EQUAL 0)
			message(FATAL_ERROR "tau-store: cannot take the claim "
				"'${CMAKE_ARGV4}': ${_rename_rc}")
		endif()
	elseif(CMAKE_ARGV3 STREQUAL "run-with-lease")
		# Each lease is a file that this process keeps locked, so the lock ends
		# with the process, also after a crash. Eviction keeps an entry with a
		# locked lease and removes a lease that is not locked.
		set(_usage "usage: cmake -P tau-store.cmake run-with-lease <prefix> "
			"<dep>/<id>... -- <command> [args...]")
		if(CMAKE_ARGC LESS 5)
			message(FATAL_ERROR ${_usage})
		endif()
		set(_entries "")
		set(_command "")
		set(_dashes FALSE)
		math(EXPR _last "${CMAKE_ARGC} - 1")
		if(_last GREATER_EQUAL 5)
			foreach(_i RANGE 5 ${_last})
				if(NOT _dashes AND CMAKE_ARGV${_i} STREQUAL "--")
					set(_dashes TRUE)
				elseif(_dashes)
					# an argument with a semicolon stays one argv
					string(REPLACE ";" "\\;" _arg "${CMAKE_ARGV${_i}}")
					list(APPEND _command "${_arg}")
				else()
					list(APPEND _entries "${CMAKE_ARGV${_i}}")
				endif()
			endforeach()
		endif()
		if(NOT _dashes)
			message(FATAL_ERROR "tau-store: run-with-lease needs '--' "
				"before the command\n" ${_usage})
		endif()
		if(_command STREQUAL "")
			message(FATAL_ERROR "tau-store: run-with-lease has no command "
				"after '--'\n" ${_usage})
		endif()
		if(_entries STREQUAL "")
			message(FATAL_ERROR "tau-store: run-with-lease has no entry\n"
				${_usage})
		endif()
		set(_leases "")
		macro(_tau_store_drop_leases)
			foreach(_lease IN LISTS _leases)
				file(LOCK "${_lease}" RELEASE)
				file(REMOVE "${_lease}")
			endforeach()
		endmacro()
		foreach(_spec IN LISTS _entries)
			if(NOT _spec MATCHES "^([^/]+)/([^/]+)$")
				_tau_store_drop_leases()
				message(FATAL_ERROR "tau-store: an entry is <dep>/<id>, "
					"not '${_spec}'")
			endif()
			set(_dep "${CMAKE_MATCH_1}")
			set(_id "${CMAKE_MATCH_2}")
			_tau_store_check_id("${_id}")
			tau_store_entry(_entry "${CMAKE_ARGV4}" "${_dep}" "${_id}")
			get_filename_component(_dep_dir "${_entry}" DIRECTORY)
			if(NOT IS_DIRECTORY "${_dep_dir}")
				_tau_store_drop_leases()
				message(FATAL_ERROR
					"tau-store: no store entry ${_dep}/${_id}")
			endif()
			# eviction checks the leases under this lock, so it never sees a
			# lease file before the lock of its lease
			file(LOCK "${_dep_dir}/${_id}.lock")
			if(NOT IS_DIRECTORY "${_entry}"
					OR NOT EXISTS "${_entry}/manifest.json")
				file(LOCK "${_dep_dir}/${_id}.lock" RELEASE)
				_tau_store_drop_leases()
				message(FATAL_ERROR
					"tau-store: no store entry ${_dep}/${_id}")
			endif()
			string(RANDOM LENGTH 16 _token)
			while(EXISTS "${_dep_dir}/${_id}.lease-${_token}")
				string(RANDOM LENGTH 16 _token)
			endwhile()
			set(_lease "${_dep_dir}/${_id}.lease-${_token}")
			file(LOCK "${_lease}" RESULT_VARIABLE _lease_rc TIMEOUT 0)
			file(LOCK "${_dep_dir}/${_id}.lock" RELEASE)
			if(NOT _lease_rc EQUAL 0)
				_tau_store_drop_leases()
				message(FATAL_ERROR
					"tau-store: cannot lock the lease ${_lease}: ${_lease_rc}")
			endif()
			list(APPEND _leases "${_lease}")
		endforeach()
		execute_process(COMMAND ${_command} RESULT_VARIABLE _rc)
		_tau_store_drop_leases()
		if(NOT _rc MATCHES "^[0-9]+$")
			message(FATAL_ERROR "tau-store: the command failed: ${_rc}")
		endif()
		if(NOT _rc EQUAL 0)
			# cmake_language(EXIT) is new in CMake 3.29, so an older CMake
			# exits with 1 instead of the code of the command
			if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
				cmake_language(EXIT ${_rc})
			endif()
			message(FATAL_ERROR "tau-store: the command exited with ${_rc}")
		endif()
	else()
		message(FATAL_ERROR "tau-store: unknown command '${CMAKE_ARGV3}'")
	endif()
	cmake_policy(POP)
	return()
endif()

cmake_policy(POP)
