// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"

#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace std;
using namespace idni;

namespace {

struct loaded {
	unique_ptr<nonterminals<char>> nts = make_unique<nonterminals<char>>();
	optional<grammar<char>> g;
	string report;
};

loaded load(const string& src) {
	loaded L;
	auto gr = tgf<char>::from_string(*L.nts, src);
	ostringstream printed;
	gr.report().print(printed);
	L.report = printed.str();
	if (gr.has_value()) L.g.emplace(std::move(gr).value());
	return L;
}

size_t id(const loaded& L, const string& n) {
	auto i = L.nts->find(n);
	REQUIRE(i);
	return *i;
}

bool is_regular(const loaded& L, const string& n) {
	return L.g->regular().is_regular(id(L, n));
}

string reason(const loaded& L, const string& n) {
	const auto& rs = L.g->regular().reasons;
	auto it = rs.find(id(L, n));
	return it == rs.end() ? string() : it->second;
}

vector<string> words(const string& alphabet, size_t max_len) {
	vector<string> out{ "" };
	for (size_t b = 0, e = 1, len = 0; len < max_len; ++len) {
		for (size_t i = b; i != e; ++i)
			for (char c : alphabet) out.push_back(out[i] + c);
		b = e, e = out.size();
	}
	return out;
}

// The DFA of each regular nonterminal accepts the words that the parse with
// this nonterminal as the start accepts.
void same_words(const string& rules, const string& alphabet, size_t max_len,
	size_t min_regular)
{
	loaded all = load(rules);
	INFO(all.report);
	REQUIRE(all.g.has_value());
	auto& ri = all.g->regular();
	CHECK(ri.exprs.size() >= min_regular);
	const auto ws = words(alphabet, max_len);
	size_t checks = 0, bad = 0;
	string first;
	for (const auto& [n, e] : ri.exprs) {
		const string name = all.nts->get(n);
		loaded one = load("@start " + name + ".\n" + rules);
		REQUIRE(one.g.has_value());
		parser<char> p(*one.g);
		auto& d = ri.store.automaton(e);
		for (const auto& w : ws) {
			const bool parsed = p.parse(w.data(), w.size()).found;
			bool whole = false;
			d.ends(string_view(w), 0, [&](size_t k) {
				whole = whole || k == w.size(); });
			++checks;
			if (parsed != whole && !bad++)
				first = name + " on \"" + w + "\": " + ri.store.show(e);
		}
	}
	ostringstream os;
	os << "regular " << ri.exprs.size() << ", checks " << checks
		<< ", first mismatch " << first;
	MESSAGE(os.str());
	CHECK(bad == 0);
}

} // namespace

TEST_SUITE("regular grammar: the test") {

	TEST_CASE("left-linear and right-linear recursion") {
		auto L = load("start => l r.\n"
			"l => l 'a' | 'b'.\n"
			"r => 'a' r | 'b'.\n");
		REQUIRE(L.g.has_value());
		CHECK(is_regular(L, "l"));
		CHECK(is_regular(L, "r"));
		CHECK(is_regular(L, "start"));
	}

	TEST_CASE("left and right recursion in one cycle") {
		auto L = load("start => a.\n"
			"a => 'x' a | a 'y' | 'z'.\n");
		REQUIRE(L.g.has_value());
		CHECK(!is_regular(L, "a"));
		CHECK(reason(L, "a").find("left and right recursion")
			!= string::npos);
		CHECK(reason(L, "start") == "references a, which is not regular");
	}

	TEST_CASE("self-embedding") {
		auto L = load("start => a.\n"
			"a => 'x' a 'y' | 'z'.\n");
		REQUIRE(L.g.has_value());
		CHECK(reason(L, "a")
			== "self-embedding: a in the middle of a rule of a");
	}

	TEST_CASE("recursion through a conjunction") {
		auto L = load("start => a.\n"
			"a => 'x' a & 'x'+ | 'z'.\n");
		REQUIRE(L.g.has_value());
		CHECK(reason(L, "a").find("recursion through &") != string::npos);
	}

	TEST_CASE("recursion through a negation") {
		auto L = load("start => a.\n"
			"a => 'x' & ~a | 'z'.\n");
		REQUIRE(L.g.has_value());
		CHECK(!is_regular(L, "a"));
		CHECK(reason(L, "a").find("recursion through ~") != string::npos);
	}

	TEST_CASE("recursion inside a repetition") {
		auto L = load("start => a.\n"
			"a => ('x' a)* 'z'.\n");
		REQUIRE(L.g.has_value());
		CHECK(!is_regular(L, "a"));
		CHECK(!reason(L, "a").empty());
	}

	TEST_CASE("a conjunction and a negation of regular operands") {
		auto L = load("start => id.\n"
			"id => w & ~kw.\n"
			"w => ('a' | 'b')+.\n"
			"kw => \"ab\" | \"ba\".\n");
		REQUIRE(L.g.has_value());
		CHECK(is_regular(L, "id"));
	}

	TEST_CASE("one-character lookarounds and the end of the input") {
		auto L = load("@use char classes eof.\n"
			"start => a | b | e.\n"
			"a => 'x'+ !>'y'.\n"
			"b => <!'x' 'y'.\n"
			"e => 'x' eof.\n");
		REQUIRE(L.g.has_value());
		CHECK(is_regular(L, "a"));
		CHECK(is_regular(L, "b"));
		CHECK(is_regular(L, "e"));
	}

	TEST_CASE("a rule with a long lookahead is not regular") {
		auto L = load("start => 'a' !>ab.\n"
			"ab => 'a' 'b'.\n");
		INFO(L.report);
		REQUIRE(L.g.has_value());
		CHECK(is_regular(L, "ab"));
		CHECK(reason(L, "start") == "a lookahead over a regular rule of "
			"more than one character in start");
	}

	TEST_CASE("a lookbehind over more characters fails the load") {
		auto L = load("start => <ab 'a'.\n"
			"ab => 'a' 'b'.\n");
		CHECK(!L.g.has_value());
		CHECK(L.report.find(parser_strings::messages::lookahead_argument)
			!= string::npos);
	}

	TEST_CASE("a @dynamic nonterminal") {
		auto L = load("@dynamic d.\n"
			"start => d 'a'.\n"
			"d => 'x'.\n");
		REQUIRE(L.g.has_value());
		CHECK(reason(L, "d") == "dynamic: rules grow at parse time");
		CHECK(reason(L, "start") == "references d, which is not regular");
	}

	TEST_CASE("a cycle names the nonterminal of its reason") {
		auto L = load("start => x.\n"
			"x => 'a' y | 'c'.\n"
			"y => 'b' x 'b' | 'd'.\n");
		REQUIRE(L.g.has_value());
		CHECK(reason(L, "y").find("self-embedding") == 0);
		CHECK(reason(L, "x").find("in a cycle with y: ") == 0);
	}

	TEST_CASE("the predicted regular nonterminals") {
		auto L = load("start => s.\n"
			"s => '(' s ')' | w.\n"
			"w => 'a'+.\n");
		REQUIRE(L.g.has_value());
		auto& ri = L.g->regular();
		CHECK(ri.predicted.size() == 1);
		CHECK(ri.predicted.contains(id(L, "w")));
		CHECK(ri.reachable.size() == 4);
	}

	TEST_CASE("a rule that the start does not reach") {
		auto L = load("start => 'a'.\n"
			"other => w ';'.\n"
			"w => 'b'+.\n");
		REQUIRE(L.g.has_value());
		// each parse start has its own test
		CHECK_FALSE(L.g->regular().reachable.contains(id(L, "other")));
		CHECK_FALSE(is_regular(L, "w"));
		auto& from_other = L.g->regular(L.g->nt(id(L, "other")));
		CHECK(from_other.reachable.contains(id(L, "other")));
		CHECK(from_other.is_regular(id(L, "w")));
	}
}

TEST_SUITE("regular grammar: the rewrite") {

	TEST_CASE("the expressions accept the words of the parse") {
		same_words("@use char classes eof.\n"
			"start => l | r | xm | p | u | id | la | lb | e | o.\n"
			"l => l 'a' | 'b'.\n"
			"r => 'a' r | 'b' r | 'c'.\n"
			"xm => 'a' ym | 'c'.\n"
			"ym => 'b' xm | 'b'.\n"
			"p => q 'a' | 'b'.\n"
			"q => p 'b' | 'c'.\n"
			"u => v | 'a'.\n"
			"v => u 'b' | 'c'.\n"
			"id => w & ~kw.\n"
			"w => ('a' | 'b')+.\n"
			"kw => \"ab\" | \"ba\".\n"
			"la => 'a'+ !>'b'.\n"
			"lb => <!'a' 'b' 'c'*.\n"
			"e => 'a' eof.\n"
			"o => 'a'? 'b' ('c' | 'a')*.\n", "abc", 5, 14);
	}

	TEST_CASE("nested repetitions and conjunctions") {
		same_words("start => s.\n"
			"s => (t ' ')* t.\n"
			"t => ('a' 'b'*)+ & ~(\"ab\" 'a'*).\n", "ab ", 5, 3);
	}
}

TEST_SUITE("regular grammar: the directive") {

	TEST_CASE("a nonterminal of @regular that is not regular fails the load") {
		auto L = load("@regular a.\n"
			"start => a.\n"
			"a => 'x' a 'y' | 'z'.\n");
		CHECK(!L.g.has_value());
		CHECK(L.report.find("is not regular") != string::npos);
		CHECK(L.report.find("self-embedding") != string::npos);
	}

	TEST_CASE("a regular nonterminal of @regular loads") {
		auto L = load("@regular a, b.\n"
			"start => a b.\n"
			"a => 'x' a | 'z'.\n"
			"b => 'y'.\n");
		INFO(L.report);
		REQUIRE(L.g.has_value());
		CHECK(L.g->opt().regular
			== set<size_t>{ id(L, "a"), id(L, "b") });
	}

	TEST_CASE("@regular except and @regular off") {
		auto L = load("@regular except a, b.\n"
			"@regular off.\n"
			"start => a b.\n"
			"a => 'x'.\n"
			"b => 'y'.\n");
		INFO(L.report);
		REQUIRE(L.g.has_value());
		CHECK(L.g->opt().regular_except
			== set<size_t>{ id(L, "a"), id(L, "b") });
		CHECK(L.g->opt().regular.empty());
		CHECK(!L.g->opt().regular_scan);
	}
}
