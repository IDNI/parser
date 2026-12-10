// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__UNICODE_NORMALIZATION_H__
#define __IDNI__PARSER__UTILITY__UNICODE_NORMALIZATION_H__

#include <concepts>
#include <cstdint>
#include <string>
#include <string_view>

#include "diagnostics.h"

#ifndef TAU_PARSER_UNICODE_VERSION
#define TAU_PARSER_UNICODE_VERSION 170000
#endif
#if TAU_PARSER_UNICODE_VERSION == 170000
#include "unicode/17.0.0/normalization.generated.h"
#elif TAU_PARSER_UNICODE_VERSION == 160000
#include "unicode/16.0.0/normalization.generated.h"
#else
#error "TAU_PARSER_UNICODE_VERSION must be 170000 or 160000"
#endif

namespace idni::charclasses::unicode {

/// Writes the NFC form of valid UTF-8 @p in to @p out, one byte at a time.
/// Invalid UTF-8 gives an error with its byte offset and no output. Each
/// exit, also an exception, wipes the work buffers.
template <typename Out>
	requires requires(Out&& o, char c) { o(c); }
diagnostics::result<void> to_nfc(std::string_view in, Out&& out);

/// Returns the NFC form of valid UTF-8 @p in, or an error for invalid UTF-8.
diagnostics::result<std::string> to_nfc(std::string_view in);

/// The Canonical_Combining_Class of @p cp. A value above U+10FFFF gives 0.
uint8_t combining_class(char32_t cp);

} // namespace idni::charclasses::unicode

#include "unicode_normalization.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__UNICODE_NORMALIZATION_H__
