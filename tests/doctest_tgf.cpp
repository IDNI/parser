// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for TGF grammar parsing - char terminals, literals, comments,
// EBNF (optional, zero-or-any, plus, asterisk, group), directives,
// TGF-syntax boolean operators (&, ~) and the bound grammar options.
//
// Stress tests live in doctest_stress.cpp.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "recoders.h"
#include "testing.h"
#include "grammar_inspector.h"
#include "tgf/parser_gen.h"

#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string_view>

using namespace std;
using namespace idni;

TEST_SUITE("tgf: unproductive nonterminals") {
	TEST_CASE("unproductive-error controls grammar load errors") {
		for (bool strict : { false, true })
		for (bool presplit : { false, true }) {
			CAPTURE(strict);
			CAPTURE(presplit);
			options_repository repo;
			options_scope scope(repo);
			REQUIRE(repo.declare(grammar_option_set()).has_value());
			REQUIRE(repo.find("unproductive-error"));
			CHECK_FALSE(repo.get<bool>("unproductive-error"));
			repo.set("unproductive-error", strict);
			CHECK(repo.get<bool>("unproductive-error") == strict);
			nonterminals<char> nts;
			const string src = "@highlight keyword : missing_kw.\n"
				"start => missing_rule | 'a'.\n";
			auto gr = presplit
				? tgf<char>::from_string_presplit(nts, src)
				: tgf<char>::from_string(nts, src);
			CHECK(gr.has_value() == !strict);
			CHECK(gr.has_error() == strict);
			ostringstream printed;
			gr.report().print(printed);
			for (const string name : { "missing_rule", "missing_kw" }) {
				CHECK(printed.str().find("name=" + name) != string::npos);
			}
		}
	}

	TEST_CASE("unproductive-error keeps the class and dynamic skips") {
		for (bool strict : { false, true })
		for (bool presplit : { false, true })
		for (const string src : {
			"@dynamic dyn.\n@highlight keyword : dyn.\nstart => dyn | 'a'.\n",
			"@use char class nosuchclass.\nstart => nosuchclass | 'a'.\n" }) {
			CAPTURE(strict);
			CAPTURE(presplit);
			CAPTURE(src);
			options_repository repo;
			options_scope scope(repo);
			REQUIRE(repo.declare(grammar_option_set()).has_value());
			REQUIRE(repo.find("unproductive-error"));
			repo.set("unproductive-error", strict);
			CHECK(repo.get<bool>("unproductive-error") == strict);
			nonterminals<char> nts;
			auto gr = presplit
				? tgf<char>::from_string_presplit(nts, src)
				: tgf<char>::from_string(nts, src);
			CHECK(gr.has_value() == (src.find("@dynamic") == 0));
			ostringstream printed;
			gr.report().print(printed);
			CHECK(printed.str().find(parser_strings::messages
				::unproductive_nonterminal) == string::npos);
		}
	}
}

// ---------------------------------------------------------------------------
// helpers - assert parse outcomes against a TGF grammar string
// ---------------------------------------------------------------------------

// Asserts: TGF compiles and `input` parses successfully. On rejection,
// FAIL_CHECK reports the error message. Ambiguity is checked via shadow parse.
template <typename T = char>
static void expect_tgf_parses(const char* g_tgf, const T* input,
	bool allow_ambiguity = false)
{
	basic_string<T> istr(input);
	nonterminals<T> nts;
	auto gr = tgf<T>::from_string(nts, basic_string<T>(g_tgf));
	if (!gr.has_value()) {
		FAIL_CHECK("TGF compile failed for grammar:\n" << g_tgf);
		return;
	}
	grammar<T> g = std::move(gr).value();
	if (g.size() == 0) {
		FAIL_CHECK("TGF produced empty grammar:\n" << g_tgf);
		return;
	}
	for (auto tree_path : {parse_tree_path::bintree_path,
			parse_tree_path::forest_path}) {
	parser<T> p(g);
	auto r = p.parse(istr.c_str(), istr.size(),
		{ .tree_path = tree_path, .enable_gc = false, .gc_lag = 1 });
	if (!r.found) {
		string msg = r.parse_error.to_str(
			parser<T>::error::info_lvl::INFO_BASIC);
		FAIL_CHECK("expected '" << to_std_string(istr)
			<< "' to parse, got error: '" << msg << "'");
		continue;
	}
	if (allow_ambiguity) continue;
	nonterminals<T> nts_shadow;
	auto gr_shadow = tgf<T>::from_string(nts_shadow, basic_string<T>(g_tgf));
	if (!gr_shadow.has_value()) continue;
	grammar<T> g_shadow = std::move(gr_shadow).value();
	set_grammar_option(g_shadow, "auto-disambiguate", false);
	parser<T> p_shadow(g_shadow);
	auto r_shadow = p_shadow.parse(istr.c_str(), istr.size(),
		{ .tree_path = tree_path, .enable_gc = false, .gc_lag = 1 });
	if (r_shadow.found && r_shadow.is_ambiguous())
		FAIL_CHECK("expected unambiguous parse for '"
			<< to_std_string(istr)
			<< "', shadow parse with auto_disambig=false is ambiguous");
	}
}

// Asserts: TGF compiles and `input` is rejected by it.
template <typename T = char>
static void expect_tgf_rejects(const char* g_tgf, const T* input) {
	basic_string<T> istr(input);
	nonterminals<T> nts;
	auto gr = tgf<T>::from_string(nts, basic_string<T>(g_tgf));
	if (!gr.has_value()) {
		FAIL_CHECK("TGF compile failed for grammar:\n" << g_tgf);
		return;
	}
	grammar<T> g = std::move(gr).value();
	if (g.size() == 0) {
		FAIL_CHECK("TGF produced empty grammar:\n" << g_tgf);
		return;
	}
	for (auto tree_path : {parse_tree_path::bintree_path,
			parse_tree_path::forest_path}) {
	parser<T> p(g);
	auto r = p.parse(istr.c_str(), istr.size(),
		{ .tree_path = tree_path, .enable_gc = false, .gc_lag = 1 });
	if (r.found)
		FAIL_CHECK("expected '" << to_std_string(istr)
			<< "' to be rejected, but parse succeeded");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: basic TGF parsing
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: basic") {

	TEST_CASE("comment-only TGF parses without crash") {
		// Should not throw or crash
		nonterminals<char> nts;
		tgf<char>::from_string(nts, string("	# TGF only with ws and ws_comment \n"));
	}

	TEST_CASE("single char terminal") {
		expect_tgf_parses(" start => 'a'. ", "a");
	}

	TEST_CASE("single string terminal") {
		expect_tgf_parses(" start => \"a\". ", "a");
	}

	TEST_CASE("two char terminals") {
		expect_tgf_parses(" start => 'a' 'b'. ", "ab");
	}

	TEST_CASE("two string terminals") {
		expect_tgf_parses(" start => \"a\" \"b\". ", "ab");
	}

	TEST_CASE("multi-char string terminal") {
		expect_tgf_parses(" start => \"ab\". ", "ab");
	}

	TEST_CASE("an empty string is the null literal") {
		expect_tgf_parses(" start => \"\". ", "");
		expect_tgf_parses(" start => 'a' \"\" 'b'. ", "ab");
	}

	TEST_CASE("an empty string with + loads") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			string(" start => 'a' | \"\"+ 'b'. "));
		REQUIRE(gr.has_value());
		expect_tgf_parses(" start => \"\"+. ", "");
		expect_tgf_parses(" start => \"\"*. ", "");
		expect_tgf_parses(" start => 'a' \"\"* 'b'. ", "ab");
	}

	TEST_CASE("an empty string with ? loads") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			string(" start => 'a' | \"\"? 'b'. "));
		REQUIRE(gr.has_value());
		expect_tgf_parses(" start => \"\"?. ", "");
	}

	TEST_CASE("an empty string with . loads") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			string(" start => 'a' | \"\". "));
		REQUIRE(gr.has_value());
		expect_tgf_parses(" start => 'a' | \"\". ", "a");
		expect_tgf_parses(" start => 'a' | \"\". ", "");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: literals
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: literals") {

	TEST_CASE("literal rule") {
		expect_tgf_parses(
			"	start  => \"hi\". \n"
		, "hi");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: comments
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: comments") {

	TEST_CASE("comment with tabs") {
		expect_tgf_parses(
			"	#	comment	with	tabs	\n"
			"	start  => '1'. \n"
		, "1");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: ambiguous grammar with nulls
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: ambiguous with nulls") {

	TEST_CASE("A B & D C") {
		// intentionally ambiguous (multiple null splits)
		expect_tgf_parses(
			"	start => A B & D C. \n"
			"	A  => 'a' A     | null. \n"
			"	B  => 'b' B 'c' | null. \n"
			"	C  => 'c' C     | null. \n"
			"	D  => 'a' D 'b' | null. \n"
		, "abc", true);
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: EBNF - optional
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: ebnf optional") {

	TEST_CASE("optional with nonterminal") {
		expect_tgf_parses(
			"	start  => binary [ two ]. \n"
			"	binary => '0' | '1'. \n"
			"	two    => '2'. \n"
		, "02");
	}

	TEST_CASE("optional terminal with both present") {
		expect_tgf_parses(
			"	start  => '1' [ '0' ] '1'. \n"
		, "11");
	}

	TEST_CASE("optional terminal with none") {
		expect_tgf_parses(
			"	start  => [ '0' ]. \n"
		, "");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: EBNF - zero or any (curly braces)
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: ebnf zero or any") {

	TEST_CASE("long binary") {
		expect_tgf_parses(
			"	start  => { binary } | { two }. \n"
			"	binary => '0' | '1'. \n"
			"	two    => '2'. \n"
		, "0101010100001001111");
	}

	TEST_CASE("zero or more terminals between anchors") {
		expect_tgf_parses(
			"	start  => '1' { '0' } '1'. \n"
		, "1000001");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: EBNF - plus
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: ebnf plus") {

	TEST_CASE("digit plus") {
		expect_tgf_parses(
			"	@use char classes digit. \n"
			"	start  => digit+. \n"
		, "1382746358690");
	}

	TEST_CASE("letter plus between anchors") {
		expect_tgf_parses(
			"	start  => 'a' 'b'+ 'c'. \n"
		, "abbbc");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: EBNF - asterisk
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: ebnf asterisk") {

	TEST_CASE("digit asterisk") {
		expect_tgf_parses(
			"	@use char classes digit. \n"
			"	start  => digit*. \n"
		, "1382746358690");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: EBNF - group
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: ebnf group") {

	TEST_CASE("simple group") {
		expect_tgf_parses(
			"	start  => '1' ( '0' ) '1'. \n"
		, "101");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: EBNF - group plus
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: ebnf group plus") {

	TEST_CASE("group plus") {
		expect_tgf_parses(
			"	start  => '1' ( '0' '0' )+ '1'. \n"
		, "100001");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: EBNF - group asterisk
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: ebnf group asterisk") {

	TEST_CASE("group asterisk with zero matches") {
		expect_tgf_parses(
			"	start  => '1' ( '0' '0' )* '1'. \n"
		, "11");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: directives
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: directives") {

	TEST_CASE("start directive") {
		// intentionally ambiguous: S S S vs S S can both derive "111"
		expect_tgf_parses(
			"	@start S. \n"
			"	S  => S S S | S S | '1'. \n"
		, "111", true);
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: @escape selects the escape profile of the terminals
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: @escape directive") {

	// The load report of `src`, from both loads. Empty when both load.
	static vector<string> escape_load_errors(const string& src) {
		vector<string> errors;
		for (bool presplit : { false, true }) {
			nonterminals<char> nts;
			auto gr = presplit
				? tgf<char>::from_string_presplit(nts, src)
				: tgf<char>::from_string(nts, src);
			if (gr.has_value()) continue;
			ostringstream printed;
			gr.report().print(printed);
			errors.push_back(printed.str());
		}
		return errors;
	}

	TEST_CASE("@escape json refuses a \\x escape") {
		auto errors = escape_load_errors(
			"@escape json.\nstart => \"\\x41\".\n");
		REQUIRE(errors.size() == 2);
		for (const auto& e : errors) CHECK(e.find("\\x") != string::npos);
	}

	TEST_CASE("@escape json accepts plain text and its own escapes") {
		expect_tgf_parses("@escape json.\nstart => \"A\".\n", "A");
		expect_tgf_parses("@escape json.\nstart => \"\\n\\u0041\".\n",
			"\nA");
		expect_tgf_parses("@escape json.\nstart => '\\''.\n", "'");
	}

	TEST_CASE("@escape csv refuses each backslash escape") {
		for (const string src : { "@escape csv.\nstart => \"\\n\".\n",
			"@escape csv.\nstart => '\\n'.\n" })
		{
			CAPTURE(src);
			auto errors = escape_load_errors(src);
			REQUIRE(errors.size() == 2);
			for (const auto& e : errors) CHECK(e.find(parser_strings
				::messages::escape_not_in_profile) != string::npos);
		}
		expect_tgf_parses("@escape csv.\nstart => \"a,b\".\n", "a,b");
	}

	TEST_CASE("no @escape keeps the tgf escapes") {
		expect_tgf_parses("start => \"\\x41\\a\".\n", "A\a");
		expect_tgf_parses("@escape tgf.\nstart => \"\\x41\".\n", "A");
		expect_tgf_parses("@escape c_like.\nstart => \"\\x41\".\n", "A");
	}

	TEST_CASE("an unknown profile name is an error with the name") {
		auto errors = escape_load_errors(
			"@escape nope.\nstart => \"a\".\n");
		REQUIRE(errors.size() == 2);
		const string msg(parser_strings::messages::unknown_escape_profile);
		for (const auto& e : errors) {
			const size_t first = e.find(msg);
			CHECK(first != string::npos);
			CHECK(e.find(msg, first + 1) == string::npos);
			CHECK(e.find("nope") != string::npos);
		}
	}

	TEST_CASE("the last @escape wins for the whole file") {
		expect_tgf_parses("@escape json.\n@escape tgf.\n"
			"start => \"\\x41\".\n", "A");
		CHECK(escape_load_errors("start => \"\\x41\".\n@escape json.\n")
			.size() == 2);
		CHECK(escape_load_errors("@escape json.\nstart => \"\\x41\".\n"
			"@escape tgf.\n").empty());
	}

	TEST_CASE("both loads give the same grammar") {
		// the pair is an error under tgf, so only the prescan loads it
		const string src = "start => \"\\uD83D\\uDE00\" | b.\n"
			"@escape json.\nb => \"\\u00e9\".\n";
		vector<string> printed;
		for (bool presplit : { false, true }) {
			nonterminals<char> nts;
			auto gr = presplit
				? tgf<char>::from_string_presplit(nts, src)
				: tgf<char>::from_string(nts, src);
			REQUIRE(gr.has_value());
			ostringstream out;
			gr.value().print_internal_grammar(out);
			printed.push_back(out.str());
		}
		CHECK(printed[0] == printed[1]);
	}

	TEST_CASE("@escape json decodes a surrogate pair") {
		nonterminals<char, char32_t> nts;
		auto gr = tgf<char, char32_t>::from_string(nts,
			"@escape json.\nstart => \"\\uD83D\\uDE00\".\n");
		REQUIRE(gr.has_value());
		grammar<char, char32_t> g = std::move(gr).value();
		parser<char, char32_t>::options o;
		o.codec.decode = idni::utf8_to_u32_conv;
		o.codec.encode = idni::u32_to_utf8_conv;
		parser<char, char32_t> p(g, o);
		const string smile = "\xF0\x9F\x98\x80";
		CHECK(p.parse(smile.c_str(), smile.size()).found);
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: boolean operators in TGF syntax (&, ~)
//
// Verifies the TGF lexer/parser correctly produces conjunction and negation
// productions (parses the operators, builds the right tree). Boolean
// *semantics* are exercised in doctest_boolean_grammar.cpp.
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: boolean operators") {

	TEST_CASE("conjunction with negation accepts matching alternative") {
		// start => X & ~'b'.  X => 'a' | 'b'.
		// "a" matches X (via 'a' alt), and is not 'b', so accepted.
		expect_tgf_parses(
			"	start => X & ~'b'. \n"
			"	X     => 'a' | 'b'. \n"
		, "a");
	}

	TEST_CASE("conjunction with negation rejects negated alternative") {
		// "b" matches X (via 'b' alt) but also matches ~'b' negation
		// → conjunction fails.
		expect_tgf_rejects(
			"	start => X & ~'b'. \n"
			"	X     => 'a' | 'b'. \n"
		, "b");
	}

	TEST_CASE("negation alone (no conjunction) is invalid grammar form") {
		// Both `'a'` and `'a' & ~'b'` match input "a", so the grammar
		// is ambiguous; auto-disambiguate picks one.
		expect_tgf_parses(
			"	start => 'a' | ('a' & ~'b'). \n"
		, "a", /*allow_ambiguity=*/true);
	}

	TEST_CASE("conjunction of two positive nonterminals") {
		// "a" matches both A and B → accepted. Conjunction nodes are
		// considered ambiguous in the bool-grammar internal forest.
		expect_tgf_parses(
			"	start => A & B. \n"
			"	A     => 'a' | 'b'. \n"
			"	B     => 'a' | 'c'. \n"
		, "a", /*allow_ambiguity=*/true);
	}

	TEST_CASE("conjunction of two positive nonterminals - disjoint match") {
		// "b" matches A but not B → conjunction fails.
		expect_tgf_rejects(
			"	start => A & B. \n"
			"	A     => 'a' | 'b'. \n"
			"	B     => 'a' | 'c'. \n"
		, "b");
	}
}

// ---------------------------------------------------------------------------
// comment pattern: "/*" ((printable|space) & ~"*/")* "*/"
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: comment negation") {

	const char* comment_grammar =
		"@use char classes printable, space. \n"
		"start   => comment. \n"
		"comment => \"/*\" "
			"((printable | space) & ~\"*/\")* "
			"\"*/\". \n";

	TEST_CASE("empty body") {
		expect_tgf_parses(comment_grammar, "/**/", true);
	}

	TEST_CASE("body with text") {
		expect_tgf_parses(comment_grammar, "/* hello */", true);
		expect_tgf_parses(comment_grammar, "/* hello world */", true);
	}

	TEST_CASE("star inside body") {
		expect_tgf_parses(comment_grammar, "/* a * b */", true);
	}

	TEST_CASE("slash inside body") {
		expect_tgf_parses(comment_grammar, "/* a / b */", true);
	}

	TEST_CASE("nested-looking stars and slashes") {
		expect_tgf_parses(comment_grammar, "/* /*** */ **/ */", true);
	}

	TEST_CASE("greedy rule also works (Earley backtracks)") {
		const char* greedy_grammar =
			"@use char classes printable, space. \n"
			"start   => comment. \n"
			"comment => \"/*\" "
				"(printable | space)* "
				"\"*/\". \n";
		expect_tgf_parses(greedy_grammar, "/* */", true);
		expect_tgf_parses(greedy_grammar, "/* hello */", true);
		// Earley parser finds a non-greedy split, so this works too
		expect_tgf_parses(greedy_grammar, "/* */ */", true);
	}

	TEST_CASE("cc-grammar: (cc | ((cc cc) & ~*/))* prevents */ as pair") {
		const char* cc_grammar =
			"@use char classes printable, space. \n"
			"start   => comment. \n"
			"cc      => printable | space. \n"
			"comment => \"/*\" "
				"( cc | ((cc cc) & ~\"*/\") )* "
				"\"*/\". \n";
		expect_tgf_parses(cc_grammar, "/**/", true);
		expect_tgf_parses(cc_grammar, "/* hello */", true);
		expect_tgf_parses(cc_grammar, "/* a * b */", true);
		expect_tgf_parses(cc_grammar, "/* a / b */", true);
		expect_tgf_parses(cc_grammar, "/* /*** */ **/ */", true);
		// does it reject invalid input?
		expect_tgf_rejects(cc_grammar, "/* unterminated");
		// nested-looking: each "/*" is 2 single chars, "*/" terminates
		expect_tgf_parses(cc_grammar,
			"/*  /* /* /* */ */ */ /*  */", true);

		// empirically verify: parse and inspect terminals to confirm
		// the first */ is body chars, not the terminator
		nonterminals<char> nts_cc;
		auto gr_cc = tgf<char>::from_string(nts_cc, string(cc_grammar));
		REQUIRE(gr_cc.has_value());
		grammar<char> g = std::move(gr_cc).value();
		for (auto tree_path : {parse_tree_path::bintree_path,
				parse_tree_path::forest_path}) {
		parser<char> p(g);
		// "/* */ */" has two */ sequences - first is body, last is terminator
		auto r = p.parse("/* */ */", 8,
			{ .tree_path = tree_path, .enable_gc = false, .gc_lag = 1 });
		REQUIRE(r.found);
		auto terms = r.get_terminals();
		string tstr = to_std_string(terms);
		CHECK(tstr == "/* */ */");
		// find first */ - should be at position 3 (body content)
		auto pos1 = tstr.find("*/");
		CHECK(pos1 == 3u);
		// find second */ - should be at position 6 (terminator)
		auto pos2 = tstr.find("*/", pos1 + 2);
		CHECK(pos2 == 6u);
		}
	}
}

// ---------------------------------------------------------------------------
// char-class nonterminal ordering (nul + CC must precede other symbols)
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: char class nonterminal ordering") {
	static void check_cc_nt_ordering(const grammar<char>& g,
		nonterminals<char>& nts)
	{
		grammar_inspector<char, char> gi(g);
		const auto& names = gi.nts();
		REQUIRE(names.size() >= 4);
		CHECK(names.get(0) == "");
		CHECK(names.get(1) == "digit");
		CHECK(names.get(2) == "space");
		CHECK(gi.cc_fns().is_fn(1));
		CHECK(gi.cc_fns().is_fn(2));
		CHECK(nts.get("__") > 2);
		CHECK(nts.get("_") > 2);
	}

	TEST_CASE("from_string: nul and char classes precede trim symbols") {
		const char* g_tgf =
			"@use char class digit, space.\n"
			"@trim __, _.\n"
			"start => digit _ __.\n"
			"_ => space.\n"
			"__ => space space.\n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(g_tgf));
		REQUIRE(gr.has_value());
		check_cc_nt_ordering(gr.value(), nts);
	}

	TEST_CASE("from_string_presplit: nul and char classes precede trim symbols") {
		const char* g_tgf =
			"@use char class digit, space.\n"
			"@trim __, _.\n"
			"start => digit _ __.\n"
			"_ => space.\n"
			"__ => space space.\n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string_presplit(nts, string(g_tgf));
		REQUIRE(gr.has_value());
		check_cc_nt_ordering(gr.value(), nts);
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: grammar options
// ---------------------------------------------------------------------------

static const char* options_tgf =
	"start => x ws x.\n"
	"x => 'x'.\n"
	"ws => ' '.\n";

static grammar<char> options_grammar(nonterminals<char>& nts) {
	auto gr = tgf<char>::from_string(nts, string(options_tgf));
	REQUIRE(gr.has_value());
	return std::move(gr).value();
}

static string text_of(options_repository& repo, string_view name) {
	auto t = repo.get_text(name);
	REQUIRE(t.has_value());
	return t.value();
}

static size_t id_of(const nonterminals<char>& nts, const string& name) {
	auto id = nts.find(name);
	REQUIRE(id.has_value());
	return *id;
}

TEST_SUITE("grammar options") {

	TEST_CASE("bind_options binds the grammar fields") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		REQUIRE(g.bind_options().has_value());
		CHECK(text_of(repo, "trim") == "");
		REQUIRE(repo.set_text("trim", "ws").has_value());
		CHECK(g.opt().shaping.to_trim == set<size_t>{ id_of(nts, "ws") });
		CHECK(text_of(repo, "trim") == "ws");
		REQUIRE(repo.set_text("inline", "start > x").has_value());
		CHECK(g.opt().shaping.to_inline == set<vector<size_t>>{
			{ id_of(nts, "start"), id_of(nts, "x") } });
		CHECK(text_of(repo, "inline") == "start > x");
		repo.set("auto-disambiguate", false);
		CHECK(!g.opt().auto_disambiguate);
		REQUIRE(repo.set_text("enabled-productions", "a, b").has_value());
		CHECK(g.opt().enabled_guards == set<string>{ "a", "b" });
		REQUIRE(repo.set_text("derive-char-classes", "false").has_value());
		CHECK(!g.opt().derive_char_classes);
	}

	TEST_CASE("a name the grammar does not have is an error") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		REQUIRE(g.bind_options().has_value());
		const size_t size = nts.size();
		auto r = repo.set_text("trim", "nope");
		CHECK(r.has_error());
		ostringstream printed;
		r.report().print(printed);
		CHECK(printed.str().find("nope") != string::npos);
		CHECK(g.opt().shaping.to_trim.empty());
		CHECK(nts.size() == size);
	}

	TEST_CASE("a write before the bind goes into the field") {
		options_repository repo;
		options_scope scope(repo);
		REQUIRE(repo.declare(grammar_option_set()).has_value());
		REQUIRE(repo.set_text("trim", "ws").has_value());
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		REQUIRE(g.bind_options().has_value());
		CHECK(g.opt().shaping.to_trim == set<size_t>{ id_of(nts, "ws") });
	}

	TEST_CASE("a moved grammar keeps its options bound") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		REQUIRE(g.bind_options().has_value());
		grammar<char> g2 = std::move(g);
		REQUIRE(repo.set_text("trim", "x").has_value());
		CHECK(g2.opt().shaping.to_trim == set<size_t>{ id_of(nts, "x") });
	}

	TEST_CASE("a surface of the tool stays for the next grammar") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		{
			grammar<char> g = options_grammar(nts);
			REQUIRE(g.bind_options().has_value());
			REQUIRE(repo.add_surface("trim", { "parse", 't' })
				.has_value());
		}
		grammar<char> g2 = options_grammar(nts);
		CHECK(g2.bind_options().has_value());
	}

	TEST_CASE("the last value stays after the grammar ends") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		{
			grammar<char> g = options_grammar(nts);
			REQUIRE(g.bind_options().has_value());
			REQUIRE(repo.set_text("trim", "ws").has_value());
		}
		CHECK(text_of(repo, "trim") == "ws");
	}

	static diagnostics::result<grammar<char>> load(nonterminals<char>& nts,
		const string& directives)
	{
		return tgf<char>::from_string(nts, directives + options_tgf);
	}

	TEST_CASE("the reader writes a directive into the grammar") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = load(nts, "@trim ws.\n");
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		CHECK(g.opt().shaping.to_trim == set<size_t>{ id_of(nts, "ws") });
		REQUIRE(g.bind_options().has_value());
		CHECK(text_of(repo, "trim") == "ws");
	}

	TEST_CASE("a directive name the grammar does not have fails the load") {
		nonterminals<char> nts;
		auto gr = load(nts, "@trim nope.\n");
		CHECK(!gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find("nope") != string::npos);
	}

	TEST_CASE("@enable and @disable edit the enabled productions in order") {
		nonterminals<char> nts;
		auto gr = load(nts, "@enable a.\n@disable a.\n");
		REQUIRE(gr.has_value());
		CHECK(gr.value().opt().enabled_guards.empty());
	}

	TEST_CASE("the bind pushes a value stored before it") {
		options_repository repo;
		options_scope scope(repo);
		REQUIRE(repo.declare(grammar_option_set()).has_value());
		REQUIRE(repo.set_text("trim", "x").has_value());
		nonterminals<char> nts;
		auto gr = load(nts, "@trim ws.\n");
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		CHECK(g.opt().shaping.to_trim == set<size_t>{ id_of(nts, "ws") });
		REQUIRE(g.bind_options().has_value());
		CHECK(g.opt().shaping.to_trim == set<size_t>{ id_of(nts, "x") });
	}

	static bool parses(parser<char>& p, const string& in) {
		return p.parse(in.c_str(), in.size()).found;
	}

	TEST_CASE("start is a grammar option") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = load(nts, "@start x.\n");
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.bind_options().has_value());
		parser<char> p(g);
		CHECK(text_of(repo, "start") == "x");
		CHECK(parses(p, "x"));
		REQUIRE(repo.set_text("start", "start").has_value());
		CHECK(text_of(repo, "start") == "start");
		CHECK(parses(p, "x x"));
		auto r = repo.set_text("start", "nope");
		CHECK(r.has_error());
		ostringstream printed;
		r.report().print(printed);
		CHECK(printed.str().find("nope") != string::npos);
		CHECK(repo.set_text("start", "").has_error());
		CHECK(text_of(repo, "start") == "start");
	}

	TEST_CASE("char-classes loads the classes and a rename") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			string("@use char class alpha.\nstart => alpha | d.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.bind_options().has_value());
		parser<char> p(g);
		CHECK(text_of(repo, "char-classes") == "alpha");
		CHECK(!parses(p, "5"));
		REQUIRE(repo.set_text("char-classes", "alpha, digit as d")
			.has_value());
		CHECK(text_of(repo, "char-classes") == "alpha, digit as d");
		CHECK(parses(p, "5"));
		CHECK(parses(p, "a"));
		CHECK(repo.set_text("char-classes", "nosuch").has_error());
		CHECK(text_of(repo, "char-classes") == "alpha, digit as d");
	}

	TEST_CASE("highlight holds one entry per name") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = load(nts, "@highlight keyword : x, ws.\n");
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.bind_options().has_value());
		CHECK(text_of(repo, "highlight") == "keyword: x, keyword: ws");
		REQUIRE(repo.set_text("highlight", "keyword: x, operator: ws")
			.has_value());
		using pairs = vector<pair<string, vector<string>>>;
		CHECK(g.opt().highlights == pairs{ { "keyword", { "x" } },
			{ "operator", { "ws" } } });
		CHECK(text_of(repo, "highlight") == "keyword: x, operator: ws");
		CHECK(repo.set_text("highlight", "nosuch: x").has_error());
	}

	TEST_CASE("highlight-auto is the flag of @highlight auto") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = load(nts, "@highlight auto.\n");
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		CHECK(g.opt().highlight_heuristics);
		REQUIRE(g.bind_options().has_value());
		repo.set("highlight-auto", false);
		CHECK(!g.opt().highlight_heuristics);
		CHECK(text_of(repo, "highlight-auto") == "false");
	}

	TEST_CASE("@highlight variant sets the head rule and the pattern") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = load(nts,
			"@highlight variant: x, start > (x) ws (x).\n");
		REQUIRE(gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(parser_strings::messages::
			highlight_variant_form) == string::npos);
		grammar<char> g = std::move(gr).value();
		using head_pattern = pair<string, string>;
		CHECK(g.opt().highlight_variant
			== head_pattern{ "x", "start > (x) ws (x)" });
		REQUIRE(g.bind_options().has_value());
		CHECK(text_of(repo, "highlight-variant")
			== "x, start > (x) ws (x)");
		REQUIRE(repo.set_text("highlight-variant", "ws, (ws)")
			.has_value());
		CHECK(g.opt().highlight_variant == head_pattern{ "ws", "(ws)" });
		CHECK(repo.set_text("highlight-variant", "ws").has_error());
		REQUIRE(repo.set_text("highlight-variant", "").has_value());
		CHECK(g.opt().highlight_variant == head_pattern{});
	}

	TEST_CASE("a presplit load knows a head rule after @highlight variant") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string_presplit(nts, string(
			"@highlight variant: x, (x).\n") + options_tgf);
		REQUIRE(gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(parser_strings::messages::
			unknown_highlight_variant_rule) == string::npos);
		CHECK(gr.value().opt().highlight_variant.first == "x");
	}

	TEST_CASE("a presplit load warns of an unknown head rule") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string_presplit(nts, string(
			"@highlight variant: nope, (x).\n") + options_tgf);
		REQUIRE(gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(parser_strings::messages::
			unknown_highlight_variant_rule) != string::npos);
		CHECK(gr.value().opt().highlight_variant.first.empty());
	}

	TEST_CASE("the last valid @highlight variant line wins") {
		nonterminals<char> nts;
		auto gr = load(nts, "@highlight variant: x, (x).\n"
			"@highlight variant: ws, (ws).\n"
			"@highlight variant: x.\n");
		REQUIRE(gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(parser_strings::messages::
			highlight_variant_form) != string::npos);
		using head_pattern = pair<string, string>;
		CHECK(gr.value().opt().highlight_variant
			== head_pattern{ "ws", "(ws)" });
	}

	TEST_CASE("a @highlight variant with no pattern gives a warning") {
		nonterminals<char> nts;
		auto gr = load(nts, "@highlight variant: x.\n");
		REQUIRE(gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(parser_strings::messages::
			highlight_variant_form) != string::npos);
		CHECK(gr.value().opt().highlight_variant.first.empty());
	}

	TEST_CASE("an unknown head rule of @highlight variant gives a warning") {
		nonterminals<char> nts;
		auto gr = load(nts, "@highlight variant: nope, (x).\n");
		REQUIRE(gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(parser_strings::messages::
			unknown_highlight_variant_rule) != string::npos);
		CHECK(printed.str().find("nope") != string::npos);
		CHECK(gr.value().opt().highlight_variant.first.empty());
	}

	TEST_CASE("dynamic holds one entry per value") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@dynamic tn defaults a.\n@dynamic other.\n"
			"start => tn | other.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.bind_options().has_value());
		parser<char> p(g);
		CHECK(text_of(repo, "dynamic") == "other=, tn=a");
		CHECK(parses(p, "a"));
		CHECK(!parses(p, "b"));
		REQUIRE(repo.set_text("dynamic", "other=, tn=a, tn=b")
			.has_value());
		CHECK(text_of(repo, "dynamic") == "other=, tn=a, tn=b");
		CHECK(parses(p, "b"));
		REQUIRE(repo.set_text("dynamic", "tn=b").has_value());
		CHECK(text_of(repo, "dynamic") == "tn=b");
		CHECK(!parses(p, "a"));
		CHECK(parses(p, "b"));
		CHECK(repo.set_text("dynamic", "noeq").has_error());
	}

	TEST_CASE("an empty @dynamic value is a load error that names it") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@dynamic empty_tn defaults \"\".\nstart => empty_tn.\n"));
		CHECK(!gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(
			parser_strings::messages::dynamic_empty_value)
				!= string::npos);
		CHECK(printed.str().find("empty_tn") != string::npos);
	}

	TEST_CASE("a @dynamic name in @highlight gives no unproductive warning") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@dynamic dyn_kw.\n"
			"@highlight keyword : dyn_kw, missing_kw.\n"
			"start => dyn_kw | 'a'.\n"));
		REQUIRE(gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		const string unproductive(
			parser_strings::messages::unproductive_nonterminal);
		CHECK(printed.str().find(unproductive + " (name=missing_kw)")
			!= string::npos);
		CHECK(printed.str().find(unproductive + " (name=dyn_kw)")
			== string::npos);
	}

	TEST_CASE("the default of start is start") {
		options_repository repo;
		options_scope scope(repo);
		REQUIRE(repo.declare(grammar_option_set()).has_value());
		CHECK(text_of(repo, "start") == "start");
	}

	static const string variant_productions =
		"start[a] => 'a'.\nstart[b] => 'b'.\n";
	static const string variants_tgf =
		"@variants va: a; vb: b.\n" + variant_productions;

	// A grammar of variants_tgf with @p directives before it, bound to
	// the current repository.
	static grammar<char> variant_grammar(nonterminals<char>& nts,
		const string& directives = {})
	{
		auto gr = tgf<char>::from_string(nts, directives + variants_tgf);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.bind_options().has_value());
		return g;
	}

	TEST_CASE("the first profile is the default") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = variant_grammar(nts);
		parser<char> p(g);
		CHECK(text_of(repo, "variants") == "va=a, vb=b");
		CHECK(text_of(repo, "variant") == "va");
		CHECK(g.opt().enabled_guards == set<string>{ "a" });
		CHECK(parses(p, "a"));
		CHECK(!parses(p, "b"));
	}

	TEST_CASE("@variant selects a profile of guards") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = variant_grammar(nts, "@variant vb.\n");
		parser<char> p(g);
		CHECK(text_of(repo, "variant") == "vb");
		CHECK(g.opt().enabled_guards == set<string>{ "b" });
		CHECK(parses(p, "b"));
		CHECK(!parses(p, "a"));
		REQUIRE(repo.set_text("variant", "va").has_value());
		CHECK(g.opt().enabled_guards == set<string>{ "a" });
		CHECK(parses(p, "a"));
		CHECK(!parses(p, "b"));
	}

	TEST_CASE("@variant takes a name with an underscore") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@variants a: x; b_c: y.\n@variant b_c.\n"
			"start[x] => 'x'.\nstart[y] => 'y'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.bind_options().has_value());
		CHECK(text_of(repo, "variant") == "b_c");
		CHECK(g.opt().enabled_guards == set<string>{ "y" });
	}

	TEST_CASE("a second @variants adds a profile") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, "@variants va: a; vb: b.\n"
			"@variants vc: a, b.\n" + variant_productions);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.bind_options().has_value());
		CHECK(text_of(repo, "variants") == "va=a, vb=b, vc=a, vc=b");
		CHECK(text_of(repo, "variant") == "va");
		REQUIRE(repo.set_text("variant", "vc").has_value());
		CHECK(g.opt().enabled_guards == set<string>{ "a", "b" });
	}

	TEST_CASE("a write of enabled-productions names its profile or none") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = variant_grammar(nts);
		REQUIRE(repo.set_text("enabled-productions", "b").has_value());
		CHECK(text_of(repo, "variant") == "vb");
		REQUIRE(repo.set_text("enabled-productions", "a, b")
			.has_value());
		CHECK(text_of(repo, "variant") == "");
	}

	TEST_CASE("an unknown variant is an error that changes nothing") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = variant_grammar(nts);
		auto r = repo.set_text("variant", "nope");
		CHECK(r.has_error());
		ostringstream printed;
		r.report().print(printed);
		CHECK(printed.str().find("nope") != string::npos);
		CHECK(text_of(repo, "variant") == "va");
		CHECK(g.opt().enabled_guards == set<string>{ "a" });
	}

	TEST_CASE("a profile named twice is a load error") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"@variants va: b.\n" + variants_tgf);
		CHECK(!gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(
			parser_strings::messages::variant_defined_twice)
				!= string::npos);
		CHECK(printed.str().find("va") != string::npos);
	}

	TEST_CASE("@variants without a colon is a load error") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"@variants a b.\n" + variant_productions);
		CHECK(!gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(
			parser_strings::messages::invalid_variant_profile)
				!= string::npos);
	}

	TEST_CASE("two profiles may share one set of guards") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = variant_grammar(nts);
		REQUIRE(repo.set_text("variants", "va=a, vc=a").has_value());
		CHECK(text_of(repo, "variants") == "va=a, vc=a");
		REQUIRE(repo.set_text("variant", "vc").has_value());
		CHECK(text_of(repo, "enabled-productions") == "a");
		CHECK(text_of(repo, "variant") == "vc");
		REQUIRE(repo.set_text("enabled-productions", "a").has_value());
		CHECK(text_of(repo, "variant") == "vc");
		REQUIRE(repo.set_text("enabled-productions", "b").has_value());
		CHECK(text_of(repo, "variant") == "");
		REQUIRE(repo.set_text("enabled-productions", "a").has_value());
		CHECK(text_of(repo, "variant") == "va");
		REQUIRE(repo.set_text("variants", "va=a, vb=b, vc=a")
			.has_value());
		REQUIRE(repo.set_text("variant", "vb").has_value());
		REQUIRE(repo.set_text("enabled-productions", "a").has_value());
		CHECK(text_of(repo, "variant") == "va");
	}

	TEST_CASE("set_variant selects a profile by name") {
		const string src = "@variants va: a; vc: a.\n"
			+ variant_productions;
		auto check = [](grammar<char>& g) {
			REQUIRE(g.set_variant("vc").has_value());
			CHECK(g.opt().variant == "vc");
			CHECK(g.opt().enabled_guards == set<string>{ "a" });
			auto r = g.set_variant("nosuch");
			CHECK(r.has_error());
			ostringstream printed;
			r.report().print(printed);
			CHECK(printed.str().find(
				parser_strings::messages::unknown_variant)
					!= string::npos);
			CHECK(g.opt().variant == "vc");
			CHECK(g.opt().enabled_guards == set<string>{ "a" });
		};
		SUBCASE("unbound") {
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, src);
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			check(g);
		}
		SUBCASE("bound") {
			options_repository repo;
			options_scope scope(repo);
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, src);
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			REQUIRE(g.bind_options().has_value());
			check(g);
			CHECK(text_of(repo, "variant") == "vc");
		}
	}

	TEST_CASE("set_variant keeps the grammar when the profile is the same") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, variants_tgf);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(g.set_variant("vb").has_value());
		parser<char> p(g);
		REQUIRE(g.set_variant("vb").has_value());
		CHECK(g.opt().variant == "vb");
		CHECK(g.opt().enabled_guards == set<string>{ "b" });
		CHECK(p.parse("b", 1).found);
		CHECK_FALSE(p.parse("a", 1).found);
		// the same name with other guards still rebuilds the profile
		g.set_enabled_productions({ "a" });
		REQUIRE(g.set_variant("vb").has_value());
		CHECK(g.opt().enabled_guards == set<string>{ "b" });
		CHECK(p.parse("b", 1).found);
		CHECK_FALSE(p.parse("a", 1).found);
	}

	TEST_CASE("@variant selects one of two profiles with one set of guards") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"@variants va: a; vc: a.\n@variant vc.\n"
			+ variant_productions);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		CHECK(g.opt().variant == "vc");
		REQUIRE(g.bind_options().has_value());
		CHECK(text_of(repo, "variant") == "vc");
		CHECK(g.opt().enabled_guards == set<string>{ "a" });
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: parser options
// ---------------------------------------------------------------------------

TEST_SUITE("parser options") {

	static bool parses(parser<char>& p, const string& in) {
		return p.parse(in.c_str(), in.size()).found;
	}

	TEST_CASE("bind_options binds the parse options") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		parser<char> p(g);
		REQUIRE(p.bind_options().has_value());
		CHECK(text_of(repo, "gc") == (parser<char>::parse_options{}
			.enable_gc ? "true" : "false"));
		REQUIRE(repo.set_text("gc", "false").has_value());
		CHECK(text_of(repo, "gc") == "false");
		REQUIRE(repo.set_text("gc-lag", "3").has_value());
		CHECK(text_of(repo, "gc-lag") == "3");
		CHECK(parses(p, "x x"));
	}

	TEST_CASE("error-verbosity and tree-path are texts") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		parser<char> p(g);
		REQUIRE(p.bind_options().has_value());
		CHECK(text_of(repo, "error-verbosity") == "detailed");
		REQUIRE(repo.set_text("error-verbosity", "root-cause")
			.has_value());
		CHECK(text_of(repo, "error-verbosity") == "root-cause");
		CHECK(repo.set_text("error-verbosity", "loud").has_error());
		CHECK(text_of(repo, "error-verbosity") == "root-cause");
		CHECK(text_of(repo, "tree-path") == "bintree");
		REQUIRE(repo.set_text("tree-path", "forest").has_value());
		CHECK(text_of(repo, "tree-path") == "forest");
		CHECK(parses(p, "x x"));
	}

	TEST_CASE("measure turns the other measure flags on") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		parser<char> p(g);
		REQUIRE(p.bind_options().has_value());
		const char* flags[] = { "measure-scopes", "measure-counters",
			"measure-forest", "measure-preprocess" };
		REQUIRE(repo.set_text("measure", "true").has_value());
		for (const char* f : flags) CHECK(text_of(repo, f) == "true");
		REQUIRE(repo.set_text("measure", "false").has_value());
		for (const char* f : flags) CHECK(text_of(repo, f) == "true");
	}

	TEST_CASE("a moved parser keeps its options bound") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		parser<char> p(g);
		REQUIRE(p.bind_options().has_value());
		parser<char> p2 = std::move(p);
		REQUIRE(repo.set_text("gc-lag", "5").has_value());
		CHECK(text_of(repo, "gc-lag") == "5");
		// the hook of measure runs only for a bound parser
		REQUIRE(repo.set_text("measure", "true").has_value());
		CHECK(text_of(repo, "measure-scopes") == "true");
		CHECK(parses(p2, "x x"));
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: parser generator
// ---------------------------------------------------------------------------

TEST_SUITE("parser generator") {

	TEST_CASE("an output directory that does not exist is an error") {
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		const string dir = (std::filesystem::temp_directory_path()
			/ "tgf-no-such-dir").string() + "/";
		REQUIRE(!std::filesystem::exists(dir));
		parser_gen_options gopt;
		gopt.output_dir = dir;
		gopt.name = "missing_dir_parser";
		auto r = generate_parser_cpp<char>("missing_dir.tgf", g, gopt);
		CHECK(!r.has_value());
		CHECK(r.has_error());
		ostringstream printed;
		r.report().print(printed);
		CHECK(printed.str().find(
			parser_strings::messages::cannot_open_file) != string::npos);
		CHECK(printed.str().find((std::filesystem::temp_directory_path()
			/ "tgf-no-such-dir" / "missing_dir_parser.generated.h").string())
			!= string::npos);
	}

	TEST_CASE("production IDs above 9999 print without excess padding") {
		nonterminals<char> nts;
		string source;
		for (size_t i = 0; i != 10001; ++i)
			source += "rule" + to_string(i) + " => 'a'.\n";
		auto gr = tgf<char>::from_string(nts, source);
		REQUIRE(gr.has_value());
		ostringstream out;
		gr.value().print_internal_grammar(out, "", true);
		CHECK(out.str().find("G10000:") != string::npos);
	}

	TEST_CASE("a generated parser keeps the variant profiles") {
		namespace fs = std::filesystem;
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@variants va: a; vc: a, b.\n@variant vc.\n"
			"start[a] => 'a'.\nstart[b] => 'b'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser_gen_options gopt;
		gopt.output_dir = fs::temp_directory_path().string() + "/";
		gopt.output = "variants_gen_test.generated.h";
		gopt.name = "variants_gen_test_parser";
		REQUIRE(generate_parser_cpp<char>("variants_gen_test.tgf", g, gopt)
			.has_value());
		const fs::path out = fs::path(gopt.output_dir) / gopt.output;
		ifstream in(out);
		REQUIRE(in.is_open());
		ostringstream text;
		text << in.rdbuf();
		in.close();
		fs::remove(out);
		const string s = text.str();
		CHECK(s.find(".variants = {") != string::npos);
		CHECK(s.find("{ \"va\", { \"a\" } }") != string::npos);
		CHECK(s.find("{ \"vc\", { \"a\", \"b\" } }") != string::npos);
		CHECK(s.find(".variant = \"vc\"") != string::npos);
	}

	TEST_CASE("a generated productions() fills its table in one static") {
		namespace fs = std::filesystem;
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string("start => 'a'.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser_gen_options gopt;
		gopt.output_dir = fs::temp_directory_path().string() + "/";
		gopt.output = "productions_gen_test.generated.h";
		gopt.name = "productions_gen_test_parser";
		REQUIRE(generate_parser_cpp<char>("productions_gen_test.tgf", g,
			gopt).has_value());
		const fs::path out = fs::path(gopt.output_dir) / gopt.output;
		ifstream in(out);
		REQUIRE(in.is_open());
		ostringstream text;
		text << in.rdbuf();
		in.close();
		fs::remove(out);
		const string s = text.str();
		// a flag set after the fill lets two first callers fill it twice
		CHECK(s.find("static bool loaded") == string::npos);
		CHECK(s.find("static idni::prods<char_type, terminal_type> p = [] {")
			!= string::npos);
		CHECK(s.find("\t}();\n\treturn p;\n") != string::npos);
	}

	TEST_CASE("a generated parser gets the source form of a prefix test") {
		namespace fs = std::filesystem;
		parser_gen_options gopt;
		gopt.output_dir = fs::temp_directory_path().string() + "/";
		gopt.output = "prefix_gen_test.generated.h";
		gopt.name = "prefix_gen_test_parser";
		REQUIRE(generate_parser_cpp_from_string<char>("prefix_gen_test.tgf",
			string("@use char classes any.\n"
				"start => any_run & ~(p any_run).\np => 'a'.\n"
				"any_run => null | any_run any.\n"), gopt).has_value());
		const fs::path out = fs::path(gopt.output_dir) / gopt.output;
		ifstream in(out);
		REQUIRE(in.is_open());
		ostringstream text;
		text << in.rdbuf();
		in.close();
		fs::remove(out);
		const string s = text.str();
		CHECK(regex_search(s, regex(R"(__N_\d+\(\d+\) +=> __E_start_\d+\(\d+\)\.)")));
		// the name table keeps each nonterminal, the rules name no prefix rule
		CHECK_FALSE(regex_search(s, regex(R"(//G\d+:[^\n]*__P_)")));
		CHECK(s.find("# prefix test") == string::npos);
	}

	TEST_CASE("an absolute --output is the path of the header") {
		namespace fs = std::filesystem;
		auto folder = idni::fs::temp_folder("tgf-gen-output");
		REQUIRE(folder.has_value());
		struct remove_guard {
			fs::path root;
			~remove_guard() { std::error_code ec; fs::remove_all(root, ec); }
		} guard{ fs::path(folder.value()) };
		const fs::path dir = guard.root / "dir", other = guard.root / "other";
		REQUIRE(fs::create_directories(dir));
		REQUIRE(fs::create_directories(other));
		const string grammar_file = (dir / "out_path.tgf").string();
		const auto gen = [&](const string& output_dir, const string& output) {
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, string("start => 'a'.\n"));
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			parser_gen_options gopt;
			gopt.output_dir = output_dir;
			gopt.output = output;
			gopt.name = "out_path_parser";
			gopt.header_only = false;
			auto r = generate_parser_cpp<char>(grammar_file, g, gopt);
			REQUIRE(r.has_value());
			return r.value();
		};
		const string header = (other / "abs.generated.h").string();
		const string source = (dir / "out_path_parser.generated.cpp")
			.string();
		SUBCASE("with --output-dir") {
			auto files = gen(dir.string(), header);
			CHECK(files.front() == header);
			CHECK(fs::exists(header));
			CHECK(fs::exists(source));
		}
		SUBCASE("without --output-dir") {
			auto files = gen("", header);
			CHECK(files.front() == header);
			CHECK(fs::exists(header));
			CHECK(fs::exists(source));
		}
		SUBCASE("a relative --output with --output-dir") {
			auto files = gen(other.string(), "rel.generated.h");
			CHECK(files.front() == (other / "rel.generated.h").string());
			CHECK(fs::exists(other / "rel.generated.h"));
			CHECK(fs::exists(other / "out_path_parser.generated.cpp"));
		}
		SUBCASE("a relative --output without --output-dir") {
			auto files = gen("", "rel.generated.h");
			CHECK(files.front() == (dir / "rel.generated.h").string());
			CHECK(fs::exists(dir / "rel.generated.h"));
			CHECK(fs::exists(source));
		}
	}

	TEST_CASE("gen writes each file into a folder with a UTF-8 name") {
		namespace fs = std::filesystem;
		auto folder = idni::fs::temp_folder("tgf-gen-utf8");
		REQUIRE(folder.has_value());
		struct remove_guard {
			fs::path root;
			~remove_guard() { std::error_code ec; fs::remove_all(root, ec); }
		} guard{ fs::path(folder.value()) };
		// the western code page of Windows holds only the first character
		const fs::path dir = guard.root
			/ fs::path(idni::fs::to_path("\xC3\xB6_\xE6\x97\xA5"));
		REQUIRE(fs::create_directories(dir));
		parser_gen_options gopt;
		gopt.name = "utf8_parser";
		gopt.header_only = false;
		gopt.builders = gopt.ast = gopt.printer = true;
		string grammar_file = "utf8.tgf";
		SUBCASE("from --output-dir") {
			gopt.output_dir = idni::fs::to_utf8(dir.native());
		}
		SUBCASE("from the path of the grammar") {
			grammar_file = idni::fs::to_utf8((dir / "utf8.tgf").native());
		}
		auto r = generate_parser_cpp_from_string<char>(grammar_file,
			string("start => 'a'.\n"), gopt);
		REQUIRE(r.has_value());
		vector<string> expected;
		for (const char* name : { "utf8_parser.generated.h",
			"utf8_parser_builders.generated.h",
			"utf8_parser_ast.generated.h",
			"utf8_parser_printer.generated.h",
			"utf8_parser.generated.cpp" })
		{
			CAPTURE(name);
			CHECK(fs::exists(dir / name));
			expected.push_back(idni::fs::to_utf8((dir / name).native()));
		}
		CHECK(r.value() == expected);
	}

#ifdef _WIN32
	TEST_CASE("gen writes beside a grammar in the current folder of a drive") {
		namespace fs = std::filesystem;
		auto folder = idni::fs::temp_folder("tgf-gen-drive");
		REQUIRE(folder.has_value());
		struct folder_guard {
			fs::path root, old = fs::current_path();
			~folder_guard() {
				std::error_code ec;
				fs::current_path(old, ec);
				fs::remove_all(root, ec);
			}
		} guard{ fs::path(folder.value()) };
		// the root of the drive has no such folder, so a wrong path opens
		// no file there
		const fs::path sub = guard.root.filename();
		REQUIRE(fs::create_directories(guard.root / sub));
		fs::current_path(guard.root);
		const string drive = guard.root.root_name().string();
		parser_gen_options gopt;
		gopt.name = "drive_parser";
		gopt.output = (sub / "x.generated.h").string();
		string grammar_file = drive + "x.tgf";
		SUBCASE("from the path of the grammar") {}
		SUBCASE("from --output-dir") {
			gopt.output_dir = drive;
			grammar_file = "x.tgf";
		}
		auto r = generate_parser_cpp_from_string<char>(grammar_file,
			string("start => 'a'.\n"), gopt);
		REQUIRE(r.has_value());
		CHECK(r.value() == vector<string>{ drive + gopt.output });
		CHECK(fs::exists(guard.root / sub / "x.generated.h"));
	}
#endif
}

// ---------------------------------------------------------------------------
// TEST SUITE: options detach
// ---------------------------------------------------------------------------

TEST_SUITE("options detach") {

	TEST_CASE("a grammar and a parser outlive their repository") {
		nonterminals<char> nts;
		grammar<char> g = options_grammar(nts);
		parser<char> p(g);
		{
			options_repository repo;
			options_scope scope(repo);
			REQUIRE(g.bind_options().has_value());
			REQUIRE(p.bind_options().has_value());
		}
		CHECK(grammar_inspector<char, char>(g).options_repo() == nullptr);
		// a dangling repository would make the unbind touch freed memory
		p.unbind_options();
		g.unbind_options();
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: UTF-8 grammar text
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: UTF-8 grammar text") {

	const string e_acute = "\xC3\xA9";
	const string smile = "\xF0\x9F\x98\x80";

	// Loads `g_tgf` as a char32_t grammar and parses the UTF-8 `input`
	// with the UTF-8 decoder, as the tgf tool does.
	static bool c32_parses(const string& g_tgf, const string& input) {
		nonterminals<char, char32_t> nts;
		auto gr = tgf<char, char32_t>::from_string(nts, g_tgf);
		REQUIRE(gr.has_value());
		grammar<char, char32_t> g = std::move(gr).value();
		parser<char, char32_t>::options o;
		o.codec.decode = idni::utf8_to_u32_conv;
		o.codec.encode = idni::u32_to_utf8_conv;
		parser<char, char32_t> p(g, o);
		return p.parse(input.c_str(), input.size()).found;
	}

	TEST_CASE("a raw UTF-8 character in a comment, a string and a char") {
		CHECK(c32_parses("# caf" + e_acute + " " + smile + "\n"
			"start => \"a\".\n", "a"));
		CHECK(c32_parses("start => \"caf" + e_acute + "\".\n",
			"caf" + e_acute));
		CHECK_FALSE(c32_parses("start => \"caf" + e_acute + "\".\n",
			"cafe"));
		CHECK(c32_parses("start => 'a' | '" + e_acute + "'.\n", e_acute));
		CHECK(c32_parses("start => '" + smile + "'.\n", smile));
		CHECK_FALSE(c32_parses("start => '" + smile + "'.\n", e_acute));
	}

	TEST_CASE("a char grammar matches the bytes of a raw UTF-8 string") {
		expect_tgf_parses(("start => \"caf" + e_acute + "\".").c_str(),
			("caf" + e_acute).c_str());
		expect_tgf_rejects(("start => \"caf" + e_acute + "\".").c_str(),
			"cafe");
	}

	TEST_CASE("an invalid UTF-8 byte in a grammar is invalid_utf8") {
		const string path = (std::filesystem::temp_directory_path()
			/ "tgf_invalid_utf8.tgf").string();
		// a presplit byte counts from the file start, not the statement
		const std::pair<string, int64_t> cases[] = {
			{ "start => \"a\xFF\".\n", 11 },
			{ "# \xC3\nstart => 'a'.\n", 2 },
			{ "start => x. x => \"\xFF\".\n", 18 },
		};
		for (const auto& c : cases)
		for (int how = 0; how != 3; ++how) {
			const string& bad = c.first;
			const int64_t byte = c.second;
			CAPTURE(how);
			CAPTURE(byte);
			nonterminals<char> nts;
			auto gr = [&]() -> diagnostics::result<grammar<char>> {
				if (how == 0) return tgf<char>::from_string(nts, bad);
				if (how == 1)
					return tgf<char>::from_string_presplit(nts, bad);
				{
					ofstream out(path, ios::binary);
					out << bad;
				}
				auto r = tgf<char>::from_file_presplit(nts, path);
				std::filesystem::remove(path);
				return r;
			}();
			CHECK_FALSE(gr.has_value());
			bool invalid = false;
			for (const auto& n : gr.report().nodes())
				if (n.tag == diagnostics::code::invalid_utf8)
					invalid = true;
			CHECK(invalid);
			CHECK(gr.report().error_attr(parser_strings::label::byte)
				== byte);
		}
	}

	TEST_CASE("the escapes give the same terminals") {
		expect_tgf_parses("start => \"\\x41\\x42\".", "AB");
		expect_tgf_parses("start => '\\x41'.", "A");
		expect_tgf_parses("start => \"\\u0041\\U00000042\".", "AB");
		CHECK(c32_parses("start => \"\\x41\\u0042\".\n", "AB"));
	}

	TEST_CASE("a \\u or \\U escape is one code point in a char32_t grammar") {
		CHECK(c32_parses("start => \"caf\\u00e9\".\n", "caf" + e_acute));
		CHECK(c32_parses("start => \"caf\\U000000E9\".\n",
			"caf" + e_acute));
		CHECK(c32_parses("start => '\\u00e9'.\n", e_acute));
		CHECK(c32_parses("start => '\\U0001F600'.\n", smile));
		CHECK_FALSE(c32_parses("start => \"caf\\u00e9\".\n", "cafe"));
		CHECK_FALSE(c32_parses("start => '\\U0001F600'.\n", e_acute));
		// two \\x escapes stay two terminals, not one code point
		CHECK_FALSE(c32_parses("start => \"\\xC3\\xA9\".\n", e_acute));
	}

	TEST_CASE("a \\u escape gives UTF-8 bytes in a char grammar") {
		expect_tgf_parses("start => \"caf\\u00e9\".",
			("caf" + e_acute).c_str());
		expect_tgf_parses("start => '\\u00e9' '\\U0001F600'.",
			(e_acute + smile).c_str());
		expect_tgf_rejects("start => \"caf\\u00e9\".", "cafe");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: code point ranges
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: code point ranges") {

	// Loads `g_tgf` as a char32_t grammar and parses the UTF-8 `input`.
	static bool range_parses(const string& g_tgf, const string& input) {
		nonterminals<char, char32_t> nts;
		auto gr = tgf<char, char32_t>::from_string(nts, g_tgf);
		REQUIRE(gr.has_value());
		grammar<char, char32_t> g = std::move(gr).value();
		parser<char, char32_t> p(g,
			default_parser_options<char, char32_t>());
		return p.parse(input.c_str(), input.size()).found;
	}

	enum class loader { string, presplit, file_presplit };

	// The report of a load of `g_tgf` that must fail.
	template <typename T>
	static diagnostics::report load_report(const string& g_tgf,
		loader how)
	{
		nonterminals<char, T> nts;
		auto gr = [&]() -> diagnostics::result<grammar<char, T>> {
			if (how == loader::string)
				return tgf<char, T>::from_string(nts, g_tgf);
			if (how == loader::presplit)
				return tgf<char, T>::from_string_presplit(nts, g_tgf);
			const string path = (std::filesystem::temp_directory_path()
				/ "tgf_range_error.tgf").string();
			{
				ofstream out(path, ios::binary);
				out << g_tgf;
			}
			auto r = tgf<char, T>::from_file_presplit(nts, path);
			std::filesystem::remove(path);
			return r;
		}();
		CHECK_FALSE(gr.has_value());
		CHECK(gr.report().has_error());
		return gr.report();
	}

	// The printed report of a load of `g_tgf` that must fail.
	template <typename T>
	static string load_error(const string& g_tgf, loader how) {
		ostringstream printed;
		load_report<T>(g_tgf, how).print(printed);
		return printed.str();
	}

	TEST_CASE("a range in a union, a repetition and an intersection") {
		expect_tgf_parses("start => ('a'..'f' | '0'..'9')+.", "a0f9");
		expect_tgf_rejects("start => ('a'..'f' | '0'..'9')+.", "a0g");
		expect_tgf_parses("start => 'a'..'c'* 'x'.", "x");
		expect_tgf_parses("start => 'a'..'c'* 'x'.", "abcx");
		expect_tgf_rejects("start => 'a'..'c'* 'x'.", "adx");
		const char* no_vowel = "start => 'a'..'z' & ~('a' | 'e')"
			" & ~'m'..'p'.";
		expect_tgf_parses(no_vowel, "b");
		expect_tgf_parses(no_vowel, "l");
		expect_tgf_parses(no_vowel, "q");
		expect_tgf_rejects(no_vowel, "a");
		expect_tgf_rejects(no_vowel, "m");
		expect_tgf_rejects(no_vowel, "p");
		expect_tgf_rejects(no_vowel, "A");
	}

	TEST_CASE("the same range in two rules is one class") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			string("start => x y.\nx => 'a'..'c'.\ny => 'a'..'c'.\n"));
		REQUIRE(gr.has_value());
		grammar_inspector<char, char> gi(gr.value());
		CHECK(gi.cc_fns().ranges.size() == 1);
		CHECK(gi.cc_fns().is_range(nts.get("__E_range_0061_0063")));
	}

	TEST_CASE("escaped ends and a 4-byte UTF-8 end") {
		const string g = "start => '\\u00E0'..'\\U000000E5'"
			" | '\\U0001F600'..'\xF0\x9F\x98\x8F' | '\\x41'..'\\x43'.\n";
		CHECK(range_parses(g, "\xC3\xA0"));
		CHECK(range_parses(g, "\xC3\xA5"));
		CHECK_FALSE(range_parses(g, "\xC3\x9F"));
		CHECK_FALSE(range_parses(g, "\xC3\xA6"));
		CHECK(range_parses(g, "\xF0\x9F\x98\x80"));
		CHECK(range_parses(g, "\xF0\x9F\x98\x8F"));
		CHECK_FALSE(range_parses(g, "\xF0\x9F\x98\x90"));
		CHECK(range_parses(g, "C"));
		CHECK_FALSE(range_parses(g, "D"));
	}

	TEST_CASE("a bad range fails each loader with its position") {
		for (loader how : { loader::string, loader::presplit,
			loader::file_presplit })
		{
			CAPTURE(static_cast<int>(how));
			const string rev = load_error<char>(
				"start => x.\nx => 'z'..'a'.\n", how);
			CHECK(rev.find("ends before it starts") != string::npos);
			CHECK(rev.find("line=2") != string::npos);
			CHECK(rev.find("col=6") != string::npos);
			const string sur = load_error<char32_t>(
				"start => 'a'..'\\uD800'.\n", how);
			CHECK(sur.find("not one Unicode scalar value")
				!= string::npos);
			CHECK(sur.find("line=1") != string::npos);
			const string high = load_error<char>(
				"start => 'a'..'\\u00E9'.\n", how);
			CHECK(high.find("is not one byte") != string::npos);
			CHECK(high.find("line=1") != string::npos);
			CHECK(high.find("col=10") != string::npos);
		}
	}

	static bool byte_range_parses(const string& g_tgf, const string& input) {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, g_tgf);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g, default_parser_options<char, char>());
		return p.parse(input.c_str(), input.size()).found;
	}

	TEST_CASE("a byte range loads with char terminals") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"start => '\\x80'..'\\xBF' | 'a'..'c'.\n");
		REQUIRE(gr.has_value());
		grammar_inspector<char, char> gi(gr.value());
		CHECK(gi.cc_fns().is_range(nts.get("__E_range_x80_xBF")));
		CHECK(gi.cc_fns().is_range(nts.get("__E_range_0061_0063")));
		const string g = "start => '\\x20'..'\\xFF'.\n";
		for (const char c : { '\x20', '\x7F', '\x80', '\xFF' })
			CHECK(byte_range_parses(g, string(1, c)));
		CHECK_FALSE(byte_range_parses(g, "\x1F"));
		CHECK_FALSE(byte_range_parses(g, string(1, '\0')));
		// a raw ASCII end, a \u end at or below U+007F and an escape
		// of one byte are each one byte
		const string mixed = "start => 'a'..'\\xFF' | '\\x00'..'\\u0010'"
			" | '\\''..'\\''.\n";
		CHECK(byte_range_parses(mixed, "\xC3"));
		CHECK(byte_range_parses(mixed, "a"));
		CHECK(byte_range_parses(mixed, "\x10"));
		CHECK(byte_range_parses(mixed, "'"));
		CHECK_FALSE(byte_range_parses(mixed, "\x11"));
		CHECK_FALSE(byte_range_parses(mixed, "\x60"));
	}

	TEST_CASE("a range end of a char grammar is one byte") {
		for (loader how : { loader::string, loader::presplit,
			loader::file_presplit })
		{
			CAPTURE(static_cast<int>(how));
			for (const string end : { "'\\u00E9'", "'\\U0001F600'",
				"'\xC3\xA9'" })
			{
				CAPTURE(end);
				const string hi = load_error<char>(
					"start => x.\nx => 'a'..'" + end.substr(1) + ".\n",
					how);
				CHECK(hi.find("is not one byte") != string::npos);
				CHECK(hi.find("line=2") != string::npos);
				CHECK(hi.find("col=6") != string::npos);
				CHECK(hi.find(" to=" + end) != string::npos);
				CHECK(hi.find(" from=") == string::npos);
				const string lo = load_error<char>(
					"start => x.\nx => " + end + "..'\\xFF'.\n", how);
				CHECK(lo.find("is not one byte") != string::npos);
				CHECK(lo.find("line=2") != string::npos);
				CHECK(lo.find("col=6") != string::npos);
				CHECK(lo.find(" from=" + end) != string::npos);
				CHECK(lo.find(" to=") == string::npos);
			}
			// each bad end is one error with its own label
			const string both = load_error<char>(
				"start => '\\u00E9'..'\\U0001F600'.\n", how);
			CHECK(both.find(" from='\\u00E9'") != string::npos);
			CHECK(both.find(" to='\\U0001F600'") != string::npos);
			CHECK(both.find("is not one byte")
				!= both.rfind("is not one byte"));
			// a decoder error keeps its own message
			const string sur = load_error<char>(
				"start => 'a'..'\\uD800'.\n", how);
			CHECK(sur.find("not one Unicode scalar value")
				!= string::npos);
			CHECK(sur.find("is not one byte") == string::npos);
			const string rev = load_error<char>(
				"start => '\\xBF'..'\\x80'.\n", how);
			CHECK(rev.find("ends before it starts") != string::npos);
		}
	}

	TEST_CASE("a \\x end is a code point with char32_t terminals") {
		CHECK(range_parses("start => '\\x80'..'\\xBF'.\n", "\xC2\x80"));
		CHECK(range_parses("start => '\\x80'..'\\xBF'.\n", "\xC2\xBF"));
		CHECK_FALSE(range_parses("start => '\\x80'..'\\xBF'.\n", "\x80"));
	}

	TEST_CASE("a presplit error column counts from the start of the line") {
		// the second statement starts at column 12 of the line
		const string rev = "start => x. x => 'z'..'a'.\n";
		const string bad = "start => x. x => 'a' |.\n";
		for (loader how : { loader::string, loader::presplit,
			loader::file_presplit })
		{
			CAPTURE(static_cast<int>(how));
			auto r = load_report<char>(rev, how);
			CHECK(r.error_attr(parser_strings::label::line) == 1);
			CHECK(r.error_attr(parser_strings::label::col) == 18);
		}
		auto whole = load_report<char>(bad, loader::string);
		auto col = whole.error_attr(parser_strings::label::col);
		REQUIRE(col.has_value());
		CHECK(*col > 12);
		for (loader how : { loader::presplit, loader::file_presplit }) {
			CAPTURE(static_cast<int>(how));
			auto r = load_report<char>(bad, how);
			CHECK(r.error_attr(parser_strings::label::line) == 1);
			CHECK(r.error_attr(parser_strings::label::col) == col);
			ostringstream printed;
			r.print(printed);
			CHECK(printed.str().find("at 1:" + to_string(*col))
				!= string::npos);
		}
	}

	TEST_CASE("a decoder error of a range end is in the scope of the range") {
		auto r = load_report<char32_t>("start => 'a'..'\\uD800'.\n",
			loader::string);
		const auto& nodes = r.nodes();
		auto in_range_scope = [&](size_t i) {
			for (int32_t p = nodes[i].parent; p >= 0;
				p = nodes[static_cast<size_t>(p)].parent)
					if (nodes[static_cast<size_t>(p)].tag
						== diagnostics::code::info_scope
						&& r.str(nodes[static_cast<size_t>(p)].key)
							== "range") return true;
			return false;
		};
		size_t range_errors = 0, decoder_errors = 0;
		for (size_t i = 0; i != nodes.size(); ++i) {
			if (!diagnostics::is_error(nodes[i].tag)) continue;
			const string m = r.format_message(i);
			CAPTURE(m);
			CHECK(in_range_scope(i));
			if (m.find("not one Unicode scalar value") != string::npos) {
				++range_errors;
				CHECK(m.find("col=10") != string::npos);
			}
			if (m.find("not a valid Unicode scalar") != string::npos)
				++decoder_errors;
		}
		CHECK(range_errors == 1);
		CHECK(decoder_errors == 1);
	}

	TEST_CASE("a range above U+007F loads with char32_t terminals") {
		CHECK(range_parses("start => 'a'..'\\u00E9'.\n", "\xC3\xA9"));
	}

	TEST_CASE("presplit loading keeps a range beside a comment and quoted dots") {
		const string g_tgf =
			"# a comment.. with dots. and 'quotes'\n"
			"start => '.'..'9' | \"..\" x. # x => 'a'..'c'.\n"
			"x => 'a'..'c'.\n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string_presplit(nts, g_tgf);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g);
		auto parses = [&p](const string& in) {
			return p.parse(in.c_str(), in.size()).found;
		};
		CHECK(parses("."));
		CHECK(parses("5"));
		CHECK(parses("9"));
		CHECK(parses("..b"));
		CHECK_FALSE(parses(":"));
		CHECK_FALSE(parses("..d"));
	}
}


// ---------------------------------------------------------------------------
// TEST SUITE: the suffix /i
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: case-insensitive literals") {

	TEST_CASE("a string literal with /i matches each ASCII letter case") {
		const char* g = "start => \"select\"/i.";
		expect_tgf_parses(g, "select");
		expect_tgf_parses(g, "SELECT");
		expect_tgf_parses(g, "Select");
		expect_tgf_parses(g, "sElEcT");
		expect_tgf_rejects(g, "selec");
		expect_tgf_rejects(g, "selects");
	}

	TEST_CASE("a char literal with /i matches both cases of a letter") {
		const char* g = "start => 'a'/i.";
		expect_tgf_parses(g, "a");
		expect_tgf_parses(g, "A");
		expect_tgf_rejects(g, "b");
		expect_tgf_parses("start => 'Z'/i 'z'/i.", "zZ");
	}

	TEST_CASE("a char literal with /i is a lookahead argument") {
		const char* g = "start => x w.\nx => 'x' !>'a'/i.\n"
			"w => ('a' | 'A' | 'b')?.\n";
		expect_tgf_parses(g, "x");
		expect_tgf_parses(g, "xb");
		expect_tgf_rejects(g, "xa");
		expect_tgf_rejects(g, "xA");
	}

	TEST_CASE("a string literal with /i is a lookahead argument") {
		const char* g = "@use char class any.\n"
			"start => 'x' !>\"select\"/i any*.";
		expect_tgf_parses(g, "x");
		expect_tgf_parses(g, "xselec");
		expect_tgf_rejects(g, "xselect");
		expect_tgf_rejects(g, "xSeLeCt!");
	}

	TEST_CASE("a string literal with /i is no lookbehind argument") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			string("start => <\"select\"/i 'x'.\n"));
		CHECK(!gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(printed.str().find(
			parser_strings::messages::lookahead_argument)
				!= string::npos);
		CHECK(printed.str().find("name=\"select\"/i") != string::npos);
	}

	TEST_CASE("a character that is no letter matches only itself") {
		const char* g = "start => \"is_iri2\"/i.";
		expect_tgf_parses(g, "is_iri2");
		expect_tgf_parses(g, "IS_IRI2");
		expect_tgf_parses(g, "Is_Iri2");
		expect_tgf_rejects(g, "is-iri2");
		expect_tgf_rejects(g, "is_iri3");
		expect_tgf_parses("start => '_'/i.", "_");
		expect_tgf_rejects("start => '_'/i.", "-");
	}

	TEST_CASE("a non-ASCII letter keeps its case") {
		expect_tgf_parses("start => \"\xC3\xA9\"/i.", "\xC3\xA9");
		expect_tgf_rejects("start => \"\xC3\xA9\"/i.", "\xC3\x89");
		nonterminals<char, char32_t> nts;
		auto gr = tgf<char, char32_t>::from_string(nts,
			string("start => 'e'/i \"\xC3\xA9\"/i.\n"));
		REQUIRE(gr.has_value());
		grammar<char, char32_t> g = std::move(gr).value();
		parser<char, char32_t> p(g,
			default_parser_options<char, char32_t>());
		auto parses = [&p](const string& in) {
			return p.parse(in.c_str(), in.size()).found;
		};
		CHECK(parses("E\xC3\xA9"));
		CHECK_FALSE(parses("E\xC3\x89"));
	}

	TEST_CASE("both forms in a group, a repetition and an option") {
		const char* g = "start => (\"ab\"/i | 'c'/i)+ 'x'/i* ['y'/i].";
		expect_tgf_parses(g, "AbcCaB");
		expect_tgf_parses(g, "abXxY");
		expect_tgf_rejects(g, "abd");
	}

	TEST_CASE("a keyword with /i before a lookahead") {
		const char* g = "@use char class alnum.\n"
			"start => select_kw rest.\n"
			"select_kw => \"select\"/i !>word_char.\n"
			"word_char => alnum | '_'.\n"
			"rest => (alnum | '_' | ' ')*.\n";
		expect_tgf_parses(g, "SELECT x");
		expect_tgf_parses(g, "Select x");
		expect_tgf_rejects(g, "selection");
		expect_tgf_rejects(g, "SELECT_x");
	}

	TEST_CASE("two SPARQL queries in any keyword case") {
		const char* g = "@use char class alnum, alpha, space.\n"
			"start => select_kw __ var __ where_kw _ '{' _ triple"
			" (__ filter)? _ '}'.\n"
			"select_kw => \"select\"/i !>word_char.\n"
			"where_kw => \"where\"/i !>word_char.\n"
			"filter => \"filter\"/i _ '(' _ \"isiri\"/i _ '(' _ var _"
			" ')' _ ')'.\n"
			"triple => var __ 'a' __ ':' alpha+.\n"
			"var => '?' alpha+.\n"
			"word_char => alnum | '_'.\n"
			"_ => space*.\n"
			"__ => space+.\n";
		expect_tgf_parses(g,
			"SELECT ?x WHERE { ?x a :C FILTER(isIRI(?x)) }");
		expect_tgf_parses(g, "Select ?x Where { ?x a :C }");
		expect_tgf_rejects(g, "Selec ?x Where { ?x a :C }");
	}

	TEST_CASE("a slash in a literal keeps its meaning") {
		const char* g = "start => '/' \"a/i\".";
		expect_tgf_parses(g, "/a/i");
		expect_tgf_rejects(g, "/A/I");
		expect_tgf_rejects(g, "/a");
	}

	TEST_CASE("a range takes no suffix") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			string("start => 'a'..'z'/i.\n"));
		CHECK_FALSE(gr.has_value());
	}

	// The internal grammar of `g_tgf` as TGF text: no ids, sorted lines.
	static string printed_tgf(const string& g_tgf) {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, g_tgf);
		REQUIRE(gr.has_value());
		ostringstream out;
		gr.value().print_internal_grammar(out);
		const string text = regex_replace(regex_replace(out.str(),
			regex("\\(\\d+\\)"), ""), regex(" +"), " ");
		vector<string> lines;
		istringstream in(text);
		for (string l; getline(in, l); ) lines.push_back(l);
		std::sort(lines.begin(), lines.end());
		string r;
		for (const auto& l : lines) r += l + "\n";
		return r;
	}

	TEST_CASE("the printer shows the source form of a literal with /i") {
		const string printed = printed_tgf("start => \"select\"/i x.\n"
			"x => 'a'/i !>'b'/i | \"Is_IRI2\"/i.\n");
		CHECK(printed.find("start => \"select\"/i x.") != string::npos);
		CHECK(printed.find("x => 'a'/i !>'b'/i.") != string::npos);
		CHECK(printed.find("x => \"is_iri2\"/i.") != string::npos);
		CHECK(printed.find("__E_icase_") == string::npos);
	}

	TEST_CASE("a printed grammar with /i loads to the same grammar") {
		const string first = printed_tgf("start => \"select\"/i sep 'a'/i"
			" sep \"is_iri2\"/i | 'x'.\nsep => ' '.\n");
		const string second = printed_tgf(first);
		CHECK(first == second);
		CHECK(first.find("\"select\"/i") != string::npos);
		expect_tgf_parses(second.c_str(), "SELECT A Is_Iri2");
		expect_tgf_rejects(second.c_str(), "SELECT B is_iri2");
	}

	// The report of a load that gives no grammar.
	template <typename T>
	static string load_error(const string& g_tgf) {
		nonterminals<char, T> nts;
		auto gr = tgf<char, T>::from_string(nts, g_tgf);
		CAPTURE(g_tgf);
		REQUIRE_FALSE(gr.has_value());
		ostringstream out;
		gr.report().print(out);
		return out.str();
	}

	TEST_CASE("a bad escape has one error with and without a suffix") {
		for (const string l : { "\"\\uD800\"", "\"\\U00110000\"",
			"'\\uD800'", "\"a\\uD800\"", "\"\\uD800a\"" })
		for (const auto& [before, after] : vector<pair<string, string>>{
			{ "start => ", " | 'b'.\n" }, { "start => (", ") 'b'.\n" },
			{ "start => ", "? 'b'.\n" }, { "start => [", "] 'b'.\n" },
			{ "start => ", "+ 'b'.\n" }, { "start => ", "* 'b'.\n" },
			{ "start => 'a' ", " 'b'.\n" }, { "start => 'b' & ", ".\n" },
			{ "start => ", ":x 'b'.\n" }, { "start => 'b' & ~", ".\n" },
			{ "start => >", " 'b'.\n" }, { "start => !>", " 'b'.\n" } })
		{
			const string plain = before + l + after;
			const string suffixed = before + l + "/i" + after;
			CAPTURE(suffixed);
			const string bytes = load_error<char>(plain);
			const string points = load_error<char32_t>(plain);
			for (const string& e : { bytes, points })
				CHECK(e.find("not a valid Unicode scalar") != string::npos);
			CHECK(load_error<char>(suffixed) == bytes);
			CHECK(load_error<char32_t>(suffixed) == points);
		}
	}

	TEST_CASE("the presplit loader reads the suffix") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string_presplit(nts,
			string("start => x.\nx => \"ab\"/i '.'/i.\n"));
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g);
		CHECK(p.parse("aB.", 3).found);
		CHECK_FALSE(p.parse("aB,", 3).found);
	}
}


// ---------------------------------------------------------------------------
// TEST SUITE: the place of a negation
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: the place of a negation") {

	struct placed { string src; int64_t line, col; };

	TEST_CASE("a negation inside a sequence is a load error with its place") {
		const std::vector<placed> cases{
			{ "start => 'a' ~'b'.\n", 1, 14 },
			{ "start => x.\nx => ~'a' 'b'.\n", 2, 6 },
			{ "start => ('a' ~\"bc\" | 'd').\n", 1, 15 } };
		for (const auto& [src, line, col] : cases) {
			for (bool presplit : { false, true }) {
				CAPTURE(src);
				CAPTURE(presplit);
				nonterminals<char> nts;
				auto gr = presplit
					? tgf<char>::from_string_presplit(nts, src)
					: tgf<char>::from_string(nts, src);
				CHECK_FALSE(gr.has_value());
				const auto& r = gr.report();
				CHECK(r.error_attr(parser_strings::label::line)
					== line);
				CHECK(r.error_attr(parser_strings::label::col)
					== col);
				ostringstream printed;
				r.print(printed);
				CHECK(printed.str().find(parser_strings::messages
					::negation_in_sequence) != string::npos);
			}
		}
	}

	TEST_CASE("a negation in its own production or group loads") {
		for (const string src : {
			"start => 'a' x.\nx => 'b' & ~'c'.\n",
			"start => 'a' ('b' & ~'c').\n",
			"start => 'a' & ~('b' 'c') | ~'a' & 'b'.\n" })
		{
			CAPTURE(src);
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, src);
			CHECK(gr.has_value());
			ostringstream printed;
			gr.report().print(printed);
			CHECK(printed.str().find(parser_strings::messages
				::negation_only) == string::npos);
		}
	}

	TEST_CASE("a production with negations only below the start is a load "
		"error with its place")
	{
		const std::vector<placed> cases{
			{ "start => 'a' w.\nw => ~'b' & ~'c'.\n", 2, 6 },
			{ "start => 'a' w.\nw => 'b' | ~'c'.\n", 2, 12 },
			{ "start => 'a' (~'b').\n", 1, 15 },
			{ "start => x.\nx => ~\"ab\".\n", 2, 6 },
			{ "start => (~\"ab\") 'z'.\n", 1, 11 },
			{ "@start s.\ns => 'a'.\nstart => ~'b'.\n", 3, 10 },
			{ "start => ~\"ab\" & ~\"(ab)\" & ~\"(xy)\" | '(' start ')'.\n",
				1, 10 } };
		for (const auto& [src, line, col] : cases) {
			for (bool presplit : { false, true }) {
				CAPTURE(src);
				CAPTURE(presplit);
				nonterminals<char> nts;
				auto gr = presplit
					? tgf<char>::from_string_presplit(nts, src)
					: tgf<char>::from_string(nts, src);
				CHECK_FALSE(gr.has_value());
				const auto& r = gr.report();
				CHECK(r.error_attr(parser_strings::label::line)
					== line);
				CHECK(r.error_attr(parser_strings::label::col)
					== col);
				ostringstream printed;
				r.print(printed);
				CHECK(printed.str().find(parser_strings::messages
					::negation_only_below_start) != string::npos);
			}
		}
	}

	TEST_CASE("a start production with negations only warns with its place") {
		const std::vector<placed> cases{
			{ "start => ~\"ab\".\n", 1, 10 },
			{ "start => 'q' | ~'b' & ~'c'.\n", 1, 16 },
			{ "@start x.\nstart => 'a'.\nx => ~'b'.\n", 3, 6 } };
		for (const auto& [src, line, col] : cases) {
			CAPTURE(src);
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, src);
			CHECK(gr.has_value());
			ostringstream printed;
			gr.report().print(printed);
			const string p = printed.str();
			INFO(p);
			CHECK(p.find(parser_strings::messages::negation_only)
				!= string::npos);
			CHECK(p.find("line=" + to_string(line)) != string::npos);
			CHECK(p.find("col=" + to_string(col)) != string::npos);
		}
	}

	struct named { string src, name; int64_t line, col; };

	// The number of the messages @p part in the printed report @p text.
	static size_t count_of(const string& text, string_view part) {
		size_t n = 0;
		for (size_t at = 0; (at = text.find(part, at)) != string::npos;
			at += part.size()) ++n;
		return n;
	}

	TEST_CASE("a group or a shorthand rule with negations only gives one "
		"error with the rule of the text")
	{
		const std::vector<named> cases{
			{ "start => 'a' w.\nw => ~'b':x.\n", "x", 2, 6 },
			{ "start => 'a' ~'b':x.\n", "x", 1, 14 },
			{ "start => (~'b' & ~'c'):w.\n", "w", 1, 11 },
			{ "start => ((~'b' & ~'c')):w.\n", "w", 1, 12 },
			{ "start => ('x' | ~'b'):w.\n", "w", 1, 17 },
			{ "start => (~'b').\n", "start", 1, 11 },
			{ "start => 'a' (~'b' & ~'c').\n", "start", 1, 15 },
			{ "start => 'a' ((~'b' & ~'c')).\n", "start", 1, 16 },
			{ "start => 'a' ('x' | ~'b' & ~'c').\n", "start", 1, 21 },
			{ "start => 'a' (~'b' | ~'c').\n", "start", 1, 15 },
			{ "start => 'a' [~'b' & ~'c'].\n", "start", 1, 15 },
			{ "start => 'a' {~'b' & ~'c'}.\n", "start", 1, 15 },
			{ "start => 'a' (~'b')*.\n", "start", 1, 15 },
			{ "start => 'a':n 'b' (~'c').\n", "start", 1, 21 },
			{ "start => 'a' w.\nw => ~'b' | ~'c' & ~'d' | ~'e'.\n",
				"w", 2, 6 },
			{ "start => __E_x 'c'.\n__E_x => ~'a' & ~'b'.\n", "__E_x",
				2, 10 } };
		for (const auto& [src, name, line, col] : cases) {
			for (bool presplit : { false, true }) {
				CAPTURE(src);
				CAPTURE(presplit);
				nonterminals<char> nts;
				auto gr = presplit
					? tgf<char>::from_string_presplit(nts, src)
					: tgf<char>::from_string(nts, src);
				CHECK_FALSE(gr.has_value());
				const auto& r = gr.report();
				CHECK(r.error_attr(parser_strings::label::line)
					== line);
				CHECK(r.error_attr(parser_strings::label::col)
					== col);
				ostringstream printed;
				r.print(printed);
				const string p = printed.str();
				INFO(p);
				CHECK(count_of(p, parser_strings::messages
					::negation_only_below_start) == 1);
				CHECK(p.find("(name=" + name + " line="
					+ to_string(line) + " col=" + to_string(col)
					+ ")") != string::npos);
				CHECK((name == "__E_x"
					|| p.find("__E_") == string::npos));
			}
		}
	}

	TEST_CASE("each mixed alternative with negations only has its error") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"start => 'a' (~'b' | 'x' | ~'c').\n");
		CHECK_FALSE(gr.has_value());
		ostringstream printed;
		gr.report().print(printed);
		CHECK(count_of(printed.str(), parser_strings::messages
			::negation_only_below_start) == 2);
	}

	TEST_CASE("a start with negations only in each alternative warns once") {
		for (const string src : { "start => ~'b' | ~'c'.\n",
			"@start s.\nx => 'a' ~'b':s.\n" })
		{
			CAPTURE(src);
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, src);
			CHECK(gr.has_value());
			ostringstream printed;
			gr.report().print(printed);
			const string p = printed.str();
			INFO(p);
			CHECK(count_of(p, parser_strings::messages::negation_only)
				== 1);
		}
	}

	TEST_CASE("a shorthand rule with a positive conjunct loads") {
		for (const string src : { "start => 'a' ('b' & ~'c'):w.\n",
			"start => 'a' 'b':w.\n" })
		{
			CAPTURE(src);
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, src);
			CHECK(gr.has_value());
			CHECK_FALSE(gr.report().has_error());
		}
	}
}

TEST_SUITE("tgf: the load builds the shaped tree") {
	// A load with no shaping in the build makes the raw tree and a shaped
	// copy, as a parse and a shaping of a text of the same form do.
	TEST_CASE("a load adds fewer store nodes than a parse and a shaping") {
		using ptree = tgf_parser::tree;
		ptree::gc_pause pause;
		auto entries = [] { return ptree::store_stats().entries; };
		const string a = "start => 'q' qread.\nqread => 'r' | 's'.\n";
		const string b = "start => 'z' zdone.\nzdone => 'y' | 'w'.\n";
		nonterminals<char> nts;
		size_t before = entries();
		REQUIRE(tgf<char>::from_string(nts, a).has_value());
		const size_t by_load = entries() - before;
		auto& p = tgf_parser::instance();
		before = entries();
		auto r = p.parse(b.c_str(), b.size(),
			{ .start = tgf_parser::start });
		REQUIRE(r.found);
		REQUIRE(r.get_shaped_tree2() != nullptr);
		const size_t by_parse = entries() - before;
		CAPTURE(by_load);
		CAPTURE(by_parse);
		CHECK(by_load < by_parse);
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: the file of a load error
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: the file of a load error") {

	// The report of a load of the file `path` with the text `g_tgf`,
	// which must fail, whole or presplit.
	static diagnostics::report file_load_report(const string& path,
		const string& g_tgf, bool presplit)
	{
		{
			ofstream out(path, ios::binary);
			out << g_tgf;
		}
		nonterminals<char> nts;
		auto gr = presplit ? tgf<char>::from_file_presplit(nts, path)
			: tgf<char>::from_file(nts, path);
		std::filesystem::remove(path);
		CHECK_FALSE(gr.has_value());
		return gr.report();
	}

	TEST_CASE("a syntax error and a semantic error of a file give its name") {
		using parser_strings::label;
		struct file_case { string text; int64_t line; };
		const std::vector<file_case> cases{
			{ "start => x.\nx => 'a' |.\n", 2 },
			{ "start => x.\nx => 'z'..'a'.\n", 2 },
			{ "start => x.\nx => ~'a'.\n", 2 } };
		const string path = (std::filesystem::temp_directory_path()
			/ "tgf_file_of_error.tgf").string();
		for (const auto& [text, line] : cases) {
			CAPTURE(text);
			nonterminals<char> nts;
			auto by_string = tgf<char>::from_string(nts, text);
			REQUIRE_FALSE(by_string.has_value());
			const auto& sr = by_string.report();
			CHECK(sr.error_attr(label::line) == line);
			const auto col = sr.error_attr(label::col);
			REQUIRE(col.has_value());
			CHECK_FALSE(sr.error_text_attr(label::path).has_value());
			for (bool presplit : { false, true }) {
				CAPTURE(presplit);
				auto r = file_load_report(path, text, presplit);
				CHECK(r.error_text_attr(label::path) == path);
				CHECK(r.error_attr(label::line) == line);
				CHECK(r.error_attr(label::col) == col);
				ostringstream printed;
				r.print(printed);
				CHECK(printed.str().find("path=" + path)
					!= string::npos);
			}
		}
	}

	TEST_CASE("a missing file is an io_error with its path") {
		const string path = (std::filesystem::temp_directory_path()
			/ "tgf_missing_file.tgf").string();
		std::filesystem::remove(path);
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = presplit
				? tgf<char>::from_file_presplit(nts, path)
				: tgf<char>::from_file(nts, path);
			REQUIRE_FALSE(gr.has_value());
			CHECK(gr.report().first_error_code()
				== diagnostics::code::io_error);
			auto p = gr.report().error_text_attr(
				parser_strings::label::path);
			REQUIRE(p.has_value());
			CHECK(p->ends_with("tgf_missing_file.tgf"));
			CHECK(gr.report().error_text_attr(
				parser_strings::label::name) == path);
		}
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: @use "PATH"
// ---------------------------------------------------------------------------

TEST_SUITE("tgf: @use \"PATH\"") {

	using parser_strings::label;
	namespace sfs = std::filesystem;

	// The files of one test in a new folder of their own, removed at the
	// end. The cycle and the symlink cases need a folder that a test writes.
	struct grammar_files {
		sfs::path dir;
		grammar_files(const string& name,
			const std::vector<pair<string, string>>& files)
		{
			std::error_code ec;
			auto folder = idni::fs::temp_folder(name);
			REQUIRE(folder.has_value());
			dir = sfs::path(folder.value());
			for (const auto& [file, text] : files) {
				const sfs::path p = dir / file;
				sfs::create_directories(p.parent_path(), ec);
				ofstream(p, ios::binary) << text;
			}
		}
		~grammar_files() { std::error_code ec; sfs::remove_all(dir, ec); }
		string path(const string& file) const { return (dir / file).string(); }
		// the name of a used file in an error
		string name(const string& file) const {
			return (dir / file).lexically_normal().string();
		}
	};

	static diagnostics::result<grammar<char>> load_file(
		nonterminals<char>& nts, const string& path, bool presplit)
	{
		return presplit ? tgf<char>::from_file_presplit(nts, path)
			: tgf<char>::from_file(nts, path);
	}

	static bool accepts(grammar<char>& g, const string& input) {
		parser<char> p(g);
		return p.parse(input.c_str(), input.size()).found;
	}

	TEST_CASE("a grammar of two files parses as its joined text") {
		const string main_tgf = "@use \"lib/digits.tgf\".\n"
			"start => digit+ | word.\nword => 'a'..'z'+.\n";
		const string lib_tgf = "digit => '0'..'9'.\nword => '_'.\n";
		const string joined = lib_tgf
			+ "start => digit+ | word.\nword => 'a'..'z'+.\n";
		grammar_files f("tgf_use_two_files", {
			{ "main.tgf", main_tgf }, { "lib/digits.tgf", lib_tgf } });
		nonterminals<char> jnts;
		auto jr = tgf<char>::from_string(jnts, joined);
		REQUIRE(jr.has_value());
		grammar<char> jg = std::move(jr).value();
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			for (const string in : { "123", "abc", "_", "a1", "", "_a" }) {
				CAPTURE(in);
				CHECK(accepts(g, in) == accepts(jg, in));
			}
			// a head in both files joins its alternatives
			CHECK(accepts(g, "_"));
			CHECK(accepts(g, "abc"));
		}
	}

	TEST_CASE("a nested relative path, a diamond and a symlink load once") {
		std::vector<pair<string, string>> files{
			{ "main.tgf", "@use \"a/a.tgf\".\n@use \"b.tgf\".\n"
				"start => x y z.\n" },
			{ "a/a.tgf", "@use \"../c.tgf\".\nx => 'x'.\n" },
#ifndef _WIN32
			{ "b.tgf", "@use \"a/../c.tgf\".\n"
				"@use \"c_link.tgf\".\ny => 'y'.\n" },
#else
			{ "b.tgf", "@use \"a/../c.tgf\".\ny => 'y'.\n" },
#endif
			{ "c.tgf", "z => 'z'.\n" } };
		grammar_files f("tgf_use_diamond", files);
#ifndef _WIN32
		std::error_code ec;
		sfs::create_symlink(f.dir / "c.tgf", f.dir / "c_link.tgf", ec);
		REQUIRE_FALSE(ec);
#endif
		nonterminals<char> jnts;
		auto jr = tgf<char>::from_string(jnts, string(
			"z => 'z'.\nx => 'x'.\ny => 'y'.\nstart => x y z.\n"));
		REQUIRE(jr.has_value());
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			CHECK(g.size() == jr.value().size());
			CHECK(accepts(g, "xyz"));
			CHECK_FALSE(accepts(g, "xy"));
		}
	}

	TEST_CASE("a direct and an indirect cycle give the chain") {
		grammar_files f("tgf_use_cycle", {
			{ "self.tgf", "@use \"self.tgf\".\nstart => 'a'.\n" },
			{ "main.tgf", "@use \"a.tgf\".\nstart => 'a'.\n" },
			{ "a.tgf", "\n@use \"b.tgf\".\n" },
			{ "b.tgf", "@use \"main.tgf\".\n" } });
		const string self = f.path("self.tgf"), main = f.path("main.tgf");
		struct cycle { string root, chain, file; };
		const std::vector<cycle> cases{
			{ self, self + ":1:1 > " + self, self },
			{ main, main + ":1:1 > " + f.name("a.tgf") + ":2:1 > "
				+ f.name("b.tgf") + ":1:1 > " + main,
				f.name("b.tgf") } };
		for (const auto& [root, chain, file] : cases)
		for (bool presplit : { false, true }) {
			CAPTURE(root);
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, root, presplit);
			REQUIRE_FALSE(gr.has_value());
			const auto& r = gr.report();
			CHECK(r.first_error_message()
				== parser_strings::messages::file_import_cycle);
			CHECK(r.error_text_attr(label::chain) == chain);
			CHECK(r.error_text_attr(label::path) == file);
			CHECK(r.error_attr(label::line) == 1);
			CHECK(r.error_attr(label::col) == 1);
		}
	}

	TEST_CASE("a missing used file gives both paths and the directive") {
		grammar_files f("tgf_use_missing", {
			{ "main.tgf", "start => 'a'.\n@use \"nope.tgf\".\n" } });
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			REQUIRE_FALSE(gr.has_value());
			const auto& r = gr.report();
			CHECK(r.first_error_code() == diagnostics::code::io_error);
			auto resolved = r.error_text_attr(label::path);
			REQUIRE(resolved.has_value());
			CHECK(resolved->ends_with("nope.tgf"));
			CHECK(r.error_text_attr(label::name) == "nope.tgf");
			CHECK(r.error_text_attr(label::from) == f.path("main.tgf"));
			CHECK(r.error_attr(label::line) == 2);
			CHECK(r.error_attr(label::col) == 1);
		}
	}

	TEST_CASE("a bad @use \"PATH\" directive is an error at its place") {
		for (const string bad : { "@use.", "@use \"\".",
			"@use \"a.tgf\", \"b.tgf\".", "@use x as y.",
			"@use file \"a.tgf\"." })
		{
			grammar_files f("tgf_use_bad", {
				{ "main.tgf", "start => 'a'.\n" + bad + "\n" },
				{ "a.tgf", "a => 'a'.\n" } });
			for (bool presplit : { false, true }) {
				CAPTURE(bad);
				CAPTURE(presplit);
				nonterminals<char> nts;
				auto gr = load_file(nts, f.path("main.tgf"), presplit);
				REQUIRE_FALSE(gr.has_value());
				const auto& r = gr.report();
				CHECK(r.first_error_message() == parser_strings
					::messages::invalid_file_import);
				CHECK(r.error_text_attr(label::path)
					== f.path("main.tgf"));
				CHECK(r.error_attr(label::line) == 2);
				CHECK(r.error_attr(label::col) == 1);
			}
		}
		// the same file loads with the right form
		grammar_files f("tgf_use_good", {
			{ "main.tgf", "start => a.\n@use \"a.tgf\".\n" },
			{ "a.tgf", "a => 'a'.\n" } });
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			CHECK(gr.has_value());
		}
	}

	TEST_CASE("an error in a used file gives its file and its place") {
		for (const string lib : { "x => 'a'.\ny => 'a' |.\n",
			"x => 'a'.\ny => 'z'..'a'.\n" })
		{
			CAPTURE(lib);
			nonterminals<char> snts;
			auto alone = tgf<char>::from_string(snts, lib);
			REQUIRE_FALSE(alone.has_value());
			const auto col = alone.report().error_attr(label::col);
			REQUIRE(col.has_value());
			grammar_files f("tgf_use_error", {
				{ "main.tgf", "@use \"lib.tgf\".\nstart => x.\n" },
				{ "lib.tgf", lib } });
			for (bool presplit : { false, true }) {
				CAPTURE(presplit);
				nonterminals<char> nts;
				auto gr = load_file(nts, f.path("main.tgf"), presplit);
				REQUIRE_FALSE(gr.has_value());
				const auto& r = gr.report();
				CHECK(r.error_text_attr(label::path)
					== f.name("lib.tgf"));
				CHECK(r.error_attr(label::line) == 2);
				CHECK(r.error_attr(label::col) == col);
			}
		}
	}

	TEST_CASE("a used file keeps its own @escape profile") {
		// the pair is an error under tgf, and \x41 is one under json
		grammar_files f("tgf_use_escape", {
			{ "main.tgf", "@use \"lib.tgf\".\n"
				"start => \"\\x41\" smile.\n" },
			{ "lib.tgf", "@escape json.\n"
				"smile => \"\\uD83D\\uDE00\".\n" } });
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			CHECK(accepts(g, "A\xF0\x9F\x98\x80"));
		}
	}

	TEST_CASE("@start, @variant and the first profile of a used file do not act") {
		grammar_files f("tgf_use_root_only", {
			{ "main.tgf", "@use \"lib.tgf\".\n"
				"@variants va: a; vb: b.\n"
				"start[a] => 'a' | l.\nstart[b] => 'b'.\n" },
			{ "lib.tgf", "@start other.\n@variants vl: b.\n"
				"@variant vl.\nother => 'o'.\nl => 'l'.\n" } });
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			options_repository repo;
			options_scope scope(repo);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			REQUIRE(g.bind_options().has_value());
			CHECK(text_of(repo, "variant") == "va");
			CHECK(text_of(repo, "start") == "start");
			CHECK(accepts(g, "a"));
			CHECK(accepts(g, "l"));
			CHECK_FALSE(accepts(g, "b"));
			CHECK_FALSE(accepts(g, "o"));
		}
	}

	TEST_CASE("a used file with a syntax error loads one time") {
		grammar_files f("tgf_use_bad_twice", {
			{ "main.tgf", "@use \"a.tgf\".\n@use \"a.tgf\".\n"
				"start => 'a'.\n" },
			{ "a.tgf", "x => 'a' |.\n" } });
		nonterminals<char> nts;
		auto gr = load_file(nts, f.path("main.tgf"), false);
		REQUIRE_FALSE(gr.has_value());
		size_t syntax_errors = 0;
		for (const auto& n : gr.report().nodes())
			if (n.tag == diagnostics::code::parse_error) ++syntax_errors;
		CHECK(syntax_errors == 1);
	}

#ifndef _WIN32
	TEST_CASE("an error names the file that the load read") {
		// l is a link to e/real, so l/../y.tgf is e/y.tgf, not y.tgf
		grammar_files f("tgf_use_link_name", {
			{ "main.tgf", "@use \"l/x.tgf\".\nstart => x.\n" },
			{ "e/real/x.tgf", "@use \"../y.tgf\".\nx => 'x'.\n" },
			{ "e/y.tgf", "y => 'a' |.\n" },
			{ "y.tgf", "y => 'y'.\n" } });
		std::error_code ec;
		sfs::create_directory_symlink(f.dir / "e" / "real", f.dir / "l", ec);
		REQUIRE_FALSE(ec);
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			REQUIRE_FALSE(gr.has_value());
			CHECK(gr.report().error_text_attr(label::path)
				== sfs::weakly_canonical(f.dir / "e" / "y.tgf").string());
		}
	}

	TEST_CASE("two used files with one logical name are an error") {
		// l is a link to e/real, so l/../y.tgf is e/y.tgf, and both
		// e/y.tgf and y.tgf take the logical name y.tgf
		grammar_files f("tgf_use_logical_name", {
			{ "main.tgf", "@use \"l/x.tgf\".\n@use \"y.tgf\".\n"
				"start => x y.\n" },
			{ "e/real/x.tgf", "@use \"../y.tgf\".\nx => 'x'.\n" },
			{ "e/y.tgf", "y => 'e'.\n" },
			{ "y.tgf", "y => 'y'.\n" } });
		std::error_code ec;
		sfs::create_directory_symlink(f.dir / "e" / "real", f.dir / "l", ec);
		REQUIRE_FALSE(ec);
		// the link leads to another file than the name, so only the first
		// file has its canonical name
		const string files =
			sfs::weakly_canonical(f.dir / "e" / "y.tgf").string() + ", "
			+ f.name("y.tgf");
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			REQUIRE_FALSE(gr.has_value());
			const auto& r = gr.report();
			CHECK(r.first_error_message() == parser_strings::messages
				::file_import_name_taken);
			CHECK(r.error_text_attr(label::name) == "y.tgf");
			CHECK(r.error_text_attr(label::files) == files);
			CHECK(r.error_attr(label::line) == 2);
		}
	}
#endif

	TEST_CASE("a file load gives the texts of a string load of one grammar") {
		const string main_tgf = "@use \"lib/digits.tgf\".\n"
			"start => digit+ | word.\nword => 'a'..'z'+.\n";
		const string lib_tgf = "@use \"../common.tgf\".\n"
			"digit => '0'..'9'.\n";
		grammar_files f("tgf_use_loaded", { { "main.tgf", main_tgf },
			{ "lib/digits.tgf", lib_tgf },
			{ "common.tgf", "word => '_'.\n" } });
		nonterminals<char> fnts, snts;
		tgf<char>::source_bundle loaded;
		auto fr = tgf<char>::from_file(fnts, f.path("main.tgf"), false,
			&loaded);
		REQUIRE(fr.has_value());
		grammar<char> fg = std::move(fr).value();
		CHECK(loaded.main == main_tgf);
		CHECK(loaded.used == tgf<char>::source_map{
			{ sfs::path("lib/digits.tgf").lexically_normal().string(),
				lib_tgf },
			{ "common.tgf", "word => '_'.\n" } });
		auto sr = tgf<char>::from_string(snts, loaded.main, loaded.used);
		REQUIRE(sr.has_value());
		grammar<char> sg = std::move(sr).value();
		CHECK(sg.size() == fg.size());
		for (const string in : { "123", "abc", "_", "a1", "", "_a" }) {
			CAPTURE(in);
			CHECK(accepts(sg, in) == accepts(fg, in));
		}
		CHECK(accepts(sg, "_"));
	}

	TEST_CASE("collect_file gives the texts and the errors of a file load") {
		grammar_files f("tgf_use_collect", {
			{ "main.tgf", "@use \"lib/d.tgf\".\nstart => d.\n" },
			{ "lib/d.tgf", "@use \"../c.tgf\".\nd => c.\n" },
			{ "c.tgf", "c => 'c'.\n" },
			{ "cycle.tgf", "\n@use \"cycle.tgf\".\nstart => 'a'.\n" },
			{ "missing.tgf", "@use \"none.tgf\".\nstart => 'a'.\n" },
			{ "bad.tgf", "@use \"lib/bad.tgf\".\nstart => 'a'.\n" },
			{ "lib/bad.tgf", "x => => .\n" } });
		nonterminals<char> nts;
		tgf<char>::source_bundle loaded;
		REQUIRE(tgf<char>::from_file(nts, f.path("main.tgf"), false,
			&loaded).has_value());
		auto c = tgf<char>::collect_file(f.path("main.tgf"));
		REQUIRE(c.has_value());
		CHECK(c.value().main == loaded.main);
		CHECK(c.value().used == loaded.used);
		CHECK(c.value().used.size() == 2);
		for (const string file : { "cycle.tgf", "missing.tgf", "bad.tgf",
			"none.tgf" })
		{
			CAPTURE(file);
			nonterminals<char> fnts;
			auto fr = tgf<char>::from_file(fnts, f.path(file));
			auto cr = tgf<char>::collect_file(f.path(file));
			REQUIRE_FALSE(fr.has_value());
			REQUIRE_FALSE(cr.has_value());
			const auto& a = fr.report();
			const auto& b = cr.report();
			CHECK(b.first_error_code() == a.first_error_code());
			CHECK(b.first_error_message() == a.first_error_message());
			CHECK(b.error_text_attr(label::path)
				== a.error_text_attr(label::path));
			CHECK(b.error_attr(label::line) == a.error_attr(label::line));
			CHECK(b.error_attr(label::col) == a.error_attr(label::col));
		}
	}

	TEST_CASE("a string load with a source bundle parses as its joined text") {
		const string main_tgf = "@use \"lib/digits.tgf\".\n"
			"start => digit+ | word.\nword => 'a'..'z'+.\n";
		const tgf<char>::source_map sources{
			{ "lib/digits.tgf",
				"@use \"../common.tgf\".\ndigit => '0'..'9'.\n" },
			{ "common.tgf", "word => '_'.\n" } };
		const string joined = "word => '_'.\ndigit => '0'..'9'.\n"
			"start => digit+ | word.\nword => 'a'..'z'+.\n";
		nonterminals<char> jnts, nts;
		auto jr = tgf<char>::from_string(jnts, joined);
		REQUIRE(jr.has_value());
		grammar<char> jg = std::move(jr).value();
		auto gr = tgf<char>::from_string(nts, main_tgf, sources);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		for (const string in : { "123", "abc", "_", "a1", "", "_a" }) {
			CAPTURE(in);
			CHECK(accepts(g, in) == accepts(jg, in));
		}
		CHECK(accepts(g, "_"));
	}

	TEST_CASE("a source bundle with no text for a used file gives its name") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			string("@use \"lib/a.tgf\".\nstart => a.\n"),
			tgf<char>::source_map{ { "lib/a.tgf",
				"\n@use \"b.tgf\".\na => 'a'.\n" } });
		REQUIRE_FALSE(gr.has_value());
		const auto& r = gr.report();
		CHECK(r.first_error_code() == diagnostics::code::not_found);
		CHECK(r.first_error_message() == parser_strings::messages
			::import_source_missing);
		CHECK(r.error_text_attr(label::path)
			== sfs::path("lib/b.tgf").lexically_normal().string());
		CHECK(r.error_text_attr(label::name) == "b.tgf");
		CHECK(r.error_text_attr(label::from)
			== sfs::path("lib/a.tgf").lexically_normal().string());
		CHECK(r.error_attr(label::line) == 2);
	}

	// The first error of @p r is a decoder error at @p line and @p col of
	// @p path, with the loc @p loc of the decoder.
	static void check_escape_error(const diagnostics::report& r,
		const string& path, int64_t line, int64_t col, int64_t loc = 0)
	{
		CHECK(r.first_error_message().find("not a valid Unicode scalar")
			!= string::npos);
		CHECK(r.error_text_attr(label::path) == path);
		CHECK(r.error_attr(label::line) == line);
		CHECK(r.error_attr(label::col) == col);
		CHECK(r.error_attr(label::loc) == loc);
	}

	TEST_CASE("a bad escape in a used file names the file and its place") {
		grammar_files f("tgf_use_bad_escape", {
			{ "main.tgf", "@use \"lib/e.tgf\".\nstart => e.\n" },
			{ "lib/e.tgf", "# a comment.\ne => 'a' \"x\\uD800\".\n" } });
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			REQUIRE_FALSE(gr.has_value());
			check_escape_error(gr.report(), f.name("lib/e.tgf"), 2, 12);
			nonterminals<char, char32_t> nts32;
			auto gr32 = presplit
				? tgf<char, char32_t>::from_file_presplit(nts32,
					f.path("main.tgf"))
				: tgf<char, char32_t>::from_file(nts32,
					f.path("main.tgf"));
			REQUIRE_FALSE(gr32.has_value());
			check_escape_error(gr32.report(), f.name("lib/e.tgf"), 2, 12);
		}
	}

	TEST_CASE("a bad escape in a directive argument of a used file names its place") {
		grammar_files f("tgf_use_bad_dir_escape", {
			{ "main.tgf", "@use \"lib/d.tgf\".\nstart => 'a'.\n" },
			{ "lib/d.tgf", "\n@use \"single\\uD800.tgf\".\n" } });
		nonterminals<char> nts;
		auto gr = tgf<char>::from_file(nts, f.path("main.tgf"));
		REQUIRE_FALSE(gr.has_value());
		check_escape_error(gr.report(), f.name("lib/d.tgf"), 2, 13);
		auto c = tgf<char>::collect_file(f.path("main.tgf"));
		REQUIRE_FALSE(c.has_value());
		check_escape_error(c.report(), f.name("lib/d.tgf"), 2, 13);
	}

	TEST_CASE("a bad escape in the main text names its line") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			string("# a comment.\nstart => 'a' \"\\uD800\".\n"));
		REQUIRE_FALSE(gr.has_value());
		const auto& r = gr.report();
		CHECK(r.first_error_message().find("not a valid Unicode scalar")
			!= string::npos);
		CHECK_FALSE(r.error_text_attr(label::path).has_value());
		CHECK(r.error_attr(label::line) == 2);
		CHECK(r.error_attr(label::col) == 15);
		CHECK(r.error_attr(label::loc) == 0);
	}

	TEST_CASE("a bad escape after other text names the place of the escape") {
		struct place { string src, msg; int64_t col, loc; };
		const string scalar = "not a valid Unicode scalar";
		const string refused(parser_strings::messages::escape_not_in_profile);
		for (const auto& [src, msg, col, loc] : std::vector<place>{
			{ "a => \"x\\n\\uD800\".\n", scalar, 8, 2 },
			{ "b => '\\uD800'.\n", scalar, 7, 0 },
			{ "@use \"ab\\t\\uD800.tgf\".\n", scalar, 11, 0 },
			{ "@escape csv.\nc => \"ab\\n\".\n", refused, 9, 0 } })
		{
			CAPTURE(src);
			const int64_t line = src.starts_with("@escape") ? 2 : 1;
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, src);
			nonterminals<char, char32_t> nts32;
			auto gr32 = tgf<char, char32_t>::from_string(nts32, src);
			for (const auto* r : { &gr.report(), &gr32.report() }) {
				CHECK(r->first_error_message().find(msg) != string::npos);
				CHECK(r->error_attr(label::line) == line);
				CHECK(r->error_attr(label::col) == col);
				CHECK(r->error_attr(label::loc) == loc);
			}
		}
	}

	TEST_CASE("a text load has no used file") {
		const string src = "@use \"x.tgf\".\nstart => 'a'.\n";
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = presplit ? tgf<char>::from_string_presplit(nts, src)
				: tgf<char>::from_string(nts, src);
			REQUIRE_FALSE(gr.has_value());
			const auto& r = gr.report();
			CHECK(r.first_error_code() == diagnostics::code::not_found);
			CHECK(r.first_error_message() == parser_strings::messages
				::import_source_missing);
			CHECK(r.error_text_attr(label::name) == "x.tgf");
			CHECK(r.error_attr(label::line) == 1);
			CHECK(r.error_attr(label::col) == 1);
			CHECK_FALSE(r.error_text_attr(label::from).has_value());
		}
	}
}

TEST_SUITE("tgf: @use \"PATH\" as x") {

	using parser_strings::label;
	using messages = parser_strings::messages;
	namespace sfs = std::filesystem;

	struct grammar_files {
		sfs::path dir;
		grammar_files(const string& name,
			const std::vector<pair<string, string>>& files)
		{
			std::error_code ec;
			auto folder = idni::fs::temp_folder(name);
			REQUIRE(folder.has_value());
			dir = sfs::path(folder.value());
			for (const auto& [file, text] : files) {
				const sfs::path p = dir / file;
				sfs::create_directories(p.parent_path(), ec);
				ofstream(p, ios::binary) << text;
			}
		}
		~grammar_files() { std::error_code ec; sfs::remove_all(dir, ec); }
		string path(const string& file) const { return (dir / file).string(); }
	};

	static diagnostics::result<grammar<char>> load_file(
		nonterminals<char>& nts, const string& path, bool presplit)
	{
		return presplit ? tgf<char>::from_file_presplit(nts, path)
			: tgf<char>::from_file(nts, path);
	}

	static bool accepts(grammar<char>& g, const string& input) {
		parser<char> p(g);
		return p.parse(input.c_str(), input.size()).found;
	}

	static set<string> heads(const grammar<char>& g) {
		set<string> r;
		for (size_t i = 0; i != g.size(); ++i)
			r.insert(g(i).to_std_string());
		return r;
	}

	// the main file is main.tgf, and each load is a whole-file load and a
	// presplit load
	static void each_load(const std::vector<pair<string, string>>& files,
		const std::function<void(diagnostics::result<grammar<char>>&,
			nonterminals<char>&)>& check)
	{
		grammar_files f("tgf_use_as", files);
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			check(gr, nts);
		}
	}

	static void check_error(diagnostics::result<grammar<char>>& gr,
		std::string_view msg, size_t line, size_t col,
		std::optional<string> name = {})
	{
		REQUIRE_FALSE(gr.has_value());
		const auto& r = gr.report();
		CHECK(r.first_error_message() == msg);
		CHECK(r.error_attr(label::line) == line);
		CHECK(r.error_attr(label::col) == col);
		if (name) CHECK(r.error_text_attr(label::name) == *name);
	}

	TEST_CASE("each rule of a file used as x is x::name") {
		each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n"
				"start => x::word.\n" },
			{ "a.tgf", "word => 'a' tail.\ntail => 'b'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				const auto h = heads(g);
				CHECK(h.contains("x::word"));
				CHECK(h.contains("x::tail"));
				CHECK_FALSE(h.contains("word"));
				CHECK_FALSE(h.contains("tail"));
				CHECK(accepts(g, "ab"));
				CHECK_FALSE(accepts(g, "a"));
			});
	}

	TEST_CASE("a rule head of two files with two prefixes keeps two rules") {
		each_load({ { "main.tgf", "@use \"a.tgf\" as a.\n"
				"@use \"b.tgf\" as b.\nstart => a::w b::w.\n" },
			{ "a.tgf", "w => 'a'.\n" }, { "b.tgf", "w => 'b'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("a::w"));
				CHECK(heads(g).contains("b::w"));
				CHECK(accepts(g, "ab"));
				CHECK_FALSE(accepts(g, "ba"));
				CHECK_FALSE(accepts(g, "aa"));
			});
		// a head of the root does not join the head of a prefixed file
		each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n"
				"start => w.\nw => 'r'.\n" },
			{ "a.tgf", "w => 'a'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(accepts(g, "r"));
				CHECK_FALSE(accepts(g, "a"));
			});
		// with no prefix, the heads join as before
		each_load({ { "main.tgf", "@use \"a.tgf\".\n"
				"start => w.\nw => 'r'.\n" },
			{ "a.tgf", "w => 'a'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(accepts(g, "r"));
				CHECK(accepts(g, "a"));
			});
	}

	TEST_CASE("one file with two prefixes gives two copies, with one gives one") {
		each_load({ { "main.tgf", "@use \"a.tgf\" as p.\n"
				"@use \"a.tgf\" as q.\nstart => p::w q::w.\n" },
			{ "a.tgf", "w => 'a' | 'b'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("p::w"));
				CHECK(heads(g).contains("q::w"));
				CHECK(accepts(g, "ab"));
			});
		size_t once = 0;
		each_load({ { "main.tgf", "@use \"a.tgf\" as p.\n"
				"start => p::w.\n" },
			{ "a.tgf", "w => 'a' | 'b'.\n" } },
			[&once](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				once = gr.value().size();
			});
		each_load({ { "main.tgf", "@use \"a.tgf\" as p.\n"
				"@use \"a.tgf\" as p.\nstart => p::w.\n" },
			{ "a.tgf", "w => 'a' | 'b'.\n" } },
			[&once](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				CHECK(gr.value().size() == once);
			});
		// the second use with the same prefix and the same with list
		// loads nothing
		each_load({ { "main.tgf", "@use \"a.tgf\" as p with w as W.\n"
				"@use \"a.tgf\" as p with w as W.\nstart => W.\n" },
			{ "a.tgf", "w => 'a' | 'b'.\n" } },
			[&once](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				CHECK(gr.value().size() == once);
			});
	}

	TEST_CASE("a second use with the same prefix needs the first with list") {
		for (const string uses : {
			"@use \"a.tgf\" as p.\n@use \"a.tgf\" as p with w as W.\n",
			"@use \"a.tgf\" as p with w as W.\n@use \"a.tgf\" as p.\n",
			"@use \"a.tgf\" as p with w as W.\n"
				"@use \"a.tgf\" as p with w as V.\n" })
		{
			CAPTURE(uses);
			each_load({ { "main.tgf", uses + "start => 'z'.\n" },
				{ "a.tgf", "w => 'a' | 'b'.\n" } },
				[](auto& gr, auto&) {
					check_error(gr, messages::use_with_again, 2, 1,
						"a.tgf");
				});
		}
		// two files that use one file with the same prefix and list
		each_load({ { "main.tgf", "@use \"b.tgf\".\n@use \"c.tgf\".\n"
				"start => W bw cw.\n" },
			{ "b.tgf", "@use \"a.tgf\" as p with w as W.\nbw => W.\n" },
			{ "c.tgf", "@use \"a.tgf\" as p with w as W.\ncw => W.\n" },
			{ "a.tgf", "w => 'a'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(accepts(g, "aaa"));
			});
	}

	TEST_CASE("a second use with the same prefixes needs the names of the first copy") {
		// p.tgf and q.tgf use c.tgf with one prefix chain and one list,
		// but only the outer list of p.tgf renames w2
		struct row { string p, q, c; };
		for (const auto& [p, q, c] : std::vector<row>{
			{ "@use \"c.tgf\" as z with w as w2.\n",
				"@use \"c.tgf\" as z with w as w2.\nr => w2.\n",
				"w => 'c'.\n" },
			// a use with no prefix is part of the file that uses it
			{ "@use \"c.tgf\".\n", "@use \"c.tgf\".\nr => w2.\n",
				"w2 => 'c'.\n" },
			// the head of the copy comes from a file that c.tgf uses
			{ "@use \"c.tgf\" as z with w as w2.\n",
				"@use \"c.tgf\" as z with w as w2.\nr => w2.\n",
				"@use \"d.tgf\".\n" },
			// the head of the copy comes from a prefixed use in c.tgf
			{ "@use \"c.tgf\".\n", "@use \"c.tgf\".\nr => w2.\n",
				"@use \"d.tgf\" as y with w as w2.\n" } })
		{
			CAPTURE(p);
			CAPTURE(c);
			each_load({ { "main.tgf", "@use \"p.tgf\" as x with w2 as W.\n"
					"@use \"q.tgf\" as x.\nstart => W x::r.\n" },
				{ "p.tgf", p }, { "q.tgf", q }, { "c.tgf", c },
				{ "d.tgf", "w => 'c'.\n" } },
				[](auto& gr, auto&) {
					check_error(gr, messages::use_with_again, 1, 1,
						"c.tgf");
					const auto path = gr.report().error_text_attr(
						label::path);
					REQUIRE(path.has_value());
					CHECK(string(*path).ends_with("q.tgf"));
				});
		}
		// the outer lists differ, but the names of the copy are equal
		each_load({ { "main.tgf", "@use \"p.tgf\" as x with v as V.\n"
				"@use \"q.tgf\" as x.\nstart => V x::r.\n" },
			{ "p.tgf", "@use \"c.tgf\" as z with w as w2.\nv => 'p'.\n" },
			{ "q.tgf", "@use \"c.tgf\" as z with w as w2.\nr => w2.\n" },
			{ "c.tgf", "w => 'c'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("x::w2"));
				CHECK(accepts(g, "pc"));
				CHECK_FALSE(accepts(g, "p"));
			});
		// the same with the heads from a prefixed use in c.tgf; the list
		// of main renames v of p.tgf, not y::v of d.tgf
		each_load({ { "main.tgf", "@use \"p.tgf\" as x with v as V.\n"
				"@use \"q.tgf\" as x.\nstart => V x::r.\n" },
			{ "p.tgf", "@use \"c.tgf\".\nv => 'p'.\n" },
			{ "q.tgf", "@use \"c.tgf\".\nr => w2.\n" },
			{ "c.tgf", "@use \"d.tgf\" as y with w as w2.\n" },
			{ "d.tgf", "w => 'c'.\nv => 'd'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("x::w2"));
				CHECK(heads(g).contains("x::y::v"));
				CHECK_FALSE(heads(g).contains("x::y::w"));
				CHECK(accepts(g, "pc"));
				CHECK_FALSE(accepts(g, "p"));
			});
	}

	TEST_CASE("a used file with no prefix in a prefixed file gets the prefix") {
		each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n"
				"start => x::w x::u.\n" },
			{ "a.tgf", "@use \"b.tgf\".\nw => u.\n" },
			{ "b.tgf", "u => 'u'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("x::u"));
				CHECK_FALSE(heads(g).contains("u"));
				CHECK(accepts(g, "uu"));
			});
	}

	TEST_CASE("a cycle through a prefixed use is a cycle") {
		for (const auto& files : std::vector<
			std::vector<pair<string, string>>>{
			{ { "main.tgf", "@use \"main.tgf\" as x.\nstart => 'a'.\n" } },
			{ { "main.tgf", "@use \"b.tgf\" as y.\nstart => 'a'.\n" },
				{ "b.tgf", "@use \"main.tgf\".\n" } },
			{ { "main.tgf", "@use \"b.tgf\" as y.\nstart => 'a'.\n" },
				{ "b.tgf", "@use \"main.tgf\" as z.\n" } } })
		{
			CAPTURE(files.size());
			each_load(files, [](auto& gr, auto&) {
				check_error(gr, messages::file_import_cycle, 1, 1);
			});
		}
	}

	// the text of the option @p name after the load of @p files
	static string option_text(
		const std::vector<pair<string, string>>& files, string_view name)
	{
		string r;
		grammar_files f("tgf_use_as_option", files);
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			options_repository repo;
			options_scope scope(repo);
			nonterminals<char> nts;
			auto gr = load_file(nts, f.path("main.tgf"), presplit);
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			REQUIRE(g.bind_options().has_value());
			parser<char> p(g);
			const string t = text_of(repo, name);
			if (presplit) CHECK(t == r);
			r = t;
		}
		return r;
	}

	TEST_CASE("each directive that names a rule of a prefixed file") {
		struct row { string dir, option, prefixed, plain; };
		for (const auto& [dir, option, prefixed, plain] : std::vector<row>{
			{ "@trim v, w.", "trim", "x::w", "w" },
			{ "@trim children v, w.", "trim-children", "x::w", "w" },
			{ "@trim all terminals except children of v, w.",
				"dont-trim-terminals-of", "x::w", "w" },
			{ "@inline v, w.", "inline", "x::w", "w" },
			{ "@inline w > v.", "inline", "x::w > x::v", "w > v" },
			{ "@regular v, w.", "regular", "x::w", "w" },
			{ "@regular except v, w.", "regular-except", "x::w", "w" },
			{ "@ambiguous v, w.", "nodisambig-list", "x::w", "w" },
			{ "@dynamic v.", "dynamic", "x::v=", "v=" },
			{ "@highlight keyword: v, w.", "highlight",
				"keyword: x::w", "keyword: w" },
			{ "@highlight variant: w, v.", "highlight-variant",
				"x::w", "w" },
			{ "@api v.", "api", "x::v", "v" },
			{ "@api w :string.", "api", "x::w: string", "w: string" } })
		{
			CAPTURE(dir);
			const string a = dir + "\nw => 'a' v.\nv => 'b'.\n";
			const string t = option_text({ { "main.tgf",
					"@use \"a.tgf\" as x.\nstart => x::w.\n" },
				{ "a.tgf", a } }, option);
			CAPTURE(t);
			CHECK(t.find(prefixed) != string::npos);
			// the same file with no prefix names its rules
			const string c = option_text({ { "main.tgf",
					"@use \"a.tgf\".\nstart => w.\n" },
				{ "a.tgf", a } }, option);
			CAPTURE(c);
			CHECK(c.find(plain) != string::npos);
			CHECK(c.find("x::") == string::npos);
		}
	}

	TEST_CASE("a directive name of a prefixed file follows the rule of a body name") {
		// the head space of lib.tgf hides the class space of main.tgf
		const string t = option_text({ { "main.tgf",
				"@use char class space.\n@use \"lib.tgf\" as l.\n"
				"start => l::w space.\n" },
			{ "lib.tgf", "@trim space.\nw => 'a' space.\n"
				"space => '_'.\n" } }, "trim");
		CAPTURE(t);
		CHECK(t.find("l::space") != string::npos);
		// with no head space, the directive names the class
		const string c = option_text({ { "main.tgf",
				"@use char class space.\n@use \"lib.tgf\" as l.\n"
				"start => l::w space.\n" },
			{ "lib.tgf", "@trim space.\nw => 'a' space.\n" } }, "trim");
		CAPTURE(c);
		CHECK(c.find("space") != string::npos);
		CHECK(c.find("l::") == string::npos);
	}

	TEST_CASE("a directive names x::name of a used file") {
		struct row { string main, option; std::vector<string> want; };
		for (const auto& [main, option, want] : std::vector<row>{
			{ "@trim x::v, x::w.\n", "trim", { "x::v", "x::w" } },
			{ "@inline x::w > x::v.\n", "inline", { "x::w > x::v" } },
			{ "@regular x::v, x::w.\n", "regular", { "x::v", "x::w" } } })
		{
			CAPTURE(main);
			const string t = option_text({ { "main.tgf",
					"@use \"a.tgf\" as x.\n" + main
					+ "start => x::w.\n" },
				{ "a.tgf", "w => 'a' v.\nv => 'b'.\n" } }, option);
			CAPTURE(t);
			for (const auto& w : want) CHECK(t.find(w) != string::npos);
		}
		// in a prefixed file, the name gets the prefix of the file
		const string t = option_text({ { "main.tgf",
				"@use \"a.tgf\" as x.\nstart => x::w.\n" },
			{ "a.tgf", "@use \"b.tgf\" as y.\n@trim y::u, w.\n"
				"w => y::u.\n" },
			{ "b.tgf", "u => 'u'.\n" } }, "trim");
		CHECK(t.find("x::y::u") != string::npos);
	}

	TEST_CASE("nested uses join the prefixes") {
		each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n"
				"start => x::v x::y::word.\n" },
			{ "a.tgf", "@use \"b.tgf\" as y.\nv => y::word.\n" },
			{ "b.tgf", "word => 'w'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("x::v"));
				CHECK(heads(g).contains("x::y::word"));
				CHECK_FALSE(heads(g).contains("y::word"));
				CHECK(accepts(g, "ww"));
			});
	}

	TEST_CASE("the directives of a prefixed file name its rules") {
		each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n"
				"start => x::s.\n" },
			{ "a.tgf", "@trim sp.\ns => 'a' sp.\nsp => ' '.\n" } },
			[](auto& gr, auto& nts) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				auto sp = nts.find("x::sp");
				REQUIRE(sp.has_value());
				CHECK(g.opt().shaping.to_trim.contains(*sp));
				CHECK_FALSE(nts.find("sp").has_value());
			});
		// each file shares the char classes, so a class has no prefix
		each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n"
				"start => x::d.\n" },
			{ "a.tgf", "@use char class digit.\nd => digit.\n" } },
			[](auto& gr, auto& nts) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(accepts(g, "5"));
				CHECK_FALSE(nts.find("x::digit").has_value());
			});
	}

	TEST_CASE("a class name in a body does not depend on the order") {
		struct row { string main, a; };
		for (const auto& [main, a] : std::vector<row>{
			{ "@use \"a.tgf\" as x.\n@use char class digit.\n",
				"d => digit.\n" },
			{ "@use char class digit.\n@use \"a.tgf\" as x.\n",
				"d => digit.\n" },
			{ "@use \"a.tgf\" as x.\n",
				"d => digit.\n@use char class digit.\n" },
			{ "@use \"a.tgf\" as x.\n",
				"@use char class digit.\nd => digit.\n" } })
		{
			CAPTURE(main);
			CAPTURE(a);
			each_load({ { "main.tgf", main + "start => x::d.\n" },
				{ "a.tgf", a } },
				[](auto& gr, auto& nts) {
					REQUIRE(gr.has_value());
					grammar<char> g = std::move(gr).value();
					CHECK(accepts(g, "5"));
					CHECK_FALSE(nts.find("x::digit").has_value());
				});
		}
		// with no class, digit is a rule of the file
		each_load({ { "main.tgf", "@use \"a.tgf\" as x.\nstart => x::d.\n" },
			{ "a.tgf", "d => digit.\ndigit => '7'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("x::digit"));
				CHECK(accepts(g, "7"));
				CHECK_FALSE(accepts(g, "5"));
			});
	}

	TEST_CASE("a char class alias of another file names the class") {
		const string alias = "@use char class digit as dg.\n";
		struct use { string line, start; };
		for (const auto& [line, start] : std::vector<use>{
			{ "@use \"a.tgf\".\n", "start => d.\n" },
			{ "@use \"a.tgf\" as x.\n", "start => x::d.\n" } })
		for (const bool alias_first : { true, false })
		{
			CAPTURE(line);
			CAPTURE(alias_first);
			const string main = (alias_first ? alias + line : line + alias)
				+ start;
			each_load({ { "main.tgf", main }, { "a.tgf", "d => dg.\n" } },
				[](auto& gr, auto& nts) {
					CHECK(gr.has_value());
					if (!gr.has_value()) return;
					grammar<char> g = std::move(gr).value();
					CHECK(accepts(g, "5"));
					CHECK_FALSE(accepts(g, "a"));
					CHECK_FALSE(heads(g).contains("dg"));
					CHECK_FALSE(nts.find("x::dg").has_value());
				});
		}
		// a statement after the alias in one file
		each_load({ { "main.tgf", alias + "start => dg.\n" } },
			[](auto& gr, auto&) {
				CHECK(gr.has_value());
				if (!gr.has_value()) return;
				grammar<char> g = std::move(gr).value();
				CHECK(accepts(g, "5"));
			});
		// a head dg of the prefixed file hides the alias
		for (const bool alias_first : { true, false }) {
			CAPTURE(alias_first);
			const string use = "@use \"a.tgf\" as x.\n";
			each_load({ { "main.tgf", (alias_first ? alias + use
					: use + alias) + "start => x::d.\n" },
				{ "a.tgf", "d => dg.\ndg => '7'.\n" } },
				[](auto& gr, auto&) {
					CHECK(gr.has_value());
					if (!gr.has_value()) return;
					grammar<char> g = std::move(gr).value();
					CHECK(heads(g).contains("x::dg"));
					CHECK(accepts(g, "7"));
					CHECK_FALSE(accepts(g, "5"));
				});
		}
		// a class renamed again, or listed beside its rename, gives one
		// error in both loads
		for (const string& again : { alias, string("@use char class digit.\n"),
			string("@use char class digit as dh.\n") })
		{
			CAPTURE(again);
			each_load({ { "main.tgf", alias + again + "start => dg.\n" } },
				[](auto& gr, auto&) {
					REQUIRE_FALSE(gr.has_value());
					const auto& r = gr.report();
					CHECK(r.first_error_message()
						== messages::char_class_listed_again);
					CHECK(r.error_text_attr(label::name) == "digit");
					std::ostringstream os;
					os << r;
					const string text = os.str();
					const string msg(messages::char_class_listed_again);
					size_t n = 0;
					for (size_t at = text.find(msg); at != string::npos;
						at = text.find(msg, at + 1)) ++n;
					CHECK(n == 1);
				});
		}
	}

	TEST_CASE("a head of a prefixed file with a class name gets the prefix") {
		for (const string uses : {
			"@use char class space.\n@use \"lib.tgf\" as l.\n",
			"@use \"lib.tgf\" as l.\n@use char class space.\n" })
		for (const string lib : {
			"w => 'a' space 'b'.\nspace => '_'.\n",
			"space => '_'.\nw => 'a' space 'b'.\n" })
		{
			CAPTURE(uses);
			CAPTURE(lib);
			each_load({ { "main.tgf", uses + "start => l::w space.\n" },
				{ "lib.tgf", lib } },
				[](auto& gr, auto&) {
					REQUIRE(gr.has_value());
					grammar<char> g = std::move(gr).value();
					CHECK(heads(g).contains("l::space"));
					CHECK_FALSE(heads(g).contains("space"));
					// l::w names its own rule l::space, not the class
					CHECK(accepts(g, "a_b "));
					CHECK_FALSE(accepts(g, "a b "));
					// the class space does not take the rule of lib.tgf
					CHECK_FALSE(accepts(g, "a_b_"));
				});
		}
	}

	TEST_CASE("a body name of a prefixed file that is no head of it names the class") {
		for (const string uses : {
			"@use char class space.\n@use \"lib.tgf\" as l.\n",
			"@use \"lib.tgf\" as l.\n@use char class space.\n" })
		{
			CAPTURE(uses);
			each_load({ { "main.tgf", uses + "start => l::w.\n" },
				{ "lib.tgf", "w => 'a' space 'b'.\n"
					"# space => '_'.\n" } },
				[](auto& gr, auto&) {
					REQUIRE(gr.has_value());
					grammar<char> g = std::move(gr).value();
					CHECK_FALSE(heads(g).contains("l::space"));
					CHECK(accepts(g, "a b"));
					CHECK_FALSE(accepts(g, "a_b"));
				});
		}
	}

	TEST_CASE("a body name of a prefixed file that is a label of it names the label") {
		for (const string uses : {
			"@use char class space.\n@use \"lib.tgf\" as l.\n",
			"@use \"lib.tgf\" as l.\n@use char class space.\n" })
		for (const string lib : {
			"w => 'a' space 'b'.\nv => ('_'):space.\n",
			"v => ('_'):space.\nw => 'a' space 'b'.\n" })
		{
			CAPTURE(uses);
			CAPTURE(lib);
			each_load({ { "main.tgf", uses + "start => l::w space.\n" },
				{ "lib.tgf", lib } },
				[](auto& gr, auto&) {
					REQUIRE(gr.has_value());
					grammar<char> g = std::move(gr).value();
					CHECK(heads(g).contains("l::space"));
					CHECK_FALSE(heads(g).contains("space"));
					CHECK(accepts(g, "a_b "));
					CHECK_FALSE(accepts(g, "a b "));
				});
		}
	}

	TEST_CASE("a body name names a head of a file that its file uses with no as") {
		struct row { string a, b, c; };
		for (const auto& [a, b, c] : std::vector<row>{
			{ "@use \"b.tgf\".\nw => 'a' space 'b'.\n",
				"space => '_'.\n", "" },
			{ "w => 'a' space 'b'.\n@use \"b.tgf\".\n",
				"space => '_'.\n", "" },
			{ "@use \"b.tgf\".\nspace => '_'.\n",
				"w => 'a' space 'b'.\n", "" },
			{ "@use \"b.tgf\".\nw => 'a' space 'b'.\n",
				"@use \"c.tgf\".\n", "space => '_'.\n" } })
		for (const string uses : {
			"@use char class space.\n@use \"a.tgf\" as x.\n",
			"@use \"a.tgf\" as x.\n@use char class space.\n" })
		{
			CAPTURE(a);
			CAPTURE(b);
			CAPTURE(uses);
			each_load({ { "main.tgf", uses + "start => x::w space.\n" },
				{ "a.tgf", a }, { "b.tgf", b }, { "c.tgf", c } },
				[](auto& gr, auto&) {
					REQUIRE(gr.has_value());
					grammar<char> g = std::move(gr).value();
					CHECK(heads(g).contains("x::space"));
					CHECK_FALSE(heads(g).contains("space"));
					CHECK(accepts(g, "a_b "));
					CHECK_FALSE(accepts(g, "a b "));
				});
		}
		// a head of a file used with as has another prefix
		each_load({ { "main.tgf", "@use char class space.\n"
				"@use \"a.tgf\" as x.\nstart => x::w.\n" },
			{ "a.tgf", "@use \"b.tgf\" as y.\nw => 'a' space 'b'.\n" },
			{ "b.tgf", "space => '_'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("x::y::space"));
				CHECK_FALSE(heads(g).contains("x::space"));
				CHECK(accepts(g, "a b"));
				CHECK_FALSE(accepts(g, "a_b"));
			});
	}

	TEST_CASE("a body name names a head of a sibling file with the same prefix") {
		for (const string b : { "space => '_'.\nv => '-'.\n",
			"# space => '_'.\nv => '-'.\n" })
		for (const string uses : {
			"@use \"a.tgf\" as x.\n@use \"b.tgf\" as x.\n",
			"@use \"b.tgf\" as x.\n@use \"a.tgf\" as x.\n" })
		for (const string cc : { "@use char class space.\n", "" }) {
			CAPTURE(b);
			CAPTURE(uses);
			CAPTURE(cc);
			const string main = cc.empty()
				? uses + "@use char class space.\n" : cc + uses;
			each_load({ { "main.tgf", main + "start => x::w space.\n" },
				{ "a.tgf", "w => 'a' space v 'b'.\n" }, { "b.tgf", b } },
				[&b](auto& gr, auto&) {
					REQUIRE(gr.has_value());
					grammar<char> g = std::move(gr).value();
					CHECK(heads(g).contains("x::v"));
					CHECK_FALSE(heads(g).contains("space"));
					if (b[0] == '#') {
						// no file of the load has the head x::space
						CHECK_FALSE(heads(g).contains("x::space"));
						CHECK(accepts(g, "a -b "));
						CHECK_FALSE(accepts(g, "a_-b "));
						return;
					}
					CHECK(heads(g).contains("x::space"));
					CHECK(accepts(g, "a_-b "));
					CHECK_FALSE(accepts(g, "a -b "));
				});
		}
		// the with list gives the name of the head and of the body
		each_load({ { "main.tgf", "@use char class space.\n"
				"@use \"lib.tgf\" as l with space as S.\n"
				"start => l::w space.\n" },
			{ "lib.tgf", "w => 'a' space 'b'.\nspace => '_'.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("S"));
				CHECK_FALSE(heads(g).contains("l::space"));
				CHECK(accepts(g, "a_b "));
				CHECK_FALSE(accepts(g, "a b "));
			});
	}

	TEST_CASE("an outer with list does not hide the name clash of an inner one") {
		for (const string head : { "T", "U" }) {
			CAPTURE(head);
			each_load({ { "main.tgf",
					"@use \"a.tgf\" as x with " + head + " as TT.\n"
					"start => TT.\n" },
				{ "a.tgf", "@use \"b.tgf\" as y with t as T.\n"
					+ head + " => 'a'.\n" },
				{ "b.tgf", "t => 'b'.\n" } },
				[&head](auto& gr, auto&) {
					if (head == "U") {
						REQUIRE(gr.has_value());
						grammar<char> g = std::move(gr).value();
						CHECK(accepts(g, "a"));
						CHECK_FALSE(accepts(g, "b"));
						return;
					}
					check_error(gr, messages::use_with_name_taken, 1, 24,
						"T");
					const auto path = gr.report().error_text_attr(
						label::path);
					REQUIRE(path.has_value());
					CHECK(string(*path).ends_with("a.tgf"));
				});
		}
		// two sibling lists give T, and the outer list renames it: the
		// error is at the entry of the later use
		each_load({ { "main.tgf", "@use \"a.tgf\" as x with T as TT.\n"
				"start => TT.\n" },
			{ "a.tgf", "@use \"b.tgf\" as y with t as T.\n"
				"@use \"c.tgf\" as z with u as T.\n" },
			{ "b.tgf", "t => 'b'.\n" }, { "c.tgf", "u => 'c'.\n" } },
			[](auto& gr, auto&) {
				check_error(gr, messages::use_with_name_taken, 2, 24, "T");
				const auto path = gr.report().error_text_attr(label::path);
				REQUIRE(path.has_value());
				CHECK(string(*path).ends_with("a.tgf"));
			});
	}

	TEST_CASE("two files with the same prefix and the same head are an error") {
		for (const string b : { "w => 'b'.\n", "v => 'b'.\n" }) {
			CAPTURE(b);
			each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n"
					"@use \"b.tgf\" as x.\nstart => x::w.\n" },
				{ "a.tgf", "w => 'a'.\n" }, { "b.tgf", b } },
				[&b](auto& gr, auto&) {
					if (b[0] == 'v') {
						REQUIRE(gr.has_value());
						grammar<char> g = std::move(gr).value();
						CHECK(heads(g).contains("x::v"));
						CHECK(accepts(g, "a"));
						CHECK_FALSE(accepts(g, "b"));
						return;
					}
					check_error(gr, messages::use_prefix_name_taken, 2, 1,
						"x::w");
				});
		}
	}

	TEST_CASE("a quoted path with as is an error in another directive") {
		struct row { string dir; size_t col; };
		for (const auto& [dir, col] : std::vector<row>{
			{ "@trim \"w\" as x.", 7 }, { "@inline w, \"v\" as x.", 12 } })
		{
			CAPTURE(dir);
			each_load({ { "main.tgf", "start => w v.\n" + dir
					+ "\nw => 'a'.\nv => 'b'.\n" } },
				[col](auto& gr, auto&) {
					check_error(gr, messages::use_file_elsewhere, 2, col);
				});
		}
		each_load({ { "main.tgf", "start => w v.\n@inline w, v.\n"
				"w => 'a'.\nv => 'b'.\n" } },
			[](auto& gr, auto&) { CHECK(gr.has_value()); });
	}

	TEST_CASE("a rule head or a label with :: is an error at its place") {
		for (const string bad : { "x::w => 'b'.\n",
			"v => ('b'):x::l.\n" })
		{
			CAPTURE(bad);
			each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n" + bad
					+ "start => x::w.\n" },
				{ "a.tgf", "w => 'a'.\n" } },
				[&bad](auto& gr, auto&) {
					check_error(gr, messages::rule_head_prefix, 2,
						bad[0] == 'x' ? 1 : 12);
				});
		}
		// a reference with :: in a body loads
		each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n"
				"v => ('b'):l.\nstart => x::w v.\n" },
			{ "a.tgf", "w => 'a'.\n" } },
			[](auto& gr, auto&) { CHECK(gr.has_value()); });
	}

	TEST_CASE("a name of the with list is the name of the rule") {
		each_load({ { "main.tgf",
				"@use \"a.tgf\" as x with start as Sx, sp as space1.\n"
				"start => Sx Sx.\n" },
			{ "a.tgf", "start => 'a' sp.\nsp => ' '.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				const auto h = heads(g);
				CHECK(h.contains("Sx"));
				CHECK(h.contains("space1"));
				CHECK_FALSE(h.contains("x::start"));
				CHECK_FALSE(h.contains("x::sp"));
				CHECK(accepts(g, "a a "));
				CHECK_FALSE(accepts(g, "a "));
				parser<char> p(g);
				const string in = "a a ";
				auto r = p.parse(in.c_str(), in.size());
				REQUIRE(r.found);
				ostringstream os;
				parser<char>::tree::get(r.get_shaped_tree2()).print(os);
				CHECK(os.str().find("Sx") != string::npos);
				CHECK(os.str().find("x::start") == string::npos);
			});
		// a name that the with list does not give stays x::name
		each_load({ { "main.tgf",
				"@use \"a.tgf\" as x with start as Sx.\n"
				"start => Sx x::sp.\n" },
			{ "a.tgf", "start => 'a'.\nsp => ' '.\n" } },
			[](auto& gr, auto&) {
				REQUIRE(gr.has_value());
				grammar<char> g = std::move(gr).value();
				CHECK(heads(g).contains("x::sp"));
				CHECK(accepts(g, "a "));
			});
	}

	TEST_CASE("a bad form of @use as and with is an error at its place") {
		for (const string bad : {
			"@use \"a.tgf\" with a as A.",
			"@use \"a.tgf\" as x as y.",
			"@use \"a.tgf\" as x with a as A with a as B.",
			"@use \"a.tgf\" as x, a as A.",
			"@use \"a.tgf\" as x with a as A, a as B.",
			"@use \"a.tgf\" as x with a as A, \"b.tgf\".",
			"@use \"a.tgf\" as x*.",
			"@use \"a.tgf\" as x with a as A*.",
			"@use \"a.tgf\" as x::y.",
			"@use \"a.tgf\" as x with a as y::A.",
			"@use \"a.tgf\" as x with y::a as A.",
			"@use \"\" as x." })
		{
			CAPTURE(bad);
			each_load({ { "main.tgf", "start => 'a'.\n" + bad + "\n" },
				{ "a.tgf", "a => 'a'.\n" } },
				[](auto& gr, auto&) {
					check_error(gr, messages::invalid_file_import, 2, 1);
				});
		}
		each_load({ { "main.tgf",
				"start => A.\n@use \"a.tgf\" as x with a as A.\n" },
			{ "a.tgf", "a => 'a'.\n" } },
			[](auto& gr, auto&) { CHECK(gr.has_value()); });
	}

	TEST_CASE("a with entry that names no rule is an error at its place") {
		struct row { string use; size_t col; };
		for (const auto& [use, col] : std::vector<row>{
			{ "@use \"a.tgf\" as x with nope as N.", 24 },
			{ "@use \"a.tgf\" as x with a as A, nope as N.", 32 } })
		{
			CAPTURE(use);
			each_load({ { "main.tgf", "start => x::a.\n" + use + "\n" },
				{ "a.tgf", "a => 'a'.\n" } },
				[col](auto& gr, auto&) {
					check_error(gr, messages::use_with_no_rule, 2, col,
						"nope");
				});
		}
		each_load({ { "main.tgf",
				"start => A.\n@use \"a.tgf\" as x with a as A.\n" },
			{ "a.tgf", "a => 'a'.\n" } },
			[](auto& gr, auto&) { CHECK(gr.has_value()); });
	}

	TEST_CASE("a with name equal to a rule head of the user is an error") {
		for (const string head : { "S", "S2" }) {
			CAPTURE(head);
			each_load({ { "main.tgf",
					"@use \"a.tgf\" as x with a as S.\nstart => S.\n"
					+ head + " => 'z'.\n" },
				{ "a.tgf", "a => 'a'.\n" } },
				[&head](auto& gr, auto&) {
					if (head == "S2") CHECK(gr.has_value());
					else check_error(gr, messages::use_with_name_taken,
						1, 24, "S");
				});
		}
	}

	TEST_CASE("an unknown x::name is an unknown rule") {
		for (const string ref : { "x::nope", "nope", "x::a" }) {
			CAPTURE(ref);
			each_load({ { "main.tgf", "@use \"a.tgf\" as x.\n"
					"start => " + ref + " | 'b'.\n" },
				{ "a.tgf", "a => 'a'.\n" } },
				[&ref](auto& gr, auto&) {
					REQUIRE(gr.has_value());
					ostringstream printed;
					gr.report().print(printed);
					CHECK((printed.str().find(
						"name=" + ref) != string::npos)
						== (ref != "x::a"));
					CHECK((printed.str().find(messages
						::unproductive_nonterminal) != string::npos)
						== (ref != "x::a"));
				});
		}
	}

	TEST_CASE("a source bundle load gives the names of the file load") {
		const string main_tgf = "@use \"a.tgf\" as x with v as V.\n"
			"@use \"b.tgf\" as z.\nstart => V x::y::word z::word.\n";
		const string a_tgf = "@use \"b.tgf\" as y.\nv => y::word.\n";
		const string b_tgf = "word => 'w'.\n";
		grammar_files f("tgf_use_as_bundle", { { "main.tgf", main_tgf },
			{ "a.tgf", a_tgf }, { "b.tgf", b_tgf } });
		nonterminals<char> fnts, snts;
		tgf<char>::source_bundle loaded;
		auto fr = tgf<char>::from_file(fnts, f.path("main.tgf"), false,
			&loaded);
		REQUIRE(fr.has_value());
		CHECK(loaded.used == tgf<char>::source_map{
			{ "a.tgf", a_tgf }, { "b.tgf", b_tgf } });
		auto c = tgf<char>::collect_file(f.path("main.tgf"));
		REQUIRE(c.has_value());
		CHECK(c.value().used == loaded.used);
		auto sr = tgf<char>::from_string(snts, loaded.main, loaded.used);
		REQUIRE(sr.has_value());
		const auto h = heads(fr.value());
		CHECK(h == heads(sr.value()));
		CHECK(h.contains("V"));
		CHECK(h.contains("x::y::word"));
		CHECK(h.contains("z::word"));
		grammar<char> g = std::move(sr).value();
		CHECK(accepts(g, "www"));
	}
}
