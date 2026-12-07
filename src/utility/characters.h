// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__CHARACTERS_H__
#define __IDNI__PARSER__UTILITY__CHARACTERS_H__
#include <vector>
#include <string>
#include <string_view>
#include <cstdint>
#include <concepts>

#include "utf8char_traits.h"
#include "diagnostics.h"

namespace idni {

typedef unsigned char utf8char;
typedef std::basic_string<utf8char, utf8char_traits> utf8string;

// converting to utf8string
utf8string to_utf8string(int32_t v);
utf8string to_utf8string(char ch);
utf8string to_utf8string(const char* s);
utf8string to_utf8string(const std::string& s);
utf8string to_utf8string(char32_t ch);
utf8string to_utf8string(const std::u32string& str);
utf8string to_utf8string(const std::u16string& str);
// u32string
std::u32string to_u32string(const std::u32string& str);
std::u32string to_u32string(const utf8string& str);
std::u32string to_u32string(const std::string& str);
std::u32string to_u32string(const std::u16string& str);
// u16string
std::u16string to_u16string(const std::string& s);
std::u16string to_u16string(const utf8string& s);
std::u16string to_u16string(const std::u32string& s);
// utf8string to other strings
std::string to_string(const std::string& s);
std::string to_string(const utf8string& s);
std::string to_string(const std::u32string& s);
std::string to_string(const std::u16string& s);
std::string to_string(const char32_t& s);
std::string to_std_string(const std::string& s);
std::string to_std_string(const utf8string& s);
std::string to_std_string(const std::u32string& s);
std::string to_std_string(const std::u16string& s);
std::string to_std_string(const char32_t& ch);
std::string to_std_string(char ch);
// a template, so a pointer argument never converts to bool
template <std::same_as<bool> B>
std::string to_std_string(B bit);
#ifdef _WIN32
std::wstring utf8_to_wide(const std::string& s);
std::string  wide_to_utf8(const std::wstring& w);
#endif
// The case of A to Z only, with no locale, so a UTF-8 byte stays as it is.
// These are Python bytes.lower() and bytes.upper().
std::string ascii_to_lower(std::string_view s);
std::string ascii_to_upper(std::string_view s);
// traits to use for basic_string<CharT>: utf8char_traits for utf8char,
// std::char_traits<CharT> otherwise. A specialization (not conditional_t)
// so std::char_traits<utf8char> is never named.
template <typename CharT> struct char_traits_for { using type = std::char_traits<CharT>; };
template <> struct char_traits_for<utf8char> { using type = utf8char_traits; };
template <typename CharT>
using char_traits_for_t = typename char_traits_for<CharT>::type;

// A UTF-16 code unit: char16_t, or wchar_t only where it is that width
// (excludes Linux, where wchar_t is 32 bits).
template <typename CharT>
concept utf16_unit = std::same_as<CharT, char16_t>
	|| (std::same_as<CharT, wchar_t> && sizeof(wchar_t) == 2);

// from char*/string/char32_t*/u32string to string or u32string
template <typename CharT>
std::basic_string<CharT, char_traits_for_t<CharT>> from_cstr(const char *);
template <typename CharT>
std::basic_string<CharT, char_traits_for_t<CharT>> from_str(const std::string&);
template <typename CharT>
std::basic_string<CharT, char_traits_for_t<CharT>> from_cstr(const char32_t *);
template <typename CharT>
std::basic_string<CharT, char_traits_for_t<CharT>> from_str(const std::u32string&);

/**
* checks if character is a valid Unicode scalar value
* @param cp Unicode scalar value
* @return true if valid, false otherwise
*/
bool is_valid_codepoint(char32_t cp);
/**
 * checks if character is a begining of a multibyte codepoint or
 * if it is a part of a multibyte codepoint
 */
bool is_mb_codepoint(utf8char ch, uint8_t p = 0);
/// The length of the UTF-8 sequence that @p lead starts: 1 for ASCII and
/// for a byte that starts no sequence, else 2 to 4. Only 0xC2 to 0xF4 start
/// a longer sequence, so a reader of that many bytes skips one bad byte only.
size_t utf8_sequence_length(utf8char lead);
/**
 * convert const utf8char* sequence s of 1-4 utf8 code units into codepoint &ch
 * @param s string of unsigned chars containing utf8 text
 * @param l size of the s string
 * @param ch reference to a codepoint read from string
 * @return size (0, 1 - 4 bytes) or (size_t) -1 if illegal UTF8 code unit
 */
size_t peek_codepoint(const utf8char* s, size_t l, char32_t& ch);
/**
 * Validate that s is well-formed UTF-8 by walking it with peek_codepoint.
 * @param rep optional sink for the error node
 * @return true if s is valid UTF-8
 */
bool is_valid_utf8(std::string_view s, diagnostics::report* rep = nullptr);
/**
 * convert a sequence s of 1-2 UTF-16 code units (char16_t or wchar_t on
 * Windows) into codepoint &ch
 * @param s string of utf-16 code units
 * @param l size of the s string in code units
 * @param ch reference to a codepoint read from string
 * @return size (0, 1 - 2 code units) or (size_t) -1 if illegal UTF-16
 */
template <utf16_unit UTF16Unit>
size_t peek_codepoint_u16(const UTF16Unit* s, size_t l, char32_t& ch);
/**
 * Convert codepoint to UTF-16 code units written to out (size 2 sufficient).
 * @return number of code units written (0, 1, or 2). 0 if codepoint is invalid
 *         (surrogate or > U+10FFFF).
 */
template <utf16_unit UTF16Unit>
size_t emit_codepoint_u16(char32_t ch, UTF16Unit* out);
/**
 * Returns size of a unicode codepoint in bytes
 * @return size (0-4)
 */
size_t codepoint_size(char32_t ch);
/**
 * Converts char32_t to a unsigned char *
 * @param ch unicode codepoint
 * @param s pointer to a utf8char (of size 4+ bytes) where the result is stored
 * @return byte size of the codepoint
 */
size_t emit_codepoint(char32_t ch, utf8char *s);
/**
 * Converts char32_t to a 1-4 utf8chars and outputs them into a stream
 * @param os output stream
 * @param ch unicode codepoint
 * @return output stream
 */
std::basic_ostream<utf8char, utf8char_traits>& emit_codepoint(
	std::basic_ostream<utf8char, utf8char_traits>& os, char32_t ch);
/**
 * Converts char32_t to a 1-4 utf8chars and outputs them into a vector
 * @param os resulting vector
 * @param ch unicode codepoint
 * @return output stream
 */
std::vector<utf8char>& emit_codepoint(std::vector<utf8char>& os, char32_t ch);
/**
 * convert const char* to u32string when streaming into char32_t stream
 */
std::basic_ostream<char32_t>& operator<<(std::basic_ostream<char32_t>& os,
	const char* s);
/**
 * convert const std::string to u32string when streaming into char32_t stream
 */
std::basic_ostream<char32_t>& operator<<(
	std::basic_ostream<char32_t>& os, const std::string& s);

} // idni namespace

#include "characters.impl.h"
#endif // __IDNI__PARSER__UTILITY__CHARACTERS_H__
