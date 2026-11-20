# Registers the store entries of a build tree by hand, for a tree whose
# configure wrote no root file. PREFIX holds store/, and ENTRIES are the entry
# folders <prefix>/store/<dep>/<input-id> that the tree links.

cmake_minimum_required(VERSION 3.22.1...3.31)

foreach(_var PREFIX BUILD_DIR ENTRIES)
	if(NOT DEFINED ${_var} OR "${${_var}}" STREQUAL "")
		message(FATAL_ERROR "usage: cmake -DPREFIX=<prefix> "
			"-DBUILD_DIR=<build-dir> -DENTRIES=<a;b> -P tau-store-root.cmake")
	endif()
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/tau-store.cmake")

# A missing entry is still registered: a rebuild of the tree makes it again.
foreach(_entry IN LISTS ENTRIES)
	if(NOT IS_DIRECTORY "${_entry}")
		message(WARNING "tau-store-root: entry does not exist: '${_entry}'")
	endif()
endforeach()
_tau_store_root_live("${BUILD_DIR}" _live)
if(NOT _live)
	message(WARNING "tau-store-root: '${BUILD_DIR}' is not a live build tree, "
		"so the next eviction removes this root")
endif()
tau_store_register_root("${PREFIX}" "${BUILD_DIR}" ${ENTRIES})
