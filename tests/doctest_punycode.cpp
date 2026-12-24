// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests of the punycode of RFC 3492.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "format/iri/punycode.h"

#include <string>
#include <string_view>

namespace punycode = idni::format::iri::punycode;
using idni::diagnostics::code;

namespace {

struct sample {
	std::string_view name;
	std::u32string_view label;
	std::string_view ascii;
};

// RFC 3492 section 7.1, without the ACE prefix.
constexpr sample samples[] = {
	{ "A", U"\u0644\u064A\u0647\u0645\u0627\u0628\u062A\u0643\u0644\u0645\u0648\u0634\u0639\u0631\u0628\u064A\u061F",
	  "egbpdaj6bu4bxfgehfvwxn" },
	{ "B", U"\u4ED6\u4EEC\u4E3A\u4EC0\u4E48\u4E0D\u8BF4\u4E2D\u6587",
	  "ihqwcrb4cv8a8dqg056pqjye" },
	{ "C", U"\u4ED6\u5011\u7232\u4EC0\u9EBD\u4E0D\u8AAA\u4E2D\u6587",
	  "ihqwctvzc91f659drss3x8bo0yb" },
	{ "D", U"Pro\u010Dprost\u011Bnemluv\u00ED\u010Desky",
	  "Proprostnemluvesky-uyb24dma41a" },
	{ "E", U"\u05DC\u05DE\u05D4\u05D4\u05DD\u05E4\u05E9\u05D5\u05D8\u05DC\u05D0\u05DE\u05D3\u05D1\u05E8\u05D9\u05DD\u05E2\u05D1\u05E8\u05D9\u05EA",
	  "4dbcagdahymbxekheh6e0a7fei0b" },
	{ "F", U"\u092F\u0939\u0932\u094B\u0917\u0939\u093F\u0928\u094D\u0926\u0940\u0915\u094D\u092F\u094B\u0902\u0928\u0939\u0940\u0902\u092C\u094B\u0932\u0938\u0915\u0924\u0947\u0939\u0948\u0902",
	  "i1baa7eci9glrd9b2ae1bj0hfcgg6iyaf8o0a1dig0cd" },
	{ "G", U"\u306A\u305C\u307F\u3093\u306A\u65E5\u672C\u8A9E\u3092\u8A71\u3057\u3066\u304F\u308C\u306A\u3044\u306E\u304B",
	  "n8jok5ay5dzabd5bym9f0cm5685rrjetr6pdxa" },
	{ "H", U"\uC138\uACC4\uC758\uBAA8\uB4E0\uC0AC\uB78C\uB4E4\uC774\uD55C\uAD6D\uC5B4\uB97C\uC774\uD574\uD55C\uB2E4\uBA74\uC5BC\uB9C8\uB098\uC88B\uC744\uAE4C",
	  "989aomsvi5e83db1d2a355cv1e0vak1dwrv93d5xbh15a0dt30a5jpsd879ccm6fea98c" },
	{ "I", U"\u043F\u043E\u0447\u0435\u043C\u0443\u0436\u0435\u043E\u043D\u0438\u043D\u0435\u0433\u043E\u0432\u043E\u0440\u044F\u0442\u043F\u043E\u0440\u0443\u0441\u0441\u043A\u0438",
	  "b1abfaaepdrnnbgefbaDotcwatmq2g4l" },
	{ "J", U"Porqu\u00E9nopuedensimplementehablarenEspa\u00F1ol",
	  "PorqunopuedensimplementehablarenEspaol-fmd56a" },
	{ "K", U"T\u1EA1isaoh\u1ECDkh\u00F4ngth\u1EC3ch\u1EC9n\u00F3iti\u1EBFngVi\u1EC7t",
	  "TisaohkhngthchnitingVit-kjcr8268qyxafd2f1b9g" },
	{ "L", U"3\u5E74B\u7D44\u91D1\u516B\u5148\u751F",
	  "3B-ww4c5e180e575a65lsy2b" },
	{ "M", U"\u5B89\u5BA4\u5948\u7F8E\u6075-with-SUPER-MONKEYS",
	  "-with-SUPER-MONKEYS-pc58ag80a8qai00g7n9n" },
	{ "N", U"Hello-Another-Way-\u305D\u308C\u305E\u308C\u306E\u5834\u6240",
	  "Hello-Another-Way--fc4qua05auwb3674vfr0b" },
	{ "O", U"\u3072\u3068\u3064\u5C4B\u6839\u306E\u4E0B2",
	  "2-u9tlzr9756bt3uc0v" },
	{ "P", U"Maji\u3067Koi\u3059\u308B5\u79D2\u524D",
	  "MajiKoi5-783gue6qz075azm5e" },
	{ "Q", U"\u30D1\u30D5\u30A3\u30FCde\u30EB\u30F3\u30D0",
	  "de-jg4avhby1noc0d" },
	{ "R", U"\u305D\u306E\u30B9\u30D4\u30FC\u30C9\u3067",
	  "d9juau41awczczp" },
	{ "S", U"-> $1.00 <-",
	  "-> $1.00 <--" },
};

template <typename T>
code error_code(const idni::diagnostics::result<T>& r) {
	return r.report().first_error_code();
}

} // namespace

TEST_SUITE("punycode") {

	TEST_CASE("each sample of RFC 3492 section 7.1 decodes") {
		for (const auto& s : samples) {
			CAPTURE(s.name);
			auto r = punycode::decode(s.ascii);
			REQUIRE(r.has_value());
			CHECK(r.value() == s.label);
		}
	}

	TEST_CASE("each sample of RFC 3492 section 7.1 encodes") {
		for (const auto& s : samples) {
			CAPTURE(s.name);
			auto r = punycode::encode(s.label);
			REQUIRE(r.has_value());
			// Sample I has an upper case digit for the mixed-case
			// annotation of RFC 3492 appendix A. The encoder writes each
			// digit in lower case.
			if (s.name == "I")
				CHECK(r.value() == "b1abfaaepdrnnbgefbadotcwatmq2g4l");
			else CHECK(r.value() == s.ascii);
		}
	}

	TEST_CASE("a digit of either case has the same value") {
		auto lower = punycode::decode("b1abfaaepdrnnbgefbadotcwatmq2g4l");
		auto upper = punycode::decode("B1ABFAAEPDRNNBGEFBADOTCWATMQ2G4L");
		REQUIRE(lower.has_value());
		REQUIRE(upper.has_value());
		CHECK(lower.value() == upper.value());
	}

	TEST_CASE("an empty label") {
		auto e = punycode::encode(U"");
		REQUIRE(e.has_value());
		CHECK(e.value().empty());
		auto d = punycode::decode("");
		REQUIRE(d.has_value());
		CHECK(d.value().empty());
	}

	TEST_CASE("a label with only basic code points") {
		auto e = punycode::encode(U"abc-1");
		REQUIRE(e.has_value());
		CHECK(e.value() == "abc-1-");
		auto d = punycode::decode("abc-1-");
		REQUIRE(d.has_value());
		CHECK(d.value() == U"abc-1");
	}

	TEST_CASE("a decode of an invalid digit") {
		for (std::string_view text : { "a-b!c", "egbpdaj6bu4bxf_ehfvwxn",
			"a-\xC3\xA9", "-" })
		{
			CAPTURE(text);
			auto r = punycode::decode(text);
			CHECK_FALSE(r.has_value());
			CHECK(error_code(r) == code::invalid_argument);
		}
	}

	TEST_CASE("a decode of a number without its last digit") {
		auto r = punycode::decode("a-9");
		CHECK_FALSE(r.has_value());
		CHECK(error_code(r) == code::invalid_argument);
	}

	TEST_CASE("a non-ASCII byte in the basic part") {
		auto r = punycode::decode("\xC3\xA9-a");
		CHECK_FALSE(r.has_value());
		CHECK(error_code(r) == code::invalid_argument);
	}

	TEST_CASE("a decode that overflows 32 bits") {
		for (std::string_view text : { "99999999", "a-99999999",
			"9999999999" })
		{
			CAPTURE(text);
			auto r = punycode::decode(text);
			CHECK_FALSE(r.has_value());
			CHECK(error_code(r) == code::out_of_range);
		}
	}

	TEST_CASE("a decode to a value that is no code point") {
		auto r = punycode::decode("999999a");
		CHECK_FALSE(r.has_value());
		CHECK(error_code(r) == code::invalid_argument);
	}

	TEST_CASE("an encode of a value that is no scalar value") {
		for (char32_t bad : { char32_t(0xD800), char32_t(0x110000) }) {
			CAPTURE(static_cast<uint32_t>(bad));
			const char32_t label[] = { U'a', bad };
			auto r = punycode::encode(std::u32string_view(label, 2));
			CHECK_FALSE(r.has_value());
			CHECK(error_code(r) == code::invalid_argument);
		}
	}

	TEST_CASE("an encode that overflows 32 bits") {
		// The first delta is (0x10FFFF - 128) * 4001, above 2^32.
		std::u32string label(4000, U'a');
		label.push_back(char32_t(0x10FFFF));
		auto r = punycode::encode(label);
		CHECK_FALSE(r.has_value());
		CHECK(error_code(r) == code::out_of_range);
	}
}
