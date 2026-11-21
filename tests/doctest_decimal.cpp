// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "utility/decimal.h"
#include "parser_strings.h"

using namespace idni;
using diagnostics::code;
using label = parser_strings::label;
using rule = parser_strings::decimal_rule;

namespace {

template <typename R>
void check_error(const R& r, code c, std::string_view broken,
	std::string_view text)
{
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == c);
	CHECK(r.report().error_text_attr(label::rule).value_or("") == broken);
	CHECK(r.report().error_text_attr(label::value).value_or("") == text);
}

template <typename T>
diagnostics::result<T> full(std::string_view text) {
	return parse_decimal<T>(text, std::numeric_limits<T>::min(),
		std::numeric_limits<T>::max());
}

template <typename T>
diagnostics::result<T> full_xsd(std::string_view text) {
	return parse_decimal<T>(text, std::numeric_limits<T>::min(),
		std::numeric_limits<T>::max(), decimal_form::xsd);
}

using double_reader = double_text (*)(std::string_view, double&);

// Each path of parse_double() gives @p want for @p text, and the value
// @p value with its sign. The stream path compiles with each library.
void check_double(std::string_view text, double_text want,
	double value = 0)
{
	std::vector<std::pair<std::string, double_reader>> paths{
		{ "stream", detail::parse_double_stream },
		{ "parse_double", parse_double } };
#ifdef IDNI_FROM_CHARS_DOUBLE
	paths.emplace_back("from_chars", detail::parse_double_chars);
#endif
	for (const auto& [name, read] : paths) {
		const std::string row = std::string(text) + " on " + name;
		INFO(row);
		double d = 1;
		CHECK(read(text, d) == want);
		if (want != double_text::value) continue;
		CHECK(d == value);
		CHECK(std::signbit(d) == std::signbit(value));
	}
}

} // namespace

TEST_SUITE("decimal") {

TEST_CASE("parse_double gives one result on each path") {
	check_double("12.5", double_text::value, 12.5);
	check_double("-0", double_text::value, -0.0);
	check_double("1e-310", double_text::value, 1e-310);
	check_double("1e-400", double_text::value, 0);
	check_double("1e400", double_text::too_large);
	check_double("-1e400", double_text::too_large);
	check_double("1x", double_text::no_number);
	check_double("12.5 ", double_text::no_number);
	check_double("", double_text::no_number);
	check_double(" 1", double_text::no_number);
	check_double("+1", double_text::no_number);
	check_double("inf", double_text::no_number);
	check_double("nan", double_text::no_number);
}

TEST_CASE("check_decimal_text accepts canonical text of any length") {
	const std::string big = "1" + std::string(100, '0');
	for (std::string_view t : std::vector<std::string_view>{ "0", "7",
		"10", "1234567890", big })
	{
		CAPTURE(t);
		CHECK(check_decimal_text(t, false).has_value());
		CHECK(check_decimal_text(t, true).has_value());
	}
	for (std::string_view t : { "-1", "-10" }) {
		CAPTURE(t);
		CHECK(check_decimal_text(t, true).has_value());
	}
}

TEST_CASE("check_decimal_text names each broken rule") {
	const std::vector<std::pair<std::string_view, std::string_view>> rows =
	{
		{ "", rule::empty }, { "-", rule::empty },
		{ "a", rule::not_digit }, { "1a", rule::not_digit },
		{ " 1", rule::not_digit }, { "1 ", rule::not_digit },
		{ "+1", rule::not_digit }, { "--1", rule::not_digit },
		{ "1.0", rule::not_digit }, { "0x1", rule::not_digit },
		{ std::string_view("1\0" "2", 3), rule::not_digit },
		{ "00", rule::leading_zero }, { "01", rule::leading_zero },
		{ "-01", rule::leading_zero }, { "-0", rule::negative_zero },
	};
	for (const auto& [t, broken] : rows) {
		CAPTURE(t);
		check_error(check_decimal_text(t, true), code::invalid_argument,
			broken, t);
	}
	// no sign for an unsigned text
	check_error(check_decimal_text("-1", false), code::invalid_argument,
		rule::not_digit, "-1");
	check_error(check_decimal_text("-0", false), code::invalid_argument,
		rule::not_digit, "-0");
}

TEST_CASE("the label value is cut at 32 characters") {
	const std::string t = std::string(40, '1') + "x";
	check_error(check_decimal_text(t, false), code::invalid_argument,
		rule::not_digit, std::string(32, '1') + "...");
	const std::string exact(32, '1');
	check_error(parse_decimal<uint8_t>(exact, 0, 255), code::out_of_range,
		rule::above_highest, exact);
}

TEST_CASE("parse_decimal reads both ends of each type") {
	CHECK(full<int8_t>("-128").value() == -128);
	CHECK(full<int8_t>("127").value() == 127);
	CHECK(full<int8_t>("0").value() == 0);
	CHECK(full<uint8_t>("0").value() == 0);
	CHECK(full<uint8_t>("255").value() == 255);
	CHECK(full<int64_t>("-9223372036854775808").value()
		== std::numeric_limits<int64_t>::min());
	CHECK(full<int64_t>("9223372036854775807").value()
		== std::numeric_limits<int64_t>::max());
	CHECK(full<uint64_t>("0").value() == 0);
	CHECK(full<uint64_t>("18446744073709551615").value()
		== std::numeric_limits<uint64_t>::max());
}

TEST_CASE("parse_decimal refuses a value one past each end") {
	check_error(full<int8_t>("-129"), code::out_of_range,
		rule::below_lowest, "-129");
	check_error(full<int8_t>("128"), code::out_of_range,
		rule::above_highest, "128");
	check_error(full<uint8_t>("256"), code::out_of_range,
		rule::above_highest, "256");
	check_error(full<int64_t>("-9223372036854775809"), code::out_of_range,
		rule::below_lowest, "-9223372036854775809");
	check_error(full<int64_t>("9223372036854775808"), code::out_of_range,
		rule::above_highest, "9223372036854775808");
	check_error(full<uint64_t>("18446744073709551616"), code::out_of_range,
		rule::above_highest, "18446744073709551616");
}

TEST_CASE("parse_decimal refuses a text longer than the type") {
	const std::string big = "1" + std::string(40, '0');
	check_error(full<uint64_t>(big), code::out_of_range,
		rule::above_highest, big.substr(0, 32) + "...");
	check_error(full<int64_t>("-" + big), code::out_of_range,
		rule::below_lowest, ("-" + big).substr(0, 32) + "...");
}

TEST_CASE("parse_decimal keeps the limits of the caller") {
	CHECK(parse_decimal<int>("1", 1, 65535).value() == 1);
	CHECK(parse_decimal<int>("65535", 1, 65535).value() == 65535);
	check_error(parse_decimal<int>("0", 1, 65535), code::out_of_range,
		rule::below_lowest, "0");
	check_error(parse_decimal<int>("65536", 1, 65535), code::out_of_range,
		rule::above_highest, "65536");
	check_error(parse_decimal<int>("-5", 0, 10), code::out_of_range,
		rule::below_lowest, "-5");
	CHECK(parse_decimal<int>("-5", -10, -1).value() == -5);
}

TEST_CASE("parse_decimal gives the syntax error before the limits") {
	check_error(full<int64_t>("007"), code::invalid_argument,
		rule::leading_zero, "007");
	check_error(full<int64_t>("-0"), code::invalid_argument,
		rule::negative_zero, "-0");
	check_error(full<uint64_t>("-1"), code::invalid_argument,
		rule::not_digit, "-1");
	check_error(full<uint64_t>(""), code::invalid_argument,
		rule::empty, "");
	check_error(full<uint8_t>("+1"), code::invalid_argument,
		rule::not_digit, "+1");
}

TEST_CASE("parse_decimal refuses a lowest value above the highest value") {
	auto r = parse_decimal<int>("5", 10, 1);
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::invalid_argument);
	CHECK(r.report().first_error_message()
		== parser_strings::messages::decimal_limits);
}


TEST_CASE("the xsd form reads a sign and leading zeros") {
	CHECK(full_xsd<int>("+100000").value() == 100000);
	CHECK(full_xsd<int>("007").value() == 7);
	CHECK(full_xsd<int>("+007").value() == 7);
	CHECK(full_xsd<int>("-007").value() == -7);
	for (std::string_view t : { "-0", "+0", "-000" }) {
		CAPTURE(t);
		CHECK(full_xsd<int>(t).value() == 0);
		CHECK(full_xsd<unsigned>(t).value() == 0u);
	}
	CHECK(full_xsd<unsigned>("+100000").value() == 100000u);
	CHECK(full_xsd<unsigned>("007").value() == 7u);
	CHECK(full_xsd<int8_t>("-128").value() == -128);
	CHECK(full_xsd<int64_t>("-9223372036854775808").value()
		== std::numeric_limits<int64_t>::min());
	CHECK(full_xsd<uint64_t>("+18446744073709551615").value()
		== std::numeric_limits<uint64_t>::max());
	for (std::string_view t : { "+1", "007", "-0", "+0", "-000" }) {
		CAPTURE(t);
		CHECK(check_decimal_text(t, false, decimal_form::xsd)
			.has_value());
		CHECK(check_decimal_text(t, true, decimal_form::xsd)
			.has_value());
	}
}

TEST_CASE("the xsd form refuses a broken text and a value too far") {
	const std::vector<std::pair<std::string_view, std::string_view>> rows =
	{
		{ "", rule::empty }, { "+", rule::empty }, { "-", rule::empty },
		{ "+-1", rule::not_digit }, { "-+1", rule::not_digit },
		{ "++1", rule::not_digit }, { " 1", rule::not_digit },
		{ "1 ", rule::not_digit }, { "1.0", rule::not_digit },
	};
	for (const auto& [t, broken] : rows) {
		CAPTURE(t);
		check_error(full_xsd<int>(t), code::invalid_argument, broken, t);
		check_error(full_xsd<unsigned>(t), code::invalid_argument,
			broken, t);
	}
	check_error(full_xsd<unsigned>("-5"), code::out_of_range,
		rule::below_lowest, "-5");
	check_error(full_xsd<unsigned>("-005"), code::out_of_range,
		rule::below_lowest, "-005");
	check_error(full_xsd<int8_t>("+128"), code::out_of_range,
		rule::above_highest, "+128");
	check_error(full_xsd<int8_t>("-0129"), code::out_of_range,
		rule::below_lowest, "-0129");
	check_error(full_xsd<uint8_t>("0256"), code::out_of_range,
		rule::above_highest, "0256");
	check_error(parse_decimal<int>("+0", 1, 10, decimal_form::xsd),
		code::out_of_range, rule::below_lowest, "+0");
}

TEST_CASE("the xsd form reads a long run of leading zeros as its value") {
	const std::string zeros(100, '0');
	CHECK(full_xsd<uint8_t>(zeros + "255").value() == 255);
	CHECK(full_xsd<int8_t>("-" + zeros + "128").value() == -128);
	CHECK(full_xsd<int>("+" + zeros).value() == 0);
	check_error(full_xsd<uint8_t>(zeros + "256"), code::out_of_range,
		rule::above_highest, zeros.substr(0, 32) + "...");
}

TEST_CASE("the canonical form still refuses the xsd text") {
	const std::vector<std::pair<std::string_view, std::string_view>> rows =
	{
		{ "+100000", rule::not_digit }, { "007", rule::leading_zero },
		{ "-0", rule::negative_zero }, { "+0", rule::not_digit },
		{ "-000", rule::leading_zero },
	};
	for (const auto& [t, broken] : rows) {
		CAPTURE(t);
		check_error(full<int>(t), code::invalid_argument, broken, t);
		check_error(parse_decimal<int>(t, -10, 10,
			decimal_form::canonical), code::invalid_argument, broken, t);
	}
	check_error(full<unsigned>("-0"), code::invalid_argument,
		rule::not_digit, "-0");
}

}
