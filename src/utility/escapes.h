// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__ESCAPES_H__
#define __IDNI__PARSER__UTILITY__ESCAPES_H__

#include <optional>
#include <string>
#include <string_view>
#include "characters.h"
#include "diagnostics.h"

namespace idni::escapes {

enum class hex_x_mode {
	off,
	lax,   // \xH[H] (1-2 digits)
	fixed, // \xHH (2 digits)
	greedy // \x... (C-style)
};
enum class hex_u4_mode {
	off,
	scalar,	// Unicode scalar
	utf16	// UTF-16 pair assembly
};
enum class lenient_mode {
	off,  // unknown \c → error (C)
	drop, // unknown \c → c  (JavaScript)
	keep  // unknown \c → \c (PHP/Perl/Ruby)
};

struct profile {
	// active quote char; == prefix means doubled-delimiter mode (CSV)
	char delim = '"';
	// escape introducer; '\0' = no escaping
	char prefix = '\\';
	// letters after prefix; control letters map to their code, others map to themselves
	std::string_view escape_chars = "abfnrtv/";
	lenient_mode lenient = lenient_mode::off;
	hex_x_mode  hex_x  = hex_x_mode::off;
	hex_u4_mode hex_u4 = hex_u4_mode::off;
	bool	    hex_U8 = false;
	bool	    octal  = false;
	/// Every code point from U+0080 up is an escape: `\uXXXX`, with a
	/// UTF-16 pair above U+FFFF when hex_u4 is utf16. A byte that is not
	/// valid UTF-8 has no code point, so it stays as it is.
	bool	    ascii_only = false;
	/// With hex_u4 utf16, a lone surrogate escape gives the three bytes
	/// of its code point (WTF-8). A high escape with no low escape after
	/// it leaves the text after it. An encode of bytes writes the three
	/// bytes of a surrogate as a `\uXXXX` escape.
	bool	    wtf8_surrogates = false;
	/// False writes U+007F raw. An encode escapes it by default.
	bool	    escape_delete = true;
};

// Built-in profiles
inline constexpr profile tgf_string {
	.delim	      = '"',
	.prefix	      = '\\',
	.escape_chars = "abfnrtv/",
	.lenient      = lenient_mode::off,
	.hex_x	      = hex_x_mode::lax,
	.hex_u4	      = hex_u4_mode::scalar,
	.hex_U8	      = true,
	.octal	      = false,
};

inline constexpr profile tgf_char {
	.delim	      = '\'',
	.prefix	      = '\\',
	.escape_chars = "abfnrtv/",
	.lenient      = lenient_mode::off,
	.hex_x	      = hex_x_mode::lax,
	.hex_u4	      = hex_u4_mode::scalar,
	.hex_U8	      = true,
	.octal	      = false,
};

inline constexpr profile json {
	.delim	      = '"',
	.prefix	      = '\\',
	.escape_chars = "bfnrt/",
	.lenient      = lenient_mode::off,
	.hex_x	      = hex_x_mode::off,
	.hex_u4	      = hex_u4_mode::utf16,
	.hex_U8	      = false,
	.octal	      = false,
};

inline constexpr profile json_ascii {
	.delim	      = '"',
	.prefix	      = '\\',
	.escape_chars = "bfnrt/",
	.lenient      = lenient_mode::off,
	.hex_x	      = hex_x_mode::off,
	.hex_u4	      = hex_u4_mode::utf16,
	.hex_U8	      = false,
	.octal	      = false,
	.ascii_only   = true,
};

/// json with wtf8_surrogates.
inline constexpr profile json_wtf8 {
	.delim	      = '"',
	.prefix	      = '\\',
	.escape_chars = "bfnrt/",
	.lenient      = lenient_mode::off,
	.hex_x	      = hex_x_mode::off,
	.hex_u4	      = hex_u4_mode::utf16,
	.hex_U8	      = false,
	.octal	      = false,
	.wtf8_surrogates = true,
};

inline constexpr profile csv {
	.delim	      = '"',
	.prefix	      = '"', // prefix == delim: doubled-quote mode
	.escape_chars = "",
	.lenient      = lenient_mode::off,
	.hex_x	      = hex_x_mode::off,
	.hex_u4	      = hex_u4_mode::off,
	.hex_U8	      = false,
	.octal	      = false,
};

inline constexpr profile c_like {
	.delim	      = '"',
	.prefix	      = '\\',
	.escape_chars = "abfnrtv'/?",
	.lenient      = lenient_mode::off,
	.hex_x	      = hex_x_mode::greedy,
	.hex_u4	      = hex_u4_mode::scalar,
	.hex_U8	      = true,
	.octal	      = true,
};

using u32decoded = diagnostics::result<std::u32string>;
using decoded    = diagnostics::result<std::string>;

/// The three bytes of a surrogate code point (WTF-8) at @p s, which UTF-8
/// refuses: 3 with the code point in @p cp, else 0. @p n is the length.
size_t        peek_wtf8_surrogate(const utf8char* s, size_t n, char32_t& cp);

/// The offset of the first three bytes of a surrogate code point (WTF-8)
/// in @p bytes, or npos.
size_t        wtf8_surrogate_offset(std::string_view bytes);

/// The code point at @p at of the UTF-8 or WTF-8 @p text. On a success,
/// @p at moves past it. A byte that starts no code point and the end of
/// the text give nullopt, and @p at stays.
std::optional<char32_t> next_code_point(std::string_view text,
	size_t& at) noexcept;

u32decoded    u32decode(std::string_view body, const profile& p);
decoded       decode(std::string_view body, const profile& p);
std::string   encode(std::u32string_view cps, const profile& p);
decoded       utf8encode(std::string_view utf8, const profile& p);
std::string   encode(std::string_view bytes, const profile& p);

} // namespace idni::escapes

#include "escapes.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__ESCAPES_H__
