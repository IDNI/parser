// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests of to_uri and to_iri of RFC 3987 section 3 with IDNA hosts.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "format/iri/iri_idna.h"

#include <string>
#include <string_view>

namespace iri = idni::format::iri;

namespace {

// The text of to_uri of the IRI @p text, or "error: <rules>".
std::string uri_of(std::string_view text) {
	auto v = iri::parse(text);
	REQUIRE(v.has_value());
	auto r = iri::to_uri(v.value());
	if (r.has_value()) return iri::to_string(r.value());
	std::string out = "error:";
	const auto& rep = r.report();
	for (size_t i = 0; i < rep.nodes().size(); ++i)
		if (auto t = rep.text_attr(i, idni::parser_strings::label::rule))
			out += " " + std::string(*t);
	return out;
}

// The first error message of to_uri of the IRI @p text, or "" for a value.
std::string uri_error(std::string_view text) {
	auto v = iri::parse(text);
	REQUIRE(v.has_value());
	auto r = iri::to_uri(v.value());
	if (r.has_value()) return {};
	return std::string(r.report().first_error_message());
}

std::string iri_of(std::string_view text) {
	auto v = iri::parse(text);
	REQUIRE(v.has_value());
	auto r = iri::to_iri(v.value());
	REQUIRE(r.has_value());
	return iri::to_string(r.value());
}

} // namespace

TEST_SUITE("to_uri") {

	TEST_CASE("the examples of RFC 3987 section 3.1") {
		CHECK(uri_of("http://www.example.org/red%09ros\xC3\xA9#red")
			== "http://www.example.org/red%09ros%C3%A9#red");
		CHECK(uri_of("http://r\xC3\xA9sum\xC3\xA9.example.org")
			== "http://xn--rsum-bpad.example.org");
		CHECK(uri_of("http://example.com/\xF0\x90\x8C\x80\xF0\x90\x8C\x81"
			"\xF0\x90\x8C\x82") == "http://example.com/%F0%90%8C%80"
			"%F0%90%8C%81%F0%90%8C%82");
		CHECK(uri_of("http://validator.w3.org/check?uri=http%3A%2F%2Fr"
			"\xC3\xA9sum\xC3\xA9.example.org") == "http://validator.w3.org/"
			"check?uri=http%3A%2F%2Fr%C3%A9sum%C3%A9.example.org");
	}

	TEST_CASE("a URI stays as it is") {
		for (std::string_view text : { "http://www.example.org/D%C3%BCrst",
			"http://xn--bcher-kva.example/a%2Fb?q=%26#f",
			"http://_dmarc.example/", "urn:isbn:0451450523" })
		{
			CAPTURE(text);
			CHECK(uri_of(text) == text);
		}
	}

	TEST_CASE("each non-ASCII part becomes triplets") {
		CHECK(uri_of("http://us\xC3\xA9r@example.org/\xC3\xA9?\xC3\xA9#\xC3\xA9")
			== "http://us%C3%A9r@example.org/%C3%A9?%C3%A9#%C3%A9");
	}

	TEST_CASE("a Unicode host with _ needs no STD3 rule") {
		CHECK(uri_of("http://_dmarc.b\xC3\xBC" "cher.example/")
			== "http://_dmarc.xn--bcher-kva.example/");
	}

	TEST_CASE("a deviation code point stays nontransitional") {
		CHECK(uri_of("http://fa\xC3\x9F.de/") == "http://xn--fa-hia.de/");
	}

	TEST_CASE("a host that IDNA maps to a delimiter is an error") {
		// U+FF20 maps to '@', U+FF0F to '/', U+FF1A to ':', U+2100 to "a/c"
		for (std::string_view text : { "http://a\xEF\xBC\xA0" "b.example/",
			"http://good.example\xEF\xBC\x8F.evil.example/",
			"http://a\xEF\xBC\x9A" "80.example/",
			"http://\xE2\x84\x80.example/" })
		{
			CAPTURE(text);
			CHECK(uri_error(text) == iri::detail::host_forbidden);
		}
	}

	TEST_CASE("an IDNA error gives an error result") {
		// U+200C between two Latin letters breaks the ContextJ rule
		CHECK(uri_of("http://a\xE2\x80\x8C" "b.example/") == "error: C1");
	}
}

TEST_SUITE("to_iri") {

	TEST_CASE("the examples of RFC 3987 section 3.2") {
		CHECK(iri_of("http://www.example.org/D%C3%BCrst")
			== "http://www.example.org/D\xC3\xBCrst");
		CHECK(iri_of("http://www.example.org/D%FCrst")
			== "http://www.example.org/D%FCrst");
		// the RFC keeps xn--99zt52a. The UTS 46 profile converts it.
		CHECK(iri_of("http://xn--99zt52a.example.org/%e2%80%ae")
			== "http://\xE7\xB4\x8D\xE8\xB1\x86.example.org/%E2%80%AE");
		CHECK(iri_of("http://www.example.org/r%E9sum%E9.html")
			== "http://www.example.org/r%E9sum%E9.html");
	}

	TEST_CASE("an xn-- host in both directions") {
		CHECK(iri_of("http://xn--bcher-kva.example/")
			== "http://b\xC3\xBC" "cher.example/");
		CHECK(uri_of("http://b\xC3\xBC" "cher.example/")
			== "http://xn--bcher-kva.example/");
		CHECK(iri_of("http://xn--fa-hia.de/") == "http://fa\xC3\x9F.de/");
		CHECK(iri_of("http://_dmarc.xn--bcher-kva.example/")
			== "http://_dmarc.b\xC3\xBC" "cher.example/");
		CHECK(iri_of("http://_dmarc.example/") == "http://_dmarc.example/");
	}

	TEST_CASE("a host that does not convert keeps its ASCII form") {
		// xn--a decodes to U+0080, which IDNA disallows
		CHECK(iri_of("http://xn--a.example/") == "http://xn--a.example/");
		// %EF%BC%8F is U+FF0F, which the Map step of IDNA maps to '/'
		CHECK(iri_of("http://%EF%BC%8F.xn--bcher-kva.de/x")
			== "http://%EF%BC%8F.xn--bcher-kva.de/x");
		CHECK(iri_of("http://%EF%BC%8F.example/") == "http://%EF%BC%8F.example/");
	}

	TEST_CASE("a host that keeps its triplets gets the rule of each part") {
		// upper case hex digits, and an unreserved triplet decoded
		CHECK(iri_of("http://%41%ef%bc%8f.example/")
			== "http://A%EF%BC%8F.example/");
		CHECK(iri_of("http://%c3%a9.xn--a.example/")
			== "http://%C3%A9.xn--a.example/");
	}

	TEST_CASE("a percent sequence that is not valid UTF-8 stays encoded") {
		// %C3 starts no character before %28, and %28 is the reserved '('
		CHECK(iri_of("http://example.org/%C3%28") == "http://example.org/%C3%28");
		CHECK(iri_of("http://example.org/%c3") == "http://example.org/%C3");
	}

	TEST_CASE("a reserved character and '%' stay encoded") {
		CHECK(iri_of("http://example.org/a%2Fb?q=%26&r=%25#%23")
			== "http://example.org/a%2Fb?q=%26&r=%25#%23");
		CHECK(iri_of("http://example.org/%20%7E%41")
			== "http://example.org/%20~A");
		// a triplet that stays gets upper case hex digits
		CHECK(iri_of("http://example.org/a%2fb?q=%3d#%5b")
			== "http://example.org/a%2Fb?q=%3D#%5B");
	}

	TEST_CASE("a private-use character is decoded in the query only") {
		CHECK(iri_of("http://example.org/%EE%80%80?%EE%80%80")
			== "http://example.org/%EE%80%80?\xEE\x80\x80");
	}

	TEST_CASE("to_iri and then to_uri gives the URI again") {
		for (std::string_view text : { "http://www.example.org/D%C3%BCrst",
			"http://xn--bcher-kva.example/%C3%A9?%EE%80%80#x",
			"http://%EF%BC%8F.example/" })
		{
			CAPTURE(text);
			CHECK(uri_of(iri_of(text)) == text);
		}
	}

	TEST_CASE("a host that idna::to_ascii refuses keeps its triplets") {
		// U+200C between two Latin letters breaks the ContextJ rule
		const std::string_view text = "http://a%E2%80%8Cb.example/";
		CHECK(iri_of(text) == text);
		CHECK(uri_of(iri_of(text)) == text);
	}

	TEST_CASE("a host that converts comes back in its IDNA ASCII form") {
		CHECK(iri_of("http://b%C3%BCcher.example/")
			== "http://b\xC3\xBC" "cher.example/");
		CHECK(uri_of(iri_of("http://b%C3%BCcher.example/"))
			== "http://xn--bcher-kva.example/");
		// U+FF21 maps to the plain ASCII letter a
		CHECK(iri_of("http://%EF%BC%A1.example/")
			== "http://\xEF\xBC\xA1.example/");
		CHECK(uri_of(iri_of("http://%EF%BC%A1.example/"))
			== "http://a.example/");
	}
}
