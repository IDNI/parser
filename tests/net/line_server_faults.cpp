// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <atomic>
#include <cstddef>

#include "net/line_server_seam.h"

namespace idni {

namespace {

// Zero keeps the normal linger time.
std::atomic<size_t> test_linger_ms{ 0 };
std::atomic<size_t> test_failed_pipe_creates{ 0 };

} // namespace

std::chrono::milliseconds line_server_linger_wait(
	std::chrono::milliseconds normal)
{
	const size_t ms = test_linger_ms.load();
	return ms == 0 ? normal : std::chrono::milliseconds(ms);
}

bool line_server_pipe_create_fails() {
	size_t n = test_failed_pipe_creates.load();
	while (n != 0)
		if (test_failed_pipe_creates.compare_exchange_weak(n, n - 1))
			return true;
	return false;
}

void line_server_test_fail_pipe_creates(size_t n) {
	test_failed_pipe_creates = n;
}

void line_server_test_linger_ms(size_t ms) { test_linger_ms = ms; }

} // namespace idni
