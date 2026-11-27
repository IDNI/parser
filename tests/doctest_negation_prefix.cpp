// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// A negated conjunct ~(P R), where R accepts each string, is a prefix test:
// it is true on a span when no prefix of the span matches P. The parser reads
// it once for each start, and the language is the same with the option off.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "grammar_inspector.h"
#include "report_counter.h"
#include "recoders.h"

#include <algorithm>
#include <functional>
#include <random>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace std;
using namespace idni;
using idni::test::counter;

namespace {

template <typename T = char>
grammar<char, T> load(nonterminals<char, T>& nts, const string& src) {
	auto gr = tgf<char, T>::from_string(nts, src);
	ostringstream rep;
	gr.report().print(rep);
	INFO(rep.str());
	REQUIRE(gr.has_value());
	return grammar<char, T>(std::move(gr).value());
}

template <typename T>
size_t marks(const grammar<char, T>& g) {
	size_t n = 0;
	for (size_t p = 0; p != g.size(); ++p)
		for (size_t c = 0; c != g.n_conjs(p); ++c)
			n += g.negation_prefix(p, c);
	return n;
}

// the marks of the negated or of the positive conjuncts
template <typename T>
size_t kind_marks(const grammar<char, T>& g, bool positive) {
	size_t n = 0;
	for (size_t p = 0; p != g.size(); ++p)
		for (size_t c = 0; c != g.n_conjs(p); ++c)
			n += g.negation_prefix(p, c) && g[p][c].neg != positive;
	return n;
}

const string negation_option = "negation-prefix",
	conjunct_option = "conjunct-prefix";

struct run {
	vector<string> trees;
	vector<size_t> completes;
	size_t marks = 0;
};

// the parse options of one run, on top of the defaults
using mode = vector<pair<string, bool>>;
const vector<mode> modes{ {}, { { "lr0-states", false } },
	{ { "lr0-check", true } } };

// Parses each input with negation-prefix on or off, and keeps the trees.
template <typename T = char>
run parse_all(const string& src, const vector<string>& inputs, bool on,
	const mode& m = {},
	typename parser<char, T>::decoder_type decode = nullptr,
	const string& option = negation_option)
{
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char, T> nts;
	auto g = load<T>(nts, src);
	REQUIRE(g.bind_options().has_value());
	REQUIRE(repo.set(option, option_value(on)).has_value());
	typename parser<char, T>::options o;
	if (decode) o.codec.decode = decode;
	parser<char, T> p(g, o);
	REQUIRE(p.bind_options().has_value());
	REQUIRE(repo.set("measure-counters", option_value(true)).has_value());
	for (const auto& [name, value] : m)
		REQUIRE(repo.set(name, option_value(value)).has_value());
	run r;
	r.marks = kind_marks(g, option == conjunct_option);
	for (const auto& in : inputs) {
		auto res = p.parse(in.data(), in.size());
		r.trees.push_back(!res.found ? string("-")
			: parser<char, T>::tree::get(res.get_bintree()).print_to_str());
		// the item engine and the LR(0) states count their work apart
		r.completes.push_back(counter(res.report(), "complete calls")
			+ counter(res.report(), "lr0 entries")
			+ counter(res.report(), "lr0 fallback items"));
	}
	return r;
}

// Each string over the alphabet up to the length, and random longer ones.
vector<string> inputs(const string& alphabet, size_t len, size_t extra = 300,
	size_t extra_len = 24)
{
	vector<string> r{ "" };
	for (size_t l = 0, b = 0; l != len; ++l) {
		const size_t to = r.size();
		for (size_t k = b; k != to; ++k)
			for (char ch : alphabet) r.push_back(r[k] + ch);
		b = to;
	}
	mt19937 rng(7);
	for (size_t k = 0; k != extra; ++k) {
		string s;
		const size_t n = rng() % (extra_len + 1);
		for (size_t i = 0; i != n; ++i) s += alphabet[rng() % alphabet.size()];
		r.push_back(s);
	}
	return r;
}

// The language and the trees are the same with the option on and off.
// The item engine, the LR(0) recognizer and both of them give one answer.
template <typename T = char>
size_t same_language(const string& src, const vector<string>& in,
	typename parser<char, T>::decoder_type decode = nullptr,
	const string& option = negation_option)
{
	size_t marks = 0;
	for (size_t mi = 0; mi != modes.size(); ++mi) {
		const run on = parse_all<T>(src, in, true, modes[mi], decode, option),
			off = parse_all<T>(src, in, false, modes[mi], decode, option);
		for (size_t k = 0; k != in.size(); ++k) {
			const string shown = "mode " + to_string(mi) + ", input \""
				+ in[k] + "\"";
			INFO(shown);
			CHECK(on.trees[k] == off.trees[k]);
		}
		CHECK(off.marks == 0);
		marks = on.marks;
	}
	return marks;
}

const string any_run = "any_run => null | any_run any.\n";
const string head = "@use char classes any.\n";

} // namespace

TEST_CASE("any_run accepts each string for char") {
	nonterminals<char> nts;
	auto g = load(nts, head + "start => any_run.\n" + any_run);
	auto& ri = g.regular();
	const size_t n = nts.get(string("any_run"));
	REQUIRE(ri.exprs.contains(n));
	CHECK(ri.exprs.at(n) == ri.store.all());
}

TEST_CASE("any_run accepts each valid string for char32_t") {
	nonterminals<char, char32_t> nts;
	auto g = load<char32_t>(nts, head + "start => any_run.\n" + any_run);
	auto& ri = g.regular();
	const size_t n = nts.get(string("any_run"));
	REQUIRE(ri.exprs.contains(n));
	CHECK(ri.exprs.at(n) == ri.store.star(ri.store.chars(0, 0xFFFFFFFE)));
	CHECK(ri.exprs.at(n) != ri.store.all());
}

TEST_CASE("a prefix of the span matches P, the whole span does not") {
	const string src = head + "start => any_run & ~('a' any_run).\n"
		+ any_run;
	const vector<string> in{ "ab", "a", "", "b", "ba", "abc" };
	const run on = parse_all(src, in, true), off = parse_all(src, in, false);
	CHECK(on.marks == 1);
	for (const run* r : { &on, &off }) {
		CHECK(r->trees[0] == "-");
		CHECK(r->trees[1] == "-");
		CHECK(r->trees[2] != "-");
		CHECK(r->trees[3] != "-");
		CHECK(r->trees[4] != "-");
		CHECK(r->trees[5] == "-");
	}
	CHECK(same_language(src, inputs("ab", 6)) == 1);
}

TEST_CASE("the form of a function definition") {
	const string src = head +
		"start => item_list.\n"
		"item_list => item | item_list ' ' item.\n"
		"item => var_init | fun_def.\n"
		"var_init => (declarator _ initializer) & "
			"~(declares_function _ ('=' | '{' | '(') any_run).\n"
		"fun_def => declares_function _ '{' body '}'.\n"
		"declarator => name | name '(' ')'.\n"
		"declares_function => name '(' ')'.\n"
		"initializer => '=' name | '{' body '}'.\n"
		"body => null | body name.\n"
		"name => 'f' | 'x'.\n"
		"_ => null | ' '.\n" + any_run;
	const vector<string> in{ "f(){x}", "f(){x} x=f", "x{f}", "f()=x",
		"f(){x}x" };
	const run on = parse_all(src, in, true);
	CHECK(on.marks == 1);
	CHECK(on.trees[0] != "-");
	CHECK(on.trees[1] != "-");
	CHECK(on.trees[2] != "-");
	CHECK(on.trees[3] == "-");
	CHECK(on.trees[4] == "-");
	auto all = inputs("fx(){}= ", 4, 400, 20);
	for (const string& s : in) all.push_back(s);
	for (const char* s : { "f(){x} f(){f}", "x=f f(){x} x{x}",
		"f(){x} f()=x", "f() {x}" }) all.push_back(s);
	CHECK(same_language(src, all) == 1);
}

TEST_CASE("the forms of the tail") {
	const string base = head + "start => s.\n"
		"x => 'a' | 'a' 'b'.\np => 'a'.\n_ => null | ' '.\n" + any_run;
	const vector<string> in = inputs("ab{= ", 5);
	SUBCASE("the cpp form") {
		CHECK(same_language(base + "s => (x _ any_run) & "
			"~(p _ ('=' | '{') any_run).\n", in) == 1);
	}
	SUBCASE("a right recursive tail") {
		CHECK(same_language(base + "r => null | any r.\n"
			"s => (x _ any_run) & ~(p '{' r).\n", in) == 1);
	}
	SUBCASE("a group with a star") {
		CHECK(same_language(base + "s => (x _ any_run) & "
			"~(p '{' any*).\n", in) == 1);
	}
	SUBCASE("two tails") {
		CHECK(same_language(base + "s => (x any_run) & "
			"~(p '=' any_run any_run).\n", in) == 1);
	}
	SUBCASE("a nested negation") {
		CHECK(same_language(base + "s => (x any_run) & "
			"~(x any_run & ~(p 'b' any_run)).\n", in) == 1);
	}
	SUBCASE("a group of any and a terminal") {
		// the store merges the sets into the whole alphabet
		CHECK(same_language(base + "s => (x any_run) & "
			"~(p (any | 'a')*).\n", in) == 1);
	}
	SUBCASE("P can match the empty string") {
		CHECK(same_language(base + "q => null | 'a'.\n"
			"s => (x any_run) & ~(q '=' any_run).\n", in) == 1);
		CHECK(same_language(base + "q => null | 'a'.\n"
			"s => (x any_run) & ~(q any_run).\n", in) == 1);
	}
}

TEST_CASE("the old path") {
	const string base = head + "x => 'a' | 'a' 'b'.\np => 'a'.\n" + any_run;
	const vector<string> in = inputs("abx", 5);
	SUBCASE("R is not the last part") {
		CHECK(same_language(base + "start => (x any_run) & "
			"~(p any_run 'x').\n", in) == 0);
	}
	SUBCASE("P is empty") {
		CHECK(same_language(base + "start => (x any_run) & "
			"~(any_run).\n", in) == 0);
	}
	SUBCASE("a tail that is not each string") {
		CHECK(same_language(base + "r => null | r ('a' | 'b').\n"
			"start => (x any_run) & ~(p r).\n", in) == 0);
	}
	SUBCASE("a rule with only a negation") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, base + "start => n any_run.\n"
			"n => ~(p any_run).\n");
		CHECK_FALSE(gr.has_value());
		ostringstream report;
		gr.report().print(report);
		CHECK(report.str().find(parser_strings::messages::negation_only_below_start)
			!= string::npos);
	}
	SUBCASE("the head is a lookaround argument") {
		CHECK(same_language(base + "w => (any any) & ~('a' any_run).\n"
			"start => >w any_run.\n", in) == 0);
	}
}

TEST_CASE("a derived class with a prefix test stays a rule") {
	const string src = head + "start => c c.\n"
		"c => any & ~('a' any_run).\n" + any_run;
	CHECK(same_language(src, inputs("ab", 4)) == 1);
}

TEST_CASE("a scanned rule reads the prefix test") {
	const string src = head + "start => t ' ' t.\n"
		"t => (any any) & ~('a' any_run).\n" + any_run;
	const vector<string> in{ "ab bb", "bb bb", "ba ab" };
	const run on = parse_all(src, in, true);
	CHECK(on.trees[0] == "-");
	CHECK(on.trees[1] != "-");
	CHECK(on.trees[2] == "-");
	CHECK(same_language(src, inputs("ab ", 5)) == 1);
}

TEST_CASE("the cost grows linearly with the input") {
	const string src = head +
		"start => item_list.\n"
		"item_list => null | item_list item.\n"
		"item => v | f.\n"
		"v => (d '=' e) & ~(d '(' ')' '{' any_run).\n"
		"f => d '(' ')' b.\n"
		"b => '{' '}' | '{' b '}'.\n"
		"e => 'x' | '(' e ')'.\n"
		"d => 'a'.\n" + any_run;
	vector<string> in;
	for (size_t n : { size_t(50), size_t(100), size_t(200) }) {
		string s;
		for (size_t k = 0; k != n; ++k) s += "a(){}";
		in.push_back(s);
	}
	const run on = parse_all(src, in, true), off = parse_all(src, in, false);
	for (const run* r : { &on, &off })
		for (const string& t : r->trees) CHECK(t != "-");
	const double on1 = double(on.completes[1]) / double(on.completes[0]),
		on2 = double(on.completes[2]) / double(on.completes[1]),
		off2 = double(off.completes[2]) / double(off.completes[1]);
	ostringstream os;
	os << "work on " << on.completes[0] << " " << on.completes[1] << " "
		<< on.completes[2] << ", off " << off.completes[0] << " "
		<< off.completes[1] << " " << off.completes[2];
	const string work = os.str();
	INFO(work);
	CHECK(on1 <= 2.2);
	CHECK(on2 <= 2.2);
	// the old path grows with the square of the input
	CHECK(off2 > 3.0);
}

TEST_CASE("the option off gives the source form back") {
	const string src = head + "start => (x _ any_run) & "
		"~(p _ ('=' | '{') any_run).\n"
		"x => 'a' | 'a' 'b'.\np => 'a'.\n_ => null | ' '.\n" + any_run;
	string with_off, turned_off;
	{
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto g = load(nts, src);
		REQUIRE(g.bind_options().has_value());
		REQUIRE(repo.set("negation-prefix", option_value(false))
			.has_value());
		ostringstream os;
		g.print_internal_grammar(os);
		with_off = os.str();
	}
	{
		nonterminals<char> nts;
		auto g = load(nts, src);
		CHECK(marks(g) == 1);
		g.apply_negation_prefixes(false);
		CHECK(marks(g) == 0);
		ostringstream os;
		g.print_internal_grammar(os);
		turned_off = os.str();
	}
	// both forms keep the new rule __P_0, which no production uses
	CHECK(turned_off.find("__P_0") != string::npos);
	CHECK(turned_off == with_off);
}

TEST_CASE("prefix setup rules survive dynamic setup and option toggles") {
	for (const auto& m : modes) {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto g = load(nts, head + "@dynamic d defaults x.\n"
			"start => s | d '@' s.\n"
			"s => any_run & ~q.\nq => 'a' any_run.\n" + any_run);
		REQUIRE(g.bind_options().has_value());
		grammar_inspector<char, char> gi(g);
		map<size_t, size_t> prefix_heads;
		for (size_t id : gi.prefix_rule_prod_ids())
			prefix_heads[id] = gi.G()[id].first.n();
		REQUIRE_FALSE(prefix_heads.empty());
		auto intact = [&] {
			for (const auto& [id, nt] : prefix_heads) {
				REQUIRE(id < g.size());
				REQUIRE(gi.G()[id].first.n() == nt);
			}
			CHECK(marks(g) == 1);
		};
		parser<char> p(g);
		REQUIRE(p.bind_options().has_value());
		for (const auto& [name, value] : m)
			REQUIRE(repo.set(name, option_value(value)).has_value());
		auto language = [&] {
			for (const string in : { "b", "ab", "x@b", "y@b", "y@ab" }) {
				REQUIRE(repo.set("negation-prefix", option_value(false)).has_value());
				const bool old = p.parse(in.data(), in.size()).found;
				REQUIRE(repo.set("negation-prefix", option_value(true)).has_value());
				CHECK(p.parse(in.data(), in.size()).found == old);
			}
		};
		intact();
		language();
		REQUIRE(g.add_dynamic("d", { "y" }).has_value());
		intact();
		language();
		REQUIRE(repo.set("dynamic", option_value(option_list{ "d=x", "d=y" })).has_value());
		intact();
		language();
		const size_t count = g.size();
		for (size_t k = 0; k != 2; ++k) {
			REQUIRE(repo.set("negation-prefix", option_value(false)).has_value());
			REQUIRE(repo.set("negation-prefix", option_value(true)).has_value());
			CHECK(g.size() == count);
			intact();
		}
	}
}

TEST_CASE("a host dynamic dependency restores the old prefix body") {
	for (const auto& m : modes)
		for (const bool through_option : { false, true })
			for (const bool applied : { false, true }) {
				CAPTURE(through_option);
				CAPTURE(applied);
				options_repository repo;
				options_scope scope(repo);
				nonterminals<char> nts;
				auto g = load(nts, head + "start => any_run & ~(p any_run).\n"
					"p => 'a'.\n" + any_run);
				REQUIRE(g.bind_options().has_value());
				REQUIRE(marks(g) == 1);
				REQUIRE(repo.set("negation-prefix", option_value(false)).has_value());
				grammar_inspector<char, char> gi(g);
				const auto source = gi.G();
				REQUIRE(repo.set("negation-prefix", option_value(true)).has_value());
				parser<char> p(g);
				REQUIRE(p.bind_options().has_value());
				for (const auto& [name, value] : m)
					REQUIRE(repo.set(name, option_value(value)).has_value());
				CHECK(p.parse("b", 1).found);
				CHECK_FALSE(p.parse("a", 1).found);
				REQUIRE(repo.set("negation-prefix", option_value(applied)).has_value());
				if (through_option)
					REQUIRE(repo.set("dynamic", option_value(option_list{ "p=b" })).has_value());
				else REQUIRE(g.add_dynamic("p", { "b" }).has_value());
				CHECK(marks(g) == 0);
				REQUIRE(gi.G().size() >= source.size());
				for (size_t q = 0; q != source.size(); ++q)
					CHECK(gi.G()[q].second == source[q].second);
				for (const bool on : { true, false, true }) {
					REQUIRE(repo.set("negation-prefix", option_value(on)).has_value());
					CHECK(marks(g) == 0);
					for (const string in : { "a", "ab", "b", "bc" })
						CHECK_FALSE(p.parse(in.data(), in.size()).found);
					for (const string in : { "", "c", "ca", "cb" })
						CHECK(p.parse(in.data(), in.size()).found);
				}
			}
}

TEST_CASE("the first enable after a load with the option off") {
	for (size_t mi = 0; mi != modes.size(); ++mi)
		for (const bool candidate : { true, false })
		for (const bool commit : { true, false }) {
			CAPTURE(mi);
			CAPTURE(candidate);
			CAPTURE(commit);
			options_repository repo;
			options_scope scope(repo);
			nonterminals<char> nts;
			auto cc = predefined_char_classes<char>({ "any", "alpha" }, nts);
			prods<char> ps, start(nts("start")), def(nts("def")),
				use(nts("use")), s(nts("s")), q(nts("q")),
				chars(nts("chars")), alpha(nts("alpha")),
				any_run_(nts("any_run")), any(nts("any")),
				name(nts("name")), nll(lit<char>{}), a('a');
			ps(start, def | use);
			ps(def, prods<char>("t ") + chars + "=");
			ps(use, name + prods<char>('@') + s);
			ps(chars, alpha);
			ps(chars, chars + alpha);
			ps(any_run_, nll | (any_run_ + any));
			if (candidate) ps(s, any_run_ & ~(q + any_run_));
			else ps(s, any_run_ & ~q);
			ps(q, a);
			grammar<char>::options o;
			o.negation_prefix = false, o.conjunct_prefix = false;
			o.dynamic = { { "name", { "x" } } };
			grammar<char> g(nts, ps, start, cc, o);
			REQUIRE(g.bind_options().has_value());
			const lit<char> name_l = g.nt("name");
			parser<char>::options po;
			po.dynamic_grow_nts = { { g.nt("def").n(), g.nt("chars").n() } };
			po.on_dynamic_grow = [&](parser<char>::input& in, size_t,
				size_t from, size_t to)
			{
				g.add_dynamic_production_from(name_l,
					in.get_terminals(from, to));
			};
			parser<char> p(g, po);
			REQUIRE(p.bind_options().has_value());
			for (const auto& [n, value] : modes[mi])
				REQUIRE(repo.set(n, option_value(value)).has_value());
			CHECK(marks(g) == 0);
			REQUIRE(g.add_dynamic("name", { "y" }).has_value());
			vector<pair<string, bool>> rows{ { "x@b", true },
				{ "y@b", true }, { "y@", true }, { "y@cb", true },
				{ "y@ab", !candidate }, { "y@a", false }, { "x@a", false },
				{ "z@b", false } };
			// a committed value moves the change count by itself
			if (commit) {
				REQUIRE(p.parse("t Q=", 4).found);
				rows.insert(rows.end(), { { "Q@b", true }, { "Q@ab", !candidate },
					{ "Q@a", false }, { "t Zz=", true } });
			}
			for (const auto& [in, found] : rows) {
				CAPTURE(in);
				CHECK(p.parse(in.data(), in.size()).found == found);
			}
			const size_t changes = g.changes();
			REQUIRE(repo.set("negation-prefix", option_value(true)).has_value());
			CHECK(g.changes() != changes);
			CHECK(marks(g) == (candidate ? 1 : 0));
			parser<char>::parse_options probe;
			probe.start = name_l.n();
			CHECK(p.parse("Q", 1, probe).found == commit);
			// another order makes other class productions at the same ids
			for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
				CAPTURE(it->first);
				CHECK(p.parse(it->first.data(), it->first.size()).found
					== it->second);
			}
		}
}

TEST_CASE("a grammar with a dynamic rule") {
	const string base = head + "@dynamic tn defaults b, bb.\n"
		"x => 'a' | 'a' 'b'.\np => 'a'.\n" + any_run;
	const vector<string> in = inputs("ab= ", 5);
	SUBCASE("the dynamic rule is not in the negated body") {
		CHECK(same_language(base + "start => s | tn ' ' s.\n"
			"s => (x any_run) & ~(p '=' any_run).\n", in) == 1);
	}
	SUBCASE("the dynamic rule is in the negated body") {
		CHECK(same_language(base + "start => (x any_run) & "
			"~(tn '=' any_run).\n", in) == 0);
	}
	SUBCASE("the dynamic rule is in the rule of the body") {
		CHECK(same_language(base + "q => tn '=' any_run.\n"
			"start => (x any_run) & ~(q).\n", in) == 0);
	}
}

TEST_CASE("a tail through more than 8 rules keeps the old body") {
	string chain;
	for (int k = 0; k != 9; ++k)
		chain += "t" + to_string(k) + " => t" + to_string(k + 1) + ".\n";
	const string src = head + "x => 'a' | 'a' 'b'.\np => 'a'.\n" + any_run
		+ chain + "t9 => any_run.\n"
		"start => (x any_run) & ~(p t0).\n";
	CHECK(same_language(src, inputs("abx", 5)) == 0);
	// the same tail through 3 rules gets the mark
	CHECK(same_language(head + "x => 'a' | 'a' 'b'.\np => 'a'.\n" + any_run
		+ "t0 => t1.\nt1 => any_run.\n"
		"start => (x any_run) & ~(p t0).\n", inputs("abx", 5)) == 1);
}

TEST_CASE("a guard that the host disables after the load") {
	const vector<string> in = inputs("ab", 5);
	vector<string> trees[2];
	size_t mk[2] = { 0, 0 };
	for (int on = 0; on != 2; ++on) {
		nonterminals<char> nts;
		auto cc = predefined_char_classes<char>({ "any" }, nts);
		prods<char> ps, start(nts("start")), tail(nts("tail")),
			any_run_(nts("any_run")), any(nts("any")),
			nll(lit<char>{}), a('a');
		ps(any_run_, nll | (any_run_ + any));
		ps(tail, nll);
		ps(tail, tail + any);
		ps.back().guard = "g";
		ps(start, any_run_ & ~(a + tail));
		// a generated parser gives the guards to the constructor
		grammar<char>::options o;
		o.enabled_guards = { "g" }, o.negation_prefix = on;
		grammar<char> g(nts, ps, start, cc, o);
		g.productions_disable("g");
		mk[on] = marks(g);
		parser<char> p(g);
		for (const auto& s : in) {
			auto r = p.parse(s.data(), s.size());
			trees[on].push_back(!r.found ? string("-")
				: parser<char>::tree::get(r.get_bintree()).print_to_str());
		}
	}
	CHECK(mk[1] == 0);
	for (size_t k = 0; k != in.size(); ++k) {
		const string shown = "input \"" + in[k] + "\"";
		INFO(shown);
		CHECK(trees[0][k] == trees[1][k]);
	}
}

namespace {

// 'X' gives U+110000, 'Y' gives 0xFFFFFFFE and 'Z' gives the invalid value.
std::vector<char32_t> raw_decode(parser<char, char32_t>::input& in) {
	if (in.eof()) return {};
	const char ch = in.cur();
	in.next();
	switch (ch) {
		case 'X': return { char32_t(0x110000) };
		case 'Y': return { char32_t(0xFFFFFFFE) };
		case 'Z': return { char32_t(0xFFFFFFFF) };
		default: return { char32_t(static_cast<unsigned char>(ch)) };
	}
}

} // namespace

TEST_CASE("a char32_t grammar gets the prefix test") {
	nonterminals<char, char32_t> nts;
	auto g = load<char32_t>(nts, head + "x => 'a' | 'a' 'b'.\np => 'a'.\n"
		+ any_run + "start => (x any_run) & ~(p any_run).\n");
	CHECK(marks(g) == 1);
}

TEST_CASE("the forms of the tail for char32_t") {
	const string base = head + "start => s.\n"
		"x => 'a' | 'a' 'b'.\np => 'a'.\n_ => null | ' '.\n" + any_run;
	vector<string> in = inputs("ab{= ", 5);
	for (const char* s : { "a\xc3\xa9", "a\xe2\x82\xac{b", "\xf0\x9f\x98\x80",
		"a {\xf0\x9f\x98\x80", "a=\xc3\xa9" }) in.push_back(s);
	SUBCASE("the cpp form") {
		CHECK(same_language<char32_t>(base + "s => (x _ any_run) & "
			"~(p _ ('=' | '{') any_run).\n", in) == 1);
	}
	SUBCASE("a prefix of the span matches P") {
		CHECK(same_language<char32_t>(base + "s => any_run & "
			"~('a' any_run).\n", in) == 1);
	}
	SUBCASE("a group with a star") {
		CHECK(same_language<char32_t>(base + "s => (x _ any_run) & "
			"~(p '{' any*).\n", in) == 1);
	}
}

TEST_CASE("a char32_t input with values that are no code point") {
	const string src = head + "start => any_run & ~('a' any_run).\n"
		+ any_run;
	SUBCASE("bad UTF-8") {
		const vector<string> in{ "a\xff", "ab\xff" "a", "\xff" "a", "a\xff" "b",
			"\xff", "b\xff" };
		CHECK(same_language<char32_t>(src, in) == 1);
	}
	SUBCASE("raw values") {
		const vector<string> in{ "aX", "aY", "aZ", "XaZb", "Za", "aZa", "bX",
			"YZX" };
		CHECK(same_language<char32_t>(src, in, raw_decode) == 1);
		const run on = parse_all<char32_t>(src, in, true, {}, raw_decode);
		// any accepts each value except the invalid value
		CHECK(on.trees[0] == "-");
		CHECK(on.trees[1] == "-");
		CHECK(on.trees[6] != "-");
	}
}

namespace {

// start => wild_run & ~('a' tail), with a class wild that accepts each value
struct wild_run {
	vector<string> trees;
	size_t marks = 0;
};

// The tail is any_run, or any_run with one more alternative. hi accepts
// only U+110000, zc only the invalid value, and d => hi is a derived class.
enum class wild_tail { any_run, with_wild, hi_zc, zc_hi, zc_d_zc };

wild_run parse_wild(wild_tail kind, const vector<string>& in, bool on,
	bool scan = true,
	parser<char, char32_t>::decoder_type decode = raw_decode,
	bool positive = false)
{
	nonterminals<char, char32_t> nts;
	auto cc = predefined_char_classes<char, char32_t>({ "any" }, nts);
	const auto wild = nts("wild"), hi = nts("hi"), zc = nts("zc");
	cc(wild.n(), [](char32_t) { return true; });
	cc(hi.n(), [](char32_t c) { return c == 0x110000; });
	cc(zc.n(), [](char32_t c) { return c == 0xFFFFFFFF; });
	// the hints keep the rules of these classes on the DFA path
	cc.above(wild.n(), { { 0x110000, 0xFFFFFFFE } });
	cc.above(hi.n(), { { 0x110000, 0x110000 } });
	cc.above(zc.n(), {});
	prods<char, char32_t> ps, start(nts("start")), tail(nts("tail")),
		wrun(nts("wild_run")), arun(nts("any_run")), any(nts("any")),
		w(wild), h(hi), z(zc), d(nts("d")), nll(lit<char, char32_t>{}),
		a(U'a');
	ps(wrun, nll | (wrun + w));
	ps(arun, nll | (arun + any));
	switch (kind) {
		case wild_tail::any_run: ps(tail, nll | (tail + any)); break;
		case wild_tail::with_wild:
			ps(tail, nll | (tail + any) | (tail + w)); break;
		case wild_tail::hi_zc: ps(tail, arun | (h + z)); break;
		case wild_tail::zc_hi: ps(tail, arun | (z + h)); break;
		case wild_tail::zc_d_zc:
			ps(d, h);
			ps(tail, arun | (z + d + z));
			break;
	}
	if (positive) ps(start, wrun & (a + tail));
	else ps(start, wrun & ~(a + tail));
	grammar<char, char32_t>::options o;
	o.regular_scan = scan;
	(positive ? o.conjunct_prefix : o.negation_prefix) = on;
	grammar<char, char32_t> g(nts, ps, start, cc, o);
	wild_run r;
	r.marks = marks(g);
	parser<char, char32_t>::options po;
	po.codec.decode = decode;
	for (const bool lr0 : { true, false }) {
		po.parse_opts.lr0_states = lr0;
		parser<char, char32_t> p(g, po);
		for (const auto& s : in) {
			auto res = p.parse(s.data(), s.size());
			r.trees.push_back(!res.found ? string("-")
				: parser<char, char32_t>::tree::get(res.get_bintree())
					.print_to_str());
		}
	}
	return r;
}

void same_wild(wild_tail kind, const vector<string>& in, bool scan,
	parser<char, char32_t>::decoder_type decode = raw_decode)
{
	const wild_run on = parse_wild(kind, in, true, scan, decode),
		off = parse_wild(kind, in, false, scan, decode);
	CHECK(off.marks == 0);
	for (size_t k = 0; k != on.trees.size(); ++k) {
		const string shown = "input \"" + in[k % in.size()] + "\", "
			+ (k < in.size() ? "lr0" : "items") + ", regular-scan "
			+ to_string(scan);
		INFO(shown);
		CHECK(on.trees[k] == off.trees[k]);
	}
}

} // namespace

TEST_CASE("a prefix hit ends at an invalid terminal") {
	const vector<string> in{ "a", "ab", "aZ", "aZa", "aZb", "Za", "aX",
		"bZ", "aZZ", "aZbZ" };
	const wild_run on = parse_wild(wild_tail::any_run, in, true),
		off = parse_wild(wild_tail::any_run, in, false);
	CHECK(on.marks == 1);
	CHECK(off.marks == 0);
	CHECK(off.trees[2] != "-");
	CHECK(off.trees[6] == "-");
	for (size_t k = 0; k != on.trees.size(); ++k) {
		const string shown = "input \"" + in[k % in.size()] + "\"";
		INFO(shown);
		CHECK(on.trees[k] == off.trees[k]);
	}
}

TEST_CASE("a tail class that accepts the invalid value keeps the old body") {
	const vector<string> in{ "a", "aZ", "aZb", "Za" };
	const wild_run on = parse_wild(wild_tail::with_wild, in, true),
		off = parse_wild(wild_tail::with_wild, in, false);
	CHECK(on.marks == 0);
	CHECK(off.trees[1] == "-");
	CHECK(on.trees == off.trees);
}

TEST_CASE("a bad UTF-8 sequence ends a prefix hit") {
	const vector<string> in{ "a\xff", "a\xff" "b", "a\xff" "a", "a", "ab" };
	for (const bool scan : { false, true })
		same_wild(wild_tail::any_run, in, scan, utf8_to_u32_conv);
	const wild_run off = parse_wild(wild_tail::any_run, in, false, false,
		utf8_to_u32_conv);
	CHECK(off.trees[0] != "-");
	CHECK(off.trees[3] == "-");
}

TEST_CASE("a tail class with no character in the store keeps the old body") {
	const vector<string> in{ "a", "aX", "aXZ", "aZX", "aZ", "XZ", "aXZa",
		"aZXZ" };
	for (const wild_tail kind : { wild_tail::hi_zc, wild_tail::zc_hi,
		wild_tail::zc_d_zc })
		for (const bool scan : { false, true }) {
			CHECK(parse_wild(kind, in, true, scan).marks == 0);
			same_wild(kind, in, scan);
		}
}

TEST_CASE("a scanned char32_t rule reads a value above U+10FFFF") {
	const string src = head + "start => t t.\nt => 'a' any.\n";
	const vector<string> in{ "aXaY", "aXab", "aZab" };
	for (const bool scan : { true, false }) {
		const run r = parse_all<char32_t>(src, in,
			true, { { "regular-scan", scan } }, raw_decode);
		const string shown = "regular-scan " + to_string(scan);
		INFO(shown);
		CHECK(r.trees[0] != "-");
		CHECK(r.trees[1] != "-");
		CHECK(r.trees[2] == "-");
	}
}

namespace {

size_t same_conjunct(const string& src, const vector<string>& in) {
	return same_language(src, in, nullptr, conjunct_option);
}

} // namespace

TEST_CASE("a positive conjunct holds when a prefix of the span matches P") {
	const string src = head + "start => any_run & ('a' any_run).\n"
		+ any_run;
	const vector<string> in{ "", "a", "ab", "b", "ba", "abc" };
	for (const bool on : { true, false }) {
		const run r = parse_all(src, in, on, {}, nullptr, conjunct_option);
		CHECK(r.marks == (on ? 1 : 0));
		CHECK(r.trees[0] == "-");
		CHECK(r.trees[1] != "-");
		CHECK(r.trees[2] != "-");
		CHECK(r.trees[3] == "-");
		CHECK(r.trees[4] == "-");
		CHECK(r.trees[5] != "-");
	}
	CHECK(same_conjunct(src, inputs("ab", 6)) == 1);
}

TEST_CASE("the forms of a positive conjunct") {
	const string base = head + "start => s.\n"
		"x => 'a' | 'a' 'b'.\np => 'a'.\n_ => null | ' '.\n" + any_run;
	const vector<string> in = inputs("ab{= ", 5);
	SUBCASE("the cpp form") {
		CHECK(same_conjunct(base + "s => (x _ any_run) & "
			"(p _ ('=' | '{') any_run).\n", in) == 1);
	}
	SUBCASE("a right recursive tail") {
		CHECK(same_conjunct(base + "r => null | any r.\n"
			"s => (x _ any_run) & (p '{' r).\n", in) == 1);
	}
	SUBCASE("a group with a star") {
		CHECK(same_conjunct(base + "s => (x _ any_run) & "
			"(p '{' any*).\n", in) == 1);
	}
	SUBCASE("two tails") {
		CHECK(same_conjunct(base + "s => (x any_run) & "
			"(p '=' any_run any_run).\n", in) == 1);
	}
	SUBCASE("P can match the empty string") {
		CHECK(same_conjunct(base + "q => null | 'a'.\n"
			"s => (x any_run) & (q '=' any_run).\n", in) == 1);
		CHECK(same_conjunct(base + "q => null | 'a'.\n"
			"s => (x any_run) & (q any_run).\n", in) == 1);
	}
	SUBCASE("a rule of the conjunct") {
		CHECK(same_conjunct(base + "q => p '=' any_run.\n"
			"s => (x any_run) & q.\n", in) == 1);
	}
	SUBCASE("two positive prefix tests") {
		CHECK(same_conjunct(base + "s => (x any_run) & (p any_run) & "
			"('a' 'b' any_run).\n", in) == 2);
	}
	SUBCASE("with a negation prefix test") {
		const string src = base + "s => (x any_run) & (p any_run) & "
			"~(p 'b' any_run).\n";
		CHECK(same_conjunct(src, in) == 1);
		CHECK(same_language(src, in) == 1);
	}
}

TEST_CASE("a positive conjunct that keeps its old body") {
	const string base = head + "x => 'a' | 'a' 'b'.\np => 'a'.\n" + any_run;
	const vector<string> in = inputs("abx", 5);
	SUBCASE("the first positive conjunct") {
		CHECK(same_conjunct(base + "start => (p any_run) & (x 'b').\n",
			in) == 0);
	}
	SUBCASE("the only positive conjunct") {
		CHECK(same_conjunct(base + "start => (p any_run) & ~(x 'b').\n",
			in) == 0);
	}
	SUBCASE("R is not the last part") {
		CHECK(same_conjunct(base + "start => (x any_run) & "
			"(p any_run 'x').\n", in) == 0);
	}
	SUBCASE("P is empty") {
		CHECK(same_conjunct(base + "start => (x any_run) & (any_run).\n",
			in) == 0);
	}
	SUBCASE("a tail that is not each string") {
		CHECK(same_conjunct(base + "r => null | r ('a' | 'b').\n"
			"start => (x any_run) & (p r).\n", in) == 0);
	}
	SUBCASE("the head is a lookaround argument") {
		CHECK(same_conjunct(base + "w => (any any) & ('a' any_run).\n"
			"start => >w any_run.\n", in) == 0);
		CHECK(same_conjunct(base + "w => any & (any any_run).\n"
			"start => >w any_run.\n", in) == 0);
	}
	SUBCASE("a dynamic rule in the body") {
		CHECK(same_conjunct(head + "@dynamic tn defaults b, bb.\n"
			"x => 'a' | 'a' 'b'.\n" + any_run + "start => (x any_run) & "
			"(tn any_run).\n", inputs("ab", 5)) == 0);
	}
}

TEST_CASE("a positive conjunct with a guarded tail keeps its old body") {
	const vector<string> in = inputs("ab", 5);
	vector<string> trees[2];
	size_t mk[2] = { 0, 0 };
	for (int on = 0; on != 2; ++on) {
		nonterminals<char> nts;
		auto cc = predefined_char_classes<char>({ "any" }, nts);
		prods<char> ps, start(nts("start")), tail(nts("tail")),
			any_run_(nts("any_run")), any(nts("any")),
			nll(lit<char>{}), a('a');
		ps(any_run_, nll | (any_run_ + any));
		ps(tail, nll);
		ps(tail, tail + any);
		ps.back().guard = "g";
		ps(start, any_run_ & (a + tail));
		grammar<char>::options o;
		o.enabled_guards = { "g" }, o.conjunct_prefix = on;
		grammar<char> g(nts, ps, start, cc, o);
		g.productions_disable("g");
		mk[on] = marks(g);
		parser<char> p(g);
		for (const auto& s : in) {
			auto r = p.parse(s.data(), s.size());
			trees[on].push_back(!r.found ? string("-")
				: parser<char>::tree::get(r.get_bintree()).print_to_str());
		}
	}
	CHECK(mk[1] == 0);
	for (size_t k = 0; k != in.size(); ++k) {
		const string shown = "input \"" + in[k] + "\"";
		INFO(shown);
		CHECK(trees[0][k] == trees[1][k]);
	}
}

TEST_CASE("a positive conjunct with an open char32_t tail class") {
	const vector<string> in{ "a", "aZ", "aZb", "Za", "ab", "b" };
	const wild_run on = parse_wild(wild_tail::with_wild, in, true, true,
		raw_decode, true), off = parse_wild(wild_tail::with_wild, in, false,
		true, raw_decode, true);
	CHECK(on.marks == 0);
	CHECK(on.trees == off.trees);
	const wild_run any_on = parse_wild(wild_tail::any_run, in, true, true,
		raw_decode, true), any_off = parse_wild(wild_tail::any_run, in, false,
		true, raw_decode, true);
	CHECK(any_on.marks == 1);
	CHECK(any_on.trees == any_off.trees);
}

TEST_CASE("the cost of a positive conjunct grows linearly with the input") {
	const string src = head + "start => body.\n"
		"body => null | body decl.\n"
		"decl => 'i' e ';' & ('i' any_run).\n"
		"e => 'x' | '(' e ')'.\n" + any_run;
	vector<string> in;
	for (size_t n : { size_t(50), size_t(100), size_t(200) }) {
		string s;
		for (size_t k = 0; k != n; ++k) s += "i(x);";
		in.push_back(s);
	}
	const run on = parse_all(src, in, true, {}, nullptr, conjunct_option),
		off = parse_all(src, in, false, {}, nullptr, conjunct_option);
	CHECK(on.marks == 1);
	for (const run* r : { &on, &off })
		for (const string& t : r->trees) CHECK(t != "-");
	CHECK(on.trees == off.trees);
	const double on1 = double(on.completes[1]) / double(on.completes[0]),
		on2 = double(on.completes[2]) / double(on.completes[1]),
		off2 = double(off.completes[2]) / double(off.completes[1]);
	ostringstream os;
	os << "work on " << on.completes[0] << " " << on.completes[1] << " "
		<< on.completes[2] << ", off " << off.completes[0] << " "
		<< off.completes[1] << " " << off.completes[2];
	const string work = os.str();
	INFO(work);
	CHECK(on1 <= 2.2);
	CHECK(on2 <= 2.2);
	// the old path grows with the square of the input
	CHECK(off2 > 3.0);
}

TEST_CASE("conjunct-prefix and negation-prefix switch apart") {
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	const string src = head + "x => 'a' | 'a' 'b'.\np => 'a'.\n" + any_run
		+ "start => (x any_run) & (p any_run) & ~(p 'b' any_run).\n";
	auto g = load(nts, src);
	REQUIRE(g.bind_options().has_value());
	const size_t count = g.size();
	auto check = [&](size_t positive, size_t negative) {
		CHECK(kind_marks(g, true) == positive);
		CHECK(kind_marks(g, false) == negative);
		CHECK(g.size() == count);
	};
	check(1, 1);
	size_t mp = g.size(), mc = 0;
	for (size_t p = 0; p != g.size(); ++p)
		for (size_t c = 0; c != g.n_conjs(p); ++c)
			if (g.negation_prefix(p, c) && !g[p][c].neg) mp = p, mc = c;
	REQUIRE(mp != g.size());
	grammar_inspector<char, char> gi(g);
	const lits<char> rewritten = gi.G()[mp].second[mc];
	ostringstream printed, source;
	g.print_production(printed, mp);
	g.print_production(source, mp, false, { false }, true);
	CHECK(printed.str().find("# prefix test") != string::npos);
	CHECK(source.str().find("# prefix test") == string::npos);
	REQUIRE(repo.set(conjunct_option, option_value(false)).has_value());
	check(0, 1);
	const lits<char> old = gi.G()[mp].second[mc];
	CHECK(old != rewritten);
	// the negation of the production keeps its mark
	ostringstream off;
	g.print_production(off, mp);
	CHECK(off.str() == source.str() + "\t # prefix test");
	CHECK(printed.str() != off.str());
	REQUIRE(repo.set(negation_option, option_value(false)).has_value());
	check(0, 0);
	REQUIRE(repo.set(conjunct_option, option_value(true)).has_value());
	check(1, 0);
	CHECK(g.source_conjunct(mp, mc) == old);
	CHECK(gi.G()[mp].second[mc] == rewritten);
	REQUIRE(repo.set(negation_option, option_value(true)).has_value());
	check(1, 1);
}

TEST_CASE("the first conjunct-prefix enable after a load with both off") {
	for (size_t mi = 0; mi != modes.size(); ++mi) {
		CAPTURE(mi);
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto cc = predefined_char_classes<char>({ "any" }, nts);
		prods<char> ps, start(nts("start")), x(nts("x")),
			any_run_(nts("any_run")), any(nts("any")),
			nll(lit<char>{}), a('a'), b('b');
		ps(any_run_, nll | (any_run_ + any));
		ps(x, a | (a + b));
		ps(start, (x + any_run_) & (a + any_run_) & ~(b + any_run_));
		grammar<char>::options o;
		o.negation_prefix = false, o.conjunct_prefix = false;
		grammar<char> g(nts, ps, start, cc, o);
		REQUIRE(g.bind_options().has_value());
		parser<char> p(g);
		REQUIRE(p.bind_options().has_value());
		for (const auto& [n, value] : modes[mi])
			REQUIRE(repo.set(n, option_value(value)).has_value());
		CHECK(marks(g) == 0);
		const vector<string> in = inputs("ab", 5);
		vector<bool> found;
		for (const string& s : in)
			found.push_back(p.parse(s.data(), s.size()).found);
		REQUIRE(repo.set(conjunct_option, option_value(true)).has_value());
		CHECK(kind_marks(g, true) == 1);
		CHECK(kind_marks(g, false) == 0);
		for (size_t k = 0; k != in.size(); ++k) {
			CAPTURE(in[k]);
			CHECK(p.parse(in[k].data(), in[k].size()).found == found[k]);
		}
	}
}

namespace {

const string tail_rules = "p => 'p'.\nq => 'q'.\nr => 'r' 'r'.\n"
	"x_run => any | x_run any.\nnonalnum => ' ' | ';'.\n";

// The printed tree with the alternatives of each ambiguous node sorted. The
// order of the alternatives follows the hash of the nodes, and each run has
// its own nonterminals table.
string sorted_alternatives(const string& printed) {
	struct node { string label; vector<node> kids; };
	node root;
	vector<node*> path{ &root };
	istringstream lines(printed);
	for (string line; getline(lines, line);) {
		const size_t depth = line.find_first_not_of('\t');
		if (depth == string::npos) continue;
		path.resize(depth + 1);
		path[depth]->kids.push_back({ line.substr(depth), {} });
		path.push_back(&path[depth]->kids.back());
	}
	std::function<string(const node&)> text = [&](const node& n) {
		vector<string> kids;
		for (const node& k : n.kids) kids.push_back(text(k));
		if (n.label.starts_with("__AMB__")) sort(kids.begin(), kids.end());
		string s = n.label + "(";
		for (const string& k : kids) s += k + ",";
		return s + ")";
	};
	return text(root);
}

// The sorted texts of all trees of the forest. The first graph alone
// follows the node order, and the split production changes that order.
string all_forest_trees(parser<char>::result& r) {
	vector<string> texts;
	auto* f = r.get_forest();
	f->extract_graphs(f->root(), [&](parser<char>::pgraph& fg) {
		r.inline_grammar_transformations(fg);
		texts.push_back(sorted_alternatives(parser<char>::tree::get(
			fg.extract_tree2()->get()).print_to_str()));
		return true;
	});
	sort(texts.begin(), texts.end());
	string s;
	for (const string& t : texts) s += t + "\n";
	return s;
}

// The forest of each input with conjunct-prefix on and off, on each tree
// path, in each mode and with the auto disambiguation on and off.
void same_forest(const string& src, const vector<string>& in) {
	for (const string path : { "bintree", "forest" })
	for (const bool disambiguate : { true, false })
		for (size_t mi = 0; mi != modes.size(); ++mi) {
			vector<string> trees[2];
			vector<size_t> counts[2], ambiguous[2];
			for (const bool on : { false, true }) {
				options_repository repo;
				options_scope scope(repo);
				nonterminals<char> nts;
				auto g = load(nts, src);
				REQUIRE(g.bind_options().has_value());
				REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
				REQUIRE(repo.set("auto-disambiguate",
					option_value(disambiguate)).has_value());
				parser<char> p(g);
				REQUIRE(p.bind_options().has_value());
				REQUIRE(repo.set("tree-path", option_value(path)).has_value());
				for (const auto& [name, value] : modes[mi])
					REQUIRE(repo.set(name, option_value(value)).has_value());
				for (const string& s : in) {
					auto r = p.parse(s.data(), s.size());
					trees[on].push_back(!r.found ? string("-")
						: path == "forest" ? all_forest_trees(r)
						: sorted_alternatives(parser<char>::tree::get(
							r.get_bintree()).print_to_str()));
					counts[on].push_back(r.found ? r.count_trees() : 0);
					ambiguous[on].push_back(r.found
						? r.ambiguous_nodes().size() : 0);
				}
			}
			for (size_t k = 0; k != in.size(); ++k) {
				const string shown = "tree path " + path + ", mode "
					+ to_string(mi) + ", disambiguate "
					+ to_string(disambiguate) + ", input \"" + in[k] + "\"";
				INFO(shown);
				CHECK(trees[1][k] == trees[0][k]);
				CHECK(counts[1][k] == counts[0][k]);
				CHECK(ambiguous[1][k] == ambiguous[0][k]);
			}
		}
}

// the work of a parse of n declarations with each option value
run growth(const string& src, const string& decl, bool on) {
	vector<string> in;
	for (size_t n : { size_t(50), size_t(100), size_t(200) }) {
		string s;
		for (size_t k = 0; k != n; ++k) s += decl;
		in.push_back(s);
	}
	return parse_all(src, in, on, {}, nullptr, conjunct_option);
}

void grows_linearly(const string& src, const string& decl) {
	const run on = growth(src, decl, true), off = growth(src, decl, false);
	for (const run* r : { &on, &off })
		for (const string& t : r->trees) CHECK(t != "-");
	CHECK(on.trees == off.trees);
	const double on1 = double(on.completes[1]) / double(on.completes[0]),
		on2 = double(on.completes[2]) / double(on.completes[1]),
		off2 = double(off.completes[2]) / double(off.completes[1]);
	ostringstream os;
	os << "work on " << on.completes[0] << " " << on.completes[1] << " "
		<< on.completes[2] << ", off " << off.completes[0] << " "
		<< off.completes[1] << " " << off.completes[2];
	const string work = os.str();
	INFO(work);
	CHECK(on.marks == 1);
	CHECK(on1 <= 2.2);
	CHECK(on2 <= 2.2);
	// the old path grows with the square of the input
	CHECK(off2 > 3.0);
}

} // namespace

TEST_CASE("a free tail in one alternative of a positive conjunct") {
	const vector<string> in = inputs("pqr", 5);
	SUBCASE("a group") {
		CHECK(same_conjunct(head + "start => x_run & (p | q any_run | r).\n"
			+ tail_rules + any_run, in) == 1);
	}
	SUBCASE("a rule") {
		CHECK(same_conjunct(head + "start => x_run & y.\n"
			"y => p | q any_run | r.\n" + tail_rules + any_run, in) == 1);
	}
	SUBCASE("two alternatives with a free tail") {
		CHECK(same_conjunct(head + "start => x_run & (p | q any_run | "
			"r 'p' any_run).\n" + tail_rules + any_run, in) == 1);
	}
	SUBCASE("an alternative that is also a prefix of another") {
		CHECK(same_conjunct(head + "start => x_run & (q | q any_run).\n"
			+ tail_rules + any_run, in) == 1);
	}
	SUBCASE("a third conjunct") {
		CHECK(same_conjunct(head + "start => x_run & (p | q any_run) & "
			"(p | q) any_run.\n" + tail_rules + any_run, in) == 2);
	}
}

TEST_CASE("an optional tail behind a lookahead") {
	const vector<string> in = inputs("pq ;", 5);
	SUBCASE("a group of alternatives") {
		CHECK(same_conjunct(head + "start => x_run & m.\n"
			"m => (p | q) [>nonalnum any_run].\n" + tail_rules + any_run,
			in) == 1);
	}
	SUBCASE("one part") {
		CHECK(same_conjunct(head + "start => x_run & m.\n"
			"m => p [>nonalnum any_run].\n" + tail_rules + any_run, in) == 1);
	}
	SUBCASE("two rules with the form") {
		CHECK(same_conjunct(head + "start => x_run & m | x_run & n.\n"
			"m => p [>nonalnum any_run].\nn => q [>' ' any_run].\n"
			+ tail_rules + any_run, in) == 2);
	}
}

TEST_CASE("a split conjunct keeps the forest") {
	same_forest(head + "start => x_run & (q | q any_run | r).\n" + tail_rules
		+ any_run, inputs("qr", 4));
	same_forest(head + "start => x_run & m.\n"
		"m => (p | q) [>nonalnum any_run].\n" + tail_rules + any_run,
		inputs("pq ", 4));
	// the head is a node inside the tree of another rule
	same_forest(head + "start => s | s ' ' start.\n"
		"s => x_run & (q | q any_run).\n" + tail_rules + any_run,
		inputs("q ", 5));
}

TEST_CASE("a split conjunct keeps the default tree") {
	const string rules = "q => 'q'.\nx_run => any | x_run any.\n" + any_run;
	// the split production gets a larger id than the other production of h
	same_forest(head + "start => h.\n"
		"h => x_run & (q | q any_run) | q x_run.\n" + rules, inputs("qx", 4));
	same_forest(head + "start => h.\n"
		"h => q x_run | x_run & (q | q any_run).\n" + rules, inputs("qx", 4));
}

TEST_CASE("a split conjunct that keeps its old body") {
	const vector<string> in = inputs("pqr", 4);
	SUBCASE("a negation in the production") {
		CHECK(same_conjunct(head + "start => x_run & (p | q any_run) & "
			"~('r' any_run).\n" + tail_rules + any_run, in) == 0);
	}
	SUBCASE("no alternative with a free tail") {
		CHECK(same_conjunct(head + "start => x_run & (p | q | r).\n"
			+ tail_rules + any_run, in) == 0);
	}
	SUBCASE("an optional tail that is not each string") {
		CHECK(same_conjunct(head + "start => x_run & m.\n"
			"m => p [>nonalnum 'q'].\n" + tail_rules + any_run, in) == 0);
	}
	SUBCASE("an optional part with a guarded alternative") {
		CHECK(same_conjunct(head + "@enable g.\nstart => x_run & m.\n"
			"m => p o.\no => null | >nonalnum any_run.\no[g] => 'r'.\n"
			+ tail_rules + any_run, in) == 0);
	}
	SUBCASE("a dynamic rule in an alternative") {
		CHECK(same_conjunct(head + "@dynamic tn defaults p, q.\n"
			"start => x_run & (p | tn any_run).\n" + tail_rules + any_run,
			in) == 0);
	}
	SUBCASE("the first positive conjunct") {
		CHECK(same_conjunct(head + "start => (p | q any_run) & x_run.\n"
			+ tail_rules + any_run, in) == 0);
	}
}

TEST_CASE("a split conjunct switches with conjunct-prefix") {
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	auto g = load(nts, head + "start => x_run & (p | q any_run | r).\n"
		+ tail_rules + any_run);
	REQUIRE(g.bind_options().has_value());
	const size_t count = g.size();
	grammar_inspector<char, char> gi(g);
	size_t sp = g.size(), sc = 0;
	for (size_t p = 0; p != g.size(); ++p)
		for (size_t c = 0; c != g.n_conjs(p); ++c)
			if (g.source_conjunct(p, c) != gi.G()[p].second[c]) sp = p, sc = c;
	REQUIRE(sp != g.size());
	const lits<char> split = gi.G()[sp].second[sc];
	ostringstream printed;
	g.print_production(printed, sp, false, { false }, true);
	CHECK(printed.str().find("__S_") == string::npos);
	CHECK(printed.str().find("# prefix test") == string::npos);
	CHECK(kind_marks(g, true) == 1);
	for (const bool on : { false, true, false, true }) {
		REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
		CHECK(g.size() == count);
		CHECK(kind_marks(g, true) == (on ? 1 : 0));
		CHECK((gi.G()[sp].second[sc] == split) == on);
		ostringstream shown;
		g.print_production(shown, sp);
		CHECK((shown.str().find("# prefix test") != string::npos) == on);
		CHECK(g.has_negation_prefix(sp) == on);
	}
}

namespace {

// the split production of the head of the start rule, or g.size()
size_t split_of_start(grammar_inspector<char, char>& gi, size_t size) {
	for (size_t id : gi.prefix_rule_prod_ids())
		if (gi.G()[id].first == gi.start()) return id;
	return size;
}

} // namespace

TEST_CASE("a host dynamic value drops a split") {
	for (const auto& m : modes)
		for (const bool through_option : { false, true })
			for (const bool applied : { false, true }) {
				CAPTURE(through_option);
				CAPTURE(applied);
				options_repository repo;
				options_scope scope(repo);
				nonterminals<char> nts;
				auto g = load(nts, head + "start => x_run & (p | q any_run).\n"
					+ tail_rules + any_run);
				REQUIRE(g.bind_options().has_value());
				REQUIRE(kind_marks(g, true) == 1);
				grammar_inspector<char, char> gi(g);
				const size_t sp = split_of_start(gi, g.size());
				REQUIRE(sp != g.size());
				CHECK(g.prod_ids_of_literal(gi.start()).contains(sp));
				REQUIRE(repo.set(conjunct_option, option_value(false)).has_value());
				const auto source = gi.G();
				REQUIRE(repo.set(conjunct_option, option_value(true)).has_value());
				parser<char> p(g);
				REQUIRE(p.bind_options().has_value());
				for (const auto& [name, value] : m)
					REQUIRE(repo.set(name, option_value(value)).has_value());
				CHECK(p.parse("qx", 2).found);
				CHECK_FALSE(p.parse("bx", 2).found);
				REQUIRE(repo.set(conjunct_option, option_value(applied)).has_value());
				if (through_option)
					REQUIRE(repo.set("dynamic", option_value(option_list{ "q=b" })).has_value());
				else REQUIRE(g.add_dynamic("q", { "b" }).has_value());
				CHECK(marks(g) == 0);
				REQUIRE(gi.G().size() >= source.size());
				for (size_t k = 0; k != source.size(); ++k)
					CHECK(gi.G()[k].second == source[k].second);
				for (const bool on : { true, false, true }) {
					REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
					CHECK(marks(g) == 0);
					CHECK_FALSE(g.prod_ids_of_literal(gi.start()).contains(sp));
					for (const string in : { "p", "q", "qp", "qr", "b", "bq", "bpp" })
						CHECK(p.parse(in.data(), in.size()).found);
					for (const string in : { "", "r", "pq", "rq", "x" })
						CHECK_FALSE(p.parse(in.data(), in.size()).found);
				}
			}
}

TEST_CASE("a guarded production with a split") {
	for (const auto& m : modes)
		for (const bool on : { true, false }) {
			CAPTURE(on);
			options_repository repo;
			options_scope scope(repo);
			nonterminals<char> nts;
			auto g = load(nts, head + "@enable g.\nstart => 'z'.\n"
				"start[g] => x_run & (p | q any_run).\n" + tail_rules + any_run);
			REQUIRE(g.bind_options().has_value());
			REQUIRE(kind_marks(g, true) == 1);
			grammar_inspector<char, char> gi(g);
			const size_t sp = split_of_start(gi, g.size());
			REQUIRE(sp != g.size());
			CHECK(gi.grdm().contains(sp));
			REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
			for (const bool guard : { true, false, true }) {
				CAPTURE(guard);
				if (guard) g.productions_enable("g");
				else g.productions_disable("g");
				parser<char> p(g);
				REQUIRE(p.bind_options().has_value());
				for (const auto& [name, value] : m)
					REQUIRE(repo.set(name, option_value(value)).has_value());
				CHECK(p.parse("z", 1).found);
				for (const string in : { "p", "q", "qx", "qpq" })
					CHECK(p.parse(in.data(), in.size()).found == guard);
				for (const string in : { "", "r", "pq", "zz" })
					CHECK_FALSE(p.parse(in.data(), in.size()).found);
			}
		}
}

TEST_CASE("the cost of a split conjunct grows linearly with the input") {
	const string base = head + "start => body.\nbody => null | body decl.\n"
		"e => 'x' | '(' e ')'.\nparen => '('.\n" + any_run;
	SUBCASE("a free tail in one alternative") {
		grows_linearly(base + "decl => 'i' e ';' & ('k' | 'i' any_run).\n",
			"i(x);");
	}
	SUBCASE("an optional tail behind a lookahead") {
		grows_linearly(base + "decl => 'i' e ';' & m.\n"
			"m => ('i' | 'k') [>paren any_run].\n", "i(x);");
	}
}
