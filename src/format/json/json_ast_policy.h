// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__JSON_AST_POLICY_H__
#define __IDNI__PARSER__FORMAT__JSON_AST_POLICY_H__

#include <cmath>
#include <string>

#include "json.h"

/// The values of the AST views of a JSON grammar, as tree::get() reads them
/// with the default read options. A generated AST header does not include
/// json.h, so only a caller of these functions depends on it.
namespace idni::format::json::ast_policy {

/// The double of the number view @p v. A text below the smallest double
/// reads as 0, and a zero has no sign.
template <typename V>
diagnostics::result<double> number(const V& v) {
	diagnostics::result<double> r;
	const std::string s = v.terminals();
	double d = 0;
	if (!parse_number(s, d)) return r.with_error(code::parse_error,
		parser_strings::messages::json_invalid_number,
		{ { label::value, s } });
	if (std::fpclassify(d) == FP_ZERO) d = 0;
	return r.with_value(d);
}

/// The text of the string view @p v, with the JSON escapes decoded.
template <typename V>
idni::escapes::decoded text(const V& v) {
	return idni::escapes::decode(v.text(), idni::escapes::json);
}

} // namespace idni::format::json::ast_policy

#endif // __IDNI__PARSER__FORMAT__JSON_AST_POLICY_H__
