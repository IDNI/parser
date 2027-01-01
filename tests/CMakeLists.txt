# The optimizer takes most of the compile time of a test source, so cl and
# clang-cl build the test programs with /O1. The flags of the build type of
# this folder give no level, so no /O2 overrides /O1 with a D9025 warning.
set(_tau_parser_library_options "${TAU_PARSER_COMPILE_OPTIONS}")
if(MSVC AND TAU_PARSER_MSVC_TESTS_O1)
	string(REGEX REPLACE "/O[12x]( |$)" "" CMAKE_CXX_FLAGS_RELEASE
		"${CMAKE_CXX_FLAGS_RELEASE}")
	string(REPLACE "/O2" "/O1" TAU_PARSER_COMPILE_OPTIONS
		"${TAU_PARSER_COMPILE_OPTIONS}")
endif()
# The CI test runs do the same on gcc, clang and em++. CMAKE_CXX_FLAGS_RELEASE
# keeps -O3, because the store ids read it. A later -O1 wins over it.
if(TAU_PARSER_IS_GNU_OR_CLANG AND TAU_PARSER_TESTS_O1)
	string(REPLACE "-O3" "-O1" TAU_PARSER_COMPILE_OPTIONS
		"${TAU_PARSER_COMPILE_OPTIONS}")
	add_compile_options(-O1)
	# em++ optimizes again at the link.
	if(EMSCRIPTEN)
		add_link_options(-O1)
	endif()
endif()

set(TESTS
	input
	negation_fix
	parser
	term_colors
	tgf
	tree
)

# A word in capitals after a test name marks the test. THREADS marks a test
# that starts a thread. ASAN marks a further test of the ASan job, which a
# wasm build with pthreads leaves out. The names go to <list>_<mark>.
function(tau_parser_test_marks list_var)
	set(names "")
	set(marked_THREADS "")
	set(marked_ASAN "")
	foreach(X IN LISTS ${list_var})
		if(X STREQUAL "THREADS" OR X STREQUAL "ASAN")
			list(GET names -1 last)
			list(APPEND marked_${X} ${last})
		else()
			list(APPEND names ${X})
		endif()
	endforeach()
	set(${list_var} ${names} PARENT_SCOPE)
	set(${list_var}_THREADS ${marked_THREADS} PARENT_SCOPE)
	set(${list_var}_ASAN ${marked_ASAN} PARENT_SCOPE)
endfunction()

# The ASan job of the CI builds the target asan_tests and runs the label
# "asan". The programs that a test runs follow its name.
add_custom_target(asan_tests)
function(tau_parser_asan_test test)
	set_property(TEST ${test} APPEND PROPERTY LABELS asan)
	add_dependencies(asan_tests ${ARGN})
endfunction()

# A wasm build with pthreads builds only the marked tests and the net tests.
# The pthreads test presets select the label "threads": the marked tests
# and the tests that call this function. The ctest entries of the program
# follow its name, and the default is one entry with the same name.
function(tau_parser_thread_test target)
	set(tests ${ARGN})
	if(NOT tests)
		set(tests ${target})
	endif()
	if(NOT EMSCRIPTEN OR TAU_PARSER_WASM_PTHREADS)
		find_package(Threads REQUIRED)
		target_link_libraries(${target} PRIVATE Threads::Threads)
	endif()
	set_property(TEST ${tests} APPEND PROPERTY LABELS threads)
	foreach(test IN LISTS tests)
		tau_parser_asan_test(${test} ${target})
	endforeach()
endfunction()

# Adds the entries <name>_0 to <name>_<parts - 1> for one suite of a program.
# Each entry takes its own part of the steps of each sweep.
function(tau_parser_sweep_tests out name target suite parts)
	math(EXPR last "${parts} - 1")
	foreach(part RANGE ${last})
		add_test(NAME ${name}_${part}
			COMMAND ${TEST_RUNNER} ${target}${TEST_SUFFIX} -ts=${suite}
				--sweep-part=${part}/${parts})
		list(APPEND ${out} ${name}_${part})
	endforeach()
	set(${out} ${${out}} PARENT_SCOPE)
endfunction()

tau_parser_test_marks(TESTS)
# The pinned doctest header comes from the dependency store, where its
# producer checks the SHA-256 of the release file.
_parser_deps_cache_prefix(doctest doctest TAU_PARSER_DOCTEST_PREFIX)

set(TEST_LIBS tauparser)
if(EMSCRIPTEN)
	if(NOT CMAKE_CROSSCOMPILING_EMULATOR)
		message(FATAL_ERROR
			"The Emscripten toolchain does not name a node test runner.")
	endif()
	set(TEST_RUNNER "${CMAKE_CROSSCOMPILING_EMULATOR}")
	set(TEST_SUFFIX ".js")
	# tauparser is an EXECUTABLE under emscripten, not a library.
	# Tests are header-only; just need include paths + link flags.
	set(TEST_LIBS)
	macro(tauparser_emcc_setup target)
		# the definitions of tauparser_setup, so a test reads the counters
		target_compile_definitions(${target} PRIVATE TAU_PARSER_BUILD_HEADER_ONLY
			${TAU_PARSER_DEFINITIONS})
		target_compile_features(${target} PRIVATE cxx_std_23)
		target_include_directories(${target} PRIVATE
			${PROJECT_SOURCE_DIR}/src
			${PROJECT_SOURCE_DIR}/src/tgf
			${TAU_PARSER_GENERATED_INCLUDE_DIR})
		target_include_directories(${target} SYSTEM PRIVATE
			"${TAU_PARSER_DOCTEST_PREFIX}/include")
		if(TARGET unordered_dense)
			target_link_libraries(${target} PRIVATE unordered_dense)
		endif()
		target_link_options(${target} PRIVATE
			"SHELL:-s ALLOW_MEMORY_GROWTH=1")
		# node starts a worker only when the main thread yields, so a test
		# that joins a new thread needs a worker from the pool.
		if(TAU_PARSER_WASM_PTHREADS)
			target_compile_options(${target} PRIVATE -pthread)
			target_link_options(${target} PRIVATE
				-pthread -Wno-pthreads-mem-growth
				"SHELL:-s PTHREAD_POOL_SIZE=10")
		endif()
	endmacro()
else()
	set(TEST_RUNNER "")
	set(TEST_SUFFIX "")
endif()
if (CMAKE_SYSTEM_NAME STREQUAL "Windows" AND
    CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	set(TEST_LIBS ${TEST_LIBS} -static-libgcc -static-libstdc++)
endif()

foreach(X IN LISTS TESTS)
	if(EMSCRIPTEN AND TAU_PARSER_WASM_PTHREADS
			AND NOT X IN_LIST TESTS_THREADS)
		continue()
	endif()
	set(N "test_${X}")
	add_executable(${N} "${N}.cpp")
	if(EMSCRIPTEN)
		tauparser_emcc_setup(${N})
	else()
		tauparser_setup(${N} PRIVATE ${TEST_LIBS})
	endif()
	if (TAU_PARSER_IS_GNU_OR_CLANG)
		target_compile_options(${N} PUBLIC "-Wno-parentheses")
	endif()
	if (CMAKE_SYSTEM_NAME STREQUAL "Windows" AND
		CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
			target_link_libraries(${N} PRIVATE
				${PARSER_OBJECT_LIB_NAME}
				-static-libgcc
				-static-libstdc++
			)
	else()
		target_link_libraries(${N} PRIVATE ${PARSER_OBJECT_LIB_NAME})
	endif()
	target_include_directories(${N} PUBLIC
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../src>
	)
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
	if(X IN_LIST TESTS_THREADS)
		tau_parser_thread_test(${N})
	endif()
endforeach()

# a wasm build with pthreads builds no test_parser
if(TARGET test_parser)
	target_compile_definitions(test_parser PRIVATE
		PROJECT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
endif()

add_library(doctest INTERFACE)
target_include_directories(doctest SYSTEM INTERFACE
	"${TAU_PARSER_DOCTEST_PREFIX}/include")
target_compile_definitions(doctest INTERFACE TAU_USE_DOCTEST)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	# clang accepts an unknown -Wno-* silently, so probe the positive form
	include(CheckCXXCompilerFlag)
	set(CMAKE_REQUIRED_FLAGS "-Werror")
	check_cxx_compiler_flag("-Wc2y-extensions" TAU_HAVE_WC2Y_EXTENSIONS)
	unset(CMAKE_REQUIRED_FLAGS)
	if(TAU_HAVE_WC2Y_EXTENSIONS)
		target_compile_options(doctest INTERFACE -Wno-c2y-extensions)
	endif()
	target_compile_options(doctest INTERFACE "-Wno-#warnings")
endif()
if(TAU_PARSER_IS_GNU_OR_CLANG)
	target_compile_options(doctest INTERFACE -Wno-float-equal)
endif()

# The doctest implementation and the main of quiet_doctest.h compile one time.
# A static library gives them only to a program that has no own main.
# The wasm tests link no doctest target, so each keeps its own copy.
if(NOT EMSCRIPTEN)
	add_library(doctest_main STATIC quiet_doctest_main.cpp)
	get_target_property(_doctest_options doctest INTERFACE_COMPILE_OPTIONS)
	if(_doctest_options)
		target_compile_options(doctest_main PRIVATE ${_doctest_options})
	endif()
	target_compile_definitions(doctest_main PRIVATE TAU_USE_DOCTEST)
	target_include_directories(doctest_main SYSTEM PRIVATE
		"${TAU_PARSER_DOCTEST_PREFIX}/include")
	tauparser_setup(doctest_main PRIVATE "")
	target_link_libraries(doctest_main PRIVATE tauparser)
	target_link_libraries(doctest INTERFACE doctest_main)
	target_compile_definitions(doctest INTERFACE IDNI_PARSER_TEST_MAIN_LIBRARY)
endif()

enable_testing()

set(_unicode_norm_fixture
	"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unicode/${TAU_PARSER_UNICODE_VERSION}/NormalizationTest.txt")
if(NOT EXISTS "${_unicode_norm_fixture}")
	message(FATAL_ERROR "The normalization fixture is missing.")
endif()

set(_unicode_idna_fixture
	"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unicode/${TAU_PARSER_UNICODE_VERSION}/IdnaTestV2.txt")
if(NOT EXISTS "${_unicode_idna_fixture}")
	message(FATAL_ERROR "The IDNA test fixture is missing.")
endif()

set(DOCTESTS
	diagnostics
	decimal
	guarded
	wait
	request_budget
	program_codes
	dynamic_grow
	escapes
	graph
	hashing
	hash_lt
	regular
	regular_grammar
	regular_scan
	lr0_states
	stop_at_dead
	input
	json
	xml
	iri ASAN
	punycode
	idna
	iri_idna
	measure
	memory_map THREADS
	first_read THREADS
	repl_history ASAN
	repl_evaluator_base
	repl_evaluator_threads THREADS
	repl_json
	tree THREADS
	tree_traversal1
	tree_traversal2
	tree_rewriter
	enhancements
	utf8
	utf8_offsets
	unicode_properties
	unicode_normalization
	highlight
	relaxed_directives
	boolean_grammar
	negation_regression
	negation_prefix
	lookahead
	tiebreak
	text_position
	first_sets
	error_replay
	quote_input
	chart
	bintree_build
	parser
	treemr
	tgf
	rule_descriptions
	tree_printer THREADS
	tgf_api_directive
	tgf_cli
	char_classes
	tgf_json_api
	grammar_ownership
	options THREADS
	program_args THREADS
	term_colors
)

# The serve and connect tests need Boost.Asio. They run on every platform;
# a cross build runs them through CMAKE_CROSSCOMPILING_EMULATOR.
if(TAU_PARSER_BUILD_SERVE AND NOT EMSCRIPTEN AND TARGET tgf)
	list(APPEND DOCTESTS tgf_serve tgf_connect ASAN)
endif()

if(TARGET tgf_connect_core AND NOT EMSCRIPTEN)
	list(APPEND DOCTESTS tgf_connect_core)
endif()

if(TARGET tauparser_net AND NOT EMSCRIPTEN)
	list(APPEND DOCTESTS repl_client_evaluator_base)
endif()

# The JSON document tree on the tree library, and its reads on threads.
list(APPEND DOCTESTS
	json_tree THREADS
	json_threads THREADS
	forest_threads THREADS
	grammar_threads THREADS
	tree_lock THREADS
	tree_use_check THREADS
)

list(APPEND DOCTESTS
	secret_bytes
	process_hardening
	filesystem THREADS
	hex
	secret_prompt ASAN
	os_random
	line_break
)

tau_parser_test_marks(DOCTESTS)

foreach(X IN LISTS DOCTESTS)
	if(EMSCRIPTEN AND TAU_PARSER_WASM_PTHREADS
			AND NOT X IN_LIST DOCTESTS_THREADS)
		continue()
	endif()
	# The highlight and char class tests read host grammar files
	# through PROJECT_SOURCE_DIR and are not WASM-runnable.
	if(EMSCRIPTEN AND (X STREQUAL "highlight"
			OR X STREQUAL "char_classes"))
		continue()
	endif()
	# The JSON API test drives the evaluator, so it needs tgf_cli_core.
	if(X STREQUAL "tgf_json_api")
		if(EMSCRIPTEN OR NOT TARGET tgf_cli_core)
			continue()
		endif()
	endif()
	if(X STREQUAL "tgf_serve" OR X STREQUAL "tgf_connect"
			OR X STREQUAL "repl_evaluator_threads")
		if(NOT TARGET tgf_cli_core)
			continue()
		endif()
	endif()
	set(N "doctest_${X}")
	add_executable(${N} "${N}.cpp")
	# a second translation unit, which shares the colour switch
	if(${N} STREQUAL "doctest_term_colors")
		target_sources(${N} PRIVATE "${N}_unit.cpp")
	endif()
	set(_test_core "")
	if(EMSCRIPTEN)
		tauparser_emcc_setup(${N})
		# emcc catches no exception by default, and a throw ends the program
		if(X STREQUAL "guarded" OR X STREQUAL "memory_map"
				OR X STREQUAL "diagnostics"
				OR X STREQUAL "first_read"
				OR X STREQUAL "unicode_normalization" OR X STREQUAL "tree"
				OR X STREQUAL "lr0_states")
			target_compile_options(${N} PRIVATE -fexceptions)
			target_link_options(${N} PRIVATE -fexceptions)
		endif()
	elseif(X STREQUAL "tgf_connect_core")
		set(_test_core tgf_connect_core)
		tauparser_setup(${N} PRIVATE ${_test_core})
	elseif(X STREQUAL "repl_client_evaluator_base")
		set(_test_core tauparser_net)
		tauparser_setup(${N} PRIVATE ${_test_core})
	elseif(X STREQUAL "tgf_json_api" OR X STREQUAL "tgf_serve"
			OR X STREQUAL "tgf_connect")
		set(_test_core tgf_cli_core)
		tauparser_setup(${N} PRIVATE ${_test_core})
	elseif(X STREQUAL "repl_evaluator_threads")
		tauparser_setup(${N} PRIVATE tgf_cli_core)
	elseif(X STREQUAL "tgf_cli" AND TARGET tgf_cli_core)
		set(_test_core tgf_cli_core)
		tauparser_setup(${N} PRIVATE "")
	else()
		tauparser_setup(${N} PRIVATE "")
	endif()
	if(EMSCRIPTEN AND X STREQUAL "wait")
		# emscripten_sleep gives the page its turn only under JSPI, and JSPI
		# needs the wasm exceptions
		target_compile_options(${N} PRIVATE
			-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0)
		target_link_options(${N} PRIVATE
			-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0
			-sJSPI -Wno-experimental)
		# the same suite without JSPI, where a wait is not supported
		set(_nw "doctest_wait_no_async")
		add_executable(${_nw} "${N}.cpp")
		tauparser_emcc_setup(${_nw})
		target_compile_definitions(${_nw} PRIVATE TAU_TEST_WAIT_NO_ASYNC)
		target_include_directories(${_nw} PUBLIC
			$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../src>)
		add_test(NAME ${_nw} COMMAND ${TEST_RUNNER} ${_nw}${TEST_SUFFIX})
	endif()
	if (TAU_PARSER_IS_GNU_OR_CLANG)
		target_compile_options(${N} PUBLIC "-Wno-parentheses")
	endif()
	if(NOT EMSCRIPTEN)
		set(_test_links doctest)
		if(NOT _test_core)
			list(APPEND _test_links tauparser)
		endif()
		if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND
			CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
			list(APPEND _test_links -static-libgcc -static-libstdc++)
		endif()
		target_link_libraries(${N} PRIVATE ${_test_links})
	endif()
	target_include_directories(${N} PUBLIC
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../src>
	)
	if(${N} STREQUAL "doctest_unicode_properties"
			OR ${N} STREQUAL "doctest_unicode_normalization"
			OR ${N} STREQUAL "doctest_idna")
		target_compile_definitions(${N} PRIVATE
			TAU_PARSER_TEST_UNICODE_VERSION="${TAU_PARSER_UNICODE_VERSION}")
	endif()
	if(${N} STREQUAL "doctest_unicode_normalization")
		set(_unicode_norm_test_file "${_unicode_norm_fixture}")
		if(EMSCRIPTEN)
			set(_unicode_norm_test_file "/NormalizationTest.txt")
			target_link_options(${N} PRIVATE
				"SHELL:--embed-file \"${_unicode_norm_fixture}@${_unicode_norm_test_file}\"")
			set_property(TARGET ${N} APPEND PROPERTY LINK_DEPENDS
				"${_unicode_norm_fixture}")
		endif()
		target_compile_definitions(${N} PRIVATE
			TAU_NORMALIZATION_TEST_FILE="${_unicode_norm_test_file}")
	endif()
	if(${N} STREQUAL "doctest_xml")
		set(_xml_rdf_mini_fixture
			"${PROJECT_SOURCE_DIR}/tests/data/xml/rdf_mini.xml")
		set(_xml_rdf_mini_test_file "${_xml_rdf_mini_fixture}")
		if(EMSCRIPTEN)
			set(_xml_rdf_mini_test_file "/rdf_mini.xml")
			target_link_options(${N} PRIVATE
				"SHELL:--embed-file \"${_xml_rdf_mini_fixture}@${_xml_rdf_mini_test_file}\"")
			set_property(TARGET ${N} APPEND PROPERTY LINK_DEPENDS
				"${_xml_rdf_mini_fixture}")
		endif()
		target_compile_definitions(${N} PRIVATE
			TAU_XML_RDF_MINI_FILE="${_xml_rdf_mini_test_file}")
	endif()
	if(${N} STREQUAL "doctest_idna")
		set(_unicode_idna_test_file "${_unicode_idna_fixture}")
		if(EMSCRIPTEN)
			set(_unicode_idna_test_file "/IdnaTestV2.txt")
			target_link_options(${N} PRIVATE
				"SHELL:--embed-file \"${_unicode_idna_fixture}@${_unicode_idna_test_file}\"")
			set_property(TARGET ${N} APPEND PROPERTY LINK_DEPENDS
				"${_unicode_idna_fixture}")
		endif()
		target_compile_definitions(${N} PRIVATE
			TAU_IDNA_TEST_FILE="${_unicode_idna_test_file}")
	endif()
	if((N STREQUAL "doctest_highlight"
			OR N STREQUAL "doctest_char_classes"
			OR N STREQUAL "doctest_parser"
			OR N STREQUAL "doctest_first_sets"
			OR N STREQUAL "doctest_error_replay"
			OR N STREQUAL "doctest_json_tree"
			OR N STREQUAL "doctest_tgf_cli"
			OR N STREQUAL "doctest_xml"
			OR N STREQUAL "doctest_regular_scan"
			OR N STREQUAL "doctest_lr0_states"
			OR N STREQUAL "doctest_tree_printer") AND NOT EMSCRIPTEN)
		target_compile_definitions(${N} PRIVATE
			PROJECT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	endif()
	if(${N} STREQUAL "doctest_tgf_json_api"
			OR ${N} STREQUAL "doctest_tgf_serve"
			OR ${N} STREQUAL "doctest_tgf_connect")
		target_compile_definitions(${N} PRIVATE
			PROJECT_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
			PROJECT_BINARY_DIR="${PROJECT_BINARY_DIR}")
	endif()
	# These tests use the parser of treemr, tgf.test or the tgf REPL, but not
	# the tgf core. A header-only build resolves productions() inline instead.
	if((${N} STREQUAL "doctest_highlight"
			OR ${N} STREQUAL "doctest_treemr"
			OR ${N} STREQUAL "doctest_first_sets"
			OR ${N} STREQUAL "doctest_error_replay"
			OR ${N} STREQUAL "doctest_repl_evaluator_base"
			OR ${N} STREQUAL "doctest_repl_client_evaluator_base")
			AND NOT EMSCRIPTEN AND NOT TAU_PARSER_BUILD_HEADER_ONLY)
		target_link_libraries(${N} PRIVATE tgf_generated_parsers)
	endif()
	if(${N} STREQUAL "doctest_tgf_cli" AND NOT EMSCRIPTEN)
		if(_test_core)
			# tgf_generated_parsers owns the parsers, and the core links it
			target_link_libraries(${N} PRIVATE ${_test_core})
			# tgf_run() is defined by the core library only
			target_compile_definitions(${N} PRIVATE TAU_TEST_HAS_TGF_CLI)
		elseif(NOT TAU_PARSER_BUILD_HEADER_ONLY)
			# a header-only build resolves productions() inline instead
			target_link_libraries(${N} PRIVATE tgf_generated_parsers)
		endif()
	endif()
	# The fsync of a worker waits for the event loop of the main thread,
	# so main runs in a worker and the main thread keeps its event loop.
	if(${N} STREQUAL "doctest_filesystem" AND EMSCRIPTEN
			AND TAU_PARSER_WASM_PTHREADS)
		target_link_options(${N} PRIVATE
			"SHELL:-s PROXY_TO_PTHREAD" "SHELL:-s EXIT_RUNTIME=1")
	endif()
	# The sweeps of these two programs are slow with a sanitizer, so more
	# entries share them. A new suite needs an entry here.
	set(_entries ${N})
	if(${N} STREQUAL "doctest_first_read")
		set(_entries doctest_sweep_part)
		add_test(NAME doctest_sweep_part
			COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX} -ts=sweep_part)
		tau_parser_sweep_tests(_entries ${N} ${N} first_read 5)
		tau_parser_sweep_tests(_entries doctest_reader_start ${N} reader_start 3)
	elseif(${N} STREQUAL "doctest_memory_map")
		set(_entries ${N} ${N}_characters ${N}_gc)
		add_test(NAME ${N}
			COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX} -ts=fs::memory_map)
		add_test(NAME ${N}_characters COMMAND ${TEST_RUNNER}
			${N}${TEST_SUFFIX} "-ts=read of many characters")
		add_test(NAME ${N}_gc COMMAND ${TEST_RUNNER}
			${N}${TEST_SUFFIX} "-ts=read with gc on")
	else()
		add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
	endif()
	if(X IN_LIST DOCTESTS_THREADS)
		tau_parser_thread_test(${N} ${_entries})
	endif()
	if(X IN_LIST DOCTESTS_ASAN)
		tau_parser_asan_test(${N} ${N})
	endif()
	if(${N} STREQUAL "doctest_tgf_serve"
			OR ${N} STREQUAL "doctest_tgf_connect")
		add_dependencies(${N} tgf)
		# The Windows fixture starts the real tgf; ctest passes its path
		# through the environment so no backslash needs escaping.
		set_tests_properties(${N} PROPERTIES
			ENVIRONMENT "TGF_BINARY_PATH=$<TARGET_FILE:tgf>")
	endif()
	# A Windows session child is a new tgf process, so the extra command of
	# this test server reaches only a POSIX child.
	if((${N} STREQUAL "doctest_tgf_serve"
			OR ${N} STREQUAL "doctest_tgf_connect") AND NOT WIN32)
		if(NOT TARGET tgf_serve_test_child)
			add_executable(tgf_serve_test_child
				serve/tgf_serve_test_child.cpp)
			tauparser_setup(tgf_serve_test_child PRIVATE tgf_cli_core)
		endif()
		add_dependencies(${N} tgf_serve_test_child)
		target_compile_definitions(${N} PRIVATE TAU_TEST_HAS_TEST_CHILD)
		set_tests_properties(${N} PROPERTIES ENVIRONMENT
			"TGF_BINARY_PATH=$<TARGET_FILE:tgf>;TGF_TEST_CHILD_PATH=$<TARGET_FILE:tgf_serve_test_child>")
	endif()
	# These cases run the tgf-connect program against a real server.
	if(${N} STREQUAL "doctest_tgf_connect" AND TARGET tgf-connect)
		target_compile_definitions(${N} PRIVATE TAU_TEST_HAS_TGF_CONNECT)
		add_dependencies(${N} tgf-connect)
		set_property(TEST ${N} APPEND PROPERTY ENVIRONMENT
			"TGF_CONNECT_BINARY_PATH=$<TARGET_FILE:tgf-connect>")
	endif()
	if(${N} STREQUAL "doctest_measure")
		set_tests_properties(${N} PROPERTIES TIMEOUT 120)
	endif()
	# A fresh build folder has no cost data, so ctest starts the slow tests
	# first only with a COST. Each COST is its seconds on the slowest CI runner.
	if(${N} STREQUAL "doctest_negation_prefix")
		set_tests_properties(${N} PROPERTIES COST 123)
	elseif(${N} STREQUAL "doctest_parser")
		set_tests_properties(${N} PROPERTIES COST 98)
	elseif(${N} STREQUAL "doctest_error_replay")
		set_tests_properties(${N} PROPERTIES COST 48)
	elseif(${N} STREQUAL "doctest_tgf_connect"
			OR ${N} STREQUAL "doctest_tgf_serve")
		set_tests_properties(${N} PROPERTIES COST 28)
	elseif(${N} STREQUAL "doctest_tgf_cli")
		set_tests_properties(${N} PROPERTIES COST 22)
	endif()
	# a hang runs into the limit of the CI job, which ends it with no output
	if(${N} STREQUAL "doctest_memory_map"
			OR ${N} STREQUAL "doctest_first_read")
		add_test(NAME ${N}_entries
			COMMAND "${CMAKE_COMMAND}" -DPROGRAM=${N}
				"-DTESTFILE=${CMAKE_CURRENT_BINARY_DIR}/CTestTestfile.cmake"
				-DCTEST_CONFIGURATION_TYPE=$<CONFIG>
				-P "${CMAKE_CURRENT_SOURCE_DIR}/doctest_entries_check.cmake")
		set_property(TEST ${N}_entries APPEND PROPERTY LABELS threads)
		tau_parser_asan_test(${N}_entries ${N})
		set_tests_properties(${_entries} ${N}_entries PROPERTIES TIMEOUT 120)
	endif()
	# the watchdog of the JSON sweep prints a stack with names on Windows
	if(${N} STREQUAL "doctest_memory_map" AND WIN32)
		find_package(Threads REQUIRED)
		target_link_libraries(${N} PRIVATE dbghelp Threads::Threads)
		if(MSVC)
			target_compile_options(${N} PRIVATE /Z7)
			target_link_options(${N} PRIVATE /DEBUG)
		elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
			target_compile_options(${N} PRIVATE -gdwarf-4)
		endif()
	endif()
	# add_dependencies(${N} ${TAU_PARSER_STATIC_LIB_NAME})
endforeach()

# A table object builds with the data source options. The check reads ELF
# symbols, so it runs only where nm reads the objects of the build.
set(TAU_PARSER_TABLE_SYMBOL_CHECK OFF)
if(NOT TAU_PARSER_BUILD_HEADER_ONLY AND TAU_PARSER_DATA_SOURCE_OPTIONS
		AND CMAKE_NM AND CMAKE_EXECUTABLE_FORMAT STREQUAL "ELF"
		AND NOT EMSCRIPTEN)
	set(TAU_PARSER_TABLE_SYMBOL_CHECK ON)
endif()
if(TARGET tgf AND TAU_PARSER_TABLE_SYMBOL_CHECK)
	add_test(NAME tgf_table_weak_symbols
		COMMAND "${CMAKE_COMMAND}" "-DNM=${CMAKE_NM}"
			"-DBINARY=$<TARGET_FILE:tgf>"
			"-DOBJECTS=$<JOIN:$<TARGET_OBJECTS:tgf_generated_parsers>,|>"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/table_weak_symbols.cmake")
endif()

# tgf-connect links the client only: no grammar loader, no local evaluator.
if(TARGET tgf-connect AND CMAKE_NM AND NOT MSVC)
	add_test(NAME tgf_connect_symbols
		COMMAND "${CMAKE_COMMAND}" -DNM=${CMAKE_NM}
			-DBINARY=$<TARGET_FILE:tgf-connect>
			-P "${CMAKE_CURRENT_SOURCE_DIR}/serve/tgf_connect_symbols.cmake")
endif()

# The FTXUI REPL fixture and its pipe-mode tests (only when the tgf tool is
# built with FTXUI). The fixture builds on every platform, because Windows
# PowerShell puts the byte order mark before piped text.
if(TARGET tgf AND TAU_PARSER_HAS_FTXUI_DEP)
	find_package(Threads REQUIRED)
	add_executable(repl_ftxui_async_fixture repl_ftxui_async_fixture.cpp
		repl_slow_keys.cpp)
	tauparser_setup(repl_ftxui_async_fixture PRIVATE tauparser)
	target_include_directories(repl_ftxui_async_fixture PRIVATE
		"${PROJECT_SOURCE_DIR}/src")
	target_link_libraries(repl_ftxui_async_fixture PRIVATE
		ftxui::component Threads::Threads ${CMAKE_DL_LIBS})
	# assert on, so the thread check of the REPL worker fails in each build
	target_compile_options(repl_ftxui_async_fixture PRIVATE -UNDEBUG)
	# A Windows host pipes through PowerShell, which writes the mark itself.
	# Elsewhere the script writes it, and a cross build runs the fixture
	# through its emulator.
	if(CMAKE_HOST_WIN32)
		add_test(NAME ftxui_repl_pipe_bom
			COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
				"${CMAKE_CURRENT_SOURCE_DIR}/parity/ftxui_repl_pipe_bom.ps1"
				$<TARGET_FILE:repl_ftxui_async_fixture>)
	else()
		add_test(NAME ftxui_repl_pipe_bom
			COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/ftxui_repl_pipe_bom.sh"
				${CMAKE_CROSSCOMPILING_EMULATOR}
				$<TARGET_FILE:repl_ftxui_async_fixture>)
	endif()
	set_tests_properties(ftxui_repl_pipe_bom PROPERTIES COST 42)
	tau_parser_asan_test(ftxui_repl_pipe_bom repl_ftxui_async_fixture)
	if(NOT CMAKE_HOST_WIN32)
		add_test(NAME ftxui_repl_pipe_continuation
			COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/ftxui_repl_pipe_continuation.sh"
				${CMAKE_CROSSCOMPILING_EMULATOR}
				$<TARGET_FILE:repl_ftxui_async_fixture>)
		add_test(NAME plain_repl_pipe_order
			COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/plain_repl_pipe_order.sh"
				${CMAKE_CROSSCOMPILING_EMULATOR}
				$<TARGET_FILE:repl_ftxui_async_fixture>)
		add_test(NAME repl_pipe_stop_on_error
			COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/repl_pipe_stop_on_error.sh"
				${CMAKE_CROSSCOMPILING_EMULATOR}
				$<TARGET_FILE:repl_ftxui_async_fixture>)
		add_test(NAME repl_pipe_open_statement
			COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/repl_pipe_open_statement.sh"
				${CMAKE_CROSSCOMPILING_EMULATOR}
				$<TARGET_FILE:repl_ftxui_async_fixture>)
		add_test(NAME tgf_repl_pipe_open_statement
			COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/tgf_repl_pipe_open_statement.sh"
				"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ambig.tgf"
				${CMAKE_CROSSCOMPILING_EMULATOR}
				$<TARGET_FILE:tgf>)
		set_tests_properties(repl_pipe_open_statement
			tgf_repl_pipe_open_statement PROPERTIES TIMEOUT 300)
		foreach(_test ftxui_repl_pipe_continuation plain_repl_pipe_order
				repl_pipe_stop_on_error repl_pipe_open_statement)
			tau_parser_asan_test(${_test} repl_ftxui_async_fixture)
		endforeach()
		tau_parser_asan_test(tgf_repl_pipe_open_statement tgf)
	endif()
	# Runs `tgf repl` vs `tgf repl -x` over identical scripted input and
	# asserts identical .tgf_history. See ftxui_repl_parity.sh.
	if(NOT WIN32)
		add_test(NAME ftxui_repl_parity
			COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/ftxui_repl_parity.sh"
				$<TARGET_FILE:tgf>
				"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ambig.tgf")
		tau_parser_asan_test(ftxui_repl_parity tgf)
	endif()
endif()

if(TARGET tgf AND NOT CMAKE_HOST_WIN32)
	add_test(NAME tgf_repl_prompt
		COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/tgf_repl_prompt.sh"
			${CMAKE_CROSSCOMPILING_EMULATOR}
			$<TARGET_FILE:tgf>)
endif()

# WASM parity test - compare native tgf output against tgf.js for a grammar
# file and REPL commands. Requires the tgf tool and a configured release wasm
# tree, whose tgf.js the dev run builds before ctest.
if(TARGET tgf AND NOT WIN32)
	include("${PROJECT_SOURCE_DIR}/cmake/wasm-host-test.cmake")
	include("${PROJECT_SOURCE_DIR}/cmake/emsdk-node.cmake")
	tau_parser_wasm_tree_node(_wasm_node
		"${PROJECT_SOURCE_DIR}/build/release-wasm")
	if(NOT _wasm_node AND EXISTS
			"${PROJECT_SOURCE_DIR}/build/release-wasm/CMakeCache.txt")
		find_program(NODE_EXECUTABLE node)
		if(NODE_EXECUTABLE)
			set(_wasm_node "${NODE_EXECUTABLE}")
		endif()
	endif()
	if(_wasm_node)
		message(STATUS "native wasm tests run under ${_wasm_node}")
		set(_tgf_wasm_js "${PROJECT_SOURCE_DIR}/build/release-wasm/tgf.js")
		tau_wasm_host_skip_prefix(_wasm_skip_prefix "${_tgf_wasm_js}")
		add_test(NAME tgf_wasm_parity
			COMMAND ${_wasm_skip_prefix}
				sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/tgf_wasm_parity.sh"
				$<TARGET_FILE:tgf>
				"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tau.tgf"
				${_wasm_node} --
				"grammar" "p x = 0 || y = 1" "p x = 2" "quit")
		tau_wasm_host_skip_properties(tgf_wasm_parity)
		add_test(NAME tgf_wasm_reload
			COMMAND ${_wasm_skip_prefix}
				${_wasm_node}
				"${CMAKE_CURRENT_SOURCE_DIR}/parity/tgf_wasm_reload.js"
				"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tiny.tgf"
				"${PROJECT_SOURCE_DIR}/src/format/json/json.tgf")
		tau_wasm_host_skip_properties(tgf_wasm_reload)
		# The real tgf.js program (not require()), run from host paths
		# under /tmp; the grammar mount and the cwd both cover /tmp.
		add_test(NAME tgf_wasm_cli_paths
			COMMAND ${_wasm_skip_prefix}
				sh "${CMAKE_CURRENT_SOURCE_DIR}/parity/tgf_wasm_cli_paths.sh"
				"${PROJECT_SOURCE_DIR}/build/release-wasm/tgf.js"
				"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tiny.tgf"
				${_wasm_node})
		tau_wasm_host_skip_properties(tgf_wasm_cli_paths)
	elseif(EXISTS "${PROJECT_SOURCE_DIR}/build/release-wasm/CMakeCache.txt")
		message(STATUS "native wasm tests skipped: no node command was found")
	else()
		message(STATUS "native wasm tests skipped: no release-wasm build tree exists")
	endif()
endif()

# The presets pass the interpreter that dep_python proves to run. FindPython3
# runs each candidate too, so the Windows store stub never passes.
if(NOT Python3_EXECUTABLE)
	find_package(Python3 COMPONENTS Interpreter QUIET)
endif()

# The JSON API must end every message with one LF on the real stdout. An
# in-process capture cannot see the line-ending translation that a
# text-mode stdout does, so this runs the program and reads its bytes.
if(TARGET tgf)
	if(Python3_EXECUTABLE)
		add_test(NAME json_stdout_bytes
			COMMAND "${Python3_EXECUTABLE}"
				"${CMAKE_CURRENT_SOURCE_DIR}/parity/json_stdout_bytes.py"
				"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tiny.tgf"
				${CMAKE_CROSSCOMPILING_EMULATOR}
				$<TARGET_FILE:tgf>)
	endif()
endif()

# A real server process on a free port, driven over a plain socket. The
# harness runs the native python3 and passes the emulator before tgf.exe.
if(TARGET tgf AND TAU_PARSER_BUILD_SERVE AND NOT EMSCRIPTEN)
	if(Python3_EXECUTABLE)
		add_test(NAME tgf_serve_smoke
			COMMAND "${Python3_EXECUTABLE}"
				"${CMAKE_CURRENT_SOURCE_DIR}/serve/tgf_serve_smoke.py"
				"${PROJECT_SOURCE_DIR}/tests/fixtures/tiny.tgf"
				${CMAKE_CROSSCOMPILING_EMULATOR}
				$<TARGET_FILE:tgf>)
		set_tests_properties(tgf_serve_smoke PROPERTIES TIMEOUT 120)
	endif()
endif()

# Benchmark executable (not a test - run manually)
if(NOT EMSCRIPTEN AND TAU_PARSER_BUILD_BENCH)
add_executable(bench_enhancements bench_enhancements.cpp)
# a benchmark measures the optimized code, so it takes the library options
set(_tau_parser_test_options "${TAU_PARSER_COMPILE_OPTIONS}")
set(TAU_PARSER_COMPILE_OPTIONS "${_tau_parser_library_options}")
tauparser_setup(bench_enhancements PRIVATE "")
set(TAU_PARSER_COMPILE_OPTIONS "${_tau_parser_test_options}")
if (TAU_PARSER_IS_GNU_OR_CLANG)
	target_compile_options(bench_enhancements
		PUBLIC "-O3" "-Wno-parentheses")
elseif (MSVC)
	target_compile_options(bench_enhancements PUBLIC "/O2")
endif()
target_link_libraries(bench_enhancements PRIVATE tauparser)
target_include_directories(bench_enhancements PUBLIC
	$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../src>
)
endif()

# The committed generated parsers must match their grammars, so a grammar
# change without a regenerated parser fails here.
if(TARGET tgf AND TAU_PARSER_BASH AND NOT CMAKE_CROSSCOMPILING)
	add_test(NAME tgf_roundtrip_self_check
		COMMAND "${TAU_PARSER_BASH}" "${PROJECT_SOURCE_DIR}/scripts/tgf-roundtrip-self-check.sh"
			$<TARGET_FILE:tgf>)
	set(_run_step_bash)
	if(NOT WIN32)
		set(_run_step_bash "-DBASH=${TAU_PARSER_BASH}"
			"-DROUNDTRIP=${PROJECT_SOURCE_DIR}/scripts/tgf-roundtrip-self-check.sh")
	endif()
	add_test(NAME run_step
		COMMAND "${CMAKE_COMMAND}"
			"-DRUN_STEP=${PROJECT_SOURCE_DIR}/cmake/run-step.cmake"
			${_run_step_bash}
			-P "${CMAKE_CURRENT_SOURCE_DIR}/run-step-self-check.cmake")
endif()

# The Fresh plugin runs under node with a fake editor, so no editor UI is
# needed. node strips the TypeScript types from 23.6 on.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN AND NOT WIN32)
	find_program(TAU_PARSER_TEST_NODE node)
	if(TAU_PARSER_TEST_NODE)
		execute_process(COMMAND "${TAU_PARSER_TEST_NODE}" --version
			OUTPUT_VARIABLE _editor_node_version
			OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
		string(REGEX REPLACE "^v" "" _editor_node_version
			"${_editor_node_version}")
		if(_editor_node_version VERSION_GREATER_EQUAL 23.6)
			add_test(NAME editors_fresh_tgf_highlight
				COMMAND "${TAU_PARSER_TEST_NODE}"
					"${CMAKE_CURRENT_SOURCE_DIR}/editors/fresh_tgf_highlight.mjs"
					$<TARGET_FILE:tgf> "${PROJECT_SOURCE_DIR}")
		endif()
	endif()
endif()

# The Vim plugin runs in a headless Vim 9 with jobs and text properties.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN AND NOT WIN32)
	find_program(TAU_PARSER_TEST_VIM vim)
	if(TAU_PARSER_TEST_VIM)
		execute_process(COMMAND "${TAU_PARSER_TEST_VIM}" -Nu NONE -i NONE -Es
			-c "if v:version >= 900 && has('textprop') && has('job') && has('timers') | qall! | else | cquit 1 | endif"
			RESULT_VARIABLE _editor_vim_ok OUTPUT_QUIET ERROR_QUIET
			TIMEOUT 20)
		if(_editor_vim_ok EQUAL 0)
			add_test(NAME editors_vim_tgf_highlight
				COMMAND "${TAU_PARSER_TEST_VIM}" -Nu NONE -i NONE -Es -S
					"${CMAKE_CURRENT_SOURCE_DIR}/editors/vim_tgf_highlight.vim")
			set_tests_properties(editors_vim_tgf_highlight PROPERTIES
				ENVIRONMENT "TGF_HIGHLIGHT_TGF=$<TARGET_FILE:tgf>;TGF_HIGHLIGHT_ROOT=${PROJECT_SOURCE_DIR}")
		endif()
	endif()
	# The Lua path needs vim.system, which Neovim 0.10 adds.
	find_program(TAU_PARSER_TEST_NVIM nvim)
	if(TAU_PARSER_TEST_NVIM)
		execute_process(COMMAND "${TAU_PARSER_TEST_NVIM}" --headless --clean
			-c "if has('nvim-0.10') | qall! | else | cquit 1 | endif"
			RESULT_VARIABLE _editor_nvim_ok OUTPUT_QUIET ERROR_QUIET
			TIMEOUT 20)
		if(_editor_nvim_ok EQUAL 0)
			add_test(NAME editors_nvim_tgf_highlight
				COMMAND "${TAU_PARSER_TEST_NVIM}" --headless --clean -l
					"${CMAKE_CURRENT_SOURCE_DIR}/editors/nvim_tgf_highlight.lua")
			set_tests_properties(editors_nvim_tgf_highlight PROPERTIES
				ENVIRONMENT "TGF_HIGHLIGHT_TGF=$<TARGET_FILE:tgf>;TGF_HIGHLIGHT_ROOT=${PROJECT_SOURCE_DIR}")
		endif()
	endif()
endif()

# The generated parser of a grammar with C++ keyword rule names must compile.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(N doctest_gen_names)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/gen_names")
	set(_gen_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/cpp_keywords.tgf")
	set(_gen_h "${_gen_dir}/cpp_keywords_parser.generated.h")
	file(MAKE_DIRECTORY "${_gen_dir}")
	add_custom_command(
		OUTPUT  "${_gen_h}"
		COMMAND $<TARGET_FILE:tgf> "${_gen_tgf}" gen
			--name cpp_keywords_parser --output-dir "${_gen_dir}"
		DEPENDS "${_gen_tgf}" tgf
		VERBATIM)
	# a Unicode range needs the code point terminals of char32_t
	set(_range_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/range.tgf")
	set(_range_h "${_gen_dir}/range_parser.generated.h")
	add_custom_command(
		OUTPUT  "${_range_h}"
		COMMAND $<TARGET_FILE:tgf> "${_range_tgf}" gen --utf8
			--name range_parser --output-dir "${_gen_dir}"
		DEPENDS "${_range_tgf}" tgf
		VERBATIM)
	set(_non_ascii_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/non_ascii.tgf")
	set(_non_ascii_h "${_gen_dir}/non_ascii_parser.generated.h")
	add_custom_command(
		OUTPUT  "${_non_ascii_h}"
		COMMAND $<TARGET_FILE:tgf> "${_non_ascii_tgf}" gen --utf8
			--name non_ascii_parser --output-dir "${_gen_dir}"
		DEPENDS "${_non_ascii_tgf}" tgf
		VERBATIM)
	set(_ranges_only_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ranges_only.tgf")
	set(_ranges_only_h "${_gen_dir}/ranges_only_parser.generated.h")
	add_custom_command(
		OUTPUT  "${_ranges_only_h}"
		COMMAND $<TARGET_FILE:tgf> "${_ranges_only_tgf}" gen
			--name ranges_only_parser --output-dir "${_gen_dir}"
		DEPENDS "${_ranges_only_tgf}" tgf
		VERBATIM)
	set(_range32_h "${_gen_dir}/range32_parser.generated.h")
	add_custom_command(
		OUTPUT  "${_range32_h}"
		COMMAND $<TARGET_FILE:tgf> "${_range_tgf}" gen
			--terminal-type char32_t
			--name range32_parser --output-dir "${_gen_dir}"
		DEPENDS "${_range_tgf}" tgf
		VERBATIM)
	# doctest_gen_names.cpp has the aliases and the decoder of these parsers.
	# Each entry is the name, the grammar, then the type options.
	set(_typed_hs "")
	foreach(_entry IN ITEMS
			"bits_ones|bits_ones|--terminal-type|bool|--decoder|bit_text::decode"
			"bits_frame|bits_frame|--terminal-type|bool|--decoder|bit_text::decode"
			"bits_alias|bits_frame|--terminal-type|bit_text::bit|--decoder|bit_text::decode"
			"terminal_alias|ranges_only|--terminal-type|char_text::letter"
			"char_alias|ranges_only|--char-type|char_text::letter")
		string(REPLACE "|" ";" _args "${_entry}")
		list(POP_FRONT _args _name _fx)
		set(_typed_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/${_fx}.tgf")
		set(_typed_h "${_gen_dir}/${_name}_parser.generated.h")
		add_custom_command(
			OUTPUT  "${_typed_h}"
			COMMAND $<TARGET_FILE:tgf> "${_typed_tgf}" gen ${_args}
				--name ${_name}_parser --output-dir "${_gen_dir}"
			DEPENDS "${_typed_tgf}" tgf
			VERBATIM)
		list(APPEND _typed_hs "${_typed_h}")
	endforeach()
	add_executable(${N} "${N}.cpp" "${_gen_h}" "${_range_h}"
		"${_non_ascii_h}" "${_ranges_only_h}" "${_range32_h}" ${_typed_hs})
	tauparser_setup(${N} PRIVATE "")
	# a generated header must compile with no unused variable
	if(TAU_PARSER_IS_GNU_OR_CLANG)
		target_compile_options(${N} PRIVATE -Werror=unused-variable)
	endif()
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	target_compile_definitions(${N} PRIVATE
		PROJECT_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
		NON_ASCII_PARSER_H="${_non_ascii_h}")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# A tree of the generated builders prints a text that parses to the same tree.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(N doctest_tree_builders)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/tree_builders")
	file(MAKE_DIRECTORY "${_gen_dir}")
	set(_gen_hs "")
	foreach(_fx IN ITEMS builders_expr builders_repeat builders_inline
			builders_names)
		set(_gen_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/${_fx}.tgf")
		set(_gen_h "${_gen_dir}/${_fx}_parser.generated.h")
		set(_gen_b "${_gen_dir}/${_fx}_parser_builders.generated.h")
		add_custom_command(
			OUTPUT  "${_gen_h}" "${_gen_b}"
			COMMAND $<TARGET_FILE:tgf> "${_gen_tgf}" gen --builders
				--name ${_fx}_parser --output-dir "${_gen_dir}"
			DEPENDS "${_gen_tgf}" tgf
			VERBATIM)
		list(APPEND _gen_hs "${_gen_h}" "${_gen_b}")
	endforeach()
	add_executable(${N} "${N}.cpp" ${_gen_hs})
	tauparser_setup(${N} PRIVATE "")
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# doctest_decimal with the stream path as parse_double(), as a library with
# no std::from_chars for a double builds it. No object of tauparser goes in,
# so the program has one definition of parse_double().
if(TARGET doctest_decimal AND NOT EMSCRIPTEN)
	set(N doctest_decimal_stream)
	add_executable(${N} doctest_decimal.cpp)
	tauparser_setup(${N} PRIVATE "")
	target_compile_definitions(${N} PRIVATE IDNI_NO_FROM_CHARS_DOUBLE)
	target_link_libraries(${N} PRIVATE doctest)
	target_include_directories(${N} PRIVATE "${PROJECT_SOURCE_DIR}/src"
		$<TARGET_PROPERTY:tauparser,INTERFACE_INCLUDE_DIRECTORIES>)
	target_compile_definitions(${N} PRIVATE
		$<TARGET_PROPERTY:tauparser,INTERFACE_COMPILE_DEFINITIONS>)
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# The typed read views of tgf gen --ast. Each AST header compiles alone, in
# header-only and companion modes, with and without builders.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(N doctest_format_ast)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/format_ast")
	file(MAKE_DIRECTORY "${_gen_dir}")
	set(_forms "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_forms.tgf")
	set(_names "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_names.tgf")
	set(_json "${PROJECT_SOURCE_DIR}/src/format/json/json.tgf")
	set(_literal "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_literal.tgf")
	set(_paths "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_paths.tgf")
	set(_root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_root.tgf")
	set(_mutual "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_mutual.tgf")
	set(_amb "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_amb.tgf")
	set(_alts "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_alts.tgf")
	set(_api "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_api.tgf")
	set(_derived "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_derived.tgf")
	set(_derived_path
		"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_derived_path.tgf")
	set(_derived_trim
		"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_derived_trim.tgf")
	# a comma separates the options, because a semicolon splits the list
	set(_ast_runs
		"ast_forms_parser|${_forms}|--builders"
		"ast_names_parser|${_names}|--namespace,names"
		"json_ast_parser|${_json}|--utf8"
		"ast_comp_b_parser|${_forms}|--builders,--header-only,false"
		"ast_comp_parser|${_forms}|--header-only,false"
		"ast_literal_parser|${_literal}|"
		"ast_paths_parser|${_paths}|"
		"ast_root_parser|${_root}|"
		"ast_mutual_parser|${_mutual}|"
		"ast_amb_parser|${_amb}|"
		"ast_alts_parser|${_alts}|"
		"ast_api_parser|${_api}|"
		"ast_derived_parser|${_derived}|"
		"ast_derived_path_parser|${_derived_path}|"
		"ast_derived_trim_parser|${_derived_trim}|")
	set(_gen_srcs "")
	foreach(_run IN LISTS _ast_runs)
		string(REPLACE "|" ";" _parts "${_run}")
		string(REPLACE "," ";" _parts "${_parts}")
		list(GET _parts 0 _name)
		list(GET _parts 1 _tgf)
		list(SUBLIST _parts 2 -1 _opts)
		set(_outs "${_gen_dir}/${_name}.generated.h"
			"${_gen_dir}/${_name}_ast.generated.h")
		if("--builders" IN_LIST _opts)
			list(APPEND _outs "${_gen_dir}/${_name}_builders.generated.h")
		endif()
		set(_cpp "")
		if("--header-only" IN_LIST _opts)
			set(_cpp "${_gen_dir}/${_name}.generated.cpp")
			# a header-only build resolves productions() inline instead
			if(NOT TAU_PARSER_BUILD_HEADER_ONLY)
				list(APPEND _gen_srcs "${_cpp}")
				set_source_files_properties("${_cpp}" PROPERTIES
					COMPILE_OPTIONS "${TAU_PARSER_DATA_SOURCE_OPTIONS}")
			endif()
		endif()
		add_custom_command(
			OUTPUT  ${_outs} ${_cpp}
			COMMAND $<TARGET_FILE:tgf> "${_tgf}" gen --ast ${_opts}
				--name ${_name} --output-dir "${_gen_dir}"
			DEPENDS "${_tgf}" tgf
			VERBATIM)
		# a unit that includes only the AST header
		set(_alone "${_gen_dir}/alone_${_name}.cpp")
		file(CONFIGURE OUTPUT "${_alone}"
			CONTENT "#include \"${_name}_ast.generated.h\"\n")
		list(APPEND _gen_srcs ${_outs} "${_alone}")
	endforeach()
	list(REMOVE_DUPLICATES _gen_srcs)
	add_executable(${N} "${N}.cpp" ${_gen_srcs})
	tauparser_setup(${N} PRIVATE "")
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	target_compile_definitions(${N} PRIVATE
		FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# The AST views of the JSON grammar give the values of format::json::tree.
# json_ast_api.tgf is json.tgf with the @api lines of the JSON policy, so no
# second copy of the JSON rules exists.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(N doctest_format_ast_json)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/format_ast_json")
	file(MAKE_DIRECTORY "${_gen_dir}")
	set(_json "${PROJECT_SOURCE_DIR}/src/format/json/json.tgf")
	set(_policy "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/json_ast_policy.tgf")
	set(_api_tgf "${_gen_dir}/json_ast_api.tgf")
	add_custom_command(
		OUTPUT "${_api_tgf}"
		COMMAND ${CMAKE_COMMAND} "-DINPUTS=${_json}|${_policy}"
			"-DOUTPUT=${_api_tgf}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/concat_files.cmake"
		DEPENDS "${_json}" "${_policy}"
			"${CMAKE_CURRENT_SOURCE_DIR}/concat_files.cmake"
		VERBATIM)
	set(_gen_srcs "")
	foreach(_run IN ITEMS "json_ast_parser|${_api_tgf}"
			"json_auto_parser|${_json}")
		string(REPLACE "|" ";" _parts "${_run}")
		list(GET _parts 0 _name)
		list(GET _parts 1 _tgf)
		set(_outs "${_gen_dir}/${_name}.generated.h"
			"${_gen_dir}/${_name}_ast.generated.h")
		add_custom_command(
			OUTPUT  ${_outs}
			COMMAND $<TARGET_FILE:tgf> "${_tgf}" gen --ast --utf8
				--name ${_name} --output-dir "${_gen_dir}"
			DEPENDS "${_tgf}" tgf
			VERBATIM)
		list(APPEND _gen_srcs ${_outs})
	endforeach()
	add_executable(${N} "${N}.cpp" ${_gen_srcs})
	tauparser_setup(${N} PRIVATE "")
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# The printer headers of tgf gen --printer print the trees of the generated
# parsers. Each printer header compiles alone, in header-only and companion
# modes.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(N doctest_tree_printer_gen)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/tree_printer_gen")
	file(MAKE_DIRECTORY "${_gen_dir}")
	set(_fmt "${PROJECT_SOURCE_DIR}/src/format")
	set(_derived_path
		"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_derived_path.tgf")
	set(_names "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ast_names.tgf")
	# a comma separates the options, because a semicolon splits the list.
	# Only the case of two threads uses threads_pg_parser.
	set(_printer_runs
		"json_pg_parser|${_fmt}/json/json.tgf|--utf8"
		"csv_pg_parser|${_fmt}/csv/csv.tgf|--utf8"
		"iri_pg_parser|${_fmt}/iri/iri.tgf|--utf8"
		"csv_pgc_parser|${_fmt}/csv/csv.tgf|--utf8,--header-only,false"
		"derived_path_pg_parser|${_derived_path}|"
		"threads_pg_parser|${_derived_path}|"
		"names_pg_parser|${_names}|--namespace,names")
	set(_gen_srcs "")
	foreach(_run IN LISTS _printer_runs)
		string(REPLACE "|" ";" _parts "${_run}")
		string(REPLACE "," ";" _parts "${_parts}")
		list(GET _parts 0 _name)
		list(GET _parts 1 _tgf)
		list(SUBLIST _parts 2 -1 _opts)
		set(_outs "${_gen_dir}/${_name}.generated.h"
			"${_gen_dir}/${_name}_printer.generated.h")
		set(_cpp "")
		if("--header-only" IN_LIST _opts)
			set(_cpp "${_gen_dir}/${_name}.generated.cpp")
			# a header-only build resolves productions() inline instead
			if(NOT TAU_PARSER_BUILD_HEADER_ONLY)
				list(APPEND _gen_srcs "${_cpp}")
				set_source_files_properties("${_cpp}" PROPERTIES
					COMPILE_OPTIONS "${TAU_PARSER_DATA_SOURCE_OPTIONS}")
			endif()
		endif()
		add_custom_command(
			OUTPUT  ${_outs} ${_cpp}
			COMMAND $<TARGET_FILE:tgf> "${_tgf}" gen --printer ${_opts}
				--name ${_name} --output-dir "${_gen_dir}"
			DEPENDS "${_tgf}" tgf
			VERBATIM)
		# a unit that includes only the printer header
		set(_alone "${_gen_dir}/alone_${_name}.cpp")
		file(CONFIGURE OUTPUT "${_alone}"
			CONTENT "#include \"${_name}_printer.generated.h\"\n")
		list(APPEND _gen_srcs ${_outs} "${_alone}")
	endforeach()
	add_executable(${N} "${N}.cpp" ${_gen_srcs})
	tauparser_setup(${N} PRIVATE "")
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	target_compile_definitions(${N} PRIVATE
		PROJECT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
	tau_parser_asan_test(${N} ${N})
endif()

# A generated parser of a grammar with lookarounds gives the results of the
# runtime grammar.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(N doctest_lookaround_gen)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/lookaround_gen")
	set(_gen_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/lookaround_gen.tgf")
	set(_gen_h "${_gen_dir}/lookaround_gen_parser.generated.h")
	file(MAKE_DIRECTORY "${_gen_dir}")
	add_custom_command(
		OUTPUT  "${_gen_h}"
		COMMAND $<TARGET_FILE:tgf> "${_gen_tgf}" gen
			--name lookaround_gen_parser --output-dir "${_gen_dir}"
		DEPENDS "${_gen_tgf}" tgf
		VERBATIM)
	add_executable(${N} "${N}.cpp" "${_gen_h}")
	tauparser_setup(${N} PRIVATE "")
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	target_compile_definitions(${N} PRIVATE
		PROJECT_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
		GEN_HEADER="${_gen_h}")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# The same test with a table source: its productions come from the data.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN
		AND NOT TAU_PARSER_BUILD_HEADER_ONLY)
	set(N doctest_lookaround_table)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/lookaround_table")
	set(_gen_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/lookaround_gen.tgf")
	set(_gen_h "${_gen_dir}/lookaround_table_parser.generated.h")
	set(_gen_cpp "${_gen_dir}/lookaround_table_parser.generated.cpp")
	file(MAKE_DIRECTORY "${_gen_dir}")
	add_custom_command(
		OUTPUT  "${_gen_h}" "${_gen_cpp}"
		COMMAND $<TARGET_FILE:tgf> "${_gen_tgf}" gen
			--name lookaround_table_parser --output-dir "${_gen_dir}"
			--header-only false
		DEPENDS "${_gen_tgf}" tgf
		VERBATIM)
	add_executable(${N} doctest_lookaround_gen.cpp "${_gen_h}" "${_gen_cpp}")
	set_source_files_properties("${_gen_cpp}" PROPERTIES
		COMPILE_OPTIONS "${TAU_PARSER_DATA_SOURCE_OPTIONS}")
	tauparser_setup(${N} PRIVATE "")
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	target_compile_definitions(${N} PRIVATE
		PROJECT_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
		GEN_HEADER="${_gen_h}"
		GEN_PARSER=lookaround_table_parser)
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# A generated parser of a grammar with free-head conjuncts holds their source
# bodies and makes the suffix tests again at its load.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(N doctest_free_head_gen)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/free_head_gen")
	set(_gen_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/free_head_gen.tgf")
	set(_gen_h "${_gen_dir}/free_head_gen_parser.generated.h")
	file(MAKE_DIRECTORY "${_gen_dir}")
	add_custom_command(
		OUTPUT  "${_gen_h}"
		COMMAND $<TARGET_FILE:tgf> "${_gen_tgf}" gen
			--name free_head_gen_parser --output-dir "${_gen_dir}"
		DEPENDS "${_gen_tgf}" tgf
		VERBATIM)
	add_executable(${N} "${N}.cpp" "${_gen_h}")
	tauparser_setup(${N} PRIVATE "")
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	target_compile_definitions(${N} PRIVATE
		PROJECT_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
		GEN_HEADER="${_gen_h}")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# A generated parser of a grammar and its used file holds the rules of both
# files. The run in the fixture folder keeps the fixture path out of the header.
# With --utf8 the header writes the emoji as one code point, in valid UTF-8.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(N doctest_use_file_gen)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/use_file_gen")
	set(_gen_src "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/use_file_gen")
	set(_gen_h "${_gen_dir}/use_file_gen_parser.generated.h")
	file(MAKE_DIRECTORY "${_gen_dir}")
	add_custom_command(
		OUTPUT  "${_gen_h}"
		COMMAND $<TARGET_FILE:tgf> main.tgf gen --utf8
			--name use_file_gen_parser --output-dir "${_gen_dir}"
		WORKING_DIRECTORY "${_gen_src}"
		DEPENDS "${_gen_src}/main.tgf" "${_gen_src}/lib/escapes.tgf"
			"${_gen_src}/lib/tag.tgf" tgf
		VERBATIM)
	add_executable(${N} "${N}.cpp" "${_gen_h}")
	tauparser_setup(${N} PRIVATE "")
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	target_compile_definitions(${N} PRIVATE GEN_HEADER="${_gen_h}")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# With no --utf8 the grammar is a byte grammar, so the emoji is four byte
# terminals. Each generated header must compile with -Werror.
if(TARGET tgf AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(N doctest_gen_char_bytes)
	set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/gen_char_bytes")
	set(_gen_src "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/use_file_gen")
	set(_name use_file_char_parser)
	set(_outs "${_gen_dir}/${_name}.generated.h")
	foreach(_part IN ITEMS builders ast printer)
		list(APPEND _outs "${_gen_dir}/${_name}_${_part}.generated.h")
	endforeach()
	file(MAKE_DIRECTORY "${_gen_dir}")
	add_custom_command(
		OUTPUT  ${_outs}
		COMMAND $<TARGET_FILE:tgf> main.tgf gen --builders --ast --printer
			--name ${_name} --output-dir "${_gen_dir}"
		WORKING_DIRECTORY "${_gen_src}"
		DEPENDS "${_gen_src}/main.tgf" "${_gen_src}/lib/escapes.tgf"
			"${_gen_src}/lib/tag.tgf" tgf
		VERBATIM)
	# the control bytes in a byte grammar and in a code point grammar
	set(_ctl_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/gen_control_bytes.tgf")
	foreach(_ctl_name IN ITEMS control_char_parser control_u8_parser)
		set(_ctl_opts "")
		if(_ctl_name STREQUAL "control_u8_parser")
			set(_ctl_opts --utf8)
		endif()
		set(_ctl_h "${_gen_dir}/${_ctl_name}.generated.h")
		add_custom_command(
			OUTPUT  "${_ctl_h}"
			COMMAND $<TARGET_FILE:tgf> "${_ctl_tgf}" gen ${_ctl_opts}
				--name ${_ctl_name} --output-dir "${_gen_dir}"
			DEPENDS "${_ctl_tgf}" tgf
			VERBATIM)
		list(APPEND _outs "${_ctl_h}")
	endforeach()
	# the C1 control codes in a code point grammar
	set(_c1_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/gen_c1_codes.tgf")
	set(_c1_h "${_gen_dir}/c1_u8_parser.generated.h")
	add_custom_command(
		OUTPUT  "${_c1_h}"
		COMMAND $<TARGET_FILE:tgf> "${_c1_tgf}" gen --utf8
			--name c1_u8_parser --output-dir "${_gen_dir}"
		DEPENDS "${_c1_tgf}" tgf
		VERBATIM)
	list(APPEND _outs "${_c1_h}")
	# the byte ranges of a byte grammar
	set(_br_tgf "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/gen_byte_ranges.tgf")
	set(_br_h "${_gen_dir}/byte_range_char_parser.generated.h")
	add_custom_command(
		OUTPUT  "${_br_h}"
		COMMAND $<TARGET_FILE:tgf> "${_br_tgf}" gen
			--name byte_range_char_parser --output-dir "${_gen_dir}"
		DEPENDS "${_br_tgf}" tgf
		VERBATIM)
	list(APPEND _outs "${_br_h}")
	add_executable(${N} "${N}.cpp" ${_outs})
	tauparser_setup(${N} PRIVATE "")
	if(TAU_PARSER_IS_GNU_OR_CLANG)
		target_compile_options(${N} PRIVATE -Werror)
	endif()
	target_link_libraries(${N} PRIVATE tauparser doctest)
	target_include_directories(${N} PRIVATE
		"${_gen_dir}" "${PROJECT_SOURCE_DIR}/src")
	target_compile_definitions(${N} PRIVATE GEN_DIR="${_gen_dir}"
		BYTE_RANGE_TGF="${_br_tgf}")
	add_test(NAME ${N} COMMAND ${TEST_RUNNER} ${N}${TEST_SUFFIX})
endif()

# A specialized binary embeds its grammar text. Here the text is longer than
# one string literal may be, so the build must still give no warning.
if(TARGET tgf_cli_core AND NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	set(_long_tgf "${CMAKE_CURRENT_BINARY_DIR}/long_text.tgf")
	string(REPEAT "# a comment line that makes the grammar text long\n"
		1500 _long_text)
	file(WRITE "${_long_tgf}.in" "${_long_text}start => \"a\".\n")
	# a copy only on a change, so the configure does not run again
	configure_file("${_long_tgf}.in" "${_long_tgf}" COPYONLY)
	include(specialize)
	add_tgf_specialization_for("${_long_tgf}")
	if(TAU_PARSER_IS_GNU_OR_CLANG)
		target_compile_options(long_text_grammar PRIVATE
			"-Werror=overlength-strings")
	endif()
	add_test(NAME specialize_long_text
		COMMAND long_text_grammar parse -e a)
	# One line longer than a part, with a two-byte character across the
	# cut at byte 60000: each embedded part must stay valid UTF-8.
	set(_line_tgf "${CMAKE_CURRENT_BINARY_DIR}/long_line.tgf")
	string(REPEAT "x" 59998 _line_text)
	file(WRITE "${_line_tgf}.in"
		"#${_line_text}é ends the long line\nstart => \"a\".\n")
	configure_file("${_line_tgf}.in" "${_line_tgf}" COPYONLY)
	add_tgf_specialization_for("${_line_tgf}")
	if(TAU_PARSER_IS_GNU_OR_CLANG)
		target_compile_options(long_line_grammar PRIVATE
			"-Werror=overlength-strings")
	endif()
	add_test(NAME specialize_long_line
		COMMAND long_line_grammar parse -e a)
	# A specialized parser of a grammar with lookarounds passes the rows
	# of its test file.
	add_tgf_specialization_for(
		"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/lookahead.tgf")
	add_test(NAME specialize_lookahead
		COMMAND lookahead_grammar test
			"${CMAKE_CURRENT_SOURCE_DIR}/lookahead.tgf.test")
	# A specialized binary of a grammar with a used file runs gen on its
	# embedded texts. The copies let the rebuild check touch a used file.
	set(_use_src "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/use_file_spec")
	set(_use_dir "${CMAKE_CURRENT_BINARY_DIR}/use_file_spec")
	configure_file("${_use_src}/use_file_spec.tgf"
		"${_use_dir}/use_file_spec.tgf" COPYONLY)
	configure_file("${_use_src}/lib/word.tgf"
		"${_use_dir}/lib/word.tgf" COPYONLY)
	add_tgf_specialization_for("${_use_dir}/use_file_spec.tgf")
	add_test(NAME specialize_use_file_parse
		COMMAND use_file_spec_grammar parse -e "ab cd")
	add_test(NAME specialize_use_file_gen
		COMMAND "${CMAKE_COMMAND}" -DMODE=gen
			"-DBINARY=$<TARGET_FILE:use_file_spec_grammar>"
			"-DOUT_DIR=${_use_dir}/gen"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/specialize_use_file.cmake")
	if(CMAKE_GENERATOR MATCHES "Ninja")
		add_test(NAME specialize_use_file_rebuild
			COMMAND "${CMAKE_COMMAND}" -DMODE=rebuild
				"-DNINJA=${CMAKE_MAKE_PROGRAM}"
				"-DBUILD_DIR=${CMAKE_BINARY_DIR}"
				"-DUSED=${_use_dir}/lib/word.tgf"
				-DTARGET=use_file_spec_grammar
				-P "${CMAKE_CURRENT_SOURCE_DIR}/specialize_use_file.cmake")
		# the rebuild check builds the binary that the other checks run
		set_tests_properties(specialize_use_file_parse
			specialize_use_file_gen specialize_use_file_rebuild
			PROPERTIES RESOURCE_LOCK use_file_spec_grammar)
	endif()
	# The depfile of gen with each build tool that reads it
	set(_depfile_tools "")
	if(CMAKE_GENERATOR MATCHES "Ninja")
		list(APPEND _depfile_tools "Ninja=${CMAKE_MAKE_PROGRAM}")
	endif()
	find_program(TAU_PARSER_MAKE_PROGRAM NAMES gmake make)
	if(NOT TARGET tgf)
		set(_depfile_tools "")
	elseif(TAU_PARSER_MAKE_PROGRAM AND NOT WIN32)
		list(APPEND _depfile_tools "Unix Makefiles=${TAU_PARSER_MAKE_PROGRAM}")
	endif()
	foreach(_tool IN LISTS _depfile_tools)
		string(REGEX REPLACE "=.*" "" _generator "${_tool}")
		string(REGEX REPLACE "^[^=]*=" "" _program "${_tool}")
		string(MAKE_C_IDENTIFIER "${_generator}" _id)
		string(TOLOWER "${_id}" _id)
		add_test(NAME gen_depfile_${_id}
			COMMAND "${CMAKE_COMMAND}" "-DTGF=$<TARGET_FILE:tgf>"
				"-DGENERATOR=${_generator}" "-DMAKE_PROGRAM=${_program}"
				"-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/gen_depfile_${_id}"
				-P "${CMAKE_CURRENT_SOURCE_DIR}/gen_depfile_build.cmake")
		# the rebuild check can link tgf again while this test runs it
		set_tests_properties(gen_depfile_${_id}
			PROPERTIES RESOURCE_LOCK use_file_spec_grammar)
	endforeach()
	if(Python3_EXECUTABLE)
		add_test(NAME specialize_long_line_utf8
			COMMAND "${Python3_EXECUTABLE}" -c
				"import sys; open(sys.argv[1], 'rb').read().decode('utf-8')"
				"${CMAKE_BINARY_DIR}/specialize/long_line_grammar/long_line_parser.sources.inc")
	endif()
	# only a library build has a table source of its own
	if(NOT TAU_PARSER_BUILD_HEADER_ONLY AND CMAKE_GENERATOR MATCHES "Ninja"
			AND TAU_PARSER_DATA_SOURCE_OPTIONS)
		add_test(NAME specialize_table_data_options
			COMMAND "${CMAKE_COMMAND}"
				"-DNINJA=${CMAKE_MAKE_PROGRAM}"
				"-DBUILD_DIR=${CMAKE_BINARY_DIR}"
				"-DSOURCE=${CMAKE_BINARY_DIR}/specialize/long_text_grammar/long_text_parser.generated.cpp"
				"-DOPTIONS=${TAU_PARSER_DATA_SOURCE_OPTIONS}"
				-P "${CMAKE_CURRENT_SOURCE_DIR}/specialize_data_options.cmake")
	endif()
	if(TAU_PARSER_TABLE_SYMBOL_CHECK)
		add_test(NAME specialize_table_weak_symbols
			COMMAND "${CMAKE_COMMAND}" "-DNM=${CMAKE_NM}"
				"-DBINARY=$<TARGET_FILE:long_text_grammar>"
				"-DOBJECTS=$<JOIN:$<TARGET_OBJECTS:long_text_grammar>,|>"
				-P "${CMAKE_CURRENT_SOURCE_DIR}/table_weak_symbols.cmake")
	endif()
endif()

# The data option check reads a compilation database by its fields, so a
# build path with spaces passes, and a missing option fails.
set(_compdb "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/specialize_compdb_spaces.json")
set(_compdb_source
	"/build dir/with spaces/specialize/t_grammar/t_parser.generated.cpp")
add_test(NAME specialize_data_options_spaces
	COMMAND "${CMAKE_COMMAND}" "-DCOMPDB=${_compdb}"
		"-DSOURCE=${_compdb_source}" "-DOPTIONS=-O1;-fno-unroll-loops"
		-P "${CMAKE_CURRENT_SOURCE_DIR}/specialize_data_options.cmake")
add_test(NAME specialize_data_options_missing
	COMMAND "${CMAKE_COMMAND}" "-DCOMPDB=${_compdb}"
		"-DSOURCE=${_compdb_source}" "-DOPTIONS=-O3"
		-P "${CMAKE_CURRENT_SOURCE_DIR}/specialize_data_options.cmake")
set_tests_properties(specialize_data_options_missing PROPERTIES WILL_FAIL TRUE)

# Parity between the native tgf and the MinGW build run under wine.
# Registered only when the cross-build and wine are both present.
if(TARGET tgf AND NOT WIN32)
	set(MINGW_DIR "${PROJECT_BINARY_DIR}/../release-w64")
	find_program(WINE_EXECUTABLE wine)
	if(WINE_EXECUTABLE AND EXISTS "${MINGW_DIR}/tgf.exe")
		add_test(NAME tgf_wine_parity
			COMMAND sh
				"${CMAKE_CURRENT_SOURCE_DIR}/parity/tgf_wine_parity.sh"
				$<TARGET_FILE:tgf>
				"${MINGW_DIR}/tgf.exe"
				"${PROJECT_SOURCE_DIR}/src/format/json/json.tgf")
		if(Python3_EXECUTABLE)
			add_test(NAME json_stdout_bytes_wine
				COMMAND "${Python3_EXECUTABLE}"
					"${CMAKE_CURRENT_SOURCE_DIR}/parity/json_stdout_bytes.py"
					"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tiny.tgf"
					"${WINE_EXECUTABLE}" "${MINGW_DIR}/tgf.exe")
		endif()
	endif()
endif()

# The REPL and schema tests need the modules of tests/requirements.txt. When
# the configure interpreter lacks them, dep-test-python makes a venv with them.
# Without the venv these tests are not built, or with
# TAU_PARSER_TEST_PYTHON_REQUIRED the configure fails.
if(TARGET tgf AND NOT WIN32)
	set(TAU_PARSER_TEST_PYTHON "${Python3_EXECUTABLE}")
	set(_py_deps_missing 1)
	if(TAU_PARSER_TEST_PYTHON)
		execute_process(
			COMMAND "${TAU_PARSER_TEST_PYTHON}" -c
				"import pexpect, pyte, jsonschema, referencing"
			RESULT_VARIABLE _py_deps_missing
			OUTPUT_QUIET ERROR_QUIET)
	endif()
	if(_py_deps_missing)
		set(TAU_PARSER_TEST_PYTHON "")
		set(_out "")
		if(TAU_PARSER_BASH)
			execute_process(
				COMMAND "${TAU_PARSER_BASH}"
					"${PROJECT_SOURCE_DIR}/scripts/dep-test-python.sh"
				RESULT_VARIABLE _rc
				OUTPUT_VARIABLE _out)
			if(_rc EQUAL 0 AND _out MATCHES "test python: ([^\n]*)")
				set(TAU_PARSER_TEST_PYTHON "${CMAKE_MATCH_1}")
			endif()
		endif()
		if(NOT TAU_PARSER_TEST_PYTHON)
			# a host without uv or without the network still builds the
			# other tests; CI sets the option, so there it is an error
			if(TAU_PARSER_TEST_PYTHON_REQUIRED)
				message(FATAL_ERROR "cannot make the test Python venv; see the output above.\n${_out}")
			endif()
			message(WARNING "cannot make the test Python venv, so the REPL and schema tests are not built; see the output above.\n${_out}")
		endif()
	endif()
	message(STATUS "Test Python: ${TAU_PARSER_TEST_PYTHON}")
endif()

# Native REPL tests - python3 + pexpect/pyte.
if(TARGET tgf AND NOT WIN32 AND TAU_PARSER_TEST_PYTHON)
	# Legacy (-X) REPL keybindings - no FTXUI required.
	add_test(NAME repl_keybindings_test
		COMMAND "${TAU_PARSER_TEST_PYTHON}"
			"${CMAKE_CURRENT_SOURCE_DIR}/repl/test_repl_keybindings.py"
			$<TARGET_FILE:tgf>
			"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tau.tgf")
	tau_parser_asan_test(repl_keybindings_test tgf)
	# The job control of a shell with no shell, for the job checks on macOS.
	set(job_helper "")
	set(job_helper_arg "")
	if(NOT EMSCRIPTEN)
		add_executable(job_control_helper job_control_helper.cpp)
		target_compile_features(job_control_helper PRIVATE cxx_std_23)
		set(job_helper job_control_helper)
		set(job_helper_arg --job-helper $<TARGET_FILE:job_control_helper>)
	endif()
	if(TAU_PARSER_HAS_FTXUI_DEP)
		add_test(NAME repl_ftxui_test
			COMMAND "${TAU_PARSER_TEST_PYTHON}"
				"${CMAKE_CURRENT_SOURCE_DIR}/repl/test_repl_ftxui.py"
				$<TARGET_FILE:tgf>
				"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tau.tgf")
		tau_parser_asan_test(repl_ftxui_test tgf)
		# the script gives its groups, so a group cannot miss its test
		set(_async_script
			"${CMAKE_CURRENT_SOURCE_DIR}/repl/test_repl_ftxui_async.py")
		set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
			"${_async_script}")
		execute_process(
			COMMAND "${TAU_PARSER_TEST_PYTHON}" "${_async_script}"
				--list-groups
			RESULT_VARIABLE _rc
			OUTPUT_VARIABLE _out
			ERROR_VARIABLE _err)
		string(STRIP "${_out}" _async_groups)
		string(REPLACE "\n" ";" _async_groups "${_async_groups}")
		if(NOT _rc EQUAL 0 OR NOT _async_groups)
			message(FATAL_ERROR "test_repl_ftxui_async.py --list-groups "
				"gave no groups (exit ${_rc}).\n${_out}${_err}")
		endif()
		foreach(_group IN LISTS _async_groups)
			add_test(NAME repl_ftxui_async_${_group}
				COMMAND "${TAU_PARSER_TEST_PYTHON}" "${_async_script}"
					$<TARGET_FILE:repl_ftxui_async_fixture> ${job_helper_arg}
					--group ${_group})
			# the async fixture loads no tau.tgf, so it needs no lock
			set_tests_properties(repl_ftxui_async_${_group}
				PROPERTIES TIMEOUT 300)
			tau_parser_asan_test(repl_ftxui_async_${_group}
				repl_ftxui_async_fixture ${job_helper})
		endforeach()
		add_test(NAME repl_ftxui_thread_test
			COMMAND "${TAU_PARSER_TEST_PYTHON}"
				"${CMAKE_CURRENT_SOURCE_DIR}/repl/test_repl_ftxui_thread.py"
				$<TARGET_FILE:repl_ftxui_async_fixture>)
		tau_parser_asan_test(repl_ftxui_thread_test repl_ftxui_async_fixture)
		add_test(NAME repl_ftxui_drain_test
			COMMAND "${TAU_PARSER_TEST_PYTHON}"
				"${CMAKE_CURRENT_SOURCE_DIR}/repl/test_repl_ftxui_drain.py"
				$<TARGET_FILE:tgf>
				"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tau.tgf")
		tau_parser_asan_test(repl_ftxui_drain_test tgf)
	endif()
	# tau.tgf is large; serialize REPL tests and allow generous load time.
	set_tests_properties(repl_keybindings_test
		PROPERTIES TIMEOUT 300 RESOURCE_LOCK repl_tau)
	if(TAU_PARSER_HAS_FTXUI_DEP)
		set_tests_properties(repl_ftxui_test
				repl_ftxui_thread_test repl_ftxui_drain_test
			PROPERTIES TIMEOUT 300 RESOURCE_LOCK repl_tau)
	endif()
	# The stop of the REPL must reach the shell, also on macOS.
	if(NOT EMSCRIPTEN)
		find_package(Threads REQUIRED)
		add_executable(stop_report_probe stop_report_probe.cpp)
		target_compile_features(stop_report_probe PRIVATE cxx_std_23)
		target_link_libraries(stop_report_probe PRIVATE Threads::Threads)
		add_test(NAME stop_report_test
			COMMAND "${TAU_PARSER_TEST_PYTHON}"
				"${CMAKE_CURRENT_SOURCE_DIR}/repl/test_stop_report.py"
				$<TARGET_FILE:stop_report_probe>
				$<TARGET_FILE:job_control_helper>)
		# 20 runs of at most 10 s, each with up to 30 s of ps output
		set_tests_properties(stop_report_test PROPERTIES TIMEOUT 900)
		tau_parser_asan_test(stop_report_test
			stop_report_probe job_control_helper)
	endif()
endif()

# Validate real tgf JSON output against the AST schema and the API schema.
if(TARGET tgf AND NOT WIN32 AND TAU_PARSER_TEST_PYTHON)
	add_test(NAME ast_schema_check
		COMMAND "${TAU_PARSER_TEST_PYTHON}"
			"${CMAKE_CURRENT_SOURCE_DIR}/schema_check.py"
			"--ast"
			"$<TARGET_FILE:tgf>"
			"${PROJECT_SOURCE_DIR}/tests/fixtures/ambig.tgf"
			"${PROJECT_SOURCE_DIR}/src/format/ast.json/ast.schema.json")
	add_test(NAME tgf_api_schema_check
		COMMAND "${TAU_PARSER_TEST_PYTHON}"
			"${CMAKE_CURRENT_SOURCE_DIR}/schema_check.py"
			"--api"
			"$<TARGET_FILE:tgf>"
			"${PROJECT_SOURCE_DIR}/tests/fixtures/ambig.tgf"
			"${PROJECT_SOURCE_DIR}/src/format/tgf_api.json/tgf_api.schema.json"
			"${PROJECT_SOURCE_DIR}/src/format/json/report.schema.json"
			"${PROJECT_SOURCE_DIR}/src/format/ast.json/ast.schema.json")
endif()

add_test(NAME tau_manifest_input_id
	COMMAND ${CMAKE_COMMAND} -P
		"${CMAKE_CURRENT_SOURCE_DIR}/tau-manifest-self-check.cmake"
		"${PROJECT_SOURCE_DIR}/cmake/tau-manifest.cmake"
		"${CMAKE_CURRENT_BINARY_DIR}")

if(NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	add_test(NAME store_include_paths
		COMMAND ${CMAKE_COMMAND} -P
			"${CMAKE_CURRENT_SOURCE_DIR}/store-includes-self-check.cmake"
			"${PROJECT_SOURCE_DIR}/cmake/parser-deps.cmake"
			"${CMAKE_GENERATOR}"
			"${CMAKE_C_COMPILER}")
	set_tests_properties(store_include_paths PROPERTIES TIMEOUT 180)
endif()

add_test(NAME tau_toolchain_guard
	COMMAND ${CMAKE_COMMAND} -P
		"${CMAKE_CURRENT_SOURCE_DIR}/tau-toolchain-guard-self-check.cmake"
		"${PROJECT_SOURCE_DIR}/cmake/tau-toolchain-guard.cmake"
		"${CMAKE_CURRENT_BINARY_DIR}")

add_test(NAME examples_cache_keep
	COMMAND ${CMAKE_COMMAND}
		-DSOURCE=${PROJECT_SOURCE_DIR}
		-DTMPDIR=${CMAKE_CURRENT_BINARY_DIR}
		-DPython3_EXECUTABLE=${Python3_EXECUTABLE}
		-DGENERATOR=${CMAKE_GENERATOR}
		-DCXX=${CMAKE_CXX_COMPILER}
		-DCC=${CMAKE_C_COMPILER}
		-P ${CMAKE_CURRENT_SOURCE_DIR}/examples-cache-self-check.cmake)
# COST: the seconds on the slowest CI runner, as for the doctests above.
set_tests_properties(examples_cache_keep PROPERTIES COST 168)

# LOCAL store primitive: another pure, hermetic self-check with the same
# build-local temp dir.
add_test(NAME tau_store_local
	COMMAND ${CMAKE_COMMAND} -P
		"${CMAKE_CURRENT_SOURCE_DIR}/tau-store-self-check.cmake"
		"${PROJECT_SOURCE_DIR}/cmake/tau-store.cmake"
		"${CMAKE_CURRENT_BINARY_DIR}")
set_tests_properties(tau_store_local PROPERTIES COST 65)

# Who decides TAU_PARSER_BUILD_SERVE over a series of configures of a fixture
# project: the rules, or a value the user gave.
add_test(NAME serve_option
	COMMAND ${CMAKE_COMMAND} -P
		"${CMAKE_CURRENT_SOURCE_DIR}/serve-option-self-check.cmake"
		"${PROJECT_SOURCE_DIR}/cmake/serve-option.cmake"
		"${CMAKE_CURRENT_BINARY_DIR}"
		"${CMAKE_GENERATOR}")

# The Argon2 package of the SDK. A cross build runs it through the emulator
# of the toolchain.
if(TARGET Argon2::Argon2)
	add_executable(test_argon2id_vectors argon2id_vectors.c)
	target_link_libraries(test_argon2id_vectors PRIVATE Argon2::Argon2)
	add_test(NAME argon2id_vectors COMMAND test_argon2id_vectors)
endif()

# A TLS prefix with no is_boringssl.h fails the configure. The fixture uses the
# host C compiler.
if(NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	add_test(NAME boringssl_prefix
		COMMAND ${CMAKE_COMMAND} -P
			"${CMAKE_CURRENT_SOURCE_DIR}/boringssl-prefix-self-check.cmake"
			"${PROJECT_SOURCE_DIR}/cmake/parser-deps.cmake"
			"${CMAKE_CURRENT_BINARY_DIR}"
			"${CMAKE_GENERATOR}"
			"${CMAKE_C_COMPILER}")
endif()

# The node command of the wasm tests: read-only, and with emcc's own
# configuration reader when the shared emsdk exists.
if(EMSCRIPTEN_DIR)
	set(_emscripten_dir "${EMSCRIPTEN_DIR}")
else()
	set(_emscripten_dir
		"${TAU_SHARED_PREFIX_RESOLVED}/emsdk/upstream/emscripten")
endif()
add_test(NAME emsdk_node_command
	COMMAND ${CMAKE_COMMAND} -P
		"${CMAKE_CURRENT_SOURCE_DIR}/emsdk-node-self-check.cmake"
		"${PROJECT_SOURCE_DIR}/cmake/emsdk-node.cmake"
		"${CMAKE_CURRENT_BINARY_DIR}"
		"${_emscripten_dir}")

include(ctest-test-defaults)
tau_set_script_job_tests(examples_cache_keep tau_store_local)

# An installed SDK builds a consumer of its net declarations, natively without
# net and on wasm with the browser transport. Both are cmake scripts on the
# host, so the wasm one registers in the wasm build too.
if(NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	# The two store builds run side by side, so they share the cores with the
	# main build. Only the Ninja generators use the pool.
	set_property(GLOBAL APPEND PROPERTY JOB_POOLS tau_test_store=2)
	# The store scripts require both values, so a call without them fails.
	set(_tau_test_compiler_launcher_args
		"-DC_COMPILER_LAUNCHER=${CMAKE_C_COMPILER_LAUNCHER}"
		"-DCXX_COMPILER_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER}")
	add_test(NAME tau_deps_parser_sdk_unicode16
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/tau-deps-parser-sdk-unicode16"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DCC=${CMAKE_C_COMPILER}"
			"-DJOBS=${TAU_BUILD_JOBS_RESOLVED}"
			"-DUNORDERED_DENSE_SOURCE=${unordered_dense_SOURCE_DIR}"
			"-DUNORDERED_DENSE_DIR=${unordered_dense_DIR}"
			${_tau_test_compiler_launcher_args}
			-P "${CMAKE_CURRENT_SOURCE_DIR}/tau-deps-parser-sdk-self-check.cmake")
	# It runs CMake configures and compiles no target. The slowest CI runner
	# needs about 100 s, so a run past 300 s is a hang.
	tau_set_subproject_tests(tau_deps_parser_sdk_unicode16 TIMEOUT 300)
	set_tests_properties(tau_deps_parser_sdk_unicode16 PROPERTIES COST 93)
	# The producer of the tgf package needs the parser commit. The build fills
	# the store, so the test only resolves the package.
	if(EXISTS "${PROJECT_SOURCE_DIR}/.git"
			OR NOT "$ENV{TAU_PARSER_COMMIT}" STREQUAL "")
		add_custom_target(tau_test_host_tgf ALL
			COMMAND "${CMAKE_COMMAND}"
				"-DSOURCE=${PROJECT_SOURCE_DIR}"
				"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/tau-test-host-tgf"
				"-DGENERATOR=${CMAKE_GENERATOR}"
				"-DCXX=${CMAKE_CXX_COMPILER}"
				"-DCC=${CMAKE_C_COMPILER}"
				"-DJOBS=${TAU_BUILD_JOBS_RESOLVED}"
				${_tau_test_compiler_launcher_args}
				-DFILL_ONLY=ON
				-P "${CMAKE_CURRENT_SOURCE_DIR}/tau-deps-host-tgf-self-check.cmake"
			COMMENT "Filling the store with the host tgf package"
			JOB_POOL tau_test_store
			VERBATIM)
		# cl and clang-cl give the producer the compile commands of this build,
		# so a compiler launcher reuses the objects when it starts after them.
		# Each other build reuses nothing, so its producer starts early.
		if(MSVC AND NOT "${CMAKE_CXX_COMPILER_LAUNCHER}" STREQUAL "")
			foreach(_tau_test_host_tgf_dep IN ITEMS tauparser_static tgf)
				if(TARGET ${_tau_test_host_tgf_dep})
					add_dependencies(tau_test_host_tgf ${_tau_test_host_tgf_dep})
				endif()
			endforeach()
		endif()
	endif()
	add_test(NAME tau_deps_host_tgf
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/tau-deps-host-tgf"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DCC=${CMAKE_C_COMPILER}"
			"-DEMSCRIPTEN_DIR=${_emscripten_dir}"
			"-DJOBS=${TAU_BUILD_JOBS_RESOLVED}"
			${_tau_test_compiler_launcher_args}
			-P "${CMAKE_CURRENT_SOURCE_DIR}/tau-deps-host-tgf-self-check.cmake")
	set_tests_properties(tau_deps_host_tgf PROPERTIES
		SKIP_REGULAR_EXPRESSION "tau-deps host-tgf: cross skipped")
	add_test(NAME tau_deps_doctest_consumer
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/tau-deps-doctest-consumer"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DJOBS=${TAU_BUILD_JOBS_RESOLVED}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/doctest-consumer-self-check.cmake")
	set(_tau_test_sdk_measure_arg "")
	if(TAU_PARSER_TEST_SDK_MEASURE)
		set(_tau_test_sdk_measure_arg -DSDK_MEASURE=ON)
	endif()
	add_test(NAME sdk_consumer_no_net
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/sdk-consumer-no-net"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DCC=${CMAKE_C_COMPILER}"
			"-DJOBS=${TAU_BUILD_JOBS_RESOLVED}"
			"-DC_LAUNCHER=${CMAKE_C_COMPILER_LAUNCHER}"
			"-DCXX_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER}"
			"-DUNORDERED_DENSE_SOURCE=${unordered_dense_SOURCE_DIR}"
			"-DUNORDERED_DENSE_PREFIX=${TAU_PARSER_UNORDERED_DENSE_PREFIX}"
			${_tau_test_sdk_measure_arg}
			${_tau_test_compiler_launcher_args}
			-P "${CMAKE_CURRENT_SOURCE_DIR}/sdk-consumer-self-check.cmake")
	set_tests_properties(sdk_consumer_no_net PROPERTIES COST 330)
	add_test(NAME version_license_stale
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/version-license-stale"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DCC=${CMAKE_C_COMPILER}"
			"-DUNORDERED_DENSE_SOURCE=${unordered_dense_SOURCE_DIR}"
			"-DUNORDERED_DENSE_PREFIX=${TAU_PARSER_UNORDERED_DENSE_PREFIX}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/version-license-stale-self-check.cmake")
	# The build installs the SDK with tgf one time. The test builds only its
	# consumer.
	set(_tau_test_sdk_dir "${CMAKE_CURRENT_BINARY_DIR}/tau-test-sdk")
	# The store gives the SDK the include paths of this build, so the compiler
	# cache reuses the tgf objects too.
	set(_tau_test_sdk_main_args "")
	if(TAU_PARSER_TEST_SDK_MAIN_SETTINGS)
		if(NOT TAU_PARSER_DEPS_FROM_STORE)
			message(FATAL_ERROR "TAU_PARSER_TEST_SDK_MAIN_SETTINGS=ON needs "
				"-DTAU_PARSER_DEPS_FROM_STORE=ON")
		endif()
		set(_tau_test_sdk_main_args -DSDK_MAIN_SETTINGS=ON
			"-DDONT_USE_FTXUI=${TAU_PARSER_DONT_USE_FTXUI}"
			"-DBUILD_SERVE=${TAU_PARSER_BUILD_SERVE}"
			"-DFTXUI_PREFIX=${TAU_PARSER_FTXUI_PREFIX}"
			"-DBOOST_INCLUDE_DIR=${TAU_BOOST_INCLUDE_DIR}"
			"-DBOOST_HEADERS_PREFIX=${TAU_PARSER_BOOST_HEADERS_PREFIX}"
			"-DBORINGSSL_PREFIX=${TAU_PARSER_BORINGSSL_PREFIX}")
	endif()
	add_custom_target(tau_test_sdk ALL
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${_tau_test_sdk_dir}"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DCC=${CMAKE_C_COMPILER}"
			"-DJOBS=${TAU_BUILD_JOBS_RESOLVED}"
			"-DUNORDERED_DENSE_SOURCE=${unordered_dense_SOURCE_DIR}"
			"-DUNORDERED_DENSE_PREFIX=${TAU_PARSER_UNORDERED_DENSE_PREFIX}"
			${_tau_test_sdk_main_args}
			${_tau_test_compiler_launcher_args}
			-P "${CMAKE_CURRENT_SOURCE_DIR}/sdk-test-install.cmake"
		COMMENT "Installing the SDK of the SDK consumer tests"
		JOB_POOL tau_test_store
		VERBATIM)
	# The SDK compiles objects of these targets again. It starts after them,
	# so that the compiler cache holds their objects also in a cold build.
	foreach(_tau_test_sdk_dep IN ITEMS tauparser_static tgf)
		if(TARGET ${_tau_test_sdk_dep})
			add_dependencies(tau_test_sdk ${_tau_test_sdk_dep})
		endif()
	endforeach()
	add_test(NAME sdk_generate_parser_consumer
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/sdk-generate-parser-consumer"
			"-DSDK_DIR=${_tau_test_sdk_dir}"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DCC=${CMAKE_C_COMPILER}"
			"-DJOBS=${TAU_BUILD_JOBS_RESOLVED}"
			"-DUNORDERED_DENSE_SOURCE=${unordered_dense_SOURCE_DIR}"
			${_tau_test_compiler_launcher_args}
			-P "${CMAKE_CURRENT_SOURCE_DIR}/sdk-generate-parser-self-check.cmake")
	set(_tau_test_tgf_arg "")
	if(TARGET tgf)
		set(_tau_test_tgf_arg "-DTGF=$<TARGET_FILE:tgf>")
	endif()
	add_test(NAME header_only_include_consumer
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/header-only-include-consumer"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DCC=${CMAKE_C_COMPILER}"
			"-DJOBS=${TAU_BUILD_JOBS_RESOLVED}"
			"-DUNORDERED_DENSE_SOURCE=${unordered_dense_SOURCE_DIR}"
			"-DUNORDERED_DENSE_PREFIX=${TAU_PARSER_UNORDERED_DENSE_PREFIX}"
			${_tau_test_tgf_arg}
			${_tau_test_compiler_launcher_args}
			-P "${CMAKE_CURRENT_SOURCE_DIR}/header-only-include-self-check.cmake")
	tau_set_subproject_tests(tau_deps_host_tgf
		tau_deps_doctest_consumer sdk_consumer_no_net
		sdk_generate_parser_consumer header_only_include_consumer
		version_license_stale)
	set_tests_properties(header_only_include_consumer PROPERTIES COST 35)
	set_tests_properties(sdk_generate_parser_consumer PROPERTIES COST 29)
	# With the measures, the test reuses the objects of the main build, so it
	# stays in the job that makes them.
	if(NOT TAU_PARSER_TEST_SDK_MEASURE)
		tau_set_script_job_tests(sdk_consumer_no_net)
	endif()
endif()
if(NOT CMAKE_CROSSCOMPILING OR EMSCRIPTEN)
	add_test(NAME sdk_consumer_wasm_net
		COMMAND "${CMAKE_COMMAND}"
			"-DMODE=wasm"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/sdk-consumer-wasm-net"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DEMSCRIPTEN_DIR=${_emscripten_dir}"
			"-DJOBS=${TAU_BUILD_JOBS_RESOLVED}"
			"-DC_LAUNCHER=${CMAKE_C_COMPILER_LAUNCHER}"
			"-DCXX_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER}"
			"-DUNORDERED_DENSE_SOURCE=${unordered_dense_SOURCE_DIR}"
			"-DUNORDERED_DENSE_PREFIX=${TAU_PARSER_UNORDERED_DENSE_PREFIX}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/sdk-consumer-self-check.cmake")
	set_tests_properties(sdk_consumer_wasm_net PROPERTIES
		SKIP_REGULAR_EXPRESSION "sdk-consumer: skipped"
		COST 149)
	tau_set_subproject_tests(sdk_consumer_wasm_net)
endif()

# A consumer that adds the parser with add_subdirectory runs a producer from its
# own folder with no TAU_BASH. The fake producer builds nothing.
if(NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	add_test(NAME tau_deps_subdirectory_bash
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/tau-deps-subdirectory-bash"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DCC=${CMAKE_C_COMPILER}"
			"-DUNORDERED_DENSE_SOURCE=${unordered_dense_SOURCE_DIR}"
			"-DUNORDERED_DENSE_PREFIX=${TAU_PARSER_UNORDERED_DENSE_PREFIX}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/tau-deps-subdirectory-self-check.cmake")
endif()

# The prefix check and the target of the Argon2 export, and the package checks
# of the SDK install. Each case configures with a fake package.
if(NOT CMAKE_CROSSCOMPILING AND NOT EMSCRIPTEN)
	add_test(NAME argon2_export
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			"-DCC=${CMAKE_C_COMPILER}"
			"-DCXX=${CMAKE_CXX_COMPILER}"
			"-DUNORDERED_DENSE_SOURCE=${unordered_dense_SOURCE_DIR}"
			"-DUNORDERED_DENSE_PREFIX=${TAU_PARSER_UNORDERED_DENSE_PREFIX}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/argon2-export-self-check.cmake")
endif()

# dep_ensure shell bridge: hermetic, fake producer, build-local scratch prefix.
# Skipped only when bash is unavailable.
find_program(TAU_TEST_BASH bash NO_CACHE)
if(TAU_TEST_BASH)
	add_test(NAME tau_dep_ensure
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/tau-dep-ensure-self-check.sh")
	set_tests_properties(tau_dep_ensure PROPERTIES COST 225)
	# The license texts of the parser packages and their part in the package id,
	# with a fake cmake and a fake compiler. The real cmake builds only the
	# licenses folder of the wasm package.
	add_test(NAME parser_licenses
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/parser-licenses-self-check.sh"
			"${CMAKE_COMMAND}" "${CMAKE_GENERATOR}")
	# A cached store prefix follows the store id of its recipe, with a stub
	# recipe and a build-local store.
	add_test(NAME store_prefix_identity
		COMMAND "${CMAKE_COMMAND}"
			"-DSOURCE=${PROJECT_SOURCE_DIR}"
			"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/store-prefix-identity"
			"-DGENERATOR=${CMAKE_GENERATOR}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/store-prefix-identity-self-check.cmake")
	# Compiler stubs keep identity checks independent of the installed toolchain.
	add_test(NAME dep_build_self_check
		COMMAND "${TAU_TEST_BASH}"
			"${PROJECT_SOURCE_DIR}/scripts/dep-build-self-check.sh")
	set_tests_properties(dep_build_self_check PROPERTIES TIMEOUT 30)
	# The option guards of the Argon2 producer, with a fake compiler.
	add_test(NAME argon2_producer
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/argon2-producer-self-check.sh")
	# Without the check, each Windows DLL with argon2.lib can export its API.
	add_test(NAME argon2_no_exports
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/argon2-no-exports-self-check.sh")
	# Transport round-trip and its failure paths: export, import, verify, a
	# forced mode loss, a truncated archive, a content corruption, and a missing
	# expected entry.
	add_test(NAME tau_store_transport
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/store-transport-self-check.sh")
	# Remote store bridge: the <dep>-<id> tag naming and the "remote miss
	# builds" rule, with a fake oras on PATH.
	add_test(NAME tau_store_remote
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/store-remote-self-check.sh")
	set_tests_properties(tau_store_remote PROPERTIES COST 49)
	# A header-only package keeps its store id over tool versions, and a
	# compiled package does not.
	add_test(NAME tau_store_identity
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/store-identity-self-check.sh")
	set_tests_properties(tau_store_identity PROPERTIES COST 150)
	add_test(NAME audit_store_paths
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/audit-store-paths-self-check.sh")
	# ./dev specialize picks a static library build unless the caller names a
	# library kind, with a fake cmake on PATH.
	add_test(NAME specialize_wrapper_library_kind
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/specialize-wrapper-self-check.sh")
	add_test(NAME specialize_help
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/specialize-help-self-check.sh")
	# A -D interpreter of ./dev preset wins over the default choice, with a
	# fake cmake on PATH.
	add_test(NAME preset_python
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/preset-python-self-check.sh")
	# The keep-going argument of ./dev on each build line, with a fake cmake on
	# PATH.
	add_test(NAME dev_keep_going
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/dev-keep-going-self-check.sh")
	# The build folder that ./dev takes for each configure preset.
	add_test(NAME dev_preset_dir
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/dev-preset-dir-self-check.sh")
	# ./dev finds its script beside a folder with the name of the script.
	add_test(NAME dev_resolve_script
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/dev-resolve-script-self-check.sh")
	# The release workflow must pin a new tag to the built commit.
	add_test(NAME release_workflow_publish_target
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/release-workflow-self-check.sh")
	# Without the base folder, the store sub-builds of CI compile each object
	# again.
	add_test(NAME test_workflow_ccache_base
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/release-workflow-self-check.sh"
			ccache-base)
	# Tool layers in the actions cache push the ccache entries out of its space.
	add_test(NAME test_workflow_tool_cache
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/release-workflow-self-check.sh"
			tool-cache)
	# The cl test job pulls the host tgf package of another job only when both
	# jobs compute the same package id.
	add_test(NAME test_workflow_host_tgf
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/release-workflow-self-check.sh"
			host-tgf)
	# The real WebSocket test skips with no error when its wasm output is
	# missing.
	add_test(NAME test_workflow_wasm_websocket
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/release-workflow-self-check.sh"
			wasm-websocket)
	# A wrong trigger leaves a branch with no test, and a wrong nightly gate
	# packages a commit that did not pass.
	add_test(NAME test_workflow_ci_runs
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/release-workflow-self-check.sh"
			ci-runs)
	add_test(NAME dep_scrub_baked_paths
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/dep-scrub-baked-paths-self-check.sh")
	# It builds two fixture libraries into a scratch store.
	add_test(NAME dep_cmake_package
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/dep-cmake-package-self-check.sh")
	set_tests_properties(dep_cmake_package PROPERTIES
		SKIP_REGULAR_EXPRESSION "dep-cmake-package self-check: skipped"
		COST 184)
	set_tests_properties(dep_scrub_baked_paths PROPERTIES COST 69)
	set_tests_properties(store_prefix_identity PROPERTIES COST 63)
	set_tests_properties(preset_python PROPERTIES COST 37)
	set_tests_properties(audit_store_paths PROPERTIES COST 34)
	tau_set_script_job_tests(tau_dep_ensure dep_cmake_package
		tau_store_identity tau_store_remote tau_store_transport
		dep_scrub_baked_paths store_prefix_identity audit_store_paths
		preset_python specialize_wrapper_library_kind specialize_help
		dev_keep_going dev_preset_dir dev_resolve_script)
	# Two jobs share the tests, so each test must run in exactly one of them.
	add_test(NAME test_workflow_script_job
		COMMAND "${TAU_TEST_BASH}"
			"${CMAKE_CURRENT_SOURCE_DIR}/release-workflow-self-check.sh"
			script-job "${CMAKE_CTEST_COMMAND}" "${CMAKE_BINARY_DIR}")
endif()

if(TAU_PARSER_BUILD_NET)
	add_subdirectory(net)
endif()
if(TAU_PARSER_BUILD_FUZZ)
	add_subdirectory(fuzz)
endif()

include(ctest-test-defaults)
tau_set_test_defaults()
