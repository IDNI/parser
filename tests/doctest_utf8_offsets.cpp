// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The byte offset of each code point position of a UTF-8 text.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "init_test.h"
#include "parser.h"
#include "recoders.h"
#include "utility/utf8_offsets.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace std;
using idni::utf8_offsets;

namespace {

using byte_span_t = optional<pair<size_t, size_t>>;

// The positions of utf8_to_u32_conv, the decoder of a UTF-8 parser.
vector<size_t> decoder_starts(string_view text) {
	idni::parser<char, char32_t>::input in(text.data(), text.size());
	vector<size_t> starts;
	while (!in.eof()) {
		starts.push_back(in.pos());
		idni::utf8_to_u32_conv(in);
	}
	starts.push_back(in.pos());
	return starts;
}

vector<size_t> all_bytes(const utf8_offsets& o) {
	vector<size_t> v;
	for (size_t p = 0; p <= o.size(); ++p) v.push_back(*o.byte_of(p));
	return v;
}

} // namespace

TEST_SUITE("utf8_offsets") {

TEST_CASE("an empty text has one position at the end") {
	const utf8_offsets o("");
	CHECK(o.size() == 0);
	CHECK(o.byte_of(0) == optional<size_t>(0));
	CHECK(o.byte_of(1) == nullopt);
	CHECK(o.byte_span(0, 0) == byte_span_t(pair<size_t, size_t>(0, 0)));
}

TEST_CASE("an ASCII byte is one position") {
	const utf8_offsets o("abc");
	CHECK(o.size() == 3);
	CHECK(all_bytes(o) == vector<size_t>{ 0, 1, 2, 3 });
}

TEST_CASE("a sequence of two, three and four bytes is one position") {
	// U+00E9, U+20AC and U+1F600, each between two ASCII bytes
	const utf8_offsets o("a\xC3\xA9" "b\xE2\x82\xAC" "c\xF0\x9F\x98\x80" "d");
	CHECK(o.size() == 7);
	CHECK(all_bytes(o) == vector<size_t>{ 0, 1, 3, 4, 7, 8, 12, 13 });
	CHECK(o.byte_span(1, 2) == byte_span_t(pair<size_t, size_t>(1, 3)));
	CHECK(o.byte_span(3, 4) == byte_span_t(pair<size_t, size_t>(4, 7)));
	CHECK(o.byte_span(5, 6) == byte_span_t(pair<size_t, size_t>(8, 12)));
}

TEST_CASE("a bad lead byte is one position") {
	const utf8_offsets o("a\x80" "b\xFF" "c");
	CHECK(o.size() == 5);
	CHECK(all_bytes(o) == vector<size_t>{ 0, 1, 2, 3, 4, 5 });
}

TEST_CASE("a lead byte with no continuation is one position") {
	// the lead byte of a 3 byte sequence, then ASCII
	const utf8_offsets o("\xE2" "ab");
	CHECK(o.size() == 3);
	CHECK(all_bytes(o) == vector<size_t>{ 0, 1, 2, 3 });
}

TEST_CASE("a cut sequence at the end is one position") {
	const utf8_offsets o("a\xF0\x9F\x98");
	CHECK(o.size() == 2);
	CHECK(all_bytes(o) == vector<size_t>{ 0, 1, 4 });
}

TEST_CASE("the end and past the end") {
	const utf8_offsets o("a\xC3\xA9");
	CHECK(o.byte_of(o.size()) == optional<size_t>(3));
	CHECK(o.byte_of(o.size() + 1) == nullopt);
	CHECK(o.byte_span(0, o.size()) == byte_span_t(pair<size_t, size_t>(0, 3)));
	CHECK(o.byte_span(2, 1) == nullopt);
	CHECK(o.byte_span(0, o.size() + 1) == nullopt);
	CHECK(o.byte_span(o.size() + 1, o.size() + 1) == nullopt);
}

TEST_CASE("the positions are the positions of the UTF-8 decoder") {
	const vector<string> texts{
		"",
		"plain ASCII text",
		"caf\xC3\xA9 \xE2\x82\xAC 5 \xF0\x9F\x98\x80!",
		"\x80\x80\xC3",
		"\xC0\xAF overlong",
		"\xED\xA0\x80 surrogate",
		"\xF4\x90\x80\x80 above U+10FFFF",
		"\xE2\x82" "x\xF0\x9F" "y",
		"\xFE\xFF\xC3\xA9\x80",
		string("a\0b", 3),
	};
	for (const string& t : texts) {
		CAPTURE(t);
		CHECK(all_bytes(utf8_offsets(t)) == decoder_starts(t));
	}
}

} // TEST_SUITE
