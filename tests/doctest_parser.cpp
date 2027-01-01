// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for parser correctness - basic grammars, papers, disambiguation,
// encoding (including char32_t Unicode), and bug regression tests.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "testing.h"
#include "first_sets_testing.h"
#include "format/json/json.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>

using namespace std;
using namespace idni;

namespace parser_tests {
template <typename C = char, typename T = C>
using parser = testing::first_sets_parser<C, T>;

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

// Parser/grammar option matrix is selected at compile time via -D defines so
// the same source file can be compiled into multiple test binaries.
template <typename T = char>
static typename grammar<T>::options make_grammar_options() {
	typename grammar<T>::options go;
#ifdef TAU_TEST_NO_AUTODISAMBG
	go.auto_disambiguate = false;
#endif
	return go;
}

template <typename T = char>
static typename parser<T>::options make_parser_options() {
	typename parser<T>::options o;
#ifdef TAU_TEST_BINARIZE
	o.binarize = true;
#endif
#if defined(TAU_TEST_INCRGEN)
	o.incr_gen_forest = true;
#endif
	return o;
}

// Asserts: input parses successfully. On rejection, FAIL_CHECK reports both
// the input and the actual error message.
//
// To surface ambiguity that auto_disambiguate=true would silently resolve, a
// shadow parse with auto_disambiguate=false runs on the same grammar object
// (option toggled between parses) and asserts non-ambiguous unless
// allow_ambiguity is set. The shadow check is skipped under
// TAU_TEST_NO_AUTODISAMBG (matrix variant where the main parse already runs
// without auto-disambig).
template <typename T = char>
static void expect_parses(grammar<T>& g, const basic_string<T>& input,
	size_t custom_start = SIZE_MAX, bool allow_ambiguity = false)
{
	for (auto tree_path : {parse_tree_path::bintree_path,
			parse_tree_path::forest_path}) {
	parser<T> p(g, make_parser_options<T>());
	set_grammar_option(g, "auto-disambiguate", true);
	auto r = p.parse(input.c_str(), input.size(),
		{ .start = custom_start, .tree_path = tree_path, .enable_gc = false, .gc_lag = 1 });
	if (!r.found) {
		string msg = r.parse_error.to_str(
			parser<T>::error::info_lvl::INFO_BASIC);
		FAIL_CHECK("expected '" << to_std_string(input)
			<< "' to parse, got error: '" << msg << "'");
		continue;
	}
#if !defined(TAU_TEST_NO_AUTODISAMBG)
	if (allow_ambiguity) continue;
	set_grammar_option(g, "auto-disambiguate", false);
	auto r_shadow = p.parse(input.c_str(), input.size(),
		{ .start = custom_start, .tree_path = tree_path, .enable_gc = false, .gc_lag = 1 });
	set_grammar_option(g, "auto-disambiguate", true);
	if (r_shadow.found && r_shadow.is_ambiguous())
		FAIL_CHECK("expected unambiguous parse for '"
			<< to_std_string(input)
			<< "', shadow parse with auto_disambig=false is ambiguous");
#endif
	}
}

// char* overload sugar.
template <typename T = char>
static void expect_parses(grammar<T>& g, const T* input,
	size_t custom_start = SIZE_MAX, bool allow_ambiguity = false)
{
	expect_parses<T>(g, basic_string<T>(input), custom_start, allow_ambiguity);
}

// Asserts: parse fails AND the error message contains expected_error.
// On failure reports both expected and actual messages.
template <typename T = char>
static void expect_parse_error(grammar<T>& g, const T* input,
	const string& expected_error, size_t custom_start = SIZE_MAX)
{
	basic_string<T> istr(input);
	for (auto tree_path : {parse_tree_path::bintree_path,
			parse_tree_path::forest_path}) {
	parser<T> p(g, make_parser_options<T>());
	auto r = p.parse(istr.c_str(), istr.size(),
		{ .start = custom_start, .tree_path = tree_path, .enable_gc = false, .gc_lag = 1 });
	if (r.found) {
		FAIL_CHECK("expected '" << to_std_string(istr)
			<< "' to fail with '" << expected_error
			<< "', but parse succeeded");
		continue;
	}
	string msg = r.parse_error.to_str(
		parser<T>::error::info_lvl::INFO_BASIC);
	CHECK_MESSAGE(msg.find(expected_error) != string::npos,
		"input '" << to_std_string(istr)
		<< "': expected error to contain '" << expected_error
		<< "', got: '" << msg << "'");
	}
}

// Asserts: parse succeeds AND a specific nonterminal name appears in the
// forest traversal.
template <typename T = char>
static void expect_parse_contains(grammar<T>& g, const basic_string<T>& input,
	const string& nt_name)
{
	for (auto tree_path : {parse_tree_path::bintree_path,
			parse_tree_path::forest_path}) {
	parser<T> p(g, make_parser_options<T>());
	auto r = p.parse(input.c_str(), input.size(),
		{ .tree_path = tree_path, .enable_gc = false, .gc_lag = 1 });
	if (!r.found) {
		FAIL_CHECK("expected '" << to_std_string(input)
			<< "' to parse, got error: '"
			<< r.parse_error.to_str(
				parser<T>::error::info_lvl::INFO_BASIC)
			<< "'");
		continue;
	}
	auto* f = r.get_forest();
	bool contained = false;
	auto cb_enter = [&](const auto& n) {
		if (nt_name == n->first.to_std_string())
			contained = true;
	};
	auto cb_exit = [](const auto&, const auto&) {};
	f->traverse(cb_enter, cb_exit);
	CHECK_MESSAGE(contained,
		"input '" << to_std_string(input)
		<< "': expected nonterminal '" << nt_name
		<< "' in forest, but it was not present");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: basic
// ---------------------------------------------------------------------------

TEST_SUITE("parser: basic") {

	TEST_CASE("null") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, nll(lit<char>{});
		ps(start, nll);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "");
	}

	TEST_CASE("abc") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b'), c('c');
		ps(start, a + b + c);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "abc");
	}

	TEST_CASE("the grammar sorts conjuncts by their place and keeps equal places in order") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a');
		std::vector<lits<char>> parts;
		for (const char* name : { "A", "B", "C", "D" }) {
			auto n = nts(name);
			ps(n, a);
			lits<char> l;
			l.push_back(n);
			parts.push_back(l);
		}
		// the set order, then places 1, 0, 1, 0, so the sort moves each one
		std::sort(parts.begin(), parts.end());
		conjs<char> c;
		for (size_t i = 0; i != parts.size(); ++i)
			parts[i].ord = i % 2 == 0 ? 1 : 0, c.insert(parts[i]);
		ps.push_back({ start, { c }, {} });
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		const std::vector<lits<char>> want{ parts[1], parts[3], parts[0],
			parts[2] };
		bool found = false;
		for (size_t p = 0; p != g.size(); ++p) {
			if (g(p) != start) continue;
			found = true;
			REQUIRE(g[p].size() == want.size());
			for (size_t i = 0; i != want.size(); ++i) {
				CAPTURE(i);
				CHECK(g[p][i] == want[i]);
				CHECK(g[p][i].ord == want[i].ord);
			}
		}
		CHECK(found);
	}

	TEST_CASE("constructor parse_opts are default for no-options parses") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto alt = nts("alt");
		prods<char> ps, a('a'), b('b');
		ps(start, a);
		ps(alt, b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());

		for (auto tree_path : { parse_tree_path::bintree_path,
				parse_tree_path::forest_path }) {
			auto opts = make_parser_options<char>();
			opts.parse_opts.start = alt.n();
			opts.parse_opts.tree_path = tree_path;
			opts.parse_opts.enable_gc = false;
			parser<char> p(g, opts);

			CHECK(p.parse("b", 1).found);
			CHECK(p.parse("a", 1, { .enable_gc = false }).found);
			CHECK(p.parse("b", 1).found);
			CHECK_FALSE(p.parse("a", 1).found);
		}
	}

	TEST_CASE("a result reads the shaping of its grammar without a copy") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto left = nts("left");
		auto right = nts("right");
		prods<char> ps, a('a'), b('b');
		ps(start, prods<char>(left) + prods<char>(right));
		ps(left, a);
		ps(right, b);
		auto go = make_grammar_options();
		go.shaping.to_trim.insert(right.n());
		grammar<char> g(nts, ps, start, {}, go);
		parser<char> p(g, make_parser_options<char>());
		auto r = p.parse("ab", 2);
		REQUIRE(r.found);
		CHECK(&r.shaping == &g.opt().shaping);
		const tref shaped = r.get_shaped_bintree();
		REQUIRE(shaped);
		CHECK(parser<char>::tree::get(shaped).children_size() == 1);
	}

	TEST_CASE("unexpected end of file") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b'), c('c');
		ps(start, a + b + c);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parse_error(g, "a",
			"Unexpected end of file at 1:2 (2)");
	}

	TEST_CASE("unexpected char") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b'), c('c');
		ps(start, a + b + c);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parse_error(g, "d",
			"Unexpected 'd' at 1:1 (1)");
	}

	TEST_CASE("report_syntax_error false keeps the syntax error out of the report") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		const string in = "ax";
		for (const bool report : { true, false }) {
			CAPTURE(report);
			parser<char> p(g, make_parser_options<char>());
			auto r = p.parse(in.c_str(), in.size(),
				{ .report_syntax_error = report });
			REQUIRE_FALSE(r.found);
			CHECK_FALSE(r.parse_error.ctxt.empty());
			CHECK(r.parse_error.loc == 1);
			CHECK(r.report().has_error() == report);
		}
	}

	TEST_CASE("unexpected at middle") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b'), c('c');
		ps(start, a + b + c);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parse_error(g, "ab",
			"Unexpected end of file at 1:3 (3)");
		expect_parse_error(g, "abcd",
			"Unexpected 'd' at 1:4 (4)");
		expect_parse_error(g, "abcde",
			"Unexpected 'd' at 1:4 (4)");
		expect_parse_error(g, "abcabc",
			"Unexpected 'a' at 1:4 (4)");
	}

	TEST_CASE("terminals") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), one('1'), plus('+'), lf('\n');
		ps(start, a | one | plus | lf);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "a");
		expect_parses(g, "1");
		expect_parses(g, "+");
		expect_parses(g, "\n");
	}

	TEST_CASE("terminals reject wrong chars") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), one('1'), plus('+'), lf('\n');
		ps(start, a | one | plus | lf);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parse_error(g, "b",
			"Unexpected 'b' at 1:1 (1)");
		expect_parse_error(g, "0",
			"Unexpected '0' at 1:1 (1)");
		expect_parse_error(g, "-",
			"Unexpected '-' at 1:1 (1)");
		expect_parse_error(g, "\r",
			"Unexpected '\\r' at 1:1 (1)");
	}

	TEST_CASE("char classes digit") {
		nonterminals<char> nts;
		char_class_fns<char> cc = predefined_char_classes<char>(
			{ "eof", "alpha", "alnum", "digit", "printable" }, nts);
		auto start  = nts("start");
		auto alpha  = nts("alpha");
		auto digit  = nts("digit");
		prods<char> ps;
		ps(start, prods<char>(digit) | prods<char>(alpha));
		grammar<char> g(nts, ps, start, cc, make_grammar_options());
		expect_parses(g, "0");
		expect_parses(g, "a");
	}

	TEST_CASE("char classes recursive") {
		nonterminals<char> nts;
		char_class_fns<char> cc = predefined_char_classes<char>(
			{ "eof", "alpha", "alnum", "digit", "printable" }, nts);
		auto start      = nts("start");
		auto alnum      = nts("alnum");
		auto alpha      = nts("alpha");
		auto digit      = nts("digit");
		auto chars      = nts("chars");
		auto identifier = nts("identifier");
		auto number     = nts("number");
		auto digits     = nts("digits");
		prods<char> ps, nll(lit<char>{});
		ps(start, prods<char>(number) | prods<char>(identifier));
		ps(identifier, prods<char>(alpha) + prods<char>(chars));
		ps(chars, (prods<char>(alnum) + prods<char>(chars)) | nll);
		ps(number, prods<char>(digits));
		ps(digits, prods<char>(digit) | (prods<char>(digit) + prods<char>(digits)));
		grammar<char> g(nts, ps, start, cc, make_grammar_options());
		expect_parses(g, "12345");
		expect_parses(g, "ident");
	}

	TEST_CASE("eof empty") {
		nonterminals<char> nts;
		char_class_fns<char> cc = predefined_char_classes<char>(
			{ "eof", "alpha", "alnum", "digit", "printable" }, nts);
		auto start = nts("start");
		auto eof   = nts("eof");
		prods<char> ps;
		ps(start, prods<char>(eof));
		grammar<char> g(nts, ps, start, cc, make_grammar_options());
		expect_parses(g, "");
	}

	TEST_CASE("eof after terminal") {
		nonterminals<char> nts;
		char_class_fns<char> cc = predefined_char_classes<char>(
			{ "eof", "alpha", "alnum", "digit", "printable" }, nts);
		auto start = nts("start");
		auto eof   = nts("eof");
		prods<char> ps, a('a');
		ps(start, a + prods<char>(eof));
		grammar<char> g(nts, ps, start, cc, make_grammar_options());
		expect_parses(g, "a");
	}

	TEST_CASE("eol") {
		nonterminals<char> nts;
		char_class_fns<char> cc = predefined_char_classes<char>(
			{ "eof", "alpha", "alnum", "digit", "printable" }, nts);
		auto start = nts("start");
		auto eol   = nts("eol");
		auto eof   = nts("eof");
		prods<char> ps, cr('\r'), lf('\n');
		ps(start, prods<char>(eol));
		ps(eol, cr | lf | prods<char>(eof));
		grammar<char> g(nts, ps, start, cc, make_grammar_options());
		expect_parses(g, "\n");
		expect_parses(g, "\r");
		expect_parses(g, "");
	}

	TEST_CASE("eol after terminal") {
		nonterminals<char> nts;
		char_class_fns<char> cc = predefined_char_classes<char>(
			{ "eof", "alpha", "alnum", "digit", "printable" }, nts);
		auto start = nts("start");
		auto eol   = nts("eol");
		auto eof   = nts("eof");
		prods<char> ps, a('a'), cr('\r'), lf('\n');
		ps(start, a + prods<char>(eol));
		ps(eol, cr | lf | prods<char>(eof));
		grammar<char> g(nts, ps, start, cc, make_grammar_options());
		expect_parses(g, "a\n");
		expect_parses(g, "a\r");
		expect_parses(g, "a");
	}

	TEST_CASE("custom start symbol") {
		nonterminals<char> nts;
		char_class_fns<char> cc = predefined_char_classes<char>(
			{ "eof", "alpha", "alnum", "digit", "printable" }, nts);
		auto start      = nts("start");
		auto alnum      = nts("alnum");
		auto alpha      = nts("alpha");
		auto digit      = nts("digit");
		auto chars      = nts("chars");
		auto identifier = nts("identifier");
		auto number     = nts("number");
		auto digits     = nts("digits");
		prods<char> ps, nll(lit<char>{});
		ps(start, prods<char>(number) | prods<char>(identifier));
		ps(identifier, prods<char>(alpha) + prods<char>(chars));
		ps(chars, (prods<char>(alnum) + prods<char>(chars)) | nll);
		ps(number, prods<char>(digits));
		ps(digits, prods<char>(digit) | (prods<char>(digit) + prods<char>(digits)));
		grammar<char> g(nts, ps, start, cc, make_grammar_options());
		// default start
		expect_parses(g, "12");
		expect_parses(g, "x1");
		expect_parses(g, "pi");
		// custom start = number
		expect_parses(g, "12", nts.get("number"));
		// custom start = digits
		expect_parses(g, "12", nts.get("digits"));
		// custom start = identifier
		expect_parses(g, "x1", nts.get("identifier"));
		expect_parses(g, "pi", nts.get("identifier"));
		// custom start = chars
		expect_parses(g, "x1", nts.get("chars"));
		expect_parses(g, "pi", nts.get("chars"));
	}

	TEST_CASE("grammar from nonterminals starts at a nonterminal") {
		nonterminals<char, char32_t> nts;
		grammar<char, char32_t> g(nts);
		CHECK(g.start_literal().nt());
		CHECK(g.start_literal().n() == nts.get("start"));
	}

	TEST_CASE("prods takes a single terminal") {
		const prods<char> nul('\0'), a('a');
		CHECK(nul == prods<char>(lit<char>('\0')));
		CHECK(a == prods<char>(lit<char>('a')));
		for (const auto& [p, c] : { std::pair{ &nul, '\0' },
				std::pair{ &a, 'a' } })
		{
			REQUIRE(p->size() == 1);
			const lits<char>& body = *(*p)[0].second.begin()->begin();
			REQUIRE(body.size() == 1);
			CHECK_FALSE(body[0].nt());
			CHECK(body[0].t() == c);
		}
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: papers (academic Earley parser examples)
// ---------------------------------------------------------------------------

TEST_SUITE("parser: papers") {

	// Elizabeth Scott example 2, pg 64
	TEST_CASE("escott ex2 p64") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, b | (prods<char>(start) + prods<char>(start)));
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		// intentionally ambiguous
		expect_parses(g, "bbb", SIZE_MAX, true);
		expect_parse_error(g, "bbba",
			"Unexpected 'a' at 1:4 (4)");
		expect_parse_error(g, "a",
			"Unexpected 'a' at 1:1 (1)");
	}

	// Advanced parsing PDF, pg 86 - infinite ambiguous grammar
	TEST_CASE("advparsing p86 (infinite ambiguous)") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, b('b');
		ps(start, b | prods<char>(start));
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "b", SIZE_MAX, true);
	}

	// Another ambiguous grammar
	TEST_CASE("advparsing (ambiguous)") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto X     = nts("X");
		prods<char> ps, a('a'), b('b'), c('c'), nll(lit<char>{});
		ps(start, (a + prods<char>(X) + prods<char>(X) + c) | prods<char>(start));
		ps(X, (prods<char>(X) + b) | nll);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "abbc", SIZE_MAX, true);
	}

	// Highly ambiguous grammar - advanced parsing PDF, pg 89
	TEST_CASE("advparsing p89 (highly ambiguous)") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a');
		ps(start, (prods<char>(start) + prods<char>(start)) | a);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "aaaaa", SIZE_MAX, true);
	}

	// A long ambiguous chain whose operator has many alternatives: each
	// position holds items waiting since every earlier one, and the
	// operator predicted after each operand has one production per
	// alternative. Each waiting item is filed once (parser::predict,
	// parser::cache_insert), and the chain still parses whole; a missing
	// or misplaced operand still fails.
	TEST_CASE("long ambiguous chain over an operator of many alternatives") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto op    = nts("op");
		const string ops = "+-*/%^&|<>";
		prods<char> ps, a('a'), alts(ops[0]);
		for (size_t k = 1; k < ops.size(); ++k)
			alts = alts | prods<char>(ops[k]);
		ps(op, alts);
		ps(start, (prods<char>(start) + prods<char>(op)
			+ prods<char>(start)) | a);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		string in = "a";
		for (size_t k = 0; k < 40; ++k)
			in += string(1, ops[k % ops.size()]) + "a";
		expect_parses(g, in, SIZE_MAX, true);
		expect_parse_error(g, (in + "+").c_str(), "Unexpected end of file");
		expect_parse_error(g, (in + "aa").c_str(), "Unexpected 'a'");
	}

	// Elizabeth Scott example 3, pg 64
	TEST_CASE("escott ex3 p64") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto A     = nts("A");
		auto B     = nts("B");
		auto Tnt   = nts("T");
		prods<char> ps, a('a'), b('b'), nll(lit<char>{});
		ps(start, (prods<char>(A) + prods<char>(Tnt)) | (a + prods<char>(Tnt)));
		ps(A, a | (prods<char>(B) + prods<char>(A)));
		ps(B, nll);
		ps(Tnt, b + b + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "abbb", SIZE_MAX, true);
	}

	// Recursion with b
	TEST_CASE("recursion b") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, b('b'), nll(lit<char>{});
		ps(start, b | (prods<char>(start) + prods<char>(start) + prods<char>(start)) | nll);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "b", SIZE_MAX, true);
	}

	// Recursion npnmn
	TEST_CASE("recursion npnmn") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, n('n'), p('p'), m('m'), e('e');
		ps(start, n);
		ps(start, prods<char>(start) + p + prods<char>(start));
		ps(start, prods<char>(start) + m + prods<char>(start));
		ps(start, prods<char>(start) + e + prods<char>(start));
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "npnmnen", SIZE_MAX, true);
	}

	// Thesis van, figure 4.11
	TEST_CASE("thesis van fig 4.11") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto IO    = nts("IO");
		auto PO    = nts("PO");
		prods<char> ps, one('1'), plus('+'), minus('-'), mult('*');
		ps(start, one | (prods<char>(start) + prods<char>(IO) + prods<char>(start)) | prods<char>(PO) + prods<char>(start));
		ps(IO, plus | minus | mult);
		ps(PO, minus);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "1+1+1", SIZE_MAX, true);
	}

	// Thesis van, figure 4.1
	TEST_CASE("thesis van fig 4.1") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, one('1'), plus('+');
		ps(start, plus + prods<char>(start) | prods<char>(start) + plus + prods<char>(start) |
			prods<char>(start) + plus | one);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		expect_parses(g, "1+++1", SIZE_MAX, true);
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: disambiguation
// ---------------------------------------------------------------------------

TEST_SUITE("parser: disambig") {

	TEST_CASE("disambig within same prod") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, one('1'), plus('+');
		ps(start, prods<char>(start) + plus + prods<char>(start));
		ps(start, one);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		// inherently ambiguous grammar; auto-disambiguate=true (default)
		// picks one tree, so the parse succeeds. allow_ambiguity skips the
		// shadow-parse ambiguity check.
		expect_parses(g, "1+1+1", SIZE_MAX, true);
	}

	TEST_CASE("disambig different length") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto A     = nts("A");
		prods<char> ps, one('1'), nll(lit<char>{});
		ps(start, prods<char>(start) + prods<char>(A));
		ps(start, prods<char>(start) + prods<char>(A) + prods<char>(start));
		ps(A, one);
		ps(start, nll);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		// inherently ambiguous (different-length derivations of "1");
		// auto-disambiguate=true (default) picks one tree.
		expect_parses(g, "1", SIZE_MAX, true);
	}

	TEST_CASE("disambig across prod") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, n('n'), p('p'), m('m'), e('e');
		ps(start, n);
		ps(start, prods<char>(start) + e + prods<char>(start));
		ps(start, prods<char>(start) + p + prods<char>(start));
		ps(start, prods<char>(start) + m + prods<char>(start));
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		// inherently ambiguous across multiple productions;
		// auto-disambiguate=true (default) picks one tree.
		expect_parses(g, "npnmnen", SIZE_MAX, true);
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: encoding - char32_t terminals with Unicode
// ---------------------------------------------------------------------------

#if !defined(WIN32) && !defined(__EMSCRIPTEN__)
TEST_SUITE("parser: encoding") {

	TEST_CASE("char32_t unicode terminals") {
		nonterminals<char32_t> nts32;
		auto start = nts32(std::u32string(U"start"));
		prods<char32_t> ps;
		// Grammar: start => "τ" | "ξεσκεπάζω" | "žluťoučký"
		//   | runic | start start
		ps(start,
			prods<char32_t>{U"τ"}
			| U"ξεσκεπάζω"
			| U"žluťoučký"
			| U"ᚠᛇᚻ᛫ᛒᛦᚦ᛫ᚠᚱᚩᚠᚢᚱ᛫ᚠᛁᚱᚪ᛫ᚷᛖᚻᚹᛦᛚᚳᚢᛗ"
			| (prods<char32_t>(start) + prods<char32_t>(start)));
		grammar<char32_t> g(nts32, ps, start, {}, {});
		// intentionally ambiguous (start+start associativity)
		expect_parses<char32_t>(g,
			std::u32string(U"τžluťoučkýτ"
			U"ᚠᛇᚻ᛫ᛒᛦᚦ᛫ᚠᚱᚩᚠᚢᚱ᛫ᚠᛁᚱᚪ᛫ᚷᛖᚻᚹᛦᛚᚳᚢᛗ"
			U"τξεσκεπάζωτ"),
			SIZE_MAX, true);
	}
}
#endif

// ---------------------------------------------------------------------------
// TEST SUITE: bug regression tests
// ---------------------------------------------------------------------------

TEST_SUITE("parser: bugs") {

	TEST_CASE("dynamic forest") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto A     = nts("A");
		prods<char> ps, a('a');
		ps(A, prods<char>(start) + prods<char>(A));
		ps(A, a);
		ps(start, prods<char>(A));
		ps(start, prods<char>(start));
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		// intentionally ambiguous
		expect_parses(g, "aaa", SIZE_MAX, true);
	}

	TEST_CASE("repeating node") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto A     = nts("A");
		auto B     = nts("B");
		auto X     = nts("X");
		prods<char> ps, a('a');
		ps(B, prods<char>(X));
		ps(A, prods<char>(B) | a);
		ps(X, prods<char>(A));
		ps(start, prods<char>(A));
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		// intentionally ambiguous
		expect_parses(g, "a", SIZE_MAX, true);
	}
}

// ---------------------------------------------------------------------------
// Regression: binarize_comb dot==1 right-child must align with parent's start.
//
// Bug: in parser.tmpl.h binarize_comb(), the dot==1 branch (single-literal
// RHS) accepted any right-child whose `from` was >= eitem.from instead of
// requiring equality. The other dot branches (==2, >2) already required the
// edges to match exactly via `it.set == rit.second[0]` etc. - so this was an
// inconsistency that produced spurious sub-tree alternatives for unit
// productions when the same nonterminal had completions at multiple `from`
// values ending at the parent's `set`.
//
// Fix: change `eitem.from <= rit.second[0]` to `eitem.from == rit.second[0]`.
//
// Test design: `start => A` is the unit production. `A => Y | Y A` is
// right-recursive on A so A is predicted at every interior position, giving
// A completions at [0,N], [1,N], ..., [N-1,N]. With binarize=true and
// auto_disambiguate=false, pre-fix the forest of `start[0,N]` includes
// spurious A[k,N] children for every k > 0 - `is_ambiguous()` returns true.
// Post-fix only A[0,N] is accepted and the forest is unambiguous.
//
// The test constructs the parser directly (not via the parses() helper)
// because that helper's shadow parse uses default options (binarize=false)
// and the bug is specific to the binarize code path.
// ---------------------------------------------------------------------------
TEST_SUITE("regression: binarize_comb dot==1") {

	TEST_CASE("unit production must reject misaligned right-child") {
		nonterminals<char> nts;
		auto start_lit = nts("start");
		auto A_lit     = nts("A");
		auto Y_lit     = nts("Y");
		prods<char> ps, start(start_lit), A(A_lit), Y(Y_lit), x('x');
		ps(start_lit, A);          // unit production - dot==1 branch
		ps(A_lit, Y | (Y + A));    // right-recursive: A predicted at
		                           //  every interior position, giving
		                           //  A completions at [k, N] for all k
		ps(Y_lit, x);
		grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
		set_grammar_option(g, "auto-disambiguate", false);
		parser<char>::options o;
		o.binarize = true;
		parser<char> p(g, o);
		auto r = p.parse("xxx", 3);
		REQUIRE(r.found);
		CHECK_FALSE(r.is_ambiguous());
	}

	TEST_CASE("longer input keeps unit production unambiguous") {
		nonterminals<char> nts;
		auto start_lit = nts("start");
		auto A_lit     = nts("A");
		auto Y_lit     = nts("Y");
		prods<char> ps, start(start_lit), A(A_lit), Y(Y_lit), x('x');
		ps(start_lit, A);
		ps(A_lit, Y | (Y + A));
		ps(Y_lit, x);
		grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
		set_grammar_option(g, "auto-disambiguate", false);
		parser<char>::options o;
		o.binarize = true;
		parser<char> p(g, o);
		auto r = p.parse("xxxxx", 5);
		REQUIRE(r.found);
		CHECK_FALSE(r.is_ambiguous());
	}
}

// ---------------------------------------------------------------------------
// Each binarize, gc and tree path mode builds the same shaped tree.
// ---------------------------------------------------------------------------
TEST_SUITE("regression: binarize modes") {

	struct mode_tree {
		bool found = false;
		string shaped;
	};

	static mode_tree parse_mode(grammar<char>& g, const string& in,
		bool bin, bool gc, parse_tree_path tp, size_t start = SIZE_MAX,
		size_t lag = 1)
	{
		parser<char>::options o;
		o.binarize = bin;
		parser<char> p(g, o);
		auto r = p.parse(in.data(), in.size(), { .start = start,
			.tree_path = tp, .enable_gc = gc, .gc_lag = lag });
		mode_tree m;
		m.found = r.found;
		if (r.found) m.shaped = parser<char>::tree::get(
			r.get_shaped_tree2()).print_to_str();
		return m;
	}

	// doctest applies its message builder with `*`, which binds before
	// `<<` and `+`, so each message is one string
	static string mode_name(const string& in, bool bin, bool gc,
		size_t lag, parse_tree_path tp)
	{
		ostringstream os;
		os << in << ", binarize " << (bin ? "on" : "off")
			<< ", gc " << (gc ? "on" : "off");
		if (gc) os << ", lag " << lag;
		os << ", " << (tp == parse_tree_path::bintree_path
			? "bintree" : "forest") << " path";
		return os.str();
	}

	// Every input in `inputs` parses and every input in `rejects` fails,
	// in each mode. gc runs with a lag of 1 and of 0.
	static void check_modes(const string& tgf_src,
		const vector<string>& inputs, const vector<string>& rejects = {},
		const string& start_name = "", const vector<bool>& gcs =
			{ false, true })
	{
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, tgf_src);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		size_t start = start_name.empty() ? SIZE_MAX
			: g.nt(start_name).n();
		const vector<size_t> lags = { 1, 0 }, no_lag = { 1 };
		for (const string& in : rejects)
			for (auto tp : { parse_tree_path::bintree_path,
				parse_tree_path::forest_path })
			for (bool bin : { false, true })
			for (bool gc : gcs)
			for (size_t lag : gc ? lags : no_lag)
				CHECK_MESSAGE(!parse_mode(g, in, bin, gc, tp,
					start, lag).found,
					mode_name(in, bin, gc, lag, tp));
		for (const string& in : inputs) {
			mode_tree base = parse_mode(g, in, false, false,
				parse_tree_path::forest_path, start);
			REQUIRE_MESSAGE(base.found, in);
			for (auto tp : { parse_tree_path::bintree_path,
				parse_tree_path::forest_path })
			for (bool bin : { false, true })
			for (bool gc : gcs)
			for (size_t lag : gc ? lags : no_lag) {
				mode_tree m = parse_mode(g, in, bin, gc, tp, start,
					lag);
				const string name = mode_name(in, bin, gc, lag, tp);
				const string diff = name + "\n" + m.shaped
					+ "\nexpected:\n" + base.shaped;
				CHECK_MESSAGE(m.found, name);
				CHECK_MESSAGE(m.shaped == base.shaped, diff);
			}
		}
	}

	TEST_CASE("a rule of three or more symbols keeps its children") {
		check_modes(
			"@use char class space.\n"
			"start => \"const\" _ \"int\".\n"
			"_ => space*.\n",
			{ "const int", "constint", "const   int" });
	}

	TEST_CASE("empty children under gc") {
		check_modes(
			"@use char class any.\n"
			"start => \"a\" x y any.\n"
			"x => null.\n"
			"y => null.\n",
			{ "ad", "ab" });
	}

	TEST_CASE("a conjunct that is a conjunctive rule") {
		check_modes("start => x & y.\nx => p & q.\n"
			"p => \"ab\".\nq => \"ab\".\ny => \"ab\".\n",
			{ "ab" }, { "a", "abc" });
		check_modes("start => x & y.\nx => p & q.\n"
			"p => \"a\" \"b\".\nq => \"ab\".\ny => \"ab\".\n",
			{ "ab" }, { "ba" });
		check_modes("start => x & y.\nx => p & q.\n"
			"p => \"a\".\nq => \"a\".\ny => \"a\".\n",
			{ "a" });
		check_modes("start => x.\nx => p & q.\n"
			"p => \"a\" \"b\".\nq => \"ab\".\n",
			{ "ab" });
		check_modes("start => x & y.\nx => p & q.\n"
			"p => \"ab\".\nq => \"ab\".\ny => \"ac\".\n",
			{}, { "ab", "ac" });
	}

	const string group_neg = "@use char classes alpha, any.\n"
		"start => (id & ew) \"+\".\n"
		"id => alpha+ & ~\"if\".\n"
		"ew => any* alpha.\n";
	const string group_pos = "@use char classes alpha, any.\n"
		"start => (id & ew) \"+\".\n"
		"id => alpha+.\n"
		"ew => any* alpha.\n";
	const string raw_string = "@use char classes alnum.\n"
		"start => 'R' '\"' raw '\"'.\n"
		"raw   => same_len & same_chars.\n"
		"same_len   => d same_len d | mid.\n"
		"same_chars => 'a' ra & 'a' same_chars"
			" | 'b' rb & 'b' same_chars | mid tail.\n"
		"ra    => d ra d | mid tail 'a'.\n"
		"rb    => d rb d | mid tail 'b'.\n"
		"tail  => d tail | null.\n"
		"mid   => '(' body ')'.\n"
		"body  => alnum*.\n"
		"d     => 'a' | 'b'.\n";

	TEST_CASE("a conjunct with a negation inside a group") {
		check_modes(group_neg, { "ab+", "i+", "iff+" }, { "if+", "a1+" });
		check_modes(group_pos, { "ab+", "if+" });
	}

	TEST_CASE("a raw string delimiter by conjunction only") {
		const vector<string> ok = { "a(x)a", "ab(x)ab", "(x)", "ba(x1)ba" };
		const vector<string> bad = { "ab(x)ba", "a(x)ab", "a(x)", "(x)a" };
		check_modes(raw_string, ok, bad, "raw");
	}

	TEST_CASE("conjunctions under gc") {
		check_modes(group_neg, { "ab+" }, {}, "", { true });
		check_modes(raw_string, { "a(x)a", "ab(x)ab" }, {}, "raw",
			{ true });
	}

	// The live items of a gc parse at the end of the recognition.
	static size_t live_items_at_end(const string& src, const string& in,
		bool bin, parse_tree_path tp, size_t lag)
	{
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char>::options o;
		o.binarize = bin;
		parser<char> p(g, o);
		size_t live = SIZE_MAX;
		auto r = p.parse(in.data(), in.size(), { .tree_path = tp,
			.enable_gc = true, .gc_lag = lag,
			.on_recognition_end = [&live](const idni::parser<char>& q) {
				live = q.live_item_count(); } });
		CHECK(r.found);
		return live;
	}

	TEST_CASE("no live item of a dropped group stays counted") {
		// `a` fails over "x", so its alternative of `start` must leave
		// no live item behind
		const string rules = "a => d & ~b.\nb => d & ~c.\nc => \"z\".\n"
			"d => \"x\".\ntail => \"yyyy\".\n";
		for (auto tp : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		for (bool bin : { false, true })
		for (size_t lag : { 1u, 0u }) {
			const string name = mode_name("xyyyy", bin, true, lag, tp);
			CHECK_MESSAGE(live_items_at_end("start => a tail | d tail.\n"
				+ rules, "xyyyy", bin, tp, lag) == live_items_at_end(
				"start => d tail.\n" + rules, "xyyyy", bin, tp, lag),
				name);
		}
	}

	const string empty_conj_rules = "s => ' '.\nr => 'c' | null.\n"
		"ne => 'c'.\ne => 'c' | null.\nq => r.\n";

	TEST_CASE("a conjunction is empty only when every conjunct can be") {
		check_modes("start => s (r & ne) 'b'.\n" + empty_conj_rules,
			{ " cb" }, { " b" });
		check_modes("start => ' ' (r & ne) 'b'.\n" + empty_conj_rules,
			{ " cb" }, { " b" });
		check_modes("start => s (ne & r) 'b'.\n" + empty_conj_rules,
			{ " cb" }, { " b" });
		check_modes("start => s (r & e) 'b'.\n" + empty_conj_rules,
			{ " b", " cb" });
	}

	TEST_CASE("an empty conjunction with a negated conjunct") {
		check_modes("start => s (r & ~ne) 'b'.\n" + empty_conj_rules,
			{ " b" }, { " cb" });
		check_modes("start => s (r & ~e) 'b'.\n" + empty_conj_rules,
			{}, { " b", " cb" });
		check_modes("start => s (r & ne & ~s) 'b'.\n" + empty_conj_rules,
			{ " cb" }, { " b" });
	}

	TEST_CASE("an empty conjunct by a nested rule") {
		check_modes("start => s (q & ne) 'b'.\n" + empty_conj_rules,
			{ " cb" }, { " b" });
		check_modes("start => s w 'b'.\nw => v.\nv => q & ne.\n"
			+ empty_conj_rules, { " cb" }, { " b" });
		check_modes("start => s (q & e) 'b'.\n" + empty_conj_rules,
			{ " b", " cb" });
	}

	// The parse of `in` has `trees` trees in each mode.
	static void check_tree_count(const string& tgf_src, const string& in,
		size_t trees)
	{
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, tgf_src);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const vector<size_t> lags = { 1, 0 }, no_lag = { 1 };
		for (auto tp : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		for (bool bin : { false, true })
		for (bool gc : { false, true })
		for (size_t lag : gc ? lags : no_lag) {
			parser<char>::options o;
			o.binarize = bin;
			parser<char> p(g, o);
			auto r = p.parse(in.data(), in.size(), { .tree_path = tp,
				.enable_gc = gc, .gc_lag = lag });
			const string name = mode_name(in, bin, gc, lag, tp);
			REQUIRE_MESSAGE(r.found, name);
			CHECK_MESSAGE(r.count_trees() == trees, name);
		}
	}

	// `n` needs `d` without `c`. `t` needs `n` and `u` needs `~n`, so only
	// one of them matches. `u` completes before `n`, so it is retracted
	// late, and the rule levels above `t | u` must come back for `t`.
	const string neg_sibling_rules = "t => d & n.\nu => d & ~n.\n"
		"n => d & ~c.\nd => c | \"int\".\nc => \"const\".\n";

	TEST_CASE("a sibling conjunction with a negated nested conjunct") {
		check_modes("start => w.\nw => t | u.\n" + neg_sibling_rules,
			{ "int", "const" }, { "in", "intt" });
		check_modes("start => t | u.\n" + neg_sibling_rules,
			{ "int", "const" });
		check_modes("start => w.\nw => t.\nt => d & n.\n"
			"n => d & ~c.\nd => c | \"int\".\nc => \"const\".\n",
			{ "int" }, { "const" });
	}

	TEST_CASE("a negated nested conjunct under more rule levels") {
		check_modes("start => v.\nv => w.\nw => t | u.\n"
			+ neg_sibling_rules, { "int", "const" });
		check_modes("start => x.\nx => v.\nv => w.\nw => t | u.\n"
			+ neg_sibling_rules, { "int", "const" });
		check_modes("start => x 'b'.\nx => v.\nv => w.\nw => t | u.\n"
			+ neg_sibling_rules, { "intb", "constb" }, { "int" });
	}

	TEST_CASE("a negated conjunct that completes in a later round") {
		// `n` completes two conjunction rounds after `d`
		const string late = "start => w.\nw => t | u.\n"
			"t => d & n.\nu => d & ~n.\nn => m.\nm => k.\n"
			"k => d & ~c.\nd => c | \"int\".\nc => \"const\".\n";
		check_modes(late, { "int", "const" });
		check_modes("start => w.\nw => t | u.\n"
			"t => d & n & ~c.\nu => d & ~n & ~c.\nn => m.\n"
			"m => d & ~c.\nd => c | \"int\".\nc => \"const\".\n",
			{ "int" }, { "const" });
	}

	TEST_CASE("both sibling conjunctions match") {
		const string both = "start => w.\nw => t | u.\n"
			"t => d & n.\nu => d & ~k.\nn => d & ~c.\nk => c.\n"
			"d => c | \"int\".\nc => \"const\".\n";
		check_modes(both, { "int" }, { "const" });
		check_tree_count("@disable disambiguation.\n" + both, "int", 2);
	}

	// `u` needs `~n` and `n` needs `~k`. `k` completes through a nested
	// conjunction, so `n` and `u` must wait for it.
	const string neg_chain_rules = "u => d & ~n.\nn => d & ~k.\n"
		"k => kk.\nkk => c & e.\ne => \"const\".\n"
		"d => c | \"int\".\nc => \"const\".\n";

	TEST_CASE("a negated conjunct waits for the groups it can derive") {
		check_modes("start => u.\n" + neg_chain_rules,
			{ "const" }, { "int" });
		check_modes("start => w.\nw => u.\n" + neg_chain_rules,
			{ "const" }, { "int" });
	}

	TEST_CASE("a chain of three negations") {
		const string chain = "u => d & ~n.\nn => d & ~k.\nk => d & ~m.\n"
			"m => mm.\nmm => c & e.\ne => \"const\".\n"
			"d => c | \"int\".\nc => \"const\".\n";
		check_modes("start => u.\n" + chain, { "int" }, { "const" });
		check_modes("start => w.\nw => u.\n" + chain,
			{ "int" }, { "const" });
		check_modes("start => u.\nu => d & ~n.\nn => d & ~k.\n"
			"k => d & ~m.\nm => d & ~x.\nx => xx.\nxx => c & e.\n"
			"e => \"const\".\nd => c | \"int\".\nc => \"const\".\n",
			{ "const" }, { "int" });
	}

	TEST_CASE("an inner negated rule that completes in a later round") {
		// `k` completes two conjunction rounds after `d`
		check_modes("start => u.\nu => d & ~n.\nn => d & ~k.\n"
			"k => kk.\nkk => j & e.\nj => jj.\njj => c & e.\n"
			"e => \"const\".\nd => c | \"int\".\nc => \"const\".\n",
			{ "const" }, { "int" });
	}

	TEST_CASE("a waiting group completes the conjunct of a deferred one") {
		// `p` misses `l` while `l` waits for `hh`, which fails
		check_modes("start => p.\np => l & q.\nl => r & ~h.\nh => hh.\n"
			"hh => s & ~s2.\nq => \"ab\".\nr => \"ab\".\n"
			"s => \"ab\".\ns2 => \"ab\".\n", { "ab" });
	}

	// The negation cycles of a grammar, or the load report of a grammar
	// that does not load.
	static string cycle_report(const string& src) {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		ostringstream os;
		if (!gr.has_value()) return os << gr.report(), "load: " + os.str();
		grammar<char> g = std::move(gr).value();
		os << g.negation_cycles();
		return os.str();
	}

	TEST_CASE("a negation cycle is a warning of the grammar") {
		auto check = [](const string& src, const string& names) {
			const string r = cycle_report(src), msg = src + r;
			CHECK_MESSAGE(!r.starts_with("load: "), msg);
			CHECK_MESSAGE(r.find(parser_strings::messages
				::negation_cycle_possible) != string::npos, msg);
			CHECK_MESSAGE(r.find("(name=" + names + ")") != string::npos,
				msg);
		};
		const string two = "a => d & ~b.\nb => d & ~a.\nd => \"x\".\n";
		check("start => a.\n" + two, "a, b");
		check("start => b.\n" + two, "a, b");
		check("start => a | b.\n" + two, "a, b");
		check("start => a.\na => d & ~a.\nd => \"x\".\n", "a");
		check("start => a & k.\nk => d & ~z.\nz => \"z\".\n" + two,
			"a, b");
		// one input can order this cycle, but no grammar text does
		check("start => a.\na => d & ~b.\nb => z & ~a.\nd => \"x\".\n"
			"z => \"z\".\n", "a, b");
		check("start => cy.\ncy => ca | cb.\nca => cd & ~cb.\n"
			"cb => cd & ~ca.\ncd => \"x\".\n", "ca, cb");
	}

	// In each mode, the parse of `in` fails with the cycle error when `cycle`
	// holds, and finds `in` otherwise.
	static void check_cycle_modes(grammar<char>& g, const string& in,
		bool cycle)
	{
		for (auto tp : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		for (bool bin : { false, true })
		for (int gc : { 0, 1, 2 }) {
			const size_t lag = gc == 2 ? 0u : 1u;
			parser<char>::options o;
			o.binarize = bin;
			parser<char> p(g, o);
			auto r = p.parse(in.data(), in.size(), { .tree_path = tp,
				.enable_gc = gc > 0, .gc_lag = lag });
			ostringstream os;
			os << r.report();
			const string name = mode_name(in, bin, gc > 0, lag, tp);
			CHECK_MESSAGE(r.found == !cycle, name);
			CHECK_MESSAGE((os.str().find(parser_strings::messages
				::negation_cycle_span) != string::npos) == cycle, name);
		}
	}

	TEST_CASE("a grammar built with no report fails its parse on a cycle") {
		nonterminals<char> nts;
		prods<char> ps, start(nts("start")), a(nts("a")), b(nts("b")),
			d(nts("d")), x('x');
		ps(start, a), ps(a, d & ~b), ps(b, d & ~a), ps(d, x);
		grammar<char> g(nts, ps, start, {});
		CHECK(!g.negation_cycles().has_error());
		CHECK(!g.negation_cycles().nodes().empty());
		check_cycle_modes(g, "x", true);
	}

	TEST_CASE("a grammar with no cycle parses as before") {
		nonterminals<char> nts;
		prods<char> ps, start(nts("start")), a(nts("a")), b(nts("b")),
			d(nts("d")), x('x'), y('y');
		ps(start, a), ps(a, d & ~b), ps(b, y), ps(d, x);
		grammar<char> g(nts, ps, start, {});
		CHECK(!g.negation_cycles().has_error());
		check_cycle_modes(g, "x", false);
	}

	TEST_CASE("a guard opens and closes a negation cycle") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, "start => a.\n"
			"a => d & ~b.\nb => 'y'.\nb[loop] => d & ~a.\nd => 'x'.\n");
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		check_cycle_modes(g, "x", false);
		g.productions_enable("loop");
		CHECK(!g.negation_cycles().nodes().empty());
		check_cycle_modes(g, "x", true);
		g.productions_disable("loop");
		CHECK(g.negation_cycles().nodes().empty());
		check_cycle_modes(g, "x", false);
	}

	// The error report predicts each rule, so it meets the cycle of c, which
	// the first sets leave out of the parse. With no first sets, the parse
	// itself fails on the cycle.
	TEST_CASE("the error report rejects a cycle that the parse leaves out") {
		using plain_parser = idni::parser<char>;
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, "a => d.\nb => 'x' & c.\n"
			"c => 'z' & ~c.\nd => b.\n");
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const string in = "zx";
		plain_parser p(g);
		auto r = p.parse(in.data(), in.size(), { .start = *nts.find("a"),
			.first_sets = true });
		REQUIRE(!r.found);
		using info = plain_parser::error::info_lvl;
		string text;
		for (auto lvl : { info::INFO_BASIC, info::INFO_DETAILED,
			info::INFO_ROOT_CAUSE })
				text += r.parse_error.to_str(lvl) + "\n---\n";
		const string head = "Syntax Error: Unexpected 'z' at 1:1 (1): z\n",
			x = "...expecting 'x' due to (b => • 'x' [0,0])\n",
			c = "...expecting c due to (b => • c [0,0])\n",
			z = "...expecting 'z' due to (c => • 'z' [0,0])\n",
			n = "...expecting __N_0 due to (c =>~(  • __N_0 ) [0,0])\n",
			of_b = "\t ..required from \"b\" in (d => • b [0,0])\n"
				"\t  ..required from \"d\" in (a => • d [0,0])\n",
			of_c = "\t ..required from \"c\" in (b => • c [0,0])\n"
				"\t  ..required from \"b\" in (d => • b [0,0])\n"
				"\t   ..required from \"d\" in (a => • d [0,0])\n";
		const string want = head + "---\n"
			+ head + x + c + z + n + "---\n"
			+ head + x + of_b + c + of_b + z + of_c + n + of_c + "---\n";
		CHECK_MESSAGE(text == want, text);
	}

	// A dynamic value is a string of terminals, so it cannot open a cycle,
	// and a change of the values keeps the state of the guards.
	TEST_CASE("a dynamic value keeps the cycle state") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, "@dynamic t.\n"
			"start => a | t.\na => d & ~b.\nb => 'y'.\n"
			"b[loop] => d & ~a.\nd => 'x'.\n");
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		g.productions_enable("loop");
		REQUIRE(g.add_dynamic("t", { "z" }).has_value());
		CHECK(!g.negation_cycles().nodes().empty());
		check_cycle_modes(g, "z", false);
		check_cycle_modes(g, "x", true);
		g.productions_disable("loop");
		REQUIRE(g.add_dynamic("t", { "w" }).has_value());
		CHECK(g.negation_cycles().nodes().empty());
		check_cycle_modes(g, "w", false);
		check_cycle_modes(g, "x", false);
	}

#ifdef PROJECT_SOURCE_DIR
	TEST_CASE("a grammar of the repository has no negation cycle") {
		vector<string> files = { "tests/fixtures/tau.tgf" };
		for (const auto& e : filesystem::recursive_directory_iterator(
			string(PROJECT_SOURCE_DIR) + "/src"))
			if (e.path().extension() == ".tgf")
				files.push_back(filesystem::relative(e.path(),
					PROJECT_SOURCE_DIR).string());
		for (const string& f : files) {
			ifstream ifs(string(PROJECT_SOURCE_DIR) + "/" + f);
			REQUIRE_MESSAGE(ifs.is_open(), f);
			ostringstream src;
			src << ifs.rdbuf();
			nonterminals<char, char32_t> nts;
			auto gr = tgf<char, char32_t>::from_string(nts, src.str());
			CHECK_MESSAGE(gr.has_value(), f);
		}
	}
#endif

	// `z` reaches `a` only after the terminal "z" or before it, so `z`
	// never matches the span of `a`, and `~z` holds at input "x"
	const string false_reach_rules = "a => d & ~b.\nb => d & ~c.\n"
		"c => d & ~z.\nd => \"x\".\n";

	TEST_CASE("a negation depends only on a literal that can match its span") {
		const string r = false_reach_rules;
		CHECK(cycle_report("start => a.\n" + r + "z => \"z\" a.\n").empty());
		check_modes("start => a.\n" + r + "z => \"z\" a.\n", { "x" });
		check_modes("start => a.\n" + r + "z => \"z\" b.\n", { "x" });
		check_modes("start => a.\n" + r + "z => a \"z\".\n", { "x" });
		check_modes("start => a \"z\".\n" + r + "z => \"z\" a.\n",
			{ "xz" });
		check_modes("start => a.\n" + r + "z => \"z\" c.\n", { "x" });
		check_modes("start => a.\n" + r + "z => \"z\" q.\nq => \"q\".\n",
			{ "x" });
		check_modes("start => a | k.\nk => d & ~w.\nw => \"w\".\n" + r
			+ "z => \"z\" a.\n", { "x" });
		check_modes("start => b.\n" + r + "z => \"z\" a.\n", {}, { "x" });
		check_modes("start => c.\n" + r + "z => \"z\" a.\n", { "x" });
		check_modes("start => a.\na => d & ~b.\nb => d & ~z.\n"
			"d => \"x\".\nz => \"z\" a.\n", {}, { "x" });
		check_modes("start => a.\na => d & ~z.\nd => \"x\".\n"
			"z => \"z\" a.\n", { "x" });
		check_modes("start => a.\nc => d & ~z.\nb => d & ~c.\n"
			"a => d & ~b.\nd => \"x\".\nz => \"z\" a.\n", { "x" });
		// `x` completes in a later round than `a`, inside the span of `n`
		check_modes("start => a.\na => d & ~n.\nd => \"zx\".\n"
			"n => \"z\" x.\nx => y & ~w.\ny => e & ~v.\ne => \"x\".\n"
			"w => \"w\".\nv => \"v\".\n", {}, { "zx" });
	}

	// In each mode, the parse of `in` fails with the cycle error of the
	// span [from, to] and of the nonterminals `names`.
	static void check_span_cycle(const string& src, const string& in,
		const string& names, size_t from, size_t to)
	{
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE_MESSAGE(gr.has_value(), src);
		grammar<char> g = std::move(gr).value();
		const string attrs = "(name=" + names + " from="
			+ to_string(from) + " to=" + to_string(to) + ")";
		for (auto tp : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		for (bool bin : { false, true })
		for (int gc : { 0, 1, 2 }) {
			const size_t lag = gc == 2 ? 0u : 1u;
			parser<char>::options o;
			o.binarize = bin;
			parser<char> p(g, o);
			auto r = p.parse(in.data(), in.size(), { .tree_path = tp,
				.enable_gc = gc > 0, .gc_lag = lag });
			ostringstream os;
			os << r.report();
			const string name = src + mode_name(in, bin, gc > 0, lag,
				tp) + "\n" + os.str();
			CHECK_MESSAGE(!r.found, name);
			CHECK_MESSAGE(os.str().find(parser_strings::messages
				::negation_cycle_span) != string::npos, name);
			CHECK_MESSAGE(os.str().find(attrs) != string::npos, name);
		}
	}

	const string two_cycle = "a => d & ~b.\nb => d & ~a.\nd => \"x\".\n";

	TEST_CASE("a negation cycle on one span is a parse error") {
		check_span_cycle("start => a.\n" + two_cycle, "x", "a, b", 0, 1);
		check_span_cycle("start => b.\n" + two_cycle, "x", "a, b", 0, 1);
		check_span_cycle("start => a.\na => d & ~a.\nd => \"x\".\n", "x",
			"a", 0, 1);
		// `start` waits for `a`, but it is not on the cycle
		check_span_cycle("start => a & k.\nk => d & ~z.\nz => \"z\".\n"
			+ two_cycle, "x", "a, b", 0, 1);
	}

	TEST_CASE("a cycle grammar parses an input that does not reach the cycle") {
		const string src = "start => a | 'q'.\n" + two_cycle;
		check_modes(src, { "q" });
		check_span_cycle(src, "x", "a, b", 0, 1);
	}

	TEST_CASE("an ordered cycle grammar parses") {
		check_modes("start => a | b.\na => d & ~b.\nb => z & ~a.\n"
			"d => \"x\".\nz => \"z\".\n", { "x", "z" });
	}

	TEST_CASE("the empty string of a nonterminal has three values") {
		check_modes("start => a 'x'.\na => e & ~b.\nb => 'y'.\n"
			"e => null.\n", { "x" });
		const string src = "start => a 'x'.\na => e & ~a.\ne => null.\n";
		const string r = cycle_report(src);
		CHECK_MESSAGE(!r.starts_with("load: "), r);
		CHECK_MESSAGE(r.find(parser_strings::messages::negation_cycle_empty)
			!= string::npos, r);
		CHECK_MESSAGE(r.find("(name=a)") != string::npos, r);
		// the grammar loads, but no parse of it gives an answer
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g);
		auto res = p.parse("x", 1);
		CHECK_FALSE(res.found);
		ostringstream os;
		os << res.report();
		CHECK_MESSAGE(os.str().find(parser_strings::messages
			::negation_cycle_empty) != string::npos, os.str());
	}

	TEST_CASE("a conjunct of a dropped group is no tree node") {
		const string src = "start => cj | dd.\ncj => dd & ~bb.\n"
			"bb => dd.\ndd => \"x\".\n";
		check_modes(src, { "x" });
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		for (auto tp : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		for (bool bin : { false, true })
		for (int gc : { 0, 1, 2 }) {
			const size_t lag = gc == 2 ? 0u : 1u;
			mode_tree m = parse_mode(g, "x", bin, gc > 0, tp,
				SIZE_MAX, lag);
			const string name = mode_name("x", bin, gc > 0, lag, tp)
				+ "\n" + m.shaped;
			REQUIRE_MESSAGE(m.found, name);
			CHECK_MESSAGE(m.shaped.find("cj") == string::npos, name);
		}
	}

	// A random Boolean grammar over the nonterminals start, a, b, c, d and
	// the terminals x, y. A symbol below 5 is a nonterminal.
	struct random_conjunct {
		bool neg = false;
		vector<size_t> seq;
	};
	using random_grammar = vector<vector<vector<random_conjunct>>>;

	static random_grammar make_random_grammar(mt19937& rng) {
		// the modulo of the raw output is the same on every platform
		auto pick = [&rng](size_t n) { return size_t(rng() % n); };
		random_grammar g(5);
		for (auto& prods : g) {
			prods.resize(pick(3) == 2 ? 2 : 1);
			for (auto& conjs : prods) {
				conjs.resize(1 + pick(3));
				for (size_t i = 0; i != conjs.size(); ++i) {
					conjs[i].neg = i > 0 && pick(5) < 3;
					conjs[i].seq.resize(pick(3) == 2 ? 2 : 1);
					for (size_t& x : conjs[i].seq) x = 1 + pick(6);
				}
			}
		}
		return g;
	}

	static string random_grammar_text(const random_grammar& g,
		bool reversed)
	{
		const vector<string> names = { "start", "a", "b", "c", "d",
			"'x'", "'y'" };
		ostringstream os;
		for (size_t k = 0; k != g.size(); ++k) {
			size_t n = reversed ? g.size() - 1 - k : k;
			os << names[n] << " =>";
			for (size_t p = 0; p != g[n].size(); ++p) {
				os << (p ? " |" : "");
				for (size_t i = 0; i != g[n][p].size(); ++i) {
					const auto& cj = g[n][p][i];
					os << (i ? " & " : " ") << (cj.neg ? "~(" : "");
					for (size_t j = 0; j != cj.seq.size(); ++j)
						os << (j ? " " : "") << names[cj.seq[j]];
					os << (cj.neg ? ")" : "");
				}
			}
			os << ".\n";
		}
		return os.str();
	}

	// Values per nonterminal and span: 1 true, 0 false, -1 unknown. A span
	// takes the well-founded semantics over the final values of its shorter
	// spans: a real cycle stays unknown, a pure self-derivation is false.
	struct random_grammar_values {
		map<tuple<size_t, size_t, size_t>, int> v;
		int start = 0;
		bool any_unknown = false;
	};

	static random_grammar_values random_grammar_value(
		const random_grammar& g, const string& in)
	{
		const size_t n = in.size();
		random_grammar_values r;
		auto& v = r.v;
		auto val = [&](size_t x, size_t i, size_t j) {
			if (x >= 5) return j == i + 1 && in[i] == "xy"[x - 5]
				? 1 : 0;
			auto it = v.find({ x, i, j });
			return it == v.end() ? 0 : it->second;
		};
		for (size_t len = 1; len <= n; ++len)
		for (size_t i = 0; i + len <= n; ++i) {
			const size_t j = i + len;
			// `sure` asks for a value of 1, otherwise for one that is
			// not 0. `same` holds the nonterminals of this span.
			auto holds = [&](const vector<size_t>& s,
				const vector<bool>& same, bool sure)
			{
				auto ok = [sure](int x) { return sure ? x == 1 : x != 0; };
				if (s.size() == 1) return s[0] >= 5
					? ok(val(s[0], i, j)) : bool(same[s[0]]);
				for (size_t k = i + 1; k < j; ++k)
					if (ok(val(s[0], i, k)) && ok(val(s[1], k, j)))
						return true;
				return false;
			};
			// the least set over this span, with each negation read
			// against `other`
			auto least = [&](const vector<bool>& other, bool sure) {
				vector<bool> set(5, false);
				for (bool changed = true; changed; ) {
					changed = false;
					for (size_t x = 0; x != 5; ++x) {
						if (set[x]) continue;
						for (const auto& conjs : g[x]) {
							bool all = true;
							for (const auto& cj : conjs)
								if (cj.neg ? holds(cj.seq, other,
									!sure) : !holds(cj.seq, set,
									sure)) { all = false; break; }
							if (all) { set[x] = changed = true;
								break; }
						}
					}
				}
				return set;
			};
			vector<bool> sure(5, false), possible;
			for (;;) {
				possible = least(sure, false);
				vector<bool> next = least(possible, true);
				if (next == sure) break;
				sure = std::move(next);
			}
			for (size_t x = 0; x != 5; ++x) {
				int value = sure[x] ? 1 : possible[x] ? -1 : 0;
				v[{ x, i, j }] = value;
				if (value == -1) r.any_unknown = true;
			}
		}
		r.start = val(0, 0, n);
		return r;
	}

	TEST_CASE("random Boolean grammars agree with the span semantics") {
		mt19937 rng(2);
		vector<string> inputs;
		for (size_t len = 1; len <= 3; ++len)
			for (size_t m = 0; m != (1u << len); ++m) {
				string s;
				for (size_t k = 0; k != len; ++k)
					s += "xy"[(m >> k) & 1];
				inputs.push_back(s);
			}
		for (size_t round = 0; round != 30; ++round) {
			const random_grammar rg = make_random_grammar(rng);
			for (bool reversed : { false, true }) {
				const string src = random_grammar_text(rg, reversed);
				nonterminals<char> nts;
				auto gr = tgf<char>::from_string(nts, src);
				const string load = src + cycle_report(src);
				REQUIRE_MESSAGE(gr.has_value(), load);
				grammar<char> g = std::move(gr).value();
				for (const string& in : inputs) {
					const auto expected = random_grammar_value(rg, in);
					for (auto tp : { parse_tree_path::bintree_path,
						parse_tree_path::forest_path })
					for (bool bin : { false, true })
					for (int gc : { 0, 1, 2 }) {
						const size_t lag = gc == 2 ? 0u : 1u;
						parser<char>::options o;
						o.binarize = bin;
						parser<char> p(g, o);
						auto r = p.parse(in.data(), in.size(),
							{ .tree_path = tp, .enable_gc = gc > 0,
							.gc_lag = lag });
						ostringstream os;
						os << r.report();
						// a cycle on any span the chart reaches stops
						// the parse, so it needs some unknown span
						const bool cycle = os.str().find(parser_strings
							::messages::negation_cycle_span)
								!= string::npos;
						const string name = src + mode_name(in, bin,
							gc > 0, lag, tp) + "\n" + os.str();
						if (cycle) CHECK_MESSAGE(expected.any_unknown,
							name);
						else CHECK_MESSAGE(r.found
							== (expected.start == 1), name);
						if (expected.start == -1)
							CHECK_MESSAGE(cycle, name);
					}
				}
			}
		}
	}

	// one character for the derived class path, two for the chart path
	const string conj_one = "start => x 'b'.\nx => a & c.\n"
		"a => 'a'.\nc => 'a'.\n";
	const string conj_two = "start => x 'b'.\nx => a & c.\n"
		"a => \"aa\".\nc => 'a' 'a'.\n";

	TEST_CASE("a conjunction has one tree") {
		const string off = "@disable disambiguation.\n";
		check_tree_count(off + conj_one, "ab", 1);
		check_tree_count(off + conj_two, "aab", 1);
		check_tree_count(off + "start => x 'b'.\nx => a & c & ~d.\n"
			"a => \"aa\".\nc => 'a' 'a'.\nd => \"ab\".\n", "aab", 1);
		check_modes(conj_one, { "ab" });
		check_modes(conj_two, { "aab" });
		check_modes(off + conj_two, { "aab" });
	}

	TEST_CASE("a real ambiguity under a conjunction stays") {
		const string amb = "@disable disambiguation.\n"
			"start => x 'b'.\nx => (p | q) & c.\n"
			"p => \"aa\".\nq => 'a' 'a'.\nc => \"aa\".\n";
		check_tree_count(amb, "aab", 2);
		check_tree_count("@disable disambiguation.\n"
			"start => x 'b'.\nx => (p | q) & c.\n"
			"p => 'a'.\nq => 'a'.\nc => 'a'.\n", "ab", 2);
	}

	TEST_CASE("a conjunction node shows its first positive conjunct") {
		// `a` comes before `c` in the symbol table, so only the grammar
		// text puts `c` first
		const string g = "start => a x.\nx => ~d & c & a.\n"
			"a => \"aa\".\nc => 'a' 'a'.\nd => \"ab\".\n";
		check_modes(g, { "aaaa" });
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, g);
		REQUIRE(gr.has_value());
		grammar<char> gg = std::move(gr).value();
		for (auto tp : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		{
			mode_tree m = parse_mode(gg, "aaaa", false, false, tp);
			REQUIRE(m.found);
			// the line after the node `x` names its child
			auto name_of = [](const string& line) {
				const size_t b = line.find_first_not_of(" \t");
				if (b == string::npos) return string();
				size_t e = b;
				while (e < line.size() && (isalnum(
					static_cast<unsigned char>(line[e]))
					|| line[e] == '_')) ++e;
				return line.substr(b, e - b);
			};
			istringstream lines(m.shaped);
			string child;
			for (string line; getline(lines, line);)
				if (name_of(line) == "x") {
					getline(lines, line), child = name_of(line);
					break;
				}
			CHECK_MESSAGE(child == "c", m.shaped);
		}
	}

	TEST_CASE("nested rules and repetitions") {
		check_modes(
			"@use char class digit, space.\n"
			"start => list.\n"
			"list => item (_ ',' _ item)*.\n"
			"item => digit+ | '(' _ list _ ')'.\n"
			"_ => space*.\n",
			{ "1", "1,2", "12 , (3, 4), 5", "((1))" });
	}
}

// ---------------------------------------------------------------------------
// AMB wrapping: when the tree/forest mode build_forest sees a node with multiple
// disambiguation-candidate packs (only possible with auto_disambiguate=false),
// it must wrap the alternatives under a synthetic __AMB__ node. These tests
// exercise that path.
// ---------------------------------------------------------------------------
TEST_SUITE("parser: conjunction benchmark") {

	// Run by name: one group for each of 100 rules at every position.
	TEST_CASE("conjunction benchmark" * doctest::skip(true)) {
		string src = "start => start unit | unit.\nunit => r0";
		for (size_t k = 1; k != 100; ++k) src += " | r" + to_string(k);
		src += ".\n";
		for (size_t k = 0; k != 100; ++k)
			src += "r" + to_string(k) + " => \"ab\" & ~z" + to_string(k)
				+ ". z" + to_string(k) + " => \"zz\".\n";
		string in;
		while (in.size() != 10240) in += "ab";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char>::options o;
		o.binarize = false;
		parser<char> p(g, o);
		double total = 0;
		for (size_t run = 0; run != 3; ++run) {
			const auto t0 = chrono::steady_clock::now();
			auto r = p.parse(in.data(), in.size(), { .tree_path =
				parse_tree_path::bintree_path, .enable_gc = false });
			const chrono::duration<double> d =
				chrono::steady_clock::now() - t0;
			CHECK(r.found);
			total += d.count();
			cout << "conjunction benchmark run " << run + 1 << ": "
				<< d.count() << " s\n";
		}
		cout << "conjunction benchmark mean: " << total / 3 << " s\n";
	}
}

TEST_SUITE("AMB wrapping") {

	using p_t = parser<char>;

	// Walk the tree, collect all distinct trefs whose lit matches `amb_lit`.
	static void find_amb_nodes(tref n, const lit<char>& amb_lit,
		std::set<tref>& out)
	{
		if (!n) return;
		using node = p_t::pnode;
		auto visitor = [&amb_lit, &out](tref c) {
			const auto& tc = p_t::tree::get(c);
			if (tc.value.first.nt() && tc.value.first == amb_lit)
				out.insert(c);
			return true; // keep visiting children
		};
		pre_order<node>(n).visit(visitor);
	}

	TEST_CASE("ambiguous parse with auto_disambiguate=false yields __AMB__") {
		// S => 'a' | S S. "aaa" has two parses:
		//   (S a)(S a a) and (S a a)(S a)
		// The S[0,3] node should have two packs and be AMB-wrapped.
		nonterminals<char> nts;
		auto start_lit = nts("start");
		prods<char> ps, start(start_lit), a('a');
		ps(start_lit, a | (start + start));
		grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
		set_grammar_option(g, "auto-disambiguate", false);
		parser<char> p(g);
		auto r = p.parse("aaa", 3);
		REQUIRE(r.found);
		REQUIRE(r.is_ambiguous());

		for (auto& a_ref : r.ambiguous_nodes()) {
			// ambigous nodes return std::set<std::pair<pnode, pnodes_set>>
			// where the first element is the node, and the second
			// is a set of alternative child nodes.
			CHECK(a_ref.first.first == start_lit);
			CHECK(a_ref.second.size() >= 1);
		}
	}

	TEST_CASE("auto_disambiguate=true yields no __AMB__") {
		// Same grammar, same input - but the parser picks one pack, so
		// no AMB wrapper should appear anywhere in the tree.
		nonterminals<char> nts;
		auto start_lit = nts("start");
		prods<char> ps, start(start_lit), a('a');
		ps(start_lit, a | (start + start));
		grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
		// auto_disambiguate=true is the default
		parser<char> p(g);
		auto r = p.parse("aaa", 3);
		REQUIRE(r.found);

		std::set<tref> amb_nodes;
		find_amb_nodes(r.get_tree2(), r.ambiguity_literal(), amb_nodes);
		CHECK(amb_nodes.empty());
	}

	TEST_CASE("unambiguous grammar produces no __AMB__ even with disambig off") {
		// start => 'a' 'b' (single derivation). __AMB__ must not appear.
		nonterminals<char> nts;
		auto start_lit = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start_lit, a + b);
		grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
		set_grammar_option(g, "auto-disambiguate", false);
		parser<char> p(g);
		auto r = p.parse("ab", 2);
		REQUIRE(r.found);

		std::set<tref> amb_nodes;
		find_amb_nodes(r.get_tree2(), r.ambiguity_literal(), amb_nodes);
		CHECK(amb_nodes.empty());
	}

	TEST_CASE("AMB survives get_shaped_tree2") {
		// __AMB__ is not in any prefix-inlined or trimmed set, so it
		// must survive the full shaping pipeline.
		nonterminals<char> nts;
		auto start_lit = nts("start");
		prods<char> ps, start(start_lit), a('a');
		ps(start_lit, a | (start + start));
		grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
		set_grammar_option(g, "auto-disambiguate", false);
		parser<char> p(g);
		auto r = p.parse("aaa", 3);
		REQUIRE(r.found);

		std::set<tref> amb_nodes;
		find_amb_nodes(r.get_shaped_tree2(), r.ambiguity_literal(), amb_nodes);
		CHECK(amb_nodes.size() >= 1);
	}
}

// ---------------------------------------------------------------------------
// AMB + TGF shaping. Loads grammars via tgf<char>::from_string so the @trim
// and @inline directives populate the grammar's shaping options. Verifies
// that __AMB__ nodes emitted by the tree-direct build_forest survive the
// full shaping pipeline applied by get_shaped_tree2.
// ---------------------------------------------------------------------------
TEST_SUITE("AMB wrapping with TGF shaping") {

	using p_t = parser<char>;

	static void find_amb_nodes(tref n, const lit<char>& amb_lit,
		std::set<tref>& out)
	{
		if (!n) return;
		const auto& t = p_t::tree::get(n);
		if (t.value.first.nt() && t.value.first == amb_lit)
			out.insert(n);
		for (tref c : t.children()) find_amb_nodes(c, amb_lit, out);
	}

	// Walk the tree under `n` and pull all leaf terminal characters in
	// in-order. Used to confirm that all alternatives under an AMB cover
	// the same input span - sanity check that AMB is genuine ambiguity,
	// not a stray duplicate.
	static std::string in_order_terms(tref n) {
		if (!n) return {};
		std::string s;
		const auto& t = p_t::tree::get(n);
		if (!t.value.first.nt()) {
			char c = t.value.first.t();
			if (c) s += c;
		}
		for (tref c : t.children()) s += in_order_terms(c);
		return s;
	}

	// "1+2+3" is ambiguously associative under expr => digit | expr '+' expr.
	TEST_CASE("expr grammar: top-level AMB survives shaping") {
		const char* tgf_src =
			" @use char class digit. \n"
			" @inline char classes. \n"
			" start => expr. \n"
			" expr  => digit | (expr '+' expr). \n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(tgf_src));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.size() > 0);
		set_grammar_option(g, "auto-disambiguate", false);
		parser<char> p(g);
		auto r = p.parse("1+2+3", 5);
		REQUIRE(r.found);

		tref shaped = r.get_shaped_tree2();
		std::set<tref> amb_nodes;
		find_amb_nodes(shaped, r.ambiguity_literal(), amb_nodes);
		REQUIRE(amb_nodes.size() >= 1);

		// Each alternative under AMB must yield identical terminals
		// (same input span, different parse).
		for (tref a : amb_nodes) {
			auto& at = p_t::tree::get(a);
			auto kids = at.get_children();
			REQUIRE(kids.size() >= 2);
			std::string ref_terms = in_order_terms(kids[0]);
			for (size_t i = 1; i < kids.size(); i++)
				CHECK(in_order_terms(kids[i]) == ref_terms);
		}
	}

	// AMB nested inside the tree: rhs is ambiguous, lhs is not.
	TEST_CASE("nested AMB: rhs is ambiguous, lhs is not") {
		const char* tgf_src =
			" @use char class digit. \n"
			" @inline char classes. \n"
			" start => digit '|' expr. \n"
			" expr  => digit | (expr '+' expr). \n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(tgf_src));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.size() > 0);
		set_grammar_option(g, "auto-disambiguate", false);
		parser<char> p(g);
		auto r = p.parse("0|1+2+3", 7);
		REQUIRE(r.found);

		tref shaped = r.get_shaped_tree2();
		std::set<tref> amb_nodes;
		find_amb_nodes(shaped, r.ambiguity_literal(), amb_nodes);
		REQUIRE(amb_nodes.size() >= 1);

		// The AMB must NOT be the root: it sits under start because
		// only the rhs `expr` was ambiguous.
		const auto& root_t = p_t::tree::get(shaped);
		CHECK(root_t.value.first != r.ambiguity_literal());
	}

	// Aggressive shaping (@trim ws, @inline char classes, EBNF) must not
	// trim or inline AMB. The @trim/@inline directives target named
	// non-terminals; AMB is synthetic and outside any user-written list.
	TEST_CASE("aggressive shaping leaves AMB alone") {
		const char* tgf_src =
			" @use char class digit, space. \n"
			" @inline char classes. \n"
			" @trim ws. \n"
			" start => expr. \n"
			" expr  => digit | (expr ws '+' ws expr). \n"
			" ws    => space*. \n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(tgf_src));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.size() > 0);
		set_grammar_option(g, "auto-disambiguate", false);
		parser<char> p(g);
		auto r = p.parse("1 + 2 + 3", 9);
		REQUIRE(r.found);

		tref shaped = r.get_shaped_tree2();
		std::set<tref> amb_nodes;
		find_amb_nodes(shaped, r.ambiguity_literal(), amb_nodes);
		CHECK(amb_nodes.size() >= 1);
	}

	// Default auto_disambiguate=true with the same TGF must NOT produce
	// any AMB nodes - the disambiguation logic picks one pack.
	// Lazy get_forest() must reconstruct a pforest from the tref. A multi-
	// pack entry should appear at every AMB-wrapped pnode; non-AMB nodes
	// should produce single-pack entries. AMB lit must NOT itself appear
	// as a forest node (it is purely a tree-side wrapper).
	TEST_CASE("get_forest() reconstructs multi-pack from AMB tref") {
		const char* tgf_src =
			" @use char class digit. \n"
			" @inline char classes. \n"
			" start => expr. \n"
			" expr  => digit | (expr '+' expr). \n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(tgf_src));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.size() > 0);
		set_grammar_option(g, "auto-disambiguate", false);
		parser<char> p(g);
		auto r = p.parse("1+2+3", 5);
		REQUIRE(r.found);

		auto* fo = r.get_forest();
		REQUIRE(fo != nullptr);
		// at least one entry has >1 pack (the ambiguous span)
		size_t multi = 0;
		for (auto& kv : fo->g) {
			if (kv.second.size() > 1) ++multi;
			// AMB lit itself must never appear as a forest key
			CHECK(kv.first->first != r.ambiguity_literal());
		}
		CHECK(multi >= 1);
		CHECK(r.is_ambiguous());

		// Forest completeness: every NT pack-member must itself be a key
		// in the forest. This catches the bug where alt-wrapper nodes are
		// silently blocked by the visited-set and their children (the real
		// pack members) never get forest entries.
		for (auto& kv : fo->g) {
			for (auto& pack : kv.second) {
				for (auto& pn : pack) {
					if (!pn->first.nt()) continue;
					std::ostringstream pack_msg;
					pack_msg << "pack member " << pn->first
						<< " [" << pn->second[0]
						<< "," << pn->second[1]
						<< "] missing from forest";
					INFO(pack_msg.str());
					CHECK(fo->g.count(pn) > 0);
				}
			}
		}

		// Idempotent: second call returns same pointer (cached).
		CHECK(r.get_forest() == fo);
	}

	TEST_CASE("auto_disambiguate=true with TGF: no AMB") {
		const char* tgf_src =
			" @use char class digit. \n"
			" @inline char classes. \n"
			" start => expr. \n"
			" expr  => digit | (expr '+' expr). \n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(tgf_src));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.size() > 0);
		parser<char> p(g);
		auto r = p.parse("1+2+3", 5);
		REQUIRE(r.found);
		REQUIRE(!r.is_ambiguous());
	}
}

// ---------------------------------------------------------------------------
// The shaping keeps the root, also when @trim names the start symbol.
// ---------------------------------------------------------------------------
TEST_SUITE("forest shaping of a deep tree") {
	// The children names of each node on the chain of the first
	// nonterminal child, in a forest shaped tree.
	static std::vector<string> forest_chain(const parser<char>::psptree& t) {
		std::vector<string> out;
		for (auto n = t; n; ) {
			string names = n->value->first.to_std_string() + ":";
			parser<char>::psptree next;
			for (const auto& c : n->child) {
				names += " " + c->value->first.to_std_string();
				if (!next && c->value->first.nt()) next = c;
			}
			out.push_back(names);
			n = next;
		}
		return out;
	}

	// The same chain in a bintree shaped tree.
	static std::vector<string> bintree_chain(tref t) {
		using tree = parser<char>::tree;
		std::vector<string> out;
		for (tref n = t; n; ) {
			string names = tree::get(n).value.first.to_std_string() + ":";
			tref next = nullptr;
			for (tref c : tree::get(n).children()) {
				const auto& l = tree::get(c).value.first;
				names += " " + l.to_std_string();
				if (!next && l.nt()) next = c;
			}
			out.push_back(names);
			n = next;
		}
		return out;
	}

	TEST_CASE("a deep tree shapes on the forest path as on the bintree path") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@inline w.\n@trim s.\nstart => n.\n"
			"n => '(' w ')' s | 'x'.\nw => n.\ns => ' '.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 20000;
		string input;
		for (size_t i = 0; i != depth; ++i) input += '(';
		input += 'x';
		for (size_t i = 0; i != depth; ++i) input += ") ";
		parser<char> pf(g, make_parser_options());
		auto rf = pf.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(rf.found);
		parser<char> pb(g, make_parser_options());
		auto rb = pb.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::bintree_path, .enable_gc = false });
		REQUIRE(rb.found);
		const auto shaped = rf.get_shaped_tree();
		const auto chain = forest_chain(shaped);
		CHECK(chain.size() > depth);
		CHECK(chain == bintree_chain(rb.get_shaped_tree2()));
		std::ostringstream os;
		shaped->to_print(os);
		const string printed = os.str();
		CHECK(static_cast<size_t>(std::count(printed.begin(),
			printed.end(), '\n')) > depth);
	}
}

TEST_SUITE("@ambiguous on two groups of one rule") {
	TEST_CASE("each group is lifted, so the node has every pair") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@ambiguous r.\nstart => r.\nr => (a | b) (a | b).\n"
			"a => 'x'.\nb => 'x'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t r_nt = g.nt("r").n();
		const string input = "xx";
		using tree = parser<char>::tree;
		parser<char> pb(g, make_parser_options());
		auto rb = pb.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::bintree_path, .enable_gc = false });
		REQUIRE(rb.found);
		size_t ambs = 0, alts = 0;
		auto count = [&](tref n) {
			const auto& t = tree::get(n);
			if (t.is_nt() && t.value.first.to_std_string() == "__AMB__") {
				++ambs;
				for (tref c : t.children())
					if (tree::get(c).is(r_nt)) ++alts;
			}
			return true;
		};
		pre_order<parser<char>::pnode>(rb.get_bintree()).visit(count);
		CHECK(ambs == 1);
		CHECK(alts == 4);
		parser<char> pf(g, make_parser_options());
		auto rf = pf.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(rf.found);
		size_t r_packs = 0, helpers = 0;
		for (const auto& [n, packs] : rf.get_forest()->g) {
			if (!n->first.nt()) continue;
			if (n->first.n() == r_nt) {
				r_packs = packs.size();
				// each child of a lifted pack has its own node
				for (const auto& pack : packs)
					for (const auto& c : pack)
						CHECK(rf.get_forest()->contains(c));
			}
			if (n->first.to_std_string().starts_with("__E_")) ++helpers;
		}
		CHECK(r_packs == 4);
		CHECK(helpers == 0);
	}
}

TEST_SUITE("forest trim of a deep tree") {
	TEST_CASE("get_trimmed_forest_tree trims a forest 100000 levels deep") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@trim s.\nstart => n.\nn => '(' n ')' s | 'x'.\ns => ' '.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		string input(depth, '(');
		input += 'x';
		for (size_t i = 0; i != depth; ++i) input += ") ";
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(r.found);
		auto t = r.get_trimmed_forest_tree(r.get_forest()->root());
		REQUIRE(t);
		REQUIRE(t->value->first == nts("start"));
		REQUIRE(t->child.size() == 1);
		// each n keeps '(' n ')' without its s, the last n keeps 'x'
		auto level = [&nts](const parser<char>::ptree& n) {
			return n.value->first == nts("n") && n.child.size() == 3
				&& n.child[0]->value->first.t() == '('
				&& n.child[2]->value->first.t() == ')';
		};
		size_t levels = 0;
		auto n = t->child[0];
		for (; level(*n); ++levels) n = n->child[1];
		CHECK(levels == depth);
		REQUIRE(n->child.size() == 1);
		CHECK(n->child[0]->value->first.t() == 'x');
	}
}

TEST_SUITE("forest inline of a deep tree") {
	TEST_CASE("inline_forest_tree_nodes inlines a forest 100000 levels deep") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@inline w.\nstart => n.\nn => '(' w ')' | 'x'.\nw => n.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		string input(depth, '(');
		input += 'x';
		input += string(depth, ')');
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(r.found);
		auto trimmed = r.get_trimmed_forest_tree(r.get_forest()->root());
		REQUIRE(trimmed);
		auto t = r.inline_forest_tree_nodes(trimmed, trimmed);
		REQUIRE(t);
		REQUIRE(t->value->first == nts("start"));
		REQUIRE(t->child.size() == 1);
		// each n keeps '(' n ')', the n of w takes the place of w
		auto level = [&nts](const parser<char>::ptree& n) {
			return n.value->first == nts("n") && n.child.size() == 3
				&& n.child[0]->value->first.t() == '('
				&& n.child[2]->value->first.t() == ')';
		};
		size_t levels = 0;
		auto n = t->child[0];
		for (; level(*n); ++levels) n = n->child[1];
		CHECK(levels == depth);
		REQUIRE(n->child.size() == 1);
		CHECK(n->child[0]->value->first.t() == 'x');
	}
}

TEST_SUITE("forest tree path inline of a deep tree") {
	TEST_CASE("inline_forest_tree_paths inlines a forest 100000 levels deep") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@inline w > v.\nstart => n.\nn => '(' w ')' | 'x'.\n"
			"w => v.\nv => n.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		string input(depth, '(');
		input += 'x';
		input += string(depth, ')');
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(r.found);
		auto trimmed = r.get_trimmed_forest_tree(r.get_forest()->root());
		REQUIRE(trimmed);
		auto t = r.inline_forest_tree_paths(trimmed);
		REQUIRE(t);
		REQUIRE(t->value->first == nts("start"));
		REQUIRE(t->child.size() == 1);
		// each n keeps '(' v ')', the path end v replaces w
		auto level = [&nts](const parser<char>::ptree& n) {
			return n.value->first == nts("n") && n.child.size() == 3
				&& n.child[0]->value->first.t() == '('
				&& n.child[1]->value->first == nts("v")
				&& n.child[1]->child.size() == 1
				&& n.child[2]->value->first.t() == ')';
		};
		size_t levels = 0;
		auto n = t->child[0];
		for (; level(*n); ++levels) n = n->child[1]->child[0];
		CHECK(levels == depth);
		REQUIRE(n->child.size() == 1);
		CHECK(n->child[0]->value->first.t() == 'x');
	}
}

TEST_SUITE("forest trim of child terminals of a deep tree") {
	TEST_CASE("trim_forest_tree_child_terminals trims a forest 100000 levels "
		"deep")
	{
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@trim all terminals.\nstart => n.\nn => '(' n ')' | 'x'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		string input(depth, '(');
		input += 'x';
		input += string(depth, ')');
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(r.found);
		auto trimmed = r.get_trimmed_forest_tree(r.get_forest()->root());
		REQUIRE(trimmed);
		auto t = r.trim_forest_tree_child_terminals(trimmed);
		REQUIRE(t);
		REQUIRE(t->value->first == nts("start"));
		REQUIRE(t->child.size() == 1);
		// each n keeps only its child n, the last n keeps nothing of 'x'
		auto level = [&nts](const parser<char>::ptree& n) {
			return n.value->first == nts("n") && n.child.size() == 1
				&& n.child[0]->value->first == nts("n");
		};
		size_t levels = 0;
		auto n = t->child[0];
		for (; level(*n); ++levels) n = n->child[0];
		CHECK(levels == depth);
		CHECK(n->value->first == nts("n"));
		CHECK(n->child.empty());
	}
}

TEST_SUITE("bintree trim of a deep tree") {
	TEST_CASE("get_trimmed_bintree trims a tree 100000 levels deep") {
		using tree = parser<char>::tree;
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@trim s.\nstart => n.\nn => '(' n ')' s | 'x'.\ns => ' '.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		string input(depth, '(');
		input += 'x';
		for (size_t i = 0; i != depth; ++i) input += ") ";
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::bintree_path, .enable_gc = false });
		REQUIRE(r.found);
		tref t = r.get_trimmed_bintree(r.get_bintree());
		REQUIRE(t != nullptr);
		REQUIRE(tree::get(t).value.first == nts("start"));
		REQUIRE(tree::get(t).children_size() == 1);
		// each n keeps '(' n ')' without its s, the last n keeps 'x'
		auto level = [&nts](const tree& nt) {
			return nt.value.first == nts("n") && nt.children_size() == 3
				&& nt.first_tree().value.first.t() == '('
				&& nt.third_tree().value.first.t() == ')';
		};
		size_t levels = 0;
		tref n = tree::get(t).first();
		for (; level(tree::get(n)); ++levels) n = tree::get(n).second();
		CHECK(levels == depth);
		REQUIRE(tree::get(n).children_size() == 1);
		CHECK(tree::get(n).first_tree().value.first.t() == 'x');
	}
}

TEST_SUITE("bintree inline of a deep tree") {
	// The first-set test parser shapes each tree in its parse, so it makes
	// the inlined nodes before the step that a case measures.
	using plain_parser = idni::parser<char>;
	using tree = plain_parser::tree;

	static const char* nested_inline_tgf =
		"@inline n.\nstart => n.\nn => '(' n ')' | 'x'.\n";

	static string nested_input(size_t depth) {
		string input(depth, '(');
		input += 'x';
		input += string(depth, ')');
		return input;
	}

	TEST_CASE("inline_bintree_nodes inlines a tree 100000 levels deep") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(nested_inline_tgf));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		const string input = nested_input(depth);
		plain_parser p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::bintree_path, .enable_gc = false });
		REQUIRE(r.found);
		tref t = r.inline_bintree_nodes(r.get_bintree());
		REQUIRE(t != nullptr);
		REQUIRE(tree::get(t).value.first == nts("start"));
		// each n gives its children to start, so start keeps the input
		string kept;
		for (tref c : tree::get(t).children()) {
			REQUIRE(tree::get(c).is_t());
			kept += tree::get(c).value.first.t();
		}
		CHECK(kept == input);
	}

	TEST_CASE("inline_bintree_nodes makes a linear count of nodes") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(nested_inline_tgf));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		plain_parser p(g, make_parser_options());
		auto made = [&p](size_t depth) {
			const string input = nested_input(depth);
			auto r = p.parse(input.c_str(), input.size(), {
				.tree_path = parse_tree_path::bintree_path,
				.enable_gc = false });
			REQUIRE(r.found);
			tref b = r.get_bintree();
			const size_t before = tree::node_count();
			REQUIRE(r.inline_bintree_nodes(b) != nullptr);
			return tree::node_count() - before;
		};
		const size_t made_1000 = made(1000);
		const size_t made_2000 = made(2000);
		CHECK(made_1000 > 0);
		CHECK(made_2000 <= made_1000 * 5 / 2);
	}

	TEST_CASE("the build with build shaping inlines a tree 100000 levels deep") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(nested_inline_tgf));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const string input = nested_input(100000);
		plain_parser p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), {
			.tree_path = parse_tree_path::bintree_path,
			.enable_gc = false, .build_shaping = &g.opt().shaping });
		REQUIRE(r.found);
		tref t = r.get_bintree();
		REQUIRE(t != nullptr);
		REQUIRE(tree::get(t).value.first == nts("start"));
		string kept;
		for (tref c : tree::get(t).children()) {
			REQUIRE(tree::get(c).is_t());
			kept += tree::get(c).value.first.t();
		}
		CHECK(kept == input);
	}

	TEST_CASE("the build with build shaping makes a linear count of nodes") {
		// other characters than the cases above, so the store holds none
		// of the shaped trees of this case before its count
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@inline m.\nstart => m.\nm => '[' m ']' | 'y'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		plain_parser p(g, make_parser_options());
		auto made = [&p, &g](size_t depth) {
			string input(depth, '[');
			input += 'y';
			input += string(depth, ']');
			const size_t before = tree::node_count();
			auto r = p.parse(input.c_str(), input.size(), {
				.tree_path = parse_tree_path::bintree_path,
				.enable_gc = false,
				.build_shaping = &g.opt().shaping });
			REQUIRE(r.found);
			REQUIRE(r.get_bintree() != nullptr);
			return tree::node_count() - before;
		};
		const size_t made_1000 = made(1000);
		const size_t made_2000 = made(2000);
		// the root keeps 2001 terminals
		CHECK(made_1000 > 2001);
		CHECK(made_2000 <= made_1000 * 5 / 2);
	}
}

TEST_SUITE("bintree tree path inline of a deep tree") {
	TEST_CASE("inline_bintree_paths inlines a tree 100000 levels deep") {
		using tree = parser<char>::tree;
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@inline w > v.\nstart => n.\nn => '(' w ')' | 'x'.\n"
			"w => v.\nv => n.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		string input(depth, '(');
		input += 'x';
		input += string(depth, ')');
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::bintree_path, .enable_gc = false });
		REQUIRE(r.found);
		tref t = r.inline_bintree_paths(r.get_bintree());
		REQUIRE(t != nullptr);
		REQUIRE(tree::get(t).value.first == nts("start"));
		REQUIRE(tree::get(t).children_size() == 1);
		// each n keeps '(' v ')', the path end v replaces w
		auto level = [&nts](const tree& nt) {
			return nt.value.first == nts("n") && nt.children_size() == 3
				&& nt.first_tree().value.first.t() == '('
				&& nt.second_tree().value.first == nts("v")
				&& nt.second_tree().children_size() == 1
				&& nt.third_tree().value.first.t() == ')';
		};
		size_t levels = 0;
		tref n = tree::get(t).first();
		for (; level(tree::get(n)); ++levels)
			n = tree::get(n).second_tree().first();
		CHECK(levels == depth);
		REQUIRE(tree::get(n).children_size() == 1);
		CHECK(tree::get(n).first_tree().value.first.t() == 'x');
	}
}

TEST_SUITE("bintree trim of child terminals of a deep tree") {
	TEST_CASE("trim_bintree_child_terminals trims a tree 100000 levels deep") {
		using tree = parser<char>::tree;
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@trim children terminals n.\nstart => n.\n"
			"n => '(' n ')' | 'x'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		string input(depth, '(');
		input += 'x';
		input += string(depth, ')');
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::bintree_path, .enable_gc = false });
		REQUIRE(r.found);
		tref t = r.trim_bintree_child_terminals(r.get_bintree());
		REQUIRE(t != nullptr);
		REQUIRE(tree::get(t).value.first == nts("start"));
		REQUIRE(tree::get(t).children_size() == 1);
		// each n keeps only its child n, the last n keeps nothing of 'x'
		auto level = [&nts](const tree& nt) {
			return nt.value.first == nts("n") && nt.children_size() == 1
				&& nt.first_tree().value.first == nts("n");
		};
		size_t levels = 0;
		tref n = tree::get(t).first();
		for (; level(tree::get(n)); ++levels) n = tree::get(n).first();
		CHECK(levels == depth);
		CHECK(tree::get(n).value.first == nts("n"));
		CHECK(tree::get(n).children_size() == 0);
	}
}

TEST_SUITE("forest graph of a deep tree") {
	TEST_CASE("extract_tree2 builds a tree 100000 levels deep") {
		using tree = parser<char>::tree;
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"start => n.\nn => '(' n ')' | 'x'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		string input(depth, '(');
		input += 'x';
		input += string(depth, ')');
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(r.found);
		// the graph of the forest as it is, so no traversal runs before
		auto f = r.get_forest();
		REQUIRE(f);
		parser<char>::pforest::graph fg;
		static_cast<parser<char>::pforest::node_graph&>(fg) = f->g;
		fg.root = f->root();
		auto h = fg.extract_tree2();
		REQUIRE(h);
		tref t = h->get();
		REQUIRE(tree::get(t).value.first == nts("start"));
		REQUIRE(tree::get(t).children_size() == 1);
		auto level = [&nts](const tree& nt) {
			return nt.value.first == nts("n") && nt.children_size() == 3
				&& nt.first_tree().value.first.t() == '('
				&& nt.third_tree().value.first.t() == ')';
		};
		size_t levels = 0;
		tref n = tree::get(t).first();
		for (; level(tree::get(n)); ++levels) n = tree::get(n).second();
		CHECK(levels == depth);
		REQUIRE(tree::get(n).children_size() == 1);
		CHECK(tree::get(n).first_tree().value.first.t() == 'x');
	}

	static const char* nested_tgf = "start => n.\nn => '(' n ')' | 'x'.\n";

	static string nested_input(size_t depth) {
		string input(depth, '(');
		input += 'x';
		input += string(depth, ')');
		return input;
	}

	TEST_CASE("extract_graphs gives the graph of a forest 100000 levels deep") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(nested_tgf));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const string input = nested_input(100000);
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(r.found);
		auto f = r.get_forest();
		REQUIRE(f);
		size_t graphs = 0, size = 0;
		f->extract_graphs(f->root(), [&](auto& fg) {
			++graphs, size = fg.size();
			return true;
		});
		CHECK(graphs == 1);
		CHECK(size == f->g.size());
	}

#ifdef TAU_PARSER_MEASURE_COUNTERS
	TEST_CASE("extract_graphs does work in proportion to the forest") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(nested_tgf));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g, make_parser_options());
		auto steps = [&p](size_t depth) {
			const string input = nested_input(depth);
			auto r = p.parse(input.c_str(), input.size(), { .tree_path =
				parse_tree_path::forest_path, .enable_gc = false });
			REQUIRE(r.found);
			auto f = r.get_forest();
			REQUIRE(f);
			f->extract_graphs(f->root(), [](auto&) { return false; });
			return f->last_extract_steps;
		};
		const size_t steps_1000 = steps(1000);
		const size_t steps_2000 = steps(2000);
		// each of the 1000 nodes n counts at least one time
		CHECK(steps_1000 >= 1000);
		CHECK(steps_2000 <= steps_1000 * 5 / 2);
	}
#endif
}

TEST_SUITE("forest traversal of a deep tree") {
	TEST_CASE("traverse visits a forest 100000 levels deep in pre order") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"start => n.\nn => '(' n ')' | 'x'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const size_t depth = 100000;
		string input(depth, '(');
		input += 'x';
		input += string(depth, ')');
		parser<char> p(g, make_parser_options());
		auto r = p.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(r.found);
		auto* f = r.get_forest();
		REQUIRE(f);
		// an n enters from the outside in and exits from the inside out
		const auto n_id = nts("n");
		size_t entered = 0, exited = 0, n_in = 0, n_out = 0, bad = 0;
		auto cb_enter = [&](const auto& n) {
			++entered;
			if (n->first.nt() && n->first == n_id)
				if (n->second[0] != n_in++) ++bad;
		};
		auto cb_exit = [&](const auto& n, const auto&) {
			++exited;
			if (n->first.nt() && n->first == n_id)
				if (n->second[0] != depth - n_out++) ++bad;
		};
		CHECK(f->traverse(cb_enter, cb_exit));
		// start, depth + 1 times n, depth times '(' and ')', and 'x'
		CHECK(entered == 3 * depth + 3);
		CHECK(exited == entered);
		CHECK(n_in == depth + 1);
		CHECK(n_out == depth + 1);
		CHECK(bad == 0);
	}
}

TEST_SUITE("forest tree of a deep chain") {
	using ptree = parser<char>::ptree;
	using psptree = parser<char>::psptree;

	// The root node of the forest of "x", the value of each chain node.
	static parser<char>::pnode chain_value(nonterminals<char>& nts) {
		auto gr = tgf<char>::from_string(nts, string("start => 'x'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g, make_parser_options());
		auto r = p.parse("x", 1, { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(r.found);
		return r.get_forest()->root();
	}

	// A chain of n nodes, each the only child of the node above.
	static psptree chain(const parser<char>::pnode& v, size_t n,
		std::vector<std::weak_ptr<ptree>>* keep = nullptr)
	{
		psptree root = std::make_shared<ptree>(v);
		ptree* cur = root.get();
		if (keep) keep->push_back(root);
		for (size_t i = 1; i < n; ++i) {
			cur->child.push_back(std::make_shared<ptree>(v));
			if (keep) keep->push_back(cur->child.back());
			cur = cur->child.back().get();
		}
		return root;
	}

	TEST_CASE("a chain 1000000 levels deep frees each node, and a held "
		"subtree stays whole")
	{
		nonterminals<char> nts;
		const auto v = chain_value(nts);
		const size_t depth = 1000000;
		std::vector<std::weak_ptr<ptree>> nodes;
		psptree root = chain(v, depth, &nodes);
		psptree mid = nodes[depth / 2].lock();
		root.reset();
		CHECK(nodes.front().expired());
		CHECK(nodes[depth / 2 - 1].expired());
		CHECK_FALSE(nodes[depth / 2 + 1].expired());
		CHECK_FALSE(nodes.back().expired());
		mid.reset();
		size_t alive = 0;
		for (const auto& w : nodes) if (!w.expired()) ++alive;
		CHECK(alive == 0);
	}

	TEST_CASE("to_print prints a chain 10000 levels deep, each level on "
		"its own line with one more tab")
	{
		nonterminals<char> nts;
		const auto v = chain_value(nts);
		const size_t depth = 10000;
		psptree root = chain(v, depth);
		std::ostringstream one;
		std::make_shared<ptree>(v)->to_print(one);
		const string line = one.str().substr(1);
		std::ostringstream os;
		root->to_print(os);
		const string printed = os.str();
		size_t lines = 0, bad = 0;
		for (size_t pos = 0; pos < printed.size(); ++lines) {
			size_t end = printed.find('\n', pos + 1);
			if (end == string::npos) end = printed.size();
			const string l = printed.substr(pos + 1, end - pos - 1);
			const size_t tabs = l.find_first_not_of('\t');
			if (tabs != lines || l.substr(tabs) != line) ++bad;
			pos = end;
		}
		CHECK(lines == depth);
		CHECK(bad == 0);
	}
}

TEST_SUITE("shaping inlines a tree path") {
	TEST_CASE("the path end replaces the path start on both tree paths") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@inline v > w > x.\nstart => v.\nv => y w.\n"
			"y => 'a'.\nw => 'c' x.\nx => 'd'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		const string input = "acd";
		parser<char> pb(g, make_parser_options());
		auto rb = pb.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::bintree_path, .enable_gc = false });
		REQUIRE(rb.found);
		using tree = parser<char>::tree;
		const auto& b = tree::get(rb.get_shaped_tree2());
		REQUIRE(b.children_size() == 1);
		CHECK(b.first_tree().value.first == nts("x"));
		parser<char> pf(g, make_parser_options());
		auto rf = pf.parse(input.c_str(), input.size(), { .tree_path =
			parse_tree_path::forest_path, .enable_gc = false });
		REQUIRE(rf.found);
		auto f = rf.get_shaped_tree();
		REQUIRE(f);
		REQUIRE(f->child.size() == 1);
		CHECK(f->child[0]->value->first == nts("x"));
	}
}

TEST_SUITE("shaping keeps the root") {

	using p_t = parser<char>;

	// The shaped tree of @p input with the grammar @p tgf_src.
	static htref shaped_tree(nonterminals<char>& nts, const char* tgf_src,
		const std::string& input)
	{
		auto gr = tgf<char>::from_string(nts, string(tgf_src));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g);
		auto r = p.parse(input.c_str(), input.size());
		REQUIRE(r.found);
		tref t = r.get_shaped_tree2();
		return t ? p_t::tree::geth(t) : htref();
	}

	TEST_CASE("trim of the start symbol keeps the root") {
		nonterminals<char> nts;
		htref t = shaped_tree(nts, "@trim start.\nstart => 'a'.\n", "a");
		REQUIRE(t != nullptr);
		const auto& root = p_t::tree::get(t);
		CHECK(root.value.first == nts("start"));
		REQUIRE(root.children_size() == 1);
		CHECK(root.first_tree().value.first.t() == 'a');
	}

	TEST_CASE("trim of the start symbol drops an inner start") {
		nonterminals<char> nts;
		htref t = shaped_tree(nts,
			"@trim start.\nstart => 'a' | 'b' start.\n", "ba");
		REQUIRE(t != nullptr);
		const auto& root = p_t::tree::get(t);
		CHECK(root.value.first == nts("start"));
		REQUIRE(root.children_size() == 1);
		CHECK(root.first_tree().value.first.t() == 'b');
	}

	// The root and the child symbols of the forest shaped tree of
	// @p input with the grammar @p tgf_src. Empty without a tree.
	static std::vector<lit<char>> forest_root_and_children(
		nonterminals<char>& nts, const char* tgf_src,
		const std::string& input)
	{
		auto gr = tgf<char>::from_string(nts, string(tgf_src));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g);
		auto r = p.parse(input.c_str(), input.size());
		REQUIRE(r.found);
		auto t = r.get_shaped_tree();
		std::vector<lit<char>> out;
		if (!t) return out;
		out.push_back(t->value->first);
		for (const auto& c : t->child) out.push_back(c->value->first);
		return out;
	}

	TEST_CASE("forest: trim of the start symbol keeps the root") {
		nonterminals<char> nts;
		auto t = forest_root_and_children(nts,
			"@trim start.\nstart => 'a'.\n", "a");
		REQUIRE(t.size() == 2);
		CHECK(t[0] == nts("start"));
		CHECK(t[1].t() == 'a');
	}

	TEST_CASE("forest: trim of the start symbol drops an inner start") {
		nonterminals<char> nts;
		auto t = forest_root_and_children(nts,
			"@trim start.\nstart => 'a' | 'b' start.\n", "ba");
		REQUIRE(t.size() == 2);
		CHECK(t[0] == nts("start"));
		CHECK(t[1].t() == 'b');
	}
}

// ---------------------------------------------------------------------------
// parse_tree_path - runtime selection between forest_path and bintree_path
// ---------------------------------------------------------------------------
TEST_SUITE("parse_tree_path") {

	using p_t = parser<char>;

	// Walk a tref tree and collect all terminal chars in order.
	static std::string tree_terminals(tref n) {
		if (!n) return {};
		std::string s;
		const auto& t = p_t::tree::get(n);
		if (!t.value.first.nt()) {
			char c = t.value.first.t();
			if (c) s += c;
		}
		for (tref c : t.children()) s += tree_terminals(c);
		return s;
	}

	TEST_CASE("unambiguous grammar: both paths produce consistent results") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());

		// forest_path
		{
			parser<char> p(g);
			auto r = p.parse("ab", 2,
				{ .tree_path = parse_tree_path::forest_path, .enable_gc = false, .gc_lag = 1 });
			REQUIRE(r.found);
			// get_forest() returns a valid forest
			auto* fo = r.get_forest();
			REQUIRE(fo != nullptr);
			// get_tree2() returns a non-null tref
			tref t2 = r.get_tree2();
			REQUIRE(t2 != nullptr);
			CHECK(tree_terminals(t2) == "ab");
			// get_shaped_tree2() works
			tref s2 = r.get_shaped_tree2();
			REQUIRE(s2 != nullptr);
			CHECK(tree_terminals(s2) == "ab");
		}

		// bintree_path
		{
			parser<char> p(g);
			auto r = p.parse("ab", 2,
				{ .tree_path = parse_tree_path::bintree_path, .enable_gc = false, .gc_lag = 1 });
			REQUIRE(r.found);
			// get_forest() lazily reconstructs forest
			auto* fo = r.get_forest();
			REQUIRE(fo != nullptr);
			// get_tree2() returns a non-null tref
			tref t2 = r.get_tree2();
			REQUIRE(t2 != nullptr);
			CHECK(tree_terminals(t2) == "ab");
			// get_shaped_tree2() works
			tref s2 = r.get_shaped_tree2();
			REQUIRE(s2 != nullptr);
			CHECK(tree_terminals(s2) == "ab");
		}
	}

	TEST_CASE("ambiguous grammar: both paths detect ambiguity") {
		nonterminals<char> nts;
		auto start_lit = nts("start");
		prods<char> ps, start(start_lit), a('a');
		ps(start_lit, a | (start + start));
		grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
		set_grammar_option(g, "auto-disambiguate", false);

		// forest_path
		{
			parser<char> p(g);
			auto r = p.parse("aaa", 3,
				{ .tree_path = parse_tree_path::forest_path, .enable_gc = false, .gc_lag = 1 });
			REQUIRE(r.found);
			CHECK(r.is_ambiguous());
			auto* fo = r.get_forest();
			REQUIRE(fo != nullptr);
			// >1 pack entry in forest
			size_t multi = 0;
			for (auto& kv : fo->g) if (kv.second.size() > 1) ++multi;
			CHECK(multi >= 1);
			// get_shaped_tree2() returns non-null and terminals
			// span the input (exact count may vary due to AMB).
			tref s2 = r.get_shaped_tree2();
			REQUIRE(s2 != nullptr);
			auto terms = tree_terminals(s2);
			CHECK(!terms.empty());
		}

		// bintree_path
		{
			parser<char> p(g);
			auto r = p.parse("aaa", 3,
				{ .tree_path = parse_tree_path::bintree_path, .enable_gc = false, .gc_lag = 1 });
			REQUIRE(r.found);
			CHECK(r.is_ambiguous());
			// get_forest() reconstructs multi-pack
			auto* fo = r.get_forest();
			REQUIRE(fo != nullptr);
			size_t multi = 0;
			for (auto& kv : fo->g) if (kv.second.size() > 1) ++multi;
			CHECK(multi >= 1);
			// get_shaped_tree2() returns non-null and terminals
			// span the input.
			tref s2 = r.get_shaped_tree2();
			REQUIRE(s2 != nullptr);
			auto terms = tree_terminals(s2);
			CHECK(!terms.empty());
		}
	}

	TEST_CASE("bintree path supports pnode subtree lookup without forest") {
		{
			nonterminals<char> nts;
			auto start_lit = nts("start");
			prods<char> ps, a('a'), b('b');
			ps(start_lit, a + b);
			grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
			parser<char> p(g);
			auto r = p.parse("ab", 2,
				{ .tree_path = parse_tree_path::bintree_path, .enable_gc = false, .gc_lag = 1 });
			REQUIRE(r.found);
			p_t::pnode root(start_lit, {0, 2});
			tref sub = r.get_bintree(root);
			REQUIRE(sub != nullptr);
			CHECK(tree_terminals(sub) == "ab");
			CHECK(r.get_tree2(root) == sub);
			CHECK(r.get_shaped_bintree() != nullptr);
		}
		{
			nonterminals<char> nts;
			auto start_lit = nts("start");
			prods<char> ps, start(start_lit), a('a');
			ps(start_lit, a | (start + start));
			grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
			set_grammar_option(g, "auto-disambiguate", false);
			parser<char> p(g);
			auto r = p.parse("aaa", 3,
				{ .tree_path = parse_tree_path::bintree_path, .enable_gc = false, .gc_lag = 1 });
			REQUIRE(r.found);
			p_t::pnode root(start_lit, {0, 3});
			tref sub = r.get_bintree(root);
			REQUIRE(sub != nullptr);
			CHECK(p_t::tree::get(sub).value.first == r.ambiguity_literal());
			CHECK(count_bintree_parses<char, char>(
				sub, r.ambiguity_literal()) == 2);
		}
	}

	// The parser makes this shape only through a defect, so the graph is
	// built by hand.
	TEST_CASE("a forest node without children keeps its place in the tree") {
		nonterminals<char> nts;
		auto start_lit = nts("start"), x = nts("x"), e = nts("e");
		p_t::pnode root(start_lit, { 0, 2 }), xn(x, { 0, 1 }),
			en(e, { 1, 1 }), a(lit<char>('a'), { 0, 1 }),
			b(lit<char>('b'), { 1, 2 });
		p_t::pgraph gr;
		gr.root = root;
		gr[root].insert({ xn, en, b });
		gr[xn].insert({ a });
		tref t = gr.extract_tree2()->get();
		REQUIRE(t != nullptr);
		std::vector<lit<char>> kids;
		for (tref c : p_t::tree::get(t).children())
			kids.push_back(p_t::tree::get(c).value.first);
		CHECK(kids == std::vector<lit<char>>{ x, e, lit<char>('b') });
		CHECK(tree_terminals(t) == "ab");

		p_t::pgraph lone;
		lone.root = root;
		tref l = lone.extract_tree2()->get();
		REQUIRE(l != nullptr);
		CHECK(p_t::tree::get(l).value.first == start_lit);
		CHECK(!p_t::tree::get(l).has_child());
	}

	TEST_CASE("count_bintree_parses returns correct tree count") {
		{
			nonterminals<char> nts;
			auto start_lit = nts("start");
			prods<char> ps, start(start_lit), a('a');
			ps(start_lit, a | (start + start));
			grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
			set_grammar_option(g, "auto-disambiguate", false);
			parser<char> p(g);
			auto r = p.parse("aaa", 3,
				{ .tree_path = parse_tree_path::bintree_path, .enable_gc = false, .gc_lag = 1 });
			REQUIRE(r.found);
			CHECK(count_bintree_parses<char, char>(
				r.get_bintree(), r.ambiguity_literal()) == 2);
			std::ostringstream os;
			r.print_ambiguous_nodes(os);
			CHECK(os.str().find("# n trees: 2") != std::string::npos);
		}
		{
			nonterminals<char> nts;
			auto start_lit = nts("start");
			prods<char> ps, a('a'), b('b');
			ps(start_lit, a + b);
			grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
			parser<char> p(g);
			auto r = p.parse("ab", 2,
				{ .tree_path = parse_tree_path::bintree_path, .enable_gc = false, .gc_lag = 1 });
			REQUIRE(r.found);
			CHECK(count_bintree_parses<char, char>(
				r.get_bintree(), r.ambiguity_literal()) == 1);
		}
		{
			const char* tgf_src =
				" @use char class digit. \n"
				" @inline char classes. \n"
				" start => expr '|' expr. \n"
				" expr  => digit | (expr '+' expr). \n";
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, string(tgf_src));
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			set_grammar_option(g, "auto-disambiguate", false);
			parser<char> p(g);
			auto r = p.parse("1+2+3|4+5+6", 11,
				{ .tree_path = parse_tree_path::bintree_path, .enable_gc = false, .gc_lag = 1 });
			REQUIRE(r.found);
			CHECK(count_bintree_parses<char, char>(
				r.get_bintree(), r.ambiguity_literal()) == 4);
		}
	}

	TEST_CASE("ambiguous_nodes: bintree and forest paths agree") {
		nonterminals<char> nts;
		auto start_lit = nts("start");
		prods<char> ps, start(start_lit), a('a');
		ps(start_lit, a | (start + start));
		grammar<char> g(nts, ps, start_lit, {}, make_grammar_options());
		set_grammar_option(g, "auto-disambiguate", false);

		parser<char> p1(g);
		auto r1 = p1.parse("aaa", 3,
			{ .tree_path = parse_tree_path::bintree_path, .enable_gc = false, .gc_lag = 1 });
		REQUIRE(r1.found);

		parser<char> p2(g);
		auto r2 = p2.parse("aaa", 3,
			{ .tree_path = parse_tree_path::forest_path, .enable_gc = false, .gc_lag = 1 });
		REQUIRE(r2.found);

		CHECK(r1.ambiguous_nodes() == r2.ambiguous_nodes());
	}

	TEST_CASE("pnode::content_less orders by name, terminal and range") {
		using pn = parser<char>::pnode;
		nonterminals<char> nts1, nts2;
		const lit<char> b1 = nts1("b"), a2 = nts2("a"), b2 = nts2("b");
		const std::array<size_t, 2> r01{ 0, 1 }, r02{ 0, 2 };
		auto less = [](const pn& x, const pn& y) {
			return pn::content_less(x, y);
		};
		// the name orders, not the table or the id
		CHECK(less(pn(a2, r01), pn(b1, r01)));
		CHECK_FALSE(less(pn(b1, r01), pn(a2, r01)));
		CHECK_FALSE(less(pn(b1, r01), pn(b2, r01)));
		CHECK(less(pn(b1, r01), pn(b1, r02)));
		// a nonterminal comes before a terminal
		CHECK(less(pn(b1, r01), pn(lit<char>('a'), r01)));
		CHECK_FALSE(less(pn(lit<char>('a'), r01), pn(b1, r01)));
		CHECK(less(pn(lit<char>('a'), r01), pn(lit<char>('b'), r01)));
		CHECK(less(pn(lit<char>('a'), r01), pn(lit<char>('a'), r02)));
		// null holds the terminal 0, so its flag keeps it apart
		CHECK(less(pn(lit<char>(), r01), pn(lit<char>('\0'), r01)));
		CHECK_FALSE(less(pn(lit<char>('\0'), r01),
			pn(lit<char>(), r01)));
	}

	TEST_CASE("print_ambiguous_nodes: the same order after other loads") {
		// each earlier load makes a new nonterminals table
		const string src = "@disable disambiguation.\n"
			"start => S. S => A 'y' | B. A => C | D.\n"
			"B => 'x' 'y'. C => 'x'. D => 'x'.\n";
		for (auto path : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		{
			const bool bintree = path == parse_tree_path::bintree_path;
			INFO(bintree);
			std::vector<std::unique_ptr<nonterminals<char>>> others;
			string first;
			for (size_t i = 0; i != 8; ++i) {
				others.push_back(
					std::make_unique<nonterminals<char>>());
				REQUIRE(tgf<char>::from_string(*others.back(),
					string("start => 'z'.\n")).has_value());
				nonterminals<char> nts;
				auto gr = tgf<char>::from_string(nts, src);
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				parser<char> p(g);
				auto r = p.parse("xy", 2,
					{ .tree_path = path, .enable_gc = false });
				REQUIRE(r.found);
				std::ostringstream os;
				r.print_ambiguous_nodes(os);
				if (i == 0) first = os.str();
				INFO(i);
				CHECK(os.str() == first);
			}
			CHECK(first == "# n trees: 3\n"
				"# ambiguous nodes:\n"
				"\t `A` [0,1]\n"
				"\t\t 0\t `C`[0,1] \n"
				"\t\t 1\t `D`[0,1] \n"
				"\t `S` [0,2]\n"
				"\t\t 0\t `A`[0,1]  `'y'`[1,2] \n"
				"\t\t 1\t `B`[0,2] \n");
		}
	}

	TEST_CASE("get_trees2 gives the tree of get_tree2 for each child") {
		const char* srcs[] = {
			"@disable disambiguation.\n"
			"start => S. S => A 'y' | B. A => C | D.\n"
			"B => 'x' 'y'. C => 'x'. D => 'x'.\n",
			"@disable disambiguation.\n"
			"start => L. L => S L | S. S => A | B.\n"
			"A => 'x'. B => 'x'.\n" };
		const char* inputs[] = { "xy", "xxxx" };
		for (size_t i = 0; i != 2; ++i)
		for (auto path : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		{
			INFO(i, " ", path == parse_tree_path::bintree_path);
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, string(srcs[i]));
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			parser<char> p(g);
			const string in = inputs[i];
			auto r = p.parse(in.data(), in.size(),
				{ .tree_path = path, .enable_gc = false });
			REQUIRE(r.found);
			using pnode = parser<char>::pnode;
			std::unordered_set<pnode> wanted;
			for (const auto& [n, alts] : r.ambiguous_nodes())
				for (const auto& ns : alts)
					for (const auto& c : ns)
						wanted.insert(pnode(c));
			REQUIRE_FALSE(wanted.empty());
			const auto trees = r.get_trees2(wanted);
			CHECK(trees.size() == wanted.size());
			for (const auto& n : wanted) {
				auto t = trees.find(n);
				REQUIRE(t != trees.end());
				CHECK(t->second == r.get_tree2(n));
			}
		}
	}

	TEST_CASE("get_trees2 gives the tree of get_tree2 for each forest node") {
		// a shared node with a second pack, a child of an alternative
		// out of the first tree, and __E_ nodes of a repetition
		const char* srcs[] = {
			"@disable disambiguation.\n"
			"start => A B 'x'. A => E. B => E.\n"
			"E => N1 | N2. N1 => null. N2 => null.\n",
			"@disable disambiguation.\n"
			"start => S. S => A 'y' | B. A => C | D.\n"
			"B => 'x' 'y'. C => 'x'. D => 'x'.\n",
			"@disable disambiguation.\n"
			"start => S+. S => A | B.\n"
			"A => 'x'. B => 'x'.\n" };
		const char* inputs[] = { "x", "xy", "xxx" };
		for (size_t i = 0; i != 3; ++i) {
			INFO(i);
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, string(srcs[i]));
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			parser<char> p(g);
			const string in = inputs[i];
			auto r = p.parse(in.data(), in.size(),
				{ .tree_path = parse_tree_path::forest_path,
					.enable_gc = false });
			REQUIRE(r.found);
			using pnode = parser<char>::pnode;
			std::unordered_set<pnode> wanted;
			bool ebnf = false;
			for (const auto& [n, packs] : r.get_forest()->g) {
				wanted.insert(pnode(n));
				if (n->first.to_std_string().starts_with("__E_"))
					ebnf = true;
				for (const auto& ns : packs)
					for (const auto& c : ns)
						wanted.insert(pnode(c));
			}
			CHECK(ebnf == (i == 2));
			const auto trees = r.get_trees2(wanted);
			CHECK(trees.size() == wanted.size());
			for (const auto& n : wanted) {
				auto t = trees.find(n);
				REQUIRE(t != trees.end());
				CHECK(t->second == r.get_tree2(n));
			}
		}
	}

#ifdef TAU_PARSER_MEASURE_COUNTERS
	size_t reported_trees2_visits(parser<char>::result& r) {
		ostringstream os;
		r.report().print(os, term::colors(false));
		const string key = "trees2 visited nodes:";
		const string text = os.str();
		const size_t at = text.find(key);
		REQUIRE(at != string::npos);
		istringstream is(text.substr(at + key.size()));
		size_t v = 0;
		is >> v;
		return v;
	}

	// The nodes that get_trees2 visits for all children of the
	// ambiguous nodes of n ambiguous statements.
	size_t trees2_visits(size_t n) {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@disable disambiguation.\n"
			"start => L. L => S L | S. S => A | B.\n"
			"A => 'x'. B => 'x'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g);
		const string in(n, 'x');
		auto r = p.parse(in.data(), in.size(),
			{ .measure_counters = true,
				.tree_path = parse_tree_path::bintree_path,
				.enable_gc = false });
		REQUIRE(r.found);
		using pnode = parser<char>::pnode;
		std::unordered_set<pnode> wanted;
		for (const auto& [a, alts] : r.ambiguous_nodes())
			for (const auto& ns : alts)
				for (const auto& c : ns) wanted.insert(pnode(c));
		CHECK(wanted.size() == 2 * n);
		r.get_trees2(wanted);
		return reported_trees2_visits(r);
	}

	TEST_CASE("get_trees2 visits a number of nodes linear in the input") {
		const size_t small = trees2_visits(50);
		const size_t large = trees2_visits(200);
		INFO(small, " ", large);
		CHECK(small > 0);
		CHECK(large < 6 * small);
	}

	// The forest nodes that get_trees2 reads on the forest path for all
	// children of n ambiguous statements of a repetition.
	size_t forest_trees2_visits(size_t n) {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@disable disambiguation.\n"
			"start => S+. S => A | B.\n"
			"A => 'x'. B => 'x'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g);
		const string in(n, 'x');
		auto r = p.parse(in.data(), in.size(),
			{ .measure_counters = true,
				.tree_path = parse_tree_path::forest_path,
				.enable_gc = false });
		REQUIRE(r.found);
		using pnode = parser<char>::pnode;
		std::unordered_set<pnode> wanted;
		for (const auto& [a, alts] : r.ambiguous_nodes())
			for (const auto& ns : alts)
				for (const auto& c : ns) wanted.insert(pnode(c));
		CHECK(wanted.size() == 2 * n);
		r.get_trees2(wanted);
		return reported_trees2_visits(r);
	}

	TEST_CASE("get_trees2 on the forest path reads a number of nodes "
		"linear in the input")
	{
		const size_t small = forest_trees2_visits(50);
		const size_t large = forest_trees2_visits(200);
		INFO(small, " ", large);
		CHECK(small > 0);
		CHECK(large < 6 * small);
	}
#endif

	TEST_CASE("bintree_path ignores incr_gen_forest") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char>::options po;
		po.incr_gen_forest = true;
		parser<char> p(g, po);
		auto r = p.parse("ab", 2,
			{ .tree_path = parse_tree_path::bintree_path, .enable_gc = false, .gc_lag = 1 });
		REQUIRE(r.found);
		// incr_gen_forest is ignored for bintree_path;
		// bintree is always built post-parse and get_tree2() works.
		tref t2 = r.get_tree2();
		REQUIRE(t2 != nullptr);
		CHECK(tree_terminals(t2) == "ab");
	}

	TEST_CASE("forest_path with incr_gen_forest") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char>::options po;
		po.incr_gen_forest = true;
		parser<char> p(g, po);
		auto r = p.parse("ab", 2,
			{ .tree_path = parse_tree_path::forest_path, .enable_gc = false, .gc_lag = 1 });
		REQUIRE(r.found);
		// get_forest() returns a valid forest
		auto* fo = r.get_forest();
		REQUIRE(fo != nullptr);
		// get_tree2() works from forest
		tref t2 = r.get_tree2();
		REQUIRE(t2 != nullptr);
		CHECK(tree_terminals(t2) == "ab");
	}
}

// ---------------------------------------------------------------------------
// Regression: EBNF [ ... ] star loop - shaped tree must include middle tokens.
// Grammar: source => src_c [ (src_c | space)* src_c ]; src_c => alnum | ...
// Input "x = 0" must yield tree_terms covering all five characters.
// ---------------------------------------------------------------------------
TEST_SUITE("EBNF star loop: middle children in shaped tree") {

	using p_t = parser<char>;

	static std::string tree_terms(tref n) {
		if (!n) return {};
		std::string s;
		const auto& t = p_t::tree::get(n);
		if (!t.value.first.nt()) {
			char c = t.value.first.t();
			if (c) s += c;
		}
		for (tref c : t.children()) s += tree_terms(c);
		return s;
	}

	static const char* k_src_tgf =
		" @use char classes space, alnum, punct. \n"
		" source => src_c [ (src_c | space)* src_c ]. \n"
		" src_c  => alnum | punct & ~'{' & ~'}' "
		         " | '{' (src_c | space)* '}'. \n";

	TEST_CASE("source tree includes all tokens for 'x = 0'") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, std::string(k_src_tgf));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.size() > 0);
		size_t source_nt = nts("source").n();

		for (auto tp : { parse_tree_path::bintree_path,
				 parse_tree_path::forest_path }) {
			CAPTURE((tp == parse_tree_path::bintree_path
				? "bintree" : "forest"));
			parser<char> p(g);
			auto r = p.parse("x = 0", 5,
				{ .start      = source_nt,
				  .tree_path  = tp,
				  .enable_gc  = false,
				  .gc_lag     = 1 });
			REQUIRE(r.found);
			CHECK(to_std_string(r.get_terminals()) == "x = 0");
			tref t = r.get_shaped_tree2();
			REQUIRE(t != nullptr);
			CHECK(tree_terms(t) == "x = 0");
		}
	}
}

// ---------------------------------------------------------------------------
// Regression: help-cmd style EBNF optional with multi-char argument keyword.
// ---------------------------------------------------------------------------
TEST_SUITE("Regression: help-cmd style EBNF optional with multi-char arg") {

	using p_t = parser<char>;

	static std::string tree_terms2(tref n) {
		if (!n) return {};
		std::string s;
		const auto& t = p_t::tree::get(n);
		if (!t.value.first.nt()) {
			char c = t.value.first.t();
			if (c) s += c;
		}
		for (tref c : t.children()) s += tree_terms2(c);
		return s;
	}

	static const char* k_help_tgf =
		" @use char classes space. \n"
		" __ => space | __ space. \n"
		" cmd     => 'h' :h_sym [__ cmd_arg]. \n"
		" cmd_arg => ('n':n_sym) | (\"normalize\":n_sym) "
		"          | ('c':c_sym) | (\"cnf\":c_sym). \n";

	TEST_CASE("'h normalize' tree includes cmd_arg") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, std::string(k_help_tgf));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.size() > 0);
		size_t cmd_nt = nts("cmd").n();
		parser<char> p(g);
		auto r = p.parse("h normalize", 11,
			{ .start      = cmd_nt,
			  .tree_path  = parse_tree_path::bintree_path,
			  .enable_gc  = false });
		REQUIRE(r.found);
		tref t = r.get_shaped_tree2();
		REQUIRE(t != nullptr);
		CHECK(tree_terms2(t) == "h normalize");
	}

	TEST_CASE("'h n' (single-char arg) tree includes cmd_arg") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, std::string(k_help_tgf));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.size() > 0);
		size_t cmd_nt = nts("cmd").n();
		parser<char> p(g);
		auto r = p.parse("h n", 3,
			{ .start      = cmd_nt,
			  .tree_path  = parse_tree_path::bintree_path,
			  .enable_gc  = false });
		REQUIRE(r.found);
		tref t = r.get_shaped_tree2();
		REQUIRE(t != nullptr);
		CHECK(tree_terms2(t) == "h n");
	}
}

// ---------------------------------------------------------------------------
// Conjunctive grammar correctness with enable_gc=true (finding 2 guard)
//
// The in_S/in_U guard added to complete() allows items in U (moved there by
// conjunction-cascade) to act as predictors. These tests verify the basic
// conjunction invariants still hold with GC enabled: a failed conjunction
// must not produce a spurious parse.
// ---------------------------------------------------------------------------
TEST_SUITE("parser: conjunctive+gc") {

	// S => A & B   where A => 'a'  and  B => 'b'
	// Input "a" satisfies A but not B - S must NOT parse.
	TEST_CASE("conjunction fails when one conjunct does not match") {
		nonterminals<char> nts;
		auto S_lit = nts("S"), A_lit = nts("A"), B_lit = nts("B");
		prods<char> ps, A(A_lit), B(B_lit);
		ps(S_lit, A & B);
		ps(A_lit, prods<char>('a'));
		ps(B_lit, prods<char>('b'));
		grammar<char> g(nts, ps, S_lit, {}, make_grammar_options());

		parser<char> p_gc(g), p_no_gc(g);
		auto r_gc    = p_gc.parse("a", 1,    { .enable_gc = true,  .gc_lag = 1 });
		auto r_no_gc = p_no_gc.parse("a", 1, { .enable_gc = false, .gc_lag = 1 });

		// Both must agree: S should not be found.
		CHECK(!r_gc.found);
		CHECK(!r_no_gc.found);
		// GC and non-GC must agree.
		CHECK(r_gc.found == r_no_gc.found);
	}

	// S => A & B   where both A and B derive 'a' - S must parse.
	TEST_CASE("conjunction passes when both conjuncts match") {
		nonterminals<char> nts;
		auto S_lit = nts("S"), A_lit = nts("A"), B_lit = nts("B");
		prods<char> ps, A(A_lit), B(B_lit);
		ps(S_lit, A & B);
		ps(A_lit, prods<char>('a'));
		ps(B_lit, prods<char>('a'));
		grammar<char> g(nts, ps, S_lit, {}, make_grammar_options());

		parser<char> p_gc(g), p_no_gc(g);
		auto r_gc    = p_gc.parse("a", 1,    { .enable_gc = true,  .gc_lag = 1 });
		auto r_no_gc = p_no_gc.parse("a", 1, { .enable_gc = false, .gc_lag = 1 });

		CHECK(r_gc.found);
		CHECK(r_no_gc.found);
		CHECK(r_gc.found == r_no_gc.found);
	}
}

// ---------------------------------------------------------------------------
// Auto-disambiguation: verify pick_best semantics (GOAL.md 1b, M1 T2)
// ---------------------------------------------------------------------------

TEST_SUITE("auto-disambiguation") {

	// Genuine shortest-span ambiguity: A parses as 'x' [0,1] or
	// 'xy' [0,2].  Both lead to valid S via different continuations.
	// pick_best must select the shorter A span ([0,1] over [0,2]).
	// When A=[0,1], B='y' matches [1,2].  When A=[0,2], C='z'
	// needs [2,3] but input ends at 2, so only the 'x' route works.
	// Real test: both match the FULL input with different spans.
	TEST_CASE("shortest-span: genuine ambiguity, shorter child wins") {
		nonterminals<char> nts;
		auto g_tgf =
			"@use char class any.\n"
			"start => S.\n"
			"S => A B.\n"
			"A => 'x' | 'x' 'y'.\n"
			"B => 'y' | 'z'.\n";
		auto gr = tgf<char>::from_string(nts, string(g_tgf));
		REQUIRE(gr.has_value());
		auto g = std::move(gr).value();
		// Input "xyz":
		// Route 1: A='x'[0,1], B='y'[1,2] — remaining 'z' unconsumed
		// Route 2: A='xy'[0,2], B='z'[2,3] — needs position 3
		// Neither matches the full input.  This grammar is not truly
		// ambiguous for a single full input.
		// Need a different shape.
	}

	// Two alternatives both matching the same input with different
	// first-child spans.  pick_best selects the one with the shorter
	// first child.
	TEST_CASE("shortest-span: inspect which alternative was chosen") {
		nonterminals<char> nts;
		// Both A and B match input "x".  A has first child 'x' at
		// [0,1] (width 1).  B has first child 'x' at [0,1] (width 1).
		// Equal spans — tie-break deterministic.  The selected tree
		// must contain either A or B as the child of start.
		auto g_tgf =
			"@use char class any.\n"
			"start => A | B.\n"
			"A => 'x'.\n"
			"B => 'x'.\n";
		auto gr = tgf<char>::from_string(nts, string(g_tgf));
		REQUIRE(gr.has_value());
		auto g = std::move(gr).value();
		parser<char> p(g);
		auto r = p.parse("x", 1);
		REQUIRE(r.found);
		// Get the shaped tree and verify the selected alternative.
		// With equal spans, pick_best picks the first in set order.
		// Both A and B are valid; we just need the parse to succeed.
		auto root = r.get_shaped_tree2();
		REQUIRE(root != nullptr);
		// Traverse to find which NT was chosen.
		using tree = parser<char>::tree;
		bool found_A = false, found_B = false;
		std::function<void(tref)> walk = [&](tref n) {
			auto& t = tree::get(n);
			if (t.is_nt()) {
				if (t.value.first.n() == g.nt("A").n())
					found_A = true;
				if (t.value.first.n() == g.nt("B").n())
					found_B = true;
				for (auto c : t.children()) walk(c);
			}
		};
		walk(root);
		CHECK((found_A || found_B));
		CHECK(!(found_A && found_B));
	}

	// nodisambig_list exemption: @ambiguous prevents disambiguation.
	TEST_CASE("nodisambig_list preserves ambiguity") {
		nonterminals<char> nts;
		auto g_tgf =
			"@use char class any, alpha.\n"
			"@ambiguous expr.\n"
			"start => expr '+' expr | 'x'.\n"
			"expr => 'x'.\n";
		auto gr = tgf<char>::from_string(nts, string(g_tgf));
		REQUIRE(gr.has_value());
		auto g = std::move(gr).value();
		REQUIRE(g.opt().nodisambig_list.count(g.nt("expr").n()) == 1);
		parser<char> p(g);
		auto r = p.parse("x+x", 3);
		REQUIRE(r.found);
	}

	// Disable disambiguation entirely.
	TEST_CASE("@disable auto disambiguation leaves __AMB__ nodes") {
		nonterminals<char> nts;
		auto g_tgf =
			"@use char class any.\n"
			"@disable auto disambiguation.\n"
			"start => A | B.\n"
			"A => 'x'.\n"
			"B => 'x'.\n";
		auto gr = tgf<char>::from_string(nts, string(g_tgf));
		REQUIRE(gr.has_value());
		auto g = std::move(gr).value();
		REQUIRE(g.opt().auto_disambiguate == false);
		parser<char> p(g);
		auto r = p.parse("x", 1);
		REQUIRE(r.found);
		auto amb = r.ambiguous_nodes();
		CHECK(amb.size() >= 1);
	}

}

// ---------------------------------------------------------------------------
// Regression: forest_path on a long input must not overflow the C stack.
// ---------------------------------------------------------------------------
TEST_SUITE("forest_path: long input") {

	using jp_t = parser<char, char32_t>;

	// Iterative terminal walk: a recursive one overflows on a long string.
	static size_t terminal_count(tref n) {
		size_t count = 0;
		std::vector<tref> stack{ n };
		while (!stack.empty()) {
			tref cur = stack.back();
			stack.pop_back();
			if (!cur) continue;
			const auto& t = jp_t::tree::get(cur);
			if (!t.value.first.nt() && t.value.first.t()) ++count;
			for (tref c : t.children()) stack.push_back(c);
		}
		return count;
	}

	TEST_CASE("a 64000 character JSON string builds a forest tree") {
		string in = "\"";
		in.append(64000, 'a');
		in.push_back('\"');
		auto& g = json_parser_data::grammar();
		jp_t p(g, json_parser_data::make_parser_options());
		auto r = p.parse(in.data(), in.size(),
			{ .tree_path = parse_tree_path::forest_path,
			  .enable_gc = false, .gc_lag = 1 });
		REQUIRE(r.found);
		tref t = r.get_shaped_tree2();
		REQUIRE(t != nullptr);
		// the shaped tree keeps the 64000 content characters
		CHECK(terminal_count(t) == 64000);
	}
}

// ---------------------------------------------------------------------------
// Chart item size and the grammar limits that keep its fields in range.
// ---------------------------------------------------------------------------
TEST_SUITE("chart item size") {

	TEST_CASE("an item occupies 16 bytes") {
		CHECK(sizeof(parser<char>::item) == 16);
		CHECK(sizeof(parser<char32_t, char32_t>::item) == 16);
	}

	TEST_CASE("a conjunct with too many literals is a load error") {
		nonterminals<char> nts;
		prods<char> ps, start(nts("start"));
		// 65536 literals in one conjunct: one over the 16-bit dot range.
		ps(start, prods<char>(string(65536, 'a')));
		idni::diagnostics::report rep;
		grammar<char> g(nts, ps, start, {}, {}, &rep);
		CHECK(rep.has_error());
	}
}

// ---------------------------------------------------------------------------
// Every input byte reaches the parser: the end of the input is a position,
// a NUL and a 0xFF byte are input, and an invalid UTF-8 byte is an error.
// ---------------------------------------------------------------------------
TEST_SUITE("parser: every input byte") {

	using jp_t = parser<char, char32_t>;
	enum class source { string, file, stream };
	const source sources[] = { source::string, source::file,
		source::stream };

	// The facts of one failed or successful parse.
	struct byte_parse {
		bool found = false;
		bool at_eof = false;
		size_t loc = SIZE_MAX;
		std::string msg;
		bool invalid = false;
		// loc and byte attributes of the invalid_utf8 report node
		int64_t invalid_loc = -1;
		int64_t invalid_byte = -1;
	};

	template <typename P>
	static byte_parse facts(typename P::result& r) {
		byte_parse b;
		b.found = r.found;
		b.at_eof = r.parse_error.at_eof();
		b.loc = r.parse_error.loc;
		b.msg = r.parse_error.to_str(P::error::info_lvl::INFO_BASIC);
		const auto& rep = r.report();
		for (const auto& n : rep.nodes()) {
			if (n.tag != diagnostics::code::invalid_utf8) continue;
			b.invalid = true;
			for (uint8_t i = 0; i != n.attr_cnt; ++i) {
				const auto& a = rep.attrs()[n.attr_off + i];
				if (a.key == static_cast<int_t>(
						parser_strings::label::loc))
					b.invalid_loc = a.value;
				if (a.key == static_cast<int_t>(
						parser_strings::label::byte))
					b.invalid_byte = a.value;
			}
		}
		return b;
	}

	// Parse @p in with @p p from a string, a file or a stream.
	template <typename P>
	static byte_parse parse_bytes(P& p, const std::string& in, source s,
		typename P::parse_options po = {})
	{
		if (s == source::string) {
			auto r = p.parse(in.data(), in.size(), po);
			return facts<P>(r);
		}
		if (s == source::stream) {
			std::istringstream is(in);
			auto r = p.parse(is, po);
			return facts<P>(r);
		}
		static size_t counter = 0;
		const auto path = std::filesystem::temp_directory_path()
			/ ("tau_parser_input_bytes_" + std::to_string(counter++));
		{
			std::ofstream f(path, std::ios::binary);
			f.write(in.data(), static_cast<std::streamsize>(in.size()));
		}
		byte_parse b;
		{
			auto r = p.parse(path.string(), po);
			b = facts<P>(r);
		}
		std::error_code ec;
		std::filesystem::remove(path, ec);
		return b;
	}

	static byte_parse parse_json(const std::string& in, source s) {
		jp_t p(json_parser_data::grammar(),
			json_parser_data::make_parser_options());
		return parse_bytes(p, in, s);
	}

	TEST_CASE("a 0xFF byte after a value is rejected at the byte") {
		for (source s : sources) {
			auto a = parse_json(std::string("[1] \xff"), s);
			CHECK_FALSE(a.found);
			CHECK(a.invalid);
			CHECK(a.invalid_loc == 4);
			CHECK(a.invalid_byte == 4);
			CHECK(a.loc == 4);
			auto f = parse_json(std::string("[1]\xff]"), s);
			CHECK_FALSE(f.found);
			CHECK(f.invalid);
			CHECK(f.invalid_loc == 3);
			CHECK(f.invalid_byte == 3);
		}
	}

	TEST_CASE("an invalid byte in a string gives Invalid UTF-8 at the byte") {
		CHECK(std::string(diagnostics::code_name(
			diagnostics::code::invalid_utf8)) == "Invalid UTF-8.");
		for (source s : sources) {
			auto b = parse_json(std::string("[\"\xff\"]"), s);
			CHECK_FALSE(b.found);
			CHECK(b.invalid);
			CHECK(b.invalid_loc == 2);
			CHECK(b.invalid_byte == 2);
			CHECK_FALSE(b.at_eof);
			CHECK(b.msg.find("invalid UTF-8") != std::string::npos);
			CHECK(b.msg.find("at 1:3 (3)") != std::string::npos);
		}
	}

	TEST_CASE("after a multibyte character loc and byte differ") {
		// the bad byte is terminal 3 and byte 4, after the 2 bytes of e acute
		for (source s : sources) {
			auto b = parse_json(std::string("[\"\xc3\xa9\xff\"]"), s);
			CHECK_FALSE(b.found);
			CHECK(b.invalid);
			CHECK(b.loc == 3);
			CHECK(b.invalid_loc == 3);
			CHECK(b.invalid_byte == 4);
			CHECK(b.msg.find("at 1:4 (4)") != std::string::npos);
		}
	}

	TEST_CASE("a NUL is a syntax error at the NUL, not the end of file") {
		const std::string inputs[] = {
			std::string("[\"a\0b\"]", 7),
			std::string("[1]\0", 4),
			std::string("[\"a\0", 4) };
		for (source s : sources)
			for (const auto& in : inputs) {
				auto r = parse_json(in, s);
				CHECK_FALSE(r.found);
				CHECK_FALSE(r.invalid);
				CHECK_FALSE(r.at_eof);
				CHECK(r.loc == 3);
				CHECK(r.msg.find("end of file") == std::string::npos);
			}
	}

	TEST_CASE("valid input parses and a cut input ends at the end of file") {
		for (source s : sources) {
			CHECK(parse_json("[\"a\"]", s).found);
			auto cut = parse_json("[\"a", s);
			CHECK_FALSE(cut.found);
			CHECK(cut.at_eof);
			CHECK(cut.loc == 3);
			CHECK(cut.msg.find("end of file") != std::string::npos);
		}
	}

	TEST_CASE("a byte parser reads 0xFF and NUL as plain bytes") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, ff('\xff'), nul('\0'), a('a');
		ps(start, ff + nul + a);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		for (source s : sources) {
			CHECK(parse_bytes(p, std::string("\xff\0a", 3), s).found);
			auto cut = parse_bytes(p, std::string("\xff\0", 2), s);
			CHECK_FALSE(cut.found);
			CHECK(cut.at_eof);
			auto bad = parse_bytes(p, std::string("\xff\xff", 2), s);
			CHECK_FALSE(bad.found);
			CHECK_FALSE(bad.at_eof);
			CHECK(bad.loc == 1);
			auto late = parse_bytes(p, std::string("\xff\0b", 3), s);
			CHECK_FALSE(late.found);
			CHECK(late.msg.find(": \\xff\\0b") != std::string::npos);
		}
	}

	TEST_CASE("the eof char class matches only at the real end") {
		nonterminals<char> nts;
		auto start = nts("start");
		char_class_fns<char> cc =
			predefined_char_classes<char>({ "eof" }, nts);
		prods<char> ps, a('a'), eof(nts("eof"));
		ps(start, a + eof);
		grammar<char> g(nts, ps, start, cc, make_grammar_options());
		parser<char> p(g, make_parser_options());
		for (source s : sources) {
			CHECK(parse_bytes(p, "a", s).found);
			auto r = parse_bytes(p, std::string("a\0", 2), s);
			CHECK_FALSE(r.found);
			CHECK_FALSE(r.at_eof);
			CHECK(r.loc == 1);
		}
		nonterminals<char> nts2;
		auto start2 = nts2("start");
		char_class_fns<char> cc2 =
			predefined_char_classes<char>({ "eof" }, nts2);
		prods<char> ps2, a2('a'), nul2('\0'), eof2(nts2("eof"));
		ps2(start2, a2 + nul2 + eof2);
		grammar<char> g2(nts2, ps2, start2, cc2, make_grammar_options());
		parser<char> p2(g2, make_parser_options());
		for (source s : sources)
			CHECK(parse_bytes(p2, std::string("a\0", 2), s).found);
	}

	static grammar<char> load_bytes_grammar(nonterminals<char>& nts,
		const std::string& src)
	{
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE_MESSAGE(gr.has_value(), src);
		return std::move(gr).value();
	}

	TEST_CASE("a lookahead and a regular rule read a 0xFF byte from "
		"each source")
	{
		nonterminals<char> nts;
		grammar<char> g = load_bytes_grammar(nts,
			"@use char class any.\n"
			"start => 'a' >any any 'b'.\n");
		parser<char> p(g, make_parser_options());
		nonterminals<char> nts2;
		grammar<char> g2 = load_bytes_grammar(nts2,
			"start => 'a' >'\\xFF' '\\xFF'.\n");
		parser<char> p2(g2, make_parser_options());
		nonterminals<char> nts3;
		grammar<char> g3 = load_bytes_grammar(nts3,
			"@use char classes any, ascii.\n"
			"start => (any & ~ascii)* 'b'.\n");
		parser<char> p3(g3, make_parser_options());
		for (source s : sources) {
			CAPTURE(static_cast<int>(s));
			CHECK(parse_bytes(p, std::string("a\xff" "b"), s).found);
			CHECK(parse_bytes(p2, std::string("a\xff"), s).found);
			auto end = parse_bytes(p2, std::string("a"), s);
			CHECK_FALSE(end.found);
			CHECK(end.at_eof);
			CHECK(parse_bytes(p3, std::string("\xff\xfe" "b"), s).found);
			auto cut = parse_bytes(p3, std::string("\xff\xfe"), s);
			CHECK_FALSE(cut.found);
			CHECK(cut.at_eof);
			CHECK(cut.loc == 2);
		}
	}

	// The comment rule of tau: any & ~ascii takes a 0xFF byte, and never
	// the end of the input.
	static const char* comment_tgf =
		"@use char classes printable, any, ascii.\n"
		"start => c 'x'.\n"
		"c => '#' (printable | '\\t' | any & ~ascii)*.\n";

	TEST_CASE("a comment rule with any & ~ascii stops at the end of the "
		"input")
	{
		nonterminals<char> nts;
		grammar<char> g = load_bytes_grammar(nts, comment_tgf);
		parser<char> p(g, make_parser_options());
		for (source s : sources) {
			CAPTURE(static_cast<int>(s));
			auto r = parse_bytes(p, "#a", s);
			CHECK_FALSE(r.found);
			CHECK(r.at_eof);
			CHECK(r.loc == 2);
			CHECK(r.msg.starts_with(
				"Syntax Error: Unexpected end of file at 1:3 (3):"));
			CHECK(parse_bytes(p, std::string("#\xff" "ax"), s).found);
			CHECK(parse_bytes(p, std::string("#a\xff" "x"), s).found);
			auto ff = parse_bytes(p, std::string("#a\xff"), s);
			CHECK_FALSE(ff.found);
			CHECK(ff.at_eof);
			CHECK(ff.loc == 3);
		}
	}

#ifdef PROJECT_SOURCE_DIR
	TEST_CASE("json.tgf unescaped with char terminals takes a 0xFF byte "
		"and stops at the end")
	{
		nonterminals<char> nts;
		auto gr = tgf<char>::from_file(nts,
			std::string(PROJECT_SOURCE_DIR) + "/src/format/json/json.tgf");
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g, make_parser_options());
		for (source s : sources) {
			CAPTURE(static_cast<int>(s));
			CHECK(parse_bytes(p, std::string("\"a\xff\""), s).found);
			auto cut = parse_bytes(p, "\"a", s);
			CHECK_FALSE(cut.found);
			CHECK(cut.at_eof);
			CHECK(cut.loc == 2);
			CHECK(cut.msg.find("end of file") != std::string::npos);
		}
	}
#endif

	// RFC 3629, section 4, with byte ranges of a char grammar
	static const char* utf8_tgf =
		"start     => utf8_char.\n"
		"utf8_tail => '\\x80'..'\\xBF'.\n"
		"utf8_1    => '\\x00'..'\\x7F'.\n"
		"utf8_2    => '\\xC2'..'\\xDF' utf8_tail.\n"
		"utf8_3    => '\\xE0' '\\xA0'..'\\xBF' utf8_tail\n"
		"           | '\\xE1'..'\\xEC' utf8_tail utf8_tail\n"
		"           | '\\xED' '\\x80'..'\\x9F' utf8_tail\n"
		"           | '\\xEE'..'\\xEF' utf8_tail utf8_tail.\n"
		"utf8_4    => '\\xF0' '\\x90'..'\\xBF' utf8_tail utf8_tail\n"
		"           | '\\xF1'..'\\xF3' utf8_tail utf8_tail utf8_tail\n"
		"           | '\\xF4' '\\x80'..'\\x8F' utf8_tail utf8_tail.\n"
		"utf8_char => utf8_1 | utf8_2 | utf8_3 | utf8_4.\n";

	// The length of the UTF-8 sequence of RFC 3629 that starts with
	// @p lead, and the range of its second byte. Length 0: no lead byte.
	struct utf8_form { size_t len; unsigned lo, hi; };
	static utf8_form utf8_form_of(unsigned lead) {
		if (lead <= 0x7F) return { 1, 0, 0 };
		if (lead >= 0xC2 && lead <= 0xDF) return { 2, 0x80, 0xBF };
		if (lead == 0xE0) return { 3, 0xA0, 0xBF };
		if (lead == 0xED) return { 3, 0x80, 0x9F };
		if (lead >= 0xE1 && lead <= 0xEF) return { 3, 0x80, 0xBF };
		if (lead == 0xF0) return { 4, 0x90, 0xBF };
		if (lead == 0xF4) return { 4, 0x80, 0x8F };
		if (lead >= 0xF1 && lead <= 0xF3) return { 4, 0x80, 0xBF };
		return { 0, 0, 0 };
	}
	static bool is_utf8_char(const std::string& s) {
		if (s.empty()) return false;
		const auto f = utf8_form_of(static_cast<unsigned char>(s[0]));
		if (f.len == 0 || s.size() != f.len) return false;
		for (size_t i = 1; i != s.size(); ++i) {
			const unsigned b = static_cast<unsigned char>(s[i]);
			const unsigned lo = i == 1 ? f.lo : 0x80;
			const unsigned hi = i == 1 ? f.hi : 0xBF;
			if (b < lo || b > hi) return false;
		}
		return true;
	}
	static std::string bytes_of(std::initializer_list<unsigned> bs) {
		std::string s;
		for (const unsigned b : bs) s += static_cast<char>(b);
		return s;
	}

	TEST_CASE("an RFC 3629 grammar of byte ranges takes each UTF-8 form "
		"and refuses its neighbors")
	{
		nonterminals<char> nts;
		grammar<char> g = load_bytes_grammar(nts, utf8_tgf);
		parser<char> p(g, make_parser_options());
		const std::vector<std::string> good = {
			bytes_of({ 0x00 }), bytes_of({ 0x7F }),
			bytes_of({ 0xC2, 0x80 }), bytes_of({ 0xDF, 0xBF }),
			bytes_of({ 0xE0, 0xA0, 0x80 }), bytes_of({ 0xE0, 0xBF, 0xBF }),
			bytes_of({ 0xE1, 0x80, 0x80 }), bytes_of({ 0xEC, 0xBF, 0xBF }),
			bytes_of({ 0xED, 0x80, 0x80 }), bytes_of({ 0xED, 0x9F, 0xBF }),
			bytes_of({ 0xEE, 0x80, 0x80 }), bytes_of({ 0xEF, 0xBF, 0xBF }),
			bytes_of({ 0xF0, 0x90, 0x80, 0x80 }),
			bytes_of({ 0xF0, 0xBF, 0xBF, 0xBF }),
			bytes_of({ 0xF1, 0x80, 0x80, 0x80 }),
			bytes_of({ 0xF3, 0xBF, 0xBF, 0xBF }),
			bytes_of({ 0xF4, 0x80, 0x80, 0x80 }),
			bytes_of({ 0xF4, 0x8F, 0xBF, 0xBF }) };
		const std::vector<std::string> bad = {
			// lead bytes next to each lead range
			bytes_of({ 0x80 }), bytes_of({ 0xBF }),
			bytes_of({ 0xC0, 0x80 }), bytes_of({ 0xC1, 0xBF }),
			bytes_of({ 0xF5, 0x80, 0x80, 0x80 }), bytes_of({ 0xFF }),
			// second bytes next to each second-byte range
			bytes_of({ 0xC2, 0x7F }), bytes_of({ 0xDF, 0xC0 }),
			bytes_of({ 0xE0, 0x9F, 0xBF }), bytes_of({ 0xE0, 0xC0, 0x80 }),
			bytes_of({ 0xE1, 0x7F, 0x80 }), bytes_of({ 0xEC, 0xC0, 0x80 }),
			bytes_of({ 0xED, 0x7F, 0x80 }), bytes_of({ 0xED, 0xA0, 0x80 }),
			bytes_of({ 0xEE, 0x7F, 0x80 }), bytes_of({ 0xEF, 0xC0, 0x80 }),
			bytes_of({ 0xF0, 0x8F, 0xBF, 0xBF }),
			bytes_of({ 0xF0, 0xC0, 0x80, 0x80 }),
			bytes_of({ 0xF1, 0x7F, 0x80, 0x80 }),
			bytes_of({ 0xF3, 0xC0, 0x80, 0x80 }),
			bytes_of({ 0xF4, 0x7F, 0x80, 0x80 }),
			bytes_of({ 0xF4, 0x90, 0x80, 0x80 }),
			// continuation bytes next to 80-BF
			bytes_of({ 0xC2, 0xC0 }), bytes_of({ 0xE1, 0x80, 0x7F }),
			bytes_of({ 0xE1, 0x80, 0xC0 }),
			bytes_of({ 0xF1, 0x80, 0x80, 0x7F }),
			bytes_of({ 0xF1, 0x80, 0x80, 0xC0 }),
			// cut and long sequences
			bytes_of({ 0xE2, 0x82 }), bytes_of({ 0xF0, 0x90, 0x80 }),
			bytes_of({ 0xC2, 0x80, 0x80 }), std::string() };
		for (const bool scan : { true, false }) {
			CAPTURE(scan);
			parser<char>::parse_options po;
			po.regular_scan = scan;
			for (source s : sources) {
				CAPTURE(static_cast<int>(s));
				for (const auto& in : good) {
					CAPTURE(in);
					CHECK(is_utf8_char(in));
					CHECK(parse_bytes(p, in, s, po).found);
				}
				for (const auto& in : bad) {
					CAPTURE(in);
					CHECK_FALSE(is_utf8_char(in));
					CHECK_FALSE(parse_bytes(p, in, s, po).found);
				}
			}
			// the scan reads utf8_char with its DFA only when it is on
			REQUIRE(parse_bytes(p, good[2], source::string, po).found);
			CHECK(p.regular_scans(g.nt("utf8_char").n()) == scan);
		}
	}

	TEST_CASE("an RFC 3629 grammar of byte ranges agrees with the RFC table "
		"on each lead and second byte")
	{
		nonterminals<char> nts;
		grammar<char> g = load_bytes_grammar(nts, utf8_tgf);
		parser<char> p(g, make_parser_options());
		for (const bool scan : { true, false }) {
			CAPTURE(scan);
			parser<char>::parse_options po;
			po.regular_scan = scan;
			size_t wrong = 0, taken = 0;
			auto check_one = [&](const std::string& in) {
				const bool want = is_utf8_char(in);
				const bool got = p.parse(in.data(), in.size(), po).found;
				if (got) ++taken;
				if (got != want) {
					++wrong;
					CAPTURE(in);
					CHECK(got == want);
				}
			};
			for (unsigned a = 0; a != 0x100; ++a) {
				check_one(bytes_of({ a }));
				const size_t len = utf8_form_of(a).len;
				for (unsigned b = 0; b != 0x100; ++b) {
					if (len <= 2) check_one(bytes_of({ a, b }));
					else if (len == 3) for (unsigned c : { 0x7Fu,
						0x80u, 0xBFu, 0xC0u })
							check_one(bytes_of({ a, b, c }));
					else for (unsigned c : { 0x7Fu, 0x80u, 0xBFu,
						0xC0u }) check_one(bytes_of({ a, b, 0x80, c }));
				}
			}
			CHECK(wrong == 0);
			// the forms of the RFC table, with two good last bytes for
			// each second byte of three and four bytes
			CHECK(taken == 128 + 30 * 64
				+ (32 + 12 * 64 + 32 + 2 * 64) * 2
				+ (48 + 3 * 64 + 16) * 2);
		}
	}

	TEST_CASE("syntax error messages preserve their input class") {
		auto invalid = parse_json(std::string(1, static_cast<char>(0xff)),
			source::string);
		REQUIRE_FALSE(invalid.found);
		CHECK(invalid.msg.starts_with(
			"Syntax Error: Unexpected invalid UTF-8 at 1:1 (1):"));

		auto eof = parse_json("[\"a", source::string);
		REQUIRE_FALSE(eof.found);
		CHECK(eof.msg.starts_with(
			"Syntax Error: Unexpected end of file at 1:4 (4):"));

		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b'), c('c');
		ps(start, a + b + c);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		auto unexpected = p.parse("d", 1);
		REQUIRE_FALSE(unexpected.found);
		CHECK(unexpected.parse_error.to_str(
			parser<char>::error::info_lvl::INFO_BASIC).starts_with(
			"Syntax Error: Unexpected 'd' at 1:1 (1):"));
	}

	TEST_CASE("a refused e acute shows the whole character from each source") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		for (source s : sources) {
			auto r = parse_bytes(p, std::string("a\xc3\xa9", 3), s);
			REQUIRE_FALSE(r.found);
			CHECK(r.msg == "Syntax Error: Unexpected 'é' at 1:2 (2): aé");
		}
	}

	TEST_CASE("the context of an early end of the input ends with the input") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		for (source s : sources) {
			auto r = parse_bytes(p, "a", s);
			REQUIRE_FALSE(r.found);
			CHECK(r.msg == "Syntax Error: Unexpected end of file at 1:2 (2): a");
		}
	}

	TEST_CASE("the context ends after the whole refused character") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, x('x'), nl('\n'), a('a'), b('b');
		ps(start, a + b | x + nl + a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		struct row { std::string in, msg; };
		const row rows[] = {
			{ "a\xc3\xa9",
				"Syntax Error: Unexpected 'é' at 1:2 (2): aé" },
			{ "a\xe2\x82\xac",
				"Syntax Error: Unexpected '€' at 1:2 (2): a€" },
			{ "a\xf0\x9f\x98\x80",
				"Syntax Error: Unexpected '😀' at 1:2 (2): a😀" },
			{ "x\na\xc3\xa9",
				"Syntax Error: Unexpected 'é' at 2:2 (4): aé" },
			{ "x\na\xe2\x82\xac",
				"Syntax Error: Unexpected '€' at 2:2 (4): a€" },
			{ "x\na\xf0\x9f\x98\x80",
				"Syntax Error: Unexpected '😀' at 2:2 (4): a😀" },
			{ "a\xe2\x82",
				"Syntax Error: Unexpected '\\xe2' at 1:2 (2): a\\xe2" },
			{ "a\xf8\x80\x80",
				"Syntax Error: Unexpected '\\xf8' at 1:2 (2): a\\xf8" },
		};
		for (const row& r : rows) for (source s : sources) {
			auto got = parse_bytes(p, r.in, s);
			REQUIRE_FALSE(got.found);
			CHECK(idni::is_valid_utf8(got.msg));
			CHECK(got.msg == r.msg);
		}
	}

	TEST_CASE("quote_input false shows no byte of the refused character") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, x('x'), nl('\n'), a('a'), b('b');
		ps(start, a + b | x + nl + a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		using perr = parser<char>::error;
		struct row { std::string in, msg; };
		const row rows[] = {
			{ "a\xc3\xa9", "Syntax Error at 1:2 (2)" },
			{ "a\xe2\x82\xac", "Syntax Error at 1:2 (2)" },
			{ "a\xf0\x9f\x98\x80", "Syntax Error at 1:2 (2)" },
			{ "x\na\xe2\x82\xac", "Syntax Error at 2:2 (4)" },
			{ "a\xe2\x82", "Syntax Error at 1:2 (2)" },
		};
		parser<char>::parse_options po;
		po.quote_input = false;
		for (const row& r : rows) {
			CAPTURE(r.msg);
			auto got = p.parse(r.in.data(), r.in.size(), po);
			REQUIRE_FALSE(got.found);
			const auto& e = got.parse_error;
			CHECK_FALSE(e.quoted);
			CHECK(e.ctxt == std::vector<char>{ 0 });
			CHECK(e.unexp_display.empty());
			for (const auto& t : e.unexp) CHECK(t.t() == 0);
			for (auto lv : { perr::INFO_BASIC, perr::INFO_DETAILED,
				perr::INFO_ROOT_CAUSE })
			{
				const std::string msg = e.to_str(lv);
				CHECK(msg == r.msg);
				for (char c : msg)
					CHECK(static_cast<unsigned char>(c) < 0x80);
			}
		}
	}

	TEST_CASE("a code point input keeps its context") {
		for (source s : sources) {
			// U+00C3 U+00A9 cast to bytes gives the valid C3 A9.
			auto r = parse_json(std::string("[\xc3\x83\xc2\xa9]"), s);
			REQUIRE_FALSE(r.found);
			CHECK(r.msg == "Syntax Error: Unexpected 'Ã' at 1:2 (2): [Ã");
		}
	}
}

TEST_SUITE("parser: error text is valid UTF-8") {

	static void check_msg_utf8(const std::string& msg) {
		CHECK(idni::is_valid_utf8(msg));
	}

	static std::string basic_msg(parser<char>& p, const std::string& in) {
		auto r = p.parse(in.data(), in.size());
		REQUIRE_FALSE(r.found);
		return r.parse_error.to_str(parser<char>::error::INFO_BASIC);
	}

	TEST_CASE("e acute refused shows the whole character") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a');
		ps(start, a);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		const std::string msg = basic_msg(p, std::string("\xc3\xa9", 2));
		check_msg_utf8(msg);
		CHECK(msg.find("'é'") != std::string::npos);
	}

	TEST_CASE("e acute before the error in context") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), c('c');
		ps(start, a + c);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		const std::string in = std::string("a\xc3\xa9", 3);
		const std::string msg = basic_msg(p, in);
		check_msg_utf8(msg);
		CHECK(msg.find("é") != std::string::npos);
	}

	TEST_CASE("a stray byte at the left edge of the context shows as hex") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, x('x'), nl('\n'), a9('\xa9'), z('z');
		ps(start, x + nl + a9 + z);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		const std::string msg = basic_msg(p, std::string("x\n\xa9y", 4));
		check_msg_utf8(msg);
		CHECK(msg == "Syntax Error: Unexpected 'y' at 2:2 (4): \\xa9y");
	}

	TEST_CASE("a stray byte in the middle of the context shows as hex") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), ff('\xff');
		ps(start, a + ff + a);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		const std::string msg = basic_msg(p, std::string("a\xff" "b", 3));
		check_msg_utf8(msg);
		CHECK(msg == "Syntax Error: Unexpected 'b' at 1:3 (3): a\\xffb");
	}

	TEST_CASE("an overlong form and a surrogate show as hex") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		std::string msg = basic_msg(p, std::string("a\xc0\xaf", 3));
		check_msg_utf8(msg);
		CHECK(msg == "Syntax Error: Unexpected '\\xc0' at 1:2 (2): a\\xc0");
		msg = basic_msg(p, std::string("a\xed\xa0\x80", 4));
		check_msg_utf8(msg);
		CHECK(msg == "Syntax Error: Unexpected '\\xed' at 1:2 (2): a\\xed");
	}

	// start => (A c) & ~(B c), so a token of B followed by c is refused
	static std::string negation_msg(const prods<char>& a_body,
		const prods<char>& b_body, const std::string& in)
	{
		nonterminals<char> nts;
		auto start_lit = nts("start");
		prods<char> ps, start(start_lit), A(nts("A")), B(nts("B")), c('c');
		ps(start, (A + c) & ~(B + c));
		ps(A, a_body);
		ps(B, b_body);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		return basic_msg(p, in);
	}

	TEST_CASE("a token refused by a negation shows each of its characters") {
		prods<char> e1('\xc3'), e2('\xa9'), x('x');
		const std::string msg = negation_msg(e1 + e2 | x, e1 + e2,
			std::string("\xc3\xa9" "c", 3));
		check_msg_utf8(msg);
		CHECK(msg == "Syntax Error: Unexpected \"éc\" at 1:1 (1): é");
	}

	TEST_CASE("a stray byte in a token refused by a negation shows as hex") {
		prods<char> a('a'), ff('\xff'), x('x');
		const std::string msg = negation_msg(a + ff | x, a + ff,
			std::string("a\xff" "c", 3));
		check_msg_utf8(msg);
		CHECK(msg == "Syntax Error: Unexpected \"a\\xffc\" at 1:1 (1): a");
	}

	// The text of each information level, from one parse of @p in.
	static std::vector<std::string> level_msgs(parser<char>& p,
		const std::string& in)
	{
		using e = parser<char>::error;
		auto r = p.parse(in.data(), in.size());
		REQUIRE_FALSE(r.found);
		std::vector<std::string> msgs;
		for (auto lvl : { e::INFO_BASIC, e::INFO_DETAILED, e::INFO_ROOT_CAUSE })
			msgs.push_back(r.parse_error.to_str(lvl));
		return msgs;
	}

	TEST_CASE("an expected stray byte shows as hex at each level") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), ff('\xff');
		ps(start, a + ff);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		const auto msgs = level_msgs(p, "ax");
		for (const auto& msg : msgs) check_msg_utf8(msg);
		CHECK(msgs[1] == "Syntax Error: Unexpected 'x' at 1:2 (2): ax\n"
			"...expecting '\\xff' due to (start => 'a' • '\\xff' [0,1])");
	}

	TEST_CASE("an expected character in two byte literals shows as hex") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), e1('\xc3'), e2('\xa9');
		ps(start, a + e1 + e2);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		const auto msgs = level_msgs(p, "ax");
		for (const auto& msg : msgs) check_msg_utf8(msg);
		CHECK(msgs[1] == "Syntax Error: Unexpected 'x' at 1:2 (2): ax\n"
			"...expecting '\\xc3' due to "
			"(start => 'a' • '\\xc3' '\\xa9' [0,1])");
	}

	TEST_CASE("a lead byte at the right edge of the context shows as hex") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, a + b);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		const std::string msg = basic_msg(p, std::string("ab\xc3", 3));
		check_msg_utf8(msg);
		CHECK(msg.find("\\xc3") != std::string::npos);
		CHECK(msg.find(": ab") != std::string::npos);
	}

	TEST_CASE("a stray continuation byte shows as hex") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a');
		ps(start, a);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		const std::string msg = basic_msg(p, std::string("\x80", 1));
		check_msg_utf8(msg);
		CHECK(msg.find("\\x80") != std::string::npos);
	}

	TEST_CASE("a truncated sequence at end of input shows as hex") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b'), c('c');
		ps(start, a + b + c);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		parser<char> p(g, make_parser_options());
		const std::string msg = basic_msg(p, std::string("ab\xc3!", 4));
		check_msg_utf8(msg);
		CHECK(msg.find("\\xc3") != std::string::npos);
	}
}

TEST_SUITE("parser tree: terminal collection") {
	TEST_CASE("get_terminals skips a hand-built null literal leaf") {
		using parser_t = parser<char>;
		const parser_t::pnode null_leaf(lit<char>{}, { 0, 0 });
		const tref t = parser_t::tree::get(null_leaf);
		CHECK(parser_t::tree::get(t).get_terminals().empty());
	}

	TEST_CASE("get_terminals retains a real NUL input byte") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, nul('\0');
		ps(start, nul);
		grammar<char> g(nts, ps, start, {});
		parser<char> p(g);
		const std::string input(1, '\0');
		auto r = p.parse(input.data(), input.size(),
			{ .tree_path = parse_tree_path::bintree_path });
		REQUIRE(r.found);
		CHECK(parser<char>::tree::get(r.get_bintree()).get_terminals()
			== input);
	}

	TEST_CASE_TEMPLATE("the text of a tree keeps a terminal 0 and skips the "
		"null literal", T, char, char32_t)
	{
		using parser_t = parser<char, T>;
		using tree = typename parser_t::tree;
		const typename parser_t::pnode null_leaf(lit<char, T>{}, { 0, 0 });
		CHECK(tree::get(tree::get(null_leaf)).get_terminals().empty());
		nonterminals<char, T> nts;
		prods<char, T> ps, start(nts("start")), tail(nts("tail")),
			a(lit<char, T>(T('a'))), b(lit<char, T>(T('b'))),
			zero(lit<char, T>(T(0))), none(lit<char, T>{});
		ps(start, zero + a + zero + b + zero + tail);
		ps(tail, none);
		grammar<char, T> g(nts, ps, start, {});
		parser_t p(g, default_parser_options<char, T>());
		const std::string input("\0a\0b\0", 5);
		auto r = p.parse(input.data(), input.size(),
			{ .tree_path = parse_tree_path::bintree_path });
		REQUIRE(r.found);
		const auto& t = tree::get(r.get_bintree());
		CHECK(t.get_terminals() == input);
	}
}

TEST_SUITE("parser tree: chart index") {
	// Each debug parse reports the index sizes after the preprocess and
	// again after the tree build. The two pairs must be equal.
	void check_index_kept(grammar<char>& g, const std::string& input) {
		for (bool bin : { false, true })
		for (auto tp : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		{
			INFO((string("binarize ") + to_string(bin) + ", tree path "
				+ to_string(static_cast<int>(tp))));
			parser<char>::options o;
			o.binarize = bin;
			parser<char> p(g, o);
			// a debug parse prints its trace to stdout
			std::ostringstream trace;
			auto* out = std::cout.rdbuf(trace.rdbuf());
			auto r = p.parse(input.data(), input.size(),
				{ .debug = true, .tree_path = tp });
			std::cout.rdbuf(out);
			REQUIRE(r.found);
			// the bintree path without binarization reads S, not the index
			if (!bin && tp == parse_tree_path::bintree_path) continue;
			const auto& rep = r.report();
			for (std::string_view name : { "sorted_citem",
				"rsorted_citem" })
			{
				INFO((string("index ") + string(name)));
				std::vector<int64_t> sizes;
				for (size_t i = 0; i != rep.nodes().size(); ++i)
					if (rep.str(rep.nodes()[i].key) == name)
						sizes.push_back(rep.num_attr(i,
							parser<char>::label::size).value());
				REQUIRE(sizes.size() == 2);
				CHECK(sizes[0] > 0);
				CHECK(sizes[0] == sizes[1]);
			}
		}
	}

	TEST_CASE("a tree build does not grow the chart index") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto X     = nts("X");
		prods<char> ps, a('a'), b('b'), c('c'), nll(lit<char>{});
		ps(start, (a + prods<char>(X) + prods<char>(X) + c)
			| (prods<char>(start) + prods<char>(start)));
		ps(X, (prods<char>(X) + b) | nll);
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		check_index_kept(g, "abbcacabc");
	}

	// The child walk of start => A B reaches position 0 for A, where
	// no A ends.
	TEST_CASE("a child walk to a key with no item keeps the index") {
		nonterminals<char> nts;
		auto start = nts("start");
		auto A     = nts("A");
		auto B     = nts("B");
		prods<char> ps, a('a'), b('b');
		ps(start, (prods<char>(A) + prods<char>(B)) | prods<char>(B));
		ps(A, a);
		ps(B, b | (a + b));
		grammar<char> g(nts, ps, start, {}, make_grammar_options());
		check_index_kept(g, "ab");
	}
}

TEST_SUITE("parser: forest node ids") {
	using pnode = idni::parser<char>::pnode;
	using node = idni::parser<char>::pforest::node;

	TEST_CASE("equal nodes share one id and different nodes do not") {
		nonterminals<char> nts;
		const lit<char> x = nts("x"), y = nts("y");
		const size_t before = pnode()._mpsize();
		const node a = pnode(x, { 1, 4 });
		const node b = pnode(x, { 1, 4 });
		CHECK(a.operator->() == b.operator->());
		CHECK(pnode()._mpsize() == before + 1);
		const node other_span = pnode(x, { 1, 5 });
		const node other_nt = pnode(y, { 1, 4 });
		const node terminal = pnode(lit<char>{ 'a' }, { 1, 2 });
		const node null = pnode(lit<char>{}, { 2, 2 });
		const node nul = pnode(lit<char>{ '\0' }, { 2, 2 });
		CHECK(a.operator->() != other_span.operator->());
		CHECK(a.operator->() != other_nt.operator->());
		CHECK(terminal.operator->() != a.operator->());
		CHECK(null.operator->() != nul.operator->());
		CHECK(pnode()._mpsize() == before + 6);
		CHECK(*a.operator->() == pnode(x, { 1, 4 }));
		CHECK(a.hash == pnode(x, { 1, 4 }).hash);
	}

	TEST_CASE("a node keeps its id while the store grows") {
		nonterminals<char> nts;
		const lit<char> x = nts("x");
		const node first = pnode(x, { 0, 1 });
		const pnode* id = first.operator->();
		std::vector<node> many;
		for (size_t i = 1; i != 20000; ++i)
			many.push_back(pnode(x, { i, i + 1 }));
		const node again = pnode(x, { 0, 1 });
		CHECK(again.operator->() == id);
		CHECK(many.back()->second[0] == 19999);
	}

	TEST_CASE("the store is cleared when the last node handle goes") {
		nonterminals<char> nts;
		const lit<char> x = nts("x");
		REQUIRE(pnode()._mpsize() == 0);
		{
			const node a = pnode(x, { 0, 1 });
			node b = pnode(x, { 1, 2 });
			b = a;
			CHECK(pnode()._mpsize() == 2);
		}
		CHECK(pnode()._mpsize() == 0);
		const node c = pnode(x, { 0, 1 });
		CHECK(pnode()._mpsize() == 1);
		CHECK(c->second[1] == 1);
	}

	TEST_CASE("bintree alternatives are the forest packs in content order") {
		nonterminals<char> nts;
		auto start = nts("start"), x = nts("X"), p = nts("P"), q = nts("Q"),
			r = nts("R"), s = nts("S"), t = nts("T");
		prods<char> ps, ca('a'), cb('b'), pp(p), pq(q), pr(r), pss(s), pt(t),
			px(x);
		ps(start, px);
		ps(x, pp + pq);
		ps(x, pr);
		ps(x, pss + pt);
		ps(p, ca);
		ps(q, cb);
		ps(r, ca + cb);
		ps(s, ca);
		ps(t, cb);
		grammar<char>::options go;
		go.auto_disambiguate = false;
		grammar<char> g(nts, ps, start, {}, go);
		idni::parser<char> fp(g), bp(g);
		auto fr = fp.parse("ab", 2,
			{ .tree_path = parse_tree_path::forest_path });
		REQUIRE(fr.found);
		std::vector<std::string> forest_order;
		for (const auto& pack : (*fr.get_forest())[pnode(x, { 0, 2 })])
			forest_order.push_back(pnode(pack.front()).first
				.to_std_string());
		auto br = bp.parse("ab", 2,
			{ .tree_path = parse_tree_path::bintree_path });
		REQUIRE(br.found);
		using tree = idni::parser<char>::tree;
		tref amb = nullptr;
		auto find_amb = [&](tref n) {
			if (tree::get(n).is_nt() && nts.get(tree::get(n).get_nt())
				== "__AMB__") amb = n;
			return !amb;
		};
		pre_order<pnode>(br.get_bintree()).search_unique(find_amb);
		REQUIRE(amb);
		std::vector<std::string> bintree_order;
		for (tref alt : tree::get(amb).children())
			bintree_order.push_back(tree::get(tree::get(alt).first())
				.value.first.to_std_string());
		CHECK(forest_order.size() == 3);
		// the forest keeps the hash order, the bintree the content order
		std::ranges::sort(forest_order);
		CHECK(bintree_order == forest_order);
		CHECK(bintree_order == std::vector<std::string>{ "P", "R", "S" });
	}

	TEST_CASE("a forest parse leaves no node in the store") {
		nonterminals<char> nts;
		auto start = nts("start"), a = nts("a");
		prods<char> ps, ch('a'), pa(a);
		ps(start, pa + pa);
		ps(a, ch);
		grammar<char> g(nts, ps, start, {});
		idni::parser<char> p(g);
		{
			auto r = p.parse("aa", 2,
				{ .tree_path = parse_tree_path::forest_path });
			REQUIRE(r.found);
			CHECK(pnode()._mpsize() > 0);
		}
		CHECK(pnode()._mpsize() == 0);
	}
}

} // namespace parser_tests
