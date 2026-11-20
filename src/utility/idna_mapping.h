// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__IDNA_MAPPING_H__
#define __IDNI__PARSER__UTILITY__IDNA_MAPPING_H__

#include <cstddef>
#include <cstdint>
#include <string_view>

#ifndef TAU_PARSER_UNICODE_VERSION
#define TAU_PARSER_UNICODE_VERSION 170000
#endif
#if TAU_PARSER_UNICODE_VERSION == 170000
#include "unicode/17.0.0/idna_mapping.generated.h"
#elif TAU_PARSER_UNICODE_VERSION == 160000
#include "unicode/16.0.0/idna_mapping.generated.h"
#else
#error "TAU_PARSER_UNICODE_VERSION must be 170000 or 160000"
#endif

namespace idni::charclasses::unicode {

/// The status values of IdnaMappingTable.txt of UTS #46, in the order of
/// the generated tables.
enum class idna_status : uint8_t {
	valid, mapped, deviation, disallowed, ignored
};
static_assert(static_cast<uint8_t>(idna_status::ignored) + 1
	== tables::idna_status_count);

/// The status of a code point and its mapping. The mapping is empty for
/// the status valid, disallowed and ignored, and for U+200C and U+200D.
struct idna_mapping {
	idna_status status;
	std::u32string_view mapping;
};

/// The IdnaMappingTable.txt line of @p cp. A value above U+10FFFF is
/// disallowed.
inline idna_mapping idna_mapping_of(char32_t cp) {
	if (cp > 0x10FFFF) return { idna_status::disallowed, {} };
	const uint32_t entry = tables::idna_entries[tables::idna_stage2[
		static_cast<size_t>(tables::idna_stage1[cp >> 8]) * 256
		+ (cp & 0xFF)]];
	return { static_cast<idna_status>(entry & 0x7),
		{ tables::idna_mapping_data + (entry >> 8), (entry >> 3) & 0x1F } };
}

} // namespace idni::charclasses::unicode

#endif // __IDNI__PARSER__UTILITY__IDNA_MAPPING_H__
