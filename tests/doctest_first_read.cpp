// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "failing_new.h"
#include "format/json/json.h"

#include <cstddef>
#include <cstdio>
#include <new>
#include <string>

// A WebAssembly build with no pthreads cannot start a std::thread.
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define FIRST_READ_THREADS_TEST 1
#	include <thread>
#endif

using namespace idni;
using code = diagnostics::code;

namespace {

// The count of the steps of a sweep: each allocation of f fails in turn, until
// a call has no failed allocation.
template <typename F>
std::size_t bad_alloc_sweep(F f) {
	for (std::size_t nth = 1; ; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		bool failed = false;
		std::size_t calls = 0;
		try {
			allocation_scope allocations(nth);
			f();
			calls = new_calls;
		} catch (const std::bad_alloc&) {
			failed = true;
		}
		if (failed) continue;
		// a success with a failed allocation would hide a fault
		REQUIRE(calls < nth);
		return nth - 1;
	}
}

} // namespace

#ifdef FIRST_READ_THREADS_TEST
// The text of a read, or an empty text after an error.
static std::string read_text(const std::string& doc) {
	using format::json::tree;
	auto r = tree::get(doc.c_str());
	return r.has_value() ? tree::get(r.value()).to_str() : std::string();
}

// A thread case still runs under the thread sanitizer, with no failure.
static void thread_sanitizer_line() {
	if (idni::testing::skip_under_thread_sanitizer)
		MESSAGE(std::string("no allocation fails under the thread sanitizer"));
}
#endif

// Each suite is an own ctest entry, because both sweeps are long.
TEST_SUITE("reader_start") {

// This case comes first, because each static of the reader must be cold. A
// static that is ready allocates no more, so each one gets its own sweep.
TEST_CASE("each failed allocation in the data of the JSON reader gives a bad_alloc"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	namespace data = json_parser_data;
	std::size_t steps = 0;
	steps += bad_alloc_sweep([] { (void)data::symbol_names(); });
	steps += bad_alloc_sweep([] { (void)data::nts(); });
	steps += bad_alloc_sweep([] { (void)data::terminals(); });
	steps += bad_alloc_sweep([] { (void)data::char_classes(); });
	steps += bad_alloc_sweep([] { (void)data::grammar_options(); });
	steps += bad_alloc_sweep([] { (void)data::start_symbol(); });
	steps += bad_alloc_sweep([] { (void)data::productions(); });
	std::printf("data of the JSON reader: %zu failures\n", steps);
	CHECK(steps > 0);
}

#ifdef FIRST_READ_THREADS_TEST
// The prototype stays cold until a step has no failure, so the next step is
// the next start on a new thread. A read between two steps would warm it.
TEST_CASE("each failed allocation in the first start of the JSON reader gives a bad_alloc") {
	thread_sanitizer_line();
	std::size_t total = 0;
	{
		(void)json_parser_data::make_grammar();
		allocation_scope count(0);
		auto g = json_parser_data::make_grammar();
		(void)g->regular();
		total = new_calls;
	}
	REQUIRE((total > 0) != idni::testing::skip_under_thread_sanitizer);
	for (std::size_t nth = 1; nth <= total; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth) + " of "
			+ std::to_string(total)));
		bool failed = false;
		std::thread reader([&] {
			try {
				allocation_scope allocations(nth);
				(void)json_parser_data::make_thread_grammar();
			} catch (const std::bad_alloc&) {
				failed = true;
			}
		});
		reader.join();
		REQUIRE(failed);
	}
	std::string text;
	std::thread([&] { text = read_text("[1]"); }).join();
	CHECK(text == "[1]");
	std::printf("first start of the JSON reader: %zu failures\n", total);
}
#endif

}

#ifdef FIRST_READ_THREADS_TEST
TEST_SUITE("first_read") {

// The prototype is warm, so each step fails in the grammar of the thread, in
// the copy of its analysis, in its parser or in its first parse. The thread of
// the next step reads the text too.
TEST_CASE("each failed allocation of a first JSON read on a new thread gives out_of_memory") {
	thread_sanitizer_line();
	using format::json::tree;
	std::string last = "[1]";
	REQUIRE(read_text(last) == last);
	std::size_t nth = 1;
	for (bool failed = true; failed; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		// a new text in each step, so the tree store makes new nodes
		const std::string doc = "{\"key" + std::to_string(100000 + nth)
			+ "\":[42,true,\"value\"]}";
		bool escaped = false;
		bool success = false;
		bool oom = false;
		std::size_t calls = 0;
		std::string next, before;
		std::thread reader([&] {
			try {
				allocation_scope allocations(nth);
				auto r = tree::get(doc.c_str());
				calls = new_calls;
				success = r.has_value();
				oom = r.report().first_error_code() == code::out_of_memory;
			} catch (const std::bad_alloc&) {
				escaped = true;
			}
			next = read_text(doc);
			before = read_text(last);
		});
		reader.join();
		failed = escaped || calls >= nth;
		CHECK_FALSE(escaped);
		// a success with a failed allocation would hide a fault
		CHECK(success != failed);
		CHECK(oom == failed);
		CHECK(next == doc);
		CHECK(before == last);
		last = doc;
	}
	std::printf("first JSON read on a new thread: %zu failures\n", nth - 2);
	CHECK((nth > 2) != idni::testing::skip_under_thread_sanitizer);
}

}
#endif
