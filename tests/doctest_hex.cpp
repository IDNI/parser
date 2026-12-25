// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/hex.h"
#include "utility/secret_bytes.h"

#include <array>
#include <cstddef>
#include <string>

using idni::append_hex;

TEST_SUITE("append_hex") {

	TEST_CASE("the byte form gives two lowercase digits for each byte") {
		const std::array<std::byte, 5> bytes{ std::byte{ 0x00 },
			std::byte{ 0x0F }, std::byte{ 0xA0 }, std::byte{ 0x7E },
			std::byte{ 0xFF } };
		std::string out = "x";
		append_hex(out, bytes);
		CHECK(out == "x000fa07eff");
		append_hex(out, std::span<const std::byte>());
		CHECK(out == "x000fa07eff");
	}

	TEST_CASE("the number form gives the lowest digits, the high digit first") {
		const char* expected[] = { "8", "78", "678", "5678", "45678",
			"345678", "2345678", "12345678" };
		for (size_t width = 1; width <= 8; ++width) {
			CAPTURE(width);
			std::string out;
			append_hex(out, 0x12345678u, width);
			CHECK(out == expected[width - 1]);
		}
		std::string zeros;
		append_hex(zeros, 0xABu, 0);
		CHECK(zeros.empty());
		append_hex(zeros, 0xABu, 4);
		CHECK(zeros == "00ab");
		std::string wide;
		append_hex(wide, 0xFFFFFFFFFFFFFFFFu, 18);
		CHECK(wide == "00ffffffffffffffff");
	}

	TEST_CASE("the uppercase form") {
		std::string out;
		append_hex(out, 0xBEEFu, 4, true);
		CHECK(out == "BEEF");
		CHECK(idni::hex_digits_upper == "0123456789ABCDEF");
		CHECK(idni::hex_digits == "0123456789abcdef");
	}

	TEST_CASE("a secret_bytes as the output") {
		idni::secret_bytes text;
		idni::secret_bytes_sink out{ text };
		const std::array<std::byte, 2> bytes{ std::byte{ 0xC3 },
			std::byte{ 0x01 } };
		append_hex(out, bytes);
		append_hex(out, 0x1Fu, 2);
		CHECK_FALSE(out.failed);
		CHECK(text.view() == "c3011f");
	}
}
