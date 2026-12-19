// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__OS_RANDOM_H__
#define __IDNI__PARSER__UTILITY__OS_RANDOM_H__

#include <cstddef>
#include <functional>
#include <span>

#include "diagnostics.h"
#include "secret_bytes.h"

namespace idni {

/// Fills @p out from the entropy source of the system: BCryptGenRandom on
/// Windows, getrandom on Linux and /dev/urandom elsewhere. A failure or a
/// short read gives code::entropy_unavailable. No weaker source takes over.
diagnostics::result<void> os_random_bytes(std::span<std::byte> out);

/// A source of random bytes. It fills the whole span, or it gives an
/// error. os_random_bytes is the source of production code. A test passes
/// a source that fails, to reach the error path of its caller.
using random_source =
	std::function<diagnostics::result<void>(std::span<std::byte>)>;

/// A new secret of @p n random bytes, filled in place. A failed allocation
/// gives code::out_of_memory, a failed fill code::entropy_unavailable.
diagnostics::result<secret_bytes> random_secret(size_t n);

/// A new secret of @p n bytes from @p source, filled in place. An empty
/// source gives code::invalid_argument, a failed allocation out_of_memory.
/// A failed fill drops the secret and keeps the report of the source.
diagnostics::result<secret_bytes> random_secret(size_t n,
	const random_source& source);

} // namespace idni

#include "os_random.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__OS_RANDOM_H__
