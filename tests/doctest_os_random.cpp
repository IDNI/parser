// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "utility/os_random.h"

using idni::os_random_bytes;
using idni::random_secret;
using idni::random_source;
namespace diagnostics = idni::diagnostics;

namespace {

bool all_zero(std::span<const std::byte> s) {
	return std::all_of(s.begin(), s.end(),
		[](std::byte b) { return b == std::byte{ 0 }; });
}

} // namespace

TEST_SUITE("os_random") {

TEST_CASE("two fills of 32 bytes differ") {
	std::array<std::byte, 32> a{}, b{};
	REQUIRE(os_random_bytes(a).has_value());
	REQUIRE(os_random_bytes(b).has_value());
	CHECK(a != b);
	CHECK_FALSE(all_zero(a));
}

TEST_CASE("a fill of 0 bytes succeeds") {
	auto r = os_random_bytes({});
	CHECK(r.has_value());
	CHECK_FALSE(r.report().has_error());
}

TEST_CASE("a fill of 1 MiB fills every part") {
	std::vector<std::byte> v(1 << 20);
	REQUIRE(os_random_bytes(v).has_value());
	// Each 4 KiB part of random bytes is all zero with no real chance.
	bool every_part = true;
	for (size_t i = 0; i < v.size(); i += 4096)
		every_part = every_part
			&& !all_zero(std::span<const std::byte>(v).subspan(i, 4096));
	CHECK(every_part);
}

TEST_CASE("random_secret gives n random bytes") {
	auto a = random_secret(32);
	auto b = random_secret(32);
	auto c = random_secret(32, os_random_bytes);
	REQUIRE(a.has_value());
	REQUIRE(b.has_value());
	REQUIRE(c.has_value());
	CHECK(a->size() == 32);
	CHECK_FALSE(all_zero(a->bytes()));
	CHECK_FALSE(std::equal(a->bytes().begin(), a->bytes().end(),
		b->bytes().begin()));
	CHECK_FALSE(std::equal(a->bytes().begin(), a->bytes().end(),
		c->bytes().begin()));
}

TEST_CASE("random_secret of 0 bytes is empty") {
	auto r = random_secret(0);
	REQUIRE(r.has_value());
	CHECK(r->empty());
}

TEST_CASE("random_secret keeps the out_of_memory report") {
	auto r = random_secret(SIZE_MAX / 2);
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code()
		== idni::diagnostics::code::out_of_memory);
}

TEST_CASE("random_secret keeps the report of a failed source") {
	bool called = false;
	const random_source failing = [&called](std::span<std::byte>) {
		called = true;
		diagnostics::result<void> r;
		return r.with_error(diagnostics::code::entropy_unavailable,
			"the test source fails");
	};
	auto r = random_secret(16, failing);
	CHECK(called);
	CHECK_FALSE(r.has_value());
	REQUIRE(r.report().nodes().size() == 1);
	CHECK(r.report().first_error_code()
		== diagnostics::code::entropy_unavailable);
	CHECK(r.report().str(r.report().nodes()[0].key)
		== "the test source fails");
}

TEST_CASE("random_secret takes the bytes of its source") {
	const random_source pattern = [](std::span<std::byte> out) {
		for (size_t i = 0; i != out.size(); ++i)
			out[i] = static_cast<std::byte>(i * 7 + 1);
		diagnostics::result<void> r;
		return r.with_value();
	};
	auto r = random_secret(64, pattern);
	REQUIRE(r.has_value());
	REQUIRE(r->size() == 64);
	bool same = true;
	for (size_t i = 0; i != 64; ++i)
		same = same && r->bytes()[i] == static_cast<std::byte>(i * 7 + 1);
	CHECK(same);
}

TEST_CASE("random_secret with an empty source gives invalid_argument") {
	auto r = random_secret(8, random_source{});
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code()
		== diagnostics::code::invalid_argument);
}

}
