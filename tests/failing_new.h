// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Replaces the global operator new, so a test can count the allocations and
// make one of them fail. Include it in one source file of a program only.

#ifndef __IDNI__PARSER__TESTS__FAILING_NEW_H__
#define __IDNI__PARSER__TESTS__FAILING_NEW_H__

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace {

std::atomic<std::size_t> new_calls = 0;
std::atomic<bool> count_new = false;
std::atomic<bool> fail_on_new = false;
std::atomic<std::size_t> fail_at = 0;

struct allocation_scope {
	explicit allocation_scope(std::size_t nth) {
		new_calls = 0;
		fail_at = nth;
		count_new = true;
	}
	~allocation_scope() {
		count_new = false;
		fail_at = 0;
	}
};

void* allocate(std::size_t n) noexcept {
	if (count_new && ++new_calls == fail_at) return nullptr;
	if (fail_on_new) return nullptr;
	return std::malloc(n ? n : 1);
}

} // namespace

void* operator new(std::size_t n) {
	if (void* p = allocate(n)) return p;
	throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
	if (void* p = allocate(n)) return p;
	throw std::bad_alloc();
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
	return allocate(n);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
	return allocate(n);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

#endif // __IDNI__PARSER__TESTS__FAILING_NEW_H__
