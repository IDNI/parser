// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// With fixture_slow_keys, a read of stdin gives at most 8 bytes and waits
// after a CR, so the keys behind an Enter stay in the terminal. This file
// includes no unistd.h, because that header can define read inline.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) \
	|| __has_feature(memory_sanitizer)
#define FIXTURE_SANITIZER 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define FIXTURE_SANITIZER 1
#endif
#if defined(__linux__)
#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstring>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>

extern "C" {

long syscall(long number, ...);

int fixture_slow_keys = 0;
int fixture_hold_threads = 0;
int fixture_cr_columns = 0, fixture_cr_lines = 0;
// the fixture program gives TIOCGWINSZ, because its header declares ioctl
extern const unsigned long fixture_tiocgwinsz;
static std::atomic<bool> cr_read{ false };

ssize_t read(int fd, void* buf, size_t n) {
	const bool slow = fd == 0 && fixture_slow_keys != 0;
	if (slow && n > 8) n = 8;
	const ssize_t got = syscall(SYS_read, fd, buf, n);
	const bool cr = fd == 0 && got > 0
		&& std::memchr(buf, '\r', static_cast<size_t>(got));
	if (cr && fixture_cr_lines != 0) cr_read.store(true);
	if (slow && cr) {
		const timespec wait{ 0, 200000000 };
		nanosleep(&wait, nullptr);
	}
	return got;
}

// An evaluation that changes the size ends before the loop sees the resize.
void fixture_change_size() {
	if (fixture_cr_lines != 0) cr_read.store(true);
}

// With fixture_cr_lines, the terminal size changes when a read of stdin gets
// a CR, so the loop handles Enter before it sees the resize.
int ioctl(int fd, unsigned long request, ...) {
	va_list args;
	va_start(args, request);
	void* arg = va_arg(args, void*);
	va_end(args);
	const long done = syscall(SYS_ioctl, fd, request, arg);
	if (done == 0 && request == fixture_tiocgwinsz && cr_read.load()) {
		// struct winsize starts with the rows and the columns
		auto* size = static_cast<unsigned short*>(arg);
		size[0] = static_cast<unsigned short>(fixture_cr_lines);
		size[1] = static_cast<unsigned short>(fixture_cr_columns);
	}
	return static_cast<int>(done);
}

// A sanitizer starts each thread through its own pthread_create.
extern const int fixture_can_hold_threads;
#ifdef FIXTURE_SANITIZER
const int fixture_can_hold_threads = 0;
#else
const int fixture_can_hold_threads = 1;

// the pthread.h of glibc declares the function noexcept
#ifdef __GLIBC__
#define FIXTURE_NOEXCEPT noexcept
#else
#define FIXTURE_NOEXCEPT
#endif

// With fixture_hold_threads, the thread that starts a thread waits, so a new
// worker ends its first job before the loop of the screen draws.
int pthread_create(pthread_t* thread, const pthread_attr_t* attr,
	void* (*start)(void*), void* arg) FIXTURE_NOEXCEPT
{
	using create_fn = int (*)(pthread_t*, const pthread_attr_t*,
		void* (*)(void*), void*);
	static const create_fn next = reinterpret_cast<create_fn>(
		dlsym(RTLD_NEXT, "pthread_create"));
	// a static link has no next function
	if (!next) return EAGAIN;
	const int started = next(thread, attr, start, arg);
	if (started == 0 && fixture_hold_threads != 0) {
		const timespec wait{ 0, 400000000 };
		nanosleep(&wait, nullptr);
	}
	return started;
}
#endif

} // extern "C"
#endif
