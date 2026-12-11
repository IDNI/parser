// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__OS_RANDOM_TMPL_H__
#define __IDNI__PARSER__UTILITY__OS_RANDOM_TMPL_H__

#include "os_random.h"

#include <algorithm>
#include <cstdint>
#include <limits>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#	include <windows.h>
#	include <bcrypt.h>
#else
#	include <cerrno>
#	include <fcntl.h>
#	include <unistd.h>
#	if defined(__linux__)
#		include <sys/random.h>
#	endif
#endif

#include "../parser_strings.h"

namespace idni {

namespace detail {

inline diagnostics::result<void> entropy_error(size_t n, int64_t number) {
	using label = parser_strings::label;
	diagnostics::result<void> r;
	return r.with_error(diagnostics::code::entropy_unavailable,
		parser_strings::messages::entropy_unavailable,
		{ { label::size, n }, { label::error_number, number } });
}

} // namespace detail

inline diagnostics::result<void> os_random_bytes(std::span<std::byte> out) {
	diagnostics::result<void> r;
	const size_t n = out.size();
	unsigned char* p = reinterpret_cast<unsigned char*>(out.data());
#ifdef _WIN32
	// BCryptGenRandom takes a ULONG length.
	size_t got = 0;
	while (got != n) {
		const ULONG chunk = static_cast<ULONG>(std::min<size_t>(n - got,
			std::numeric_limits<ULONG>::max()));
		const NTSTATUS status = ::BCryptGenRandom(nullptr, p + got, chunk,
			BCRYPT_USE_SYSTEM_PREFERRED_RNG);
		if (status != 0) return detail::entropy_error(n, status);
		got += chunk;
	}
	return r.with_value();
#else
	size_t got = 0;
#	if defined(__linux__)
	// getrandom is the direct Linux source. Only a missing syscall falls
	// through to /dev/urandom.
	while (got != n) {
		const ssize_t k = ::getrandom(p + got, n - got, 0);
		if (k < 0) {
			if (errno == EINTR) continue;
			if (errno == ENOSYS && got == 0) break;
			return detail::entropy_error(n, errno);
		}
		if (k == 0) return detail::entropy_error(n, 0);
		got += static_cast<size_t>(k);
	}
	if (got == n) return r.with_value();
#	endif
	// a child of a fork in another thread must not inherit the fd
	const int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (fd < 0) return detail::entropy_error(n, errno);
	while (got != n) {
		const ssize_t k = ::read(fd, p + got, n - got);
		if (k < 0 && errno == EINTR) continue;
		if (k <= 0) {
			const int number = k < 0 ? errno : 0;
			::close(fd);
			return detail::entropy_error(n, number);
		}
		got += static_cast<size_t>(k);
	}
	::close(fd);
	return r.with_value();
#endif
}

inline diagnostics::result<secret_bytes> random_secret(size_t n,
	const random_source& source)
{
	if (!source) {
		diagnostics::result<secret_bytes> r;
		return r.with_error(diagnostics::code::invalid_argument,
			parser_strings::messages::random_source_empty);
	}
	diagnostics::result<secret_bytes> r = secret_bytes::zeroed(n);
	// A failed fill drops the secret, and its pages are wiped.
	if (r.has_value()) r.merge(source(r->mutable_bytes()));
	return r;
}

inline diagnostics::result<secret_bytes> random_secret(size_t n) {
	return random_secret(n, os_random_bytes);
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__OS_RANDOM_TMPL_H__
