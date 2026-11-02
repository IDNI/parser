// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <array>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "utility/secret_bytes.h"
#include "utility/unicode_normalization.h"
#include "secret_test.h"

using namespace idni::charclasses::unicode;

#ifndef TAU_NORMALIZATION_TEST_FILE
#define TAU_NORMALIZATION_TEST_FILE ""
#endif

#ifndef TAU_PARSER_TEST_UNICODE_VERSION
#define TAU_PARSER_TEST_UNICODE_VERSION "17.0.0"
#endif

namespace {

std::string read_file(const char* path) {
	std::ifstream in;
	in.open(path, std::ios::binary);
	REQUIRE_MESSAGE(in.is_open(), "normalization test file missing: ", path);
	return std::string((std::istreambuf_iterator<char>(in)),
		std::istreambuf_iterator<char>());
}

std::u32string parse_codepoints(std::string_view hex) {
	std::u32string out;
	while (!hex.empty()) {
		while (!hex.empty() && hex.front() == ' ') hex.remove_prefix(1);
		if (hex.empty()) break;
		const size_t sp = hex.find(' ');
		const auto token = hex.substr(0, sp);
		out.push_back(static_cast<char32_t>(std::stoul(
			std::string(token), nullptr, 16)));
		if (sp == std::string_view::npos) break;
		hex.remove_prefix(sp + 1);
	}
	return out;
}

std::u32string utf8_to_u32(std::string_view s) {
	std::u32string out;
	const auto* p = reinterpret_cast<const idni::utf8char*>(s.data());
	for (size_t i = 0; i < s.size(); ) {
		char32_t cp;
		const size_t n = idni::peek_codepoint(p + i, s.size() - i, cp);
		REQUIRE(n > 0);
		REQUIRE(n != static_cast<size_t>(-1));
		out.push_back(cp);
		i += n;
	}
	return out;
}

std::string codepoints_hex(std::u32string_view text) {
	std::ostringstream out;
	out << std::hex << std::uppercase << std::setfill('0');
	for (char32_t cp : text)
		out << "U+" << std::setw(4) << static_cast<uint32_t>(cp) << ' ';
	return out.str();
}

std::string encode(std::u32string_view text) {
	std::string out;
	for (char32_t cp : text) {
		idni::utf8char buf[4];
		const size_t n = idni::emit_codepoint(cp, buf);
		out.append(reinterpret_cast<const char*>(buf), n);
	}
	return out;
}

void check_nfc(std::u32string_view source, std::u32string_view expected) {
	const auto got = to_nfc(encode(source));
	REQUIRE(got.has_value());
	REQUIRE_FALSE(got.report().has_error());
	INFO((std::string("source: ") + codepoints_hex(source)));
	INFO((std::string("expected: ") + codepoints_hex(expected)));
	INFO((std::string("actual: ") + codepoints_hex(utf8_to_u32(*got))));
	CHECK(*got == encode(expected));
}

} // namespace

TEST_SUITE("unicode normalization") {

TEST_CASE("the selected Unicode table version is reported") {
	CHECK(std::string_view(tables::normalization_unicode_version)
		== TAU_PARSER_TEST_UNICODE_VERSION);
}

TEST_CASE("NormalizationTest.txt NFC columns and scalar invariance") {
	const std::string path = TAU_NORMALIZATION_TEST_FILE;
	REQUIRE_FALSE(path.empty());
	const std::string data = read_file(path.c_str());
	std::string_view lines = data;
	int part = -1;
	std::set<char32_t> part1;
	size_t cases = 0;
	while (!lines.empty()) {
		const size_t end = lines.find('\n');
		std::string_view line = lines.substr(0, end);
		if (!line.empty() && line.back() == '\r')
			line.remove_suffix(1);
		if (line.starts_with("@Part")) {
			part = line[5] - '0';
		} else if (part >= 0 && part <= 5 && !line.empty()
				&& line[0] != '#' && line.find(';') != std::string_view::npos) {
			std::array<std::u32string, 5> columns;
			for (auto& column : columns) {
				const size_t semi = line.find(';');
				REQUIRE(semi != std::string_view::npos);
				column = parse_codepoints(line.substr(0, semi));
				line.remove_prefix(semi + 1);
			}
			if (part == 1) {
				REQUIRE(columns[0].size() == 1);
				part1.insert(columns[0].front());
			}
			CAPTURE(cases);
			CAPTURE(part);
			for (size_t i = 0; i < columns.size(); ++i) {
				CAPTURE(i);
				check_nfc(columns[i], columns[i < 3 ? 1 : 3]);
			}
			++cases;
		}
		if (end == std::string_view::npos) break;
		lines.remove_prefix(end + 1);
	}
	CHECK(cases == (std::string_view(TAU_PARSER_TEST_UNICODE_VERSION)
		== "17.0.0" ? 20034u : 19965u));
	REQUIRE_FALSE(part1.empty());
	size_t invariants = 0;
	for (char32_t cp = 0; cp <= 0x10FFFF; ++cp) {
		if ((cp >= 0xD800 && cp <= 0xDFFF) || part1.contains(cp)) continue;
		const std::u32string_view scalar(&cp, 1);
		check_nfc(scalar, scalar);
		++invariants;
	}
	CHECK(invariants + part1.size() == 0x110000u - 0x800u);
}

TEST_CASE("Hangul vowel and trailing consonant composition") {
	check_nfc(U"\u1100\u1162", U"\uAC1C");
	check_nfc(U"\u1100\u1162\u11A8", U"\uAC1D");
	check_nfc(U"\uAC1C\u11A8", U"\uAC1D");
	check_nfc(U"\uAC1D", U"\uAC1D");
}

TEST_CASE("segment boundaries and composition blocking") {
	check_nfc(U"\u0301\u0323A\u030A", U"\u0323\u0301\u00C5");
	check_nfc(U"A\u030B\u030A", U"A\u030B\u030A");
	check_nfc(U"\u1100\u0301\u1162", U"\u1100\u0301\u1162");
	check_nfc(U"\u09C7\u09BE", U"\u09CB");
	check_nfc(U"\u212B\u0344", U"\u00C5\u0308\u0301");
	check_nfc(U"\U0001D15E", U"\U0001D157\U0001D165");
	check_nfc(std::u32string{U'A', 0, U'e', 0x0301},
		std::u32string{U'A', 0, 0x00E9});
}

TEST_CASE("invalid UTF-8 is an error with a byte offset and no output") {
	using idni::diagnostics::code;
	using idni::parser_strings::label;
	for (std::string_view bad : { "\x80", "\xC0\x80", "\xC3", "\xE0\x80\x80",
			"\xED\xA0\x80", "\xF0\x80\x80\x80", "\xF4\x90\x80\x80",
			"\xF5\x80\x80\x80", "\xE2\x28\xA1", "\xF0\x9F\x92" }) {
		const std::string input = "ab" + std::string(bad);
		const auto r = to_nfc(input);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == code::invalid_utf8);
		CHECK(r.report().error_attr(label::offset) == 2);
		size_t emitted = 0;
		const auto streamed = to_nfc(input, [&](char) { ++emitted; });
		CHECK(streamed.report().first_error_code() == code::invalid_utf8);
		CHECK(streamed.report().error_attr(label::offset) == 2);
		CHECK(emitted == 0);
	}
}

TEST_CASE("empty text") {
	const auto r = to_nfc("");
	REQUIRE_FALSE(r.report().has_error());
	CHECK(r->empty());
}

TEST_CASE("a long run of combining marks") {
	std::u32string input = U"a", expected = U"\u00E1";
	for (size_t i = 0; i < 2048; ++i) input += U"\u0301\u0316";
	expected.append(2048, 0x0316);
	expected.append(2047, 0x0301);
	check_nfc(input, expected);
}

TEST_CASE("100000 mixed combining marks preserve equal-class order") {
	std::u32string input = U"q", expected = U"q";
	for (size_t i = 0; i < 20000; ++i)
		input += U"\u0315\u0301\u0316\u0300\u0334";
	expected.append(20000, 0x0334);
	expected.append(20000, 0x0316);
	for (size_t i = 0; i < 20000; ++i) expected += U"\u0301\u0300";
	expected.append(20000, 0x0315);
	input += U"q\u0301\u0316q\u0300";
	expected += U"q\u0316\u0301q\u0300";
	check_nfc(input, expected);
}

TEST_CASE("100000 combining marks followed by 100000 short segments") {
	std::u32string input = U"a", expected = U"\u00E1";
	for (size_t i = 0; i < 50000; ++i) input += U"\u0301\u0316";
	expected.append(50000, 0x0316);
	expected.append(49999, 0x0301);
	for (size_t i = 0; i < 100000; ++i) {
		input += U"e\u0301";
		expected += U"\u00E9";
	}
	check_nfc(input, expected);
}

using idni::secret_bytes;

TEST_CASE("output into secret_bytes") {
	secret_bytes secret = test_secret("se\xCC\x88" "cret");
	secret_bytes normalized;
	bool added = true;
	const auto r = to_nfc(secret.view(), [&](char c) {
		added = added && normalized.try_push_back(c); });
	REQUIRE_FALSE(r.report().has_error());
	CHECK(added);
	CHECK(normalized.view() == "s\xC3\xAB" "cret");
}

TEST_CASE("an output exception propagates") {
	struct output_error {};
	size_t emitted = 0;
	CHECK_THROWS_AS(to_nfc("e\xCC\x81", [&](char) {
		++emitted;
		throw output_error{};
	}), output_error);
	CHECK(emitted == 1);
}

} // TEST_SUITE
