// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <ostream>
#include <string.h>
#include "characters.h"

namespace idni {

template <>
inline std::string from_cstr<char>(const char* s) { return std::string(s); }
template <>
inline utf8string from_cstr<utf8char>(const char* s) {
	return to_utf8string(from_cstr<char>(s)); }
template <>
inline std::u32string from_cstr<char32_t>(const char* s) {
	return to_u32string(to_utf8string(s)); }
template <>
inline std::string from_str<char>(const std::string& s) { return s; }
template <>
inline utf8string from_str<utf8char>(const std::string& s) { return to_utf8string(s); }
template <>
inline std::u32string from_str<char32_t>(const std::string& s) {
	return to_u32string(to_utf8string(s)); }
template <>
inline std::string from_cstr<char>(const char32_t* s) { return to_std_string(std::u32string(s));}
template <>
inline utf8string from_cstr<utf8char>(const char32_t* s) {
	return to_utf8string(std::u32string(s)); }
template <>
inline std::u32string from_cstr<char32_t>(const char32_t* s) { return std::u32string(s); }
template <>
inline std::string from_str<char>(const std::u32string& s) { return to_std_string(s); }
template <>
inline utf8string from_str<utf8char>(const std::u32string& s) { return to_utf8string(s); }
template <>
inline std::u32string from_str<char32_t>(const std::u32string& s) { return s; }


inline std::string to_string(const utf8string& s) { return std::string(s.begin(), s.end()); }
inline std::string to_string(const std::u32string& s) { return to_string(to_utf8string(s)); }
inline std::string to_string(const char32_t& s) { return to_string(to_utf8string(s)); }
inline std::string to_string(const std::string& s) { return s; }
inline utf8string to_utf8string(int32_t v) { return to_utf8string(std::to_string(v)); }
inline utf8string to_utf8string(char ch) { return to_utf8string(std::string{ ch }); }
inline utf8string to_utf8string(const char* s) { return to_utf8string(std::string(s)); }
inline utf8string to_utf8string(const std::string& s) {
	return utf8string(s.begin(), s.end());
}
inline utf8string to_utf8string(char32_t ch) {
	if (ch == static_cast<char32_t>(0)) return {};
	utf8char s[4];
	size_t l = emit_codepoint(ch, s);
	if (l == 0) return utf8string();
	return utf8string(s, l);
}
inline utf8string to_utf8string(const std::u32string& str) {
	utf8string out;
	out.reserve(str.size());
	utf8char buf[4];
	for (auto ch : str) {
		size_t l = emit_codepoint(ch, buf);
		out.append(buf, l);
	}
	return out;
}
inline std::u32string to_u32string(const utf8string& str) {
	std::u32string result;
	result.reserve(str.size());
	char32_t ch;
	const utf8char* s = str.c_str();
	size_t chl, sl = str.size();
	while (sl) {
		chl = peek_codepoint(s, sl, ch);
		if (chl == 0 || chl == static_cast<size_t>(-1)) break;
		sl -= chl;
		s += chl;
		result.push_back(ch);
	}
	// if (chl == (size_t) -1) return U""; // throw invalid UTF-8?
	return result;
}
inline std::u32string to_u32string(const std::u32string& str) { return str; }
inline std::u32string to_u32string(const std::string& str) {
	return to_u32string(to_utf8string(str));
}

inline std::string to_std_string(const std::string& s) { return s; }
inline std::string to_std_string(const utf8string& s) { return to_string(s); }
inline std::string to_std_string(const std::u32string& s) {
	return to_std_string(to_utf8string(s)); }
inline std::string to_std_string(const char32_t& ch) {
	return to_std_string(to_utf8string(ch));}
// A char is one byte of the string, never a code point to encode.
inline std::string to_std_string(char ch) { return std::string(1, ch); }
template <std::same_as<bool> B>
std::string to_std_string(B bit) { return bit ? "1" : "0"; }

inline std::string ascii_to_lower(std::string_view s) {
	std::string r(s);
	for (auto& c : r)
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
	return r;
}
inline std::string ascii_to_upper(std::string_view s) {
	std::string r(s);
	for (auto& c : r)
		if (c >= 'a' && c <= 'z') c = static_cast<char>(c - ('a' - 'A'));
	return r;
}

// UTF-16 codec — defined below peek_codepoint / emit_codepoint declarations
// because the conversion functions use them. Templated on the 16-bit code
// unit type (char16_t, or wchar_t on Windows) since both only ever read/write
// 16-bit values.
template <utf16_unit UTF16Unit>
inline size_t peek_codepoint_u16(const UTF16Unit* s, size_t l, char32_t& ch) {
	ch = static_cast<char32_t>(-1);
	if (!l) return 0;
	char16_t a = static_cast<char16_t>(s[0]);
	if (a < 0xD800 || a >= 0xE000) { ch = a; return 1; }
	if (a >= 0xDC00) return SIZE_MAX;            // unpaired low surrogate
	if (l < 2) return SIZE_MAX;
	char16_t b = static_cast<char16_t>(s[1]);
	if (b < 0xDC00 || b >= 0xE000) return SIZE_MAX;
	ch = 0x10000 + ((static_cast<char32_t>(a) - 0xD800) << 10)
				+ (static_cast<char32_t>(b) - 0xDC00);
	return 2;
}
template <utf16_unit UTF16Unit>
inline size_t emit_codepoint_u16(char32_t ch, UTF16Unit* out) {
	if (ch < 0x10000) {
		if (ch >= 0xD800 && ch < 0xE000) return 0; // surrogate
		out[0] = static_cast<UTF16Unit>(ch);
		return 1;
	}
	if (ch >= 0x110000) return 0;
	ch -= 0x10000;
	out[0] = static_cast<UTF16Unit>(0xD800 | (ch >> 10));
	out[1] = static_cast<UTF16Unit>(0xDC00 | (ch & 0x3FF));
	return 2;
}
// Shared loop bodies behind to_u16string/to_string and, on Windows,
// utf8_to_wide/wide_to_utf8 — templated on the UTF-16 unit type so no copy
// is needed between std::u16string and std::wstring.
template <utf16_unit UTF16Unit>
inline std::basic_string<UTF16Unit> to_utf16_(std::string_view s) {
	std::basic_string<UTF16Unit> out; out.reserve(s.size());
	auto* p = reinterpret_cast<const utf8char*>(s.data());
	size_t l = s.size(); char32_t cp;
	while (l) {
		size_t n = peek_codepoint(p, l, cp);
		if (n == 0 || n == static_cast<size_t>(-1)) break;
		UTF16Unit buf[2];
		size_t m = emit_codepoint_u16<UTF16Unit>(cp, buf);
		out.append(buf, m);
		p += n; l -= n;
	}
	return out;
}
template <utf16_unit UTF16Unit>
inline std::string from_utf16_(std::basic_string_view<UTF16Unit> s) {
	std::string out; out.reserve(s.size());
	auto* p = s.data(); size_t l = s.size(); char32_t cp;
	while (l) {
		size_t n = peek_codepoint_u16<UTF16Unit>(p, l, cp);
		if (n == 0 || n == static_cast<size_t>(-1)) break;
		utf8char buf[4];
		size_t m = emit_codepoint(cp, buf);
		out.append(reinterpret_cast<const char*>(buf), m);
		p += n; l -= n;
	}
	return out;
}
inline std::u16string to_u16string(const std::string& s) {
	return to_utf16_<char16_t>(s);
}
inline std::u16string to_u16string(const utf8string& s) {
	return to_u16string(to_string(s));
}
inline std::u16string to_u16string(const std::u32string& s) {
	std::u16string out; out.reserve(s.size());
	char16_t buf[2];
	for (char32_t cp : s) {
		size_t m = emit_codepoint_u16(cp, buf);
		out.append(buf, m);
	}
	return out;
}
inline std::string to_string(const std::u16string& s) {
	return from_utf16_<char16_t>(s);
}
inline utf8string to_utf8string(const std::u16string& s) {
	auto t = to_string(s);
	return utf8string(t.begin(), t.end());
}
inline std::u32string to_u32string(const std::u16string& s) {
	std::u32string out; out.reserve(s.size());
	auto* p = s.data(); size_t l = s.size(); char32_t cp;
	while (l) {
		size_t n = peek_codepoint_u16(p, l, cp);
		if (n == 0 || n == static_cast<size_t>(-1)) break;
		out.push_back(cp);
		p += n; l -= n;
	}
	return out;
}
inline std::string to_std_string(const std::u16string& s) {
	return to_string(s);
}

#ifdef _WIN32
inline std::wstring utf8_to_wide(const std::string& s) {
	return to_utf16_<wchar_t>(s);
}
inline std::string wide_to_utf8(const std::wstring& w) {
	return from_utf16_<wchar_t>(w);
}
#endif

#define utf_cont(ch) (((ch) & 0xc0) == 0x80)
inline bool is_valid_codepoint(char32_t cp) {
	return cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF);
}
inline size_t utf8_sequence_length(utf8char lead) {
	return lead < 0xC2 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3
		: lead <= 0xF4 ? 4 : 1;
}
inline bool is_mb_codepoint(utf8char ch, uint8_t p) {
	auto i = static_cast<unsigned int>(ch);
	if (p == 0) return i >= 0x80 && ((i - 0xc2) <= (0xf4 - 0xc2));
	if (p == 1) return i >= 0xe0 && utf_cont(i);
	if (p == 2) return i >= 0xf0 && utf_cont(i);
	if (p == 3) return utf_cont(i);
	return false;
}
inline size_t peek_codepoint(const utf8char* str, size_t l, char32_t& ch) {
	ch = static_cast<char32_t>(-1);
  	if (!l) return 0;
	const utf8char* end = str + l;
	unsigned char s[4] = { str[0] };
	ch = s[0];
	if  (ch < 0x80) return 1;
	if ((ch - 0xc2) > (0xf4 - 0xc2)) return SIZE_MAX;
	if (str + 1 >= end) return SIZE_MAX;
	s[1] = *(str + 1);
	if (ch < 0xe0) {
		if (!utf_cont(s[1])) return SIZE_MAX;
		ch = ((ch & 0x1f) << 6) | (s[1] & 0x3f);
		return 2;
	}
	if (str + 2 >= end) return SIZE_MAX;
	s[2] = *(str + 2);
	if (ch < 0xf0) {
		if (!utf_cont(s[1]) || !utf_cont(s[2])) return SIZE_MAX;
		if (ch == 0xed && s[1] > 0x9f) return SIZE_MAX;
		ch = ((ch & 0xfu) << 12) | ((s[1] & 0x3fu) << 6) | (s[2] & 0x3fu);
		if (ch < 0x800) return SIZE_MAX;
		return 3;
	}
	if (str + 3 >= end) return SIZE_MAX;
	s[3] = *(str + 3);
	if (!utf_cont(s[1]) || !utf_cont(s[2]) || !utf_cont(s[3])) return SIZE_MAX;
	if      (ch == 0xf0) { if (s[1] < 0x90) return SIZE_MAX; }
	else if (ch == 0xf4) { if (s[1] > 0x8f) return SIZE_MAX; }
	ch = ((ch&7u)<<18) | ((s[1]&0x3fu)<<12) | ((s[2]&0x3fu)<<6) | (s[3]&0x3fu);
	return 4;
}
inline bool is_valid_utf8(std::string_view s, diagnostics::report* rep) {
	using label = idni::parser_strings::label;
	const auto* p = reinterpret_cast<const utf8char*>(s.data());
	size_t l = s.size(), i = 0;
	while (i < l) {
		char32_t cp;
		size_t n = peek_codepoint(p + i, l - i, cp);
		if (n == 0 || n == static_cast<size_t>(-1)) {
			if (rep) rep->error(diagnostics::code::invalid_argument,
				"invalid UTF-8 sequence",
				{{label::offset, static_cast<int_t>(i)}});
			return false;
		}
		i += n;
	}
	return true;
}
inline size_t codepoint_size(char32_t ch) {
	return    ch < 0x80     ? 1
		: ch < 0x800    ? 2
		: ch < 0x10000  ? 3
		: ch < 0x110000 ? 4
		:                 0;
}
inline size_t emit_codepoint(char32_t ch, utf8char *s) {
	if (ch < 0x80) {
		s[0] = (utf8char) ch;
		return 1;
	} else if (ch < 0x800) {
		s[0] = (utf8char) (0xC0 + (ch >> 6));
		s[1] = (utf8char) (0x80 + (ch & 0x3F));
		return 2;
	} else if (ch < 0x10000) {
		s[0] = (utf8char) (0xE0 + (ch >> 12));
		s[1] = (utf8char) (0x80 + ((ch >> 6) & 0x3F));
		s[2] = (utf8char) (0x80 + (ch & 0x3F));
		return 3;
	} else if (ch < 0x110000) {
		s[0] = (utf8char) (0xF0 + (ch >> 18));
		s[1] = (utf8char) (0x80 + ((ch >> 12) & 0x3F));
		s[2] = (utf8char) (0x80 + ((ch >> 6) & 0x3F));
		s[3] = (utf8char) (0x80 + (ch & 0x3F));
		return 4;
	} else return 0;
}
inline std::basic_ostream<utf8char, utf8char_traits>& emit_codepoint(
	std::basic_ostream<utf8char, utf8char_traits>& o, char32_t ch)
{
	if (ch < 0x80)
		return o.put((utf8char) ch);
	else if (ch < 0x800)
		return o.put((utf8char) (0xC0 + (ch >> 6)))
			.put((utf8char) (0x80 + (ch & 0x3F)));
	else if (ch < 0x10000)
		return o.put((utf8char) (0xE0 + (ch >> 12)))
			.put((utf8char) (0x80 + ((ch >> 6) & 0x3F)))
			.put((utf8char) (0x80 + (ch & 0x3F)));
	else if (ch < 0x110000)
		return o.put((utf8char) (0xF0 + (ch >> 18)))
			.put((utf8char) (0x80 + ((ch >> 12) & 0x3F)))
			.put((utf8char) (0x80 + ((ch >> 6) & 0x3F)))
			.put((utf8char) (0x80 + (ch & 0x3F)));
	return o;
}
inline std::vector<utf8char>& emit_codepoint(std::vector<utf8char>& o, char32_t ch) {
	utf8char s[4];
	size_t l = emit_codepoint(ch, s);
	for (size_t i = 0; i < l; i++) o.push_back(s[i]);
	return o;
}
inline std::basic_ostream<char32_t>& operator<<(std::basic_ostream<char32_t>& ss, const char* c){
	for (const auto& ch : to_u32string(to_utf8string(c))) ss.put(ch);
	return ss;
}
inline std::basic_ostream<char32_t>& operator<<(std::basic_ostream<char32_t>& ss,
	const std::string& s)
{
	for (const auto& ch : to_u32string(to_utf8string(s))) ss.put(ch);
	return ss;
}

} // idni namespace
