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
	typename parser<char, T>::decoder_type decode = nullptr)
{
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char, T> nts;
	auto g = load<T>(nts, src);
	REQUIRE(g.bind_options().has_value());
	REQUIRE(repo.set("negation-prefix", option_value(on)).has_value());
	typename parser<char, T>::options o;
	if (decode) o.codec.decode = decode;
	parser<char, T> p(g, o);
	REQUIRE(p.bind_options().has_value());
	REQUIRE(repo.set("measure-counters", option_value(true)).has_value());
	for (const auto& [name, value] : m)
		REQUIRE(repo.set(name, option_value(value)).has_value());
	run r;
	r.marks = marks(g);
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
	typename parser<char, T>::decoder_type decode = nullptr)
{
	size_t marks = 0;
	for (size_t mi = 0; mi != modes.size(); ++mi) {
		const run on = parse_all<T>(src, in, true, modes[mi], decode),
			off = parse_all<T>(src, in, false, modes[mi], decode);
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
			o.negation_prefix = false;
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
	parser<char, char32_t>::decoder_type decode = raw_decode)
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
	ps(start, wrun & ~(a + tail));
	grammar<char, char32_t>::options o;
	o.negation_prefix = on, o.regular_scan = scan;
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
