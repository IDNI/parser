// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__DECIMAL_H__
#define __IDNI__PARSER__UTILITY__DECIMAL_H__

#include <concepts>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

#include "diagnostics.h"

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

namespace detail {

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
