// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Unit tests for the diagnostics facility (namespace idni::diagnostics).
//
// Focused on the ergonomics surface: closing a scope_guard early, the
// measure() sugar, a null pointer as a legitimate value in result<T*>,
// forward_as<T>, a string value against a named result, take_or_error(),
// and the expected-style chain: and_then(), transform(), or_else(), value_or().

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "debug_skip.h"
#include "failing_new.h"
#include "utility/diagnostics.h"
#include "utility/program_codes.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>
#include <sstream>
#ifdef _WIN32
#	include <fcntl.h>
#	include <io.h>
#else
#	include <fcntl.h>
#	include <stdlib.h>
#	include <unistd.h>
#endif

using namespace idni::diagnostics;

TEST_SUITE("diagnostics: scope_guard::close()") {

	TEST_CASE("close() finalizes the scope before destruction") {
		report r;
		auto g = r.open("work");
		g.close();
		CHECK(r.nodes().size() == 1);
	}

	TEST_CASE("close() is idempotent") {
		report r;
		auto g = r.open("work");
		g.close();
		g.close();
		CHECK(r.nodes().size() == 1);
	}

	TEST_CASE("closing early lets a sibling scope open at the same depth") {
		report r;
		{
			auto g = r.open("first");
			g.close();
		}
		auto g2 = r.open("second");
		g2.close();
		CHECK(r.nodes().size() == 2);
		CHECK(r.nodes()[0].parent == -1);
		CHECK(r.nodes()[1].parent == -1);
	}
}

TEST_SUITE("diagnostics: measure()") {

	TEST_CASE("report::measure returns the callable's result") {
		report r;
		int v = r.measure("work", [] { return 42; });
		CHECK(v == 42);
	}

	TEST_CASE("report::measure opens and closes a timed scope") {
		report r;
		r.measure("work", [] {});
		CHECK(r.nodes().size() == 1);
		CHECK(r.nodes()[0].tag == code::info_micros);
	}

	TEST_CASE("result<T>::measure mirrors report::measure") {
		result<int> res;
		int v = res.measure("work", [] { return 7; });
		CHECK(v == 7);
		CHECK(res.report().nodes().size() == 1);
	}
}

namespace {

enum plain_enum { plain_one = 1 };

// A type with two equal overloads is not constructible, so an ambiguous
// type fails the build on the target where it is ambiguous.
template <typename T>
constexpr bool one_overload =
	std::is_constructible_v<attr_in, idni::int_t, T>
	&& std::is_constructible_v<attr, idni::int_t, T>;

static_assert(one_overload<int> && one_overload<long>
	&& one_overload<long long> && one_overload<unsigned>
	&& one_overload<unsigned long> && one_overload<unsigned long long>);
static_assert(one_overload<size_t> && one_overload<ptrdiff_t>);
static_assert(one_overload<int8_t> && one_overload<int16_t>
	&& one_overload<int32_t> && one_overload<int64_t>);
static_assert(one_overload<uint8_t> && one_overload<uint16_t>
	&& one_overload<uint32_t> && one_overload<uint64_t>);
static_assert(one_overload<bool> && one_overload<plain_enum>);

// Every member that takes a number value has one overload for T.
template <typename T>
constexpr bool one_value_overload = requires(report r, result<int> res,
	T v, idni::int_t k, std::string_view m)
{
	r.count(k, v); r.count(m, v); r.kb(k, v); r.kb(m, v);
	r.open(k, code::info_scope, v); r.open(m, code::info_scope, v);
	r.open_if(true, k, code::info_scope, v);
	r.open_if(true, m, code::info_scope, v);
	report::scope_guard(r, k, code::info_scope, v);
	r.error(code::io_error, k, v); r.error(code::io_error, m, v);
	r.warning(k, v); r.warning(m, v);
	r.warning(code::warning, k, v); r.warning(code::warning, m, v);
	r.info(k, v); r.info(m, v);
	r.info(code::info, k, v); r.info(code::info, m, v);
	res.error(code::io_error, m, v); res.with_error(code::io_error, m, v);
	res.with_assert_check_error(code::io_error, m, v);
	res.warning(m, v); res.info(m, v);
	res.open(k, code::info_scope, v); res.open(m, code::info_scope, v);
	res.open_if(true, k, code::info_scope, v);
	res.open_if(true, m, code::info_scope, v);
	error<int>(code::io_error, m, v);
};

static_assert(one_value_overload<int> && one_value_overload<long>
	&& one_value_overload<long long> && one_value_overload<unsigned>
	&& one_value_overload<unsigned long>
	&& one_value_overload<unsigned long long>);
static_assert(one_value_overload<size_t> && one_value_overload<ptrdiff_t>
	&& one_value_overload<int64_t> && one_value_overload<uint64_t>
	&& one_value_overload<uint32_t> && one_value_overload<uint8_t>
	&& one_value_overload<bool> && one_value_overload<plain_enum>);

// The message of the first node and the printed tree, without colors.
std::string message_and_print(const report& r) {
	std::ostringstream os;
	r.print(os, idni::term::colors(false));
	return r.format_message(0) + "\n" + os.str();
}

} // namespace

TEST_SUITE("diagnostics: a number label holds any integer exactly") {

	using idni::parser_strings::label;

	TEST_CASE("UINT64_MAX prints its exact value") {
		report r;
		r.error(code::invalid_argument, "too big",
			{ { label::limit, std::numeric_limits<uint64_t>::max() } });
		r.push_node(code::info_count, r.intern("n"), 1,
			{ { label::limit, std::numeric_limits<uint64_t>::max() } });
		r.pop_node();
		// the message, the printed error and the printed counter
		const std::string text = message_and_print(r);
		const std::string_view limit = "limit=18446744073709551615";
		size_t found = 0;
		for (auto at = text.find(limit); at != std::string::npos;
				at = text.find(limit, at + 1))
			++found;
		CHECK(found == 3);
	}

	TEST_CASE("INT64_MAX + 1 and INT64_MIN print their exact values") {
		report r;
		r.error(code::invalid_argument, "edges",
			{ { label::limit, uint64_t{ 9223372036854775808u } },
			  { label::actual, std::numeric_limits<int64_t>::min() } });
		const std::string text = r.format_message(0);
		CHECK(text.find("limit=9223372036854775808") != std::string::npos);
		CHECK(text.find("actual=-9223372036854775808") != std::string::npos);
	}

	TEST_CASE("SIZE_MAX prints its exact value on each target") {
		report r;
		r.error(code::invalid_argument, "size",
			{ { label::size, std::numeric_limits<size_t>::max() } });
		CHECK(r.format_message(0).find("size=" + std::to_string(
			std::numeric_limits<size_t>::max())) != std::string::npos);
	}

	TEST_CASE("only an unsigned value above INT64_MAX is u64") {
		const attr u(label::limit, uint64_t{ 5 });
		const attr s(label::limit, size_t{ 5 });
		const attr i(label::limit, 5);
		CHECK(u.value == 5);
		CHECK(u.kind == attr_kind::i64);
		CHECK((s.value == u.value && s.kind == u.kind));
		CHECK((i.value == u.value && i.kind == u.kind));
		const attr top(label::limit,
			static_cast<uint64_t>(std::numeric_limits<int64_t>::max()));
		CHECK(top.kind == attr_kind::i64);
		const attr above(label::limit, std::numeric_limits<uint64_t>::max());
		CHECK(above.kind == attr_kind::u64);
		report r;
		r.error(code::invalid_argument, "edges", { above, top });
		const std::string text = r.format_message(0);
		CHECK(text.find("limit=18446744073709551615") != std::string::npos);
		CHECK(text.find("limit=9223372036854775807") != std::string::npos);
	}
}

TEST_SUITE("diagnostics: code::stopped and label::stopped") {

	using idni::parser_strings::label;

	TEST_CASE("code::stopped is error number 25 with the name Stopped.") {
		static_assert(static_cast<uint16_t>(code::stopped) == 25);
		static_assert(is_error(code::stopped));
		static_assert(!is_warning(code::stopped) && !is_info(code::stopped));
		CHECK(std::string_view(code_name(code::stopped)) == "Stopped.");
		result<void> empty;
		result<void> r = std::move(empty).with_error(code::stopped);
		CHECK(r.report().first_error_code() == code::stopped);
		CHECK(message_and_print(r.report()).find("Stopped.")
			!= std::string::npos);
	}

	TEST_CASE("label::stopped prints as stopped, beside timeout") {
		CHECK(idni::parser_strings::str(label::stopped) == "stopped");
		CHECK(label::stopped == label::timeout + 1);
		CHECK(idni::parser_strings::label_of("stopped") == label::stopped);
		report r;
		r.error(code::runtime_error, "child ended",
			{ { label::stopped, 1 }, { label::exit_code, -1 } });
		const std::string text = message_and_print(r);
		CHECK(text.find("stopped=1") != std::string::npos);
		CHECK(text.find("timeout=") == std::string::npos);
	}
}

TEST_SUITE("diagnostics: an attr carries its own kind") {

	using idni::parser_strings::label;

	// The kind and the printed value of the attr @p i of node @p n.
	struct shown {
		attr_kind kind;
		std::string text;
	};
	shown attr_of(const report& r, size_t n, size_t i) {
		const auto& nd = r.nodes()[n];
		REQUIRE(i < nd.attr_cnt);
		const attr& a = r.attrs()[nd.attr_off + i];
		const std::string message = r.format_message(n);
		const std::string name(r.str(a.key));
		const size_t at = message.find(name + "=");
		REQUIRE(at != std::string::npos);
		const size_t from = at + name.size() + 1;
		const size_t to = message.find_first_of(" ,)", from);
		return { a.kind, message.substr(from, to == std::string::npos
			? std::string::npos : to - from) };
	}

	// One attr of each kind, in the order i64, u64, f64, text.
	void add_each_kind(report& r, std::string_view text) {
		r.error(code::invalid_argument, "kinds",
			{ { label::actual, int64_t{ -5 } },
			  { label::limit, std::numeric_limits<uint64_t>::max() },
			  { label::width, 1.5 },
			  { label::name, text } });
	}

	void check_each_kind(const report& r, size_t n, std::string_view text) {
		const auto i = attr_of(r, n, 0);
		CHECK(i.kind == attr_kind::i64);
		CHECK(i.text == "-5");
		const auto u = attr_of(r, n, 1);
		CHECK(u.kind == attr_kind::u64);
		CHECK(u.text == "18446744073709551615");
		const auto f = attr_of(r, n, 2);
		CHECK(f.kind == attr_kind::f64);
		CHECK(f.text == "1.5");
		const auto t = attr_of(r, n, 3);
		CHECK(t.kind == attr_kind::text);
		CHECK(t.text == text);
	}

	TEST_CASE("each kind keeps its value in a report") {
		report r;
		add_each_kind(r, "alpha");
		check_each_kind(r, 0, "alpha");
	}

	TEST_CASE("each kind keeps its value through append") {
		report a;
		add_each_kind(a, "alpha");
		report b;
		b.intern("an earlier text of b");
		add_each_kind(b, "beta");
		a.append(b);
		REQUIRE(a.nodes().size() == 2);
		check_each_kind(a, 0, "alpha");
		check_each_kind(a, 1, "beta");
		report c;
		add_each_kind(c, "gamma");
		a.append(std::move(c));
		REQUIRE(a.nodes().size() == 3);
		check_each_kind(a, 2, "gamma");
	}

	TEST_CASE("a text value under a runtime label and a number label") {
		report r;
		const auto mine = r.intern("mine");
		CHECK(mine < 0);
		r.error(code::invalid_argument, "texts",
			{ { mine, std::string_view("under a runtime label") },
			  { label::port, std::string_view("eighty") },
			  { mine, 7 } });
		const std::string text = r.format_message(0);
		CHECK(text.find("mine=under a runtime label") != std::string::npos);
		CHECK(text.find("port=eighty") != std::string::npos);
		CHECK(text.find("mine=7") != std::string::npos);
		CHECK(r.attrs()[0].kind == attr_kind::text);
		CHECK(r.attrs()[1].kind == attr_kind::text);
		CHECK(r.attrs()[2].kind == attr_kind::i64);
	}

	TEST_CASE("a double prints its shortest exact text") {
		report r;
		r.error(code::invalid_argument, "doubles",
			{ { label::width, 0.1 }, { label::limit, -2.0 },
			  { label::size, 1e300 } });
		const std::string text = r.format_message(0);
		CHECK(text.find("width=0.1") != std::string::npos);
		CHECK(text.find("limit=-2") != std::string::npos);
		CHECK(text.find("size=1e+300") != std::string::npos);
		CHECK(std::bit_cast<double>(r.attrs()[0].value) == 0.1);
	}

	TEST_CASE("error_attr gives only an integer value") {
		report r;
		r.error(code::invalid_argument, "mixed",
			{ { label::port, std::string_view("eighty") },
			  { label::width, 2.5 } });
		r.error(code::invalid_argument, "number", { { label::port, 80 } });
		CHECK(r.error_attr(label::port) == 80);
		CHECK_FALSE(r.error_attr(label::width).has_value());
	}

	TEST_CASE("a u64 attr gives no integer value") {
		report r;
		r.error(code::invalid_argument, "above",
			{ { label::limit, std::numeric_limits<uint64_t>::max() } });
		CHECK_FALSE(r.error_attr(label::limit).has_value());
		CHECK_FALSE(r.num_attr(0, label::limit).has_value());
	}
}

TEST_SUITE("diagnostics: a node value of any integer type") {

	TEST_CASE("a 64-bit unsigned count keeps its bits above 2^32") {
		report r;
		r.count("n", uint64_t{ 1 } << 40);
		REQUIRE(r.nodes().size() == 1);
		CHECK(r.nodes()[0].value == int64_t{ 1 } << 40);
	}

	TEST_CASE("a count above INT64_MAX saturates" * doctest::skip(
			idni::testing::skip_under_debug_assert)) {
		report r;
		r.count("n", std::numeric_limits<uint64_t>::max());
		REQUIRE(r.nodes().size() == 1);
		CHECK(r.nodes()[0].value == std::numeric_limits<int64_t>::max());
	}

	TEST_CASE("saturating_i64 gives INT64_MAX for UINT64_MAX") {
		CHECK(saturating_i64(std::numeric_limits<uint64_t>::max())
			== std::numeric_limits<int64_t>::max());
	}
}

namespace {

enum class signed_number : int64_t { negative = -9, positive = 7 };
enum class unsigned_number : uint64_t {
	positive = 7,
	maximum = std::numeric_limits<uint64_t>::max()
};

template <typename U>
void check_integer_nodes(U v, int64_t expected) {
	report r;
	const auto k = r.intern("n");
	r.count(k, v); r.count("n", v);
	r.kb(k, v); r.kb("n", v);
	r.open(k, code::info_scope, v).close();
	r.open("n", code::info_scope, v).close();
	r.open_if(true, k, code::info_scope, v).close();
	r.open_if(true, "n", code::info_scope, v).close();
	report::scope_guard(r, k, code::info_scope, v).close();
	r.error(code::io_error, k, v); r.error(code::io_error, "n", v);
	r.warning(k, v); r.warning("n", v);
	r.warning(code::warning, k, v); r.warning(code::warning, "n", v);
	r.info(k, v); r.info("n", v);
	r.info(code::info, k, v); r.info(code::info, "n", v);
	REQUIRE(r.nodes().size() == 19);
	for (const auto& n : r.nodes()) CHECK(n.value == expected);

	result<int> res;
	res.error(code::io_error, "n", v);
	res.warning("n", v); res.info("n", v);
	res.open(k, code::info_scope, v).close();
	res.open("n", code::info_scope, v).close();
	res.open_if(true, k, code::info_scope, v).close();
	res.open_if(true, "n", code::info_scope, v).close();
	REQUIRE(res.report().nodes().size() == 7);
	for (const auto& n : res.report().nodes()) CHECK(n.value == expected);

	result<int> with = result<int>{}.with_error(code::io_error, "n", v);
	result<int> checked = result<int>{}.with_assert_check_error(
		code::io_error, "n", v);
	auto free = error<int>(code::io_error, "n", v);
	for (const auto* rep : { &with.report(), &checked.report(), &free.report() }) {
		REQUIRE(rep->nodes().size() == 1);
		CHECK(rep->nodes()[0].value == expected);
	}
}

} // namespace

TEST_SUITE("diagnostics: integer template values") {
	TEST_CASE("scoped enums, characters and bool reach every numeric member") {
		check_integer_nodes(signed_number::positive, 7);
		check_integer_nodes(unsigned_number::positive, 7);
		check_integer_nodes(char{7}, 7);
		check_integer_nodes(static_cast<signed char>(7), 7);
		check_integer_nodes(static_cast<unsigned char>(7), 7);
		check_integer_nodes(wchar_t{7}, 7);
		check_integer_nodes(char8_t{7}, 7);
		check_integer_nodes(char16_t{7}, 7);
		check_integer_nodes(char32_t{7}, 7);
		check_integer_nodes(true, 1);
	}

	TEST_CASE("a signed enum keeps its negative value") {
		report r;
		r.count("n", signed_number::negative);
		REQUIRE(r.nodes().size() == 1);
		CHECK(r.nodes()[0].value == -9);
		const attr a(idni::parser_strings::label::actual, signed_number::negative);
		CHECK(a.kind == attr_kind::i64);
		CHECK(a.value == -9);
	}

	TEST_CASE("an unsigned enum keeps exact attribute bits") {
		const auto k = idni::parser_strings::label::limit;
		const attr a(k, unsigned_number::maximum);
		const attr_in input(k, unsigned_number::maximum);
		CHECK(a.kind == attr_kind::u64);
		CHECK(std::bit_cast<uint64_t>(a.value)
			== std::numeric_limits<uint64_t>::max());
		CHECK(input.kind == attr_kind::u64);
		CHECK(input.num == a.value);
	}

	TEST_CASE("an unsigned enum saturates every node value" * doctest::skip(
			idni::testing::skip_under_debug_assert)) {
		check_integer_nodes(unsigned_number::maximum,
			std::numeric_limits<int64_t>::max());
	}
}

TEST_SUITE("diagnostics: has_warning()") {

	TEST_CASE("empty, info-only and error-only reports have no warning") {
		report r;
		CHECK_FALSE(r.has_warning());
		r.reset("root");
		r.info("Opened the store");
		r.count("rows", 1);
		CHECK_FALSE(r.has_warning());
		r.error(code::io_error, "Could not open the store");
		CHECK(r.has_error());
		CHECK_FALSE(r.has_warning());
		r.warning("The cache is cold");
		CHECK(r.has_warning());
		CHECK(r.has_error());
	}

	TEST_CASE("each tag in the warning severity band counts as a warning") {
		for (const auto tag : { code::warning, static_cast<code>(0x4001),
				static_cast<code>(0x7fff) }) {
			report r;
			r.push_node(tag, r.intern("warning"), 0);
			r.pop_node();
			CHECK(r.has_warning());
			CHECK_FALSE(r.has_error());
		}
	}

	TEST_CASE("append keeps warnings from either report") {
		report child;
		child.warning("The cache is cold");
		report copied;
		copied.append(child);
		CHECK(copied.has_warning());
		CHECK(child.has_warning());
		report moved;
		moved.append(std::move(child));
		CHECK(moved.has_warning());
		report info;
		info.info("Opened the store");
		moved.append(info);
		moved.append(report{});
		CHECK(moved.has_warning());
		CHECK_FALSE(info.has_warning());
	}

	TEST_CASE("copy and move construction keep the warning state") {
		report source;
		source.warning("The cache is cold");
		report copied(source);
		CHECK(copied.has_warning());
		report moved(std::move(copied));
		CHECK(moved.has_warning());
	}

	TEST_CASE("clear and both reset forms remove the warning state") {
		report r;
		r.warning("The cache is cold");
		REQUIRE(r.has_warning());
		SUBCASE("clear") { r.clear(); }
		SUBCASE("reset with text") { r.reset("root"); }
		SUBCASE("reset with a key") { r.reset(r.intern("root")); }
		CHECK_FALSE(r.has_warning());
	}

	TEST_CASE("demotion creates warnings only when errors exist") {
		report r;
		r.info("Opened the store");
		r.demote_errors_to_warnings();
		CHECK_FALSE(r.has_warning());
		r.error(code::io_error, "Could not open the store");
		r.demote_errors_to_warnings();
		CHECK(r.has_warning());
		CHECK_FALSE(r.has_error());
		r.demote_errors_to_warnings();
		CHECK(r.has_warning());
	}
}

TEST_SUITE("diagnostics: error_attr()") {

	TEST_CASE("the attribute of an error, not of a warning") {
		using idni::parser_strings::label;
		report with_error;
		with_error.error(code::io_error, "Port is in use",
			{ { label::port, size_t{ 41137 } } });
		CHECK(with_error.error_attr(label::port) == 41137);
		report with_warning;
		with_warning.warning("Port is in use",
			{ { label::port, size_t{ 41137 } } });
		CHECK_FALSE(with_warning.error_attr(label::port).has_value());
		report without;
		without.error(code::io_error, "Could not bind the listen port");
		CHECK_FALSE(without.error_attr(label::port).has_value());
	}
}

TEST_SUITE("diagnostics: error_text_attr()") {

	TEST_CASE("the text of an error attribute") {
		using idni::parser_strings::label;
		report r;
		r.error(code::invalid_argument, "Bad value",
			{ { label::value, std::string_view("x=1") } });
		CHECK(r.error_text_attr(label::value) == "x=1");
	}

	TEST_CASE("a number attribute with the same key gives no text") {
		using idni::parser_strings::label;
		report r;
		r.error(code::invalid_argument, "Bad value", { { label::value, 7 } });
		CHECK_FALSE(r.error_text_attr(label::value).has_value());
		CHECK(r.error_attr(label::value) == 7);
	}

	TEST_CASE("a report with no error node gives no text") {
		using idni::parser_strings::label;
		report r;
		CHECK_FALSE(r.error_text_attr(label::value).has_value());
	}

	TEST_CASE("an absent key gives no text") {
		using idni::parser_strings::label;
		report r;
		r.error(code::invalid_argument, "Bad value",
			{ { label::value, std::string_view("x=1") } });
		CHECK_FALSE(r.error_text_attr(label::path).has_value());
	}

	TEST_CASE("the text of a note or a warning is not an error text") {
		using idni::parser_strings::label;
		report r;
		r.info("Opened", { { label::path, std::string_view("a.tgf") } });
		r.warning("Slow", { { label::path, std::string_view("b.tgf") } });
		CHECK_FALSE(r.error_text_attr(label::path).has_value());
		r.error(code::io_error, "Cannot read",
			{ { label::path, std::string_view("c.tgf") } });
		CHECK(r.error_text_attr(label::path) == "c.tgf");
	}
}

TEST_SUITE("diagnostics: text_attr() and num_attr() of one node") {

	TEST_CASE("the text of the attribute of the node") {
		using idni::parser_strings::label;
		report r;
		r.error(code::invalid_argument, "Bad rule",
			{ { label::rule, std::string_view("start") } });
		CHECK(r.text_attr(0, label::rule) == "start");
	}

	TEST_CASE("a node without the key gives no text") {
		using idni::parser_strings::label;
		report r;
		r.error(code::invalid_argument, "Bad rule",
			{ { label::rule, std::string_view("start") } });
		CHECK_FALSE(r.text_attr(0, label::value).has_value());
	}

	TEST_CASE("a number attribute with the same key gives no text") {
		using idni::parser_strings::label;
		report r;
		r.error(code::invalid_argument, "Bad value", { { label::value, 7 } });
		CHECK_FALSE(r.text_attr(0, label::value).has_value());
		CHECK(r.num_attr(0, label::value) == 7);
	}

	TEST_CASE("two nodes give their own texts") {
		using idni::parser_strings::label;
		report r;
		r.error(code::invalid_argument, "Bad value",
			{ { label::value, std::string_view("first") } });
		r.error(code::invalid_argument, "Bad rule",
			{ { label::value, std::string_view("second") },
			  { label::rule, std::string_view("start") } });
		CHECK(r.text_attr(0, label::value) == "first");
		CHECK(r.text_attr(1, label::value) == "second");
		CHECK(r.text_attr(1, label::rule) == "start");
		CHECK(r.error_text_attr(label::value) == "first");
	}

	TEST_CASE("an index out of range gives no value") {
		using idni::parser_strings::label;
		report r;
		CHECK_FALSE(r.text_attr(0, label::value).has_value());
		r.error(code::invalid_argument, "Bad value",
			{ { label::value, std::string_view("x") }, { label::port, 80 } });
		CHECK_FALSE(r.text_attr(1, label::value).has_value());
		CHECK_FALSE(r.num_attr(1, label::port).has_value());
		CHECK(r.num_attr(0, label::port) == 80);
	}
}

TEST_SUITE("diagnostics: first error") {

	TEST_CASE("the first error, not a note before it or a later error") {
		report r;
		r.info("Opened the store");
		r.warning("The cache is cold");
		r.error(code::io_error, "Port is in use");
		r.error(code::parse_error, "Bad header");
		CHECK(r.first_error_message() == "Port is in use");
		CHECK(r.first_error_code() == code::io_error);
		const auto i = r.first_error_index();
		REQUIRE(i.has_value());
		CHECK(r.str(r.nodes()[*i].key) == "Port is in use");
		CHECK(r.nodes()[*i].tag == code::io_error);
	}

	TEST_CASE("format_message of the first error index holds the attributes") {
		using idni::parser_strings::label;
		report r;
		r.warning("Port is in use", { { label::port, size_t{ 1 } } });
		r.error(code::io_error, "Port is in use",
			{ { label::port, size_t{ 41137 } } });
		r.error(code::io_error, "Bad header");
		const auto i = r.first_error_index();
		REQUIRE(i.has_value());
		CHECK(r.nodes()[*i].tag == code::io_error);
		CHECK(r.format_message(*i) == "Port is in use (port=41137)");
	}

	TEST_CASE("the label index gives the position of a list item") {
		using idni::parser_strings::label;
		report r;
		r.error(code::invalid_argument, "the argument is empty",
			{ { label::index, size_t{ 2 } } });
		const auto i = r.first_error_index();
		REQUIRE(i.has_value());
		CHECK(r.format_message(*i) == "the argument is empty (index=2)");
	}

	TEST_CASE("a report without an error gives no message and unknown") {
		report r;
		CHECK_FALSE(r.first_error_index().has_value());
		CHECK(r.first_error_message().empty());
		CHECK(r.first_error_code() == code::unknown);
		r.info("Opened the store");
		r.warning("The cache is cold");
		CHECK(r.first_error_message() == "");
		CHECK(r.first_error_code() == code::unknown);
	}

	TEST_CASE("a demoted error is no first error") {
		report r;
		r.error(code::io_error, "Port is in use");
		r.demote_errors_to_warnings();
		CHECK_FALSE(r.first_error_index().has_value());
		CHECK(r.first_error_message().empty());
		CHECK(r.first_error_code() == code::unknown);
	}
}

TEST_SUITE("diagnostics: null pointer is a value") {

	TEST_CASE("operator= with a null pointer stores it as a value") {
		result<int*> r;
		r = static_cast<int*>(nullptr);
		CHECK(r.has_value());
		CHECK_FALSE(r.has_error());
		CHECK(r.value() == nullptr);
	}

	TEST_CASE("emplace with a null pointer stores it as a value") {
		result<int*> r;
		r.emplace(static_cast<int*>(nullptr));
		CHECK(r.has_value());
		CHECK_FALSE(r.has_error());
	}

	TEST_CASE("operator= with a non-null pointer still succeeds") {
		int x = 1;
		result<int*> r;
		r = &x;
		CHECK(r.has_value());
		CHECK_FALSE(r.has_error());
	}

	TEST_CASE("has_value() is true for a held null pointer, unlike a value-less result") {
		result<int*> with_null;
		with_null = static_cast<int*>(nullptr);
		result<int*> without_value;
		CHECK(with_null.has_value());
		CHECK_FALSE(without_value.has_value());
	}
}

TEST_SUITE("diagnostics: forward_as") {

	TEST_CASE("forward_as<std::string> succeeds when src has a value") {
		result<int> src;
		src = 1;
		auto r = forward_as<std::string>(std::move(src), std::string("ok"));
		CHECK(r.has_value());
		CHECK(r.value() == "ok");
	}

	TEST_CASE("forward_as<std::string> fails when src has an error") {
		result<int> src;
		src.error(code::internal_error, "boom");
		auto r = forward_as<std::string>(std::move(src), std::string("ok"));
		CHECK_FALSE(r.has_value());
		CHECK(r.has_error());
	}
}

TEST_SUITE("diagnostics: a string value and a named result") {

	TEST_CASE("every text argument of a constructor is a value") {
		result<std::string> from_string(std::string("x"));
		REQUIRE(from_string.has_value());
		CHECK(from_string.value() == "x");
		result<std::string> from_literal("x");
		REQUIRE(from_literal.has_value());
		CHECK(from_literal.value() == "x");
		const std::string_view view = "x";
		result<std::string> from_view(view);
		REQUIRE(from_view.has_value());
		CHECK(from_view.value() == "x");
		CHECK(from_view.report().nodes().empty());
	}

	TEST_CASE("a named result keeps its name and holds no value") {
		auto r = result<std::string>::named("load");
		CHECK_FALSE(r.has_value());
		CHECK_FALSE(r.has_error());
		REQUIRE_FALSE(r.report().nodes().empty());
		CHECK(r.report().str(r.report().nodes()[0].key) == "load");
		r = std::string("x");
		CHECK(r.value() == "x");
		CHECK(r.report().str(r.report().nodes()[0].key) == "load");
	}

	TEST_CASE("no text type selects a name") {
		static_assert(!std::is_constructible_v<result<int>,
			std::string_view>);
		static_assert(!std::is_constructible_v<result<int>,
			const char*>);
		static_assert(std::is_constructible_v<result<std::string>,
			std::string_view>);
		static_assert(std::is_constructible_v<result<std::string>,
			const char*>);
		static_assert(!std::is_convertible_v<std::string,
			result<std::string>>);
		CHECK(true);
	}
}

TEST_SUITE("diagnostics: take_or_error") {

	TEST_CASE("well-formed child with a value is taken and merged") {
		result<int> outer;
		result<int> child;
		child = 7;
		auto v = outer.take_or_error(std::move(child),
			code::internal_error, "should not fire");
		CHECK(v.has_value());
		CHECK(*v == 7);
		CHECK_FALSE(outer.has_error());
	}

	TEST_CASE("well-formed child with an error propagates it, no synthesis") {
		result<int> outer;
		result<int> child;
		child.error(code::parse_error, "bad token");
		auto v = outer.take_or_error(std::move(child),
			code::internal_error, "should not fire");
		CHECK_FALSE(v.has_value());
		CHECK(outer.has_error());
		CHECK(outer.report().nodes().back().tag == code::parse_error);
	}

	TEST_CASE("malformed child synthesizes the given error") {
		result<int> outer;
		result<int> child; // unassigned: no value, no error
		auto v = outer.take_or_error(std::move(child),
			code::internal_error, "child failed silently");
		CHECK_FALSE(v.has_value());
		CHECK(outer.has_error());
		CHECK(outer.report().nodes().back().tag == code::internal_error);
	}
}

TEST_SUITE("diagnostics: and_then") {

	TEST_CASE("on value, calls f and keeps this result's report before the child's") {
		result<int> r;
		r.report().count("before", 1);
		r = 3;
		auto r2 = std::move(r).and_then([](int v) {
			result<int> out;
			out = v + 1;
			out.report().count("child", 1);
			return out;
		});
		CHECK(r2.has_value());
		CHECK(*r2 == 4);
		CHECK(r2.report().nodes().size() == 2);
		CHECK(r2.report().str(r2.report().nodes()[0].key) == "before");
		CHECK(r2.report().str(r2.report().nodes()[1].key) == "child");
	}

	TEST_CASE("on error, f is not called and the report carries the error") {
		result<int> r;
		r.error(code::internal_error, "boom");
		bool called = false;
		auto r2 = std::move(r).and_then([&](int v) {
			called = true;
			result<int> out;
			out = v + 1;
			return out;
		});
		CHECK_FALSE(called);
		CHECK_FALSE(r2.has_value());
		CHECK(r2.has_error());
		CHECK(r2.report().nodes().back().tag == code::internal_error);
	}
}

TEST_SUITE("diagnostics: transform") {

	TEST_CASE("on value, wraps f(value) with the moved report") {
		result<int> r;
		r.report().count("before", 1);
		r = 3;
		auto r2 = std::move(r).transform([](int v) { return v * 2; });
		CHECK(r2.has_value());
		CHECK(*r2 == 6);
		CHECK(r2.report().nodes().size() == 1);
		CHECK(r2.report().str(r2.report().nodes()[0].key) == "before");
	}

	TEST_CASE("on error, f is not called and the report carries the error") {
		result<int> r;
		r.error(code::internal_error, "boom");
		bool called = false;
		auto r2 = std::move(r).transform([&](int v) { called = true; return v; });
		CHECK_FALSE(called);
		CHECK_FALSE(r2.has_value());
		CHECK(r2.has_error());
	}

	TEST_CASE("a null pointer from f is stored as a value, not an error") {
		result<int> r;
		r = 5;
		auto r2 = std::move(r).transform(
			[](int) -> int* { return nullptr; });
		CHECK(r2.has_value());
		CHECK_FALSE(r2.has_error());
		CHECK(r2.value() == nullptr);
	}
}

TEST_SUITE("diagnostics: or_else") {

	TEST_CASE("on value, returns this result unchanged and f is not called") {
		result<int> r;
		r = 9;
		bool called = false;
		auto r2 = std::move(r).or_else([&](const report&) {
			called = true;
			result<int> alt;
			alt = -1;
			return alt;
		});
		CHECK_FALSE(called);
		CHECK(r2.has_value());
		CHECK(*r2 == 9);
	}

	TEST_CASE("on successful recovery, the original error is demoted to a "
		"warning so the recovered result reads as ok")
	{
		result<int> r;
		r.error(code::internal_error, "boom");
		auto r2 = std::move(r).or_else([](const report&) {
			result<int> alt;
			alt = 7;
			alt.report().count("recovered", 1);
			return alt;
		});
		CHECK(r2.has_value());
		CHECK_FALSE(r2.has_error());
		CHECK(*r2 == 7);
		CHECK(r2.report().nodes().size() == 2);
		CHECK(r2.report().nodes()[0].tag == code::warning);
		CHECK(r2.report().str(r2.report().nodes()[0].key) == "boom");
		CHECK(r2.report().nodes()[1].tag == code::info_count);
	}

	TEST_CASE("on a failed alternative, the original error is left as is "
		"and the chain stays failed")
	{
		result<int> r;
		r.error(code::internal_error, "boom");
		auto r2 = std::move(r).or_else([](const report&) {
			result<int> alt;
			alt.error(code::parse_error, "still bad");
			return alt;
		});
		CHECK_FALSE(r2.has_value());
		CHECK(r2.has_error());
		CHECK(r2.report().nodes().size() == 2);
		CHECK(r2.report().nodes()[0].tag == code::internal_error);
		CHECK(r2.report().nodes()[1].tag == code::parse_error);
	}
}

TEST_SUITE("diagnostics: value_or") {

	TEST_CASE("on value, returns the value and drops the report") {
		result<int> r;
		r = 4;
		CHECK(std::move(r).value_or(-1) == 4);
	}

	TEST_CASE("on error, returns the fallback") {
		result<int> r;
		r.error(code::internal_error, "boom");
		CHECK(std::move(r).value_or(-1) == -1);
	}
}

// Mirrors the recovery a REPL evaluator does for an incomplete-input status
// code: a child report built from a failed parse still needs to reach the
// caller, but the status code (a value) must survive the append.
TEST_SUITE("diagnostics: append() after demote_errors_to_warnings()") {

	TEST_CASE("append of an error report drops the value") {
		result<int> res(2);
		report child;
		child.error(code::parse_error, "unexpected end of input");
		res.append(std::move(child));
		CHECK_FALSE(res.has_value());
		CHECK(res.has_error());
	}

	TEST_CASE("demoting the child report before append keeps the value") {
		result<int> res(2);
		report child;
		child.error(code::parse_error, "unexpected end of input");
		child.demote_errors_to_warnings();
		res.append(std::move(child));
		CHECK(res.has_value());
		CHECK_FALSE(res.has_error());
		CHECK(std::move(res).value_or(-1) == 2);
	}
}

// Proves with_error/with_value compile in the shape they exist for: a
// `return` on the very line that calls them, from a function returning
// result<T> by value (result's copy ctor is deleted).
static result<int> fails_with_error() {
	result<int> r;
	return r.with_error(code::internal_error, "boom", 7);
}

static result<int> fails_after_merge() {
	result<int> r;
	result<int> child;
	child.report().count("child-metric", 1);
	r.merge(std::move(child));
	return r.with_error(code::solver_error, "backend failed");
}

static result<int> succeeds_with_value() {
	result<int> r;
	return r.with_value(5);
}

static result<int> succeeds_with_value_after_merge() {
	result<int> r;
	result<int> child;
	child.report().count("child-metric", 1);
	r.merge(std::move(child));
	return r.with_value(5);
}

TEST_SUITE("diagnostics: with_error") {

	TEST_CASE("with_error sets the same error as error") {
		result<int> a;
		a.error(code::internal_error, "boom", 7);
		result<int> b = fails_with_error();
		CHECK(a.report().nodes().size() == b.report().nodes().size());
		CHECK(a.report().nodes().back().tag == b.report().nodes().back().tag);
		CHECK(a.report().nodes().back().value == b.report().nodes().back().value);
		CHECK(a.report().str(a.report().nodes().back().key) ==
			b.report().str(b.report().nodes().back().key));
	}

	TEST_CASE("with_error returns from a by-value result<T> function") {
		result<int> r = fails_with_error();
		CHECK_FALSE(r.has_value());
		CHECK(r.has_error());
		CHECK(r.report().nodes().back().tag == code::internal_error);
	}

	TEST_CASE("a report merged before with_error survives the call") {
		result<int> r = fails_after_merge();
		CHECK(r.report().nodes().size() == 2);
		CHECK(r.report().str(r.report().nodes()[0].key) == "child-metric");
		CHECK(r.report().nodes().back().tag == code::solver_error);
		CHECK(r.report().str(r.report().nodes().back().key) ==
			"backend failed");
	}
}

TEST_SUITE("diagnostics: with_value") {

	TEST_CASE("with_value sets the same value as operator=") {
		result<int> a;
		a = 5;
		result<int> b = succeeds_with_value();
		CHECK(a.has_value());
		CHECK(b.has_value());
		CHECK(*a == *b);
	}

	TEST_CASE("with_value returns from a by-value result<T> function") {
		result<int> r = succeeds_with_value();
		CHECK(r.has_value());
		CHECK_FALSE(r.has_error());
		CHECK(*r == 5);
	}

	TEST_CASE("a report merged before with_value survives the call") {
		result<int> r = succeeds_with_value_after_merge();
		CHECK(r.has_value());
		CHECK(*r == 5);
		CHECK(r.report().nodes().size() == 1);
		CHECK(r.report().str(r.report().nodes()[0].key) == "child-metric");
	}
}

static result<int> fails_with_assert_check_error() {
	result<int> r;
	return r.with_assert_check_error(code::internal_error, "boom", 7);
}

static result<int> fails_with_assert_check_error_after_merge() {
	result<int> r;
	result<int> child;
	child.report().count("child-metric", 1);
	r.merge(std::move(child));
	return r.with_assert_check_error(code::solver_error, "backend failed");
}

static result<int> succeeds_with_assert_check_value() {
	result<int> r;
	return r.with_assert_check_value(5);
}

static result<int> succeeds_with_assert_check_value_after_merge() {
	result<int> r;
	result<int> child;
	child.report().count("child-metric", 1);
	r.merge(std::move(child));
	return r.with_assert_check_value(5);
}

TEST_SUITE("diagnostics: with_assert_check_error") {

	TEST_CASE("with_assert_check_error sets the same error as error") {
		result<int> a;
		a.error(code::internal_error, "boom", 7);
		result<int> b = fails_with_assert_check_error();
		CHECK(a.report().nodes().size() == b.report().nodes().size());
		CHECK(a.report().nodes().back().tag == b.report().nodes().back().tag);
		CHECK(a.report().nodes().back().value == b.report().nodes().back().value);
		CHECK(a.report().str(a.report().nodes().back().key) ==
			b.report().str(b.report().nodes().back().key));
	}

	TEST_CASE("with_assert_check_error returns from a by-value result<T> function") {
		result<int> r = fails_with_assert_check_error();
		CHECK_FALSE(r.has_value());
		CHECK(r.has_error());
		CHECK(r.report().nodes().back().tag == code::internal_error);
	}

	TEST_CASE("a report merged before with_assert_check_error survives the call") {
		result<int> r = fails_with_assert_check_error_after_merge();
		CHECK(r.report().nodes().size() == 2);
		CHECK(r.report().str(r.report().nodes()[0].key) == "child-metric");
		CHECK(r.report().nodes().back().tag == code::solver_error);
		CHECK(r.report().str(r.report().nodes().back().key) ==
			"backend failed");
	}
}

TEST_SUITE("diagnostics: with_assert_check_value") {

	TEST_CASE("with_assert_check_value sets the same value as operator=") {
		result<int> a;
		a = 5;
		result<int> b = succeeds_with_assert_check_value();
		CHECK(a.has_value());
		CHECK(b.has_value());
		CHECK(*a == *b);
	}

	TEST_CASE("with_assert_check_value returns from a by-value result<T> function") {
		result<int> r = succeeds_with_assert_check_value();
		CHECK(r.has_value());
		CHECK_FALSE(r.has_error());
		CHECK(*r == 5);
	}

	TEST_CASE("a report merged before with_assert_check_value survives the call") {
		result<int> r = succeeds_with_assert_check_value_after_merge();
		CHECK(r.has_value());
		CHECK(*r == 5);
		CHECK(r.report().nodes().size() == 1);
		CHECK(r.report().str(r.report().nodes()[0].key) == "child-metric");
	}
}

TEST_SUITE("diagnostics: chained and_then().transform()") {

	TEST_CASE("a two-step chain applies both steps and keeps report order") {
		result<int> r;
		r = 2;
		auto r2 = std::move(r)
			.and_then([](int v) {
				result<int> out;
				out = v * 2;
				out.report().count("doubled", 1);
				return out;
			})
			.transform([](int v) { return v + 1; });
		CHECK(r2.has_value());
		CHECK(*r2 == 5);
		CHECK(r2.report().nodes().size() == 1);
		CHECK(r2.report().str(r2.report().nodes()[0].key) == "doubled");
	}
}

// Colour is a parameter of rendering, not a property of the message: the
// bands are wrapped at print() time, so a caller wanting data (a language
// binding filling structured fields, a log file) asks for it plain without
// disturbing anyone else's output.
TEST_SUITE("diagnostics: print() colouring") {

	// Collect the three bands from one print() call.
	struct bands {
		std::vector<std::string> errors, warnings, infos;
		sinks as_sinks() {
			return {
				.error   = [this](std::string_view l) {
					errors.emplace_back(l); },
				.warning = [this](std::string_view l) {
					warnings.emplace_back(l); },
				.info    = [this](std::string_view l) {
					infos.emplace_back(l); },
			};
		}
	};

	static bool has_ansi(const std::string& s) {
		return s.find("\x1b[") != std::string::npos;
	}

	TEST_CASE("an explicit disabled colour set renders plain") {
		report r;
		r.error(code::parse_error, "boom");
		bands b;
		r.print(b.as_sinks(), idni::term::colors(false));
		REQUIRE(b.errors.size() == 1);
		CHECK(!has_ansi(b.errors[0]));
		CHECK(b.errors[0].find("boom") != std::string::npos);
	}

	TEST_CASE("an explicit enabled colour set wraps the message") {
		report r;
		r.error(code::parse_error, "boom");
		bands b;
		r.print(b.as_sinks(), idni::term::colors(true));
		REQUIRE(b.errors.size() == 1);
		CHECK(has_ansi(b.errors[0]));
		CHECK(b.errors[0].find("boom") != std::string::npos);
	}

	TEST_CASE("warnings and info scopes honour the colour set too") {
		report r;
		r.warning("careful");
		{ auto g = r.open("work"); }
		bands plain, coloured;
		r.print(plain.as_sinks(), idni::term::colors(false));
		r.reprint(coloured.as_sinks(), idni::term::colors(true));
		REQUIRE(plain.warnings.size() == 1);
		REQUIRE(plain.infos.size() == 1);
		CHECK(!has_ansi(plain.warnings[0]));
		CHECK(!has_ansi(plain.infos[0]));
		CHECK(has_ansi(coloured.warnings[0]));
		CHECK(has_ansi(coloured.infos[0]));
	}

	TEST_CASE("the global switch drives print() when no colour set is given") {
		report r;
		r.error(code::parse_error, "boom");
		const bool saved = idni::TC.enabled;

		idni::TC.disable();
		bands off;
		r.print(off.as_sinks());
		REQUIRE(off.errors.size() == 1);
		CHECK(!has_ansi(off.errors[0]));

		idni::TC.enable();
		bands on;
		r.reprint(on.as_sinks());
		REQUIRE(on.errors.size() == 1);
		CHECK(has_ansi(on.errors[0]));

		idni::TC.set(saved);
	}

	TEST_CASE("operator<< follows the global switch") {
		report r;
		r.error(code::parse_error, "boom");
		const bool saved = idni::TC.enabled;

		idni::TC.disable();
		std::ostringstream off; off << r;
		CHECK(!has_ansi(off.str()));

		idni::TC.enable();
		std::ostringstream on; on << r;
		CHECK(has_ansi(on.str()));

		idni::TC.set(saved);
	}

	TEST_CASE("an explicit colour set does not disturb the global one") {
		report r;
		r.error(code::parse_error, "boom");
		const bool saved = idni::TC.enabled;
		idni::TC.enable();

		bands b;
		r.print(b.as_sinks(), idni::term::colors(false));
		CHECK(idni::TC.enabled);          // still on for everyone else
		CHECK(!has_ansi(b.errors[0]));    // but this render stayed plain

		idni::TC.set(saved);
	}

	TEST_CASE("print_pending writes the errors and warnings once") {
		report r;
		r.error(code::parse_error, "boom");
		r.warning("careful");
		r.info("note");
		const idni::term::colors plain(false);

		bands first;
		r.print_pending(first.as_sinks(), plain);
		REQUIRE(first.errors.size() == 1);
		REQUIRE(first.warnings.size() == 1);
		CHECK(first.errors[0].find("boom") != std::string::npos);
		CHECK(first.warnings[0].find("careful") != std::string::npos);
		CHECK(first.infos.empty());

		bands second;
		r.print_pending(second.as_sinks(), plain);
		CHECK(second.errors.empty());
		CHECK(second.warnings.empty());
		CHECK(second.infos.empty());

		bands third;
		r.print(third.as_sinks(), plain);
		CHECK(third.errors.empty());
		CHECK(third.warnings.empty());
		CHECK(third.infos.size() == 1);

		bands all;
		r.reprint(all.as_sinks(), plain);
		CHECK(all.errors.size() == 1);
		CHECK(all.warnings.size() == 1);
		CHECK(all.infos.size() == 1);
	}

	TEST_CASE("print_pending skips a printed warning of an appended child") {
		const idni::term::colors plain(false);
		report child;
		child.warning("from child");
		bands c;
		child.print_pending(c.as_sinks(), plain);
		REQUIRE(c.warnings.size() == 1);

		report parent;
		parent.append(child);
		parent.warning("from parent");
		bands p;
		parent.print_pending(p.as_sinks(), plain);
		REQUIRE(p.warnings.size() == 1);
		CHECK(p.warnings[0].find("from parent") != std::string::npos);
	}

	TEST_CASE("print_pending runs while a scope is open") {
		report r;
		auto g = r.open("work");
		r.warning("inside");
		bands b;
		r.print_pending(b.as_sinks(), idni::term::colors(false));
		CHECK(b.warnings.size() == 1);
	}

	TEST_CASE("demote_errors_to_warnings keeps the printed mark") {
		report r;
		r.error(code::parse_error, "boom");
		bands first;
		r.print_pending(first.as_sinks(), idni::term::colors(false));
		REQUIRE(first.errors.size() == 1);
		r.demote_errors_to_warnings();
		bands second;
		r.print_pending(second.as_sinks(), idni::term::colors(false));
		CHECK(second.errors.empty());
		CHECK(second.warnings.empty());
	}

	TEST_CASE("result<T> forwards print_pending and reprint") {
		result<int> res;
		res.warning("careful");
		bands first;
		res.print_pending(first.as_sinks());
		CHECK(first.warnings.size() == 1);
		bands second;
		res.print_pending(second.as_sinks());
		CHECK(second.warnings.empty());
		bands again;
		res.reprint(again.as_sinks());
		CHECK(again.warnings.size() == 1);
	}
}

TEST_SUITE("diagnostics: append() remaps a text attribute's value") {

	TEST_CASE("a merged attribute keeps its own text, not the destination's") {
		using label = idni::parser_strings::label;
		report dst;
		dst.error(code::internal_error, "boom");

		report src;
		src.error(code::io_error, "failed",
			{{label::path, std::string_view("src-path-value")}});

		dst.append(std::move(src));

		REQUIRE(dst.nodes().size() == 2);
		CHECK(dst.format_message(1).find("src-path-value")
			!= std::string::npos);
	}

	TEST_CASE("a merged numeric attribute keeps its negative number") {
		using label = idni::parser_strings::label;
		report dst;
		dst.error(code::internal_error, "boom");

		report src;
		src.error(code::io_error, "failed", {{label::exit_code, -1}});

		dst.append(std::move(src));

		REQUIRE(dst.nodes().size() == 2);
		CHECK(dst.format_message(1).find("exit code=-1")
			!= std::string::npos);
	}
}

namespace {

void check_appended_command_attrs(report& merged, size_t first_node) {
	const auto cmd = merged.intern("command");
	REQUIRE(cmd < 0);
	REQUIRE(merged.nodes().size() >= first_node + 2);
	for (size_t i = first_node; i < first_node + 2; ++i) {
		CHECK(merged.text_attr(i, cmd).has_value());
	}
}

report make_command_attr_report(std::string_view value) {
	report r;
	const auto cmd = r.intern("command");
	r.error(code::invalid_argument, "bad command",
		{ { cmd, value } });
	return r;
}

} // namespace

TEST_SUITE("diagnostics: append() interns one id per text") {

	TEST_CASE("two appended reports keep the command attribute") {
		report a = make_command_attr_report("getgovernance");
		report b = make_command_attr_report("setgovernance");
		report merged;
		merged.append(a);
		merged.append(b);
		check_appended_command_attrs(merged, 0);
		CHECK(merged.text_attr(0, merged.intern("command"))
			== "getgovernance");
		CHECK(merged.text_attr(1, merged.intern("command"))
			== "setgovernance");
	}

	TEST_CASE("the receiver already interned command before append") {
		report merged;
		const auto cmd = merged.intern("command");
		REQUIRE(cmd < 0);
		report a = make_command_attr_report("getgovernance");
		report b = make_command_attr_report("setgovernance");
		merged.append(a);
		merged.append(b);
		check_appended_command_attrs(merged, 0);
		CHECK(merged.intern("command") == cmd);
	}

	TEST_CASE("a shared text attribute value keeps one id") {
		using label = idni::parser_strings::label;
		report a;
		a.error(code::invalid_argument, "first",
			{ { label::value, std::string_view("shared-text") } });
		report b;
		b.error(code::invalid_argument, "second",
			{ { label::value, std::string_view("shared-text") } });
		report merged;
		merged.append(a);
		merged.append(b);
		REQUIRE(merged.nodes().size() == 2);
		const auto& attrs = merged.attrs();
		const size_t off0 = merged.nodes()[0].attr_off;
		const size_t off1 = merged.nodes()[1].attr_off;
		REQUIRE(attrs[off0].kind == attr_kind::text);
		REQUIRE(attrs[off1].kind == attr_kind::text);
		CHECK(attrs[off0].value == attrs[off1].value);
		CHECK(merged.text_attr(0, label::value) == "shared-text");
		CHECK(merged.text_attr(1, label::value) == "shared-text");
	}

	TEST_CASE("an rvalue append keeps the command attribute") {
		report a = make_command_attr_report("getgovernance");
		report b = make_command_attr_report("setgovernance");
		report merged;
		merged.append(std::move(a));
		merged.append(std::move(b));
		check_appended_command_attrs(merged, 0);
	}
}

namespace {

// A command error with two causes, and a second error.
report make_nested_report() {
	report r;
	const auto cmd = r.intern("command");
	r.push_node(code::invalid_argument, r.intern("bad command"), 0,
		{ { cmd, std::string_view("getgovernance") } });
	r.error(code::io_error, "first cause",
		{ { cmd, std::string_view("first text") } });
	r.error(code::parse_error, "second cause",
		{ { cmd, std::string_view("second text") } });
	r.pop_node();
	r.error(code::runtime_error, "last error",
		{ { cmd, std::string_view("last text") } });
	return r;
}

void check_doubled(report& r, const report& once) {
	const size_t n = once.nodes().size();
	REQUIRE(n == 4);
	REQUIRE(r.nodes().size() == 2 * n);
	REQUIRE(r.attrs().size() == 2 * once.attrs().size());
	const auto cmd = r.intern("command");
	for (size_t i = 0; i != 2 * n; ++i) {
		CAPTURE(i);
		CHECK(r.nodes()[i].tag == once.nodes()[i % n].tag);
		CHECK(r.format_message(i) == once.format_message(i % n));
		CHECK(r.text_attr(i, cmd).has_value());
	}
	for (size_t i = 0; i != n; ++i) {
		CAPTURE(i);
		const int32_t parent = once.nodes()[i].parent;
		CHECK(r.nodes()[i].parent == parent);
		CHECK(r.nodes()[n + i].parent
			== (parent < 0 ? parent : parent + static_cast<int32_t>(n)));
	}
	CHECK(r.has_error());
}

} // namespace

TEST_SUITE("diagnostics: a report appends itself") {

	TEST_CASE("an lvalue self append doubles the nodes") {
		const report once = make_nested_report();
		report r = make_nested_report();
		r.append(r);
		check_doubled(r, once);
	}

	TEST_CASE("an rvalue self append keeps the nodes and adds a copy") {
		const report once = make_nested_report();
		report r = make_nested_report();
		report& same = r;
		r.append(std::move(same));
		check_doubled(r, once);
	}

	TEST_CASE("a result merges itself") {
		const report once = make_nested_report();
		idni::diagnostics::result<int> res(make_nested_report());
		auto& same = res;
		res.merge(std::move(same));
		check_doubled(res.report(), once);
	}

	TEST_CASE("an empty report that appends itself stays empty") {
		report r;
		r.append(r);
		CHECK(r.empty());
	}

	TEST_CASE("a self append keeps a recorded out_of_memory") {
		report r;
		r.set_out_of_memory();
		r.append(r);
		CHECK(r.out_of_memory());
		CHECK(r.nodes().empty());
	}
}

TEST_SUITE("diagnostics: an empty text under a text label") {

	TEST_CASE("an empty value is interned and rendered") {
		using label = idni::parser_strings::label;
		report r;
		r.error(code::invalid_argument, "bad value",
			{{label::name, std::string_view("count")},
			 {label::value, std::string_view("")}});
		REQUIRE(r.nodes().size() == 1);
		const std::string msg = r.format_message(0);
		CHECK(msg.find("name=count") != std::string::npos);
		CHECK(msg.find("value=)") != std::string::npos);
		std::ostringstream os;
		r.print(os, idni::term::colors(false));
		CHECK(os.str().find("value=)") != std::string::npos);
	}

	TEST_CASE("an empty value survives append()") {
		using label = idni::parser_strings::label;
		report dst;
		dst.error(code::internal_error, "boom");
		report src;
		src.error(code::invalid_argument, "bad value",
			{{label::value, std::string_view("")}});
		dst.append(std::move(src));
		REQUIRE(dst.nodes().size() == 2);
		CHECK(dst.format_message(1).find("value=)") != std::string::npos);
	}
}

TEST_SUITE("diagnostics: the value decides the kind, not the label") {

	TEST_CASE("a number under label::path prints the number") {
		using label = idni::parser_strings::label;
		report r;
		r.error(code::io_error, "failed", {{label::path, 42}});
		CHECK(r.format_message(0).find("path=42") != std::string::npos);
	}

	TEST_CASE("a text under label::exit_code prints the text") {
		using label = idni::parser_strings::label;
		report r;
		r.error(code::io_error, "failed",
			{{label::exit_code, std::string_view("stray-text")}});
		CHECK(r.format_message(0).find("exit code=stray-text")
			!= std::string::npos);
	}

	TEST_CASE("a label id under label::name prints its number") {
		using label = idni::parser_strings::label;
		report r;
		r.error(code::io_error, "failed", {{label::name, label::root}});
		CHECK(r.format_message(0).find("name=" + std::to_string(
			static_cast<int>(label::root))) != std::string::npos);
	}
}

// result<void> is the shape for a function that only succeeds or fails:
// success is the absence of an error, so there is no value to set and no
// third "neither value nor error" state.
static result<void> void_succeeds() {
	result<void> r;
	return r.with_value();
}

static result<void> void_fails() {
	result<void> r;
	return r.with_error(code::internal_error, "boom", 7);
}

static result<void> void_fails_with_assert_check() {
	result<void> r;
	return r.with_assert_check_error(code::solver_error, "backend failed");
}

TEST_SUITE("diagnostics: result<void>") {

	TEST_CASE("a fresh result<void> is a success") {
		result<void> r;
		CHECK(r.has_value());
		CHECK_FALSE(r.has_error());
		CHECK(r.is_well_formed());
	}

	TEST_CASE("error() makes it fail") {
		result<void> r;
		r.error(code::parse_error, "bad token");
		CHECK_FALSE(r.has_value());
		CHECK(r.has_error());
		CHECK(r.report().nodes().back().tag == code::parse_error);
	}

	TEST_CASE("with_error returns from a by-value result<void> function") {
		result<void> r = void_fails();
		CHECK_FALSE(r.has_value());
		CHECK(r.has_error());
		CHECK(r.report().nodes().back().tag == code::internal_error);
		CHECK(r.report().nodes().back().value == 7);
	}

	TEST_CASE("with_assert_check_error returns from a by-value function") {
		result<void> r = void_fails_with_assert_check();
		CHECK_FALSE(r.has_value());
		CHECK(r.has_error());
		CHECK(r.report().nodes().back().tag == code::solver_error);
	}

	TEST_CASE("with_value returns from a by-value result<void> function") {
		result<void> r = void_succeeds();
		CHECK(r.has_value());
		CHECK_FALSE(r.has_error());
	}

	TEST_CASE("with_value does not clear an error already held") {
		result<void> r;
		r.error(code::internal_error, "boom");
		result<void> out = r.with_value();
		CHECK_FALSE(out.has_value());
		CHECK(out.has_error());
	}

	TEST_CASE("merge of a failed void child fails a void result") {
		result<void> outer;
		result<void> child;
		child.error(code::parse_error, "child failed");
		outer.merge(std::move(child));
		CHECK_FALSE(outer.has_value());
		CHECK(outer.has_error());
		CHECK(outer.report().nodes().back().tag == code::parse_error);
	}

	TEST_CASE("operator<< chains merges into a result<void>") {
		result<void> outer;
		result<void> a, b;
		a.report().count("a", 1);
		b.report().count("b", 1);
		outer << std::move(a) << std::move(b);
		CHECK(outer.has_value());
		CHECK(outer.report().nodes().size() == 2);
	}

	TEST_CASE("a result<void> merges a result<int> child") {
		result<void> outer;
		result<int> child;
		child = 7;
		child.report().count("child-metric", 1);
		outer.merge(std::move(child));
		CHECK(outer.has_value());
		CHECK(outer.report().nodes().size() == 1);
		CHECK(outer.report().str(outer.report().nodes()[0].key)
			== "child-metric");
	}

	TEST_CASE("a result<int> merges a void child and keeps its value") {
		result<int> outer;
		outer = 5;
		result<void> child;
		child.report().count("child-metric", 1);
		outer.merge(std::move(child));
		CHECK(outer.has_value());
		CHECK_FALSE(outer.has_error());
		CHECK(*outer == 5);
		CHECK(outer.report().nodes().size() == 1);
	}

	TEST_CASE("a failed void child drops a result<int>'s value") {
		result<int> outer;
		outer = 5;
		result<void> child;
		child.error(code::solver_error, "child failed");
		outer.merge(std::move(child));
		CHECK_FALSE(outer.has_value());
		CHECK(outer.has_error());
		CHECK(outer.report().nodes().back().tag == code::solver_error);
	}
}

TEST_SUITE("diagnostics: merge_ok") {

	TEST_CASE("a void child that succeeded reports true and merges") {
		result<void> outer;
		result<void> child;
		child.report().count("child-metric", 1);
		CHECK(outer.merge_ok(std::move(child)));
		CHECK(outer.has_value());
		CHECK(outer.report().nodes().size() == 1);
	}

	TEST_CASE("a failed void child reports false and still merges") {
		result<void> outer;
		result<void> child;
		child.error(code::internal_error, "child failed");
		CHECK_FALSE(outer.merge_ok(std::move(child)));
		CHECK(outer.has_error());
		CHECK(outer.report().nodes().back().tag == code::internal_error);
	}

	TEST_CASE("a result<int> merge_ok a void child and keeps its value") {
		result<int> outer;
		outer = 5;
		result<void> child;
		child.report().count("child-metric", 1);
		CHECK(outer.merge_ok(std::move(child)));
		CHECK(outer.has_value());
		CHECK(*outer == 5);
		CHECK(outer.report().nodes().size() == 1);
	}

	TEST_CASE("a result<int> merge_ok failure drops its value") {
		result<int> outer;
		outer = 5;
		result<void> child;
		child.error(code::solver_error, "child failed");
		CHECK_FALSE(outer.merge_ok(std::move(child)));
		CHECK_FALSE(outer.has_value());
		CHECK(outer.has_error());
	}
}

// merge_take's constraint is on the child's value type, so a result<void>
// parent can still take a value out of a result<int> child.
TEST_SUITE("diagnostics: a result<void> takes a child's value") {

	TEST_CASE("merge_take takes the child's value or its error") {
		result<void> outer;
		result<int> ok;
		ok = 7;
		auto v = outer.merge_take(std::move(ok));
		CHECK(v == 7);
		CHECK(outer.has_value());

		result<void> failed;
		result<int> bad;
		bad.error(code::solver_error, "child failed");
		auto none = failed.merge_take(std::move(bad));
		CHECK(none == std::nullopt);
		CHECK_FALSE(failed.has_value());
		CHECK(failed.report().nodes().back().tag == code::solver_error);
	}
}

TEST_SUITE("term colors: the terminal check") {

	TEST_CASE("a pipe is no terminal") {
		int fds[2];
#ifdef _WIN32
		REQUIRE(_pipe(fds, 256, _O_BINARY) == 0);
		std::FILE* w = _fdopen(fds[1], "w");
#else
		REQUIRE(pipe(fds) == 0);
		std::FILE* w = fdopen(fds[1], "w");
#endif
		REQUIRE(w != nullptr);
		CHECK_FALSE(idni::term::is_tty(w));
		std::fclose(w);
#ifdef _WIN32
		_close(fds[0]);
#else
		close(fds[0]);
#endif
	}

#ifndef _WIN32
	// a pseudo terminal gives a terminal on a host without one
	TEST_CASE("a pseudo terminal is a terminal") {
		const int master = posix_openpt(O_RDWR | O_NOCTTY);
		if (master < 0) {
			MESSAGE("no pseudo terminal on this host, case skipped");
			return;
		}
		REQUIRE(grantpt(master) == 0);
		REQUIRE(unlockpt(master) == 0);
		const char* name = ptsname(master);
		REQUIRE(name != nullptr);
		const int fd = open(name, O_RDWR | O_NOCTTY);
		REQUIRE(fd >= 0);
		std::FILE* slave = fdopen(fd, "w");
		REQUIRE(slave != nullptr);
		CHECK(idni::term::is_tty(slave));
		std::fclose(slave);
		close(master);
	}
#endif
}

TEST_SUITE("diagnostics: an info message prints as a message line") {

	using label = idni::parser_strings::label;

	// The lines of one print() call on the info sink, with no colour.
	static std::vector<std::string> info_lines(const report& r) {
		std::vector<std::string> lines;
		r.print({ .error = {}, .warning = {},
			.info = [&lines](std::string_view l) {
				lines.emplace_back(l); } }, idni::term::colors(false));
		return lines;
	}

	TEST_CASE("an info node with an attribute prints its text and the attribute") {
		report r;
		r.info("Grammar reloaded", {{label::path, std::string_view("g.tgf")}});
		CHECK(info_lines(r) == std::vector<std::string>{
			"Grammar reloaded (path=g.tgf)" });
		CHECK(r.format_message(0) == "Grammar reloaded (path=g.tgf)");
	}

	TEST_CASE("a program info node prints as a message line") {
		report r;
		r.info(program_info(1), "fee paid",
			{{label::name, std::string_view("alice")}});
		r.info(program_info(2), "fee", size_t{ 12 });
		CHECK(info_lines(r) == std::vector<std::string>{
			"fee paid (name=alice)", "fee (value=12)" });
	}

	TEST_CASE("a counter prints as a counter row beside a message") {
		report r;
		r.count("parse", size_t{ 120 });
		r.info("Grammar reloaded", {{label::path, std::string_view("g.tgf")}});
		CHECK(info_lines(r) == std::vector<std::string>{
			"parse:    120", "Grammar reloaded (path=g.tgf)" });
		CHECK(r.format_message(0).empty());
	}

	TEST_CASE("is_info_message tells a message from a metric") {
		CHECK(is_info_message(code::info));
		CHECK(is_info_message(program_info(0)));
		CHECK(is_info_message(static_cast<code>(0x8010)));
		CHECK_FALSE(is_info_message(code::info_count));
		CHECK_FALSE(is_info_message(code::info_micros));
		CHECK_FALSE(is_info_message(code::info_scope));
		CHECK_FALSE(is_info_message(code::warning));
	}
}

TEST_SUITE("diagnostics: one color set per output") {

	TEST_CASE("colors on for stderr only color only the error line") {
		report r;
		r.error(code::parse_error, "boom");
		r.info("Grammar reloaded");
		std::vector<std::string> err, out;
		r.print({ .error = [&err](std::string_view l) { err.emplace_back(l); },
			.warning = [&err](std::string_view l) { err.emplace_back(l); },
			.info = [&out](std::string_view l) { out.emplace_back(l); } },
			sink_colors{ idni::term::colors(true), idni::term::colors(true),
				idni::term::colors(false) });
		REQUIRE(err.size() == 1);
		REQUIRE(out.size() == 1);
		CHECK(err[0].find('\x1b') != std::string::npos);
		CHECK(out[0].find('\x1b') == std::string::npos);
		CHECK(out[0] == "Grammar reloaded");
	}

	TEST_CASE("output_colors follows the color mode") {
		const sink_colors off = output_colors(color_mode::off);
		CHECK_FALSE(off.error.enabled);
		CHECK_FALSE(off.warning.enabled);
		CHECK_FALSE(off.info.enabled);
		const sink_colors always = output_colors(color_mode::always);
		CHECK(always.error.enabled);
		CHECK(always.warning.enabled);
		CHECK(always.info.enabled);
	}
}

TEST_SUITE("diagnostics: a deep report prints") {

	TEST_CASE("a chain of 1000000 nested errors prints each line in order") {
		constexpr size_t deep = 1000000;
		report r;
		const auto k = r.intern("e");
		for (size_t i = 0; i != deep; ++i)
			r.push_node(code::io_error, k, static_cast<int64_t>(i));
		for (size_t i = 0; i != deep; ++i) r.pop_node();
		size_t lines = 0;
		bool ordered = true;
		r.print({ .error = [&](std::string_view l) {
				ordered = ordered && l.starts_with("e")
					&& r.nodes()[lines].value
						== static_cast<int64_t>(lines);
				++lines; },
			.warning = {}, .info = {} }, idni::term::colors(false));
		CHECK(lines == deep);
		CHECK(ordered);
	}

	TEST_CASE("children print after their parent, in order") {
		report r;
		{
			auto a = r.open("a", code::info_count, size_t(1));
			{ auto b = r.open("b", code::info_count, size_t(2)); }
			{ auto c = r.open("c", code::info_count, size_t(3)); }
		}
		{ auto d = r.open("d", code::info_count, size_t(4)); }
		std::vector<std::string> lines;
		r.print({ .error = {}, .warning = {},
			.info = [&lines](std::string_view l) {
				lines.emplace_back(l); } }, idni::term::colors(false));
		REQUIRE(lines.size() == 4);
		CHECK(lines[0].starts_with("a:"));
		CHECK(lines[1].starts_with("\tb:"));
		CHECK(lines[2].starts_with("\tc:"));
		CHECK(lines[3].starts_with("d:"));
	}
}

TEST_SUITE("diagnostics: a warning and an info take a code") {

	TEST_CASE("the node carries the given code, the message and the value") {
		report r;
		r.warning(code::warning, "x");
		r.info(code::info_count, "rules", size_t{ 3 });
		REQUIRE(r.nodes().size() == 2);
		CHECK(r.nodes()[0].tag == code::warning);
		CHECK(r.str(r.nodes()[0].key) == "x");
		CHECK(r.nodes()[1].tag == code::info_count);
		CHECK(r.str(r.nodes()[1].key) == "rules");
		CHECK(r.nodes()[1].value == 3);
		CHECK_FALSE(r.has_error());
	}
}

TEST_SUITE("diagnostics: a print with an open scope") {

	TEST_CASE("the root of reset() and an open untimed scope print") {
		report r;
		r.reset();
		auto s = r.open("rules", code::info_count, size_t{ 3 });
		r.error(code::parse_error, "Bad header");
		std::vector<std::string> errors, infos;
		r.print({ .error = [&errors](std::string_view l) {
				errors.emplace_back(l); },
			.warning = {},
			.info = [&infos](std::string_view l) {
				infos.emplace_back(l); } }, idni::term::colors(false));
		CHECK(errors == std::vector<std::string>{ "Bad header" });
		REQUIRE(infos.size() == 2);
		CHECK(infos[0].starts_with("root"));
		CHECK(infos[1].starts_with("\trules:"));
	}
}

TEST_SUITE("diagnostics: the index of the dynamic strings") {

	TEST_CASE("a copy keeps the index, and a move takes it") {
		static_assert(std::is_nothrow_move_constructible_v<report>);
		static_assert(std::is_nothrow_move_assignable_v<report>);
		static_assert(std::is_nothrow_move_constructible_v<result<int>>);
		report empty;
		report empty_copy(empty);
		CHECK(empty_copy.intern_dynamic("new") == -1);
		report a;
		const auto first = a.intern_dynamic("first");
		report b(a);
		CHECK(b.intern_dynamic("first") == first);
		CHECK(b.intern_dynamic("second") == -2);
		CHECK(a.intern_dynamic("second") == -2);
		report c;
		c = b;
		CHECK(c.intern_dynamic("second") == -2);
		report& same = c;
		c = same;
		CHECK(c.intern_dynamic("first") == first);
		c = empty;
		CHECK(c.intern_dynamic("third") == -1);
		report d(std::move(b));
		CHECK(d.intern_dynamic("second") == -2);
		CHECK(d.str(first) == "first");
		report e;
		e = std::move(d);
		CHECK(e.intern_dynamic("first") == first);
		e.clear();
		CHECK(e.intern_dynamic("after") == -1);
	}
}

TEST_SUITE("diagnostics: a failed allocation of append") {

	std::string text_of(const report& r) {
		std::ostringstream os;
		r.reprint(os);
		return os.str();
	}

	TEST_CASE("each failed allocation leaves a report that prints"
		* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
		for (const bool moved : { false, true }) {
			CAPTURE(moved);
			bool done = false;
			for (std::size_t nth = 1; !done; ++nth) {
				CAPTURE(nth);
				REQUIRE(nth <= 100);
				report target;
				target.error(code::io_error, "The first error",
					{ { target.intern("path of the target"),
						std::string_view("a file of the target") } });
				report source;
				for (int i = 0; i != 8; ++i)
					source.error(code::io_error, "A later error",
						{ { source.intern("path of the source"),
							std::string_view("a file of the source") },
						  { source.intern("number of the source"), i } });
				const std::string before = text_of(target);
				bool failed = false;
				std::size_t calls = 0;
				try {
					allocation_scope allocations(nth);
					if (moved) target.append(std::move(source));
					else target.append(source);
					calls = new_calls;
				} catch (const std::bad_alloc&) {
					failed = true;
				}
				// a print of a node past the attributes reads outside the heap
				for (const auto& n : target.nodes())
					REQUIRE(std::size_t{ n.attr_off } + n.attr_cnt
						<= target.attrs().size());
				const std::string after = text_of(target);
				if (failed) CHECK(after == before);
				else {
					CHECK(calls < nth);
					CHECK(nth > 1);
					CHECK(target.nodes().size() == 9);
					CHECK(after.find("a file of the source")
						!= std::string::npos);
					done = true;
				}
			}
		}
	}
}
