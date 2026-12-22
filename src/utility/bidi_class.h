// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__BIDI_CLASS_H__
#define __IDNI__PARSER__UTILITY__BIDI_CLASS_H__

#include <cstddef>
#include <cstdint>

#ifndef TAU_PARSER_UNICODE_VERSION
#define TAU_PARSER_UNICODE_VERSION 170000
#endif
#if TAU_PARSER_UNICODE_VERSION == 170000
#include "unicode/17.0.0/bidi_class.generated.h"
#elif TAU_PARSER_UNICODE_VERSION == 160000
#include "unicode/16.0.0/bidi_class.generated.h"
#else
#error "TAU_PARSER_UNICODE_VERSION must be 170000 or 160000"
#endif

namespace idni::charclasses::unicode {

/// The Bidi_Class values of UAX #9, in the order of its table 4. The
/// generated tables hold these values.
enum class bidi_class : uint8_t {
	L, R, AL, EN, ES, ET, AN, CS, NSM, BN, B, S, WS, ON,
	LRE, LRO, RLE, RLO, PDF, LRI, RLI, FSI, PDI
};
static_assert(static_cast<uint8_t>(bidi_class::PDI) + 1
	== tables::bidi_class_count);

/// The Bidi_Class of @p cp from DerivedBidiClass.txt, with the @missing
/// defaults for a code point without a data line. A value above U+10FFFF
/// gives the default of the whole range, L.
inline bidi_class bidi_class_of(char32_t cp) {
	if (cp > 0x10FFFF) return static_cast<bidi_class>(tables::bidi_default);
	return static_cast<bidi_class>(tables::bidi_stage2[static_cast<size_t>(
		tables::bidi_stage1[cp >> 8]) * 256 + (cp & 0xFF)]);
}

} // namespace idni::charclasses::unicode

#endif // __IDNI__PARSER__UTILITY__BIDI_CLASS_H__
