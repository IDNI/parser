// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The LR(0) automaton of Aycock and Horspool: the states, the predicted
// parts, the nullable rule, the transitions and the kinds of the literals.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

using namespace std;
using namespace idni;

namespace {

using automaton = lr0_automaton<char>;
using kind = automaton::kind;

grammar<char> load(nonterminals<char>& nts, const string& src) {
	auto gr = tgf<char>::from_string(nts, src);
	ostringstream rep;
	gr.report().print(rep);
	INFO(rep.str());
	REQUIRE(gr.has_value());
	return std::move(gr).value();
}

vector<string> sorted(vector<string> v) {
	sort(v.begin(), v.end());
	return v;
}

vector<string> items_of(const automaton& a, uint32_t s) {
	REQUIRE(s != automaton::none);
	return sorted(a.state_text(s));
}

vector<string> done_of(grammar<char>& g, const automaton& a, uint32_t s) {
	vector<string> r;
	for (uint32_t h : a[s].done) r.push_back(g.nt(h).to_std_string());
	return sorted(r);
}

} // namespace

TEST_SUITE("lr0 automaton") {

	TEST_CASE("the start state holds the closure and the nullable rule") {
		nonterminals<char> nts;
		grammar<char> g = load(nts, "start => a 'c'.\n"
			"a => 'x' a | b.\n"
			"b => null.\n");
		automaton a(g);
		const uint32_t s0 = a.start(g.nt("start").n());
		CHECK(items_of(a, s0) == sorted({
			"start => . a 'c'", "start => a . 'c'",
			"a => . 'x' a", "a => . b", "a => b .",
			"b => . null", "b => null ." }));
		CHECK(done_of(g, a, s0) == sorted({ "a", "b" }));
		// the closure is its own predicted part
		CHECK(a.predicted(s0) == automaton::none);
		vector<string> steps;
		for (const auto& y : a[s0].steps)
			steps.push_back(y.k == kind::null ? "null" : string(1, y.l.t()));
		CHECK(sorted(steps) == sorted({ "c", "x", "null" }));
		CHECK(a.size() == 1);
	}

	TEST_CASE("a transition keeps the kernel and splits the predictions") {
		nonterminals<char> nts;
		grammar<char> g = load(nts, "start => a 'c'.\n"
			"a => 'x' a | b.\n"
			"b => null.\n");
		automaton a(g);
		const uint32_t s0 = a.start(g.nt("start").n());
		// the item engine does not skip a nullable literal after a scan
		const uint32_t sx = a.go(s0, automaton::key_of(lit<char>('x')));
		CHECK(items_of(a, sx) == sorted({ "a => 'x' . a" }));
		CHECK(a[sx].done.empty());
		const uint32_t sxa = a.go(sx, automaton::key_of(g.nt("a")));
		CHECK(items_of(a, sxa) == sorted({ "a => 'x' a ." }));
		CHECK(done_of(g, a, sxa) == sorted({ "a" }));
		const uint32_t px = a.predicted(sx);
		CHECK(items_of(a, px) == sorted({ "a => . 'x' a", "a => . b",
			"a => b .", "b => . null", "b => null ." }));
		CHECK(a.predicted(px) == automaton::none);
		const uint32_t sa = a.go(s0, automaton::key_of(g.nt("a")));
		CHECK(items_of(a, sa) == sorted({ "start => a . 'c'" }));
		// the nullable rule lets 'c' step from the start state too
		const uint32_t sc = a.go(s0, automaton::key_of(lit<char>('c')));
		CHECK(items_of(a, sc) == sorted({ "start => a 'c' ." }));
		CHECK(a.go(sa, automaton::key_of(lit<char>('c'))) == sc);
		CHECK(a.go(sx, automaton::key_of(lit<char>('x')))
			== automaton::none);
		// the predicted part of 'x' a reaches the kernel of 'x' again
		CHECK(a.go(px, automaton::key_of(lit<char>('x'))) == sx);
		CHECK(a.size() == 6);
		CHECK(a.transitions() == 6);
		const size_t before = a.size();
		CHECK(a.go(s0, automaton::key_of(lit<char>('x'))) == sx);
		CHECK(a.size() == before);
	}

	TEST_CASE("the kinds of the literals") {
		nonterminals<char> nts;
		// two terminals keep a rule out of the derived classes
		grammar<char> g = load(nts, "@use char classes digit, eof.\n"
			"start => p q m n digit eof.\n"
			"p => 'a' 'a'.\n"
			"q => r & ~s.\n"
			"r => 'b' 'b'.\n"
			"s => 'c' 'c'.\n"
			"m => 'd' 'd' | r & ~s.\n"
			"n => !>'b' 'e' 'e'.\n");
		automaton a(g, [&g](size_t x) { return x == g.nt("r").n(); });
		CHECK(a.nt_kind(g.nt("p").n()) == kind::states);
		CHECK(a.nt_kind(g.nt("q").n()) == kind::items);
		CHECK(a.nt_kind(g.nt("m").n()) == kind::mixed);
		CHECK(a.nt_kind(g.nt("r").n()) == kind::scanned);
		CHECK(a.nt_kind(g.nt("digit").n()) == kind::char_class);
		CHECK(a.nt_kind(g.nt("eof").n()) == kind::eof);
		CHECK(a.kind_of(lit<char>('a')) == kind::terminal);
		const auto& n_prods = g.prod_ids_of_literal(g.nt("n"));
		REQUIRE(n_prods.size() == 1);
		CHECK(a.kind_of(g[*n_prods.begin()][0][0]) == kind::lookaround);
		// a state holds only the plain production of a mixed nonterminal
		CHECK(items_of(a, a.start(g.nt("m").n()))
			== sorted({ "m => . 'd' 'd'" }));
		const uint32_t s0 = a.start(g.nt("start").n());
		CHECK(items_of(a, s0) == sorted({ "start => . p q m n digit eof",
			"p => . 'a' 'a'" }));
	}
}
