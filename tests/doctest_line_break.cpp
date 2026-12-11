// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/line_break.h"

#include <cstddef>
#include <string>
#include <string_view>

using idni::line_break_offset;

TEST_SUITE("line_break_offset") {

	TEST_CASE("a line with no break gives no offset") {
		CHECK_FALSE(line_break_offset("").has_value());
		CHECK_FALSE(line_break_offset("abcd").has_value());
		CHECK_FALSE(line_break_offset("tab\tand \xc3\xa9").has_value());
	}

	TEST_CASE("a CR, an LF or a NUL at the start, in the middle or at the end") {
		for (const char bad : { '\r', '\n', '\0' }) {
			for (const std::size_t at :
					{ std::size_t{ 0 }, std::size_t{ 2 }, std::size_t{ 4 } }) {
				CAPTURE(static_cast<int>(bad));
				CAPTURE(at);
				std::string line = "abcd";
				line.insert(at, 1, bad);
				CHECK(line_break_offset(line) == at);
			}
		}
	}

	TEST_CASE("of two breaks the first one counts") {
		CHECK(line_break_offset("ab\ncd\r") == std::size_t{ 2 });
		CHECK(line_break_offset("a\rb\n") == std::size_t{ 1 });
		CHECK(line_break_offset(std::string_view("x\0y\n", 4))
			== std::size_t{ 1 });
	}
}
