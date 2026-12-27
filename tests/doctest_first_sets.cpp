// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// parse_options::first_sets leaves predictions out of the chart. Each case
// here parses with it and without it and asks for the same answer: found or
// not, the same trees, the same values of declared names, and the same error
// report to the last line.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "grammar_inspector.h"

#include <array>
#include <set>
#include <string>
#include <vector>

using namespace std;
using namespace idni;

namespace {

using parser_t = parser<char>;

grammar<char> load(nonterminals<char>& nts, const string& source) {
	auto loaded = tgf<char>::from_string(nts, source);
	REQUIRE(loaded.has_value());
	return std::move(loaded).value();
}

struct answer {
	bool found = false;
	// equal trees are one tree
	tref tree = nullptr, shaped = nullptr;
	size_t error_at = 0;
	string error;
};

answer read_text(parser_t& p, const string& text, parser_t::parse_options po) {
	auto r = p.parse(text.c_str(), text.size(), po);
	answer a;
	a.found = r.found;
	if (r.found) a.tree = r.get_bintree(), a.shaped = r.get_shaped_tree2();
	else a.error_at = r.parse_error.loc, a.error = r.parse_error.to_str(
		parser_t::error::INFO_ROOT_CAUSE);
	return a;
}

void check_same(const answer& a, const answer& b) {
	CHECK(a.found == b.found);
	CHECK(a.tree == b.tree);
	CHECK(a.shaped == b.shaped);
	CHECK(a.error_at == b.error_at);
	CHECK(a.error == b.error);
}

// every text over the alphabet up to the given length
vector<string> texts(const string& alphabet, size_t length) {
	vector<string> v{ "" };
	for (size_t i = 0; i != v.size(); ++i)
		if (v[i].size() < length)
			for (char c : alphabet) v.push_back(v[i] + c);
	return v;
}

constexpr int no_eof = char_traits<char>::eof();

bool same_answer(parser_t& p, const string& text, size_t start = SIZE_MAX,
	int eof = no_eof)
{
	CAPTURE(text);
	const answer a = read_text(p, text, { .start = start, .eof = eof });
	check_same(a, read_text(p, text,
		{ .start = start, .eof = eof, .first_sets = false }));
	return a.found;
}

// Reads every text from every nonterminal. A second reading of a rejected
// text would hide a first set that is too small, so the sets are asked too.
// Returns how many pairs of a nonterminal and a character they leave out.
size_t same_answers(const string& source, const string& alphabet,
	size_t length)
{
	CAPTURE(source);
	nonterminals<char> nts;
	grammar<char> g = load(nts, source);
	parser_t p(g);
	const grammar_inspector<char, char> sets(g);
	size_t left_out = 0;
	for (size_t n = 0; n != nts.size(); ++n) {
		if (g.prod_ids_of_literal(g.nt(n)).empty()) continue;
		CAPTURE(nts.get(n));
		for (const auto& text : texts(alphabet, length))
			if (same_answer(p, text, n) && !text.empty())
				CHECK(sets.may_begin(n, text[0]));
		for (char c : alphabet) left_out += !sets.may_begin(n, c);
	}
	return left_out;
}

// One text, from start. True iff it is read.
bool same_answer_of(const string& source, const string& text,
	int eof = no_eof)
{
	CAPTURE(source);
	nonterminals<char> nts;
	grammar<char> g = load(nts, source);
	parser_t p(g);
	return same_answer(p, text, SIZE_MAX, eof);
}

// Reads the text twice with each of two new grammars, whose hook gives to typed
// the name that def declares. added is a value of typed from before the parse.
// known: compute_first_sets() is told that typed can grow. True iff the first
// reading finds the text.
bool same_answer_declaring(const string& source, const string& text,
	const string& added = "", bool known = false)
{
	CAPTURE(source);
	CAPTURE(text);
	CAPTURE(added);
	CAPTURE(known);
	nonterminals<char> nts;
	answer answers[2][2];
	dynamic_context<char> names[2];
	// the calls of the hook: the span and where the input stands
	vector<array<size_t, 3>> calls[2];
	for (size_t k = 0; k != 2; ++k) {
		grammar<char> g = load(nts, source);
		const lit<char> typed = g.nt("typed");
		if (known) REQUIRE_FALSE(g.add_dynamic("typed", {}).has_error());
		if (!added.empty()) g.add_dynamic_production_from(typed, added);
		parser_t::options o;
		o.dynamic_grow_nts = { { g.nt("def").n(), g.nt("name").n() } };
		o.on_dynamic_grow = [&](parser_t::input& in, size_t,
			size_t from, size_t to)
		{
			calls[k].push_back(array{ from, to, in.tpos() });
			g.add_dynamic_production_from(typed,
				in.get_terminals(from, to));
		};
		parser_t p(g, o);
		for (answer& a : answers[k]) a = read_text(p, text,
			{ .dynamic_ctx = &names[k], .first_sets = k == 0 });
	}
	check_same(answers[0][0], answers[1][0]);
	check_same(answers[0][1], answers[1][1]);
	CHECK(names[0].values == names[1].values);
	CHECK(calls[0] == calls[1]);
	return answers[0][0].found;
}

} // namespace

TEST_CASE("sequences, recursion and empty prefixes") {
	CHECK(same_answers("start => x. x => 'a' 'b' | 'b' 'c'.", "abc", 3) > 0);
	CHECK(same_answers("start => r 'b'. r => null | r 'a'.", "ab", 4) == 0);
	CHECK(same_answers("start => e f 'c'. e => null | 'a' e. f => null | 'b'.",
		"abc", 4) == 0);
	CHECK(same_answers("start => s. s => s '+' s | t. t => 'a' | '(' s ')'.",
		"a+()", 4) > 0);
}

TEST_CASE("conjunctions and negations") {
	CHECK(same_answers("start => r. r => \"ab\" & \"cd\".", "abcd", 2) > 0);
	CHECK(same_answers("start => w. w => l & m. l => 'a' l | 'b'. "
		"m => 'a' m | 'b' | 'c'.", "abc", 3) > 0);
	CHECK(same_answers("start => w & ~k. w => c | w c. c => 'a' | 'b' | 'c'. "
		"k => \"ab\" | k 'c'.", "abcd", 3) > 0);
	CHECK(same_answers("start => x ' ' x. x => w & ~\"ab\". w => c | c w. "
		"c => 'a' | 'b'.", "ab ", 4) > 0);
	CHECK(same_answers("start => (n ' ')* n. n => w & ~k. k => 'a' | \"bb\". "
		"w => 'a' | 'b' | w w.", "ab ", 3) > 0);
}

TEST_CASE("the place of an error after an empty prefix") {
	// the report looks for a class that a negation closed one character
	// back; first sets can leave the item that waits for it out of the chart
	CHECK(same_answers("@use char class alpha. start => 'x' y. y => o v. "
		"o => null | ' ' o. v => alpha & ~'T'.", "xaT ", 3) > 0);
	CHECK(same_answers("@use char class eof. start => x. x => 'a' (eof | 'b').",
		"ab", 3) > 0);
}

TEST_CASE("the end of the text needs one more round") {
	// start (or p) begins to wait for g after g has matched the end; u0
	// reads nothing, and its items make the round in which start goes on
	const string u = " u0 => u1 'q'. u1 => \"kk\".";
	const string x = " x => 'a' g. g => eof | 'n'." + u;
	const string end = "@use char class eof. ";
	CHECK(same_answer_of(end + "start => x g | 'a' | x u0." + x, "a"));
	CHECK_FALSE(same_answer_of(end + "start => w & ~p | x u0. p => x g. "
		"w => 'a' | \"aa\"." + x, "a"));
	// a match of the character 0, which the end can be read as, stays too
	CHECK(same_answer_of("@use char class cntrl. "
		"start => x | 'a' | 'a' u0. x => 'a' cntrl." + u, "a", 0));
	CHECK_FALSE(same_answer_of("start => w null & ~k. start => y. "
		"w => \"ab\". k => \"ab\". z => \"ab\" & ~m. m => \"cd\". "
		"y => z u0." + u, "ab", 0));
}

TEST_CASE("a nonterminal counts as nullable by one empty conjunct") {
	// x matches "ac" alone, but parser::add() skips it, so k takes "b"
	const string x = " k => x 'b'. x => n & \"ac\". n => null | \"ac\".";
	CHECK_FALSE(same_answer_of(
		"start => w. w => c & ~k. c => 'a' | 'b'." + x, "b"));
	CHECK(same_answer_of("start => k | c. c => 'b'." + x, "b"));
	CHECK(same_answer_of("@enable productions other. start => k | c. "
		"c => 'b'. k => x 'b'. x => \"ac\". x[empty] => null.", "b"));
}

TEST_CASE("a tree with two conjuncts that are not negated") {
	// the tree holds the conjunct that comes first in the chart: z puts m
	// there early, and a retraction moves the last item of a position (not
	// the last position, where nothing is left out)
	CHECK(same_answer_of("start => u | y. w => l & m. u => v. v => r. r => w. "
		"y => z. z => m 'x' & 'b'. l => \"ab\". m => \"ab\".", "ab"));
	CHECK(same_answer_of("start => s 'c'. s => w | w t | z1. w => l & m. "
		"l => j. m => j. j => p & q. p => \"ab\". q => \"ab\". "
		"h => k & i. k => j. i => j. x => \"ab\" & ~h. z0 => x. "
		"z1 => z0. t => a 'z' | b 'z' | c 'z' | d 'z' | e 'z' | f 'z' | "
		"g 'z'. a => \"za\". b => \"zb\". c => \"zc\". "
		"d => \"zd\". e => \"ze\". f => \"zf\". g => \"zg\".",
		"abc"));
	// what is negated alone stands in the tree too
	CHECK(same_answer_of("start => o 'c'. o => ~pp. pp => w | w t | z1. "
		"w => l & m. l => j. m => j. j => p & q. p => \"ab\". q => \"ab\". "
		"h => k & i. k => j. i => j. x => \"ab\" & ~h. z0 => x. z1 => z0. "
		"t => g 'z'. g => \"zg\".", "abc"));
}

TEST_CASE("guards") {
	nonterminals<char> nts;
	grammar<char> g = load(nts, "@enable productions first. "
		"start => x. x[first] => \"ab\". x[second] => \"ba\".");
	parser_t p(g);
	const grammar_inspector<char, char> sets(g);
	const size_t x = g.nt("x").n();
	for (set<string> guards : { set<string>{ "first" }, { "second" },
		{ "first", "second" }, {}, { "first" } })
	{
		g.set_enabled_productions(guards);
		CHECK(same_answer(p, "ab") == guards.contains("first"));
		CHECK(same_answer(p, "ba") == guards.contains("second"));
		// the sets are those of the productions in force
		CHECK(sets.may_begin(x, 'a') == guards.contains("first"));
		CHECK(sets.may_begin(x, 'b') == guards.contains("second"));
		for (const auto& text : texts("ab", 3)) same_answer(p, text);
	}
}

TEST_CASE("a first value while another guard set is enabled") {
	nonterminals<char> nts;
	grammar<char> g = load(nts, "@enable productions first. start => x | typed. "
		"x[first] => \"ab\". x[second] => \"ba\". typed => \"zz\".");
	parser_t p(g);
	const grammar_inspector<char, char> sets(g);
	const size_t typed = g.nt("typed").n();
	CHECK(same_answer(p, "zz"));
	CHECK_FALSE(sets.may_begin(typed, 'c'));
	g.set_enabled_productions({ "second" });
	g.add_dynamic_production_from(g.nt("typed"), "ca");
	g.set_enabled_productions({ "first" });
	CHECK(read_text(p, "ca", {}).found);
	CHECK(sets.may_begin(typed, 'c'));
}

TEST_CASE("a value that a parse gives to a nonterminal") {
	const string declared = "start => def ' ' use. def => 't' name '='. "
		"name => 'a' | 'b' | name 'a'. use => typed '!'. typed => \"zz\".";
	for (bool known : { false, true }) {
		for (string text : { "ta= a!", "taa= aa!", "tb= b!", "ta= zz!" })
			CHECK(same_answer_declaring(declared, text, "", known));
		for (string text : { "ta= b!", "ta= a", "tb= a!", "ta=", "" })
			CHECK_FALSE(same_answer_declaring(
				declared, text, "", known));
		// the hook runs in the last round of a position, after typed
		CHECK(same_answer_declaring("start => '=' v | def. v => u. "
			"u => typed. def => name '='. name => '=' | name '='. "
			"typed => \"zz\".", "==", "", known));
		// and in a conjunction that cannot match
		CHECK(same_answer_declaring("start => x | \"a=a\". "
			"x => e & 'z'. e => def typed. def => name '='. "
			"name => 'a'. typed => \"qq\".", "a=a", "", known));
	}
}

TEST_CASE("a value declared in the last useful round of a position") {
	// u0 reads nothing here; without the sets its items make more rounds
	const string u = " u0 => u1 'q'. u1 => u2 'q'. u2 => u3 'q'. u3 => \"kk\".";
	const string rules = " a => '=' typed. b => \"==\". s => '=' u0. "
		"def => name '='. name => '=' | name 'x'. typed => \"zz\"." + u;
	for (bool known : { false, true }) {
		CHECK(same_answer_declaring("start => a | b | s | def '!'." + rules,
			"==", "", known));
		CHECK_FALSE(same_answer_declaring(
			"start => w | s | def '!'. w => b & ~a." + rules,
			"==", "", known));
		CHECK(same_answer_declaring("start => def | \"xaa\" u0. "
			"def => p name '='. p => 'x' | \"xa\". name => \"aa\" | n1. "
			"n1 => n2. n2 => 'a'. typed => \"zz\"." + u,
			"xaa=", "", known));
	}
}

TEST_CASE("a value added before the parse stays for the second reading") {
	const string source = "start => w & ~typed | def. w => \"ab\". "
		"def => name '='. name => 'a'. typed => \"zz\".";
	for (bool known : { false, true }) {
		CHECK_FALSE(same_answer_declaring(source, "ab", "ab", known));
		CHECK(same_answer_declaring(source, "ab", "cd", known));
	}
}
