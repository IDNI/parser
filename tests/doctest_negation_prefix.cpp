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
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace std;
using namespace idni;
using idni::test::counter;

namespace {

// a parse that reads only found and the trees needs no error
template <typename P>
typename P::parse_options no_error(const P& p) {
	auto po = p.default_parse_options();
	po.find_error = false;
	return po;
}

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
	vector<size_t> completes, lr0_runs;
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
	// with no decoder each terminal of a char32_t input is 0
	if constexpr (!std::is_same_v<T, char>) REQUIRE(decode);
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
		auto res = p.parse(in.data(), in.size(), no_error(p));
		r.trees.push_back(!res.found ? string("-")
			: parser<char, T>::tree::get(res.get_bintree()).print_to_str());
		// the item engine and the LR(0) states count their work apart
		r.completes.push_back(counter(res.report(), "complete calls")
			+ counter(res.report(), "lr0 entries")
			+ counter(res.report(), "lr0 fallback items"));
		r.lr0_runs.push_back(counter(res.report(), "lr0 runs"));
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
				const bool old = p.parse(in.data(), in.size(), no_error(p)).found;
				REQUIRE(repo.set("negation-prefix", option_value(true)).has_value());
				CHECK(p.parse(in.data(), in.size(), no_error(p)).found == old);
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
				CHECK(p.parse("b", 1, no_error(p)).found);
				CHECK_FALSE(p.parse("a", 1, no_error(p)).found);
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
						CHECK_FALSE(p.parse(in.data(), in.size(), no_error(p)).found);
					for (const string in : { "", "c", "ca", "cb" })
						CHECK(p.parse(in.data(), in.size(), no_error(p)).found);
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
				REQUIRE(p.parse("t Q=", 4, no_error(p)).found);
				rows.insert(rows.end(), { { "Q@b", true }, { "Q@ab", !candidate },
					{ "Q@a", false }, { "t Zz=", true } });
			}
			for (const auto& [in, found] : rows) {
				CAPTURE(in);
				CHECK(p.parse(in.data(), in.size(), no_error(p)).found == found);
			}
			const size_t changes = g.changes();
			REQUIRE(repo.set("negation-prefix", option_value(true)).has_value());
			CHECK(g.changes() != changes);
			CHECK(marks(g) == (candidate ? 1 : 0));
			parser<char>::parse_options probe;
			probe.start = name_l.n();
			probe.find_error = false;
			CHECK(p.parse("Q", 1, probe).found == commit);
			// another order makes other class productions at the same ids
			for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
				CAPTURE(it->first);
				CHECK(p.parse(it->first.data(), it->first.size(),
					no_error(p)).found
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
			auto r = p.parse(s.data(), s.size(), no_error(p));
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
			"~(p _ ('=' | '{') any_run).\n", in, utf8_to_u32_conv) == 1);
	}
	SUBCASE("a prefix of the span matches P") {
		CHECK(same_language<char32_t>(base + "s => any_run & "
			"~('a' any_run).\n", in, utf8_to_u32_conv) == 1);
	}
	SUBCASE("a group with a star") {
		CHECK(same_language<char32_t>(base + "s => (x _ any_run) & "
			"~(p '{' any*).\n", in, utf8_to_u32_conv) == 1);
	}
}

TEST_CASE("a char32_t input with values that are no code point") {
	const string src = head + "start => any_run & ~('a' any_run).\n"
		+ any_run;
	SUBCASE("bad UTF-8") {
		const vector<string> in{ "a\xff", "ab\xff" "a", "\xff" "a", "a\xff" "b",
			"\xff", "b\xff" };
		CHECK(same_language<char32_t>(src, in, utf8_to_u32_conv) == 1);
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
			auto res = p.parse(s.data(), s.size(), no_error(p));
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
			auto r = p.parse(s.data(), s.size(), no_error(p));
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
			found.push_back(p.parse(s.data(), s.size(), no_error(p)).found);
		REQUIRE(repo.set(conjunct_option, option_value(true)).has_value());
		CHECK(kind_marks(g, true) == 1);
		CHECK(kind_marks(g, false) == 0);
		for (size_t k = 0; k != in.size(); ++k) {
			CAPTURE(in[k]);
			CHECK(p.parse(in[k].data(), in[k].size(), no_error(p)).found
				== found[k]);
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
template <typename T = char>
string all_forest_trees(typename parser<char, T>::result& r) {
	vector<string> texts;
	auto* f = r.get_forest();
	f->extract_graphs(f->root(), [&](typename parser<char, T>::pgraph& fg) {
		r.inline_grammar_transformations(fg);
		texts.push_back(sorted_alternatives(parser<char, T>::tree::get(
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
template <typename T = char>
void same_forest(const string& src, const vector<string>& in,
	typename parser<char, T>::decoder_type decode = nullptr)
{
	if constexpr (!std::is_same_v<T, char>) REQUIRE(decode);
	for (const string path : { "bintree", "forest" })
	for (const bool disambiguate : { true, false })
		for (size_t mi = 0; mi != modes.size(); ++mi) {
			vector<string> trees[2];
			vector<size_t> counts[2], ambiguous[2];
			for (const bool on : { false, true }) {
				options_repository repo;
				options_scope scope(repo);
				nonterminals<char, T> nts;
				auto g = load<T>(nts, src);
				REQUIRE(g.bind_options().has_value());
				REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
				REQUIRE(repo.set("auto-disambiguate",
					option_value(disambiguate)).has_value());
				typename parser<char, T>::options o;
				if (decode) o.codec.decode = decode;
				parser<char, T> p(g, o);
				REQUIRE(p.bind_options().has_value());
				REQUIRE(repo.set("tree-path", option_value(path)).has_value());
				for (const auto& [name, value] : modes[mi])
					REQUIRE(repo.set(name, option_value(value)).has_value());
				for (const string& s : in) {
					auto r = p.parse(s.data(), s.size(), no_error(p));
					trees[on].push_back(!r.found ? string("-")
						: path == "forest" ? all_forest_trees<T>(r)
						: sorted_alternatives(parser<char, T>::tree::get(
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
				CHECK(p.parse("qx", 2, no_error(p)).found);
				CHECK_FALSE(p.parse("bx", 2, no_error(p)).found);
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
						CHECK(p.parse(in.data(), in.size(), no_error(p)).found);
					for (const string in : { "", "r", "pq", "rq", "x" })
						CHECK_FALSE(p.parse(in.data(), in.size(), no_error(p)).found);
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
				CHECK(p.parse("z", 1, no_error(p)).found);
				for (const string in : { "p", "q", "qx", "qpq" })
					CHECK(p.parse(in.data(), in.size(), no_error(p)).found == guard);
				for (const string in : { "", "r", "pq", "zz" })
					CHECK_FALSE(p.parse(in.data(), in.size(), no_error(p)).found);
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

namespace {

template <typename T = char>
size_t suffix_marks(const string& src, bool on) {
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char, T> nts;
	auto g = load<T>(nts, src);
	REQUIRE(g.bind_options().has_value());
	REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
	size_t n = 0;
	for (size_t p = 0; p != g.size(); ++p)
		for (size_t c = 0; c != g.n_conjs(p); ++c)
			n += g.suffix_of(p, c) != nullptr;
	return n;
}

// the trees of each input with the option on and off, with and without the
// regular scan, which reads a regular conjunction as one automaton
void same_suffix(const string& src, const vector<string>& in) {
	for (const mode& m : { mode{}, mode{ { "regular-scan", false } } }) {
		const run on = parse_all(src, in, true, m, nullptr, conjunct_option),
			off = parse_all(src, in, false, m, nullptr, conjunct_option);
		for (size_t k = 0; k != in.size(); ++k) {
			const string shown = "regular-scan " + to_string(m.empty())
				+ ", input \"" + in[k] + "\"";
			INFO(shown);
			CHECK(on.trees[k] == off.trees[k]);
		}
	}
	same_conjunct(src, in);
}

} // namespace

// y completes over [i, j] only after the solver accepts its own group at i,
// so the group of s at i must wait for the probe of y at i. The solver runs
// only without the regular scan.
TEST_CASE("a free-head conjunct waits for its probe at the same start") {
	const string tail = "y => 'a' any & any 'b'.\n" + any_run;
	// the item engine and the LR(0) states, with the number of LR(0) runs
	const vector<pair<mode, size_t>> solvers{
		{ { { "regular-scan", false }, { "lr0-states", false } }, 0 },
		{ { { "regular-scan", false }, { "lr0-states", true } }, 1 } };
	// the spans of s that equal the span of y
	const vector<string> same_start{ "ab", "xab", "xxab" };
	// the spans where y starts after s, or where no y ends
	const vector<string> later{ "aab", "bab", "xaab", "abab", "a", "b",
		"ba", "abx", "x", "" };
	SUBCASE("an inner rule") {
		const string src = head + "start => s | 'x' start.\n"
			"s => any_run & (any_run y).\n" + tail;
		CHECK(suffix_marks(src, true) == 1);
		CHECK(suffix_marks(src, false) == 0);
		for (const auto& [m, runs] : solvers) {
			const run r = parse_all(src, same_start, true, m, nullptr,
				conjunct_option);
			for (size_t k = 0; k != same_start.size(); ++k) {
				const string shown = "input \"" + same_start[k]
					+ "\", lr0 runs " + to_string(runs);
				INFO(shown);
				CHECK(r.trees[k] != "-");
				CHECK(r.lr0_runs[k] == runs);
			}
		}
		same_suffix(src, same_start);
		same_suffix(src, later);
		same_suffix(src, inputs("abx", 6));
		same_forest(src, inputs("abx", 4, 40, 8));
	}
	SUBCASE("the start rule") {
		const string src = head + "start => any_run & (any_run y).\n" + tail;
		CHECK(suffix_marks(src, true) == 1);
		for (const auto& [m, runs] : solvers) {
			const run r = parse_all(src, { "ab", "xab", "aba" }, true,
				m, nullptr, conjunct_option);
			const string shown = "lr0 runs " + to_string(runs);
			INFO(shown);
			CHECK(r.trees[0] != "-");
			CHECK(r.trees[1] != "-");
			CHECK(r.trees[2] == "-");
			CHECK(r.lr0_runs == vector<size_t>(3, runs));
		}
		same_suffix(src, inputs("abx", 6));
		same_forest(src, inputs("abx", 4, 40, 8));
	}
	SUBCASE("a char32_t grammar") {
		const string src = head + "start => any_run & (any_run y).\n" + tail;
		CHECK(suffix_marks<char32_t>(src, true) == 1);
		vector<string> in = inputs("abx", 4, 40, 8);
		for (const char* s : { "\xc3\xa9" "ab", "a\xc3\xa9" "b", "\xff" "ab",
			"a\xff" "b", "ab\xff", "\xe2\x82" "ab" }) in.push_back(s);
		// without a decoder each terminal of a char32_t input is 0
		const auto utf8 = utf8_to_u32_conv;
		const run found = parse_all<char32_t>(src, { "ab", "xab",
			"\xc3\xa9" "ab", "\xff" "ab" }, true, {}, utf8, conjunct_option);
		CHECK(found.trees[0] != "-");
		CHECK(found.trees[1] != "-");
		CHECK(found.trees[2] != "-");
		CHECK(found.trees[3] == "-");
		same_language<char32_t>(src, in, utf8, conjunct_option);
		const mode no_scan{ { "regular-scan", false } };
		const run on = parse_all<char32_t>(src, in, true, no_scan, utf8,
			conjunct_option), off = parse_all<char32_t>(src, in, false,
			no_scan, utf8, conjunct_option);
		CHECK(on.trees == off.trees);
		same_forest<char32_t>(src, in, utf8);
	}
}

namespace {

// the full error of each failed input with the option on or off
vector<string> errors(const string& src, const vector<string>& in, bool on,
	const mode& m)
{
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	auto g = load(nts, src);
	REQUIRE(g.bind_options().has_value());
	REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
	parser<char> p(g);
	REQUIRE(p.bind_options().has_value());
	for (const auto& [name, value] : m)
		REQUIRE(repo.set(name, option_value(value)).has_value());
	REQUIRE(repo.set("measure-counters", option_value(true)).has_value());
	vector<string> r;
	for (const string& s : in) {
		auto res = p.parse(s.data(), s.size());
		r.push_back(res.found ? string("found")
			: to_string(res.parse_error.loc) + " " + res.parse_error.to_str(
				parser<char>::error::info_lvl::INFO_ROOT_CAUSE));
		r.back() += " seeds " + to_string(
			counter(res.report(), "suffix probe seeds"));
	}
	return r;
}

// The error position and the full error are the same with the option on and
// off. The old free head reads to the end of the input once its parent
// starts, so the probes start there too, and the replay reads the old body.
void same_error(const string& src, const vector<string>& in) {
	// with no first sets and no scan only the suffix test starts the replay
	for (const mode& m : { mode{}, mode{ { "regular-scan", false } },
		mode{ { "stop-at-dead", false } }, mode{ { "first-sets", false } },
		mode{ { "first-sets", false }, { "regular-scan", false } } })
	{
		vector<string> on = errors(src, in, true, m),
			off = errors(src, in, false, m);
		for (size_t k = 0; k != in.size(); ++k) {
			const string shown = "input \"" + in[k] + "\", mode "
				+ (m.empty() ? string("default") : m[0].first)
				+ (m.size() > 1 ? " and " + m[1].first : string());
			INFO(shown);
			CHECK(off[k].ends_with(" seeds 0"));
			on[k].erase(on[k].rfind(" seeds ")),
				off[k].erase(off[k].rfind(" seeds "));
			CHECK(on[k] == off[k]);
		}
	}
}

} // namespace

TEST_CASE("a probe does not move the error of a failed parse") {
	const string y = "y => 'a' any & any 'b'.\n"
		"t => 'a' t | 'b' t | 'a' | 'b'.\n" + any_run;
	const string later = head + "start => 'x' s ';' | 'z'.\n"
		"s => t & (any_run y).\n" + y;
	SUBCASE("the parent at the start") {
		same_error(head + "start => s ';' | 'x' start.\n"
			"s => t & (any_run y).\n" + y,
			{ "abq;", "aqab;", "ab;q", "xq", "abab;;", "aa;", "q" });
	}
	SUBCASE("the parent after a prefix") {
		same_error(later,
			{ "q", "zq", "zab", "qab", "xq", "xab;q", "xxab", "xa" });
	}
	SUBCASE("the optional form") {
		same_error(head + "start => 'x' s ';' | 'z'.\n"
			"s => t & ([any_run ' '] y).\n" + y,
			{ "q", "zab", "xq", "x ab;q", "xa b", "xab;;" });
	}
	SUBCASE("a conjunct with no parentheses") {
		same_error(head + "start => 'x' s ';' | 'z'.\n"
			"s => t & any_run y.\n" + y,
			{ "q", "zab", "xq", "xab;q", "xaab", "xab;;" });
	}
	SUBCASE("no probe starts before its parent") {
		const mode m{ { "regular-scan", false }, { "lr0-states", false } };
		const vector<string> r = errors(later, { "zab", "xab;q" }, true, m);
		CHECK(r[0].ends_with(" seeds 0"));
		CHECK(!r[1].ends_with(" seeds 0"));
		// a rejected LR(0) run drops its counters, so the inputs parse
		const vector<string> lr0 = errors(later, { "z", "xab;" }, true,
			{ { "regular-scan", false } });
		CHECK(lr0[0] == "found seeds 0");
		CHECK(lr0[1].starts_with("found seeds "));
		CHECK(lr0[1] != "found seeds 0");
	}
}

// ([R c] P) holds when P matches the span, or when P matches a suffix of it
// that starts after a c.
TEST_CASE("an optional free head with a boundary") {
	const string base = "@use char classes any, space.\n"
		"start => s | 'x' start.\nq => 'b' | 'a' 'b'.\n"
		"y => 'a' any & any 'b'.\n" + any_run;
	const vector<string> in = inputs("ab x", 5);
	const vector<string> small = inputs("ab x", 4, 40, 8);
	auto rows = [&](const string& src) {
		CHECK(suffix_marks(src, true) == 1);
		CHECK(suffix_marks(src, false) == 0);
		same_suffix(src, in);
		same_forest(src, small);
	};
	SUBCASE("the named spans") {
		const string src = base + "s => any_run & ([any_run ' '] q).\n";
		// exact P at the start, one boundary, a longer head, a missing
		// boundary, and a qualified hit beside an unqualified one
		const vector<string> named{ "b", "ab", " b", " ab", "a xx ab",
			"aab", "a b", "ba", "a  b" };
		const vector<bool> holds{ true, true, true, true, true,
			false, true, false, true };
		for (const mode& m : { mode{}, mode{ { "regular-scan", false } } })
			for (const bool on : { true, false }) {
				const run r = parse_all(src, named, on, m, nullptr,
					conjunct_option);
				for (size_t k = 0; k != named.size(); ++k) {
					const string shown = "input \"" + named[k] + "\", on "
						+ to_string(on);
					INFO(shown);
					CHECK((r.trees[k] != "-") == holds[k]);
				}
			}
		rows(src);
	}
	SUBCASE("P with its own conjunction") {
		rows(base + "s => any_run & ([any_run ' '] y).\n");
	}
	SUBCASE("a class boundary") {
		rows(base + "s => any_run & ([any_run space] q).\n");
	}
	SUBCASE("a rule of one-terminal boundaries") {
		rows(base + "nw => ';' | space | 'x'.\n"
			"s => any_run & ([any_run nw] q).\n");
	}
	SUBCASE("two free rules before the boundary") {
		rows(base + "s => any_run & ([any_run any_run ' '] q).\n");
	}
	SUBCASE("a boundary that reads two terminals keeps the old body") {
		const string src = base + "s => any_run & ([any_run ' ' ' '] q).\n";
		CHECK(suffix_marks(src, true) == 0);
		same_suffix(src, in);
	}
	SUBCASE("a head with no free rule keeps the old body") {
		const string src = base + "s => any_run & (['x' ' '] q).\n";
		CHECK(suffix_marks(src, true) == 0);
		same_suffix(src, in);
	}
	SUBCASE("other heads keep the old body") {
		for (const string& body : { "['x'] q", "[any_run q] q",
			"[any_run !>'a'] q", ">'a' q", "any_run [q]" })
		{
			const string src = base + "s => any_run & (" + body + ").\n";
			INFO(src);
			CHECK(suffix_marks(src, true) == 0);
			same_suffix(src, inputs("ab x", 4, 40, 8));
		}
	}
	SUBCASE("a conjunct with no parentheses") {
		rows(base + "s => any_run & any_run q.\n");
	}
	SUBCASE("two suffix tests, one of them open") {
		const string src = "@use char classes any.\n"
			"start => 'x' s | 'z' u.\nq => 'b' | 'a' 'b'.\n"
			"s => any_run & (any_run q).\n"
			"u => any_run & ([any_run ' '] q).\n" + any_run;
		CHECK(suffix_marks(src, true) == 2);
		same_suffix(src, inputs("abxz ", 5));
	}
}

namespace {

// each sequence of up to n of the words
vector<string> sentences(const vector<string>& words, size_t n) {
	vector<string> r{ "" };
	for (size_t l = 0, b = 0; l != n; ++l) {
		const size_t to = r.size();
		for (size_t k = b; k != to; ++k)
			for (const string& w : words) r.push_back(r[k] + w);
		b = to;
	}
	return r;
}

} // namespace

TEST_CASE("the enum head of the cpp grammar") {
	const string src = "@use char classes any, alpha.\n"
		"start => enum_head_colon.\n"
		"enum_head_colon => (decl & ([any_run nonword_char] \"enum\" __ "
		"[nested_name_specifier _] identifier))\n"
		"\t_ (member_declarator_list & (':' !>':' any_run)).\n"
		"decl => dname | decl __ dname.\n"
		"dname => word | word \"::\" word.\n"
		"word => alpha | word alpha.\n"
		"identifier => word & ~\"enum\".\n"
		"nested_name_specifier => word \"::\".\n"
		"__ => ' ' | __ ' '.\n_ => __ | null.\n"
		"nonword_char => ' ' | ':' | ';' | '('.\n"
		"member_declarator_list => ':' word | member_declarator_list ',' "
		"word.\n" + any_run;
	CHECK(suffix_marks(src, true) == 1);
	const vector<string> named{ "enum a :b", "x enum a:b", "xenum a:b",
		"enum c::a :b", "x(enum a :b", "enum enum :b" };
	const vector<bool> holds{ true, true, false, true, false, false };
	const run r = parse_all(src, named, true, { { "regular-scan", false } },
		nullptr, conjunct_option);
	for (size_t k = 0; k != named.size(); ++k) {
		const string shown = "input \"" + named[k] + "\"";
		INFO(shown);
		CHECK((r.trees[k] != "-") == holds[k]);
	}
	same_suffix(src, named);
	same_suffix(src, sentences({ "enum", " ", "a", ":", "::", "(", "x" }, 4));
}

namespace {

// The heads of s => wild_run & H, where the class wild accepts each value.
// So the span of s can hold an invalid terminal, and only R stops there.
enum class head_kind { plain, optional, p_reads_invalid, c_reads_invalid };

struct head_run {
	size_t marks = 0;
	vector<string> trees, forests;
	vector<size_t> counts, lr0_runs;
};

// start => s post | pre start, with pre => 'x' | zc and post => null | zc.
// zc accepts only the invalid value, and zs the invalid value and ' '.
head_run parse_head(head_kind kind, const vector<string>& in, bool on,
	bool scan, bool disambiguate,
	parser<char, char32_t>::decoder_type decode)
{
	nonterminals<char, char32_t> nts;
	auto cc = predefined_char_classes<char, char32_t>({ "any" }, nts);
	const auto wild = nts("wild"), zc = nts("zc"), zs = nts("zs");
	cc(wild.n(), [](char32_t) { return true; });
	cc(zc.n(), [](char32_t c) { return c == 0xFFFFFFFF; });
	cc(zs.n(), [](char32_t c) { return c == 0xFFFFFFFF || c == U' '; });
	cc.above(wild.n(), { { 0x110000, 0xFFFFFFFE } });
	cc.above(zc.n(), {});
	cc.above(zs.n(), {});
	prods<char, char32_t> ps, start(nts("start")), pre(nts("pre")),
		post(nts("post")), s(nts("s")), q(nts("q")), o(nts("o")),
		wrun(nts("wild_run")), arun(nts("any_run")), any(nts("any")),
		w(wild), z(zc), zsp(zs), nll(lit<char, char32_t>{}), a(U'a'),
		b(U'b'), x(U'x'), sp(U' ');
	ps(wrun, nll | (wrun + w));
	ps(arun, nll | (arun + any));
	ps(pre, x | z);
	ps(post, nll | z);
	ps(start, (s + post) | (pre + start));
	ps(q, kind == head_kind::p_reads_invalid ? b | (z + b) : b | (a + b));
	switch (kind) {
		case head_kind::plain:
		case head_kind::p_reads_invalid: ps(s, wrun & (arun + q)); break;
		case head_kind::optional:
			ps(o, nll | (arun + sp)), ps(s, wrun & (o + q)); break;
		case head_kind::c_reads_invalid:
			ps(o, nll | (arun + zsp)), ps(s, wrun & (o + q)); break;
	}
	grammar<char, char32_t>::options go;
	go.regular_scan = scan, go.conjunct_prefix = on;
	go.auto_disambiguate = disambiguate;
	grammar<char, char32_t> g(nts, ps, start, cc, go);
	head_run r;
	for (size_t p = 0; p != g.size(); ++p)
		for (size_t c = 0; c != g.n_conjs(p); ++c)
			r.marks += g.suffix_of(p, c) != nullptr;
	parser<char, char32_t>::options po;
	po.codec.decode = decode;
	po.parse_opts.regular_scan = scan;
	po.parse_opts.measure_counters = true;
	using tree = parser<char, char32_t>::tree;
	for (const bool lr0 : { true, false }) {
		po.parse_opts.lr0_states = lr0;
		parser<char, char32_t> p(g, po);
		for (const auto& str : in) {
			auto res = p.parse(str.data(), str.size(), no_error(p));
			r.trees.push_back(!res.found ? string("-") : sorted_alternatives(
				tree::get(res.get_bintree()).print_to_str()));
			r.counts.push_back(res.found ? res.count_trees() : 0);
			r.counts.push_back(res.found ? res.ambiguous_nodes().size() : 0);
			r.lr0_runs.push_back(counter(res.report(), "lr0 runs"));
		}
	}
	po.parse_opts.lr0_states = false;
	po.parse_opts.tree_path = parse_tree_path::forest_path;
	parser<char, char32_t> p(g, po);
	for (const auto& str : in) {
		auto res = p.parse(str.data(), str.size(), no_error(p));
		r.forests.push_back(!res.found ? string("-")
			: all_forest_trees<char32_t>(res));
	}
	return r;
}

// The language and the forest are the same with the option on and off, in
// the LR(0) states and in the item engine. Gives the marks with the option on.
size_t same_head(head_kind kind, const vector<string>& in,
	parser<char, char32_t>::decoder_type decode)
{
	size_t marks = 0;
	for (const bool scan : { true, false })
	for (const bool disambiguate : { true, false }) {
		const head_run on = parse_head(kind, in, true, scan, disambiguate,
			decode), off = parse_head(kind, in, false, scan, disambiguate,
			decode);
		CHECK(off.marks == 0);
		marks = on.marks;
		for (size_t k = 0; k != on.trees.size(); ++k) {
			const string shown = "input \"" + in[k % in.size()] + "\", "
				+ (k < in.size() ? "lr0" : "items") + ", regular-scan "
				+ to_string(scan) + ", disambiguate "
				+ to_string(disambiguate);
			INFO(shown);
			CHECK(on.trees[k] == off.trees[k]);
			CHECK(on.counts[2 * k] == off.counts[2 * k]);
			CHECK(on.counts[2 * k + 1] == off.counts[2 * k + 1]);
			CHECK(on.lr0_runs[k] == (k < in.size() ? 1u : 0u));
			if (k < in.size()) CHECK(on.forests[k] == off.forests[k]);
		}
	}
	return marks;
}

// 'Z' and "\xff" give the invalid value. Each input names its case: the
// invalid value before, inside or after the span of s, and a boundary
// before or after it.
const vector<string> raw_heads{ "", "b", "ab", "Zb", "Zab", "aZb", "ZaZb",
	"xZb", "xaZb", "bZ", "abZ", "aZbZ", "Z", "ZZb", "Xb", "aXb", "YZb",
	" b", "Z b", "aZ b", "Z ab", " Zb", "xZ b", "x aZ b", "Z  b", "a Zb" };
const vector<string> utf8_heads{ "b", "\xff" "b", "\xff" "ab", "a\xff" "b",
	"b\xff", "ab\xff", "x\xff" "ab", "\xc3\xa9" "b", "a\xc3\xa9" "b",
	"\xe2\x82" "ab", "a\xe2\x82" "b", "\xff" " b", "a\xff" " b",
	" \xff" "b", "\xc3\xa9" " ab", "a \xff" "b" };

} // namespace

// R does not cross an invalid terminal. When P and c cannot read one, the
// parser bounds the start of the span after the last invalid terminal.
TEST_CASE("a free head does not cross an invalid terminal") {
	for (const head_kind kind : { head_kind::plain, head_kind::optional }) {
		const string shown = "optional " + to_string(
			kind == head_kind::optional);
		INFO(shown);
		CHECK(same_head(kind, raw_heads, raw_decode) == 1);
		CHECK(same_head(kind, utf8_heads, utf8_to_u32_conv) == 1);
	}
	const head_run off = parse_head(head_kind::plain, raw_heads, false, true,
		true, raw_decode);
	// the inputs "Zb", "aZb" and "bZ"
	CHECK(off.trees[3] != "-");
	CHECK(off.trees[5] == "-");
	CHECK(off.trees[9] != "-");
}

namespace {

// The cycle report of the grammar, then the tree or the error of each input
// with the lines of its report that name a cycle.
vector<string> cycle_runs(const string& src, const vector<string>& in,
	bool on, const mode& m)
{
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	auto g = load(nts, src);
	REQUIRE(g.bind_options().has_value());
	REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
	parser<char> p(g);
	REQUIRE(p.bind_options().has_value());
	for (const auto& [name, value] : m)
		REQUIRE(repo.set(name, option_value(value)).has_value());
	ostringstream gs;
	g.negation_cycles().print(gs);
	vector<string> r{ gs.str() };
	for (const string& s : in) {
		auto res = p.parse(s.data(), s.size());
		string t = res.found ? parser<char>::tree::get(res.get_bintree())
				.print_to_str()
			: to_string(res.parse_error.loc) + " " + res.parse_error.to_str(
				parser<char>::error::info_lvl::INFO_BASIC);
		ostringstream rs;
		res.report().print(rs);
		istringstream lines(rs.str());
		for (string line; getline(lines, line);)
			if (line.find("cycle") != string::npos) t += "\n" + line;
		r.push_back(t);
	}
	return r;
}

void same_cycles(const string& src, const vector<string>& in) {
	for (const mode& m : { mode{}, mode{ { "lr0-states", false } },
		mode{ { "regular-scan", false } } })
	{
		const vector<string> on = cycle_runs(src, in, true, m),
			off = cycle_runs(src, in, false, m);
		CHECK(on[0] == off[0]);
		for (size_t k = 0; k != in.size(); ++k) {
			const string shown = "input \"" + in[k] + "\", mode "
				+ (m.empty() ? string("default") : m[0].first);
			INFO(shown);
			CHECK(on[k + 1] == off[k + 1]);
		}
	}
}

} // namespace

// P reaches the parent rule at the same start: through a negation, which
// makes a cycle on one span, and through a positive unit step.
TEST_CASE("a P that reaches the parent rule at the same start") {
	SUBCASE("a cycle through a negation") {
		const string src = head + "start => a | 'y' start.\n"
			"a => d & ~b.\nb => any_run & (any_run a).\n"
			"d => 'x' | d 'x'.\n" + any_run;
		CHECK(suffix_marks(src, true) == 1);
		const vector<string> in = inputs("xy", 4, 20, 8);
		const vector<string> off = cycle_runs(src, in, false, {});
		CHECK(off[0].find("cycle") != string::npos);
		CHECK(off[2].find("cycle") != string::npos);
		same_cycles(src, in);
	}
	SUBCASE("a positive unit step") {
		const string src = head + "start => s | 'y' start.\n"
			"s => any_run & (any_run t).\nt => 'a' | s 'b' | s.\n"
			+ any_run;
		CHECK(suffix_marks(src, true) == 1);
		const vector<string> in = inputs("aby", 4, 40, 8);
		same_cycles(src, in);
		same_suffix(src, in);
	}
}

TEST_CASE("a P or a c that reads the invalid value keeps the old body") {
	CHECK(same_head(head_kind::p_reads_invalid, raw_heads, raw_decode) == 0);
	CHECK(same_head(head_kind::c_reads_invalid, raw_heads, raw_decode) == 0);
	CHECK(same_head(head_kind::c_reads_invalid, utf8_heads,
		utf8_to_u32_conv) == 0);
}

namespace {

// each production of g, in its source form or as it is now
vector<string> production_texts(const grammar<char>& g, bool source) {
	vector<string> r;
	for (size_t p = 0; p != g.size(); ++p) {
		ostringstream os;
		g.print_production(os, p, false, { false }, source);
		r.push_back(os.str());
	}
	return r;
}

} // namespace

// The source form of a suffix test is its head form, and the toggles of both
// options in each order give the same productions for each state.
TEST_CASE("a suffix test keeps its source form across option toggles") {
	const string src = head + "start => s | t | u | v | w.\n"
		"s => any_run & (any_run q).\n"
		"t => any_run & any_run q.\n"
		"u => any_run & ([any_run ' '] q).\n"
		"v => any_run & ~('a' any_run).\n"
		"w => 'x' any_run & ('x' q any_run).\n"
		"q => 'b' | 'a' 'b'.\n" + any_run;
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	auto g = load(nts, src);
	REQUIRE(g.bind_options().has_value());
	const size_t n = g.size();
	const vector<string> source = production_texts(g, true);
	size_t tests = 0;
	for (size_t p = 0; p != g.size(); ++p)
		for (size_t c = 0; c != g.n_conjs(p); ++c) {
			if (!g.suffix_of(p, c)) continue;
			++tests;
			ostringstream body;
			for (const auto& l : g.source_conjunct(p, c)) body << l << " ";
			const string b = body.str();
			INFO(b);
			CHECK(b.find("__H_") == string::npos);
			if (g(p).to_std_string() == "t") CHECK(b == "any_run q ");
		}
	CHECK(tests == 3);
	// each state of (negation-prefix, conjunct-prefix) and its productions
	map<pair<bool, bool>, vector<string>> seen;
	seen[{ true, true }] = production_texts(g, false);
	const vector<pair<string, bool>> steps{
		{ conjunct_option, false }, { negation_option, false },
		{ conjunct_option, true }, { conjunct_option, false },
		{ negation_option, true }, { negation_option, false },
		{ conjunct_option, true }, { negation_option, true },
		{ negation_option, false }, { conjunct_option, false },
		{ conjunct_option, true }, { negation_option, true } };
	bool neg = true, conj = true;
	for (const auto& [option, value] : steps) {
		REQUIRE(repo.set(option, option_value(value)).has_value());
		(option == negation_option ? neg : conj) = value;
		const string shown = option + " " + to_string(value);
		INFO(shown);
		CHECK(g.size() == n);
		const vector<string> now = production_texts(g, false);
		if (auto it = seen.find({ neg, conj }); it != seen.end())
			CHECK(now == it->second);
		else seen[{ neg, conj }] = now;
		CHECK(production_texts(g, true) == source);
		if (!neg && !conj) CHECK(now == source);
	}
	CHECK(seen.size() == 4);
}

// An exact probe starts where the old body starts no P, and a parse with a
// grow hook runs no error replay, so that parse reads the old body.
TEST_CASE("a grow hook sees the calls of the old body") {
	// the old body of a form with no group is longer than the probe body
	for (const string form : { "(any_run def)", "([any_run ' '] def)",
		"any_run def", "[any_run ' '] def" })
	{
		CAPTURE(form);
		const string src = "@use char classes any, alpha.\n"
			"start => s | s ';' alpha.\n"
			"s => word & " + form + ".\n"
			"def => 't' ' ' chars '='.\n"
			"chars => alpha | chars alpha.\n"
			"word => alpha | word alpha | word ' ' | word '='.\n" + any_run;
		const vector<string> ins{ "at b=", "x t b=", "t b=", "at b=;q",
			"xt b=", "at b", "a tt b=" };
		map<bool, vector<string>> out;
		for (const bool on : { false, true }) {
			options_repository repo;
			options_scope scope(repo);
			nonterminals<char> nts;
			auto g = load(nts, src);
			REQUIRE(g.bind_options().has_value());
			REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
			CHECK(g.suffix_tests().size() == (on ? 1u : 0u));
			vector<string> calls;
			parser<char>::options po;
			po.dynamic_grow_nts = { { g.nt("def").n(), g.nt("chars").n() } };
			po.on_dynamic_grow = [&](parser<char>::input&, size_t,
				size_t from, size_t to)
			{
				calls.push_back(to_string(from) + "-" + to_string(to));
			};
			parser<char> p(g, po);
			REQUIRE(p.bind_options().has_value());
			for (const string& in : ins) {
				calls.clear();
				auto res = p.parse(in.data(), in.size());
				string line = "found " + to_string(res.found) + " calls";
				for (const string& c : calls) line += " " + c;
				if (res.found) line += " " + parser<char>::tree::get(
					res.get_bintree()).print_to_str();
				else line += " error "
					+ to_string(res.parse_error.loc) + " "
					+ res.parse_error.to_str(
					parser<char>::error::info_lvl::INFO_ROOT_CAUSE);
				out[on].push_back(line);
			}
			CHECK(g.suffix_tests().size() == (on ? 1u : 0u));
		}
		for (size_t k = 0; k != ins.size(); ++k) {
			const string shown = "input \"" + ins[k] + "\"";
			INFO(shown);
			CHECK(out[false][k] == out[true][k]);
		}
	}
}

namespace {

using host_step = function<void(grammar<char>&, options_repository&)>;

host_step enable(const string& guard) {
	return [guard](grammar<char>& g, options_repository&) {
		g.productions_enable(guard);
	};
}

host_step disable(const string& guard) {
	return [guard](grammar<char>& g, options_repository&) {
		g.productions_disable(guard);
	};
}

host_step add_value(const string& rule, const string& value) {
	return [rule, value](grammar<char>& g, options_repository&) {
		REQUIRE(g.add_dynamic(rule, { value }).has_value());
	};
}

host_step set_values(const option_list& values) {
	return [values](grammar<char>&, options_repository& repo) {
		REQUIRE(repo.set("dynamic", option_value(values)).has_value());
	};
}

// each guard on and off after the load, in both orders
vector<host_step> guard_steps() {
	return { enable("g"), enable("h"), disable("g"), disable("h"),
		enable("h"), enable("g"), disable("h"), disable("g") };
}

size_t suffix_count(const grammar<char>& g) {
	size_t n = 0;
	for (size_t p = 0; p != g.size(); ++p)
		for (size_t c = 0; c != g.n_conjs(p); ++c)
			n += g.suffix_of(p, c) != nullptr;
	return n;
}

// The trees of each input with the option on and off in the three modes,
// after each step of the host. The steps can drop tests.
void same_after_steps(const string& src, size_t tests,
	const vector<string>& in, const vector<host_step>& steps,
	size_t tests_after = SIZE_MAX)
{
	if (tests_after == SIZE_MAX) tests_after = tests;
	for (const auto& m : modes) {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto g = load(nts, src);
		REQUIRE(g.bind_options().has_value());
		REQUIRE(repo.set(conjunct_option, option_value(true)).has_value());
		CHECK(suffix_count(g) == tests);
		parser<char> p(g);
		REQUIRE(p.bind_options().has_value());
		for (const auto& [name, value] : m)
			REQUIRE(repo.set(name, option_value(value)).has_value());
		for (size_t s = 0; s <= steps.size(); ++s) {
			CAPTURE(s);
			if (s) steps[s - 1](g, repo);
			for (const string& str : in) {
				const string shown = "input \"" + str + "\"";
				INFO(shown);
				string trees[2];
				for (const bool on : { false, true }) {
					REQUIRE(repo.set(conjunct_option, option_value(on)).has_value());
					auto res = p.parse(str.data(), str.size(), no_error(p));
					trees[on] = !res.found ? string("-") : parser<char>::tree
						::get(res.get_bintree()).print_to_str();
				}
				CHECK(trees[false] == trees[true]);
			}
		}
		CHECK(suffix_count(g) == tests_after);
	}
}

// A host value on a rule that the test copies drops the test, and the
// grammar gets the source bodies.
void host_value_drops(const string& src, const string& rule,
	const vector<string>& in)
{
	for (const bool through_option : { false, true }) {
		CAPTURE(through_option);
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto g = load(nts, src);
		REQUIRE(g.bind_options().has_value());
		REQUIRE(repo.set(conjunct_option, option_value(false)).has_value());
		grammar_inspector<char, char> gi(g);
		const auto source = gi.G();
		REQUIRE(repo.set(conjunct_option, option_value(true)).has_value());
		REQUIRE(suffix_count(g) == 1);
		if (through_option) set_values({ rule + "=x" })(g, repo);
		else add_value(rule, "x")(g, repo);
		CHECK(suffix_count(g) == 0);
		REQUIRE(gi.G().size() >= source.size());
		for (size_t k = 0; k != source.size(); ++k)
			CHECK(gi.G()[k].second == source[k].second);
	}
	same_after_steps(src, 1, in, { add_value(rule, "x") }, 0);
}

} // namespace

// A probe and each item of P read the productions that the guards enable
// and the host values, as the old body does.
TEST_CASE("guards and host values keep the language of a free head") {
	const string use = "@use char classes any, alpha.\n";
	const string q = "q => 'b' | 'a' 'b'.\n";
	const string word = "word => alpha | word alpha.\n";
	SUBCASE("a guard on the parent production") {
		same_after_steps(use + "start => s.\n"
			"s[g] => word & (any_run q).\ns => word & 'z'.\n"
			+ q + word + any_run, 1,
			sentences({ "x", "a", "b", "z" }, 3), guard_steps());
	}
	SUBCASE("guarded productions in P") {
		same_after_steps(use + "start => s.\n"
			"s => word & (any_run t).\nt => q.\nt[g] => 'c'.\n"
			+ q + "q[h] => 'd'.\n" + word + any_run, 1,
			sentences({ "x", "a", "b", "c", "d" }, 3), guard_steps());
	}
	SUBCASE("a guard that makes P empty") {
		same_after_steps(use + "start => s.\n"
			"s => word & (any_run t).\nt => q.\nt[g] => null.\n"
			+ q + word + any_run, 0,
			sentences({ "x", "a", "b" }, 3), guard_steps());
	}
	SUBCASE("a guard that makes P empty before a lookahead") {
		same_after_steps(use + "start => s | s '-' any_run.\n"
			"s => word & (any_run t).\nt => q.\nt[g] => >'-'.\n"
			+ q + word + any_run, 1,
			sentences({ "x", "a", "b", "-" }, 3), guard_steps());
	}
	SUBCASE("a guarded production in R") {
		same_after_steps(use + "start => s.\n"
			"s => word & (r q).\nr => null | r any.\nr[g] => r 'x' 'y'.\n"
			+ q + word, 1,
			sentences({ "a", "b", "x", "y" }, 3), guard_steps());
	}
	SUBCASE("a guarded group rule") {
		same_after_steps(use + "start => s.\n"
			"s => word & h.\nh[g] => any_run 'b'.\n" + word + any_run, 0,
			sentences({ "a", "b" }, 3), { enable("g"), disable("g") });
	}
	SUBCASE("a guarded optional head") {
		same_after_steps(use + "start => s.\n"
			"s => word & (o q).\no => null.\no[g] => any_run ' '.\n"
			+ q + "word => alpha | word alpha | word ' '.\n" + any_run, 0,
			sentences({ "x", "a", "b", " " }, 3), guard_steps());
	}
	SUBCASE("a dynamic rule in P through a rule") {
		same_after_steps(use + "@dynamic d defaults b.\nstart => s.\n"
			"s => word & (any_run t).\nt => d | 'a' d.\n" + word + any_run,
			1, sentences({ "x", "a", "b", "c" }, 3),
			{ add_value("d", "c"), set_values({ "d=a" }),
				set_values({ "d=b", "d=c" }), add_value("d", "xc") });
	}
	SUBCASE("a dynamic rule directly in P") {
		same_after_steps(use + "@dynamic d defaults b.\nstart => s.\n"
			"s => word & (any_run 'a' d).\n" + word + any_run, 0,
			sentences({ "x", "a", "b", "c" }, 3),
			{ add_value("d", "c"), set_values({ "d=a" }) });
	}
	SUBCASE("a dynamic rule in R") {
		same_after_steps(use + "@dynamic d defaults x.\nstart => s.\n"
			"s => word & (r q).\nr => null | r any | d.\n" + q + word, 0,
			sentences({ "x", "a", "b", "c" }, 3),
			{ add_value("d", "c"), set_values({ "d=ab" }) });
	}
	SUBCASE("a dynamic boundary") {
		same_after_steps(use + "@dynamic d defaults c.\nstart => s.\n"
			"s => word & (o q).\no => null | any_run d.\n" + q + word
			+ any_run, 0, sentences({ "x", "a", "b", "c" }, 3),
			{ add_value("d", "x"), set_values({ "d=a" }) });
	}
	SUBCASE("a host value on a direct rule of P") {
		host_value_drops(use + "start => s.\n"
			"s => word & (any_run q).\n" + q + word + any_run, "q",
			sentences({ "x", "a", "b" }, 3));
	}
	SUBCASE("a host value on the boundary rule") {
		host_value_drops(use + "start => s.\n"
			"s => word & (o q).\no => null | any_run sep.\nsep => ' '.\n"
			+ q + "word => alpha | word alpha | word ' '.\n" + any_run,
			"sep", sentences({ "x", "a", "b", " " }, 3));
	}
}

// The barrier of a suffix test needs a P and an R that never read the
// invalid value, also through a production that a variant enables later.
TEST_CASE("a guard that reads the invalid value after the load keeps the "
	"old body")
{
	// a class in P, a class in R, a terminal in P
	for (const int kind : { 0, 1, 2 }) {
		CAPTURE(kind);
		map<bool, vector<string>> out;
		for (const bool on : { false, true }) {
			nonterminals<char, char32_t> nts;
			auto cc = predefined_char_classes<char, char32_t>({ "any" }, nts);
			const auto wild = nts("wild"), zc = nts("zc");
			cc(wild.n(), [](char32_t) { return true; });
			cc(zc.n(), [](char32_t c) { return c == 0xFFFFFFFF; });
			cc.above(wild.n(), { { 0x110000, 0xFFFFFFFE } });
			cc.above(zc.n(), {});
			prods<char, char32_t> ps, start(nts("start")), s(nts("s")),
				q(nts("q")), wrun(nts("wild_run")), arun(nts("any_run")),
				any(nts("any")), w(wild), z(zc),
				nll(lit<char, char32_t>{}), a(U'a'), b(U'b');
			ps(wrun, nll | (wrun + w));
			ps(arun, nll | (arun + any));
			ps(start, s);
			ps(s, wrun & (arun + q));
			ps(q, b | (a + b));
			if (kind == 0) ps(q, z + b);
			else if (kind == 1) ps(arun, arun + z);
			else ps(q, prods<char, char32_t>(char32_t(0xFFFFFFFF)) + b);
			ps.back().guard = "g";
			grammar<char, char32_t>::options go;
			go.conjunct_prefix = on;
			grammar<char, char32_t> g(nts, ps, start, cc, go);
			size_t tests = 0;
			for (size_t p = 0; p != g.size(); ++p)
				for (size_t c = 0; c != g.n_conjs(p); ++c)
					tests += g.suffix_of(p, c) != nullptr;
			CHECK(tests == 0);
			parser<char, char32_t>::options po;
			po.codec.decode = raw_decode;
			for (const bool enabled : { false, true }) {
				if (enabled) g.productions_enable("g");
				for (const bool lr0 : { true, false }) {
					po.parse_opts.lr0_states = lr0;
					parser<char, char32_t> p(g, po);
					for (const string str : { "aZb", "Zb", "b", "ab", "aZab",
						"ZZb", "aab", "Za" })
					{
						auto res = p.parse(str.data(), str.size(), no_error(p));
						out[on].push_back(str + " enabled "
							+ to_string(enabled) + " lr0 " + to_string(lr0)
							+ " found " + to_string(res.found));
					}
				}
			}
		}
		for (size_t k = 0; k != out[false].size(); ++k)
			CHECK(out[false][k] == out[true][k]);
	}
}

// The free tail and the negation prefix need an R that never reads the
// invalid value, also through a production that a variant enables later.
TEST_CASE("a guard that reads the invalid value after the load keeps the "
	"old tail")
{
	const vector<string> in = inputs("abZ", 5, 200, 10);
	// a class in R, a class in q, both of them, a derived class in R, a
	// rule that R reaches, a rule outside R
	for (const int kind : { 0, 1, 2, 3, 4, 5 })
	for (const bool negated : { false, true }) {
		CAPTURE(kind);
		CAPTURE(negated);
		map<bool, vector<string>> out;
		map<bool, size_t> tests;
		for (const bool on : { false, true }) {
			nonterminals<char, char32_t> nts;
			auto cc = predefined_char_classes<char, char32_t>({ "any" }, nts);
			const auto wild = nts("wild"), zc = nts("zc");
			cc(wild.n(), [](char32_t) { return true; });
			cc(zc.n(), [](char32_t c) { return c == 0xFFFFFFFF; });
			cc.above(wild.n(), { { 0x110000, 0xFFFFFFFE } });
			cc.above(zc.n(), {});
			prods<char, char32_t> ps, start(nts("start")), s(nts("s")),
				q(nts("q")), wrun(nts("wild_run")), arun(nts("any_run")),
				any(nts("any")), w(wild), z(zc), c1(nts("c1")),
				t(nts("t")), u(nts("u")),
				nll(lit<char, char32_t>{}), a(U'a');
			ps(wrun, nll | (wrun + w));
			switch (kind) {
				case 3:
					ps(arun, nll | (arun + c1));
					ps(c1, any);
					ps(c1, z);
					ps.back().guard = "g";
					break;
				case 4:
					ps(arun, nll | t);
					ps(t, any | (t + any));
					ps(t, z);
					ps.back().guard = "g";
					break;
				case 5:
					ps(arun, nll | (arun + any));
					ps(arun, arun + u);
					ps.back().guard = "g";
					ps(u, z);
					break;
				default: ps(arun, nll | (arun + any));
			}
			ps(start, s);
			if (negated) ps(s, wrun & ~(q + arun));
			else ps(s, wrun & (q + arun));
			ps(q, a);
			if (kind == 0 || kind == 2) {
				ps(arun, arun + z);
				ps.back().guard = "g";
			}
			if (kind == 1 || kind == 2) {
				ps(q, a + z);
				ps.back().guard = "g";
			}
			grammar<char, char32_t>::options go;
			(negated ? go.negation_prefix : go.conjunct_prefix) = on;
			grammar<char, char32_t> g(nts, ps, start, cc, go);
			tests[on] = marks(g);
			parser<char, char32_t>::options po;
			po.codec.decode = raw_decode;
			for (const bool enabled : { false, true }) {
				if (enabled) g.productions_enable("g");
				for (const bool lr0 : { true, false }) {
					po.parse_opts.lr0_states = lr0;
					parser<char, char32_t> p(g, po);
					for (const string& str : in) {
						auto res = p.parse(str.data(), str.size(), no_error(p));
						out[on].push_back("\"" + str + "\" enabled "
							+ to_string(enabled) + " lr0 " + to_string(lr0)
							+ " found " + to_string(res.found));
					}
				}
			}
		}
		// a q that reads the invalid value leaves R free
		CHECK(tests[true] == (kind == 1 ? 1u : 0u));
		CHECK(tests[false] == 0);
		for (size_t k = 0; k != out[false].size(); ++k)
			CHECK(out[false][k] == out[true][k]);
	}
}

// eof and a lookahead read no terminal, also under a guard that is off
TEST_CASE("an eof or a lookahead in P reads no invalid value") {
	const string src = "@use char classes any, eof.\nstart => s.\n"
		"s => any_run & (any_run q).\nq => 'b' | 'a' 'b'.\n"
		"q[g] => 'b' eof.\nq[h] => !>'x' 'c'.\n" + any_run;
	CHECK(suffix_marks<char32_t>(src, true) == 1);
	same_language<char32_t>(src, inputs("abcx", 4, 0), utf8_to_u32_conv,
		conjunct_option);
}

namespace {

// The end value of the input is the invalid value, so 'Z' gives it.
std::vector<char32_t> wide_decode(parser<char32_t, char32_t>::input& in) {
	if (in.eof()) return {};
	const char32_t ch = in.cur();
	in.next();
	return { ch == U'Z' ? char32_t(0xFFFFFFFF) : ch };
}

} // namespace

// A wide grammar copies a host value as it is, so a value can hold the
// invalid value, and a dynamic rule in P counts as a read of it.
TEST_CASE("a host value of a wide grammar can hold the invalid value") {
	const u32string bad(1, char32_t(0xFFFFFFFF));
	map<bool, vector<string>> out;
	for (const bool on : { false, true }) {
		nonterminals<char32_t, char32_t> nts;
		auto cc = predefined_char_classes<char32_t, char32_t>({ "any" }, nts);
		const auto wild = nts(U"wild");
		cc(wild.n(), [](char32_t) { return true; });
		cc.above(wild.n(), { { 0x110000, 0xFFFFFFFE } });
		prods<char32_t, char32_t> ps, start(nts(U"start")), s(nts(U"s")),
			t(nts(U"t")), d(nts(U"d")), wrun(nts(U"wild_run")),
			arun(nts(U"any_run")), any(nts(U"any")), w(wild),
			nll(lit<char32_t, char32_t>{});
		ps(wrun, nll | (wrun + w));
		ps(arun, nll | (arun + any));
		ps(start, s);
		ps(s, wrun & (arun + t));
		ps(t, d);
		grammar<char32_t, char32_t>::options go;
		go.conjunct_prefix = on;
		go.dynamic = { { U"d", { U"b" } } };
		grammar<char32_t, char32_t> g(nts, ps, start, cc, go);
		size_t tests = 0;
		for (size_t p = 0; p != g.size(); ++p)
			for (size_t c = 0; c != g.n_conjs(p); ++c)
				tests += g.suffix_of(p, c) != nullptr;
		CHECK(tests == 0);
		REQUIRE(g.add_dynamic(U"d", { bad + U"b" }).has_value());
		parser<char32_t, char32_t>::options po;
		po.codec.decode = wide_decode;
		for (const bool lr0 : { true, false }) {
			po.parse_opts.lr0_states = lr0;
			parser<char32_t, char32_t> p(g, po);
			for (const string name : { "ab", "aZb", "Zb", "b", "aaZb",
				"aZbb", "ZZb" })
			{
				const u32string str(name.begin(), name.end());
				auto res = p.parse(str.data(), str.size(), no_error(p));
				out[on].push_back(name + " lr0 " + to_string(lr0)
					+ " found " + to_string(res.found));
			}
		}
	}
	// "aZb" holds with the old body: R reads "a" and P reads Z and "b"
	CHECK(out[false][1] == "aZb lr0 1 found 1");
	for (size_t k = 0; k != out[false].size(); ++k)
		CHECK(out[false][k] == out[true][k]);
}

// d is no dynamic rule at the load, and the conjunct does not name it. A
// later host value with the invalid value must still drop the test.
TEST_CASE("a wide host value on a deeper rule of P drops the suffix test") {
	const u32string bad(1, char32_t(0xFFFFFFFF));
	map<bool, vector<string>> out;
	map<bool, vector<size_t>> counts, negations;
	for (const bool on : { false, true }) {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char32_t, char32_t> nts;
		auto cc = predefined_char_classes<char32_t, char32_t>({ "any" }, nts);
		const auto wild = nts(U"wild");
		cc(wild.n(), [](char32_t) { return true; });
		cc.above(wild.n(), { { 0x110000, 0xFFFFFFFE } });
		prods<char32_t, char32_t> ps, start(nts(U"start")), s(nts(U"s")),
			t(nts(U"t")), u(nts(U"u")), d(nts(U"d")), v(nts(U"v")),
			n(nts(U"n")), wrun(nts(U"wild_run")), arun(nts(U"any_run")),
			any(nts(U"any")), w(wild), nll(lit<char32_t, char32_t>{}),
			b(U'b'), q(U'q'), r(U'r');
		ps(wrun, nll | (wrun + w));
		ps(arun, nll | (arun + any));
		ps(start, s | v | n);
		ps(s, wrun & (arun + t));
		ps(t, u);
		ps(u, d);
		ps(d, b);
		// a suffix test and a negation prefix that do not reach d
		ps(v, wrun & (arun + q));
		ps(n, (r + wrun) & ~(r + q + arun));
		grammar<char32_t, char32_t>::options go;
		go.conjunct_prefix = on;
		grammar<char32_t, char32_t> g(nts, ps, start, cc, go);
		REQUIRE(g.bind_options().has_value());
		auto tests = [&g] {
			size_t k = 0;
			for (size_t p = 0; p != g.size(); ++p)
				for (size_t c = 0; c != g.n_conjs(p); ++c)
					k += g.suffix_of(p, c) != nullptr;
			return k;
		};
		auto negation_marks = [&g] {
			size_t k = 0;
			for (size_t p = 0; p != g.size(); ++p)
				for (size_t c = 0; c != g.n_conjs(p); ++c)
					k += g.negation_prefix(p, c) && g[p][c].neg;
			return k;
		};
		parser<char32_t, char32_t>::options po;
		po.codec.decode = wide_decode;
		auto parse_each = [&](const string& step) {
			counts[on].push_back(tests());
			negations[on].push_back(negation_marks());
			for (const bool lr0 : { true, false }) {
				po.parse_opts.lr0_states = lr0;
				parser<char32_t, char32_t> p(g, po);
				for (const string name : { "ab", "ax", "aZc", "Zc", "b", "c",
					"aaZc", "ac", "aq", "Zq", "aZq", "r", "rZ", "rq", "rqa",
					"raq", "rZq" })
				{
					const u32string str(name.begin(), name.end());
					auto res = p.parse(str.data(), str.size(), no_error(p));
					out[on].push_back(step + " " + name + " lr0 "
						+ to_string(lr0) + " found " + to_string(res.found));
				}
			}
		};
		parse_each("load");
		// UTF-8 text gives no invalid value, so the test stays
		REQUIRE(repo.set("dynamic", option_value(option_list{ "d=x" })).has_value());
		parse_each("option");
		REQUIRE(g.add_dynamic(U"d", { bad + U"c" }).has_value());
		parse_each("host value");
	}
	CHECK(counts[true] == vector<size_t>{ 2, 2, 1 });
	CHECK(counts[false] == vector<size_t>{ 0, 0, 0 });
	CHECK(negations[true] == vector<size_t>{ 1, 1, 1 });
	CHECK(negations[false] == vector<size_t>{ 1, 1, 1 });
	for (size_t k = 0; k != out[false].size(); ++k)
		CHECK(out[false][k] == out[true][k]);
}

// A grow hook adds a value to d during a parse, and the commit keeps it for
// each later parse, also for a parser with no hook.
TEST_CASE("a committed wide value on a deeper rule of P drops the suffix "
	"test")
{
	map<bool, vector<string>> out;
	map<bool, vector<size_t>> counts;
	for (const bool on : { false, true }) {
		nonterminals<char32_t, char32_t> nts;
		auto cc = predefined_char_classes<char32_t, char32_t>({ "any" }, nts);
		const auto wild = nts(U"wild");
		cc(wild.n(), [](char32_t) { return true; });
		cc.above(wild.n(), { { 0x110000, 0xFFFFFFFE } });
		prods<char32_t, char32_t> ps, start(nts(U"start")), s(nts(U"s")),
			t(nts(U"t")), u(nts(U"u")), d(nts(U"d")), grow(nts(U"grow")),
			chars(nts(U"chars")), wrun(nts(U"wild_run")),
			arun(nts(U"any_run")), any(nts(U"any")), w(wild),
			nll(lit<char32_t, char32_t>{}), b(U'b'), k(U'k'), eq(U'=');
		ps(wrun, nll | (wrun + w));
		ps(arun, nll | (arun + any));
		ps(start, s | grow);
		ps(s, wrun & (arun + t));
		ps(t, u);
		ps(u, d);
		ps(d, b);
		ps(grow, k + chars + eq);
		ps(chars, w | (chars + w));
		grammar<char32_t, char32_t>::options go;
		go.conjunct_prefix = on;
		grammar<char32_t, char32_t> g(nts, ps, start, cc, go);
		auto tests = [&g] {
			size_t n = 0;
			for (size_t p = 0; p != g.size(); ++p)
				for (size_t c = 0; c != g.n_conjs(p); ++c)
					n += g.suffix_of(p, c) != nullptr;
			return n;
		};
		counts[on].push_back(tests());
		const lit<char32_t, char32_t> dl = g.nt(U"d");
		parser<char32_t, char32_t>::options hooked;
		hooked.codec.decode = wide_decode;
		hooked.dynamic_grow_nts = { { g.nt(U"grow").n(),
			g.nt(U"chars").n() } };
		hooked.on_dynamic_grow = [&](parser<char32_t, char32_t>::input& in,
			size_t, size_t from, size_t to)
		{
			g.add_dynamic_production_from(dl, in.get_terminals(from, to));
		};
		parser<char32_t, char32_t>::options po;
		po.codec.decode = wide_decode;
		// commits the value between 'k' and '=' and parses with no hook
		auto commit = [&](const string& value) {
			{
				parser<char32_t, char32_t> p(g, hooked);
				const u32string str = U"k" + u32string(value.begin(),
					value.end()) + U"=";
				REQUIRE(p.parse(str.data(), str.size(), no_error(p)).found);
			}
			counts[on].push_back(tests());
			for (const bool lr0 : { true, false }) {
				po.parse_opts.lr0_states = lr0;
				parser<char32_t, char32_t> p(g, po);
				// the parser with no hook reads the committed value
				parser<char32_t, char32_t>::parse_options at_d;
				at_d.start = dl.n();
				at_d.find_error = false;
				const u32string v(value.begin(), value.end());
				CHECK(p.parse(v.data(), v.size(), at_d).found);
				for (const string name : { "ab", "aZc", "Zc", "aaZc", "ac",
					"b", "c", "kZc=", "Zb", "xc", "axc", "Zxc" })
				{
					const u32string str(name.begin(), name.end());
					auto res = p.parse(str.data(), str.size(), no_error(p));
					out[on].push_back(value + " " + name + " lr0 "
						+ to_string(lr0) + " found " + to_string(res.found));
				}
			}
		};
		// a value with no invalid value keeps the test
		commit("xc");
		commit("Zc");
	}
	CHECK(counts[true] == vector<size_t>{ 1, 1, 0 });
	CHECK(counts[false] == vector<size_t>{ 0, 0, 0 });
	// the option-off grammar does not read a committed grow value in a conjunct
	const set<string> reads_value{ "xc xc", "xc axc", "Zc aZc", "Zc Zc",
		"Zc aaZc" };
	REQUIRE(out[false].size() == out[true].size());
	for (size_t k = 0; k != out[true].size(); ++k) {
		const string& o = out[true][k];
		const string name = o.substr(0, o.find(' ', o.find(' ') + 1));
		if (reads_value.contains(name))
			CHECK(out[true][k].ends_with(" found 1"));
		else CHECK(out[false][k] == out[true][k]);
	}
}

// A lookaround in P reads no terminal, but its argument can test the
// invalid value, so the walk counts it as a read.
TEST_CASE("a lookaround of the invalid value in P keeps the old body") {
	for (const lookahead k : { lookahead::ahead, lookahead::behind }) {
		CAPTURE(k == lookahead::ahead);
		map<bool, vector<string>> out;
		for (const bool on : { false, true }) {
			nonterminals<char, char32_t> nts;
			auto cc = predefined_char_classes<char, char32_t>({ "any" }, nts);
			const auto wild = nts("wild"), zc = nts("zc");
			cc(wild.n(), [](char32_t) { return true; });
			cc(zc.n(), [](char32_t c) { return c == 0xFFFFFFFF; });
			cc.above(wild.n(), { { 0x110000, 0xFFFFFFFE } });
			cc.above(zc.n(), {});
			prods<char, char32_t> ps, start(nts("start")), s(nts("s")),
				q(nts("q")), la(nts("la")), wrun(nts("wild_run")),
				arun(nts("any_run")), any(nts("any")), w(wild), z(zc),
				nll(lit<char, char32_t>{}), a(U'a'), b(U'b');
			ps(wrun, nll | (wrun + w));
			ps(arun, nll | (arun + any));
			ps(start, s | (s + w));
			ps(s, wrun & (arun + q));
			if (k == lookahead::ahead) {
				ps(la, ahead<char, char32_t>(z));
				ps(q, (a + b + la) | b);
			} else {
				ps(la, behind<char, char32_t>(z));
				ps(q, (la + b) | (a + b));
			}
			grammar<char, char32_t>::options go;
			go.conjunct_prefix = on;
			grammar<char, char32_t> g(nts, ps, start, cc, go);
			size_t tests = 0;
			for (size_t p = 0; p != g.size(); ++p)
				for (size_t c = 0; c != g.n_conjs(p); ++c)
					tests += g.suffix_of(p, c) != nullptr;
			CHECK(tests == 0);
			parser<char, char32_t>::options po;
			po.codec.decode = raw_decode;
			for (const bool lr0 : { true, false }) {
				po.parse_opts.lr0_states = lr0;
				parser<char, char32_t> p(g, po);
				for (const string str : { "ab", "abZ", "xabZ", "Zb", "aZb",
					"b", "bZ", "xb" })
				{
					auto res = p.parse(str.data(), str.size(), no_error(p));
					out[on].push_back(str + " lr0 " + to_string(lr0)
						+ " found " + to_string(res.found));
				}
			}
		}
		for (size_t i = 0; i != out[false].size(); ++i)
			CHECK(out[false][i] == out[true][i]);
	}
}
