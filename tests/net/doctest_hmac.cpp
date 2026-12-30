// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/hmac.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "secret_pages_test.h"
#include "utility/hex.h"

using namespace idni;

static std::span<const std::byte> bytes_of(std::string_view text) {
	return std::as_bytes(std::span(text));
}

// The HMAC as hex, or "" after an error.
static std::string hmac_hex(std::string_view key, std::string_view message) {
	auto r = hmac_sha256(bytes_of(key), bytes_of(message));
	std::string out;
	if (r.has_value()) append_hex(out, r->bytes());
	return out;
}

// The test cases 1 to 7 of RFC 4231. Case 5 gives only the first 128 bits.
TEST_CASE("hmac_sha256 gives the RFC 4231 values") {
	struct row { std::string key, message; std::string_view hex; };
	std::string counted_key;
	for (char c = 1; c <= 25; ++c) counted_key += c;
	const std::vector<row> rows{
		{ std::string(20, '\x0b'), "Hi There",
			"b0344c61d8db38535ca8afceaf0bf12b"
			"881dc200c9833da726e9376c2e32cff7" },
		{ "Jefe", "what do ya want for nothing?",
			"5bdcc146bf60754e6a042426089575c7"
			"5a003f089d2739839dec58b964ec3843" },
		{ std::string(20, '\xaa'), std::string(50, '\xdd'),
			"773ea91e36800e46854db8ebd09181a7"
			"2959098b3ef8c122d9635514ced565fe" },
		{ counted_key, std::string(50, '\xcd'),
			"82558a389a443c0ea4cc819899f2083a"
			"85f0faa3e578f8077a2e3ff46729665b" },
		{ std::string(20, '\x0c'), "Test With Truncation",
			"a3b6167473100ee06e0c796c2955552b" },
		{ std::string(131, '\xaa'),
			"Test Using Larger Than Block-Size Key - Hash Key First",
			"60e431591ee0b67f0d8a26aacbf5b77f"
			"8e0bc6213728c5140546040f0ee37f54" },
		{ std::string(131, '\xaa'),
			"This is a test using a larger than block-size key and a "
			"larger than block-size data. The key needs to be hashed "
			"before being used by the HMAC algorithm.",
			"9b09ffa71b942fcb27635fbcd5b0e944"
			"bfdc63644f0713938a7f51535c3a35e2" },
	};
	for (size_t i = 0; i != rows.size(); ++i) {
		CAPTURE(i);
		const std::string hex = hmac_hex(rows[i].key, rows[i].message);
		CHECK(hex.size() == 64);
		CHECK(hex.substr(0, rows[i].hex.size()) == rows[i].hex);
	}
}

TEST_CASE("hmac_sha256 takes an empty message and an empty key") {
	CHECK(hmac_hex("key", "") == "5d5d139563c95b5967b9bd9a8c9b233a"
		"9dedb45072794cd232dc1b74832607d0");
	CHECK(hmac_hex("", "message") == "eb08c1f56d5ddee07f7bdf80468083da"
		"06b64cf4fac64fe3a90883df5feacae4");
	const std::string_view both = "b613679a0814d9ec772f95d778c35fc5"
		"ff1697c493715653c6c712144292c5ad";
	CHECK(hmac_hex("", "") == both);
	auto r = hmac_sha256({}, {});
	REQUIRE(r.has_value());
	std::string hex;
	append_hex(hex, r->bytes());
	CHECK(hex == both);
}

TEST_CASE("hmac_sha256 takes a key around the block size of 64 bytes") {
	CHECK(hmac_hex(std::string(64, 'k'), "message")
		== "890f3a16e0ca0aaa3bf180f70fa8e397"
			"0b3fd6505e98fde157988dcc19d1685c");
	CHECK(hmac_hex(std::string(65, 'k'), "message")
		== "0c256505306af48015530c139bb7add5"
			"ad7a6a9291cd511278a067e765816fbd");
}

TEST_CASE("hmac_sha256 keeps the zero bytes of the key and the message") {
	using namespace std::string_view_literals;
	CHECK(hmac_hex("k\0a"sv, "m\0a"sv)
		== "b509204fee56d179bc172a80aa2ec131"
			"fcb1eaad87c63b6a60017fb510518fad");
}

TEST_CASE("constant_time_equal compares two proofs") {
	const auto key = bytes_of("key"), nonce = bytes_of("nonce");
	auto a = hmac_sha256(key, nonce), b = hmac_sha256(key, nonce);
	REQUIRE(a.has_value());
	REQUIRE(b.has_value());
	CHECK(a->size() == 32);
	CHECK(constant_time_equal(a->bytes(), b->bytes()));
	for (const size_t i : { size_t{ 0 }, size_t{ 15 }, size_t{ 31 } }) {
		CAPTURE(i);
		b->mutable_bytes()[i] ^= std::byte{ 1 };
		CHECK_FALSE(constant_time_equal(a->bytes(), b->bytes()));
		b->mutable_bytes()[i] ^= std::byte{ 1 };
	}
	CHECK_FALSE(constant_time_equal(a->bytes(), b->bytes().first(31)));
}

#ifdef SECRET_PAGES_CAN_FAIL
TEST_CASE("hmac_sha256 with no page gives out_of_memory and no bytes") {
	const no_secret_pages none(1);
	auto r = hmac_sha256(bytes_of("key"), bytes_of("message"));
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == diagnostics::code::out_of_memory);
}
#endif
