// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__CHARCLASSES_H__
#define __IDNI__PARSER__UTILITY__CHARCLASSES_H__

#include <cctype>
#include <cstdint>
#include <utility>
#include <vector>

#include "terminal_traits.h"

// mingw-w64 (<= 11.x) defines isascii as a macro, even for C++
#undef isascii

namespace idni::charclasses {

template <typename C> bool iseof(C c)  {return is_invalid_terminal(c);}
template <typename C> bool isany(C c)  {return !iseof(c);}
template <typename C> bool isascii(C c){return static_cast<unsigned int>(c) <= 0x7F;}
template <typename C> bool isalnum(C c);
template <typename C> bool isalpha(C c);
template <typename C> bool isblank(C c);
template <typename C> bool iscntrl(C c);
template <typename C> bool isdigit(C c);
template <typename C> bool isgraph(C c);
template <typename C> bool islower(C c);
template <typename C> bool isprint(C c);
template <typename C> bool ispunct(C c);
template <typename C> bool isspace(C c);
template <typename C> bool isupper(C c);
template <typename C> bool isxdigit(C c);

// Unicode classes: the plain classes above answer as <cctype> in the C locale.
namespace unicode {

template <typename C> bool isalnum(C c);
template <typename C> bool isalpha(C c);
template <typename C> bool isblank(C c);
template <typename C> bool iscntrl(C c);
template <typename C> bool isdigit(C c);
template <typename C> bool isgraph(C c);
template <typename C> bool islower(C c);
template <typename C> bool isprint(C c);
template <typename C> bool ispunct(C c);
template <typename C> bool isspace(C c);
template <typename C> bool isupper(C c);
template <typename C> bool isxdigit(C c);
template <typename C> bool isxid_start(C c);
template <typename C> bool isxid_continue(C c);

} // idni::charclasses::unicode namespace

/// Sorted inclusive code point ranges. Adjacent ranges are merged.
using code_ranges = std::vector<std::pair<char32_t, char32_t>>;

/// How class_ranges() finds the code points of a class.
enum class range_form : std::uint8_t {
	walk,     // test each code point
	ascii,    // the code points 0 to 0x7F
	any,      // each code point except the invalid terminal
	ascii_table, // a class that is empty above 0x7F
	unicode_table, // a class that reads only char_props()
	property_table // a class that reads only unicode::property_word()
};

/// The code points from 0 to \p top that \p fn accepts, as ranges. The result
/// equals a test of each code point with \p fn. \p form must describe \p fn.
/// A terminal of one byte always tests each code point.
template <typename C>
code_ranges class_ranges(bool (*fn)(C), range_form form, char32_t top);

/// A function pointer form of class_ranges() for one class.
template <typename C, bool (*F)(C), range_form K>
code_ranges class_ranges_of(char32_t top) {
	return class_ranges<C>(F, K, top);
}

} // idni::charclasses namespace

#include "charclasses.impl.h"

#endif //__IDNI__PARSER__UTILITY__CHARCLASSES_H__
