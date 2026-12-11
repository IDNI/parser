// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__RECODERS_IMPL_H__
#define __IDNI__PARSER__RECODERS_IMPL_H__
#include "recoders.h"

namespace idni {

// The lead byte gives the length, and only continuation bytes follow it.
// A bad sequence moves exactly one byte, so no good byte is lost.
TAU_PARSER_LIB_INLINE std::vector<char32_t> utf8_to_u32_conv(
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

TAU_PARSER_LIB_INLINE std::basic_string<char> u32_to_utf8_conv(
	const std::vector<char32_t>& ts)
{
	idni::string_out ss;
	for (auto t : ts) ss << idni::to_string(t);
	return ss.str();
}

} // idni namespace
#endif // __IDNI__PARSER__RECODERS_IMPL_H__
