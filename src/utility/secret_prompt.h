// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__SECRET_PROMPT_H__
#define __IDNI__PARSER__UTILITY__SECRET_PROMPT_H__

#include <string_view>

#include "diagnostics.h"
#include "secret_bytes.h"

namespace idni {

/// The default maximum length of a secret line in bytes.
inline constexpr size_t secret_max_size = 4096;

/// Read one line of a secret from the terminal into secret_bytes: no
/// echo, no history. Call it from one thread at a time. A terminal lowers
/// @p max_size to the line it can give whole, see docs/secrets.md.
diagnostics::result<secret_bytes> read_secret(std::string_view prompt,
	size_t max_size = secret_max_size);

} // namespace idni

#include "secret_prompt.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__SECRET_PROMPT_H__
