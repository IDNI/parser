// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__SECRET_BYTES_TMPL_H__
#define __IDNI__PARSER__UTILITY__SECRET_BYTES_TMPL_H__

#include "secret_bytes.h"

#include <cstdlib>
#include <cstring>
#include <limits>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#	include <windows.h>
#else
#	include <sys/mman.h>
#	include <unistd.h>
#endif

#include "../parser_strings.h"

namespace idni {

// One definition for every translation unit, so no unnamed namespace.
namespace secret_detail {

struct block {
	std::byte* data = nullptr;
	size_t capacity = 0;
	bool locked = false;
	bool no_dump = false;
	bool wiped_on_fork = false;
};

inline size_t page_size() {
#ifdef _WIN32
	SYSTEM_INFO info;
	GetSystemInfo(&info);
	return info.dwPageSize;
#else
	const long size = sysconf(_SC_PAGESIZE);
	return size > 0 ? static_cast<size_t>(size) : 4096;
#endif
}

// The compiler cannot drop a write through a volatile pointer.
inline void wipe(std::byte* data, size_t size) noexcept {
#ifdef _WIN32
	if (data) SecureZeroMemory(data, size);
#else
	volatile std::byte* p = data;
	for (size_t i = 0; i < size; ++i) p[i] = std::byte{ 0 };
#endif
}

// The size of the whole pages for @p size bytes, at least one page. 0 when
// the round up does not fit. A template, so a test checks 32 bits too.
template <typename S>
constexpr S whole_pages(S size, S page) {
	if (size == 0) return page;
	if (size > std::numeric_limits<S>::max() - (page - 1)) return 0;
	return (size + page - 1) / page * page;
}

// The double of @p capacity. The largest size when it does not fit, which
// no allocation gives, so a growth never makes a block smaller.
template <typename S>
constexpr S grown(S capacity) {
	constexpr S max = std::numeric_limits<S>::max();
	return capacity > max / 2 ? max : capacity * 2;
}

// Whole pages of its own, so a lock or a no-dump mark covers no other data.
// The block has no data when the system gives no pages.
inline block try_allocate(size_t size) {
	block b;
	const size_t capacity = whole_pages(size, page_size());
	if (capacity == 0) return b;
#ifdef _WIN32
	void* p = VirtualAlloc(nullptr, capacity, MEM_COMMIT | MEM_RESERVE,
		PAGE_READWRITE);
	if (!p) return b;
	b.locked = VirtualLock(p, capacity) != 0;
#else
	void* p = mmap(nullptr, capacity, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) return b;
#	ifndef __EMSCRIPTEN__
	// wasm memory is one linear buffer, with no pages to lock or advise.
	b.locked = mlock(p, capacity) == 0;
#	ifdef MADV_DONTDUMP
	b.no_dump = madvise(p, capacity, MADV_DONTDUMP) == 0;
#	endif
#	ifdef MADV_WIPEONFORK
	// A child gets no lock, so it gets zero pages instead of the secret.
	b.wiped_on_fork = madvise(p, capacity, MADV_WIPEONFORK) == 0;
#	endif
#	endif
#endif
	b.data = static_cast<std::byte*>(p);
	b.capacity = capacity;
	return b;
}

// push_back cannot report an error, so a failed allocation ends the program.
inline block allocate(size_t size) {
	block b = try_allocate(size);
	if (!b.data) std::abort();
	return b;
}

inline void release(std::byte* data, size_t capacity,
	[[maybe_unused]] bool locked) noexcept
{
	if (!data) return;
	wipe(data, capacity);
#ifdef _WIN32
	if (locked) VirtualUnlock(data, capacity);
	VirtualFree(data, 0, MEM_RELEASE);
#else
#	ifndef __EMSCRIPTEN__
	if (locked) munlock(data, capacity);
#	endif
	munmap(data, capacity);
#endif
}

} // namespace secret_detail

// The public name of the wipe, for the own copies of a secret.
using secret_detail::wipe;

inline secret_bytes::secret_bytes(std::string_view text) {
	if (text.empty()) return;
	secret_detail::block b = secret_detail::allocate(text.size());
	std::memcpy(b.data, text.data(), text.size());
	data_ = b.data;
	size_ = text.size();
	capacity_ = b.capacity;
	locked_ = b.locked;
	no_dump_ = b.no_dump;
	wiped_on_fork_ = b.wiped_on_fork;
}

inline diagnostics::result<secret_bytes> secret_bytes::zeroed(size_t n) {
	using label = parser_strings::label;
	diagnostics::result<secret_bytes> r;
	secret_bytes s;
	if (n == 0) return r.with_value(std::move(s));
	// New pages from mmap and VirtualAlloc hold zero bytes.
	const secret_detail::block b = secret_detail::try_allocate(n);
	if (!b.data) return r.with_error(diagnostics::code::out_of_memory,
		parser_strings::messages::secret_out_of_memory,
		{ { label::size, n } });
	s.data_ = b.data;
	s.size_ = n;
	s.capacity_ = b.capacity;
	s.locked_ = b.locked;
	s.no_dump_ = b.no_dump;
	s.wiped_on_fork_ = b.wiped_on_fork;
	return r.with_value(std::move(s));
}

inline diagnostics::result<secret_bytes> secret_bytes::copy_of(
	std::string_view text)
{
	diagnostics::result<secret_bytes> r = zeroed(text.size());
	if (r.has_value() && !text.empty())
		std::memcpy(r->data_, text.data(), text.size());
	return r;
}

inline secret_bytes::~secret_bytes() {
	secret_detail::release(data_, capacity_, locked_);
}

inline secret_bytes::secret_bytes(secret_bytes&& that) noexcept
	: data_(that.data_), size_(that.size_), capacity_(that.capacity_),
	  locked_(that.locked_), no_dump_(that.no_dump_),
	  wiped_on_fork_(that.wiped_on_fork_)
{
	that.data_ = nullptr;
	that.size_ = that.capacity_ = 0;
	that.locked_ = that.no_dump_ = that.wiped_on_fork_ = false;
}

inline secret_bytes& secret_bytes::operator=(secret_bytes&& that) noexcept {
	if (this == &that) return *this;
	secret_detail::release(data_, capacity_, locked_);
	data_ = that.data_;
	size_ = that.size_;
	capacity_ = that.capacity_;
	locked_ = that.locked_;
	no_dump_ = that.no_dump_;
	wiped_on_fork_ = that.wiped_on_fork_;
	that.data_ = nullptr;
	that.size_ = that.capacity_ = 0;
	that.locked_ = that.no_dump_ = that.wiped_on_fork_ = false;
	return *this;
}

inline void secret_bytes::push_back(char c) {
	if (size_ == capacity_) {
		secret_detail::block b = secret_detail::allocate(
			secret_detail::grown(capacity_));
		if (size_) std::memcpy(b.data, data_, size_);
		secret_detail::release(data_, capacity_, locked_);
		data_ = b.data;
		capacity_ = b.capacity;
		locked_ = b.locked;
		no_dump_ = b.no_dump;
		wiped_on_fork_ = b.wiped_on_fork;
	}
	data_[size_++] = static_cast<std::byte>(c);
}

inline void secret_bytes::pop_back() noexcept {
	if (size_ == 0) return;
	--size_;
	secret_detail::wipe(data_ + size_, 1);
}

inline void secret_bytes::clear() noexcept {
	// a span that a caller keeps too long can write past the size
	secret_detail::wipe(data_, capacity_);
	size_ = 0;
}

inline bool constant_time_equal(std::span<const std::byte> a,
	std::span<const std::byte> b) noexcept
{
	if (a.size() != b.size()) return false;
	// A volatile sum, so the compiler cannot stop at the first difference.
	volatile unsigned char diff = 0;
	for (size_t i = 0; i < a.size(); ++i)
		diff = static_cast<unsigned char>(
			diff | std::to_integer<unsigned char>(a[i] ^ b[i]));
	return diff == 0;
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__SECRET_BYTES_TMPL_H__
