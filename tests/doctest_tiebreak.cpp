// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Auto-disambiguation tie-break: among the packs of one production, the pack
// whose first child spans least wins. A line end that can end or join two
// statements needs it: a right-recursive list splits, a repetition joins.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "testing.h"

#include <memory>
#include <optional>
#include <sstream>
#include <string>

using namespace std;
using namespace idni;

namespace {

using p_t = parser<char>;
using pnode = p_t::pnode;

// A line end is whitespace inside a statement, so `a\nb` is also one
// statement of two words.
const string common =
	"@use char classes alpha, space.\n"
	"end   => _ '.' | eol.\n"
	"eol   => hs* '\\n'.\n"
	"hs    => ' ' | '\\t'.\n"
	"stmt  => word | stmt __ word.\n"
	"word  => alpha+.\n"
	"_     => space*.\n"
	"__    => space+.\n";

const string right_recursive =
	"start => _ [ seq ].\n"
	"seq   => stmt tail.\n"
	"tail  => [ _ '.' ] _ | end _ seq.\n" + common;

const string repetition =
	"start => _ (stmt end _)* [ stmt [ _ '.' ] ] _.\n" + common;

struct loaded {
	unique_ptr<nonterminals<char>> nts = make_unique<nonterminals<char>>();
	optional<grammar<char>> g;
};

loaded load(const string& src) {
	loaded L;
	auto gr = tgf<char>::from_string(*L.nts, src);
	if (gr.has_value()) L.g.emplace(std::move(gr).value());
	return L;
}

// The words `a`, `b`, `c` and on, one on each line.
string lines(size_t n) {
	string s;
	for (size_t i = 0; i < n; ++i) {
		if (i) s += '\n';
		s += static_cast<char>('a' + i);
	}
	return s;
}

// The count of `end` nodes of the disambiguated tree: one between each two
// statements. Every tree path and binarization gives the same count.
optional<size_t> ends(grammar<char>& g, const string& in) {
	const lit<char> end = g.nt(string("end"));
	optional<size_t> first;
	for (auto tp : { parse_tree_path::bintree_path,
		parse_tree_path::forest_path })
	for (bool bin : { false, true }) {
		auto o = default_parser_options<char, char>();
		o.binarize = bin;
		o.parse_opts.tree_path = tp;
		p_t p(g, o);
		auto r = p.parse(in.data(), in.size(), o.parse_opts);
		REQUIRE(r.found);
		size_t count = 0;
		auto count_end = [&](tref n) {
			const auto& t = p_t::tree::get(n);
			if (t.value.first.nt() && t.value.first == end) ++count;
			return true;
		};
		pre_order<pnode>(r.get_tree2()).visit(count_end);
		if (!first) first = count;
		// doctest binds its message builder before `<<`, so one string
		const string mode = string("binarize ") + (bin ? "on" : "off")
			+ ", " + (tp == parse_tree_path::bintree_path
				? "bintree" : "forest") + " path";
		CHECK_MESSAGE(count == *first, mode);
	}
	return first;
}

// The split and the join both parse, so the input is ambiguous.
size_t trees(grammar<char>& g, const string& in) {
	set_grammar_option(g, "auto-disambiguate", false);
	auto o = default_parser_options<char, char>();
	o.parse_opts.tree_path = parse_tree_path::forest_path;
	p_t p(g, o);
	auto r = p.parse(in.data(), in.size(), o.parse_opts);
	set_grammar_option(g, "auto-disambiguate", true);
	REQUIRE(r.found);
	return r.count_trees();
}

const size_t line_counts[] = { 2, 3, 10 };

} // namespace

TEST_SUITE("auto-disambiguation tie-break: shortest first child") {

TEST_CASE("both grammars read two lines as a split and as a join") {
	for (const string* src : { &right_recursive, &repetition }) {
		auto L = load(*src);
		REQUIRE(L.g.has_value());
		CHECK(trees(*L.g, lines(2)) >= 2);
	}
}

TEST_CASE("a right-recursive list splits at each line end") {
	auto L = load(right_recursive);
	REQUIRE(L.g.has_value());
	for (size_t n : line_counts) {
		const string count = to_string(n) + " lines";
		INFO(count);
		CHECK(ends(*L.g, lines(n)) == n - 1);
	}
	// a space joins words, a '.' and a line end both end a statement
	CHECK(ends(*L.g, "a b.\nc\nd e") == 2u);
}

TEST_CASE("a repetition joins the lines into one statement") {
	auto L = load(repetition);
	REQUIRE(L.g.has_value());
	for (size_t n : line_counts) {
		const string count = to_string(n) + " lines";
		INFO(count);
		CHECK(ends(*L.g, lines(n)) == 0u);
	}
	CHECK(ends(*L.g, "a b.\nc\nd e") == 1u);
}

}
