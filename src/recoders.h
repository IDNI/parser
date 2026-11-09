// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__RECODERS_H__
#define __IDNI__PARSER__RECODERS_H__
#include "parser.h"

namespace idni {

// UTF-8 -> UTF-32 decoder for parser<char, char32_t>.
//
// Decoding strategy: read the lead byte to derive the expected sequence
// length (1-4 bytes), then advance only over actual UTF-8 continuation
// bytes. Malformed input (invalid lead byte, missing continuation,
// truncation at EOF) emits char_traits<char32_t>::eof(), which no
// character class and no terminal accepts, so the parse stops there with
// an "Invalid UTF-8." error. It advances exactly one byte so that the bad
// byte is consumed but no good bytes are eaten.
inline std::vector<char32_t> utf8_to_u32_conv(
	parser<char, char32_t>::input& in)
{
	std::vector<char32_t> r;
	if (in.eof()) return r;
	idni::utf8char s[4] = { 0, 0, 0, 0 };
	s[0] = static_cast<utf8char>(in.cur());
	const size_t len = idni::utf8_sequence_length(s[0]);
	// Always consume the lead byte.
	in.next();
	size_t got = 1;
	// Pull continuation bytes; stop if we hit EOF or a byte that
	// isn't a continuation. Non-continuation bytes are NOT consumed
	// so the next decode() call sees them.
	for (size_t i = 1; i < len; ++i) {
		if (in.eof()) break;
		s[i] = static_cast<utf8char>(in.cur());
		if ((s[i] & 0xC0) != 0x80) break;
		in.next();
		got = i + 1;
	}
	char32_t ch;
	size_t decoded = idni::peek_codepoint(s, got, ch);
	if (decoded == 0 || decoded == static_cast<size_t>(-1))
		ch = static_cast<char32_t>(std::char_traits<char32_t>::eof());
	return r = { ch };
}

inline std::basic_string<char> u32_to_utf8_conv(
	const std::vector<char32_t>& ts)
{
	std::stringstream ss;
	ss.exceptions(std::ios::badbit);
	for (auto t : ts) ss << idni::to_string(t);
	return ss.str();
}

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
#endif // __IDNI__PARSER__RECODERS_H__
