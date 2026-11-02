// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/escapes.h"

#include <optional>
#include <string_view>
#include <utility>

using namespace idni::escapes;

static std::string     dec (std::string_view s, const profile& p) { return decode(s, p).value(); }
static bool            ok  (std::string_view s, const profile& p) { return !decode(s, p).has_error(); }
static std::u32string  dcp (std::string_view s, const profile& p) { return u32decode(s, p).value(); }
static bool            cpok(std::string_view s, const profile& p) { return !u32decode(s, p).has_error(); }

// ---------------------------------------------------------------------------
TEST_SUITE("\\x lax (tgf_string: 1 or 2 hex digits)") {

	TEST_CASE("accepts 1 hex digit") {
		CHECK(dec("\\x4", tgf_string) == "\x04");
	}
	TEST_CASE("accepts 2 hex digits") {
		CHECK(dec("\\x41", tgf_string) == "A");
		CHECK(dec("\\xff", tgf_string) == "\xff");
	}
	TEST_CASE("rejects 0 digits") {
		CHECK_FALSE(ok("\\x", tgf_string));
	}
	TEST_CASE("stops at 2 digits — 3rd digit is literal") {
		CHECK(dec("\\x414", tgf_string) == "A4");
	}
	TEST_CASE("1 digit followed by non-hex is fine") {
		CHECK(dec("\\x4g", tgf_string) == "\x04g");
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("\\x fixed (exactly 2 hex digits)") {

	static constexpr profile fixed_x {
		.delim        = '"',
		.prefix       = '\\',
		.escape_chars = "",
		.hex_x        = hex_x_mode::fixed,
	};

	TEST_CASE("accepts exactly 2 hex digits") {
		CHECK(dec("\\x41", fixed_x) == "A");
	}
	TEST_CASE("rejects 1 digit") {
		CHECK_FALSE(ok("\\x4", fixed_x));
	}
	TEST_CASE("rejects non-hex second digit") {
		CHECK_FALSE(ok("\\x4g", fixed_x));
	}
	TEST_CASE("3rd digit is literal after the 2-digit escape") {
		CHECK(dec("\\x414", fixed_x) == "A4");
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("\\x greedy (c_like)") {

	TEST_CASE("accepts 1 hex digit") {
		CHECK(dec("\\x4", c_like) == "\x04");
	}
	TEST_CASE("accepts 2 hex digits") {
		CHECK(dec("\\x41", c_like) == "A");
	}
	TEST_CASE("stops at first non-hex char") {
		CHECK(dec("\\x41g", c_like) == "Ag");
	}
	TEST_CASE("rejects 0 digits") {
		CHECK_FALSE(ok("\\x", c_like));
	}
	TEST_CASE("rejects value above 0xFF") {
		CHECK_FALSE(ok("\\x100", c_like));
	}
	TEST_CASE("encode avoids ambiguous greedy hex before hex literal") {
		std::string raw;
		raw.push_back((char) 0x01);
		raw.push_back('0');
		std::string encoded = encode(raw, c_like);
		CHECK(encoded == "\\0010");
		CHECK(dec(encoded, c_like) == raw);
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("hex_u4_mode::scalar (tgf_string)") {

	TEST_CASE("accepts valid BMP scalar") {
		CHECK(dcp("\\u0041", tgf_string) == U"A");
	}
	TEST_CASE("rejects high surrogate") {
		CHECK_FALSE(cpok("\\uD800", tgf_string));
	}
	TEST_CASE("rejects low surrogate") {
		CHECK_FALSE(cpok("\\uDC00", tgf_string));
	}
	TEST_CASE("\\UHHHHHHHH accepts valid astral scalar") {
		CHECK(dcp("\\U0001F600", tgf_string) == U"\U0001F600");
	}
	TEST_CASE("\\UHHHHHHHH rejects value above U+10FFFF") {
		CHECK_FALSE(cpok("\\U00110000", tgf_string));
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("hex_u4_mode::utf16 (json)") {

	TEST_CASE("assembles surrogate pair for U+1F600") {
		CHECK(dcp("\\uD83D\\uDE00", json) == U"\U0001F600");
		CHECK(dec("\\uD83D\\uDE00", json) == "\xF0\x9F\x98\x80");
	}
	TEST_CASE("rejects lone high surrogate at end of input") {
		CHECK_FALSE(cpok("\\uD83D", json));
	}
	TEST_CASE("rejects lone low surrogate") {
		CHECK_FALSE(cpok("\\uDE00", json));
	}
	TEST_CASE("accepts regular BMP code point") {
		CHECK(dcp("\\u0041", json) == U"A");
	}
	TEST_CASE("custom prefix assembles surrogate pair") {
		static constexpr profile bang_json {
			.delim        = '"',
			.prefix       = '!',
			.escape_chars = "bfnrt/",
			.hex_u4       = hex_u4_mode::utf16,
		};
		CHECK(dcp("!uD83D!uDE00", bang_json) == U"\U0001F600");
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("wtf8_surrogates (json_wtf8)") {

	TEST_CASE("a pair still makes one code point") {
		CHECK(dec("\\ud83d\\ude00", json_wtf8) == "\xF0\x9F\x98\x80");
		CHECK(dcp("\\ud83d\\ude00", json_wtf8) == U"\U0001F600");
	}
	TEST_CASE("a lone high escape gives its three bytes") {
		CHECK(dec("\\ud800", json_wtf8) == "\xED\xA0\x80");
		CHECK(dec("\\udbff", json_wtf8) == "\xED\xAF\xBF");
		CHECK(dcp("\\ud800", json_wtf8) == std::u32string(1, 0xD800));
	}
	TEST_CASE("a lone low escape gives its three bytes") {
		CHECK(dec("\\udfff", json_wtf8) == "\xED\xBF\xBF");
		CHECK(dcp("\\udc00", json_wtf8) == std::u32string(1, 0xDC00));
	}
	TEST_CASE("a high escape leaves the text after it") {
		CHECK(dec("\\ud83dA", json_wtf8) == "\xED\xA0\xBD" "A");
		CHECK(dec("\\ud83d\\u0041", json_wtf8) == "\xED\xA0\xBD" "A");
		CHECK(dec("\\ud83d\\ud83d", json_wtf8)
			== "\xED\xA0\xBD\xED\xA0\xBD");
		CHECK(dec("\\ud83d\\n", json_wtf8) == "\xED\xA0\xBD\n");
	}
	TEST_CASE("a reversed pair gives two lone surrogates") {
		CHECK(dec("\\ude00\\ud83d", json_wtf8)
			== "\xED\xB8\x80\xED\xA0\xBD");
	}
	TEST_CASE("a bad escape after a high escape is still an error") {
		CHECK_FALSE(ok("\\ud83d\\u00", json_wtf8));
		CHECK_FALSE(ok("\\ud83d\\x", json_wtf8));
	}
	TEST_CASE("raw surrogate bytes stay invalid UTF-8") {
		CHECK_FALSE(cpok("\xED\xA0\x80", json_wtf8));
	}
	TEST_CASE("the json profile still refuses a lone surrogate") {
		CHECK_FALSE(ok("\\ud800", json));
		CHECK_FALSE(ok("\\udfff", json));
		CHECK_FALSE(ok("\\ud83dA", json));
		CHECK_FALSE(ok("\\ud800", json_ascii));
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("escape_delete") {

	TEST_CASE("the default escapes U+007F") {
		CHECK(encode(std::string_view("a\x7f" "b"), json) == "a\\u007fb");
	}
	TEST_CASE("off writes U+007F raw and keeps the other escapes") {
		profile p = json;
		p.escape_delete = false;
		CHECK(encode(std::string_view("a\x7f" "b"), p) == "a\x7f" "b");
		CHECK(encode(std::string_view("\x1f\x7f"), p) == "\\u001f\x7f");
		CHECK(encode(std::u32string_view(U"\x7f"), p) == "\x7f");
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("wtf8_surrogates on encode") {

	TEST_CASE("the three bytes of a surrogate give an escape") {
		CHECK(encode(std::string_view("a\xED\xA0\x80" "b"), json_wtf8)
			== "a\\ud800b");
		CHECK(encode(std::string_view("\xED\xBF\xBF\xC3\xA9"), json_wtf8)
			== "\\udfff\xC3\xA9");
		profile p = json_ascii;
		p.wtf8_surrogates = true;
		CHECK(encode(std::string_view("\xED\xB8\x80\xED\xA0\xBD\xC3\xA9"), p)
			== "\\ude00\\ud83d\\u00e9");
	}
	TEST_CASE("without the flag the bytes stay") {
		CHECK(encode(std::string_view("\xED\xA0\x80"), json)
			== "\xED\xA0\x80");
		CHECK(encode(std::string_view("\xED\xA0\x80"), json_ascii)
			== "\xED\xA0\x80");
	}
	TEST_CASE("a short or a bad surrogate stays a byte") {
		CHECK(encode(std::string_view("\xED\xA0"), json_wtf8) == "\xED\xA0");
		CHECK(encode(std::string_view("\xED\x9F\xBF"), json_wtf8)
			== "\xED\x9F\xBF");
	}
	TEST_CASE("peek_wtf8_surrogate reads the three bytes of one surrogate") {
		const idni::utf8char high[] = { 0xED, 0xA0, 0x80, 'a' };
		const idni::utf8char low[] = { 0xED, 0xBF, 0xBF };
		const idni::utf8char bmp[] = { 0xED, 0x9F, 0xBF };
		char32_t cp = 0;
		CHECK(peek_wtf8_surrogate(high, sizeof high, cp) == 3);
		CHECK(cp == 0xD800);
		CHECK(peek_wtf8_surrogate(low, sizeof low, cp) == 3);
		CHECK(cp == 0xDFFF);
		CHECK(peek_wtf8_surrogate(bmp, sizeof bmp, cp) == 0);
		CHECK(peek_wtf8_surrogate(high, 2, cp) == 0);
		CHECK(peek_wtf8_surrogate(high + 3, 1, cp) == 0);
	}
	TEST_CASE("wtf8_surrogate_offset finds the first one") {
		CHECK(wtf8_surrogate_offset("ab\xED\xA0\x80") == 2);
		CHECK(wtf8_surrogate_offset("\xF0\x9F\x98\x80\xED\x9F\xBF")
			== std::string_view::npos);
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("built-in profile spot-checks") {

	TEST_CASE("JSON rejects \\x") {
		CHECK_FALSE(ok("\\x41", json));
	}
	TEST_CASE("JSON rejects octal") {
		CHECK_FALSE(ok("\\101", json));
	}
	TEST_CASE("JSON rejects \\U") {
		CHECK_FALSE(cpok("\\U00000041", json));
	}
	TEST_CASE("TGF accepts \\x41") {
		CHECK(dec("\\x41", tgf_string) == "A");
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("round-trips") {

	TEST_CASE("byte-domain 0x00..0xFF via tgf_char") {
		for (int b = 0; b <= 0xFF; b++) {
			std::string raw(1, (char)(unsigned char)b);
			std::string encoded = encode(raw, tgf_char);
			auto r = decode(encoded, tgf_char);
			REQUIRE(!r.has_error());
			CHECK(r.value() == raw);
		}
	}

	TEST_CASE("codepoint-domain ASCII controls via tgf_string") {
		for (char32_t cp = 0; cp < 0x20; cp++) {
			std::u32string in(1, cp);
			std::string encoded = encode(in, tgf_string);
			auto r = u32decode(encoded, tgf_string);
			REQUIRE(!r.has_error());
			CHECK(r.value() == in);
		}
	}

	TEST_CASE("codepoint-domain BMP scalars via tgf_string") {
		for (char32_t cp = 0x80; cp <= 0x2FFF; cp++) {
			if (cp >= 0xD800 && cp <= 0xDFFF) continue;
			std::u32string in(1, cp);
			std::string encoded = encode(in, tgf_string);
			auto r = u32decode(encoded, tgf_string);
			REQUIRE(!r.has_error());
			CHECK(r.value() == in);
		}
	}

	TEST_CASE("codepoint-domain astral scalars via tgf_string") {
		for (char32_t cp : { U'\U0001F600', U'\U00010000', U'\U0010FFFF' }) {
			std::u32string in(1, cp);
			std::string encoded = encode(in, tgf_string);
			auto r = u32decode(encoded, tgf_string);
			REQUIRE(!r.has_error());
			CHECK(r.value() == in);
		}
	}

	TEST_CASE("JSON raw UTF-8 encode+decode round-trip") {
		std::u32string in = U"\U0001F600 hello";
		std::string encoded = encode(in, json);
		auto r = u32decode(encoded, json);
		REQUIRE(!r.has_error());
		CHECK(r.value() == in);
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("encode: 8-bit / multibyte passthrough (cp1250, UTF-8)") {

	TEST_CASE("every high byte passes through raw — tgf_string") {
		for (int b = 0x80; b <= 0xFF; b++) {
			std::string raw(1, (char)(unsigned char)b);
			CHECK(encode(raw, tgf_string) == raw);
		}
	}

	TEST_CASE("every high byte passes through raw — tgf_char") {
		for (int b = 0x80; b <= 0xFF; b++) {
			std::string raw(1, (char)(unsigned char)b);
			CHECK(encode(raw, tgf_char) == raw);
		}
	}

	TEST_CASE("every high byte passes through raw — c_like") {
		for (int b = 0x80; b <= 0xFF; b++) {
			std::string raw(1, (char)(unsigned char)b);
			CHECK(encode(raw, c_like) == raw);
		}
	}

	TEST_CASE("every high byte passes through raw — csv") {
		for (int b = 0x80; b <= 0xFF; b++) {
			std::string raw(1, (char)(unsigned char)b);
			CHECK(encode(raw, csv) == raw);
		}
	}

	TEST_CASE("UTF-8 two-byte sequence passes through raw (U+00E9 é)") {
		std::string utf8 = "\xc3\xa9";
		CHECK(encode(utf8, tgf_string) == utf8);
		CHECK(dec(encode(utf8, tgf_string), tgf_string) == utf8);
	}

	TEST_CASE("UTF-8 four-byte sequence passes through raw (U+1F600 😀)") {
		std::string utf8 = "\xf0\x9f\x98\x80";
		CHECK(encode(utf8, tgf_string) == utf8);
		CHECK(dec(encode(utf8, tgf_string), tgf_string) == utf8);
	}

	TEST_CASE("cp1250 byte sequence passes through raw") {
		// Š š Ž ž ą ż in Windows-1250
		std::string cp1250 = "\x8a\x9a\x8e\x9e\xb9\xbf";
		CHECK(encode(cp1250, tgf_string) == cp1250);
		CHECK(dec(encode(cp1250, tgf_string), tgf_string) == cp1250);
	}

	TEST_CASE("regression: prefix char is still escaped (tgf_string)") {
		CHECK(encode("\\", tgf_string) == "\\\\");
	}

	TEST_CASE("regression: delimiter char is still escaped (tgf_string)") {
		CHECK(encode("\"", tgf_string) == "\\\"");
	}

	TEST_CASE("regression: control bytes 0x00..0x1F and 0x7F are still escaped (tgf_string)") {
		for (int b = 0x00; b <= 0x1F; b++) {
			std::string raw(1, (char)(unsigned char)b);
			auto enc = encode(raw, tgf_string);
			CHECK(enc != raw);
			CHECK(dec(enc, tgf_string) == raw);
		}
		{
			std::string raw(1, (char)(unsigned char)0x7F);
			auto enc = encode(raw, tgf_string);
			CHECK(enc != raw);
			CHECK(dec(enc, tgf_string) == raw);
		}
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("ascii_only (json_ascii)") {

	TEST_CASE("json_ascii escapes from U+0080 up, with a pair above U+FFFF") {
		CHECK(encode("\xc3\xa9", json_ascii) == "\\u00e9");
		CHECK(encode("\xf0\x9f\x98\x80", json_ascii) == "\\ud83d\\ude00");
		CHECK(encode(U"é\U0001F600", json_ascii)
			== "\\u00e9\\ud83d\\ude00");
		CHECK(encode("a\"\n\x7f", json_ascii) == "a\\\"\\n\\u007f");
	}
	TEST_CASE("json_ascii keeps an invalid byte as it is") {
		CHECK(encode(std::string_view("a\xff" "b", 3), json_ascii)
			== std::string("a\xff" "b"));
	}
	TEST_CASE("json keeps the raw UTF-8 bytes") {
		CHECK(encode("\xc3\xa9\xf0\x9f\x98\x80", json)
			== "\xc3\xa9\xf0\x9f\x98\x80");
	}
}

// ---------------------------------------------------------------------------
TEST_SUITE("next_code_point") {

	// The code point at @p at and the position after the call.
	struct step { std::optional<char32_t> cp; size_t at; };
	step next(std::string_view text, size_t at) {
		auto cp = next_code_point(text, at);
		return { cp, at };
	}

	TEST_CASE("one code point of each UTF-8 length") {
		static_assert(noexcept(next_code_point(std::string_view(),
			std::declval<size_t&>())));
		const std::string_view text = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
		size_t at = 0;
		CHECK(next_code_point(text, at) == U'a');
		CHECK(at == 1);
		CHECK(next_code_point(text, at) == U'é');
		CHECK(at == 3);
		CHECK(next_code_point(text, at) == U'€');
		CHECK(at == 6);
		CHECK(next_code_point(text, at) == U'\U0001F600');
		CHECK(at == 10);
		CHECK_FALSE(next_code_point(text, at).has_value());
		CHECK(at == 10);
	}
	TEST_CASE("a lone surrogate in WTF-8") {
		const auto high = next("a\xED\xA0\x80" "b", 1);
		CHECK(high.cp == char32_t(0xD800));
		CHECK(high.at == 4);
		const auto low = next("\xED\xBF\xBF", 0);
		CHECK(low.cp == char32_t(0xDFFF));
		CHECK(low.at == 3);
	}
	TEST_CASE("a byte that starts no code point leaves the position") {
		for (const std::string_view bad : { std::string_view("\xC0\xAF"),
			std::string_view("\xE0\x80\xAF"), std::string_view("\xC3"),
			std::string_view("\xF0\x9F\x98"), std::string_view("\xED\xA0"),
			std::string_view("\x80" "a"), std::string_view("\xFF") })
		{
			const auto s = next(bad, 0);
			CHECK_FALSE(s.cp.has_value());
			CHECK(s.at == 0);
		}
		const auto cut = next("a\xE2\x82", 1);
		CHECK_FALSE(cut.cp.has_value());
		CHECK(cut.at == 1);
	}
	TEST_CASE("the end of the text and a position past it") {
		CHECK_FALSE(next("", 0).cp.has_value());
		CHECK(next("", 0).at == 0);
		CHECK_FALSE(next("ab", 2).cp.has_value());
		CHECK(next("ab", 5).at == 5);
	}
}
