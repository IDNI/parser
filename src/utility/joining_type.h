// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__JOINING_TYPE_H__
#define __IDNI__PARSER__UTILITY__JOINING_TYPE_H__

#include <cstddef>
#include <cstdint>

#ifndef TAU_PARSER_UNICODE_VERSION
#define TAU_PARSER_UNICODE_VERSION 170000
#endif
#if TAU_PARSER_UNICODE_VERSION == 170000
#include "unicode/17.0.0/joining_type.generated.h"
#elif TAU_PARSER_UNICODE_VERSION == 160000
#include "unicode/16.0.0/joining_type.generated.h"
#else
#error "TAU_PARSER_UNICODE_VERSION must be 170000 or 160000"
#endif

namespace idni::charclasses::unicode {

/// The Joining_Type values, in the order of PropertyValueAliases.txt. The
/// generated tables hold these values.
enum class joining_type : uint8_t {
	C, // Join_Causing
	D, // Dual_Joining
	L, // Left_Joining
	R, // Right_Joining
	T, // Transparent
	U  // Non_Joining
};
static_assert(static_cast<uint8_t>(joining_type::U) + 1
	== tables::joining_type_count);

/// The Joining_Type of @p cp from extracted/DerivedJoiningType.txt. A code
/// point without a data line and a value above U+10FFFF give U.
inline joining_type joining_type_of(char32_t cp) {
	if (cp > 0x10FFFF)
		return static_cast<joining_type>(tables::joining_default);
	return static_cast<joining_type>(tables::joining_stage2[
		static_cast<size_t>(tables::joining_stage1[cp >> 8]) * 256
		+ (cp & 0xFF)]);
}

} // namespace idni::charclasses::unicode

#endif // __IDNI__PARSER__UTILITY__JOINING_TYPE_H__
