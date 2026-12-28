// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__RECODERS_H__
#define __IDNI__PARSER__RECODERS_H__
#include "parser.h"

namespace idni {

// UTF-8 -> UTF-32 decoder for parser<char, char32_t>. Malformed input
// emits char_traits<char32_t>::eof(), so the parse stops with an
// "Invalid UTF-8." error.
TAU_PARSER_LIB_INLINE std::vector<char32_t> utf8_to_u32_conv(
	parser<char, char32_t>::input& in);

TAU_PARSER_LIB_INLINE std::basic_string<char> u32_to_utf8_conv(
	const std::vector<char32_t>& ts);

template<typename C, typename T>
typename parser<C, T>::options default_parser_options() {
	typename parser<C, T>::options o;
	if constexpr (std::is_same_v<C, char> && std::is_same_v<T, char32_t>) {
		o.codec.decode = utf8_to_u32_conv;
		o.codec.encode = u32_to_utf8_conv;
	}
	return o;
}

} // idni namespace

#ifdef TAU_PARSER_BUILD_HEADER_ONLY
#include "recoders.impl.h"
#endif

#endif // __IDNI__PARSER__RECODERS_H__
