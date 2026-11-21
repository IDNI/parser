// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__JSON_TMPL_H__
#define __IDNI__PARSER__FORMAT__JSON_TMPL_H__

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "json.h"
#include "../../utility/decimal.h"

namespace idni::format::json {

inline void escape(std::ostream& os, std::string_view s) {
	os << '"' << idni::escapes::encode(s, idni::escapes::json) << '"';
}

inline idni::escapes::decoded unescape(std::string_view body) {
	return idni::escapes::decode(body, idni::escapes::json);
}

namespace detail {

using idni::decimal_parts;
using idni::split_decimal;
using idni::number_below_one;

} // namespace detail

inline bool parse_number(const std::string& s, double& d) {
	return parse_double(s, d) == double_text::value;
}

inline read_options read_options::lenient(size_t max_int_digits,
	size_t max_depth)
{
	return { .nonfinite = true, .keep_float_form = true,
		.lone_surrogates = true, .max_int_digits = max_int_digits,
		.max_depth = max_depth };
}

inline double parse_number_saturating(const std::string& s) {
	const bool neg = !s.empty() && s[0] == '-';
	double d = 0;
	if (!parse_number(s, d))
		return neg ? -std::numeric_limits<double>::infinity()
			: std::numeric_limits<double>::infinity();
	return std::fpclassify(d) == FP_ZERO && neg ? -0.0 : d;
}

}

#endif // __IDNI__PARSER__FORMAT__JSON_TMPL_H__
