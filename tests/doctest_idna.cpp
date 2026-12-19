// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests of the UTS #46 processing with the profile of the WHATWG URL standard.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "format/iri/idna.h"

#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#ifndef TAU_IDNA_TEST_FILE
#define TAU_IDNA_TEST_FILE ""
#endif

namespace idna = idni::format::iri::idna;
using idni::to_std_string;

namespace {

std::string read_file(const char* path) {
	std::ifstream in;
	in.open(path, std::ios::binary);
	REQUIRE_MESSAGE(in.is_open(), "IDNA test file missing: ", path);
	return std::string((std::istreambuf_iterator<char>(in)),
		std::istreambuf_iterator<char>());
}

std::string_view trim(std::string_view s) {
	while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
		s.remove_prefix(1);
	while (!s.empty() && (s.back() == ' ' || s.back() == '\t'))
		s.remove_suffix(1);
	return s;
}

// The code points of a column with \uXXXX and \x{XXXX} escapes, or nothing
// for a surrogate, which has no UTF-8 form.
std::optional<std::u32string> unescape(std::string_view column) {
	if (column == "\"\"") return std::u32string();
	std::u32string out;
	const std::u32string text = idni::to_u32string(std::string(column));
	for (size_t i = 0; i < text.size(); ++i) {
		char32_t cp = text[i];
		if (cp == U'\\' && i + 1 < text.size()
			&& (text[i + 1] == U'u' || text[i + 1] == U'x'))
		{
			size_t start = i + 2, end = i + 6;
			if (text[i + 1] == U'x') {
				start = i + 3;
				end = text.find(U'}', start);
			}
			cp = static_cast<char32_t>(std::stoul(
				to_std_string(text.substr(start, end - start)), nullptr, 16));
			i = text[i + 1] == U'x' ? end : end - 1;
		}
		if (cp >= 0xD800 && cp <= 0xDFFF) return std::nullopt;
		out.push_back(cp);
	}
	return out;
}

// The codes that the profile turns off: CheckHyphens (V2, V3),
// UseSTD3ASCIIRules (U1) and VerifyDnsLength (A4_1, A4_2, X4_2).
bool has_error(std::string_view status) {
	static const std::set<std::string_view> ignored = {
		"V2", "V3", "U1", "A4_1", "A4_2", "X4_2" };
	status = trim(status);
	if (status.size() < 2) return false;
	status = status.substr(1, status.size() - 2);
	while (!status.empty()) {
		const size_t comma = status.find(',');
		if (!ignored.contains(trim(status.substr(0, comma)))) return true;
		if (comma == std::string_view::npos) break;
		status.remove_prefix(comma + 1);
	}
	return false;
}

// The UTS #46 codes of the errors of @p r, each with a space after it.
std::string rules(const idni::diagnostics::result<std::string>& r) {
	std::string out;
	const auto& rep = r.report();
	for (size_t i = 0; i < rep.nodes().size(); ++i)
		if (auto t = rep.text_attr(i, idni::parser_strings::label::rule))
			out += std::string(*t) + " ";
	return out;
}

} // namespace

TEST_SUITE("idna conformance") {

	// Each line of IdnaTestV2.txt: toUnicode and the nontransitional
	// toASCII. The transitional columns 6 and 7 are not part of the profile.
	TEST_CASE("each line of IdnaTestV2.txt with the profile") {
		const std::string path = TAU_IDNA_TEST_FILE;
		REQUIRE_FALSE(path.empty());
		const std::string data = read_file(path.c_str());
		std::string_view lines = data;
		size_t number = 0, run = 0, passed = 0;
		std::vector<size_t> skipped;
		std::string failed;
		while (!lines.empty()) {
			const size_t end = lines.find('\n');
			std::string_view line = lines.substr(0, end);
			lines.remove_prefix(end == std::string_view::npos
				? lines.size() : end + 1);
			++number;
			line = trim(line.substr(0, line.find('#')));
			if (line.empty()) continue;
			std::vector<std::string_view> columns;
			for (size_t i = 0; i < 7; ++i) {
				const size_t semi = line.find(';');
				columns.push_back(trim(line.substr(0, semi)));
				line.remove_prefix(semi == std::string_view::npos
					? line.size() : semi + 1);
			}
			const auto source = unescape(columns[0]);
			if (!source) {
				skipped.push_back(number);
				continue;
			}
			const auto unicode = columns[1].empty() ? source
				: unescape(columns[1]);
			const auto ascii = columns[3].empty() ? unicode
				: unescape(columns[3]);
			const std::string_view unicode_status = columns[2];
			const std::string_view ascii_status = columns[4].empty()
				? unicode_status : columns[4];
			++run;
			bool ok = true;
			std::string why;
			auto u = idna::to_unicode(to_std_string(*source));
			if (has_error(unicode_status)) ok = ok && !u.has_value();
			else ok = ok && u.has_value() && unicode
				&& u.value() == to_std_string(*unicode);
			if (!ok) why = u.has_value() ? "toUnicode " + u.value()
				: "toUnicode " + rules(u);
			auto a = idna::to_ascii(to_std_string(*source));
			bool ok_ascii = true;
			if (has_error(ascii_status)) ok_ascii = !a.has_value();
			else ok_ascii = a.has_value() && ascii
				&& a.value() == to_std_string(*ascii);
			if (!ok_ascii) why += a.has_value() ? " toASCII " + a.value()
				: " toASCII " + rules(a);
			if (ok && ok_ascii) ++passed;
			else if (failed.size() < 4000)
				failed += "line " + std::to_string(number) + ": " + why + "\n";
		}
		std::string skipped_lines;
		for (size_t n : skipped) skipped_lines += std::to_string(n) + " ";
		const std::string summary = "IdnaTestV2.txt: " + std::to_string(run)
			+ " lines run, " + std::to_string(passed) + " passed, "
			+ std::to_string(skipped.size()) + " skipped (a surrogate): "
			+ skipped_lines;
		MESSAGE(summary);
		CHECK_MESSAGE(failed.empty(), failed);
		CHECK(run > 6000);
		CHECK(passed == run);
	}
}

TEST_SUITE("idna") {

	TEST_CASE("a domain maps to lower case and NFC") {
		auto r = idna::to_unicode("B\xC3\xBC" "cher.DE");
		REQUIRE(r.has_value());
		CHECK(r.value() == "b\xC3\xBC" "cher.de");
		auto a = idna::to_ascii("B\xC3\xBC" "cher.DE");
		REQUIRE(a.has_value());
		CHECK(a.value() == "xn--bcher-kva.de");
		auto n = idna::to_unicode("bu\xCC\x88" "cher.de");
		REQUIRE(n.has_value());
		CHECK(n.value() == "b\xC3\xBC" "cher.de");
	}

	TEST_CASE("a deviation code point stays in nontransitional processing") {
		auto a = idna::to_ascii("fa\xC3\x9F.de");
		REQUIRE(a.has_value());
		CHECK(a.value() == "xn--fa-hia.de");
		auto u = idna::to_unicode("xn--fa-hia.de");
		REQUIRE(u.has_value());
		CHECK(u.value() == "fa\xC3\x9F.de");
	}

	TEST_CASE("_dmarc.example passes with UseSTD3ASCIIRules off") {
		auto u = idna::to_unicode("_dmarc.example");
		REQUIRE(u.has_value());
		CHECK(u.value() == "_dmarc.example");
		auto a = idna::to_ascii("_DMARC.example");
		REQUIRE(a.has_value());
		CHECK(a.value() == "_dmarc.example");
	}

	TEST_CASE("CheckHyphens and VerifyDnsLength are off") {
		auto a = idna::to_ascii("-a-.b..");
		REQUIRE(a.has_value());
		CHECK(a.value() == "-a-.b..");
	}

	TEST_CASE("a ZERO WIDTH NON-JOINER needs its joining context") {
		// between two Latin letters: no context of RFC 5892 A.1
		auto bad = idna::to_unicode("a\xE2\x80\x8C" "b");
		CHECK_FALSE(bad.has_value());
		CHECK(rules(bad).find("C1") != std::string::npos);
		// U+0628 is dual joining on both sides
		auto good = idna::to_unicode("\xD8\xA8\xE2\x80\x8C\xD8\xA8");
		REQUIRE(good.has_value());
	}

	TEST_CASE("a ZERO WIDTH JOINER needs a virama before it") {
		auto bad = idna::to_unicode("a\xE2\x80\x8D" "b");
		CHECK_FALSE(bad.has_value());
		CHECK(rules(bad).find("C2") != std::string::npos);
		// U+0915 U+094D U+200D U+0937: the virama U+094D has class 9
		auto good = idna::to_unicode(
			"\xE0\xA4\x95\xE0\xA5\x8D\xE2\x80\x8D\xE0\xA4\xB7");
		REQUIRE(good.has_value());
	}

	TEST_CASE("CheckBidi applies to each label of a bidi domain name") {
		// U+05D0 makes a bidi domain name, so the label 1 breaks rule 1
		auto bad = idna::to_unicode("1.\xD7\x90");
		CHECK_FALSE(bad.has_value());
		CHECK(rules(bad).find("B1") != std::string::npos);
		// an RTL label with an L code point breaks rule 2
		auto mixed = idna::to_unicode("\xD7\x90" "a");
		CHECK_FALSE(mixed.has_value());
		CHECK(rules(mixed).find("B2") != std::string::npos);
		auto good = idna::to_unicode("a.\xD7\x90");
		REQUIRE(good.has_value());
		// without an RTL label, the label 1 needs no bidi rule
		auto ltr = idna::to_unicode("1.a");
		REQUIRE(ltr.has_value());
	}

	TEST_CASE("an xn-- label that is not the punycode of its result") {
		std::u32string upper = U"xn--B1ABFAAEPDRNNBGEFBADOTCWATMQ2G4L";
		CHECK(idna::detail::convert_ace_label(upper)
			== idna::detail::xn_not_canonical);
		// convert_ace_label replaces the label with its decoded form
		std::u32string decoded = U"xn--b1abfaaepdrnnbgefbadotcwatmq2g4l";
		CHECK(idna::detail::convert_ace_label(decoded).empty());
		// the Map step maps the upper case form to lower case first
		auto r = idna::to_unicode("xn--B1ABFAAEPDRNNBGEFBADOTCWATMQ2G4L");
		REQUIRE(r.has_value());
		CHECK(idni::to_u32string(r.value()) == decoded);
	}

	TEST_CASE("an xn-- label with an empty or an ASCII result") {
		for (std::string_view text : { "xn--", "xn--abc-", "xn--a-.b" }) {
			CAPTURE(text);
			CHECK_FALSE(idna::to_unicode(text).has_value());
		}
	}

	TEST_CASE("an xn-- label with bad punycode") {
		CHECK_FALSE(idna::to_unicode("xn--a-99999999.com").has_value());
		CHECK_FALSE(idna::to_unicode("xn--a!b.com").has_value());
	}

	TEST_CASE("a label that starts with a combining mark") {
		auto r = idna::to_unicode("\xCC\x81" "a.com");
		CHECK_FALSE(r.has_value());
		CHECK(rules(r).find("V6") != std::string::npos);
	}

	TEST_CASE("a disallowed code point") {
		auto r = idna::to_unicode("a\xEF\xBF\xBF" ".com");
		CHECK_FALSE(r.has_value());
		CHECK(rules(r).find("V7") != std::string::npos);
	}

	TEST_CASE("invalid UTF-8") {
		auto r = idna::to_unicode("a\xC3");
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_code()
			== idni::diagnostics::code::invalid_utf8);
	}
}
