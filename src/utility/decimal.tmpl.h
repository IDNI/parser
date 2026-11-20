// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__DECIMAL_TMPL_H__
#define __IDNI__PARSER__UTILITY__DECIMAL_TMPL_H__

#include "decimal.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <system_error>

#include "../parser_strings.h"

namespace idni {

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
