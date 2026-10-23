// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Lets a test refuse the pages of a secret. Include it in one source file
// of the program only, because it defines mmap().

#ifndef __IDNI__PARSER__TESTS__SECRET_PAGES_TEST_H__
#define __IDNI__PARSER__TESTS__SECRET_PAGES_TEST_H__

#include <atomic>
#include <cstddef>

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#	define SECRET_PAGES_SANITIZER 1
#elif defined(__has_feature)
#	if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) \
		|| __has_feature(memory_sanitizer)
#		define SECRET_PAGES_SANITIZER 1
#	endif
#endif

// A sanitizer has its own mmap(). A 32-bit SYS_mmap takes its arguments in
// a struct.
#if defined(__linux__) && defined(__GLIBC__) && defined(__LP64__) \
	&& !defined(SECRET_PAGES_SANITIZER)
#	define SECRET_PAGES_CAN_FAIL 1
#	include <cerrno>
#	include <sys/mman.h>
#	include <sys/syscall.h>
#	include <unistd.h>

// The size of the mmap() calls that fail, or 0.
inline std::atomic<size_t> failing_map_size{ 0 };

extern "C" void* mmap(void* at, size_t n, int prot, int flags, int fd,
	off_t offset) noexcept
{
	if (n != 0 && n == failing_map_size) {
		errno = ENOMEM;
		return MAP_FAILED;
	}
	return reinterpret_cast<void*>(
		::syscall(SYS_mmap, at, n, prot, flags, fd, offset));
}

// While it lives, no block of @p pages pages is there. A secret takes one
// page for its first byte and two pages for its first growth.
struct no_secret_pages {
	explicit no_secret_pages(size_t pages) {
		failing_map_size = pages
			* static_cast<size_t>(::sysconf(_SC_PAGESIZE));
	}
	~no_secret_pages() { failing_map_size = 0; }
	no_secret_pages(const no_secret_pages&) = delete;
	no_secret_pages& operator=(const no_secret_pages&) = delete;
};
#endif

#endif // __IDNI__PARSER__TESTS__SECRET_PAGES_TEST_H__
