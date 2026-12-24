// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/python_charclasses.h"
#include "utility/unicode_properties.h"
#include "utility/bidi_class.h"
#include "utility/idna_mapping.h"
#include "utility/joining_type.h"

#include <string>
#include <string_view>
#include <utility>

using namespace idni::charclasses::unicode;
namespace python = idni::charclasses::python;

#ifndef TAU_PARSER_TEST_UNICODE_VERSION
#define TAU_PARSER_TEST_UNICODE_VERSION "17.0.0"
#endif

static constexpr std::string_view expected_unicode_version() {
	return TAU_PARSER_TEST_UNICODE_VERSION;
}

// The expected values come from the Unicode Character Database. Python
// unicodedata and the str methods give the same values for these points.
TEST_SUITE("unicode properties") {

	TEST_CASE("the selected Unicode table version is reported") {
		CHECK(std::string_view(tables::unicode_version)
			== expected_unicode_version());
	}

	TEST_CASE("code points that differ between Unicode 16.0.0 and 17.0.0") {
		const auto version = expected_unicode_version();
		if (version == "17.0.0") {
			CHECK(is_letter(0x088F));
			CHECK(python::isalpha(0x088F));
			CHECK(decimal_digit_value(0x11DE0) == 0);
			CHECK(has_digit_value(0x11DE0));
			CHECK(has_numeric_value(0x11DE0));
			return;
		}
		if (version == "16.0.0") {
			CHECK_FALSE(is_letter(0x088F));
			CHECK_FALSE(python::isalpha(0x088F));
			CHECK_FALSE(decimal_digit_value(0x11DE0).has_value());
			CHECK_FALSE(has_digit_value(0x11DE0));
			CHECK_FALSE(has_numeric_value(0x11DE0));
			return;
		}
		FAIL_CHECK("unsupported TAU_PARSER_TEST_UNICODE_VERSION");
	}

	TEST_CASE("decimal_digit_value") {
		CHECK(decimal_digit_value(U'0') == 0);
		CHECK(decimal_digit_value(U'9') == 9);
		CHECK(decimal_digit_value(0xFF11) == 1);
		CHECK(decimal_digit_value(0x0661) == 1);
		CHECK(decimal_digit_value(0x0669) == 9);
		CHECK_FALSE(decimal_digit_value(0x00B2).has_value());
		CHECK_FALSE(decimal_digit_value(0x2460).has_value());
		CHECK_FALSE(decimal_digit_value(0x2160).has_value());
		CHECK_FALSE(decimal_digit_value(U'a').has_value());
		CHECK_FALSE(decimal_digit_value(0x0007).has_value());
		CHECK_FALSE(decimal_digit_value(0x110000).has_value());
	}

	TEST_CASE("has_digit_value") {
		for (char32_t cp : { U'1', char32_t{ 0xFF11 }, char32_t{ 0x0661 },
				char32_t{ 0x00B2 }, char32_t{ 0x2460 },
				char32_t{ 0x1369 }, char32_t{ 0x10A40 } })
		{
			CAPTURE(static_cast<uint32_t>(cp));
			CHECK(has_digit_value(cp));
		}
		for (char32_t cp : { U'a', U' ', char32_t{ 0x2160 },
				char32_t{ 0x2028 }, char32_t{ 0x0007 },
				char32_t{ 0xD800 }, char32_t{ 0x110000 } })
		{
			CAPTURE(static_cast<uint32_t>(cp));
			CHECK_FALSE(has_digit_value(cp));
		}
	}

	TEST_CASE("python::isspace") {
		for (char32_t cp : { U' ', U'\t', U'\n', char32_t{ 0x001C },
				char32_t{ 0x001F }, char32_t{ 0x0085 },
				char32_t{ 0x00A0 }, char32_t{ 0x2028 },
				char32_t{ 0x2029 }, char32_t{ 0x3000 } })
		{
			CAPTURE(static_cast<uint32_t>(cp));
			CHECK(python::isspace(cp));
		}
		for (char32_t cp : { U'a', U'1', char32_t{ 0x0007 },
				char32_t{ 0x200B }, char32_t{ 0xFF11 },
				char32_t{ 0x110000 } })
		{
			CAPTURE(static_cast<uint32_t>(cp));
			CHECK_FALSE(python::isspace(cp));
		}
	}

	TEST_CASE("python::isprintable") {
		for (char32_t cp : { U' ', U'a', U'~', char32_t{ 0x00B2 },
				char32_t{ 0x0130 }, char32_t{ 0xFF11 },
				char32_t{ 0x1F600 } })
		{
			CAPTURE(static_cast<uint32_t>(cp));
			CHECK(python::isprintable(cp));
		}
		for (char32_t cp : { char32_t{ 0x0007 }, char32_t{ 0x007F },
				char32_t{ 0x00A0 }, char32_t{ 0x00AD },
				char32_t{ 0x2028 }, char32_t{ 0x2029 },
				char32_t{ 0x3000 }, char32_t{ 0xD800 },
				char32_t{ 0xE000 }, char32_t{ 0x0378 },
				char32_t{ 0x110000 } })
		{
			CAPTURE(static_cast<uint32_t>(cp));
			CHECK_FALSE(python::isprintable(cp));
		}
	}

	TEST_CASE("python str classes") {
		CHECK(python::isdecimal(0x0661));
		CHECK_FALSE(python::isdecimal(0x00B2));
		CHECK(python::isdigit(0x00B2));
		CHECK_FALSE(python::isdigit(0x00BD));
		CHECK(python::isnumeric(0x00BD));
		CHECK_FALSE(python::isnumeric(U'a'));
		CHECK(python::isalpha(0x02B0));
		CHECK_FALSE(python::isalpha(0x0903));
		CHECK(python::isalnum(0x00BD));
		CHECK(python::isalnum(U'A'));
		CHECK_FALSE(python::isalnum(U'_'));
		CHECK_FALSE(python::isalnum(0x110000));
		std::u32string out;
		python::lower(U"\u0391\u03A3", out);
		CHECK(out == U"\u03B1\u03C2");
	}

	TEST_CASE("to_lower") {
		CHECK(to_lower(U'A') == U'a');
		CHECK(to_lower(U'a') == U'a');
		CHECK(to_lower(0x0130) == 0x0069);
		CHECK(to_lower(0x2160) == 0x2170);
		CHECK(to_lower(0x0410) == 0x0430);
		CHECK(to_lower(0x10400) == 0x10428);
		CHECK(to_lower(0xFF11) == 0xFF11);
		CHECK(to_lower(0x0007) == 0x0007);
		CHECK(to_lower(0x110000) == 0x110000);
	}

	TEST_CASE("to_lower_full") {
		std::u32string out;
		to_lower_full(0x0130, out);
		CHECK(out == std::u32string{ 0x0069, 0x0307 });
		to_lower_full(U'A', out);
		CHECK(out == std::u32string{ 0x0069, 0x0307, U'a' });
		std::u32string one;
		to_lower_full(0x00DF, one);
		CHECK(one == std::u32string{ 0x00DF });
		one.clear();
		to_lower_full(0x03A3, one);
		CHECK(one == std::u32string{ 0x03C3 });
	}

	// The expected strings come from Python str.lower and str.upper.
	TEST_CASE("python::lower and python::upper of UTF-8 text") {
		const struct { std::string_view in, lower, upper; } cases[] = {
			{ "\xC3\x9F", "\xC3\x9F", "SS" },
			// ΟΔΟΣ, the last sigma is U+03C2 in the lowercase
			{ "\xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3",
				"\xCE\xBF\xCE\xB4\xCE\xBF\xCF\x82",
				"\xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3" },
			// U+0130 gives i U+0307
			{ "\xC4\xB0", "i\xCC\x87", "\xC4\xB0" },
			{ "AbC-1", "abc-1", "ABC-1" },
			{ "", "", "" },
		};
		for (const auto& c : cases) {
			CAPTURE(c.in);
			const auto lo = python::lower(c.in);
			const auto up = python::upper(c.in);
			REQUIRE(lo.has_value());
			REQUIRE(up.has_value());
			CHECK(lo.value() == c.lower);
			CHECK(up.value() == c.upper);
		}
		std::u32string out;
		python::upper(U"a\u00DF", out);
		CHECK(out == U"ASS");
	}

	TEST_CASE("python::lower of invalid UTF-8 is invalid_utf8") {
		using idni::diagnostics::code;
		using idni::parser_strings::label;
		for (const auto& r : { python::lower("ab\xFF" "c"),
				python::upper("ab\xFF" "c") })
		{
			CHECK_FALSE(r.has_value());
			CHECK(r.report().first_error_code() == code::invalid_utf8);
			CHECK(r.report().error_attr(label::offset) == 2);
		}
		CHECK(python::upper("\xC3").report().first_error_code()
			== code::invalid_utf8);
	}

	TEST_CASE("to_upper") {
		CHECK(to_upper(U'a') == U'A');
		CHECK(to_upper(U'A') == U'A');
		CHECK(to_upper(0x01C5) == 0x01C4);
		CHECK(to_upper(0x00E9) == 0x00C9);
		CHECK(to_upper(0x00DF) == 0x00DF);
		CHECK(to_upper(U'1') == U'1');
		CHECK(to_upper(0x110000) == 0x110000);
	}

	// The expected strings come from Python str.upper.
	TEST_CASE("to_upper_full") {
		const std::pair<char32_t, std::u32string> cases[] = {
			{ U'a', U"A" },
			{ 0x00DF, U"SS" },
			{ 0xFB01, U"FI" },
			{ 0x0149, U"\u02BCN" },
			{ 0x01C5, U"\u01C4" },
			{ 0x0390, U"\u0399\u0308\u0301" },
			{ U'1', U"1" },
		};
		for (const auto& [cp, expected] : cases) {
			CAPTURE(static_cast<uint32_t>(cp));
			std::u32string out;
			to_upper_full(cp, out);
			CHECK(out == expected);
		}
		std::u32string text;
		to_upper_full(U"a\u00DF\uFB01!", text);
		CHECK(text == U"ASSFI!");
	}

	TEST_CASE("is_letter and has_numeric_value") {
		// a code point, Python str.isalpha and str.isnumeric of it
		const struct { char32_t cp; bool letter, numeric_value; } cases[] = {
			{ U'A', true, false }, { 0x02B0, true, false },
			{ 0x4E94, true, true }, { 0x0903, false, false },
			{ 0x0300, false, false }, { 0x2160, false, true },
			{ 0x16EE, false, true }, { 0x3007, false, true },
			{ 0x00BD, false, true }, { 0x00B2, false, true },
			{ 0x0661, false, true }, { 0x1F100, false, true },
			{ U'_', false, false }, { U' ', false, false },
			{ 0x110000, false, false },
		};
		for (const auto& c : cases) {
			CAPTURE(static_cast<uint32_t>(c.cp));
			CHECK(is_letter(c.cp) == c.letter);
			CHECK(has_numeric_value(c.cp) == c.numeric_value);
		}
	}

	TEST_CASE("is_cased and is_case_ignorable") {
		CHECK(is_cased(U'A'));
		CHECK(is_cased(0x03A3));
		CHECK(is_cased(0x02B0));
		CHECK_FALSE(is_cased(U'1'));
		CHECK_FALSE(is_cased(U'.'));
		CHECK(is_case_ignorable(U'\''));
		CHECK(is_case_ignorable(U'.'));
		CHECK(is_case_ignorable(0x0301));
		CHECK(is_case_ignorable(0x00AD));
		CHECK(is_case_ignorable(0x02B0));
		CHECK_FALSE(is_case_ignorable(U'A'));
		CHECK_FALSE(is_case_ignorable(U' '));
	}

	// DerivedCoreProperties.txt of 16.0.0 and 17.0.0 has the lines
	// "037A ; ID_Start", "4E00..A014 ; XID_Start" and
	// "0300..036F ; XID_Continue".
	TEST_CASE("is_mark") {
		CHECK(is_mark(0x0300));  // Mn
		CHECK(is_mark(0x0903));  // Mc
		CHECK(is_mark(0x20DD));  // Me
		CHECK_FALSE(is_mark(U'a'));
		CHECK_FALSE(is_mark(0x200C));
		CHECK_FALSE(is_mark(0x110000));
	}

	TEST_CASE("is_xid_start and is_xid_continue") {
		struct xid_case { char32_t cp; bool start, cont; };
		const xid_case cases[] = {
			{ U'A', true, true }, { U'z', true, true },
			{ U'_', false, true }, { U'0', false, true },
			{ 0x00B7, false, true }, { 0x037A, false, false },
			{ 0x4E00, true, true }, { 0xA014, true, true },
			{ 0x0300, false, true }, { 0x036F, false, true },
			{ 0x02FF, false, false }, { U' ', false, false },
			{ U'$', false, false }, { 0x110000, false, false },
		};
		for (const auto& c : cases) {
			CAPTURE(static_cast<uint32_t>(c.cp));
			CHECK(is_xid_start(c.cp) == c.start);
			CHECK(is_xid_continue(c.cp) == c.cont);
		}
		const auto version = expected_unicode_version();
		if (version == "17.0.0") CHECK(is_xid_start(0x10940));
		else if (version == "16.0.0") CHECK_FALSE(is_xid_start(0x10940));
		else FAIL_CHECK("unsupported TAU_PARSER_TEST_UNICODE_VERSION");
	}

	// The expected strings come from Python str.lower.
	TEST_CASE("to_lower_full of a text has the final sigma") {
		const std::pair<std::u32string, std::u32string> cases[] = {
			{ U"\u039F\u0394\u039F\u03A3", U"\u03BF\u03B4\u03BF\u03C2" },
			{ U"\u03A3", U"\u03C3" },
			{ U"\u0391\u03A3.", U"\u03B1\u03C2." },
			{ U"\u0391\u03A3 \u0392", U"\u03B1\u03C2 \u03B2" },
			{ U"\u03A3.", U"\u03C3." },
			{ U"\u0130", U"\u0069\u0307" },
			{ U"\u0391\u0301\u03A3", U"\u03B1\u0301\u03C2" },
			{ U"\u0391'\u03A3", U"\u03B1'\u03C2" },
			{ U"\u0391\u03A3\u0301\u0392", U"\u03B1\u03C3\u0301\u03B2" },
			{ U"\u0391\u03A3\u0301", U"\u03B1\u03C2\u0301" },
			{ U"\u0391\u03A3\u0391", U"\u03B1\u03C3\u03B1" },
			{ U"\u0391\u03A31", U"\u03B1\u03C21" },
			{ U"1\u03A3", U"1\u03C3" },
			{ U"\u0391\u03A3\u03A3", U"\u03B1\u03C3\u03C2" },
			{ U"\u0391\u03A3\u00AD\u0392", U"\u03B1\u03C3\u00AD\u03B2" },
			{ U"ABC", U"abc" },
			{ U"", U"" },
		};
		for (const auto& [text, lower] : cases) {
			CAPTURE(text.size());
			std::u32string out;
			to_lower_full(std::u32string_view(text), out);
			CHECK(out == lower);
		}
		std::u32string out = U"x";
		to_lower_full(U"\u0391\u03A3", out);
		CHECK(out == U"x\u03B1\u03C2");
	}
}

// The expected classes come from extracted/DerivedBidiClass.txt.
TEST_SUITE("bidi class") {

	TEST_CASE("the bidi table has the selected version") {
		CHECK(std::string_view(tables::bidi_unicode_version)
			== expected_unicode_version());
	}

	TEST_CASE("one code point of each class") {
		const std::pair<char32_t, bidi_class> cases[] = {
			{ 0x0041, bidi_class::L },   { 0x05D0, bidi_class::R },
			{ 0x0627, bidi_class::AL },  { 0x0030, bidi_class::EN },
			{ 0x002B, bidi_class::ES },  { 0x0023, bidi_class::ET },
			{ 0x0660, bidi_class::AN },  { 0x002C, bidi_class::CS },
			{ 0x0300, bidi_class::NSM }, { 0x00AD, bidi_class::BN },
			{ 0x000A, bidi_class::B },   { 0x2029, bidi_class::B },
			{ 0x0009, bidi_class::S },   { 0x0020, bidi_class::WS },
			{ 0x0021, bidi_class::ON },  { 0x202A, bidi_class::LRE },
			{ 0x202D, bidi_class::LRO }, { 0x202B, bidi_class::RLE },
			{ 0x202E, bidi_class::RLO }, { 0x202C, bidi_class::PDF },
			{ 0x2066, bidi_class::LRI }, { 0x2067, bidi_class::RLI },
			{ 0x2068, bidi_class::FSI }, { 0x2069, bidi_class::PDI },
		};
		for (const auto& [cp, cls] : cases) {
			CAPTURE(static_cast<uint32_t>(cp));
			CHECK(bidi_class_of(cp) == cls);
		}
	}

	TEST_CASE("an unassigned code point takes the default of its block") {
		// no data line: the @missing line of the block gives the class
		CHECK(bidi_class_of(0x05FF) == bidi_class::R);
		CHECK(bidi_class_of(0x07BF) == bidi_class::AL);
		CHECK(bidi_class_of(0x20CF) == bidi_class::ET);
		CHECK(bidi_class_of(0x1EFFF) == bidi_class::R);
		CHECK(bidi_class_of(0x0378) == bidi_class::L);
	}

	TEST_CASE("the ends of the code space") {
		CHECK(bidi_class_of(0x0000) == bidi_class::BN);
		CHECK(bidi_class_of(0x10FFFF) == bidi_class::BN);
		CHECK(bidi_class_of(0xFDD0) == bidi_class::BN);
		CHECK(bidi_class_of(0x110000) == bidi_class::L);
		CHECK(bidi_class_of(0xFFFFFFFF) == bidi_class::L);
	}

	TEST_CASE("code points whose class differs between 16.0.0 and 17.0.0") {
		const auto version = expected_unicode_version();
		if (version == "17.0.0") {
			CHECK(bidi_class_of(0x1ACF) == bidi_class::NSM);
			CHECK(bidi_class_of(0x2B96) == bidi_class::ON);
			return;
		}
		if (version == "16.0.0") {
			CHECK(bidi_class_of(0x1ACF) == bidi_class::L);
			CHECK(bidi_class_of(0x2B96) == bidi_class::L);
			return;
		}
		FAIL_CHECK("unsupported TAU_PARSER_TEST_UNICODE_VERSION");
	}
}

// The expected types come from extracted/DerivedJoiningType.txt.
TEST_SUITE("joining type") {

	TEST_CASE("the joining table has the selected version") {
		CHECK(std::string_view(tables::joining_unicode_version)
			== expected_unicode_version());
	}

	TEST_CASE("one code point of each type") {
		const std::pair<char32_t, joining_type> cases[] = {
			{ 0x200D, joining_type::C }, { 0x0640, joining_type::C },
			{ 0x0628, joining_type::D }, { 0xA872, joining_type::L },
			{ 0x0627, joining_type::R }, { 0x0300, joining_type::T },
			{ 0x00AD, joining_type::T }, { 0x0041, joining_type::U },
			{ 0x200C, joining_type::U },
		};
		for (const auto& [cp, type] : cases) {
			CAPTURE(static_cast<uint32_t>(cp));
			CHECK(joining_type_of(cp) == type);
		}
	}

	TEST_CASE("the ends of the code space") {
		CHECK(joining_type_of(0x0000) == joining_type::U);
		CHECK(joining_type_of(0x10FFFF) == joining_type::U);
		CHECK(joining_type_of(0x110000) == joining_type::U);
		CHECK(joining_type_of(0xFFFFFFFF) == joining_type::U);
	}

	TEST_CASE("code points whose type differs between 16.0.0 and 17.0.0") {
		const auto version = expected_unicode_version();
		if (version == "17.0.0") {
			CHECK(joining_type_of(0x088F) == joining_type::D);
			CHECK(joining_type_of(0x1ACF) == joining_type::T);
			return;
		}
		if (version == "16.0.0") {
			CHECK(joining_type_of(0x088F) == joining_type::U);
			CHECK(joining_type_of(0x1ACF) == joining_type::U);
			return;
		}
		FAIL_CHECK("unsupported TAU_PARSER_TEST_UNICODE_VERSION");
	}
}

// The expected lines come from IdnaMappingTable.txt of UTS #46.
TEST_SUITE("idna mapping") {

	static void check_idna(char32_t cp, idna_status status,
		std::u32string_view mapping)
	{
		CAPTURE(static_cast<uint32_t>(cp));
		const auto got = idna_mapping_of(cp);
		CHECK(got.status == status);
		CHECK(got.mapping == mapping);
	}

	TEST_CASE("the idna table has the selected version") {
		CHECK(std::string_view(tables::idna_unicode_version)
			== expected_unicode_version());
	}

	TEST_CASE("valid code points have no mapping") {
		check_idna(U'a', idna_status::valid, U"");
		check_idna(U'-', idna_status::valid, U"");
		check_idna(0x0000, idna_status::valid, U"");
		check_idna(0x0640, idna_status::valid, U"");
	}

	TEST_CASE("mapped code points") {
		check_idna(U'A', idna_status::mapped, U"a");
		check_idna(0x00A0, idna_status::mapped, U" ");
		check_idna(0x0130, idna_status::mapped, U"i\u0307");
		check_idna(0x2163, idna_status::mapped, U"iv");
		check_idna(0x3002, idna_status::mapped, U".");
		check_idna(0xFF0E, idna_status::mapped, U".");
		check_idna(0x1E900, idna_status::mapped, U"\U0001E922");
	}

	TEST_CASE("the longest mapping") {
		check_idna(0xFDFA, idna_status::mapped,
			U"\u0635\u0644\u0649 \u0627\u0644\u0644\u0647 "
			U"\u0639\u0644\u064A\u0647 \u0648\u0633\u0644\u0645");
	}

	TEST_CASE("deviation code points") {
		check_idna(0x00DF, idna_status::deviation, U"ss");
		check_idna(0x03C2, idna_status::deviation, U"\u03C3");
		check_idna(0x200C, idna_status::deviation, U"");
		check_idna(0x200D, idna_status::deviation, U"");
	}

	TEST_CASE("ignored code points") {
		check_idna(0x00AD, idna_status::ignored, U"");
		check_idna(0x200B, idna_status::ignored, U"");
	}

	TEST_CASE("disallowed code points") {
		check_idna(0x0378, idna_status::disallowed, U"");
		check_idna(0x2488, idna_status::disallowed, U"");
		check_idna(0xD800, idna_status::disallowed, U"");
		check_idna(0xE000, idna_status::disallowed, U"");
		check_idna(0x10FFFF, idna_status::disallowed, U"");
		check_idna(0x110000, idna_status::disallowed, U"");
		check_idna(0xFFFFFFFF, idna_status::disallowed, U"");
	}

	TEST_CASE("code points whose status differs between 16.0.0 and 17.0.0") {
		const auto version = expected_unicode_version();
		if (version == "17.0.0") {
			check_idna(0x088F, idna_status::valid, U"");
			check_idna(0xA7CE, idna_status::mapped, U"\uA7CF");
			return;
		}
		if (version == "16.0.0") {
			check_idna(0x088F, idna_status::disallowed, U"");
			check_idna(0xA7CE, idna_status::disallowed, U"");
			return;
		}
		FAIL_CHECK("unsupported TAU_PARSER_TEST_UNICODE_VERSION");
	}
}
