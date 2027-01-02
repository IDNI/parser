// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT
#include "quiet_doctest.h"
#include "failing_new.h"
#include "format/json/json.h"
#include "parse_defaults.h"

#include <charconv>
#include <cstddef>
#include <cstdio>
#include <iostream>
#include <new>
#include <optional>
#include <string>
#include <string_view>

// A WebAssembly build with no pthreads cannot start a std::thread.
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define FIRST_READ_THREADS_TEST 1
#	include <thread>
#endif

using namespace idni;
using code = diagnostics::code;

namespace {

// The steps that this process takes of each sweep. The argument
// --sweep-part=p/n gives one part, so ctest runs a long sweep in n entries.
struct sweep_part {
	std::size_t part = 0;
	std::size_t parts = 1;

	bool has(std::size_t nth) const { return nth % parts == part; }

	static std::optional<sweep_part> parse(std::string_view text) {
		sweep_part r;
		const char* const end = text.data() + text.size();
		const auto p = std::from_chars(text.data(), end, r.part);
		if (p.ec != std::errc{} || p.ptr == end || *p.ptr != '/')
			return std::nullopt;
		const auto n = std::from_chars(p.ptr + 1, end, r.parts);
		if (n.ec != std::errc{} || n.ptr != end || r.part >= r.parts)
			return std::nullopt;
		return r;
	}
};

sweep_part sweep;

// The count of the failures of a sweep: each allocation of f fails in turn,
// until a call has no failed allocation.
template <typename F>
std::size_t bad_alloc_sweep(F f) {
	std::size_t failures = 0;
	for (std::size_t nth = 1; ; ++nth) {
		if (!sweep.has(nth)) continue;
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
		if (failed) {
			++failures;
			continue;
		}
		// a success with a failed allocation would hide a fault
		REQUIRE(calls < nth);
		return failures;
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

TEST_SUITE("sweep_part") {

TEST_CASE("the parts of a sweep take each step one time") {
	for (std::size_t parts = 1; parts <= 12; ++parts)
		for (std::size_t nth = 1; nth <= 100; ++nth) {
			std::size_t count = 0;
			for (std::size_t part = 0; part < parts; ++part)
				count += sweep_part{ part, parts }.has(nth);
			INFO((std::string("nth=") + std::to_string(nth) + " parts="
				+ std::to_string(parts)));
			CHECK(count == 1);
		}
}

TEST_CASE("a sweep part has the form p/n with p below n") {
	const auto r = sweep_part::parse("2/5");
	REQUIRE(r.has_value());
	CHECK(r->part == 2);
	CHECK(r->parts == 5);
	for (const char* text : { "", "1", "1/", "/2", "a/2", "1/b", "1/2x", "-1/2",
		"0/0", "2/2", "3/2", "0/99999999999999999999999" })
	{
		INFO(std::string(text));
		CHECK_FALSE(sweep_part::parse(text).has_value());
	}
}

}

// The suites below are long sweeps, so ctest runs each one in parts.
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
	std::size_t failures = 0;
	for (std::size_t nth = 1; nth <= total; ++nth) {
		if (!sweep.has(nth)) continue;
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
		++failures;
	}
	std::string text;
	std::thread([&] { text = read_text("[1]"); }).join();
	CHECK(text == "[1]");
	std::printf("first start of the JSON reader: %zu failures of %zu\n",
		failures, total);
	CHECK((failures > 0) != idni::testing::skip_under_thread_sanitizer);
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
	std::size_t failures = 0;
	bool failed = true;
	for (std::size_t nth = 1; failed; ++nth) {
		if (!sweep.has(nth)) continue;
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
		failures += failed;
		CHECK_FALSE(escaped);
		// a success with a failed allocation would hide a fault
		CHECK(success != failed);
		CHECK(oom == failed);
		CHECK(next == doc);
		CHECK(before == last);
		last = doc;
	}
	std::printf("first JSON read on a new thread: %zu failures\n", failures);
	CHECK((failures > 0) != idni::testing::skip_under_thread_sanitizer);
}

}
#endif

int main(int argc, char** argv) {
	if (auto r = load_parse_defaults("TGF_"); r.has_error()) {
		r.report().print(std::cerr);
		return 1;
	}
	constexpr std::string_view option = "--sweep-part=";
	for (int i = 1; i < argc; ++i) {
		const std::string_view arg = argv[i];
		if (!arg.starts_with(option)) continue;
		const auto part = sweep_part::parse(arg.substr(option.size()));
		if (!part) {
			std::cerr << "expected --sweep-part=p/n with p < n, got "
				<< arg << '\n';
			return 2;
		}
		sweep = *part;
	}
	return doctest::Context(argc, argv).run();
}
