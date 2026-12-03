// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// With fixture_slow_keys, a read of stdin gives at most 8 bytes and waits
// after a CR, so the keys behind an Enter stay in the terminal. This file
// includes no unistd.h, because that header can define read inline.
#if defined(__linux__)
#include <cstring>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>

extern "C" {

long syscall(long number, ...);

int fixture_slow_keys = 0;

ssize_t read(int fd, void* buf, size_t n) {
	const bool slow = fd == 0 && fixture_slow_keys != 0;
	if (slow && n > 8) n = 8;
	const ssize_t got = syscall(SYS_read, fd, buf, n);
	if (slow && got > 0 && std::memchr(buf, '\r', static_cast<size_t>(got))) {
		const timespec wait{ 0, 200000000 };
		nanosleep(&wait, nullptr);
	}
	return got;
}

} // extern "C"
#endif
