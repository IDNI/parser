// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// `>X` holds when the next character is matched by X, `!>X` when it is not
// or the input ends. `<X` and `<!X` check the previous character in the
// same way, and the input start acts as the end. All match with zero width.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "grammar_inspector.h"
#include "testing.h"

#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace std;
using namespace idni;

namespace {

template <typename T = char>
struct loaded {
	unique_ptr<nonterminals<char, T>> nts =
		make_unique<nonterminals<char, T>>();
	optional<grammar<char, T>> g;
	string report;
};

template <typename T = char>
loaded<T> load(const string& src) {
	loaded<T> L;
	auto gr = tgf<char, T>::from_string(*L.nts, src);
	ostringstream printed;
	gr.report().print(printed);
	L.report = printed.str();
	if (gr.has_value()) L.g.emplace(std::move(gr).value());
	return L;
}

template <typename T = char>
string tree_print(tref t) {
	if (!t) return "";
	return parser<char, T>::tree::get(t).print_to_str();
}

struct outcome {
	bool found = false;
	string raw, shaped;
};

template <typename T = char>
outcome parse_once(grammar<char, T>& g, const string& in, bool bin,
	parse_tree_path tp, bool gc)
{
	typename parser<char, T>::options o = default_parser_options<char, T>();
	o.binarize = bin;
	o.parse_opts.tree_path = tp;
	o.parse_opts.enable_gc = gc;
	o.parse_opts.gc_lag = 1;
	testing::first_sets_parser<char, T> p(g, o);
	auto r = p.parse(in.data(), in.size(), o.parse_opts);
	outcome out;
	out.found = r.found;
	if (r.found) {
		out.raw = tree_print<T>(r.get_tree2());
		out.shaped = tree_print<T>(r.get_shaped_tree2());
	}
	return out;
}

// doctest applies its message builder with `*`, which binds before `<<` and
// `+`, so each message is one string
string mode_name(const string& in, bool bin, bool gc, parse_tree_path tp) {
	ostringstream os;
	os << in << ", binarize " << (bin ? "on" : "off")
		<< ", gc " << (gc ? "on" : "off") << ", "
		<< (tp == parse_tree_path::bintree_path ? "bintree" : "forest")
		<< " path";
	return os.str();
}

// Every tree path, binarization and gc mode gives the same verdict and the
// same shaped tree. Returns the outcome of the first mode.
template <typename T = char>
outcome parse_all(grammar<char, T>& g, const string& in) {
	optional<outcome> first;
	for (auto tp : { parse_tree_path::bintree_path,
		parse_tree_path::forest_path })
	for (bool bin : { false, true })
	for (bool gc : { false, true }) {
		outcome o = parse_once<T>(g, in, bin, tp, gc);
		if (!first) { first = o; continue; }
		const string name = mode_name(in, bin, gc, tp);
		const string diff = name + "\n" + o.shaped
			+ "\nexpected:\n" + first->shaped;
		CHECK_MESSAGE(o.found == first->found, name);
		CHECK_MESSAGE(o.shaped == first->shaped, diff);
	}
	return *first;
}

template <typename T = char>
bool parses(grammar<char, T>& g, const string& in) {
	return parse_all<T>(g, in).found;
}

bool has(const string& s, string_view part) {
	return s.find(part) != string::npos;
}

const string cpp_grammar =
	"@use char class alnum, alpha, space, eof.\n"
	"start     => decl | scoped | ptr.\n"
	"word_char => alnum | '_'.\n"
	"_         => space*.\n"
	"decl      => \"const\" !>word_char _ \"int\" !>word_char.\n"
	"scoped    => \"const\" _ \"::\" _ ident.\n"
	"ptr       => \"int\" !>word_char _ '*' _ ident.\n"
	"ident     => (alpha | '_') word_char*.\n";

void check_cpp_table(grammar<char>& g) {
	CHECK_FALSE(parses(g, "constint"));
	CHECK(parses(g, "const int"));
	CHECK(parses(g, "const  int"));
	CHECK(parses(g, "const::x"));
	CHECK(parses(g, "const :: x"));
	CHECK(parses(g, "int*p"));
	CHECK(parses(g, "int *p"));
	CHECK_FALSE(parses(g, "intx*p"));
	CHECK_FALSE(parses(g, "const intx"));
	CHECK_FALSE(parses(g, "const int_"));
}

} // namespace

TEST_SUITE("lookahead") {

TEST_CASE("the C++ word boundary cases") {
	auto L = load(cpp_grammar);
	REQUIRE(L.g.has_value());
	check_cpp_table(*L.g);
}

TEST_CASE("the C++ cases with the derived classes off") {
	auto L = load(cpp_grammar);
	REQUIRE(L.g.has_value());
	L.g->derive_char_classes(false);
	check_cpp_table(*L.g);
	L.g->derive_char_classes(true);
	check_cpp_table(*L.g);
}

TEST_CASE("a not_ahead lookahead holds at the end of the input") {
	auto L = load(
		"@use char class alnum.\n"
		"start => \"const\" !>(alnum | '_').\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "const"));
	CHECK_FALSE(parses(*L.g, "consta"));
}

TEST_CASE("an ahead lookahead fails at the end of the input") {
	auto L = load(
		"@use char class alpha.\n"
		"start => k1 | k2.\n"
		"k1 => \"const\" >alpha alpha.\n"
		"k2 => \"var\" >alpha.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "consta"));
	CHECK_FALSE(parses(*L.g, "const1"));
	CHECK_FALSE(parses(*L.g, "var"));
}

TEST_CASE("a lookahead as the first symbol of a rule") {
	auto L = load(
		"@use char class alnum, digit.\n"
		"start => !>digit alnum+.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "a1"));
	CHECK_FALSE(parses(*L.g, "1a"));
}

TEST_CASE("a rule that is only a lookahead") {
	auto L = load(
		"start => \"a\" e \"b\".\n"
		"e => !>'c'.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "ab"));
	CHECK_FALSE(parses(*L.g, "acb"));
}

TEST_CASE("two lookaheads in a row") {
	auto L = load(
		"@use char class any.\n"
		"start => \"a\" !>'b' !>'c' any.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "ad"));
	CHECK_FALSE(parses(*L.g, "ab"));
	CHECK_FALSE(parses(*L.g, "ac"));
}

TEST_CASE("a lookahead inside a group") {
	auto L = load(
		"@use char class any.\n"
		"start => \"a\" (!>'b') any.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "ad"));
	CHECK_FALSE(parses(*L.g, "ab"));
}

TEST_CASE("a lookahead conjunct matches only an empty span") {
	auto L = load(
		"start => x & !>'b'.\n"
		"x => null | \"a\".\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, ""));
	CHECK_FALSE(parses(*L.g, "a"));
}

TEST_CASE("a lookahead after a conjunction ends a conjunct") {
	auto L = load(
		"@use char class any.\n"
		"start => y & z | y any.\n"
		"y => a !>'b'.\n"
		"a => \"x\" & ~\"y\".\n"
		"z => \"x\".\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "x"));
	CHECK(parses(*L.g, "xc"));
	CHECK_FALSE(parses(*L.g, "xb"));
}

TEST_CASE("a negation of a lookahead is a load error") {
	auto L = load(
		"@use char class any.\n"
		"start => \"a\" ~(!>'b') any.\n");
	CHECK_FALSE(L.g.has_value());
	CHECK(has(L.report, parser_strings::messages::lookahead_negated));
}

TEST_CASE("a lookahead under an optional or a repetition warns") {
	for (const string body : { "[!>'a']", "(!>'a')*", "(!>'a')+",
		"(!>'a')?", "{!>'a'}" })
	{
		auto L = load("start => \"x\" " + body + " 'b'.\n");
		REQUIRE_MESSAGE(L.g.has_value(), body);
		CHECK_MESSAGE(has(L.report,
			parser_strings::messages::lookahead_no_effect), body);
	}
	auto L = load("start => \"x\" !>'a' 'b'.\n");
	REQUIRE(L.g.has_value());
	CHECK_FALSE(has(L.report,
		parser_strings::messages::lookahead_no_effect));
}

TEST_CASE("a recursion over a lookahead is a nullable recursion") {
	auto L = load(
		"start => x 'b'.\n"
		"x => x !>'a' | 'b'.\n");
	REQUIRE(L.g.has_value());
	bool found = false;
	for (const auto& [head, p] : L.g->nullable_recursive_productions())
		if (head.to_std_string() == "x") found = true;
	CHECK(found);
}

TEST_CASE("an argument that is no character and no regular rule is an error") {
	for (const string arg : { "null", "eof", "dyn", "opt", "nest", "inner" }) {
		auto L = load(
			"@use char class any, eof.\n"
			"@dynamic dyn.\n"
			"opt => 'a' | null.\n"
			"nest => '(' nest ')' | 'x'.\n"
			"inner => 'a' !>\"bc\".\n"
			"start => 'x' !>" + arg + " any.\n");
		CHECK_MESSAGE(has(L.report,
			parser_strings::messages::lookahead_argument), arg);
	}
}

TEST_CASE("a lookahead follows the enabled productions") {
	auto L = load(
		"@use char class any.\n"
		"start => \"k\" !>w any.\n"
		"w => 'c'.\n"
		"w[g] => 'd'.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "kd"));
	CHECK_FALSE(parses(*L.g, "kc"));
	L.g->productions_enable("g");
	CHECK_FALSE(parses(*L.g, "kd"));
	CHECK_FALSE(parses(*L.g, "kc"));
	CHECK(parses(*L.g, "ke"));
	L.g->productions_disable("g");
	CHECK(parses(*L.g, "kd"));
}

TEST_CASE("the shaped tree has no lookahead node") {
	auto L = load(cpp_grammar);
	REQUIRE(L.g.has_value());
	for (auto tp : { parse_tree_path::bintree_path,
		parse_tree_path::forest_path })
	{
		outcome o = parse_once(*L.g, "const int", false, tp, false);
		REQUIRE(o.found);
		CHECK(has(o.raw, "__L_"));
		CHECK_FALSE(has(o.shaped, "__L_"));
		CHECK(has(o.shaped, "decl"));
	}
}

TEST_CASE("the tree paths give the same shaped tree") {
	auto L = load(cpp_grammar);
	REQUIRE(L.g.has_value());
	for (const string in : { "const int", "const::x", "int*p" }) {
		outcome b = parse_once(*L.g, in, false,
			parse_tree_path::bintree_path, false);
		outcome f = parse_once(*L.g, in, false,
			parse_tree_path::forest_path, false);
		CHECK(b.found);
		CHECK_MESSAGE(b.shaped == f.shaped, in);
	}
}

TEST_CASE("a lookahead removes one alternative of an ambiguity") {
	auto L = load(
		"@use char class any.\n"
		"start => a | b.\n"
		"a => \"x\" !>'y' any.\n"
		"b => \"x\" any.\n");
	REQUIRE(L.g.has_value());
	set_grammar_option(*L.g, "auto-disambiguate", false);
	auto trees = [&](const string& in) {
		typename parser<char>::options o =
			default_parser_options<char, char>();
		o.parse_opts.tree_path = parse_tree_path::forest_path;
		parser<char> p(*L.g, o);
		auto r = p.parse(in.data(), in.size(), o.parse_opts);
		REQUIRE(r.found);
		return r.count_trees();
	};
	CHECK(trees("xz") == 2);
	CHECK(trees("xy") == 1);
}

TEST_CASE("the prods functions build the same grammar as TGF") {
	auto L = load(
		"@use char class alnum.\n"
		"start => \"const\" !>alnum | \"var\" >alnum alnum.\n");
	REQUIRE(L.g.has_value());
	nonterminals<char> nts;
	prods<char> ps, start(nts("start")), alnum(nts("alnum")),
		na(nts("na")), ah(nts("ah"));
	auto cc = predefined_char_classes<char>({ "alnum" }, nts);
	ps(na, not_ahead(alnum));
	ps(ah, ahead(alnum));
	ps(start, prods<char>(string("const")) + na
		| prods<char>(string("var")) + ah + alnum);
	diagnostics::report rep;
	grammar<char> g(nts, ps, start, cc, {}, &rep);
	CHECK_FALSE(rep.has_error());
	for (const string in : { "const", "consta", "var", "varx", "var1",
		"const1" })
			CHECK_MESSAGE(parses(g, in) == parses(*L.g, in), in);
	CHECK(parses(g, "const"));
	CHECK(parses(g, "varx"));
}

TEST_CASE("a lookahead conjunct beside another conjunct is an error") {
	nonterminals<char> nts;
	prods<char> ps, start(nts("start")), x(nts("x"));
	ps(x, not_ahead(prods<char>('a')) & prods<char>('b'));
	ps(start, x);
	diagnostics::report rep;
	grammar<char> g(nts, ps, start, {}, {}, &rep);
	CHECK(rep.has_error());
	ostringstream printed;
	rep.print(printed);
	CHECK(has(printed.str(), parser_strings::messages::lookahead_shape));
}

TEST_CASE("a lookahead over a unicode class") {
	auto L = load<char32_t>(
		"@use char class unicode_alpha, any.\n"
		"start => \"x\" !>unicode_alpha any.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses<char32_t>(*L.g, "x1"));
	CHECK_FALSE(parses<char32_t>(*L.g, "x\xc3\xa9"));
	CHECK(parses<char32_t>(*L.g, "x\xe2\x82\xac"));
}

TEST_CASE("a conjunct and its negation stay two conjuncts") {
	lits<char> a({ lit<char>('a') });
	conjs<char> c{ a, ~a };
	CHECK(c.size() == 2);
	lits<char> la = a;
	la.la = lookahead::not_ahead;
	CHECK_FALSE(la == a);
	CHECK((a < la || la < a));
	auto L = load("start => x.\nx => 'a' & ~'a'.\n");
	REQUIRE(L.g.has_value());
	CHECK_FALSE(parses(*L.g, "a"));
}

TEST_CASE("the lookahead operators do not clash with the arrow") {
	for (const string src : { "a => b >c c.\nb => 'b'.\nc => 'c'.\n",
		"a=>b >c c.b=>'b'.c=>'c'.\n" })
	{
		auto L = load(src);
		REQUIRE_MESSAGE(L.g.has_value(), src);
		set_grammar_option(*L.g, "start", string("a"));
		CHECK_MESSAGE(parses(*L.g, "bc"), src);
		CHECK_MESSAGE(!parses(*L.g, "bb"), src);
	}
}

TEST_CASE("the char-classes option lists no lookahead class") {
	auto L = load(cpp_grammar);
	REQUIRE(L.g.has_value());
	L.g->unbind_options();
	{
		options_repository repo;
		options_scope scope(repo);
		CHECK(L.g->bind_options().has_value());
		auto names = repo.get<option_list>("char-classes");
		CHECK_FALSE(names.empty());
		for (const auto& n : names) CHECK_FALSE(has(n, "__L_"));
		CHECK(repo.set("char-classes", option_value(names)).has_value());
		L.g->unbind_options();
	}
	check_cpp_table(*L.g);
}


// A token sequence that splits between two tokens only where one side is
// not a word character, as the generated C++ word places do.
const string seq_grammar =
	"@use char class alnum, alpha.\n"
	"start     => seq.\n"
	"word_char => alnum | '_'.\n"
	"tok       => ident | punct.\n"
	"ident     => (alpha | '_') word_char*.\n"
	"punct     => '(' | ')' | '+'.\n"
	"seq       => tok | seq ' ' tok | seq <!word_char tok\n"
	"           | seq <word_char !>word_char tok.\n";

TEST_CASE("a lookbehind checks the previous character") {
	auto L = load(
		"@use char class any.\n"
		"start => k1 | k2.\n"
		"k1 => \"ab\" <'b' 'c'.\n"
		"k2 => \"xy\" <!'y' 'z'.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "abc"));
	CHECK_FALSE(parses(*L.g, "xyz"));
}

TEST_CASE("at the start, a not_behind lookbehind holds and a behind fails") {
	auto L = load(
		"start => k1 | k2.\n"
		"k1 => <!'a' \"x\".\n"
		"k2 => <'a' \"y\".\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "x"));
	CHECK_FALSE(parses(*L.g, "y"));
}

TEST_CASE("a lookbehind as the first symbol of a rule") {
	auto L = load(
		"start => x y | x z.\n"
		"x => 'a' | 'b'.\n"
		"y => <'a' 'c'.\n"
		"z => <!'a' 'd'.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "ac"));
	CHECK_FALSE(parses(*L.g, "bc"));
	CHECK(parses(*L.g, "bd"));
	CHECK_FALSE(parses(*L.g, "ad"));
}

TEST_CASE("the word boundary of a token sequence by lookbehind") {
	auto L = load(seq_grammar);
	REQUIRE(L.g.has_value());
	for (const string in : { "a(b)", "a b", "a+b", "(a)+b", "ab" })
		CHECK_MESSAGE(parses(*L.g, in), in);
	CHECK_FALSE(parses(*L.g, "a  b"));
	auto trees = [&](const string& in) {
		parser<char> p(*L.g);
		auto r = p.parse(in.data(), in.size());
		REQUIRE(r.found);
		return r.count_trees();
	};
	// two word characters never split into two tokens
	CHECK(trees("ab") == 1);
	CHECK(trees("a+b") == 1);
}

TEST_CASE("a lookbehind conjunct decides the empty span") {
	auto L = load(
		"@use char class any.\n"
		"start => any e any.\n"
		"e => x & <'a'.\n"
		"x => null.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "ab"));
	CHECK_FALSE(parses(*L.g, "bb"));
}

TEST_CASE("the lookbehind argument has the limits of the lookahead") {
	for (const string arg : { "\"ab\"", "null", "eof", "two", "dyn" }) {
		auto L = load(
			"@use char class any, eof.\n"
			"@dynamic dyn.\n"
			"two => \"ab\".\n"
			"start => 'x' <" + arg + " any.\n");
		CHECK_MESSAGE(has(L.report,
			parser_strings::messages::lookahead_argument), arg);
	}
	auto L = load(
		"@use char class any.\n"
		"start => \"a\" ~(<!'b') any.\n");
	CHECK_FALSE(L.g.has_value());
	CHECK(has(L.report, parser_strings::messages::lookahead_negated));
}

TEST_CASE("a lookbehind over a unicode class") {
	auto L = load<char32_t>(
		"@use char class unicode_alpha, any.\n"
		"start => any <unicode_alpha \"x\".\n");
	REQUIRE(L.g.has_value());
	CHECK(parses<char32_t>(*L.g, "\xc3\xa9x"));
	CHECK_FALSE(parses<char32_t>(*L.g, "\xe2\x82\xacx"));
}

TEST_CASE("the prods functions build the same lookbehind as TGF") {
	auto L = load(
		"@use char class alnum, any.\n"
		"start => any <alnum \"!\" | any <!alnum \"?\".\n");
	REQUIRE(L.g.has_value());
	nonterminals<char> nts;
	prods<char> ps, start(nts("start")), alnum(nts("alnum")),
		any(nts("any")), bh(nts("bh")), nb(nts("nb"));
	auto cc = predefined_char_classes<char>({ "alnum", "any" }, nts);
	ps(bh, behind(alnum));
	ps(nb, not_behind(alnum));
	ps(start, any + bh + prods<char>('!') | any + nb + prods<char>('?'));
	diagnostics::report rep;
	grammar<char> g(nts, ps, start, cc, {}, &rep);
	CHECK_FALSE(rep.has_error());
	for (const string in : { "a!", "a?", ".!", ".?" })
		CHECK_MESSAGE(parses(g, in) == parses(*L.g, in), in);
	CHECK(parses(g, "a!"));
	CHECK(parses(g, ".?"));
}

TEST_CASE("the lookbehind operators have one parse") {
	for (const string src : {
		"a => b <c c | b <!c d.\nb => 'b'.\nc => 'c'.\nd => 'd'.\n",
		"a=>b <c c|b <!c d.b=>'b'.c=>'c'.d=>'d'.\n" })
	{
		auto L = load(src);
		REQUIRE_MESSAGE(L.g.has_value(), src);
		set_grammar_option(*L.g, "start", string("a"));
		CHECK_MESSAGE(!parses(*L.g, "bc"), src);
		CHECK_MESSAGE(parses(*L.g, "bd"), src);
	}
	auto L = load("start => 'b' <!'c' >'d' 'd' <'d'.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "bd"));
	ostringstream os;
	for (size_t p = 0; p != L.g->size(); ++p)
		for (const auto& c : (*L.g)[p]) os << c << "\n";
	CHECK(has(os.str(), "<!"));
	CHECK(has(os.str(), "<"));
}


TEST_CASE("a rule that is empty only through a lookaround") {
	for (const string src : {
		"start => r & z.\nr => x !>'b'.\nx => null.\nz => null.\n",
		"start => (x !>'b') & z.\nx => null.\nz => null.\n" })
	{
		auto L = load(src);
		REQUIRE_MESSAGE(L.g.has_value(), src);
		CHECK_MESSAGE(parses(*L.g, ""), src);
	}
	auto L = load(
		"@use char class any.\n"
		"start => any e any.\n"
		"e => r & z.\n"
		"r => x <'a'.\n"
		"x => null.\n"
		"z => null.\n");
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, "ab"));
	CHECK_FALSE(parses(*L.g, "bb"));
}

namespace {

// A rule that is empty through a lookaround completes one time at a position,
// and an item that waits for it there can come later.
struct empty_again {
	string src, start, in;
	/// 0 for a reject
	size_t trees;
};
const vector<empty_again> empty_again_cases = {
	{ "start => 'y' c c.\nc => !>'x'.\n", "start", "y", 1 },
	{ "start => 'y' c c any*.\nc => !>'x'.\n", "start", "yx", 0 },
	{ "start => 'y' c c c.\nc => !>'x'.\n", "start", "y", 1 },
	{ "start => 'y' c c c 'z'.\nc => !>'x'.\n", "start", "yz", 1 },
	{ "start => 'y' c c.\nc => <'y'.\n", "start", "y", 1 },
	{ "start => 'y' p 'z'.\np => c c & e.\nc => !>'x'.\ne => !>'y'.\n",
		"start", "yz", 1 },
	{ "start => p 'z'.\np => 'y' c c & any.\nc => !>'x'.\n", "start",
		"yz", 1 },
	{ "start => p 'z'.\np => any & ~('y' c c).\nc => !>'x'.\n", "start",
		"yz", 0 },
	// one tree reads c, and the other one reads the repetition
	{ "a => 'y' c.\nb => c 'x'.\nc => >'x' d.\nd => null | b.\n"
		"a => ('x' | 'y')+.\n", "a", "yx", 2 }
};

// The number of trees, which needs a parse with no disambiguation.
template <typename Run>
void check_empty_again(const empty_again& c, parser<char>::options o,
	Run&& run)
{
	auto L = load("@use char class any.\n@disable disambiguation.\n"
		+ c.src);
	REQUIRE_MESSAGE(L.g.has_value(), L.report);
	o.parse_opts.start = *L.nts->find(c.start);
	parser<char> p(*L.g, o);
	run(p, o.parse_opts);
}

} // namespace

TEST_CASE("an empty lookaround rule used again at one position") {
	for (const auto& c : empty_again_cases) {
		INFO(c.src);
		check_empty_again(c, default_parser_options<char, char>(),
			[&](parser<char>& p, parser<char>::parse_options po) {
				for (unsigned m = 0; m != 32; ++m) {
					INFO(m);
					po.lr0_states = m & 1, po.enable_gc = m & 2;
					po.first_sets = m & 4, po.regular_scan = m & 8;
					po.stop_at_dead = m & 16;
					const auto r = p.parse(c.in.data(), c.in.size(),
						po);
					CHECK(r.found == (c.trees != 0));
					if (r.found) CHECK(r.count_trees() == c.trees);
				}
			});
	}
}

TEST_CASE("an empty lookaround rule used again in a stream") {
	for (const auto& c : empty_again_cases) {
		INFO(c.src);
		check_empty_again(c, default_parser_options<char, char>(),
			[&](parser<char>& p, const parser<char>::parse_options& po) {
				istringstream is(c.in);
				const auto r = p.parse(is, po);
				CHECK(r.found == (c.trees != 0));
				if (r.found) CHECK(r.count_trees() == c.trees);
			});
	}
}

TEST_CASE("an empty lookaround rule used again in a binarized tree") {
	for (const auto& c : empty_again_cases) {
		INFO(c.src);
		auto o = default_parser_options<char, char>();
		o.binarize = true;
		check_empty_again(c, o,
			[&](parser<char>& p, const parser<char>::parse_options& po) {
				const auto r = p.parse(c.in.data(), c.in.size(), po);
				CHECK(r.found == (c.trees != 0));
			});
	}
}

TEST_CASE("an empty lookaround rule used again on the forest path") {
	for (const auto& c : empty_again_cases) for (bool incr : { false, true }) {
		INFO(c.src);
		INFO(incr);
		auto o = default_parser_options<char, char>();
		o.incr_gen_forest = incr;
		o.parse_opts.tree_path = parse_tree_path::forest_path;
		check_empty_again(c, o,
			[&](parser<char>& p, const parser<char>::parse_options& po) {
				const auto r = p.parse(c.in.data(), c.in.size(), po);
				CHECK(r.found == (c.trees != 0));
				// the incremental forest counts no tree for a start that
				// ends in a nonterminal
				if (r.found && !incr) CHECK(r.count_trees() == c.trees);
			});
	}
}

TEST_CASE("lookaround empty span through a cycle in both rule orders") {
	for (const string src : {
		"start => a & b.\na => b | !>'x'.\nb => a.\n",
		"start => a & b.\nb => a.\na => b | !>'x'.\n" })
	{
		auto L = load(src);
		REQUIRE_MESSAGE(L.g.has_value(), src);
		CHECK_MESSAGE(parses(*L.g, ""), src);
	}
}

TEST_CASE("lookaround empty span with a shared nonterminal table") {
	nonterminals<char> nts;
	string prefix;
	for (size_t i = 0; i != 50; ++i)
		prefix += "padding" + to_string(i) + " => 'p'.\n";
	auto first = tgf<char>::from_string(nts, prefix);
	REQUIRE(first.has_value());
	REQUIRE(first.value().size() == 50);
	auto next = tgf<char>::from_string(nts,
		"start => a & b. a => b | !>'x'. b => a.");
	REQUIRE(next.has_value());
	REQUIRE(next.value().get_start().n() >= 50);
	REQUIRE(next.value().get_start().n() >= next.value().size());
	CHECK(parses(next.value(), ""));
}

TEST_CASE("lookaround empty span negates a completed component") {
	auto L = load("start => s 'y'.\ns => a & ~b.\n"
		"a => b | !>'x'.\nb => a.\n");
	REQUIRE(L.g.has_value());
	CHECK_FALSE(parses(*L.g, "y"));
}

TEST_CASE("lookaround empty span ends on a negated self cycle") {
	auto L = load("start => a 'y'.\na => c & ~a.\n"
		"c => !>'x' | 'q'.\n");
	REQUIRE(L.g.has_value());
	CHECK_FALSE(parses(*L.g, "y"));
}

TEST_CASE("lookaround empty span ends on a negated mutual cycle") {
	auto L = load("start => a 'y'.\na => e & ~d.\ne => !>'x'.\n"
		"d => a | f.\nf => a.\n");
	REQUIRE(L.g.has_value());
	CHECK_FALSE(parses(*L.g, "y"));
}

TEST_CASE("lookaround empty span through a deep chain") {
	string src = "start => n0 & cycle.\ncycle => n0.\n";
	for (int i = 0; i != 200; ++i)
		src += "n" + to_string(i) + " => n" + to_string(i + 1) + ".\n";
	src += "n200 => cycle | !>'z'.\n";
	auto L = load(src);
	REQUIRE(L.g.has_value());
	CHECK(parses(*L.g, ""));
}

TEST_CASE("the negation cycle check follows a lookaround") {
	auto cycles = [](const string& e) {
		auto L = load(
			"start => a.\n"
			"a => d & ~b.\n"
			"b => c e.\n"
			"c => d & ~a.\n"
			"d => 'd'.\n"
			"e => " + e + ".\n");
		REQUIRE(L.g.has_value());
		return L.g->negation_cycles().nodes().size();
	};
	CHECK(cycles("!>'x'") != 0);
	CHECK(cycles("'x'") == 0);
}

const string forms_grammar =
	"@use char class alnum, any.\n"
	"word_char => alnum | '_'.\n"
	"start => k1 | k2 | k3 | k4.\n"
	"k1 => 'a' >'x' any.\n"
	"k2 => 'b' !>word_char any.\n"
	"k3 => any <alnum 'c'.\n"
	"k4 => any <!(alnum | '_') 'd'.\n";

TEST_CASE("the printers show the four lookaround forms") {
	auto L = load(forms_grammar);
	REQUIRE(L.g.has_value());
	ostringstream os;
	L.g->print_internal_grammar(os);
	istringstream lines(os.str());
	map<string, string> rules;
	for (string line; getline(lines, line); ) {
		line.erase(0, line.find_first_not_of(' '));
		if (line.size() > 2 && line[0] == 'k' && line[2] == '(')
			rules[line.substr(0, 2)] = line;
	}
	const map<string, string> forms = { { "k1", ">'x'" },
		{ "k2", "!>word_char" }, { "k3", "<alnum" },
		{ "k4", "<!(alnum | '_')" } };
	for (const auto& [rule, form] : forms) {
		CHECK_MESSAGE(has(rules[rule], form), rules[rule]);
		CHECK_MESSAGE(!has(rules[rule], "__L_"), rules[rule]);
	}
}

TEST_CASE("a printed lookaround reads back with the same meaning") {
	auto L = load(forms_grammar);
	REQUIRE(L.g.has_value());
	vector<string> forms;
	for (size_t n = 0; n != L.nts->size(); ++n)
		if (L.g->is_lookahead_fn(n))
			forms.push_back(L.g->lookaround_form(n));
	REQUIRE(forms.size() == 4);
	string src = "@use char class alnum, any.\n"
		"word_char => alnum | '_'.\n"
		"start => k1 | k2 | k3 | k4.\n";
	// each rule keeps its own characters around the printed form
	for (const string& f : forms) {
		const char* rule = f == ">'x'" ? "k1 => 'a' " :
			f == "!>word_char" ? "k2 => 'b' " :
			f == "<alnum" ? "k3 => any " : "k4 => any ";
		const char* tail = f == ">'x'" || f == "!>word_char"
			? " any.\n" : f == "<alnum" ? " 'c'.\n" : " 'd'.\n";
		src += rule + f + tail;
	}
	auto R = load(src);
	REQUIRE_MESSAGE(R.g.has_value(), src);
	for (const string in : { "ax", "ay", "b.", "bz", "1c", ".c", ".d",
		"_d", "zd" })
			CHECK_MESSAGE(parses(*R.g, in) == parses(*L.g, in), in);
}

string error_text(grammar<char>& g, const string& in) {
	parser<char> p(g);
	auto r = p.parse(in.data(), in.size());
	REQUIRE_FALSE(r.found);
	return r.parse_error.to_str();
}

TEST_CASE("an error report shows each lookaround in words") {
	auto L = load(
		"@use char class alnum, any.\n"
		"word_char => alnum | '_'.\n"
		"start => \"a\" k1 | \"b\" k2 | \".\" k3 | \"d\" k4.\n"
		"k1 => >'x' any.\n"
		"k2 => !>word_char any.\n"
		"k3 => <alnum any.\n"
		"k4 => <!word_char any.\n");
	REQUIRE(L.g.has_value());
	const vector<pair<string, string>> cases = {
		{ "ay", "next is 'x'" }, { "bz", "next is not word_char" },
		{ ".!", "previous is alnum" }, { "d!", "previous is not word_char" } };
	for (const auto& [in, words] : cases) {
		const string msg = error_text(*L.g, in);
		CHECK_MESSAGE(has(msg, words), in << ": " << msg);
		CHECK_MESSAGE(!has(msg, "__L_"), in << ": " << msg);
	}
}

// A lookaround argument X with the TGF form the printers give, and the
// characters X matches and does not match.
struct range_arg {
	string src, form;
	vector<string> in, out;
};

const string range_rules =
	"@use char class any.\n"
	"hex => '0'..'9' | 'a'..'f'.\n";

// `q` takes the character after a lookahead, before a lookbehind. `r`
// stands at the end or at the start of the input.
string range_start(const string& op, const string& look) {
	return op.back() == '>'
		? "start => 'q' " + look + " any | 'r' " + look + ".\n"
		: "start => any " + look + " 'q' | " + look + " 'r'.\n";
}

template <typename T>
string lookaround_form_of(const loaded<T>& L) {
	string form;
	for (size_t n = 0; n != L.nts->size(); ++n)
		if (L.g->is_lookahead_fn(n)) form = L.g->lookaround_form(n);
	return form;
}

template <typename T>
void check_range_lookarounds(const vector<range_arg>& args) {
	for (const string op : { ">", "!>", "<", "<!" })
	for (const range_arg& a : args) {
		const string look = op + a.src;
		const bool ahead = op.back() == '>';
		const bool neg = op.find('!') != string::npos;
		auto L = load<T>(range_rules + range_start(op, look));
		const string loaded_msg = look + "\n" + L.report;
		REQUIRE_MESSAGE(L.g.has_value(), loaded_msg);
		auto input = [&](const string& c) {
			return ahead ? "q" + c : c + "q";
		};
		for (const string& c : a.in) {
			const string m = look + ": " + input(c);
			CHECK_MESSAGE(parses<T>(*L.g, input(c)) == !neg, m);
		}
		for (const string& c : a.out) {
			const string m = look + ": " + input(c);
			CHECK_MESSAGE(parses<T>(*L.g, input(c)) == neg, m);
		}
		const string edge = look + (ahead ? " at the end" : " at the start");
		CHECK_MESSAGE(parses<T>(*L.g, "r") == neg, edge);
		const string form = lookaround_form_of(L);
		CHECK_MESSAGE(form == op + a.form, form);
		// the printed form reads back with the same meaning
		auto R = load<T>(range_rules + range_start(op, form));
		const string read_msg = form + "\n" + R.report;
		REQUIRE_MESSAGE(R.g.has_value(), read_msg);
		vector<string> inputs{ "r" };
		for (const string& c : a.in) inputs.push_back(input(c));
		for (const string& c : a.out) inputs.push_back(input(c));
		for (const string& in : inputs) {
			const string m = form + ": " + in;
			CHECK_MESSAGE(parses<T>(*R.g, in) == parses<T>(*L.g, in), m);
		}
	}
}

TEST_CASE("a lookaround of a range") {
	check_range_lookarounds<char>({
		{ "'a'..'z'", "'a'..'z'", { "a", "m", "z" }, { "`", "{", "A" } },
		{ "hex", "hex", { "0", "9", "a", "f" }, { "/", ":", "g", "`" } },
		{ "('a'..'z' | '_')", "('a'..'z' | '_')", { "a", "z", "_" },
			{ "`", "{", "^" } } });
}

TEST_CASE("a lookaround of a range above ASCII") {
	check_range_lookarounds<char32_t>({
		{ "'\xc3\xa0'..'\xc3\xa5'", "'\xc3\xa0'..'\xc3\xa5'",
			{ "\xc3\xa0", "\xc3\xa2", "\xc3\xa5" },
			{ "\xc3\x9f", "\xc3\xa6", "a" } },
		{ "('\xc3\xa0'..'\xc3\xa5' | '_')",
			"('\xc3\xa0'..'\xc3\xa5' | '_')",
			{ "\xc3\xa0", "\xc3\xa5", "_" }, { "\xc3\x9f", "\xc3\xa6" } } });
}

TEST_CASE("the printers show a lookaround of a range") {
	auto L = load(range_rules
		+ "start => 'q' k1 | 'r' k2.\n"
		"k1 => >'a'..'z' any.\n"
		"k2 => <!('a'..'z' | '_') any.\n");
	REQUIRE(L.g.has_value());
	ostringstream os;
	L.g->print_internal_grammar(os);
	CHECK_MESSAGE(has(os.str(), ">'a'..'z'"), os.str());
	CHECK_MESSAGE(has(os.str(), "<!('a'..'z' | '_')"), os.str());
	CHECK_MESSAGE(!has(os.str(), ">()"), os.str());
	const string msg = error_text(*L.g, "q1");
	CHECK_MESSAGE(has(msg, "next is 'a'..'z'"), msg);
	CHECK_MESSAGE(!has(msg, "__E_range_"), msg);
}

TEST_CASE("a lookbehind on a stream input") {
	auto L = load(
		"@use char class alnum, any.\n"
		"start => any <alnum '!' | any <!alnum '?'.\n");
	REQUIRE(L.g.has_value());
	for (const auto& [in, ok] : vector<pair<string, bool>>{
		{ "a!", true }, { ".?", true }, { "a?", false }, { ".!", false } })
	{
		parser<char> p(*L.g);
		istringstream is(in);
		auto r = p.parse(is);
		CHECK_MESSAGE(r.found == ok, in);
		if (!ok) CHECK_MESSAGE(has(r.parse_error.to_str(),
			"previous is"), in);
	}
}

// The SPARQL tokenizer takes the longest token, so `<` is no operator where
// an IRI starts.
const string iri_grammar =
	"@use char classes alpha, alnum, digit, space.\n"
	"start    => _ expr _.\n"
	"expr     => rel (_ \"&&\" _ rel)*.\n"
	"rel      => primary [_ rel_op _ primary].\n"
	"rel_op   => rel_lt | rel_gt.\n"
	"rel_lt   => '<' !>iri_rest.\n"
	"rel_gt   => '>'.\n"
	"primary  => var | iriref | num.\n"
	"var      => '?' alpha+.\n"
	"num      => digit+.\n"
	"iriref   => '<' iri_rest.\n"
	"iri_rest => iri_char* '>'.\n"
	"iri_char => alnum | '?' | '&' | ':' | '/' | '#' | '.' | '_'.\n"
	"_        => space*.\n";

const vector<pair<string, bool>> iri_inputs = {
	{ "?x<?y", true }, { "?x < ?a && ?b > ?y", true },
	{ "<a:b> < ?y", true }, { "?x<<a>", true },
	{ "?x<?a&&?b>?y", false }, { "?x<?a>", false } };

template <typename R>
bool has_no_dfa_error(const R& r) {
	ostringstream os;
	r.report().print(os);
	return !has(os.str(), parser_strings::messages::long_lookahead_no_dfa);
}

// The LR(0) recognizer and the item engine give the same verdict.
bool parses_both(grammar<char>& g, const string& in) {
	const bool lr0 = parses(g, in);
	auto o = default_parser_options<char, char>();
	o.parse_opts.lr0_states = false;
	parser<char> p(g, o);
	auto r = p.parse(in.data(), in.size(), o.parse_opts);
	CHECK_MESSAGE(r.found == lr0, in);
	CHECK_MESSAGE(has_no_dfa_error(r), in);
	return lr0;
}

TEST_CASE("a negative lookahead with a regular rule stops an operator") {
	auto L = load(iri_grammar);
	INFO(L.report);
	REQUIRE(L.g.has_value());
	for (const auto& [in, ok] : iri_inputs)
		CHECK_MESSAGE(parses_both(*L.g, in) == ok, in);
}

TEST_CASE("a long lookahead with the regular scan off or its rule excepted") {
	for (const string head : { "@regular off.\n",
		"@regular except iri_rest.\n" })
	{
		auto L = load(head + iri_grammar);
		INFO(L.report);
		REQUIRE(L.g.has_value());
		for (const auto& [in, ok] : iri_inputs) {
			const string name = head + in;
			CHECK_MESSAGE(parses_both(*L.g, in) == ok, name);
		}
	}
}

TEST_CASE("a negative lookahead with a regular rule at the end of the input") {
	for (const string arg : { "bc", "\"bc\"" }) {
		auto L = load("@use char class any.\n"
			"start => 'a' !>" + arg + " any*.\n"
			"bc => 'b' 'c'.\n");
		INFO(L.report);
		REQUIRE(L.g.has_value());
		for (const auto& [in, ok] : vector<pair<string, bool>>{
			{ "a", true }, { "ab", true }, { "abd", true },
			{ "abc", false }, { "abcd", false } })
		{
			const string name = arg + " " + in;
			CHECK_MESSAGE(parses_both(*L.g, in) == ok, name);
		}
	}
}

TEST_CASE("a positive lookahead with a regular rule") {
	auto L = load("@use char class any.\n"
		"start => 'a' >bc any*.\n"
		"bc => 'b' 'c'+.\n");
	INFO(L.report);
	REQUIRE(L.g.has_value());
	for (const auto& [in, ok] : vector<pair<string, bool>>{
		{ "abc", true }, { "abcc", true }, { "abcd", true },
		{ "a", false }, { "ab", false }, { "abd", false } })
			CHECK_MESSAGE(parses_both(*L.g, in) == ok, in);
}

TEST_CASE("a long lookahead decides the empty span of a conjunct") {
	auto L = load("@use char class any.\n"
		"start => 'a' e any*.\n"
		"e => x & !>bc.\n"
		"x => null.\n"
		"bc => 'b' 'c'.\n");
	INFO(L.report);
	REQUIRE(L.g.has_value());
	CHECK(parses_both(*L.g, "abd"));
	CHECK_FALSE(parses_both(*L.g, "abc"));
}

TEST_CASE("a long lookahead on a stream input") {
	auto L = load(iri_grammar);
	REQUIRE(L.g.has_value());
	for (const auto& [in, ok] : iri_inputs) {
		parser<char> p(*L.g);
		istringstream is(in);
		auto r = p.parse(is);
		CHECK_MESSAGE(r.found == ok, in);
		CHECK_MESSAGE(has_no_dfa_error(r), in);
	}
}

TEST_CASE("a long lookahead below another start symbol") {
	auto L = load("@use char class any.\n"
		"start => 'y'.\n"
		"other => 'x' !>\"ab\" any+.\n");
	INFO(L.report);
	REQUIRE(L.g.has_value());
	set_grammar_option(*L.g, "start", string("other"));
	CHECK(parses_both(*L.g, "xac"));
	CHECK_FALSE(parses_both(*L.g, "xab"));
	CHECK_FALSE(parses_both(*L.g, "y"));
}

TEST_CASE("a long lookahead in a grammar with no rule start") {
	auto L = load("@use char class any.\n"
		"@start other.\n"
		"other => 'x' !>\"ab\" any+.\n");
	INFO(L.report);
	REQUIRE(L.g.has_value());
	CHECK(parses_both(*L.g, "xac"));
	CHECK_FALSE(parses_both(*L.g, "xab"));
}

TEST_CASE("a long lookahead first in a rule and before a rule it matches") {
	const string head = "@use char class any.\ntag => 'a' 'b'.\n";
	for (const auto& [rule, inputs] :
		vector<pair<string, vector<pair<string, bool>>>>{
		{ "start => >tag tag.\n", { { "ab", true }, { "ac", false } } },
		{ "start => !>tag any any.\n",
			{ { "ab", false }, { "ac", true } } },
		{ "start => 'a' !>tag any any.\n",
			{ { "aab", false }, { "aac", true }, { "aba", true } } } })
	{
		auto L = load(head + rule);
		INFO(L.report);
		REQUIRE(L.g.has_value());
		for (const auto& [in, ok] : inputs) {
			const string name = rule + in;
			CHECK_MESSAGE(parses_both(*L.g, in) == ok, name);
		}
	}
}

TEST_CASE("a long lookahead over optional blanks and a comment") {
	auto L = load("@use char class alnum, any.\n"
		"start => name !>scope any*.\n"
		"name  => alnum+.\n"
		"scope => (' ' | \"/*\" (~'*' & any)* \"*/\")* \"::\".\n");
	INFO(L.report);
	REQUIRE(L.g.has_value());
	for (const auto& [in, ok] : vector<pair<string, bool>>{
		{ "a", true }, { "a :b", true }, { "a /*c*/ b", true },
		{ "a::b", false }, { "a ::b", false },
		{ "a /*c*/ ::b", false } })
			CHECK_MESSAGE(parses_both(*L.g, in) == ok, in);
}

TEST_CASE("a long lookbehind is an error") {
	auto L = load("@use char class any.\n"
		"start => any <bc any.\n"
		"bc => 'b' 'c'.\n");
	CHECK_FALSE(L.g.has_value());
	CHECK(has(L.report, parser_strings::messages::lookahead_argument));
}

TEST_CASE("an argument that uses a rule with negations only is an error") {
	auto L = load("@use char class any.\n"
		"start => 'x' !>cmp any*.\n"
		"cmp => 'a' neg.\n"
		"neg => ~\"ab\".\n");
	CHECK_FALSE(L.g.has_value());
	CHECK(has(L.report, parser_strings::messages::lookahead_argument));
	CHECK_MESSAGE(has(L.report, "a rule that it uses has a complement"),
		L.report);
}

template <typename R>
bool report_has(const R& r, string_view part) {
	ostringstream os;
	r.report().print(os);
	return has(os.str(), part);
}

// The item engine, the LR(0) recognizer, a stream and matches() all fail,
// and the report names the cause.
void check_failed(grammar<char>& g, const string& in, string_view message) {
	for (bool lr0 : { true, false }) for (bool dead : { false, true }) {
		auto o = default_parser_options<char, char>();
		o.parse_opts.lr0_states = lr0;
		o.parse_opts.stop_at_dead = dead;
		parser<char> p(g, o);
		const string name = in + (lr0 ? ", lr0" : ", items")
			+ (dead ? ", stop-at-dead" : "");
		auto r = p.parse(in.data(), in.size(), o.parse_opts);
		CHECK_MESSAGE(!r.found, name);
		CHECK_MESSAGE(report_has(r, message), name);
		istringstream is(in);
		auto s = p.parse(is);
		CHECK_MESSAGE(!s.found, name);
		CHECK_MESSAGE(report_has(s, message), name);
		CHECK_MESSAGE(!p.matches(in.data(), in.size(), o.parse_opts), name);
	}
}

const string guard_grammar =
	"@use char class any.\n"
	"start => 'a' !>bc any*.\n"
	"bc => 'b' 'c'.\n"
	"bc[g] => 'b' bc 'c'.\n";

TEST_CASE("a guard that makes a long argument not regular fails the parse") {
	auto L = load(guard_grammar);
	INFO(L.report);
	REQUIRE(L.g.has_value());
	CHECK(parses_both(*L.g, "abd"));
	CHECK_FALSE(parses_both(*L.g, "abcd"));
	L.g->productions_enable("g");
	check_failed(*L.g, "abcd", parser_strings::messages::lookahead_rejected);
	check_failed(*L.g, "abd", parser_strings::messages::lookahead_rejected);
	L.g->productions_disable("g");
	CHECK(parses_both(*L.g, "abd"));
	CHECK_FALSE(parses_both(*L.g, "abcd"));
}

TEST_CASE("an @enable of the file that rejects an argument is a load error") {
	auto L = load("@enable g.\n" + guard_grammar);
	CHECK_FALSE(L.g.has_value());
	CHECK_MESSAGE(has(L.report, parser_strings::messages::lookahead_argument),
		L.report);
}

TEST_CASE("a guard that makes a one-character argument longer fails the parse") {
	auto L = load("@use char class any.\n"
		"start => any <w 'x' any*.\n"
		"w => 'b'.\n"
		"w[g] => 'b' 'c'.\n");
	INFO(L.report);
	REQUIRE(L.g.has_value());
	CHECK(parses_both(*L.g, "bx"));
	CHECK_FALSE(parses_both(*L.g, "ax"));
	L.g->productions_enable("g");
	check_failed(*L.g, "bx", parser_strings::messages::lookahead_rejected);
}

TEST_CASE("a walk with no DFA match fails the parse") {
	// the second alternative accepts, so only the failure flag rejects
	auto L = load("@use char class any.\n"
		"start => 'a' !>bc any* | 'a' any*.\n"
		"bc => 'b' 'c'.\n"
		"nest => '(' nest ')' | 'x'.\n");
	INFO(L.report);
	REQUIRE(L.g.has_value());
	CHECK(parses_both(*L.g, "abd"));
	const auto& looks = grammar_inspector<char, char>(*L.g).cc_fns().lookaheads;
	REQUIRE(looks.size() == 1);
	auto nest = L.nts->find("nest");
	REQUIRE(nest);
	grammar_inspector<char, char>::set_long_lookahead_argument(*L.g,
		looks.begin()->first, *nest);
	check_failed(*L.g, "abd", parser_strings::messages::long_lookahead_no_dfa);
}

TEST_CASE("prods_from_table builds the productions of a table") {
	nonterminals<char> nts;
	const size_t s = nts.get("s"), a = nts.get("a"), b = nts.get("b");
	const vector<char> ts{ 'x', 'y' };
	const char* const guards[] = { "g" };
	auto nt = [](size_t n) { return static_cast<uint32_t>(n << 2); };
	const vector<uint32_t> cells{
		uint32_t(s), 0, 1,  0, 2, nt(a), (0 << 2) | 1,
		uint32_t(s), 1, 2,  0, 1, nt(b),  1, 1, nt(a),
		uint32_t(a), 0, 1,  2, 1, (1 << 2) | 1,
		uint32_t(b), 0, 1,  0, 1, 2,
		uint32_t(b), 0, 1,  8, 1, nt(b) };
	const prod_table t{ cells.data(), cells.size(), guards, 1 };
	diagnostics::report rep;
	prods<char> got = prods_from_table<char, char>(t, ts, nts, &rep);
	CHECK_FALSE(rep.has_error());
	prods<char> want, S(nts(s)), A(nts(a)), B(nts(b)), nul(lit<char>{});
	want(S, A + prods<char>('x'));
	want(S, B & ~A);
	want.back().guard = "g";
	want(A, ahead(prods<char>('y')));
	want(B, nul);
	want(B, not_behind(B));
	CHECK(got == want);
}

string table_error(const vector<uint32_t>& cells) {
	nonterminals<char> nts;
	nts.get("s");
	nts.get("a");
	const vector<char> ts{ 'x' };
	const char* const guards[] = { "g" };
	const prod_table t{ cells.data(), cells.size(), guards, 1 };
	diagnostics::report rep;
	CHECK(prods_from_table<char, char>(t, ts, nts, &rep).empty());
	CHECK(rep.has_error());
	ostringstream os;
	rep.print(os);
	return os.str();
}

TEST_CASE("prods_from_table refuses a table that is not well formed") {
	using parser_strings::messages;
	auto check = [](const vector<uint32_t>& cells, string_view msg) {
		const string out = table_error(cells);
		CHECK_MESSAGE(has(out, msg), out);
	};
	// s is 0 and a is 1, a literal of a is 4, the terminal 'x' is 1
	check({ 0, 0 }, messages::prod_table_end);
	check({ 0, 0, 1,  0 }, messages::prod_table_end);
	check({ 0, 0, 1,  0, 2, 4 }, messages::prod_table_end);
	check({ 0, 0, 2,  0, 1, 4 }, messages::prod_table_end);
	check({ 0, 0, 1,  0, 1, 4,  1, 0 }, messages::prod_table_end);
	check({ 0, 0, 0 }, messages::prod_table_no_conjunct);
	check({ 0, 0, 1,  0, 0 }, messages::prod_table_empty_conjunct);
	check({ 0, 0, 1,  1, 0 }, messages::prod_table_empty_conjunct);
	check({ 0, 2, 1,  0, 1, 4 }, messages::prod_table_guard);
	check({ 0, 0, 1,  5 << 1, 1, 4 }, messages::prod_table_lookahead);
	check({ 0, 0, 1,  0, 1, 3 }, messages::prod_table_literal);
	check({ 7, 0, 1,  0, 1, 4 }, messages::prod_table_nonterminal);
	check({ 0, 0, 1,  0, 1, 7 << 2 }, messages::prod_table_nonterminal);
	check({ 0, 0, 1,  0, 1, (1 << 2) | 1 }, messages::prod_table_terminal);
	check({ 0, 0, 1,  0, 1, (1 << 2) | 2 }, messages::prod_table_null);
}

}
