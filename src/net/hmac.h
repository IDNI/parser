// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__HMAC_H__
#define __IDNI__PARSER__NET__HMAC_H__

#ifdef __EMSCRIPTEN__
#error "The browser build has no hmac_sha256"
#endif

#include <cstddef>
#include <span>

#include "utility/diagnostics.h"
#include "utility/secret_bytes.h"

namespace idni {

/// HMAC-SHA256 of @p message with @p key, as 32 bytes in secret_bytes.
[[nodiscard]] diagnostics::result<secret_bytes> hmac_sha256(
	std::span<const std::byte> key,
	std::span<const std::byte> message);

} // namespace idni

#endif // __IDNI__PARSER__NET__HMAC_H__
