// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The line and the column of a position, in the helper, in a parse error
// and in a grammar load error. A line starts after each '\n'.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "testing.h"
#include "utility/text_position.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace std;
using namespace idni;

namespace {

text_position at(const string& s, size_t pos) {
	return position_at([&s](size_t i) { return s[i]; }, pos);
}

using p_t = parser<char>;

struct loaded {
	unique_ptr<nonterminals<char>> nts = make_unique<nonterminals<char>>();
	optional<grammar<char>> g;
};

// Lines of letters. A line ends with "\n" or with "\r\n".
loaded lines_grammar() {
	loaded L;
	auto gr = tgf<char>::from_string(*L.nts,
		"@use char classes alpha.\n"
		"start => line ('\\n' line)*.\n"
		"line  => alpha+ ['\\r'].\n");
	if (gr.has_value()) L.g.emplace(std::move(gr).value());
	return L;
}

// The error of @p in, which must not parse.
p_t::error parse_error(const string& in) {
	auto L = lines_grammar();
	REQUIRE(L.g.has_value());
	p_t p(*L.g);
	auto r = p.parse(in.data(), in.size());
	REQUIRE_FALSE(r.found);
	return r.parse_error;
}

// The context of @p e in input order.
string context(const p_t::error& e) {
	return string(e.ctxt.rbegin(), e.ctxt.rend());
}

} // namespace

TEST_SUITE("text position") {

TEST_CASE("a line starts after each line end") {
	const string s = "ab\ncd\r\nef";
	CHECK(line_starts([&s](size_t i) { return s[i]; }, s.size())
		== vector<size_t>{ 0, 3, 7 });
	auto check = [&](size_t pos, size_t line, size_t col, size_t start) {
		const text_position p = at(s, pos);
		CHECK(p.line == line);
		CHECK(p.col == col);
		CHECK(p.line_start == start);
	};
	check(0, 1, 1, 0);
	check(2, 1, 3, 0);  // the '\n' ends line 1
	check(3, 2, 1, 3);
	check(5, 2, 3, 3);  // the '\r' stays on line 2
	check(7, 3, 1, 7);
	check(9, 3, 3, 7);  // the end of the text
}

TEST_CASE("a parse error on line 1") {
	const auto e = parse_error("ab1\ncd");
	CHECK(e.loc == 2u);
	CHECK(e.line == 1u);
	CHECK(e.col == 3u);
	CHECK(context(e).rfind("ab1", 0) == 0);
}

TEST_CASE("a parse error on line 3") {
	const auto e = parse_error("ab\ncd\nx1y");
	CHECK(e.loc == 7u);
	CHECK(e.line == 3u);
	CHECK(e.col == 2u);
	CHECK(context(e).rfind("x1", 0) == 0);
	CHECK(e.to_str(p_t::error::INFO_BASIC).find("at 3:2 ") != string::npos);
}

TEST_CASE("a parse error after a \\r\\n line end") {
	const auto e = parse_error("ab\r\ncd1");
	CHECK(e.loc == 6u);
	CHECK(e.line == 2u);
	CHECK(e.col == 3u);
	CHECK(context(e).rfind("cd1", 0) == 0);
}

TEST_CASE("a grammar error on line 3 has the same place in both loaders") {
	const string src = "a => 'x'.\nb => 'y'.\nc => ?.\n";
	for (bool presplit : { false, true }) {
		CAPTURE(presplit);
		nonterminals<char> nts;
		auto r = presplit ? tgf<char>::from_string_presplit(nts, src)
			: tgf<char>::from_string(nts, src);
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().error_attr(parser_strings::label::line) == 3);
		CHECK(r.report().error_attr(parser_strings::label::col) == 6);
	}
}

}
