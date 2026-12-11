// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__PARSER_IMPL_H__
#define __IDNI__PARSER__PARSER_IMPL_H__
#include "parser.h"

namespace idni {

TAU_PARSER_LIB_INLINE prods<char32_t, char32_t> operator+(
	const prods<char32_t, char32_t>& x, const std::string& s)
{
	assert(!x.empty());
	prods<char32_t> r(x);
	for (const auto& c : to_u32string(s)) r = r + c;
	return r;
}
TAU_PARSER_LIB_INLINE prods<char32_t, char32_t> operator|(
	const prods<char32_t, char32_t>& x, const std::string& s)
{
	assert(!x.empty());
	return x | prods<char32_t>(to_u32string(s));
}
TAU_PARSER_LIB_INLINE prods<char32_t, char32_t> operator&(
	const prods<char32_t, char32_t>& x, const std::string& s)
{
	assert(!x.empty());
	return x & prods<char32_t>(to_u32string(s));
}

} // idni namespace
#endif // __IDNI__PARSER__PARSER_IMPL_H__
