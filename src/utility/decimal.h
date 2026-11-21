// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__DECIMAL_H__
#define __IDNI__PARSER__UTILITY__DECIMAL_H__

#include <concepts>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <version>

#include "diagnostics.h"

// libc++ ships to_chars for a double but not from_chars. A test build
// sets IDNI_NO_FROM_CHARS_DOUBLE to run the stream path as parse_double().
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L \
	&& !defined(IDNI_NO_FROM_CHARS_DOUBLE)
#define IDNI_FROM_CHARS_DOUBLE 1
#endif

namespace idni {

/// The text form of a decimal integer. xsd is the lexical form of xsd:integer
/// in XSD 1.1: one '+' or '-' for each type, leading zeros, and "-0" as 0.
/// The limits of parse_decimal refuse a negative value of an unsigned type.
enum class decimal_form { canonical, xsd };

/// Checks that @p text is a decimal integer of any length in @p form. The
/// canonical form has a '-' only when @p sign. An error has
/// code::invalid_argument, and docs/decimal.md gives its rules and labels.
diagnostics::result<void> check_decimal_text(std::string_view text,
	bool sign, decimal_form form = decimal_form::canonical);

/// The value of the decimal integer @p text, from @p lowest to @p highest,
/// with the syntax of check_decimal_text in @p form. The canonical form has
/// a sign only for a signed @p T. docs/decimal.md gives the error of each
/// limit.
template <std::integral T>
	requires (!std::is_same_v<T, bool>)
diagnostics::result<T> parse_decimal(std::string_view text, T lowest,
	T highest, decimal_form form = decimal_form::canonical);

/// The parts of a decimal number text: an optional '-', one or more digits,
/// an optional '.' with digits and an optional exponent. The value is the
/// digits of integral and fraction, times 10^(exp10 - fraction.size()).
struct decimal_parts {
	bool neg = false;
	std::string_view integral;  // one or more digits
	std::string_view fraction;  // the digits after '.', or empty
	int64_t exp10 = 0;          // saturated at -1000000 and 1000000
};

/// No value for a text that is no decimal number.
std::optional<decimal_parts> split_decimal(std::string_view s);

/// True when the decimal number @p s is not 0 and its magnitude is below 1.
/// It reads the digits only, so a text of any length gives an answer.
bool number_below_one(std::string_view s);

/// The result of parse_double().
enum class double_text { no_number, too_large, value };

/// Read the decimal number @p s, the whole text, as a double into @p d. A
/// text below 1 in magnitude and below the smallest double reads as 0. A
/// larger magnitude than the largest double gives too_large.
double_text parse_double(std::string_view s, double& d);

namespace detail {

#ifdef IDNI_FROM_CHARS_DOUBLE
/// parse_double() with std::from_chars.
double_text parse_double_chars(std::string_view s, double& d);
#endif
/// parse_double() with a stream of the classic locale, for a library with
/// no std::from_chars for a double.
double_text parse_double_stream(std::string_view s, double& d);

/// The rule of parser_strings::decimal_rule that @p text breaks, or
/// nullopt for a decimal integer of @p form.
std::optional<std::string_view> broken_decimal_rule(std::string_view text,
	bool sign, decimal_form form = decimal_form::canonical);

/// @p text cut at 32 characters, for the label value of an error.
std::string shown_decimal_text(std::string_view text);

} // namespace detail

} // namespace idni

#include "decimal.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__DECIMAL_H__
