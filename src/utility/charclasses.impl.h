// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstddef>
#include <type_traits>
#include "charclasses.h"

#ifndef TAU_PARSER_UNICODE_VERSION
#define TAU_PARSER_UNICODE_VERSION 170000
#endif
#if TAU_PARSER_UNICODE_VERSION == 170000
#include "unicode/17.0.0/charclasses_unicode.generated.h"
#elif TAU_PARSER_UNICODE_VERSION == 160000
#include "unicode/16.0.0/charclasses_unicode.generated.h"
#else
#error "TAU_PARSER_UNICODE_VERSION must be 170000 or 160000"
#endif
#include "unicode_properties.h"

namespace idni::charclasses {

template<> inline bool isalnum<char>(char c) { return std::isalnum(static_cast<unsigned char>(c)); }
template<> inline bool isalpha<char>(char c) { return std::isalpha(static_cast<unsigned char>(c)); }
template<> inline bool isblank<char>(char c) { return std::isblank(static_cast<unsigned char>(c)); }
template<> inline bool iscntrl<char>(char c) { return std::iscntrl(static_cast<unsigned char>(c)); }
template<> inline bool isdigit<char>(char c) { return std::isdigit(static_cast<unsigned char>(c)); }
template<> inline bool isgraph<char>(char c) { return std::isgraph(static_cast<unsigned char>(c)); }
template<> inline bool islower<char>(char c) { return std::islower(static_cast<unsigned char>(c)); }
template<> inline bool isprint<char>(char c) { return std::isprint(static_cast<unsigned char>(c)); }
template<> inline bool ispunct<char>(char c) { return std::ispunct(static_cast<unsigned char>(c)); }
template<> inline bool isspace<char>(char c) { return std::isspace(static_cast<unsigned char>(c)); }
template<> inline bool isupper<char>(char c) { return std::isupper(static_cast<unsigned char>(c)); }
template<> inline bool isxdigit<char>(char c){ return std::isxdigit(static_cast<unsigned char>(c));}

inline uint16_t char_props(char32_t cp) {
	if (cp > 0x10FFFF) return 0;
	return stage2[static_cast<size_t>(stage1[cp >> 8]) * 256 + (cp & 0xFF)];
}

// The table agrees with <cctype> in the C locale for ASCII.
inline uint16_t ascii_props(char32_t cp) {
	return cp <= 0x7F ? char_props(cp) : 0;
}

template<> inline bool isalnum<char32_t>(char32_t cp) { return ascii_props(cp) & UC_ALNUM; }
template<> inline bool isalpha<char32_t>(char32_t cp) { return ascii_props(cp) & UC_ALPHA; }
template<> inline bool isblank<char32_t>(char32_t cp) { return ascii_props(cp) & UC_BLANK; }
template<> inline bool iscntrl<char32_t>(char32_t cp) { return ascii_props(cp) & UC_CNTRL; }
template<> inline bool isdigit<char32_t>(char32_t cp) { return ascii_props(cp) & UC_DIGIT; }
template<> inline bool isgraph<char32_t>(char32_t cp) { return ascii_props(cp) & UC_GRAPH; }
template<> inline bool islower<char32_t>(char32_t cp) { return ascii_props(cp) & UC_LOWER; }
template<> inline bool isprint<char32_t>(char32_t cp) { return ascii_props(cp) & UC_PRINT; }
template<> inline bool ispunct<char32_t>(char32_t cp) { return ascii_props(cp) & UC_PUNCT; }
template<> inline bool isspace<char32_t>(char32_t cp) { return ascii_props(cp) & UC_SPACE; }
template<> inline bool isupper<char32_t>(char32_t cp) { return ascii_props(cp) & UC_UPPER; }
template<> inline bool isxdigit<char32_t>(char32_t cp){ return ascii_props(cp) & UC_XDIGIT;}

// A code point of any integral type reads the char32_t class.
template <typename C> char32_t code_point(C c) {
	static_assert(std::is_integral_v<C>, "a code point is integral");
	return static_cast<char32_t>(c);
}

template <typename C> bool isalnum(C c) { return isalnum<char32_t>(code_point(c)); }
template <typename C> bool isalpha(C c) { return isalpha<char32_t>(code_point(c)); }
template <typename C> bool isblank(C c) { return isblank<char32_t>(code_point(c)); }
template <typename C> bool iscntrl(C c) { return iscntrl<char32_t>(code_point(c)); }
template <typename C> bool isdigit(C c) { return isdigit<char32_t>(code_point(c)); }
template <typename C> bool isgraph(C c) { return isgraph<char32_t>(code_point(c)); }
template <typename C> bool islower(C c) { return islower<char32_t>(code_point(c)); }
template <typename C> bool isprint(C c) { return isprint<char32_t>(code_point(c)); }
template <typename C> bool ispunct(C c) { return ispunct<char32_t>(code_point(c)); }
template <typename C> bool isspace(C c) { return isspace<char32_t>(code_point(c)); }
template <typename C> bool isupper(C c) { return isupper<char32_t>(code_point(c)); }
template <typename C> bool isxdigit(C c) { return isxdigit<char32_t>(code_point(c)); }

namespace unicode {

template<> inline bool isalnum<char>(char c) { return charclasses::isalnum<char>(c); }
template<> inline bool isalpha<char>(char c) { return charclasses::isalpha<char>(c); }
template<> inline bool isblank<char>(char c) { return charclasses::isblank<char>(c); }
template<> inline bool iscntrl<char>(char c) { return charclasses::iscntrl<char>(c); }
template<> inline bool isdigit<char>(char c) { return charclasses::isdigit<char>(c); }
template<> inline bool isgraph<char>(char c) { return charclasses::isgraph<char>(c); }
template<> inline bool islower<char>(char c) { return charclasses::islower<char>(c); }
template<> inline bool isprint<char>(char c) { return charclasses::isprint<char>(c); }
template<> inline bool ispunct<char>(char c) { return charclasses::ispunct<char>(c); }
template<> inline bool isspace<char>(char c) { return charclasses::isspace<char>(c); }
template<> inline bool isupper<char>(char c) { return charclasses::isupper<char>(c); }
template<> inline bool isxdigit<char>(char c){ return charclasses::isxdigit<char>(c);}
// A char is no code point above U+007F, as in the other char classes.
template<> inline bool isxid_start<char>(char c) { return charclasses::isascii(c) && is_xid_start(code_point(c)); }
template<> inline bool isxid_continue<char>(char c) { return charclasses::isascii(c) && is_xid_continue(code_point(c)); }

template<> inline bool isalnum<char32_t>(char32_t cp) { return char_props(cp) & UC_ALNUM; }
template<> inline bool isalpha<char32_t>(char32_t cp) { return char_props(cp) & UC_ALPHA; }
template<> inline bool isblank<char32_t>(char32_t cp) { return char_props(cp) & UC_BLANK; }
template<> inline bool iscntrl<char32_t>(char32_t cp) { return char_props(cp) & UC_CNTRL; }
template<> inline bool isdigit<char32_t>(char32_t cp) { return char_props(cp) & UC_DIGIT; }
template<> inline bool isgraph<char32_t>(char32_t cp) { return char_props(cp) & UC_GRAPH; }
template<> inline bool islower<char32_t>(char32_t cp) { return char_props(cp) & UC_LOWER; }
template<> inline bool isprint<char32_t>(char32_t cp) { return char_props(cp) & UC_PRINT; }
template<> inline bool ispunct<char32_t>(char32_t cp) { return char_props(cp) & UC_PUNCT; }
template<> inline bool isspace<char32_t>(char32_t cp) { return char_props(cp) & UC_SPACE; }
template<> inline bool isupper<char32_t>(char32_t cp) { return char_props(cp) & UC_UPPER; }
template<> inline bool isxdigit<char32_t>(char32_t cp){ return char_props(cp) & UC_XDIGIT;}
template<> inline bool isxid_start<char32_t>(char32_t cp) { return is_xid_start(cp); }
template<> inline bool isxid_continue<char32_t>(char32_t cp) { return is_xid_continue(cp); }

template <typename C> bool isalnum(C c) { return isalnum<char32_t>(code_point(c)); }
template <typename C> bool isalpha(C c) { return isalpha<char32_t>(code_point(c)); }
template <typename C> bool isblank(C c) { return isblank<char32_t>(code_point(c)); }
template <typename C> bool iscntrl(C c) { return iscntrl<char32_t>(code_point(c)); }
template <typename C> bool isdigit(C c) { return isdigit<char32_t>(code_point(c)); }
template <typename C> bool isgraph(C c) { return isgraph<char32_t>(code_point(c)); }
template <typename C> bool islower(C c) { return islower<char32_t>(code_point(c)); }
template <typename C> bool isprint(C c) { return isprint<char32_t>(code_point(c)); }
template <typename C> bool ispunct(C c) { return ispunct<char32_t>(code_point(c)); }
template <typename C> bool isspace(C c) { return isspace<char32_t>(code_point(c)); }
template <typename C> bool isupper(C c) { return isupper<char32_t>(code_point(c)); }
template <typename C> bool isxdigit(C c) { return isxdigit<char32_t>(code_point(c)); }
template <typename C> bool isxid_start(C c) { return isxid_start<char32_t>(code_point(c)); }
template <typename C> bool isxid_continue(C c) { return isxid_continue<char32_t>(code_point(c)); }

} // idni::charclasses::unicode namespace

namespace detail {

inline void add_range(code_ranges& r, char32_t lo, char32_t hi) {
	if (!r.empty() && r.back().second + 1 == lo) r.back().second = hi;
	else r.push_back({ lo, hi });
}

template <typename C>
void walk_ranges(code_ranges& r, bool (*fn)(C), char32_t lo, char32_t hi) {
	for (char32_t c = lo; ; ++c) {
		if (fn(static_cast<C>(c))) add_range(r, c, c);
		if (c == hi) break;
	}
}

// A two-stage table reads one row for each block of 256 code points, so
// two blocks with the same row in @p stage give the same runs.
template <typename C, size_t blocks>
void table_ranges(code_ranges& r, bool (*fn)(C),
	const uint16_t (&stage)[blocks], char32_t top)
{
	size_t rows = 0;
	for (size_t b = 0; b != blocks; ++b)
		rows = std::max<size_t>(rows, stage[b] + 1u);
	std::vector<std::vector<std::pair<char32_t, char32_t>>> runs(rows);
	std::vector<bool> known(rows, false);
	for (size_t b = 0; b != blocks; ++b) {
		const char32_t base = static_cast<char32_t>(b << 8);
		if (base > top) break;
		const uint16_t row = stage[b];
		if (!known[row]) {
			code_ranges own;
			walk_ranges(own, fn, base, base + 0xFF);
			for (const auto& [lo, hi] : own)
				runs[row].push_back({ lo - base, hi - base });
			known[row] = true;
		}
		for (const auto& [lo, hi] : runs[row]) {
			if (base + lo > top) break;
			add_range(r, base + lo, std::min<char32_t>(base + hi, top));
		}
	}
}

} // idni::charclasses::detail namespace

template <typename C>
code_ranges class_ranges(bool (*fn)(C), range_form form, char32_t top) {
	code_ranges r;
	if constexpr (sizeof(C) == 1) {
		detail::walk_ranges(r, fn, 0, std::min<char32_t>(top, 0xFF));
		return r;
	}
	switch (form) {
	case range_form::walk:
		detail::walk_ranges(r, fn, 0, top);
		break;
	case range_form::ascii:
		detail::add_range(r, 0, std::min<char32_t>(top, 0x7F));
		break;
	case range_form::any:
		detail::add_range(r, 0, top);
		if constexpr (terminal_traits<C>::has_invalid_value) {
			const char32_t bad = static_cast<char32_t>(
				terminal_traits<C>::invalid_value());
			if (bad > top) break;
			r.clear();
			if (bad > 0) detail::add_range(r, 0, bad - 1);
			if (bad < top) detail::add_range(r, bad + 1, top);
		}
		break;
	case range_form::ascii_table:
		detail::walk_ranges(r, fn, 0, std::min<char32_t>(top, 0x7F));
		break;
	case range_form::unicode_table:
		detail::table_ranges(r, fn, stage1, top);
		break;
	case range_form::property_table:
		detail::table_ranges(r, fn, unicode::tables::props_stage1, top);
		break;
	}
	return r;
}

} // idni::charclasses namespace
