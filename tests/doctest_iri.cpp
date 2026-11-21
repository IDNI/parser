// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Syntax tests of the IRI grammar of RFC 3987 and RFC 3986.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "recoders.h"
#include "format/iri/iri_parser.generated.h"
#include "format/iri/iri.h"
#include "format/iri/iri_ip.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifdef __linux__
#include <arpa/inet.h>
#endif

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define IRI_THREADS_TEST 1
#	include <thread>
#endif

using namespace idni;

// The threads test makes parse trees in the shared store on 8 threads.
[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

namespace {

// True when the whole of @p in parses from @p start, with a tree.
bool parse_found(const std::string& in, size_t start) {
	auto& p = iri_parser::instance();
	iri_parser::parse_options po;
	po.start = start;
	auto r = p.parse(in.data(), in.size(), po);
	return r.found && r.get_tree2() != nullptr;
}

// The checks with no tree give the answer of the full parse.
void check_same_as_parse(const std::string& in) {
	CAPTURE(in);
	CHECK(format::iri::is_iri(in) == parse_found(in, iri_parser::iri));
	CHECK(format::iri::is_iri_reference(in)
		== parse_found(in, iri_parser::iri_reference));
}

// True when the whole of @p in parses from @p start.
bool parses(const std::string& in, size_t start = SIZE_MAX) {
	check_same_as_parse(in);
	return parse_found(in, start);
}

// The printed shaped tree of @p in, which must parse.
std::string tree_of(const std::string& in) {
	auto& p = iri_parser::instance();
	auto r = p.parse(in.data(), in.size());
	REQUIRE(r.found);
	return iri_parser::tree::get(r.get_shaped_tree2()).print_to_str();
}

// No rule name of the grammar is a part of another one that a test reads.
bool has_node(const std::string& tree, const std::string& name) {
	return tree.find(name) != std::string::npos;
}

std::string utf8(char32_t cp) {
	return to_std_string(std::u32string(1, cp));
}

// The code points of ucschar and of iprivate, as RFC 3987 lists them.
constexpr std::array<std::pair<char32_t, char32_t>, 17> ucschar_ranges{{
	{ 0xA0, 0xD7FF }, { 0xF900, 0xFDCF }, { 0xFDF0, 0xFFEF },
	{ 0x10000, 0x1FFFD }, { 0x20000, 0x2FFFD }, { 0x30000, 0x3FFFD },
	{ 0x40000, 0x4FFFD }, { 0x50000, 0x5FFFD }, { 0x60000, 0x6FFFD },
	{ 0x70000, 0x7FFFD }, { 0x80000, 0x8FFFD }, { 0x90000, 0x9FFFD },
	{ 0xA0000, 0xAFFFD }, { 0xB0000, 0xBFFFD }, { 0xC0000, 0xCFFFD },
	{ 0xD0000, 0xDFFFD }, { 0xE1000, 0xEFFFD } }};
constexpr std::array<std::pair<char32_t, char32_t>, 3> iprivate_ranges{{
	{ 0xE000, 0xF8FF }, { 0xF0000, 0xFFFFD }, { 0x100000, 0x10FFFD } }};

template <size_t N>
bool in_ranges(const std::array<std::pair<char32_t, char32_t>, N>& rs,
	char32_t cp)
{
	for (const auto& [lo, hi] : rs) if (lo <= cp && cp <= hi) return true;
	return false;
}

bool is_surrogate(char32_t cp) { return cp >= 0xD800 && cp <= 0xDFFF; }

// The text of an IPv6 address with @p before groups, "::" and @p after
// groups, or the eight groups without "::" when @p compressed is false.
std::string ipv6(size_t before, size_t after, bool compressed,
	bool dotted_tail = false)
{
	std::string s;
	auto groups = [&s](size_t n, size_t first) {
		for (size_t i = 0; i != n; ++i)
			s += (i ? ":" : "") + std::to_string(first + i);
	};
	groups(before, 1);
	if (compressed) s += "::";
	else if (before && after) s += ":";
	groups(after, 10);
	if (dotted_tail) s += std::string(after ? ":" : "") + "1.2.3.4";
	return s;
}

} // namespace

TEST_SUITE("iri: ipv6address") {

	TEST_CASE("the nine forms of RFC 3986") {
		for (const std::string in : {
			"1:2:3:4:5:6:7:8", "1:2:3:4:5:6:1.2.3.4",
			"::2:3:4:5:6:7:8",
			"1::3:4:5:6:7:8", "::3:4:5:6:7:8",
			"1:2::4:5:6:7:8",
			"1:2:3::5:6:7:8",
			"1:2:3:4::6:7:8",
			"1:2:3:4:5::7:8", "::1.2.3.4",
			"1:2:3:4:5:6::8", "::1",
			"1:2:3:4:5:6:7::", "::",
			"ffff:FFFF:0:a:B:c:D:e" })
		{
			CAPTURE(in);
			CHECK(parses(in, iri_parser::ipv6address));
			CHECK(parses("x://[" + in + "]"));
		}
	}

	TEST_CASE("each legal place of the double colon") {
		for (size_t before = 0; before <= 7; ++before)
		for (size_t after = 0; before + after <= 7; ++after) {
			CAPTURE(before);
			CAPTURE(after);
			CHECK(parses(ipv6(before, after, true),
				iri_parser::ipv6address));
			if (before + after <= 5) CHECK(parses(
				ipv6(before, after, true, true),
				iri_parser::ipv6address));
		}
	}

	TEST_CASE("too many groups, two double colons and bad groups") {
		for (const std::string in : {
			"1:2:3:4:5:6:7:8:9", "1:2:3:4:5:6:7", "1:2:3:4:5:6:7:8::",
			"::1:2:3:4:5:6:7:8", "1::2::3", "1:::2", ":1::",
			"12345::", "1:2:3:4:5:6:7:1.2.3.4", "g::", "[::1]",
			"::1.2.3", "::256.0.0.0" })
		{
			CAPTURE(in);
			CHECK_FALSE(parses(in, iri_parser::ipv6address));
		}
	}
}

TEST_SUITE("iri: ipv4address") {

	TEST_CASE("dec_octet takes 0 to 255 without a leading zero") {
		for (const std::string o : { "0", "9", "10", "99", "100", "199",
			"200", "249", "250", "255" })
		{
			CAPTURE(o);
			CHECK(parses(o + ".0.0.0", iri_parser::ipv4address));
			CHECK(parses("0.0.0." + o, iri_parser::ipv4address));
		}
		for (const std::string o : { "256", "01", "001", "260", "300",
			"1000", "" })
		{
			CAPTURE(o);
			CHECK_FALSE(parses(o + ".0.0.0", iri_parser::ipv4address));
		}
		CHECK_FALSE(parses("1.2.3", iri_parser::ipv4address));
		CHECK_FALSE(parses("1.2.3.4.5", iri_parser::ipv4address));
	}

	TEST_CASE("the first match wins: ipv4address before ireg_name") {
		const std::string v4 = tree_of("http://127.0.0.1/");
		CHECK(has_node(v4, "ipv4address"));
		CHECK(has_node(v4, "dec_octet"));
		CHECK_FALSE(has_node(v4, "ireg_name"));
		const std::string name = tree_of("http://0177.0.0.1/");
		CHECK(has_node(name, "ireg_name"));
		CHECK_FALSE(has_node(name, "ipv4address"));
	}

	TEST_CASE("the shaped tree keeps h16 and ls32") {
		const std::string t = tree_of("x://[1:2:3:4:5:6:7.8.9.10]");
		CHECK(has_node(t, "ipv6address"));
		CHECK(has_node(t, "h16"));
		CHECK(has_node(t, "ls32"));
		CHECK(has_node(t, "ipv4address"));
	}
}

TEST_SUITE("iri: parts") {

	TEST_CASE("an empty part differs from an absent part") {
		const std::string none = tree_of("http://h");
		CHECK_FALSE(has_node(none, "iquery"));
		CHECK_FALSE(has_node(none, "ifragment"));
		CHECK(has_node(tree_of("http://h?"), "iquery"));
		CHECK(has_node(tree_of("http://h#"), "ifragment"));
		CHECK(has_node(tree_of("http://h:"), "port"));
		CHECK(parses("http://"));
		CHECK(parses("x:"));
		CHECK(parses(""));
	}

	TEST_CASE("absolute and relative references") {
		for (const std::string in : { "http://u@h:80/p/q?a=b#f",
			"urn:isbn:0451450523", "mailto:a@b", "x:/a/b", "x:a/b",
			"//h/p", "/p", "p/q", "?q", "#f", "a+b-c.d:e" })
		{
			CAPTURE(in);
			CHECK(parses(in));
		}
		CHECK(parses("x:/a", iri_parser::iri));
		CHECK_FALSE(parses("/a", iri_parser::iri));
		CHECK(parses("x:/a?q", iri_parser::absolute_iri));
		CHECK_FALSE(parses("x:/a#f", iri_parser::absolute_iri));
		// a scheme starts with a letter, and a first segment has no colon
		CHECK_FALSE(parses("1x:/a"));
		CHECK_FALSE(parses("a b"));
		CHECK_FALSE(parses("x://h:8a"));
	}

	TEST_CASE("percent triplets") {
		CHECK(parses("x:%41%7e/%Ff?%20#%00"));
		CHECK_FALSE(parses("x:%G0"));
		CHECK_FALSE(parses("x:%4"));
		CHECK_FALSE(parses("x:/a?%"));
	}

	TEST_CASE("ipvfuture") {
		CHECK(parses("x://[v1.a:b]"));
		CHECK(parses("x://[VF.~]"));
		CHECK_FALSE(parses("x://[v.a]"));
		CHECK_FALSE(parses("x://[v1.]"));
	}
}

TEST_SUITE("iri: code points") {

	TEST_CASE("iprivate only in iquery") {
		const std::string priv = utf8(0xE000);
		CHECK(parses("x:/a?" + priv));
		CHECK_FALSE(parses("x:/" + priv));
		CHECK_FALSE(parses("x:/a#" + priv));
		CHECK_FALSE(parses("x://" + priv));
	}

	TEST_CASE("malformed UTF-8 and a surrogate are refused") {
		for (const std::string& in : { std::string("x:/\xC3"),
			std::string("x:/\xED\xA0\x80"), std::string("x:/\xC0\xAF"),
			std::string("x:/\xFF"), std::string("x:/a?\xF4\x90\x80\x80") })
		{
			CHECK_FALSE(parses(in));
		}
	}

	TEST_CASE("the ends of each ucschar and iprivate range and their neighbors") {
		std::vector<char32_t> cps;
		for (const auto& [lo, hi] : ucschar_ranges)
			cps.insert(cps.end(), { char32_t(lo - 1), lo, hi,
				char32_t(hi + 1) });
		for (const auto& [lo, hi] : iprivate_ranges)
			cps.insert(cps.end(), { char32_t(lo - 1), lo, hi,
				char32_t(hi + 1) });
		for (char32_t cp : cps) {
			if (is_surrogate(cp) || cp > 0x10FFFF) continue;
			CAPTURE(static_cast<uint32_t>(cp));
			const std::string c = utf8(cp);
			const bool ucs = in_ranges(ucschar_ranges, cp);
			const bool priv = in_ranges(iprivate_ranges, cp);
			CHECK(parses("x:/" + c) == ucs);
			CHECK(parses("x:/a#" + c) == ucs);
			CHECK(parses("x:/a?" + c) == (ucs || priv));
		}
	}
}

namespace {

using bytes4 = std::array<uint8_t, 4>;
using bytes16 = std::array<uint8_t, 16>;

bytes16 from_groups(const std::array<uint16_t, 8>& groups) {
	bytes16 b{};
	for (size_t i = 0; i != 8; ++i) {
		b[2 * i] = static_cast<uint8_t>(groups[i] >> 8);
		b[2 * i + 1] = static_cast<uint8_t>(groups[i] & 0xFF);
	}
	return b;
}

// The system parser reads the same address to the same bytes.
void check_system_v4([[maybe_unused]] const std::string& text,
	[[maybe_unused]] const bytes4& b)
{
#ifdef __linux__
	bytes4 sys{};
	REQUIRE(::inet_pton(AF_INET, text.c_str(), sys.data()) == 1);
	CHECK(sys == b);
#endif
}

void check_system_v6([[maybe_unused]] const std::string& text,
	[[maybe_unused]] const bytes16& b)
{
#ifdef __linux__
	bytes16 sys{};
	REQUIRE(::inet_pton(AF_INET6, text.c_str(), sys.data()) == 1);
	CHECK(sys == b);
#endif
}

bytes16 v6(const std::string& text) {
	CAPTURE(text);
	auto r = format::iri::ipv6_bytes(text);
	REQUIRE(r.has_value());
	check_system_v6(text, r.value());
	return r.value();
}

// The error of a text that is no address names the text.
template <typename R>
void check_refused(const R& r, std::string_view text,
	std::string_view message)
{
	CHECK_FALSE(r.has_value());
	REQUIRE(r.report().has_error());
	const std::string m = r.report().format_message(
		r.report().first_error_index().value());
	CHECK(m.find(message) != std::string::npos);
	CHECK(m.find(std::string(text.substr(0, text.find('\0'))))
		!= std::string::npos);
}

// The pieces of @p text as "h:value@at" for a group and "o:value@at" for an
// octet, so a table can check the value and the place of each piece.
std::string ip_pieces_text(std::string_view text, size_t start) {
	std::vector<format::iri::detail::ip_piece> pieces;
	if (!format::iri::detail::ip_pieces(text, start, pieces)) return "refused";
	std::string out;
	for (const auto& p : pieces) {
		if (!out.empty()) out += ' ';
		out += (p.octet ? "o:" : "h:") + std::to_string(p.value) + '@'
			+ std::to_string(p.at);
	}
	return out;
}

} // namespace

TEST_SUITE("iri: ip bytes") {

	TEST_CASE("the value and the place of each IP piece") {
		const std::pair<std::string, std::string> v4[] = {
			{ "0.9.10.99", "o:0@0 o:9@2 o:10@4 o:99@7" },
			{ "100.199.200.249", "o:100@0 o:199@4 o:200@8 o:249@12" },
			{ "250.255.1.0", "o:250@0 o:255@4 o:1@8 o:0@10" },
		};
		for (const auto& [text, pieces] : v4) {
			CAPTURE(text);
			CHECK(ip_pieces_text(text, iri_parser::ipv4address) == pieces);
		}
		const std::pair<std::string, std::string> v6[] = {
			{ "1:12:123:1234:a:Ab:aBc:ABCD", "h:1@0 h:18@2 h:291@5 h:4660@9 "
				"h:10@14 h:171@16 h:2748@19 h:43981@23" },
			{ "::", "" },
			{ "::1", "h:1@2" },
			{ "1::", "h:1@0" },
			{ "12::34", "h:18@0 h:52@4" },
			{ "::ffff:1.2.3.4", "h:65535@2 o:1@7 o:2@9 o:3@11 o:4@13" },
			{ "1:2:3:4:5:6:10.20.30.40", "h:1@0 h:2@2 h:3@4 h:4@6 h:5@8 "
				"h:6@10 o:10@12 o:20@15 o:30@18 o:40@21" },
		};
		for (const auto& [text, pieces] : v6) {
			CAPTURE(text);
			CHECK(ip_pieces_text(text, iri_parser::ipv6address) == pieces);
		}
	}

	TEST_CASE("bad IP forms of each piece") {
		for (const std::string_view text : { "1.2.3", "256.1.1.1", "01.1.1.1",
			"1.2.3.4 ", "1.2.3.", "a.2.3.4" })
		{
			CAPTURE(std::string(text));
			check_refused(format::iri::ipv4_bytes(text), text,
				"not an IPv4 address");
		}
		for (const std::string_view text : { "12345::", "g::",
			"1:2:3:4:5:6:7:8:9", ":1", "1:::2", "::1.2.3", "::1.2.3.256",
			"::01.2.3.4" })
		{
			CAPTURE(std::string(text));
			check_refused(format::iri::ipv6_bytes(text), text,
				"not an IPv6 address");
		}
	}

	TEST_CASE("IPv4 bytes") {
		const std::pair<std::string, bytes4> cases[] = {
			{ "127.0.0.1", { 0x7F, 0, 0, 1 } },
			{ "0.0.0.0", { 0, 0, 0, 0 } },
			{ "255.255.255.255", { 0xFF, 0xFF, 0xFF, 0xFF } },
			{ "10.200.249.9", { 10, 200, 249, 9 } },
		};
		for (const auto& [text, b] : cases) {
			CAPTURE(text);
			auto r = format::iri::ipv4_bytes(text);
			REQUIRE(r.has_value());
			CHECK(r.value() == b);
			check_system_v4(text, r.value());
		}
	}

	TEST_CASE("IPv4 refused") {
		for (const std::string_view text : { std::string_view("127.1"),
			std::string_view("0177.0.0.1"), std::string_view("1.2.3.4.5"),
			std::string_view("256.0.0.0"), std::string_view(" 127.0.0.1"),
			std::string_view("127.0.0.1 "), std::string_view(""),
			std::string_view("127.0.0.1\0x", 11) })
		{
			CAPTURE(std::string(text));
			check_refused(format::iri::ipv4_bytes(text), text,
				"not an IPv4 address");
		}
	}

	TEST_CASE("a text longer than the longest address gets no parse") {
		const std::string v4 = "255.255.255.255";
		const std::string v6long =
			"ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.255";
		REQUIRE(v4.size() == 15);
		REQUIRE(v6long.size() == 45);
		CHECK(format::iri::ipv4_bytes(v4).has_value());
		CHECK(v6(v6long) == bytes16{ 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
			0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF });
		// the error of a parse names the text, this error only its size
		const std::string huge(size_t{ 1 } << 24, '1');
		auto check_too_long = [](const auto& r, size_t size,
			size_t limit)
		{
			CHECK_FALSE(r.has_value());
			CHECK(r.report().error_attr(parser_strings::label::size)
				== static_cast<int64_t>(size));
			CHECK(r.report().error_attr(parser_strings::label::limit)
				== static_cast<int64_t>(limit));
			CHECK_FALSE(r.report().error_text_attr(
				parser_strings::label::value).has_value());
		};
		check_too_long(format::iri::ipv4_bytes("0" + v4), 16, 15);
		check_too_long(format::iri::ipv4_bytes(huge), huge.size(), 15);
		check_too_long(format::iri::ipv6_bytes(v6long + "f"), 46, 45);
		check_too_long(format::iri::ipv6_bytes(huge), huge.size(), 45);
	}

	TEST_CASE("the loopback forms") {
		bytes16 loop{};
		loop[15] = 1;
		for (const std::string text : { "::1", "0::1", "0000::0001",
			"0:0:0:0:0:0:0:1", "::0.0.0.1" })
			CHECK(v6(text) == loop);
		const bytes16 mapped = from_groups({ 0, 0, 0, 0, 0, 0xFFFF,
			0x7F00, 0x0001 });
		CHECK(v6("::ffff:127.0.0.1") == mapped);
		CHECK(v6("::FFFF:7f00:1") == mapped);
		CHECK(v6("::127.0.0.1") == from_groups({ 0, 0, 0, 0, 0, 0,
			0x7F00, 0x0001 }));
		CHECK(v6("::") == bytes16{});
	}

	TEST_CASE("the nine forms") {
		const std::pair<std::string, std::array<uint16_t, 8>> cases[] = {
			{ "1:2:3:4:5:6:7:8", { 1, 2, 3, 4, 5, 6, 7, 8 } },
			{ "1:2:3:4:5:6:1.2.3.4", { 1, 2, 3, 4, 5, 6, 0x0102, 0x0304 } },
			{ "::2:3:4:5:6:7:8", { 0, 2, 3, 4, 5, 6, 7, 8 } },
			{ "1::3:4:5:6:7:8", { 1, 0, 3, 4, 5, 6, 7, 8 } },
			{ "1:2::4:5:6:7:8", { 1, 2, 0, 4, 5, 6, 7, 8 } },
			{ "1:2:3::5:6:7:8", { 1, 2, 3, 0, 5, 6, 7, 8 } },
			{ "1:2:3:4::6:7:8", { 1, 2, 3, 4, 0, 6, 7, 8 } },
			{ "1:2:3:4:5::7:8", { 1, 2, 3, 4, 5, 0, 7, 8 } },
			{ "::1.2.3.4", { 0, 0, 0, 0, 0, 0, 0x0102, 0x0304 } },
			{ "1:2:3:4:5:6::8", { 1, 2, 3, 4, 5, 6, 0, 8 } },
			{ "1:2:3:4:5:6:7::", { 1, 2, 3, 4, 5, 6, 7, 0 } },
			{ "1::", { 1, 0, 0, 0, 0, 0, 0, 0 } },
			{ "ABcd:ef01::9:0.255.1.0", { 0xABCD, 0xEF01, 0, 0, 0, 9,
				0x00FF, 0x0100 } },
		};
		for (const auto& [text, groups] : cases)
			CHECK(v6(text) == from_groups(groups));
	}

	TEST_CASE("each legal place of the double colon gives the system bytes") {
		for (size_t before = 0; before <= 7; ++before)
		for (size_t after = 0; before + after <= 7; ++after) {
			v6(ipv6(before, after, true));
			if (before + after <= 5) v6(ipv6(before, after, true, true));
		}
	}

	TEST_CASE("IPv6 refused") {
		for (const std::string_view text : { std::string_view("[::1]"),
			std::string_view("::1%eth0"), std::string_view(" ::1"),
			std::string_view("::1 "), std::string_view("1::2::3"),
			std::string_view("1:2:3:4:5:6:7"), std::string_view(""),
			std::string_view("::1\0x", 5) })
		{
			CAPTURE(std::string(text));
			check_refused(format::iri::ipv6_bytes(text), text,
				"not an IPv6 address");
		}
	}
}


namespace {

using format::iri::bidi_ok;
using format::iri::is_iri;
using format::iri::is_iri_reference;
using format::iri::is_uri;

// @p s with each upper case letter as a Hebrew letter, as RFC 3987
// section 4.4 writes a right-to-left character.
std::string rtl(const std::string& s) {
	std::u32string out;
	for (char c : s) out.push_back(c >= 'A' && c <= 'Z'
		? static_cast<char32_t>(0x05D0 + (c - 'A')) : char32_t(c));
	return to_std_string(out);
}

std::string printed(const diagnostics::report& rep) {
	std::ostringstream os;
	rep.print(os);
	return os.str();
}

} // namespace

TEST_SUITE("iri: is_iri and is_uri") {

	TEST_CASE("the examples of RFC 3986 section 1.1.2") {
		for (const std::string in : { "ftp://ftp.is.co.za/rfc/rfc1808.txt",
			"http://www.ietf.org/rfc/rfc2396.txt",
			"ldap://[2001:db8::7]/c=GB?objectClass?one",
			"mailto:John.Doe@example.com",
			"news:comp.infosystems.www.servers.unix",
			"tel:+1-816-555-1212", "telnet://192.0.2.16:80/",
			"urn:oasis:names:specification:docbook:dtd:xml:4.1.2" })
		{
			CAPTURE(in);
			CHECK(is_iri(in));
			CHECK(is_uri(in));
			check_same_as_parse(in);
		}
	}

	TEST_CASE("the IRI examples of RFC 3987 section 3.1") {
		const std::string pairs[][2] = {
			{ "http://www.example.org/red%09ros" + utf8(0xE9) + "#red",
			  "http://www.example.org/red%09ros%C3%A9#red" },
			{ "http://example.com/" + utf8(0x10300) + utf8(0x10301)
				+ utf8(0x10302),
			  "http://example.com/%F0%90%8C%80%F0%90%8C%81%F0%90%8C%82" },
			{ "http://r" + utf8(0xE9) + "sum" + utf8(0xE9) + ".example.org",
			  "http://r%C3%A9sum%C3%A9.example.org" } };
		for (const auto& [iri, uri] : pairs) {
			CAPTURE(iri);
			CHECK(is_iri(iri));
			CHECK_FALSE(is_uri(iri));
			CHECK(is_iri(uri));
			CHECK(is_uri(uri));
			check_same_as_parse(iri);
			check_same_as_parse(uri);
		}
		CHECK(is_uri("http://xn--rsum-bpad.example.org"));
	}

	TEST_CASE("any scheme, and a fragment is legal") {
		for (const std::string in : { "urn:isbn:0451450523", "x:y", "x:",
			"a+b-c.d:e", "x:/a#f", "x://h?q#f" })
		{
			CAPTURE(in);
			CHECK(is_iri(in));
			check_same_as_parse(in);
		}
	}

	TEST_CASE("a relative reference is no IRI") {
		for (const std::string in : { "//h/p", "/p", "p", "?q", "#f" }) {
			CAPTURE(in);
			CHECK_FALSE(is_iri(in));
			CHECK_FALSE(is_uri(in));
			check_same_as_parse(in);
		}
	}

	TEST_CASE("a percent triplet is syntax for is_uri") {
		CHECK(is_uri("x:/%FF%C0"));
		CHECK_FALSE(is_uri("x:/%G0"));
	}

	TEST_CASE("the empty text, malformed UTF-8, a surrogate and a NUL") {
		for (const std::string& in : { std::string(),
			std::string("x:/\xC3"), std::string("x:/\xC0\xAF"),
			std::string("x:/\xED\xA0\x80"), std::string("x:/a\0b", 6) })
		{
			CHECK_FALSE(is_iri(in));
			CHECK_FALSE(is_uri(in));
			CHECK_FALSE(bidi_ok(in).has_value());
			check_same_as_parse(in);
		}
	}

	TEST_CASE("the checks with no tree give the answer of the parse") {
		const std::string long_iri = "https://user:pw@www.example.org:8080"
			"/a/very/long/path?query=value&third=%20encoded%20#fragment";
		for (const std::string& in : { std::string("http://example.org/a"),
			long_iri, std::string("a/b?c#d"), std::string("//h"),
			std::string("http://[2001:db8::7]/c=GB?objectClass?one") })
		{
			CAPTURE(in);
			CHECK(is_iri_reference(in));
			check_same_as_parse(in);
		}
		// a space, a bad IPv6 address, a bad port, a cut UTF-8 character
		// and an invalid UTF-8 byte
		for (const std::string& in : { std::string("http://example.org/a b"),
			std::string("http://[2001:db8:::7]/"), std::string("http://a:b/"),
			std::string("http://example.org/\xC3"),
			std::string("http://example.org/\xE2\x82"),
			std::string("http://example.org/\xFE"),
			std::string("http://ex\x80mple.org/") })
		{
			CAPTURE(in);
			CHECK_FALSE(is_iri(in));
			CHECK_FALSE(is_iri_reference(in));
			check_same_as_parse(in);
		}
	}

	TEST_CASE("a literal bidi format character is no IRI") {
		constexpr char32_t bidi_format[] = { 0x200E, 0x200F, 0x202A, 0x202B,
			0x202C, 0x202D, 0x202E };
		for (char32_t cp : bidi_format)
		{
			CAPTURE(static_cast<unsigned>(cp));
			CHECK_FALSE(is_iri("x:/" + utf8(cp)));
			CHECK_FALSE(is_iri("http://h/a" + utf8(cp) + "b?q#f"));
			CHECK_FALSE(is_iri_reference("a" + utf8(cp) + "b?q#f"));
		}
		const std::string rlo = "x:/" + utf8(0x202E);
		auto r = bidi_ok(rlo);
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== format::iri::detail::not_iri);
		CHECK(printed(r.report()).find("value=" + rlo) != std::string::npos);
		// a percent triplet is syntax, and the neighbors are legal
		CHECK(is_iri("x:/%E2%80%AE"));
		CHECK(is_iri("x:/" + utf8(0x2029)));
		CHECK(is_iri("x:/" + utf8(0x202F)));
	}
}

TEST_SUITE("iri: bidi_ok") {

	TEST_CASE("an LTR IRI and an RTL host label pass") {
		CHECK(bidi_ok("http://u@h.example/a/b?q#f").has_value());
		CHECK(bidi_ok(rtl("http://AB.example/")).has_value());
		CHECK(bidi_ok(rtl("x://AB@h/")).has_value());
		CHECK(bidi_ok(rtl("x:/A1B?CD#EF")).has_value());
	}

	TEST_CASE("an RTL letter and then a Latin letter fail with the mixed rule") {
		const std::string in = rtl("x:/A") + "a";
		CHECK(is_iri(in));
		auto r = bidi_ok(in);
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code()
			== diagnostics::code::invalid_argument);
		CHECK(r.report().first_error_message()
			== format::iri::detail::bidi_mixed);
		const std::string p = printed(r.report());
		CHECK(p.find("rule=mixed") != std::string::npos);
		CHECK(p.find("component=isegment") != std::string::npos);
	}

	TEST_CASE("an RTL component starts and ends with an RTL character") {
		auto end = bidi_ok(rtl("x:/AB1"));
		REQUIRE_FALSE(end.has_value());
		CHECK(end.report().first_error_message()
			== format::iri::detail::bidi_end);
		auto start = bidi_ok(rtl("x:/a?1AB"));
		REQUIRE_FALSE(start.has_value());
		CHECK(start.report().first_error_message()
			== format::iri::detail::bidi_start);
		CHECK(printed(start.report()).find("component=iquery")
			!= std::string::npos);
	}

	TEST_CASE("an RTL iuserinfo is a component") {
		auto r = bidi_ok(rtl("x://Ab@h/"));
		REQUIRE_FALSE(r.has_value());
		CHECK(printed(r.report()).find("component=iuserinfo")
			!= std::string::npos);
	}

	TEST_CASE("a percent triplet is not decoded") {
		// %D7%90 is an encoded Hebrew letter, and its hex letters are L
		CHECK(bidi_ok("x:/%D7%90").has_value());
		const std::string in = rtl("x:/A") + "%D7%90" + rtl("B");
		REQUIRE(is_iri(in));
		auto r = bidi_ok(in);
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== format::iri::detail::bidi_mixed);
	}

	TEST_CASE("the examples 1, 7, 8, 9 and 10 of RFC 3987 section 4.4") {
		CHECK(bidi_ok(rtl("http://ab.CDEFGH.ij/kl/mn/op.html")).has_value());
		CHECK(bidi_ok(rtl("http://ab.CDE123FGH.ij/kl/mn/op.html"))
			.has_value());
		CHECK(bidi_ok(rtl("http://ab.CDEFGH.123/kl/mn/op.html"))
			.has_value());
		for (const std::string in : { "http://ab.cd.ef/GH1/2IJ/KL.html",
			"http://ab.cd.ef/GH%31/%32IJ/KL.html" })
		{
			CAPTURE(in);
			CHECK(is_iri(rtl(in)));
			auto r = bidi_ok(rtl(in));
			REQUIRE_FALSE(r.has_value());
			CHECK(r.report().first_error_message()
				== format::iri::detail::bidi_end);
			const std::string p = printed(r.report());
			CHECK(p.find("rule=start") != std::string::npos);
			CHECK(p.find("rule=mixed") != std::string::npos);
		}
	}

	TEST_CASE("a text that is no IRI is an error with the text") {
		auto r = bidi_ok("//h/p");
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== format::iri::detail::not_iri);
		CHECK(printed(r.report()).find("//h/p") != std::string::npos);
	}
}

TEST_SUITE("iri: parse_uri and uri_port") {

using format::iri::host_kind;
using format::iri::parse_uri;
using format::iri::uri_parts;
using format::iri::uri_port;
using format::iri::detail::parse_iri;
using format::iri::detail::uri_parts_from_tree;

TEST_CASE("uri_parts_from_tree maps code point spans to bytes") {
	const std::string host = "r" + utf8(0xE9) + "sum.example.org";
	const std::string iri = "http://" + host + "/p";
	REQUIRE(parse_iri(iri, [&](tref root) {
		const uri_parts p = uri_parts_from_tree(root, iri);
		CHECK(p.scheme == "http");
		REQUIRE(p.host.has_value());
		CHECK(*p.host == host);
		CHECK(p.path == "/p");
		return true;
	}));
}

TEST_CASE("each part of a hierarchical URI") {
	const std::string uri =
		"https://user:pw@example.com:8443/a/b?x=1#top";
	auto r = parse_uri(uri);
	REQUIRE(r.has_value());
	const uri_parts& p = *r;
	CHECK(p.scheme == "https");
	REQUIRE(p.authority.has_value());
	CHECK(*p.authority == "user:pw@example.com:8443");
	REQUIRE(p.userinfo.has_value());
	CHECK(*p.userinfo == "user:pw");
	REQUIRE(p.host.has_value());
	CHECK(*p.host == "example.com");
	REQUIRE(p.kind.has_value());
	CHECK(*p.kind == host_kind::reg_name);
	REQUIRE(p.port.has_value());
	CHECK(*p.port == "8443");
	CHECK(p.path == "/a/b");
	REQUIRE(p.query.has_value());
	CHECK(*p.query == "x=1");
	REQUIRE(p.fragment.has_value());
	CHECK(*p.fragment == "top");
}

TEST_CASE("absent and empty parts") {
	auto mailto = parse_uri("mailto:a@b.c");
	REQUIRE(mailto.has_value());
	CHECK_FALSE(mailto->authority.has_value());
	CHECK_FALSE(mailto->host.has_value());
	CHECK_FALSE(mailto->kind.has_value());
	CHECK(mailto->path == "a@b.c");

	auto file = parse_uri("file:///etc");
	REQUIRE(file.has_value());
	REQUIRE(file->authority.has_value());
	REQUIRE(file->host.has_value());
	CHECK(file->host->empty());
	REQUIRE(file->kind.has_value());
	CHECK(*file->kind == host_kind::reg_name);
	CHECK(file->path == "/etc");

	auto empty_port = parse_uri("http://h:");
	REQUIRE(empty_port.has_value());
	REQUIRE(empty_port->port.has_value());
	CHECK(empty_port->port->empty());

	auto no_port = parse_uri("http://h");
	REQUIRE(no_port.has_value());
	CHECK_FALSE(no_port->port.has_value());

	auto empty_user = parse_uri("http://@h");
	REQUIRE(empty_user.has_value());
	REQUIRE(empty_user->userinfo.has_value());
	CHECK(empty_user->userinfo->empty());

	auto empty_query = parse_uri("http://h?");
	REQUIRE(empty_query.has_value());
	REQUIRE(empty_query->query.has_value());
	CHECK(empty_query->query->empty());

	auto empty_frag = parse_uri("http://h#");
	REQUIRE(empty_frag.has_value());
	REQUIRE(empty_frag->fragment.has_value());
	CHECK(empty_frag->fragment->empty());
}

TEST_CASE("each host kind") {
	auto v6 = parse_uri("http://[::1]:80");
	REQUIRE(v6.has_value());
	REQUIRE(v6->kind.has_value());
	CHECK(*v6->kind == host_kind::ip_literal);

	auto v4 = parse_uri("http://127.0.0.1");
	REQUIRE(v4.has_value());
	REQUIRE(v4->kind.has_value());
	CHECK(*v4->kind == host_kind::ipv4);

	auto name = parse_uri("http://example.com");
	REQUIRE(name.has_value());
	REQUIRE(name->kind.has_value());
	CHECK(*name->kind == host_kind::reg_name);
}

TEST_CASE("uri_port reads and rejects ports") {
	uri_parts no_port;
	CHECK(uri_port(no_port).has_value());
	CHECK_FALSE(*uri_port(no_port));

	uri_parts zero;
	zero.port = std::string_view("0");
	REQUIRE(uri_port(zero).has_value());
	CHECK(**uri_port(zero) == 0);

	uri_parts max;
	max.port = std::string_view("65535");
	REQUIRE(uri_port(max).has_value());
	CHECK(**uri_port(max) == 65535);

	uri_parts lead;
	lead.port = std::string_view("0080");
	REQUIRE(uri_port(lead).has_value());
	CHECK(**uri_port(lead) == 80);

	uri_parts empty;
	empty.port = std::string_view("");
	auto empty_r = uri_port(empty);
	REQUIRE_FALSE(empty_r.has_value());
	CHECK(empty_r.report().first_error_code()
		== diagnostics::code::invalid_argument);
	CHECK(empty_r.report().first_error_message()
		== format::iri::detail::port_empty);

	uri_parts bad_digit;
	bad_digit.port = std::string_view("8a");
	auto digit_r = uri_port(bad_digit);
	REQUIRE_FALSE(digit_r.has_value());
	CHECK(digit_r.report().first_error_code()
		== diagnostics::code::invalid_argument);
	CHECK(digit_r.report().first_error_message()
		== format::iri::detail::port_non_digit);
	CHECK(printed(digit_r.report()).find("8a") != std::string::npos);

	uri_parts high;
	high.port = std::string_view("65536");
	auto high_r = uri_port(high);
	REQUIRE_FALSE(high_r.has_value());
	CHECK(high_r.report().first_error_code()
		== diagnostics::code::invalid_argument);
	CHECK(high_r.report().first_error_message()
		== format::iri::detail::port_too_big);
	CHECK(printed(high_r.report()).find("65536") != std::string::npos);

	uri_parts huge;
	huge.port = std::string_view("99999999999999999999");
	auto huge_r = uri_port(huge);
	REQUIRE_FALSE(huge_r.has_value());
	CHECK(huge_r.report().first_error_code()
		== diagnostics::code::invalid_argument);
	CHECK(printed(huge_r.report()).find("99999999999999999999")
		!= std::string::npos);
}

TEST_CASE("uri_port through parse_uri") {
	auto r = parse_uri("http://h:0080");
	REQUIRE(r.has_value());
	auto p = uri_port(*r);
	REQUIRE(p.has_value());
	CHECK(**p == 80);
}

TEST_CASE("a text that is not a URI is an error") {
	auto r = parse_uri("//h/p");
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_code()
		== diagnostics::code::invalid_argument);
	CHECK(r.report().first_error_message() == format::iri::detail::not_iri);
	CHECK(printed(r.report()).find("//h/p") != std::string::npos);
}

TEST_CASE("a URI with a non-ASCII byte is an error") {
	const std::string uri = "http://h/" + utf8(0xE9);
	auto r = parse_uri(uri);
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_code()
		== diagnostics::code::invalid_argument);
	CHECK(r.report().first_error_message() == format::iri::detail::not_iri);
	CHECK(printed(r.report()).find(uri) != std::string::npos);
}

}

TEST_SUITE("iri: remove_dot_segments") {

using format::iri::remove_dot_segments;

TEST_CASE("RFC 3986 section 5.2.4 examples") {
	CHECK(remove_dot_segments("/a/b/c/./../../g") == "/a/g");
	CHECK(remove_dot_segments("mid/content=5/../6") == "mid/6");
	CHECK(remove_dot_segments("..") == "");
	CHECK(remove_dot_segments(".") == "");
	CHECK(remove_dot_segments("/..") == "/");
	CHECK(remove_dot_segments("") == "");
}

TEST_CASE("remove_dot_segments is linear on a long path") {
	std::string path = "/";
	path.reserve(600000);
	for (size_t i = 0; i != 100000; ++i)
		path.append("a/");
	path.append("b/c/./../../g");
	const std::string got = remove_dot_segments(path);
	CHECK(got.size() == 200002);
	CHECK(got.compare(0, 3, "/a/") == 0);
	CHECK(got.compare(got.size() - 5, 5, "a/a/g") == 0);
}

}

TEST_SUITE("iri: resolve") {

using format::iri::is_iri;
using format::iri::remove_dot_segments;
using format::iri::resolve;

TEST_CASE("RFC 3986 section 5.4.1 normal examples") {
	const std::string base = "http://a/b/c/d;p?q";
	for (const auto& [ref, want] : std::vector<std::pair<const char*,
		const char*>>{
		{ "g:h", "g:h" },
		{ "g", "http://a/b/c/g" },
		{ "./g", "http://a/b/c/g" },
		{ "g/", "http://a/b/c/g/" },
		{ "/g", "http://a/g" },
		{ "//g", "http://g" },
		{ "?y", "http://a/b/c/d;p?y" },
		{ "g?y", "http://a/b/c/g?y" },
		{ "#s", "http://a/b/c/d;p?q#s" },
		{ "g#s", "http://a/b/c/g#s" },
		{ "g?y#s", "http://a/b/c/g?y#s" },
		{ ";x", "http://a/b/c/;x" },
		{ "g;x", "http://a/b/c/g;x" },
		{ "g;x?y#s", "http://a/b/c/g;x?y#s" },
		{ "", "http://a/b/c/d;p?q" },
		{ ".", "http://a/b/c/" },
		{ "./", "http://a/b/c/" },
		{ "..", "http://a/b/" },
		{ "../", "http://a/b/" },
		{ "../g", "http://a/b/g" },
		{ "../..", "http://a/" },
		{ "../../", "http://a/" },
		{ "../../g", "http://a/g" },
	}) {
		CAPTURE(ref);
		auto r = resolve(base, ref);
		REQUIRE(r.has_value());
		CHECK(*r == want);
		CHECK(is_iri(*r));
	}
}

TEST_CASE("RFC 3986 section 5.4.2 abnormal examples") {
	const std::string base = "http://a/b/c/d;p?q";
	for (const auto& [ref, want] : std::vector<std::pair<const char*,
		const char*>>{
		{ "../../../g", "http://a/g" },
		{ "../../../../g", "http://a/g" },
		{ "/./g", "http://a/g" },
		{ "/../g", "http://a/g" },
		{ "g.", "http://a/b/c/g." },
		{ ".g", "http://a/b/c/.g" },
		{ "g..", "http://a/b/c/g.." },
		{ "..g", "http://a/b/c/..g" },
		{ "./../g", "http://a/b/g" },
		{ "./g/.", "http://a/b/c/g/" },
		{ "g/./h", "http://a/b/c/g/h" },
		{ "g/../h", "http://a/b/c/h" },
		{ "g;x=1/./y", "http://a/b/c/g;x=1/y" },
		{ "g;x=1/../y", "http://a/b/c/y" },
		{ "g?y/./x", "http://a/b/c/g?y/./x" },
		{ "g?y/../x", "http://a/b/c/g?y/../x" },
		{ "g#s/./x", "http://a/b/c/g#s/./x" },
		{ "g#s/../x", "http://a/b/c/g#s/../x" },
		{ "http:g", "http:g" },
	}) {
		CAPTURE(ref);
		auto r = resolve(base, ref);
		REQUIRE(r.has_value());
		CHECK(*r == want);
		CHECK(is_iri(*r));
	}
}

TEST_CASE("a reference with its own scheme keeps its parts") {
	for (const std::string base : { "http://a/b/c/d;p?q",
		"http://x/y#frag" }) {
		auto r = resolve(base, "urn:A");
		REQUIRE(r.has_value());
		CHECK(*r == "urn:A");
		CHECK(is_iri(*r));
	}
}

TEST_CASE("non-ASCII path and a base fragment") {
	const std::string seg = utf8(0xE9);
	const std::string base = "http://h/" + seg + "#frag";
	const std::string ref = "../" + seg + "/x";
	auto r = resolve(base, ref);
	REQUIRE(r.has_value());
	CHECK(*r == "http://h/" + seg + "/x");
	CHECK(is_iri(*r));
}

TEST_CASE("invalid base and reference are errors") {
	auto rel = resolve("//h/p", "g");
	REQUIRE_FALSE(rel.has_value());
	CHECK(rel.report().first_error_code()
		== diagnostics::code::invalid_argument);
	CHECK(rel.report().first_error_message()
		== format::iri::detail::not_iri);
	CHECK(printed(rel.report()).find("//h/p") != std::string::npos);

	const std::string bad_ref = "\x01";
	auto bad = resolve("http://a/b", bad_ref);
	REQUIRE_FALSE(bad.has_value());
	CHECK(bad.report().first_error_code()
		== diagnostics::code::invalid_argument);
	CHECK(bad.report().first_error_message()
		== format::iri::detail::not_iri);
	CHECK(printed(bad.report()).find(bad_ref) != std::string::npos);
}

TEST_CASE("a literal bidi format character in the base or the reference") {
	const std::string base = "http://h/a" + utf8(0x200F) + "/b";
	auto in_base = resolve(base, "g");
	REQUIRE_FALSE(in_base.has_value());
	CHECK(in_base.report().first_error_message()
		== format::iri::detail::not_iri);
	CHECK(printed(in_base.report()).find("value=" + base)
		!= std::string::npos);

	const std::string ref = "g" + utf8(0x202E) + "h";
	auto in_ref = resolve("http://a/b", ref);
	REQUIRE_FALSE(in_ref.has_value());
	CHECK(in_ref.report().first_error_message()
		== format::iri::detail::not_iri);
	CHECK(printed(in_ref.report()).find("value=" + ref)
		!= std::string::npos);

	auto pct = resolve("http://a/b", "%E2%80%AE");
	REQUIRE(pct.has_value());
	CHECK(*pct == "http://a/%E2%80%AE");
	auto next = resolve("http://a/b", utf8(0x202F));
	REQUIRE(next.has_value());
	CHECK(*next == "http://a/" + utf8(0x202F));
}

TEST_CASE("uri_parts_from_tree reads a relative reference") {
	using format::iri::detail::parse_iri_reference;
	using format::iri::detail::uri_parts_from_tree;
	using format::iri::uri_parts;
	const std::string ref = "../g?y#s";
	REQUIRE(parse_iri_reference(ref, [&](tref root) {
		const uri_parts p = uri_parts_from_tree(root, ref);
		CHECK(p.scheme.empty());
		CHECK(p.path == "../g");
		REQUIRE(p.query.has_value());
		CHECK(*p.query == "y");
		REQUIRE(p.fragment.has_value());
		CHECK(*p.fragment == "s");
		return true;
	}));
}

}

TEST_SUITE("iri: leiri_to_iri and is_iri_reference") {
	TEST_CASE("leiri_to_iri escapes what an IRI does not allow") {
		using format::iri::leiri_to_iri;
		CHECK(leiri_to_iri("http://e/a b") == "http://e/a%20b");
		CHECK(leiri_to_iri("<>\"{}|\\^`") == "%3C%3E%22%7B%7D%7C%5C%5E%60");
		CHECK(leiri_to_iri(std::string("a\x01\x7F", 3)) == "a%01%7F");
		CHECK(leiri_to_iri("http://e/\u00E9") == "http://e/\u00E9");
		CHECK(leiri_to_iri("\u0085") == "%C2%85");
		CHECK(leiri_to_iri("\uE000") == "%EE%80%80");
		CHECK(leiri_to_iri("\U000F0000") == "%F3%B0%80%80");
		CHECK(leiri_to_iri("\uFFF0") == "%EF%BF%B0");
		CHECK(leiri_to_iri("\U0001FFFE") == "%F0%9F%BF%BE");
		CHECK(leiri_to_iri("a%20b?q=1#f") == "a%20b?q=1#f");
		CHECK(leiri_to_iri("") == "");
	}

	TEST_CASE("is_iri_reference takes a relative reference") {
		using format::iri::is_iri_reference;
		for (const std::string s : { "", "x/", "../a?b#c", "//h/p",
				"http://e/a" }) {
			CAPTURE(s);
			CHECK(is_iri_reference(s));
		}
		for (const std::string s : { "a b", "http://e/%zz", "<x>" }) {
			CAPTURE(s);
			CHECK_FALSE(is_iri_reference(s));
		}
	}
}

TEST_SUITE("iri: parse_base and resolve on components") {
	TEST_CASE("resolve on components gives the result of resolve on text") {
		using format::iri::parse_base;
		using format::iri::resolve;
		const std::string base = "http://a/b/c/d;p?q";
		const auto b = parse_base(base);
		REQUIRE(b.has_value());
		CHECK(b.value().scheme == "http");
		CHECK(b.value().authority == std::optional<std::string>("a"));
		CHECK(b.value().path == "/b/c/d;p");
		CHECK(b.value().query == std::optional<std::string>("q"));
		for (const char* ref : { "g:h", "g", "./g", "/g", "//g", "?y", "#s",
				"", ".", "../..", "../../../g", "g;x?y#s" }) {
			CAPTURE(ref);
			const auto t = resolve(base, ref);
			const auto c = resolve(b.value(), ref);
			REQUIRE(t.has_value());
			REQUIRE(c.has_value());
			CHECK(c.value().text == t.value());
		}
	}

	TEST_CASE("a chain of resolutions reads the components of the result") {
		using format::iri::parse_base;
		using format::iri::resolve;
		auto b = parse_base("http://e/");
		REQUIRE(b.has_value());
		format::iri::base_components c = b.value();
		std::string text;
		for (const char* ref : { "a/", "b/", "../c", "?q", "#f" }) {
			auto r = resolve(c, ref);
			REQUIRE(r.has_value());
			text = r.value().text;
			c = r.value().components;
		}
		CHECK(text == "http://e/a/c?q#f");
		CHECK_FALSE(parse_base("x/").has_value());
		CHECK_FALSE(resolve(c, "%zz").has_value());
	}
}

namespace {

using format::iri::base_chain;

// Each base_chain case runs with the cache off and on, to show equal results.
base_chain new_chain(bool cached) {
	base_chain c;
	if (!cached) c.disable_cache();
	return c;
}

// The reference, its result of resolve(base, ref) on text, and the result of
// the chain, twice, so a cached chain answers once from the cache.
void check_chain_resolves(const base_chain& c, const std::string& base,
	const char* ref)
{
	CAPTURE(ref);
	const auto want = format::iri::resolve(base, ref);
	REQUIRE(want.has_value());
	for (int i = 0; i < 2; ++i) {
		auto r = c.resolve(ref);
		REQUIRE(r.has_value());
		CHECK(r.value() == want.value());
	}
}

void check_not_iri(const diagnostics::result<std::string>& r,
	const std::string& value)
{
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == diagnostics::code::invalid_argument);
	CHECK(r.report().first_error_message() == format::iri::detail::not_iri);
	CHECK(printed(r.report()).find(value) != std::string::npos);
}

} // namespace

TEST_SUITE("iri: base_chain") {
	TEST_CASE("a chain of an absolute base and two relative bases") {
		for (bool cached : { false, true }) {
			CAPTURE(cached);
			auto c = new_chain(cached);
			CHECK(c.empty());
			CHECK(c.text().empty());
			REQUIRE(c.set("http://e/x/y?q#f").has_value());
			CHECK_FALSE(c.empty());
			CHECK(c.text() == "http://e/x/y?q#f");
			CHECK(c.resolve("z").value() == "http://e/x/z");
			REQUIRE(c.set("a/b/").has_value());
			CHECK(c.text() == "http://e/x/a/b/");
			CHECK(c.resolve("z").value() == "http://e/x/a/b/z");
			REQUIRE(c.set("../c?r").has_value());
			CHECK(c.text() == "http://e/x/a/c?r");
			CHECK(c.resolve("z").value() == "http://e/x/a/z");
			CHECK(c.resolve("").value() == "http://e/x/a/c?r");
			CHECK(c.resolve("#s").value() == "http://e/x/a/c?r#s");
		}
	}

	TEST_CASE("the examples of RFC 3986 section 5.4.1 and 5.4.2") {
		const std::string base = "http://a/b/c/d;p?q";
		for (bool cached : { false, true }) {
			CAPTURE(cached);
			auto c = new_chain(cached);
			REQUIRE(c.set(base).has_value());
			for (const char* ref : { "g:h", "g", "./g", "g/", "/g", "//g",
					"?y", "g?y", "#s", "g#s", "g?y#s", ";x", "g;x",
					"g;x?y#s", "", ".", "./", "..", "../", "../g", "../..",
					"../../", "../../g" })
				check_chain_resolves(c, base, ref);
			for (const char* ref : { "../../../g", "../../../../g", "/./g",
					"/../g", "g.", ".g", "g..", "..g", "./../g", "./g/.",
					"g/./h", "g/../h", "g;x=1/./y", "g;x=1/../y", "g?y/./x",
					"g?y/../x", "g#s/./x", "g#s/../x", "http:g" })
				check_chain_resolves(c, base, ref);
		}
	}

	TEST_CASE("the first base loses its dot segments as a later base does") {
		for (bool cached : { false, true }) {
			CAPTURE(cached);
			auto first = new_chain(cached);
			REQUIRE(first.set("http://a/b/../c").has_value());
			CHECK(first.text() == "http://a/c");
			CHECK(first.resolve("").value() == "http://a/c");
			CHECK(first.resolve("?y").value() == "http://a/c?y");
			auto second = new_chain(cached);
			REQUIRE(second.set("http://x/y").has_value());
			REQUIRE(second.set("http://a/b/../c").has_value());
			CHECK(second.text() == first.text());
			CHECK(second.resolve("").value() == "http://a/c");
		}
	}

	TEST_CASE("a relative first base fails and the chain stays empty") {
		for (bool cached : { false, true }) {
			CAPTURE(cached);
			auto c = new_chain(cached);
			for (const char* rel : { "//h/p", "/p", "p", "" }) {
				CAPTURE(rel);
				auto r = c.set(rel);
				REQUIRE_FALSE(r.has_value());
				CHECK(r.report().first_error_code()
					== diagnostics::code::invalid_argument);
				CHECK(r.report().first_error_message()
					== format::iri::detail::not_iri);
				CHECK(c.empty());
				CHECK(c.text().empty());
			}
		}
	}

	TEST_CASE("a reference with no base") {
		for (bool cached : { false, true }) {
			CAPTURE(cached);
			auto c = new_chain(cached);
			for (const char* ref : { "http://a/b", "g", "../g", "#s", "" }) {
				CAPTURE(ref);
				for (int i = 0; i < 2; ++i) {
					auto r = c.resolve(ref);
					REQUIRE(r.has_value());
					CHECK(r.value() == ref);
				}
			}
		}
	}

	TEST_CASE("a bad reference with a base and with no base") {
		const std::string bad = "\x01";
		for (bool cached : { false, true }) {
			CAPTURE(cached);
			auto c = new_chain(cached);
			for (int i = 0; i < 2; ++i) check_not_iri(c.resolve(bad), bad);
			for (int i = 0; i < 2; ++i) check_not_iri(c.resolve("%zz"), "%zz");
			REQUIRE(c.set("http://a/b").has_value());
			for (int i = 0; i < 2; ++i) check_not_iri(c.resolve(bad), bad);
			for (int i = 0; i < 2; ++i) check_not_iri(c.resolve("%zz"), "%zz");
			CHECK(c.cache_size() == 0);
		}
	}

	TEST_CASE("a bad second base keeps the first base") {
		for (bool cached : { false, true }) {
			CAPTURE(cached);
			auto c = new_chain(cached);
			REQUIRE(c.set("http://a/b/c").has_value());
			CHECK(c.resolve("g").value() == "http://a/b/g");
			auto r = c.set("%zz");
			REQUIRE_FALSE(r.has_value());
			CHECK(r.report().first_error_message()
				== format::iri::detail::not_iri);
			CHECK(printed(r.report()).find("%zz") != std::string::npos);
			CHECK(c.text() == "http://a/b/c");
			CHECK(c.resolve("g").value() == "http://a/b/g");
		}
	}

	TEST_CASE("the cache is on by default and a set starts a new cache") {
		base_chain c;
		CHECK(c.cache_enabled());
		REQUIRE(c.set("http://a/b/c").has_value());
		CHECK(c.resolve("g").value() == "http://a/b/g");
		CHECK(c.resolve("g").value() == "http://a/b/g");
		CHECK(c.cache_size() == 1);
		c.disable_cache();
		CHECK_FALSE(c.cache_enabled());
		CHECK(c.resolve("g").value() == "http://a/b/g");
		CHECK(c.cache_size() == 0);
		c.enable_cache();
		CHECK(c.cache_enabled());
		CHECK(c.cache_size() == 0);
		CHECK(c.resolve("g").value() == "http://a/b/g");
		CHECK(c.cache_size() == 1);
		REQUIRE(c.set("d/").has_value());
		CHECK(c.cache_size() == 0);
		CHECK(c.resolve("g").value() == "http://a/b/d/g");
		CHECK(c.cache_size() == 1);
		REQUIRE_FALSE(c.set("%zz").has_value());
		CHECK(c.cache_size() == 1);
		c.disable_cache();
		CHECK_FALSE(c.cache_enabled());
		CHECK(c.cache_size() == 0);
		CHECK(c.resolve("g").value() == "http://a/b/d/g");
	}

	TEST_CASE("a copy keeps the base and the bound, but no cache entry") {
		base_chain c;
		c.enable_cache({ .entries = 2, .reference_length = 8 });
		REQUIRE(c.set("http://a/b/c").has_value());
		CHECK(c.resolve("g").value() == "http://a/b/g");
		REQUIRE(c.cache_size() == 1);
		base_chain copy(c);
		CHECK(copy.text() == c.text());
		CHECK(copy.cache_enabled());
		CHECK(copy.cache_size() == 0);
		CHECK(copy.resolve("g").value() == "http://a/b/g");
		CHECK(copy.cache_size() == 1);
		base_chain assigned;
		assigned = c;
		CHECK(assigned.text() == c.text());
		CHECK(assigned.cache_size() == 0);
		CHECK(c.cache_size() == 1);
		base_chain moved(std::move(c));
		CHECK(moved.text() == "http://a/b/c");
		CHECK(moved.cache_size() == 1);
	}

	TEST_CASE("the bound of the count of entries") {
		base_chain c;
		c.enable_cache({ .entries = 2, .reference_length = 256 });
		REQUIRE(c.set("http://a/b/c").has_value());
		for (const char* ref : { "g1", "g2", "g3", "g4" }) {
			CAPTURE(ref);
			CHECK(c.resolve(ref).value()
				== std::string("http://a/b/") + ref);
		}
		CHECK(c.cache_size() == 2);
		for (const char* ref : { "g1", "g2", "g3", "g4" }) {
			CAPTURE(ref);
			CHECK(c.resolve(ref).value()
				== std::string("http://a/b/") + ref);
		}
		CHECK(c.cache_size() == 2);
	}

	TEST_CASE("the bound of the length of a reference") {
		base_chain c;
		c.enable_cache({ .entries = 16, .reference_length = 3 });
		REQUIRE(c.set("http://a/b/c").has_value());
		CHECK(c.resolve("abcd").value() == "http://a/b/abcd");
		CHECK(c.cache_size() == 0);
		CHECK(c.resolve("abc").value() == "http://a/b/abc");
		CHECK(c.cache_size() == 1);
		CHECK(c.resolve("abcd").value() == "http://a/b/abcd");
		CHECK(c.cache_size() == 1);
	}
}

namespace {

std::string optional_part(const std::optional<std::string_view>& v) {
	return v ? "[" + std::string(*v) + "]" : "-";
}

std::string printed(const format::iri::uri_parts& p) {
	using format::iri::host_kind;
	std::string k = "-";
	if (p.kind) k = *p.kind == host_kind::ip_literal ? "ip_literal"
		: *p.kind == host_kind::ipv4 ? "ipv4" : "reg_name";
	return "scheme[" + std::string(p.scheme) + "] authority"
		+ optional_part(p.authority) + " userinfo"
		+ optional_part(p.userinfo) + " host" + optional_part(p.host)
		+ " kind[" + k + "] port" + optional_part(p.port) + " path["
		+ std::string(p.path) + "] query" + optional_part(p.query)
		+ " fragment" + optional_part(p.fragment);
}

std::string printed(
	const std::vector<format::iri::detail::bidi_component>& cs)
{
	std::string o;
	for (const auto& c : cs)
		o += std::string(c.name) + "[" + to_std_string(c.text) + "] ";
	return o;
}

struct walk_case {
	const char* text;
	const char* parts;
	const char* bidi; // nullptr when the text is no IRI
};

// The examples of RFC 3986 sections 1.1.2, 3 and 5.4, authority forms and
// IRIs of RFC 3987, with their components and bidi components.
const walk_case walk_cases[] = {
	{ "ftp://ftp.is.co.za/rfc/rfc1808.txt",
		"scheme[ftp] authority[ftp.is.co.za] userinfo- host[ftp.is.co.za] kind[reg_name] port- path[/rfc/rfc1808.txt] query- fragment-",
		"ireg_name[ftp] ireg_name[is] ireg_name[co] ireg_name[za] isegment[rfc] isegment[rfc1808.txt] " },
	{ "http://www.ietf.org/rfc/rfc2396.txt",
		"scheme[http] authority[www.ietf.org] userinfo- host[www.ietf.org] kind[reg_name] port- path[/rfc/rfc2396.txt] query- fragment-",
		"ireg_name[www] ireg_name[ietf] ireg_name[org] isegment[rfc] isegment[rfc2396.txt] " },
	{ "ldap://[2001:db8::7]/c=GB?objectClass?one",
		"scheme[ldap] authority[[2001:db8::7]] userinfo- host[[2001:db8::7]] kind[ip_literal] port- path[/c=GB] query[objectClass?one] fragment-",
		"isegment[c=GB] iquery[objectClass?one] " },
	{ "mailto:John.Doe@example.com",
		"scheme[mailto] authority- userinfo- host- kind[-] port- path[John.Doe@example.com] query- fragment-",
		"isegment_nz[John.Doe@example.com] " },
	{ "news:comp.infosystems.www.servers.unix",
		"scheme[news] authority- userinfo- host- kind[-] port- path[comp.infosystems.www.servers.unix] query- fragment-",
		"isegment_nz[comp.infosystems.www.servers.unix] " },
	{ "tel:+1-816-555-1212",
		"scheme[tel] authority- userinfo- host- kind[-] port- path[+1-816-555-1212] query- fragment-",
		"isegment_nz[+1-816-555-1212] " },
	{ "telnet://192.0.2.16:80/",
		"scheme[telnet] authority[192.0.2.16:80] userinfo- host[192.0.2.16] kind[ipv4] port[80] path[/] query- fragment-",
		"isegment[] " },
	{ "urn:oasis:names:specification:docbook:dtd:xml:4.1.2",
		"scheme[urn] authority- userinfo- host- kind[-] port- path[oasis:names:specification:docbook:dtd:xml:4.1.2] query- fragment-",
		"isegment_nz[oasis:names:specification:docbook:dtd:xml:4.1.2] " },
	{ "foo://example.com:8042/over/there?name=ferret#nose",
		"scheme[foo] authority[example.com:8042] userinfo- host[example.com] kind[reg_name] port[8042] path[/over/there] query[name=ferret] fragment[nose]",
		"ireg_name[example] ireg_name[com] isegment[over] isegment[there] iquery[name=ferret] ifragment[nose] " },
	{ "urn:example:animal:ferret:nose",
		"scheme[urn] authority- userinfo- host- kind[-] port- path[example:animal:ferret:nose] query- fragment-",
		"isegment_nz[example:animal:ferret:nose] " },
	{ "http://a/b/c/d;p?q",
		"scheme[http] authority[a] userinfo- host[a] kind[reg_name] port- path[/b/c/d;p] query[q] fragment-",
		"ireg_name[a] isegment[b] isegment[c] isegment[d;p] iquery[q] " },
	{ "g:h",
		"scheme[g] authority- userinfo- host- kind[-] port- path[h] query- fragment-",
		"isegment_nz[h] " },
	{ "g",
		"scheme[] authority- userinfo- host- kind[-] port- path[g] query- fragment-",
		nullptr },
	{ "./g",
		"scheme[] authority- userinfo- host- kind[-] port- path[./g] query- fragment-",
		nullptr },
	{ "g/",
		"scheme[] authority- userinfo- host- kind[-] port- path[g/] query- fragment-",
		nullptr },
	{ "/g",
		"scheme[] authority- userinfo- host- kind[-] port- path[/g] query- fragment-",
		nullptr },
	{ "//g",
		"scheme[] authority[g] userinfo- host[g] kind[reg_name] port- path[] query- fragment-",
		nullptr },
	{ "?y",
		"scheme[] authority- userinfo- host- kind[-] port- path[] query[y] fragment-",
		nullptr },
	{ "g?y",
		"scheme[] authority- userinfo- host- kind[-] port- path[g] query[y] fragment-",
		nullptr },
	{ "#s",
		"scheme[] authority- userinfo- host- kind[-] port- path[] query- fragment[s]",
		nullptr },
	{ "g#s",
		"scheme[] authority- userinfo- host- kind[-] port- path[g] query- fragment[s]",
		nullptr },
	{ "g?y#s",
		"scheme[] authority- userinfo- host- kind[-] port- path[g] query[y] fragment[s]",
		nullptr },
	{ ";x",
		"scheme[] authority- userinfo- host- kind[-] port- path[;x] query- fragment-",
		nullptr },
	{ "g;x",
		"scheme[] authority- userinfo- host- kind[-] port- path[g;x] query- fragment-",
		nullptr },
	{ "g;x?y#s",
		"scheme[] authority- userinfo- host- kind[-] port- path[g;x] query[y] fragment[s]",
		nullptr },
	{ "",
		"scheme[] authority- userinfo- host- kind[-] port- path[] query- fragment-",
		nullptr },
	{ ".",
		"scheme[] authority- userinfo- host- kind[-] port- path[.] query- fragment-",
		nullptr },
	{ "./",
		"scheme[] authority- userinfo- host- kind[-] port- path[./] query- fragment-",
		nullptr },
	{ "..",
		"scheme[] authority- userinfo- host- kind[-] port- path[..] query- fragment-",
		nullptr },
	{ "../",
		"scheme[] authority- userinfo- host- kind[-] port- path[../] query- fragment-",
		nullptr },
	{ "../g",
		"scheme[] authority- userinfo- host- kind[-] port- path[../g] query- fragment-",
		nullptr },
	{ "../..",
		"scheme[] authority- userinfo- host- kind[-] port- path[../..] query- fragment-",
		nullptr },
	{ "../../",
		"scheme[] authority- userinfo- host- kind[-] port- path[../../] query- fragment-",
		nullptr },
	{ "../../g",
		"scheme[] authority- userinfo- host- kind[-] port- path[../../g] query- fragment-",
		nullptr },
	{ "../../../g",
		"scheme[] authority- userinfo- host- kind[-] port- path[../../../g] query- fragment-",
		nullptr },
	{ "../../../../g",
		"scheme[] authority- userinfo- host- kind[-] port- path[../../../../g] query- fragment-",
		nullptr },
	{ "/./g",
		"scheme[] authority- userinfo- host- kind[-] port- path[/./g] query- fragment-",
		nullptr },
	{ "/../g",
		"scheme[] authority- userinfo- host- kind[-] port- path[/../g] query- fragment-",
		nullptr },
	{ "g.",
		"scheme[] authority- userinfo- host- kind[-] port- path[g.] query- fragment-",
		nullptr },
	{ ".g",
		"scheme[] authority- userinfo- host- kind[-] port- path[.g] query- fragment-",
		nullptr },
	{ "g..",
		"scheme[] authority- userinfo- host- kind[-] port- path[g..] query- fragment-",
		nullptr },
	{ "..g",
		"scheme[] authority- userinfo- host- kind[-] port- path[..g] query- fragment-",
		nullptr },
	{ "./../g",
		"scheme[] authority- userinfo- host- kind[-] port- path[./../g] query- fragment-",
		nullptr },
	{ "./g/.",
		"scheme[] authority- userinfo- host- kind[-] port- path[./g/.] query- fragment-",
		nullptr },
	{ "g/./h",
		"scheme[] authority- userinfo- host- kind[-] port- path[g/./h] query- fragment-",
		nullptr },
	{ "g/../h",
		"scheme[] authority- userinfo- host- kind[-] port- path[g/../h] query- fragment-",
		nullptr },
	{ "g;x=1/./y",
		"scheme[] authority- userinfo- host- kind[-] port- path[g;x=1/./y] query- fragment-",
		nullptr },
	{ "g;x=1/../y",
		"scheme[] authority- userinfo- host- kind[-] port- path[g;x=1/../y] query- fragment-",
		nullptr },
	{ "g?y/./x",
		"scheme[] authority- userinfo- host- kind[-] port- path[g] query[y/./x] fragment-",
		nullptr },
	{ "g?y/../x",
		"scheme[] authority- userinfo- host- kind[-] port- path[g] query[y/../x] fragment-",
		nullptr },
	{ "g#s/./x",
		"scheme[] authority- userinfo- host- kind[-] port- path[g] query- fragment[s/./x]",
		nullptr },
	{ "g#s/../x",
		"scheme[] authority- userinfo- host- kind[-] port- path[g] query- fragment[s/../x]",
		nullptr },
	{ "http:g",
		"scheme[http] authority- userinfo- host- kind[-] port- path[g] query- fragment-",
		"isegment_nz[g] " },
	{ "https://user:pw@example.com:8443/a/b?x=1#top",
		"scheme[https] authority[user:pw@example.com:8443] userinfo[user:pw] host[example.com] kind[reg_name] port[8443] path[/a/b] query[x=1] fragment[top]",
		"iuserinfo[user:pw] ireg_name[example] ireg_name[com] isegment[a] isegment[b] iquery[x=1] ifragment[top] " },
	{ "http://[v7.fe80::1]/",
		"scheme[http] authority[[v7.fe80::1]] userinfo- host[[v7.fe80::1]] kind[ip_literal] port- path[/] query- fragment-",
		"isegment[] " },
	{ "http://[::ffff:192.0.2.1]:/",
		"scheme[http] authority[[::ffff:192.0.2.1]:] userinfo- host[[::ffff:192.0.2.1]] kind[ip_literal] port[] path[/] query- fragment-",
		"isegment[] " },
	{ "file:///etc/hosts",
		"scheme[file] authority[] userinfo- host[] kind[reg_name] port- path[/etc/hosts] query- fragment-",
		"ireg_name[] isegment[etc] isegment[hosts] " },
	{ "http://example.com",
		"scheme[http] authority[example.com] userinfo- host[example.com] kind[reg_name] port- path[] query- fragment-",
		"ireg_name[example] ireg_name[com] " },
	{ "//h:/p",
		"scheme[] authority[h:] userinfo- host[h] kind[reg_name] port[] path[/p] query- fragment-",
		nullptr },
	{ "http://192.0.2.1.5/",
		"scheme[http] authority[192.0.2.1.5] userinfo- host[192.0.2.1.5] kind[reg_name] port- path[/] query- fragment-",
		"ireg_name[192] ireg_name[0] ireg_name[2] ireg_name[1] ireg_name[5] isegment[] " },
	{ "http://256.1.1.1/",
		"scheme[http] authority[256.1.1.1] userinfo- host[256.1.1.1] kind[reg_name] port- path[/] query- fragment-",
		"ireg_name[256] ireg_name[1] ireg_name[1] ireg_name[1] isegment[] " },
	{ "x://@h",
		"scheme[x] authority[@h] userinfo[] host[h] kind[reg_name] port- path[] query- fragment-",
		"iuserinfo[] ireg_name[h] " },
	{ "http://r\u00E9sum\u00E9.example.org",
		"scheme[http] authority[r\u00E9sum\u00E9.example.org] userinfo- host[r\u00E9sum\u00E9.example.org] kind[reg_name] port- path[] query- fragment-",
		"ireg_name[r\u00E9sum\u00E9] ireg_name[example] ireg_name[org] " },
	{ "http://www.example.org/red%09ros\u00E9#red",
		"scheme[http] authority[www.example.org] userinfo- host[www.example.org] kind[reg_name] port- path[/red%09ros\u00E9] query- fragment[red]",
		"ireg_name[www] ireg_name[example] ireg_name[org] isegment[red%09ros\u00E9] ifragment[red] " },
	{ "http://\u7D0D\u8C46.example.org/%E2%80%AE",
		"scheme[http] authority[\u7D0D\u8C46.example.org] userinfo- host[\u7D0D\u8C46.example.org] kind[reg_name] port- path[/%E2%80%AE] query- fragment-",
		"ireg_name[\u7D0D\u8C46] ireg_name[example] ireg_name[org] isegment[%E2%80%AE] " },
	{ "http://example.com/\U00010000/?\uE000#\u00A0",
		"scheme[http] authority[example.com] userinfo- host[example.com] kind[reg_name] port- path[/\U00010000/] query[\uE000] fragment[\u00A0]",
		"ireg_name[example] ireg_name[com] isegment[\U00010000] isegment[] iquery[\uE000] ifragment[\u00A0] " },
	{ "http://ab.\u05D0\u05D1\u05D2.ij/kl/\u05D3\u05D4/op.html",
		"scheme[http] authority[ab.\u05D0\u05D1\u05D2.ij] userinfo- host[ab.\u05D0\u05D1\u05D2.ij] kind[reg_name] port- path[/kl/\u05D3\u05D4/op.html] query- fragment-",
		"ireg_name[ab] ireg_name[\u05D0\u05D1\u05D2] ireg_name[ij] isegment[kl] isegment[\u05D3\u05D4] isegment[op.html] " },
	{ "http://\u05D0\u05D1\u05D2:\u05D3@\u05D4.example/\u05D5?\u05D6#\u05D7",
		"scheme[http] authority[\u05D0\u05D1\u05D2:\u05D3@\u05D4.example] userinfo[\u05D0\u05D1\u05D2:\u05D3] host[\u05D4.example] kind[reg_name] port- path[/\u05D5] query[\u05D6] fragment[\u05D7]",
		"iuserinfo[\u05D0\u05D1\u05D2:\u05D3] ireg_name[\u05D4] ireg_name[example] isegment[\u05D5] iquery[\u05D6] ifragment[\u05D7] " },
	{ "\u00E9/a?b#c",
		"scheme[] authority- userinfo- host- kind[-] port- path[\u00E9/a] query[b] fragment[c]",
		nullptr },
};

} // namespace

TEST_SUITE("iri: the walkers read the parse tree") {
	TEST_CASE("the components of the RFC examples") {
		using format::iri::detail::bidi_components;
		using format::iri::detail::parse_iri;
		using format::iri::detail::parse_iri_reference;
		using format::iri::detail::uri_parts_from_tree;
		for (const auto& c : walk_cases) {
			const std::string text = c.text;
			CAPTURE(text);
			std::string parts;
			REQUIRE(parse_iri_reference(text, [&](tref root) {
				parts = printed(uri_parts_from_tree(root, text));
			}));
			CHECK(parts == c.parts);
			std::string iri_parts, bidi;
			const bool is_iri = parse_iri(text, [&](tref root) {
				iri_parts = printed(uri_parts_from_tree(root, text));
				bidi = printed(bidi_components(root));
			});
			CHECK(is_iri == (c.bidi != nullptr));
			if (!is_iri) continue;
			CHECK(iri_parts == c.parts);
			CHECK(bidi == c.bidi);
		}
	}
}

namespace {

using format::iri::value;

value parsed_value(const std::string& text) {
	auto r = format::iri::parse(text);
	REQUIRE(r.has_value());
	return std::move(r).value();
}

// A failed setter gives invalid_argument with the rule in the label component
// and the part in the label value, and the value keeps its text.
void check_refused(const diagnostics::result<void>& r, const value& v,
	const std::string& before, const std::string& part,
	std::string_view component)
{
	using label = parser_strings::label;
	CAPTURE(part);
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == diagnostics::code::invalid_argument);
	CHECK(r.report().error_text_attr(label::value)
		== std::optional<std::string_view>(part));
	CHECK(r.report().error_text_attr(label::component)
		== std::optional<std::string_view>(component));
	CHECK(format::iri::to_string(v) == before);
}

// A setter that takes @p good and refuses @p bad on the value of @p base.
template <typename F>
void check_setter(const std::string& base, F set, std::string_view component,
	const std::vector<std::string>& good, const std::vector<std::string>& bad)
{
	CAPTURE(base);
	for (const auto& g : good) {
		CAPTURE(g);
		value v = parsed_value(base);
		CHECK(set(v, g).has_value());
		const std::string text = format::iri::to_string(v);
		CHECK(parsed_value(text) == v);
	}
	for (const auto& b : bad) {
		value v = parsed_value(base);
		check_refused(set(v, b), v, base, b, component);
	}
}

// The parts of a value, printed as the walker tests print uri_parts.
std::string printed(const value& v) {
	format::iri::uri_parts p;
	const auto authority = v.authority();
	p.scheme = v.scheme().value_or(std::string_view{});
	if (authority) p.authority = std::string_view(*authority);
	p.userinfo = v.userinfo();
	p.host = v.host();
	p.kind = v.kind();
	p.port = v.port();
	p.path = v.path();
	p.query = v.query();
	p.fragment = v.fragment();
	return printed(p);
}

} // namespace

TEST_SUITE("iri: value") {
	TEST_CASE("parse and to_string keep absent and empty parts") {
		for (const char* text : { "http://h", "http://h?", "http://h#",
				"http://h?#", "http://@h", "http://h:", "file:///x", "x:",
				"", "?", "#", "//", "a/b", "/a" }) {
			CAPTURE(text);
			const value v = parsed_value(text);
			CHECK(format::iri::to_string(v) == text);
			std::ostringstream os;
			os << v;
			CHECK(os.str() == text);
		}
		const value v = parsed_value("http://h?#");
		CHECK(v.query() == std::optional<std::string_view>(""));
		CHECK(v.fragment() == std::optional<std::string_view>(""));
		CHECK_FALSE(v.userinfo().has_value());
		CHECK_FALSE(v.port().has_value());
		CHECK(parsed_value("http://h:").port()
			== std::optional<std::string_view>(""));
		CHECK(parsed_value("file:///x").host()
			== std::optional<std::string_view>(""));
		CHECK_FALSE(parsed_value("a/b").scheme().has_value());
		CHECK_FALSE(parsed_value("a/b").is_absolute());
	}

	TEST_CASE("parse and parse_uri give the same parts") {
		for (const char* text : { "ftp://ftp.is.co.za/rfc/rfc1808.txt",
				"http://www.ietf.org/rfc/rfc2396.txt",
				"ldap://[2001:db8::7]/c=GB?objectClass?one",
				"mailto:John.Doe@example.com",
				"news:comp.infosystems.www.servers.unix",
				"tel:+1-816-555-1212", "telnet://192.0.2.16:80/",
				"urn:oasis:names:specification:docbook:dtd:xml:4.1.2",
				"foo://example.com:8042/over/there?name=ferret#nose",
				"https://user:pw@example.com:8443/a/b?x=1#top",
				"http://a/b/c/d;p?q", "http:g", "http://h?#" }) {
			CAPTURE(text);
			const auto u = format::iri::parse_uri(text);
			REQUIRE(u.has_value());
			const value v = parsed_value(text);
			CHECK(printed(v) == printed(u.value()));
			CHECK(format::iri::to_string(v) == text);
			const auto a = format::iri::parse_absolute(text);
			REQUIRE(a.has_value());
			CHECK(a.value() == v);
		}
	}

	TEST_CASE("parse_absolute needs a scheme and parse needs a reference") {
		for (const char* text : { "a/b", "//h/p", "", "#f" }) {
			CAPTURE(text);
			CHECK(format::iri::parse(text).has_value());
			CHECK_FALSE(format::iri::parse_absolute(text).has_value());
		}
		for (const char* text : { "%zz", "a b", "http://[::1" }) {
			CAPTURE(text);
			const auto r = format::iri::parse(text);
			REQUIRE_FALSE(r.has_value());
			CHECK(r.report().first_error_message()
				== format::iri::detail::not_iri);
		}
	}

	TEST_CASE("a value of setters reads back with parse_uri") {
		value v;
		REQUIRE(v.set_scheme("https").has_value());
		REQUIRE(v.set_host("example.com").has_value());
		REQUIRE(v.set_userinfo("u").has_value());
		REQUIRE(v.set_port(std::uint16_t{ 8443 }).has_value());
		REQUIRE(v.set_path("/a/b").has_value());
		REQUIRE(v.set_query("x=1").has_value());
		REQUIRE(v.set_fragment("top").has_value());
		const std::string text = format::iri::to_string(v);
		CHECK(text == "https://u@example.com:8443/a/b?x=1#top");
		const auto u = format::iri::parse_uri(text);
		REQUIRE(u.has_value());
		CHECK(printed(v) == printed(u.value()));
		CHECK(v.port_number().value() == std::optional<std::uint16_t>(8443));
		CHECK(v.kind() == std::optional(format::iri::host_kind::reg_name));
	}

	TEST_CASE("set_scheme") {
		check_setter("//h/a", [](value& v, const std::string& s) {
			return v.set_scheme(s); }, "scheme", { "https", "a+b-c.d" },
			{ "", "1a", "a b", "\u00E9" });
	}

	TEST_CASE("clear_scheme") {
		value v = parsed_value("x:/a");
		CHECK(v.clear_scheme().has_value());
		CHECK(format::iri::to_string(v) == "/a");
		value w = parsed_value("x:a:b");
		check_refused(w.clear_scheme(), w, "x:a:b", "a:b", "ipath");
	}

	TEST_CASE("set_authority") {
		check_setter("x:/a", [](value& v, const std::string& a) {
			return v.set_authority(a); }, "iauthority",
			{ "u@h:80", "", "[::1]:8080" }, { "h/p", "[::1", "h:8a", "h?q", "h#f" });
		value v = parsed_value("x:a");
		check_refused(v.set_authority("h"), v, "x:a", "a", "ipath");
		value w = parsed_value("x:/a");
		REQUIRE(w.set_authority("[::1]:8080").has_value());
		CHECK(w.kind() == std::optional(format::iri::host_kind::ip_literal));
		CHECK(w.host() == std::optional<std::string_view>("[::1]"));
		CHECK(w.port() == std::optional<std::string_view>("8080"));
	}

	TEST_CASE("clear_authority") {
		value v = parsed_value("http://h/a");
		CHECK(v.clear_authority().has_value());
		CHECK(format::iri::to_string(v) == "http:/a");
		value w = parsed_value("http://h//a");
		check_refused(w.clear_authority(), w, "http://h//a", "//a",
			"ipath");
	}

	TEST_CASE("set_userinfo") {
		check_setter("http://h/", [](value& v, const std::string& u) {
			return v.set_userinfo(u); }, "iuserinfo", { "u:p", "" }, { "u@v", "a/b" });
		value v = parsed_value("x:a");
		check_refused(v.set_userinfo("u"), v, "x:a", "u", "iuserinfo");
		value w = parsed_value("http://u@h/");
		w.clear_userinfo();
		CHECK(format::iri::to_string(w) == "http://h/");
	}

	TEST_CASE("set_host") {
		check_setter("http://u@h:1/", [](value& v, const std::string& h) {
			return v.set_host(h); }, "ihost", { "example.org", "127.0.0.1",
			"[v1.x]", "r\u00E9sum\u00E9.example", "" },
			{ "h:1", "[::1", "a/b", "u@h" });
		value v = parsed_value("x:/a");
		REQUIRE(v.set_host("127.0.0.1").has_value());
		CHECK(format::iri::to_string(v) == "x://127.0.0.1/a");
		CHECK(v.kind() == std::optional(format::iri::host_kind::ipv4));
		value w = parsed_value("x:a");
		check_refused(w.set_host("h"), w, "x:a", "a", "ipath");
	}

	TEST_CASE("set_port") {
		check_setter("http://h/", [](value& v, const std::string& p) {
			return v.set_port(p); }, "port", { "80", "", "65535" }, { "8a", "-1" });
		value v = parsed_value("http://h/");
		REQUIRE(v.set_port(std::uint16_t{ 0 }).has_value());
		CHECK(format::iri::to_string(v) == "http://h:0/");
		v.clear_port();
		CHECK(format::iri::to_string(v) == "http://h/");
		value w = parsed_value("x:a");
		check_refused(w.set_port("80"), w, "x:a", "80", "port");
		value big = parsed_value("http://h:70000/");
		CHECK_FALSE(big.port_number().has_value());
	}

	TEST_CASE("set_path") {
		auto set = [](value& v, const std::string& p) {
			return v.set_path(p); };
		check_setter("http://h", set, "ipath", { "/a/b", "", "//a" }, { "a", "a b" });
		check_setter("x:", set, "ipath", { "a:b", "/a", "" }, { "//a", "/a b" });
		check_setter("", set, "ipath", { "a/b:c", "/a:b", "" }, { "a:b", "//a" });
	}

	TEST_CASE("set_query") {
		check_setter("http://h/", [](value& v, const std::string& q) {
			return v.set_query(q); }, "iquery", { "a=1&b", "", "a/?b", "\uE000" },
			{ "a#b", "%zz" });
		value v = parsed_value("http://h/?q");
		v.clear_query();
		CHECK(format::iri::to_string(v) == "http://h/");
	}

	TEST_CASE("set_fragment") {
		check_setter("http://h/", [](value& v, const std::string& f) {
			return v.set_fragment(f); }, "ifragment", { "top", "", "a?b/c" },
			{ "a#b", "\uE000" });
		value v = parsed_value("http://h/#f");
		v.clear_fragment();
		CHECK(format::iri::to_string(v) == "http://h/");
	}

	TEST_CASE("resolve gives the value of resolve on text") {
		const value base = parsed_value("http://a/b/c/d;p?q");
		for (const char* ref : { "g:h", "g", "./g", "/g", "//g", "?y", "#s",
				"g?y#s", "", ".", "../..", "../../../g", "g;x=1/../y" }) {
			CAPTURE(ref);
			const auto want = format::iri::resolve("http://a/b/c/d;p?q", ref);
			REQUIRE(want.has_value());
			const auto r = base.resolve(ref);
			REQUIRE(r.has_value());
			CHECK(format::iri::to_string(r.value()) == want.value());
			CHECK(r.value() == parsed_value(want.value()));
		}
		const value rel = parsed_value("a/b");
		CHECK_FALSE(rel.resolve("g").has_value());
	}
}

TEST_SUITE("iri: a path that starts with // and no authority") {
	TEST_CASE("resolve keeps the path apart from an authority") {
		const auto r = format::iri::resolve("foo:/.//bar", "foo:/.//bar");
		REQUIRE(r.has_value());
		CHECK(r.value() == "foo:/.//bar");
		const auto g = format::iri::resolve("foo:/.//bar", "g");
		REQUIRE(g.has_value());
		CHECK(g.value() == "foo:/.//g");
		base_chain c;
		REQUIRE(c.set("foo:/.//bar").has_value());
		CHECK(c.text() == "foo:/.//bar");
		CHECK(c.resolve("g").value() == "foo:/.//g");
	}

	TEST_CASE("the text of each result parses back to its components") {
		using format::iri::parse_base;
		std::vector<std::pair<std::string, std::string>> cases = {
			{ "foo:/.//bar", "foo:/.//bar" }, { "foo:/.//bar", "g" },
			{ "foo:/a/b", "/.//x" }, { "foo:/a/b", "..//x" } };
		for (const char* ref : { "g:h", "g", "./g", "g/", "/g", "//g",
				"?y", "g?y", "#s", "g#s", "g?y#s", ";x", "g;x", "g;x?y#s",
				"", ".", "./", "..", "../", "../g", "../..", "../../",
				"../../g", "../../../g", "/./g", "/../g", "g/./h",
				"g/../h", "http:g" })
			cases.emplace_back("http://a/b/c/d;p?q", ref);
		for (const auto& [base, ref] : cases) {
			CAPTURE(base);
			CAPTURE(ref);
			const auto b = parse_base(base);
			REQUIRE(b.has_value());
			const auto r = format::iri::resolve(b.value(), ref);
			REQUIRE(r.has_value());
			const auto again = parse_base(r.value().text);
			REQUIRE(again.has_value());
			CHECK(again.value().scheme == r.value().components.scheme);
			CHECK(again.value().authority
				== r.value().components.authority);
			CHECK(again.value().path == r.value().components.path);
			CHECK(again.value().query == r.value().components.query);
			const auto f = format::iri::parse(r.value().text);
			REQUIRE(f.has_value());
			CHECK(f.value().fragment() == (r.value().fragment
				? std::optional<std::string_view>(*r.value().fragment)
				: std::nullopt));
		}
	}

	TEST_CASE("a value refuses such a path") {
		value v = parsed_value("foo:x");
		check_refused(v.set_path("//bar"), v, "foo:x", "//bar", "ipath");
		const auto r = parsed_value("foo:/.//bar").resolve("g");
		REQUIRE(r.has_value());
		CHECK(r.value().path() == "/.//g");
		CHECK(format::iri::to_string(r.value()) == "foo:/.//g");
	}
}

namespace {

std::string normalized(const std::string& text) {
	return format::iri::to_string(format::iri::normalize(parsed_value(text)));
}

} // namespace

TEST_SUITE("iri: normalize") {
	TEST_CASE("the examples of RFC 3986 section 6.2.2") {
		CHECK(normalized("HTTP://www.Example.com/")
			== "http://www.example.com/");
		CHECK(normalized("eXAMPLE://a/./b/../b/%63/%7bfoo%7d")
			== "example://a/b/c/%7Bfoo%7D");
		CHECK(normalized("http://example.com/%7Euser")
			== "http://example.com/~user");
		CHECK(normalized("http://a/%3a%2f%3F") == "http://a/%3A%2F%3F");
	}

	TEST_CASE("the case of the scheme, the host and the triplets") {
		CHECK(normalized("HTTP://User@Example.COM:80/A?B#C")
			== "http://User@example.com:80/A?B#C");
		CHECK(normalized("http://[2001:DB8::A]/") == "http://[2001:db8::a]/");
		CHECK(normalized("http://%41%42.example/") == "http://ab.example/");
		CHECK(normalized("http://h/%e2%82%ac?%c3%a9#%2d")
			== "http://h/%E2%82%AC?%C3%A9#-");
		CHECK(normalized("http://R\u00C9SUM\u00C9.Example/")
			== "http://r\u00C9sum\u00C9.example/");
	}

	TEST_CASE("NFC of a host, a path, a query and a fragment") {
		CHECK(normalized("http://re\u0301sume\u0301.example/")
			== "http://r\u00E9sum\u00E9.example/");
		CHECK(normalized("http://h/cafe\u0301?cafe\u0301#cafe\u0301")
			== "http://h/caf\u00E9?caf\u00E9#caf\u00E9");
		CHECK(normalized("http://\u212A.example/") == "http://k.example/");
		CHECK(normalized("http://h/%41\u0301") == "http://h/\u00C1");
		CHECK(normalized("http://h/a\u1FEF") == "http://h/a%60");
	}

	TEST_CASE("NFC does not cross a percent triplet") {
		for (const char* text : { "http://h/%2A\u0301",
				"http://h/%E2%82%AC\u0301", "http://h/%2F\u0307",
				"http://h/%7B\u0300", "http://h/?%2A\u0301#%2A\u0301" }) {
			CAPTURE(text);
			const std::string upper = "HTTP" + std::string(text).substr(4);
			CHECK(normalized(upper) == text);
			CHECK(format::iri::parse(normalized(upper)).has_value());
		}
		CHECK(normalized("HTTP://h/%7b\u0300") == "http://h/%7B\u0300");
	}

	TEST_CASE("NFC does not cross a delimiter") {
		for (const char* text : { "http://h/?a=\u0338b", "http://h/a=\u0338b",
				"http://u=\u0338@h/", "http://h/#a=\u0338b" }) {
			CAPTURE(text);
			const std::string upper = "HTTP" + std::string(text).substr(4);
			CHECK(normalized(upper) == text);
		}
		CHECK(normalized("http://h/?a=e\u0301") == "http://h/?a=\u00E9");
	}

	TEST_CASE("the dot segments") {
		CHECK(normalized("http://a/b/c/./../../g") == "http://a/g");
		CHECK(normalized("http://a/b/%2E%2E/c") == "http://a/c");
		CHECK(normalized("x:a/../b") == "x:/b");
		CHECK(normalized("x:/a/..//b") == "x:/.//b");
		CHECK(normalized("../a/./b") == "../a/./b");
		CHECK(normalized("../%7ea") == "../~a");
	}

	TEST_CASE("no scheme-based normalization") {
		for (const char* text : { "http://example.com",
				"http://example.com:/", "http://example.com:80/",
				"http://h?", "http://h#" }) {
			CAPTURE(text);
			CHECK(normalized(text) == text);
		}
	}

	TEST_CASE("normalize keeps a normal value and is idempotent") {
		for (const char* text : { "HTTP://www.Example.com/",
				"eXAMPLE://a/./b/../b/%63/%7bfoo%7d", "http://h/a\u1FEF",
				"x:/a/..//b", "http://re\u0301sume\u0301.example/",
				"", "#F", "//H/%7e", "http://h/%2A\u0301",
				"http://h/%E2%82%AC\u0301", "http://h/%2F\u0307",
				"http://h/%7b\u0300", "http://h/?a=\u0338b" }) {
			CAPTURE(text);
			const std::string once = normalized(text);
			CHECK(normalized(once) == once);
		}
	}
}

TEST_SUITE("iri: relativize") {
	TEST_CASE("the references of RFC 3986 section 5.4.1 back") {
		const value base = parsed_value("http://a/b/c/d;p?q");
		const std::pair<const char*, const char*> cases[] = {
			{ "g:h", "g:h" }, { "http://a/b/c/g", "g" },
			{ "http://a/b/c/g/", "g/" }, { "http://a/g", "../../g" },
			{ "http://g", "//g" }, { "http://a/b/c/d;p?y", "?y" },
			{ "http://a/b/c/g?y", "g?y" }, { "http://a/b/c/d;p?q#s", "#s" },
			{ "http://a/b/c/g#s", "g#s" }, { "http://a/b/c/;x", ";x" },
			{ "http://a/b/c/d;p?q", "" }, { "http://a/b/c/", "./" },
			{ "http://a/b/", "../" }, { "http://a/", "../../" },
			{ "http://a/b/g", "../g" }, { "http://a/b/c/d;p", "d;p" },
			{ "http://a/b/c/g:x", "./g:x" }, { "http://a/b/c//x", ".//x" },
			{ "http://a", "//a" }, { "https://a/b/c/g", "https://a/b/c/g" } };
		for (const auto& [target, ref] : cases) {
			CAPTURE(target);
			const auto r = base.relativize(parsed_value(target));
			REQUIRE(r.has_value());
			CHECK(format::iri::to_string(r.value()) == ref);
		}
	}

	TEST_CASE("relativize then resolve gives the target") {
		std::vector<std::string> bases = { "http://a/b/c/d;p?q", "http://a",
			"http://a/", "http://a/b/c/", "x:a", "x:/a/b", "http://u@a:1/b?q#f",
			"http://a/b/./c", "http://a/b/../c/d", "http://a/./b/",
			"http://a/b/c/./../../d", "http://a/../b/c" };
		std::vector<std::string> targets = { "http://a", "http://a/",
			"http://a/b/c/d;p", "http://a/b/c/d;p?q", "http://a/b/c/d;p?q#",
			"http://a/x/y/z?k#f", "http://a/b//c", "http://a//", "http://b/c",
			"http://u@a:1/b", "http://u@a:1/b?q", "x:a", "x:b", "x:/a/c",
			"x:/a/b/", "x://h/a", "y:/a/b", "http://a/b/c/g:x", "http://a/./b",
			"http://a/b/../c" };
		for (const auto& b : bases) {
			const value base = parsed_value(b);
			for (const auto& t : targets) {
				CAPTURE(b);
				CAPTURE(t);
				const auto r = base.relativize(parsed_value(t));
				REQUIRE(r.has_value());
				const auto back = base.resolve(format::iri::to_string(r.value()));
				const auto want = base.resolve(t);
				REQUIRE(back.has_value());
				REQUIRE(want.has_value());
				CHECK(back.value() == want.value());
			}
		}
	}

	TEST_CASE("a base directory with a dot segment") {
		const value base = parsed_value("http://a/b/./c");
		const auto r = base.relativize(parsed_value("http://a/b/g"));
		REQUIRE(r.has_value());
		CHECK(format::iri::to_string(r.value()) == "g");
		const auto up = parsed_value("http://a/b/../c/d")
			.relativize(parsed_value("http://a/g"));
		REQUIRE(up.has_value());
		CHECK(format::iri::to_string(up.value()) == "../g");
	}

	TEST_CASE("relativize needs two IRIs with a scheme") {
		const value base = parsed_value("http://a/b");
		CHECK_FALSE(base.relativize(parsed_value("g")).has_value());
		CHECK_FALSE(parsed_value("g").relativize(base).has_value());
	}
}

#ifdef IRI_THREADS_TEST
namespace {

// The results of is_iri, parse_uri, resolve and a setter of value, as text.
std::vector<std::string> iri_results() {
	namespace iri = format::iri;
	const std::vector<std::string> texts{
		"http://a/b/c/d;p?q#f", "https://user@[::1]:8080/x/../y?z",
		"urn:isbn:0451450523", "http://b\xc3\xbc" "cher.example/\xe2\x82\xac",
		"a b", "http://[1:2", "mailto:x@example.org",
	};
	std::vector<std::string> out;
	for (const auto& t : texts) {
		out.push_back(iri::is_iri(t) ? "iri" : "no iri");
		if (auto u = iri::parse_uri(t); u.has_value()) {
			const auto& p = u.value();
			out.push_back(std::string(p.scheme) + "|"
				+ std::string(p.authority.value_or("-")) + "|"
				+ std::string(p.path) + "|"
				+ std::string(p.query.value_or("-")) + "|"
				+ std::string(p.fragment.value_or("-")));
		} else out.push_back("no uri");
		auto r = iri::resolve("http://a/b/c/d;p?q", t);
		out.push_back(r.has_value() ? r.value() : "no resolve");
		// a failed check throws, and a throw on a worker thread ends the test
		auto v = iri::parse("http://a/b");
		if (!v.has_value()) {
			out.push_back("no value");
			continue;
		}
		auto val = v.value();
		const bool set = val.set_path("/" + t).has_value();
		out.push_back((set ? "set " : "kept ")
			+ iri::to_string(val));
	}
	return out;
}

} // namespace

TEST_SUITE("iri: threads") {
	TEST_CASE("8 threads get the results of one thread") {
		const auto expected = iri_results();
		constexpr size_t threads = 8;
		constexpr size_t rounds = 50;
		std::atomic<bool> go{ false };
		std::atomic<size_t> differ{ 0 };
		std::atomic<size_t> running{ threads };
		std::atomic<size_t> rounds_done{ 0 };
		std::atomic<size_t> ready{ 0 };
		std::vector<std::thread> pool;
		for (size_t i = 0; i != threads; ++i)
			pool.emplace_back([&] {
				// the first call builds the grammar of the parser of this
				// thread, and is_iri makes no parse tree that a gc frees
				(void)iri_parser::thread_instance();
				if (!format::iri::is_iri("http://a/b")) ++differ;
				++ready;
				while (!go.load()) std::this_thread::yield();
				for (size_t n = 0; n != rounds; ++n) {
					if (iri_results() != expected) ++differ;
					++rounds_done;
				}
				--running;
			});
		// a parse that walks its tree outside a gc pause loses its nodes
		using store = bintree<iri_parser::pnode>;
		// a callback runs only in a collection that no pause stops
		std::atomic<size_t> collections{ 0 };
		size_t callback_at = 0;
		{
			auto lock = store::write_lock();
			callback_at = store::gc_callbacks.size();
			store::gc_callbacks.push_back(
				[&collections](const gc_live&) { ++collections; });
		}
		auto remove_callback = [&] {
			auto lock = store::write_lock();
			store::gc_callbacks.erase(store::gc_callbacks.begin()
				+ static_cast<std::ptrdiff_t>(callback_at));
		};
		std::thread collector([&] {
			while (running.load() != 0) {
				store::gc();
				std::this_thread::yield();
			}
		});
		while (ready.load() != threads) std::this_thread::yield();
		go = true;
		// a walk of freed nodes can run with no end and take all memory,
		// so 5 s with no new round ends the test
		using clock = std::chrono::steady_clock;
		size_t seen = 0;
		auto progress_at = clock::now();
		while (running.load() != 0
			&& clock::now() - progress_at < std::chrono::seconds(5))
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			if (const size_t d = rounds_done.load(); d != seen) {
				seen = d;
				progress_at = clock::now();
			}
		}
		if (running.load() != 0) {
			const std::string text = "the 8 threads stopped after "
				+ std::to_string(rounds_done.load()) + " of "
				+ std::to_string(threads * rounds) + " rounds: "
				"a parse walks its tree outside a gc pause";
			FAIL_CHECK(text);
			std::cerr << text << std::endl;
			std::cout.flush();
			std::fflush(nullptr);
			std::_Exit(1);
		}
		for (auto& t : pool) t.join();
		collector.join();
		remove_callback();
		CHECK(differ.load() == 0);
		CHECK(collections.load() > 0);
	}
}
#endif
