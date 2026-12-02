// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <ostream>
#include <sstream>
#include <string>
#include <type_traits>

#ifndef _WIN32
#	include <sys/mman.h>
#	include <sys/resource.h>
#	include <sys/wait.h>
#	include <unistd.h>
#endif
#ifdef __linux__
#	include <cstdio>
#	include <sys/utsname.h>
#endif

#include "format/json/json.h"
#include "utility/secret_bytes.h"
#include "secret_pages_test.h"
#include "secret_test.h"

using idni::secret_bytes;
using idni::diagnostics::code;
namespace json = idni::format::json;

template <typename T>
concept streamable = requires(std::ostream& os, const T& t) { os << t; };
template <typename T>
concept has_push_back = requires(T& t) { t.push_back('a'); };

// A secret must not reach a copy, a stream or a JSON value.
static_assert(!std::is_copy_constructible_v<secret_bytes>);
static_assert(!std::is_copy_assignable_v<secret_bytes>);
static_assert(std::is_nothrow_move_constructible_v<secret_bytes>);
static_assert(std::is_nothrow_move_assignable_v<secret_bytes>);
static_assert(streamable<std::string>);
static_assert(!streamable<secret_bytes>);
static_assert(!std::is_constructible_v<json::node, json::node::type, uint64_t,
	const secret_bytes&>);
static_assert(!std::is_invocable_v<decltype(&json::tree::build_string),
		const secret_bytes&>
	&& !std::is_invocable_v<decltype(&json::tree::build_number),
		const secret_bytes&>
	&& !std::is_invocable_v<decltype(&json::tree::build_bool),
		const secret_bytes&>);
static_assert(!std::is_convertible_v<const secret_bytes&, std::string>);
static_assert(!std::is_convertible_v<const secret_bytes&, std::string_view>);

// Each way to fill a secret reports a failed allocation, so no member can
// end the process on it.
static_assert(!std::is_constructible_v<secret_bytes, std::string_view>);
static_assert(!std::is_constructible_v<secret_bytes, const char*>);
static_assert(has_push_back<std::string>);
static_assert(!has_push_back<secret_bytes>);

// No size calculation wraps, also with a size of 32 bits.
template <typename S>
constexpr bool sizes_do_not_wrap() {
	using namespace idni::secret_detail;
	constexpr S max = static_cast<S>(-1), half = max / 2 + 1;
	constexpr S page = 4096, last = max - (page - 1);
	return whole_pages<S>(0, page) == page
		&& whole_pages<S>(1, page) == page
		&& whole_pages<S>(page, page) == page
		&& whole_pages<S>(page + 1, page) == 2 * page
		&& whole_pages<S>(last, page) == last
		&& whole_pages<S>(last + 1, page) == 0
		&& whole_pages<S>(max, page) == 0
		&& grown<S>(0) == 0 && grown<S>(page) == 2 * page
		&& grown<S>(half - page) == max - 2 * page + 1
		&& grown<S>(half) == max && grown<S>(last) == max;
}
static_assert(sizes_do_not_wrap<uint32_t>());
static_assert(sizes_do_not_wrap<uint64_t>());

namespace {

bool all_zero(const std::byte* p, size_t n) {
	for (size_t i = 0; i < n; ++i) if (p[i] != std::byte{ 0 }) return false;
	return true;
}

size_t page_bytes() { return idni::secret_detail::page_size(); }

void push_all(secret_bytes& s, size_t n) {
	bool added = true;
	for (size_t i = 0; i < n; ++i) added = added && s.try_push_back('g');
	REQUIRE(added);
}

// The next byte of @p s needs a growth.
void fill_page(secret_bytes& s) { push_all(s, page_bytes()); }

// The system locks @p size more bytes now.
bool lock_expected([[maybe_unused]] size_t size = page_bytes()) {
#if defined(_WIN32)
	return true;
#elif defined(__EMSCRIPTEN__)
	return false;
#else
	void* p = ::mmap(nullptr, size, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) return false;
	const bool locked = ::mlock(p, size) == 0;
	::munmap(p, size);
	return locked;
#endif
}

#ifdef __linux__
// The page of @p p is a page of the process.
bool is_mapped(const std::byte* p) {
	unsigned char state = 0;
	return ::mincore(const_cast<std::byte*>(p), page_bytes(), &state) == 0;
}

// The kernel flag @p flag of the pages that hold @p p.
bool has_vm_flag(const std::byte* p, const std::string& flag) {
	const auto address = reinterpret_cast<uintptr_t>(p);
	std::ifstream smaps("/proc/self/smaps");
	bool here = false;
	for (std::string line; std::getline(smaps, line);) {
		std::istringstream is(line);
		uintptr_t first = 0, last = 0;
		char dash = 0;
		if (is >> std::hex >> first >> dash >> last && dash == '-')
			here = first <= address && address < last;
		else if (here && line.starts_with("VmFlags:"))
			return (line + " ").find(" " + flag + " ")
				!= std::string::npos;
	}
	return false;
}

// MADV_WIPEONFORK came with Linux 4.14.
bool kernel_wipes_on_fork() {
	utsname u{};
	if (::uname(&u) != 0) return false;
	unsigned major = 0, minor = 0;
	if (std::sscanf(u.release, "%u.%u", &major, &minor) != 2) return false;
	return major > 4 || (major == 4 && minor >= 14);
}
#endif

} // namespace

TEST_SUITE("secret_bytes") {

TEST_CASE("empty") {
	secret_bytes s;
	CHECK(s.empty());
	CHECK(s.size() == 0);
	CHECK(s.view().empty());
	CHECK_FALSE(s.locked());
}

TEST_CASE("takes the bytes of a text") {
	secret_bytes s = test_secret("password");
	CHECK(s.size() == 8);
	CHECK(s.view() == "password");
}

TEST_CASE("a move leaves the source empty") {
	secret_bytes a = test_secret("key");
	const std::byte* data = a.bytes().data();
	secret_bytes b(std::move(a));
	CHECK(a.empty());
	CHECK(a.bytes().data() == nullptr);
	CHECK_FALSE(a.locked());
	CHECK(b.view() == "key");
	CHECK(b.bytes().data() == data);

	secret_bytes c = test_secret("other");
	c = std::move(b);
	CHECK(b.empty());
	CHECK(b.bytes().data() == nullptr);
	CHECK(c.view() == "key");
	CHECK(c.bytes().data() == data);
}

TEST_CASE("a self move keeps the bytes") {
	secret_bytes s = test_secret("key");
	const std::byte* data = s.bytes().data();
	secret_bytes& same = s;
	s = std::move(same);
	CHECK(s.bytes().data() == data);
	CHECK(s.size() == 3);
}

#ifdef __linux__
TEST_CASE("a move and a growth give the old pages back") {
	secret_bytes a = test_secret("key"), b = test_secret("other");
	const std::byte* old = b.bytes().data();
	REQUIRE(is_mapped(old));
	b = std::move(a);
	const bool kept_by_move = is_mapped(old);
	CHECK_FALSE(kept_by_move);

	secret_bytes s;
	fill_page(s);
	old = s.bytes().data();
	REQUIRE(s.try_push_back('g'));
	const bool kept_by_growth = is_mapped(old);
	CHECK_FALSE(kept_by_growth);
	CHECK(s.bytes().data() != old);
}

TEST_CASE("a release wipes the pages") {
	// the second mapping of the file shows the bytes after the release
	const size_t n = page_bytes();
	const int fd = ::memfd_create("secret", 0);
	REQUIRE(fd >= 0);
	const bool sized = ::ftruncate(fd, static_cast<off_t>(n)) == 0;
	void* a = ::mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	void* b = ::mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	::close(fd);
	REQUIRE(sized);
	REQUIRE(a != MAP_FAILED);
	REQUIRE(b != MAP_FAILED);
	std::memset(a, 'S', n);
	const auto* seen = static_cast<const std::byte*>(b);
	REQUIRE(seen[n - 1] == std::byte{ 'S' });
	idni::secret_detail::release(static_cast<std::byte*>(a), n, false);
	CHECK(all_zero(seen, n));
	::munmap(b, n);
}
#endif

TEST_CASE("clear sets the bytes to zero") {
	secret_bytes s = test_secret("secret");
	const std::byte* data = s.bytes().data();
	s.clear();
	CHECK(s.empty());
	// clear keeps the block, so the old bytes are still readable here.
	CHECK(all_zero(data, 6));
	REQUIRE(s.try_push_back('x'));
	CHECK(s.view() == "x");
}

TEST_CASE("pop_back drops the last byte") {
	secret_bytes s;
	REQUIRE(s.try_push_back('a'));
	REQUIRE(s.try_push_back('b'));
	REQUIRE(s.try_push_back('c'));
	const std::byte* data = s.bytes().data();
	s.pop_back();
	CHECK(s.size() == 2);
	CHECK(s.view() == "ab");
	CHECK(all_zero(data + 2, 1));
	secret_bytes e;
	e.pop_back();
	CHECK(e.empty());
}

TEST_CASE("try_push_back grows over several pages") {
	secret_bytes s;
	const size_t n = 3 * 4096 + 5;
	bool added = true;
	for (size_t i = 0; i < n; ++i)
		added = added && s.try_push_back(static_cast<char>('a' + i % 26));
	REQUIRE(added);
	REQUIRE(s.size() == n);
	bool same = true;
	for (size_t i = 0; i < n; ++i)
		same = same && s.view()[i] == static_cast<char>('a' + i % 26);
	CHECK(same);
	// the last growth holds the old block and the new block at one time
	size_t capacity = page_bytes(), held = capacity;
	while (capacity < n) held = capacity * 3, capacity *= 2;
	const bool locked = s.locked();
	s = secret_bytes();
	CHECK(locked == lock_expected(held));
}

TEST_CASE("the pages are locked and kept out of a core dump") {
	const bool expected = lock_expected();
	secret_bytes s = test_secret("key");
	CHECK(s.locked() == expected);
#ifdef __linux__
	CHECK(s.no_dump());
	CHECK(has_vm_flag(s.bytes().data(), "dd"));
	secret_bytes moved(std::move(s));
	CHECK(moved.no_dump());
	CHECK_FALSE(s.no_dump());
	s = std::move(moved);
	CHECK(s.no_dump());
	CHECK_FALSE(moved.no_dump());
	secret_bytes grown;
	push_all(grown, 5000);
	CHECK(grown.no_dump());
#endif
}

// Emscripten defines the flag but has no fork.
#if defined(MADV_WIPEONFORK) && !defined(__EMSCRIPTEN__)
TEST_CASE("a forked child sees zero bytes") {
	secret_bytes s = test_secret("key");
#ifdef __linux__
	if (kernel_wipes_on_fork()) {
		CHECK(s.wiped_on_fork());
		CHECK(has_vm_flag(s.bytes().data(), "wf"));
		auto zeroed = secret_bytes::zeroed(64);
		REQUIRE(zeroed.has_value());
		CHECK(zeroed->wiped_on_fork());
		secret_bytes moved(std::move(s));
		CHECK(moved.wiped_on_fork());
		s = std::move(moved);
		CHECK(s.wiped_on_fork());
		secret_bytes grown;
		push_all(grown, 5000);
		CHECK(grown.wiped_on_fork());
	}
#endif
	if (!s.wiped_on_fork()) {
		MESSAGE("skipped: the kernel refuses MADV_WIPEONFORK");
		return;
	}
	const pid_t pid = ::fork();
	if (pid == 0) ::_exit(all_zero(s.bytes().data(), s.size()) ? 0 : 1);
	REQUIRE(pid > 0);
	int status = 0;
	REQUIRE(::waitpid(pid, &status, 0) == pid);
	REQUIRE(WIFEXITED(status));
	CHECK(WEXITSTATUS(status) == 0);
	CHECK(s.view() == "key");
}
#endif

// A process that may lock memory with no limit ignores RLIMIT_MEMLOCK.
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
TEST_CASE("a refused lock gives locked() false and keeps the bytes") {
	const pid_t pid = ::fork();
	if (pid == 0) {
		const rlimit none{ 0, 0 };
		if (::setrlimit(RLIMIT_MEMLOCK, &none) != 0) ::_exit(3);
		const long page = ::sysconf(_SC_PAGESIZE);
		if (page <= 0) ::_exit(4);
		const size_t size = static_cast<size_t>(page);
		void* probe = ::mmap(nullptr, size, PROT_READ | PROT_WRITE,
			MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (probe == MAP_FAILED) ::_exit(4);
		const bool may_lock = ::mlock(probe, size) == 0;
		::munmap(probe, size);
		if (may_lock) ::_exit(2);
		const auto s = secret_bytes::copy_of("key");
		if (!s.has_value()) ::_exit(6);
		if (s->locked()) ::_exit(5);
		::_exit(s->view() == "key" ? 0 : 1);
	}
	REQUIRE(pid > 0);
	int status = 0;
	REQUIRE(::waitpid(pid, &status, 0) == pid);
	REQUIRE(WIFEXITED(status));
	if (WEXITSTATUS(status) == 2) {
		MESSAGE("skipped: the process locks memory with no limit");
		return;
	}
	CHECK(WEXITSTATUS(status) == 0);
}
#endif

TEST_CASE("idni::wipe sets the bytes of a buffer to zero") {
	char text[] = "s3cret";
	idni::wipe(reinterpret_cast<std::byte*>(text), sizeof(text));
	CHECK(all_zero(reinterpret_cast<const std::byte*>(text), sizeof(text)));
}

TEST_CASE("zeroed gives n zero bytes") {
	const bool expected = lock_expected();
	auto r = secret_bytes::zeroed(64);
	REQUIRE(r.has_value());
	CHECK(r->size() == 64);
	CHECK(all_zero(r->bytes().data(), r->size()));
	CHECK(r->locked() == expected);
#ifdef __linux__
	CHECK(r->no_dump());
#endif
}

TEST_CASE("zeroed of 0 bytes is empty") {
	auto r = secret_bytes::zeroed(0);
	REQUIRE(r.has_value());
	CHECK(r->empty());
	CHECK(r->bytes().data() == nullptr);
	CHECK_FALSE(r->locked());
}

TEST_CASE("copy_of takes the bytes of a text") {
	auto r = secret_bytes::copy_of("password");
	REQUIRE(r.has_value());
	CHECK(r->size() == 8);
	CHECK(r->view() == "password");
	auto e = secret_bytes::copy_of("");
	REQUIRE(e.has_value());
	CHECK(e->empty());
	CHECK(e->bytes().data() == nullptr);
}

TEST_CASE("a write through mutable_bytes shows in bytes") {
	auto r = secret_bytes::zeroed(4);
	REQUIRE(r.has_value());
	auto out = r->mutable_bytes();
	REQUIRE(out.size() == 4);
	std::memcpy(out.data(), "abcd", 4);
	CHECK(r->view() == "abcd");
	CHECK(r->bytes().data() == out.data());
}

TEST_CASE("clear wipes a byte past the size") {
	auto r = secret_bytes::zeroed(4);
	REQUIRE(r.has_value());
	auto kept = r->mutable_bytes();
	r->pop_back();
	// clear keeps the block, so the write and the read are in its pages
	kept[3] = std::byte{ 'S' };
	r->clear();
	CHECK(all_zero(kept.data(), kept.size()));
}

TEST_CASE("a moved factory secret keeps its bytes") {
	auto r = secret_bytes::copy_of("key");
	REQUIRE(r.has_value());
	const std::byte* data = r->bytes().data();
	secret_bytes s(std::move(*r));
	CHECK(r->empty());
	CHECK(s.view() == "key");
	CHECK(s.bytes().data() == data);
}

TEST_CASE("a failed allocation gives out_of_memory") {
	// SIZE_MAX rounded up to whole pages overflows a size
	for (size_t n : { size_t{ SIZE_MAX / 2 }, size_t{ SIZE_MAX } }) {
		auto r = secret_bytes::zeroed(n);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == code::out_of_memory);
	}
	CHECK(std::string(idni::diagnostics::code_name(code::out_of_memory))
		== "Out of memory.");
}

#ifdef SECRET_PAGES_CAN_FAIL
TEST_CASE("try_push_back gives false for the first byte with no page") {
	secret_bytes s;
	{
		const no_secret_pages none(1);
		CHECK_FALSE(s.try_push_back('a'));
	}
	CHECK(s.empty());
	CHECK(s.bytes().data() == nullptr);
	CHECK(s.try_push_back('a'));
	CHECK(s.view() == "a");
}

TEST_CASE("try_push_back keeps the bytes when a growth gets no pages") {
	secret_bytes s;
	fill_page(s);
	const std::byte* data = s.bytes().data();
	{
		const no_secret_pages none(2);
		CHECK_FALSE(s.try_push_back('x'));
		CHECK_FALSE(s.try_push_back('x'));
	}
	CHECK(s.bytes().data() == data);
	const bool kept = s.view() == std::string(page_bytes(), 'g');
	CHECK(kept);
	CHECK(s.try_push_back('x'));
	CHECK(s.size() == page_bytes() + 1);
	CHECK(s.view().back() == 'x');
}

TEST_CASE("copy_of with no page gives out_of_memory") {
	const no_secret_pages none(1);
	auto r = secret_bytes::copy_of("password");
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::out_of_memory);
}
#endif

TEST_CASE("constant_time_equal") {
	secret_bytes a = test_secret("token"), b = test_secret("token"),
		c = test_secret("tokem"), d = test_secret("tok");
	CHECK(idni::constant_time_equal(a.bytes(), b.bytes()));
	CHECK_FALSE(idni::constant_time_equal(a.bytes(), c.bytes()));
	// the page behind a shorter text holds zero bytes, so it comes first too
	CHECK_FALSE(idni::constant_time_equal(d.bytes(), a.bytes()));
	CHECK_FALSE(idni::constant_time_equal(secret_bytes().bytes(), a.bytes()));
	CHECK_FALSE(idni::constant_time_equal(a.bytes(), d.bytes()));
	CHECK(idni::constant_time_equal(secret_bytes().bytes(), secret_bytes().bytes()));
}

}
