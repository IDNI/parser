// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__DECIMAL_TMPL_H__
#define __IDNI__PARSER__UTILITY__DECIMAL_TMPL_H__

#include "decimal.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <system_error>

#include "../parser_strings.h"

namespace idni {

inline std::optional<decimal_parts> split_decimal(std::string_view s) {
	auto digit = [&s](size_t i) {
		return i < s.size() && s[i] >= '0' && s[i] <= '9';
	};
	decimal_parts p;
	size_t i = 0;
	if (i < s.size() && s[i] == '-') { p.neg = true; ++i; }
	const size_t int_at = i;
	while (digit(i)) ++i;
	p.integral = s.substr(int_at, i - int_at);
	if (p.integral.empty()) return std::nullopt;
	if (i < s.size() && s[i] == '.') {
		const size_t at = ++i;
		while (digit(i)) ++i;
		p.fraction = s.substr(at, i - at);
	}
	if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
		const bool neg = ++i < s.size() && s[i] == '-';
		if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
		if (!digit(i)) return std::nullopt;
		// a saturated exponent still tells a tiny value from a huge one
		for (; digit(i); ++i)
			p.exp10 = std::min<int64_t>(p.exp10 * 10 + (s[i] - '0'),
				1000000);
		if (neg) p.exp10 = -p.exp10;
	}
	if (i != s.size()) return std::nullopt;
	return p;
}

inline bool number_below_one(std::string_view s) {
	const auto p = split_decimal(s);
	if (!p) return false;
	// the decimal exponent of the first nonzero digit
	int64_t lead = 0;
	if (size_t nz = p->integral.find_first_not_of('0');
			nz != std::string_view::npos)
		lead = static_cast<int64_t>(p->integral.size() - nz) - 1;
	else if (size_t nz = p->fraction.find_first_not_of('0');
			nz != std::string_view::npos)
		lead = -static_cast<int64_t>(nz) - 1;
	else return false;
	return lead + p->exp10 < 0;
}

namespace detail {

#ifdef IDNI_FROM_CHARS_DOUBLE
inline double_text parse_double_chars(std::string_view s, double& d) {
	// from_chars reads inf and nan, and the stream reads a leading '+'
	if (!split_decimal(s)) return double_text::no_number;
	auto fc = std::from_chars(s.data(), s.data() + s.size(), d);
	if (fc.ptr != s.data() + s.size()) return double_text::no_number;
	if (fc.ec == std::errc{}) return double_text::value;
	if (fc.ec != std::errc::result_out_of_range) return double_text::no_number;
	// from_chars gives out_of_range only below half the smallest subnormal
	// or above the largest double
	if (!number_below_one(s)) return double_text::too_large;
	d = 0;
	return double_text::value;
}
#endif

inline double_text parse_double_stream(std::string_view s, double& d) {
	if (!split_decimal(s)) return double_text::no_number;
	std::istringstream is{ std::string(s) };
	is.imbue(std::locale::classic());
	// from_chars refuses leading whitespace, and this path must agree
	is >> std::noskipws >> d;
	const bool failed = is.fail();
	is.clear();
	if (is.peek() != std::char_traits<char>::eof())
		return double_text::no_number;
	if (!failed) return double_text::value;
	// libc++ fails on ERANGE of strtod and keeps its value: a subnormal,
	// or 0 below the smallest subnormal
	if (number_below_one(s)) return double_text::value;
	return double_text::too_large;
}

} // namespace detail

// strtod would read the decimal point of the current locale, and the write
// side uses to_chars, so both directions must ignore it.
inline double_text parse_double(std::string_view s, double& d) {
#ifdef IDNI_FROM_CHARS_DOUBLE
	return detail::parse_double_chars(s, d);
#else
	return detail::parse_double_stream(s, d);
#endif
}

namespace detail {

inline std::optional<std::string_view> broken_decimal_rule(
	std::string_view text, bool sign, decimal_form form)
{
	using rule = parser_strings::decimal_rule;
	const bool xsd = form == decimal_form::xsd;
	const bool negative = (sign || xsd) && text.starts_with('-');
	const bool skip = negative || (xsd && text.starts_with('+'));
	const std::string_view digits = skip ? text.substr(1) : text;
	if (digits.empty()) return rule::empty;
	for (char c : digits)
		if (c < '0' || c > '9') return rule::not_digit;
	if (xsd) return std::nullopt;
	if (digits[0] == '0' && digits.size() > 1) return rule::leading_zero;
	if (negative && digits == "0") return rule::negative_zero;
	return std::nullopt;
}

inline std::string shown_decimal_text(std::string_view text) {
	std::string shown(text.substr(0, 32));
	if (text.size() > 32) shown += "...";
	return shown;
}

} // namespace detail

inline diagnostics::result<void> check_decimal_text(std::string_view text,
	bool sign, decimal_form form)
{
	using label = parser_strings::label;
	diagnostics::result<void> r;
	if (auto broken = detail::broken_decimal_rule(text, sign, form))
		return r.with_error(diagnostics::code::invalid_argument,
			parser_strings::messages::decimal_text,
			{ { label::rule, *broken },
			  { label::value, detail::shown_decimal_text(text) } });
	return r;
}

template <std::integral T>
	requires (!std::is_same_v<T, bool>)
diagnostics::result<T> parse_decimal(std::string_view text, T lowest,
	T highest, decimal_form form)
{
	using label = parser_strings::label;
	using rule = parser_strings::decimal_rule;
	diagnostics::result<T> r;
	if (lowest > highest)
		return r.with_error(diagnostics::code::invalid_argument,
			parser_strings::messages::decimal_limits,
			{ { label::value, detail::shown_decimal_text(text) } });
	if (!r.merge_ok(check_decimal_text(text, std::is_signed_v<T>, form)))
		return r;
	auto out_of_range = [&](std::string_view broken) {
		return r.with_error(diagnostics::code::out_of_range,
			parser_strings::messages::decimal_range,
			{ { label::rule, broken },
			  { label::value, detail::shown_decimal_text(text) } });
	};
	using U = std::make_unsigned_t<T>;
	const bool negative = text.starts_with('-');
	std::string_view digits = text;
	if (negative || text.starts_with('+')) digits.remove_prefix(1);
	digits.remove_prefix(std::min(digits.find_first_not_of('0'),
		digits.size()));
	U u{};
	const char* e = digits.data() + digits.size();
	auto fc = std::from_chars(digits.data(), e, u);
	// the syntax check leaves no other error, so this is a value too far
	if (!digits.empty() && (fc.ec != std::errc{} || fc.ptr != e))
		return out_of_range(negative
			? rule::below_lowest : rule::above_highest);
	T v{};
	if (!negative) {
		if (u > static_cast<U>(std::numeric_limits<T>::max()))
			return out_of_range(rule::above_highest);
		v = static_cast<T>(u);
	} else if constexpr (std::is_unsigned_v<T>) {
		if (u != 0) return out_of_range(rule::below_lowest);
	} else {
		constexpr U magnitude_of_lowest = static_cast<U>(
			static_cast<U>(std::numeric_limits<T>::max()) + 1u);
		if (u > magnitude_of_lowest)
			return out_of_range(rule::below_lowest);
		v = static_cast<T>(static_cast<U>(U{0} - u));
	}
	if (v < lowest) return out_of_range(rule::below_lowest);
	if (v > highest) return out_of_range(rule::above_highest);
	return r.with_value(v);
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__DECIMAL_TMPL_H__
