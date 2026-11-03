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
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifdef __linux__
#include <arpa/inet.h>
#endif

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

} // namespace

TEST_SUITE("iri: ip bytes") {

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
		}
		CHECK(is_uri("http://xn--rsum-bpad.example.org"));
	}

	TEST_CASE("any scheme, and a fragment is legal") {
		for (const std::string in : { "urn:isbn:0451450523", "x:y", "x:",
			"a+b-c.d:e", "x:/a#f", "x://h?q#f" })
		{
			CAPTURE(in);
			CHECK(is_iri(in));
		}
	}

	TEST_CASE("a relative reference is no IRI") {
		for (const std::string in : { "//h/p", "/p", "p", "?q", "#f" }) {
			CAPTURE(in);
			CHECK_FALSE(is_iri(in));
			CHECK_FALSE(is_uri(in));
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
