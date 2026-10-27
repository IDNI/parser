// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Syntax tests of the IRI grammar of RFC 3987 and RFC 3986.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "recoders.h"
#include "format/iri/iri_parser.generated.h"

#include <array>
#include <string>
#include <utility>
#include <vector>

using namespace idni;

namespace {

// True when the whole of @p in parses from @p start.
bool parses(const std::string& in, size_t start = SIZE_MAX) {
	auto& p = iri_parser::instance();
	iri_parser::parse_options po;
	po.start = start;
	return p.parse(in.data(), in.size(), po).found;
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
