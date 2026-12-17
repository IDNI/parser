// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Native verification of syntax_highlighting token extraction.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "syntax_highlighting.h"
#include "format/json/json_parser.generated.h"

#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace std;
using namespace idni;

#ifdef PROJECT_SOURCE_DIR

// Read a file from the source tree relative to the project root.
string read_grammar(const string& rel_path) {
	string full = string(PROJECT_SOURCE_DIR) + "/" + rel_path;
	ifstream ifs(full);
	REQUIRE(ifs.is_open());
	ostringstream ss;
	ss << ifs.rdbuf();
	return ss.str();
}

// Decode delta-encoded tokens into a list of (type_name, text) pairs.
struct decoded_token {
	string type;
	string text;
	uint32_t line;
	uint32_t col;
};
vector<decoded_token> decode(const vector<uint32_t>& data,
	const string& src)
{
	vector<decoded_token> out;
	const auto& names = token_classifier::token_type_names();
	uint32_t line = 0, col = 0;
	for (size_t i = 0; i + 4 < data.size(); i += 5) {
		uint32_t dl = data[i];
		uint32_t dc = data[i + 1];
		uint32_t len = data[i + 2];
		uint32_t ty = data[i + 3];
		if (dl == 0) col += dc; else { line += dl; col = dc; }
		size_t pos = 0;
		for (size_t l = 0; l < line; ++l)
			pos = src.find('\n', pos) + 1;
		pos += col;
		string text = src.substr(pos, len);
		string tname = ty < names.size() ? names[ty] : "?";
		out.push_back({tname, text, line, col});
	}
	return out;
}

// --- CSV grammar ---

TEST_CASE("csv.tgf compiles and highlights a simple CSV line") {
	string g_src = read_grammar("src/format/csv/csv.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	// Inline-only shaping keeps SEP (commas) visible.
	auto data = hl.get_tokens("a,b,c");
	auto tokens = decode(data, "a,b,c");
	// Expect: a, comma, b, comma, c (at least 5 tokens).
	REQUIRE(tokens.size() >= 5);
	CHECK(tokens[0].text == "a");
	CHECK(tokens[1].text == ",");
	CHECK(tokens[2].text == "b");
	CHECK(tokens[3].text == ",");
	CHECK(tokens[4].text == "c");
	// csv.tgf's @highlight lists SEP directly as operator.
	CHECK(tokens[1].type == "operator");
	CHECK(tokens[3].type == "operator");
	// csv.tgf's @highlight lists non_escaped directly as string.
	CHECK(tokens[0].type == "string");
	CHECK(tokens[2].type == "string");
	CHECK(tokens[4].type == "string");
}

TEST_CASE("csv.tgf highlights quoted fields") {
	string g_src = read_grammar("src/format/csv/csv.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	// A quoted field, quotes and inner comma alike, merges into one string token.
	auto data = hl.get_tokens("\"hello, world\",b");
	auto tokens = decode(data, "\"hello, world\",b");
	REQUIRE(tokens.size() == 3);
	CHECK(tokens[0].text == "\"hello, world\"");
	CHECK(tokens[0].type == "string");
	CHECK(tokens[1].text == ",");
	CHECK(tokens[1].type == "operator");
	CHECK(tokens[2].text == "b");
	CHECK(tokens[2].type == "string");
}

TEST_CASE("csv.tgf highlights CRLF-terminated rows") {
	// CRLF ends the first record, so the second row starts on the next line.
	string g_src = read_grammar("src/format/csv/csv.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());
	string input = "a,b\r\nc,d";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	REQUIRE(tokens.size() == 6);
	CHECK(tokens[0].text == "a");
	CHECK(tokens[0].type == "string");
	CHECK(tokens[1].text == ",");
	CHECK(tokens[1].type == "operator");
	CHECK(tokens[2].text == "b");
	CHECK(tokens[2].type == "string");
	CHECK(tokens[3].text == "c");
	CHECK(tokens[3].type == "string");
	CHECK(tokens[3].line == 1);
	CHECK(tokens[4].text == ",");
	CHECK(tokens[4].type == "operator");
	CHECK(tokens[5].text == "d");
	CHECK(tokens[5].type == "string");
}

// --- JSON grammar ---

TEST_CASE("json.tgf highlights an object's braces, key, colon and number") {
	string g_src = read_grammar("src/format/json/json.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	string input = R"({"a":1})";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	REQUIRE(tokens.size() == 5);
	CHECK(tokens[0].text == "{");
	CHECK(tokens[0].type == "type");
	CHECK(tokens[1].text == "\"a\"");
	CHECK(tokens[1].type == "string");
	CHECK(tokens[2].text == ":");
	CHECK(tokens[2].type == "type");
	CHECK(tokens[3].text == "1");
	CHECK(tokens[3].type == "number");
	CHECK(tokens[4].text == "}");
	CHECK(tokens[4].type == "type");
}

TEST_CASE("json.tgf highlights true/false/null as keywords") {
	string g_src = read_grammar("src/format/json/json.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	// json.tgf's @highlight lists these directly as keyword.
	for (const char* lit : {"true", "false", "null"}) {
		auto data = hl.get_tokens(lit);
		auto tokens = decode(data, lit);
		REQUIRE(tokens.size() == 1);
		CAPTURE(lit);
		CAPTURE(tokens[0].type);
		CHECK(tokens[0].text == lit);
		CHECK(tokens[0].type == "keyword");
	}
}

TEST_CASE("json.tgf highlights numbers") {
	string g_src = read_grammar("src/format/json/json.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	auto data = hl.get_tokens("42");
	auto tokens = decode(data, "42");
	// Digits merge into a single "number" token.
	REQUIRE(tokens.size() == 1);
	CAPTURE(tokens[0].type);
	CHECK(tokens[0].text == "42");
	CHECK(tokens[0].type == "number");
}

TEST_CASE("json.tgf: an object key's quotes merge with its text into one string token") {
	string g_src = read_grammar("src/format/json/json.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	string input = R"({"key": 1})";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	// Both bounding quotes and the key text arrive as a single string token.
	bool found_key = false;
	for (auto& t : tokens) {
		if (t.text == "\"key\"") { found_key = true; CHECK(t.type == "string"); }
		CHECK(t.text != "\"");
	}
	CHECK(found_key);
}

// --- TGF grammar itself (self-hosting) ---

TEST_CASE("tgf.tgf highlights a rule's symbols and its production delimiters") {
	string g_src = read_grammar("src/format/tgf/tgf.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	string input = "start => expr.";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	REQUIRE(tokens.size() == 4);
	CHECK(tokens[0].text == "start");
	CHECK(tokens[0].type == "variable");
	CHECK(tokens[1].text == "=>");
	CHECK(tokens[1].type == "operator");
	CHECK(tokens[2].text == "expr");
	CHECK(tokens[2].type == "variable");
	CHECK(tokens[3].text == ".");
	CHECK(tokens[3].type == "delimiter");
}

// --- TGF quote-character classification ---

TEST_CASE("tgf.tgf: quote chars in char and string literals are string") {
	string g_src = read_grammar("src/format/tgf/tgf.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	// terminal_char and terminal_string are @highlight'ed as string.
	bool found_tc = false, found_ts = false;
	for (size_t i = 0; i < hl.nt_count(); ++i) {
		string nm = hl.get_nt_name(i);
		string ty = hl.get_nt_type(i);
		if (nm == "terminal_char")   { found_tc = true; CHECK(ty == "string"); }
		if (nm == "terminal_string") { found_ts = true; CHECK(ty == "string"); }
	}
	CHECK(found_tc);
	CHECK(found_ts);

	// Each quoted literal merges into one string token; x is a plain sym, colored variable.
	// production > ("=>") types the arrow operator; production > ('.') types the terminator.
	string input = "x => 'a' | \"bc\".";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	REQUIRE(tokens.size() == 6);
	CHECK(tokens[0].text == "x");
	CHECK(tokens[0].type == "variable");
	CHECK(tokens[1].text == "=>");
	CHECK(tokens[1].type == "operator");
	CHECK(tokens[2].text == "'a'");
	CHECK(tokens[2].type == "string");
	CHECK(tokens[3].text == "|");
	CHECK(tokens[3].type == "operator");
	CHECK(tokens[4].text == "\"bc\"");
	CHECK(tokens[4].type == "string");
	CHECK(tokens[5].text == ".");
	CHECK(tokens[5].type == "delimiter");
}

TEST_CASE("tgf.tgf self-highlighting: quotes in tgf.tgf source are string") {
	// terminal_string and terminal_char regions must be fully opaque string.
	string g_src = read_grammar("src/format/tgf/tgf.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	// Each quoted literal merges into one string token; ch is a plain sym, colored variable.
	// production > ("=>") types the arrow operator; production > ('.') types the terminator.
	string input = "ch => \"'\" | '\\''.";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	REQUIRE(tokens.size() == 6);
	CHECK(tokens[0].text == "ch");
	CHECK(tokens[0].type == "variable");
	CHECK(tokens[1].text == "=>");
	CHECK(tokens[1].type == "operator");
	CHECK(tokens[2].type == "string");
	CHECK(tokens[3].text == "|");
	CHECK(tokens[3].type == "operator");
	CHECK(tokens[4].type == "string");
	CHECK(tokens[5].text == ".");
	CHECK(tokens[5].type == "delimiter");
}

// --- tgf.test.tgf grammar ---

TEST_CASE("tgf.test.tgf: quotes of a char literal and a string literal are string") {
	string g_src = read_grammar("src/format/tgf.test/tgf.test.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	// 'a' is a char_lit embedded in the matcher; "b" is a quoted_string item.
	string input = "x > 'a' : \"b\".\n";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	bool found_char = false, found_str = false;
	for (auto& t : tokens) {
		CAPTURE(t.text);
		if (t.text == "'a'") { found_char = true; CHECK(t.type == "string"); }
		if (t.text == "\"b\"") { found_str = true; CHECK(t.type == "string"); }
	}
	CHECK(found_char);
	CHECK(found_str);
}

// --- Error recovery ---

TEST_CASE("incomplete input produces tokens via fallback") {
	string g_src = read_grammar("src/format/json/json.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	// Simple incomplete input triggers fallback tokenization.
	auto data = hl.get_tokens("abc 123 +");
	auto tokens = decode(data, "abc 123 +");
	// Fallback classifies abc as variable, 123 as number, + as operator.
	REQUIRE(tokens.size() == 3);
	CHECK(tokens[0].text == "abc");
	CHECK(tokens[0].type == "variable");
	CHECK(tokens[1].text == "123");
	CHECK(tokens[1].type == "number");
	CHECK(tokens[2].text == "+");
	CHECK(tokens[2].type == "operator");
}

TEST_CASE("fallback colors quoted spans as string, not operator") {
	string g_src = read_grammar("src/format/json/json.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	// Does not parse as JSON -> whole input goes through the fallback.
	string input = "@@ \"hi there\" 'x'";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);

	// The quoted spans (including their quotes) must be string.
	bool dq = false, sq = false;
	for (auto& t : tokens) {
		CAPTURE(t.text);
		CAPTURE(t.type);
		if (t.text == "\"hi there\"") { dq = true; CHECK(t.type == "string"); }
		if (t.text == "'x'")         { sq = true; CHECK(t.type == "string"); }
		// No bare quote should remain classified operator.
		if (t.text == "\"" || t.text == "'") CHECK(t.type != "operator");
	}
	CHECK(dq);
	CHECK(sq);
}

TEST_CASE("mid-document parse error gives tree tokens then fallback tokens") {
	string g_src =
		"@highlight keyword : a.\n"
		"start => a.\n"
		"a => \"foo\".\n";
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	string input = "foo$$$";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	REQUIRE(tokens.size() == 2);
	CHECK(tokens[0].text == "foo");
	CHECK(tokens[0].type == "keyword");
	CHECK(tokens[1].text == "$$$");
	CHECK(tokens[1].type == "operator");
}

TEST_CASE("empty source produces no tokens with a minimal grammar") {
	syntax_highlighting hl("start => 'a'.");
	REQUIRE(hl.good());
	auto data = hl.get_tokens("");
	CHECK(data.empty());
}

TEST_CASE("empty source produces no tokens") {
	string g_src = read_grammar("src/format/json/json.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());
	auto data = hl.get_tokens("");
	CHECK(data.empty());
}

TEST_CASE("diagnostics include the loaded grammar's negation cycles") {
	syntax_highlighting hl(
		"start => a | 'q'. a => d & ~b. b => d & ~a. d => \"x\".");
	REQUIRE(hl.good());
	CHECK(hl.diagnostics().find("Negations can form a cycle")
		!= string::npos);
}

// --- Bad grammar ---

TEST_CASE("bad grammar gives good() == false, diagnostics, no exception") {
	syntax_highlighting hl("start => (.\n");
	CHECK_FALSE(hl.good());
	CHECK_FALSE(hl.diagnostics().empty());
	auto data = hl.get_tokens("anything");
	CHECK(data.empty());
}

// --- Heuristics on/off and the resolved flag ---

TEST_CASE("no @highlight and no auto emits no token") {
	syntax_highlighting hl("start => \"function\".\n");
	REQUIRE(hl.good());
	auto data = hl.get_tokens("function");
	CHECK(data.empty());
}

TEST_CASE("same grammar with @highlight auto emits tokens") {
	syntax_highlighting hl("@highlight auto.\nstart => \"function\".\n");
	REQUIRE(hl.good());
	auto data = hl.get_tokens("function");
	CHECK_FALSE(data.empty());
}

TEST_CASE("constructor false suppresses tokens even when grammar says auto") {
	syntax_highlighting hl(
		"@highlight auto.\nstart => \"function\".\n", false);
	REQUIRE(hl.good());
	auto data = hl.get_tokens("function");
	CHECK(data.empty());
}

TEST_CASE("constructor true emits tokens even when grammar doesn't say auto") {
	syntax_highlighting hl("start => \"function\".\n", true);
	REQUIRE(hl.good());
	auto data = hl.get_tokens("function");
	CHECK_FALSE(data.empty());
}

// --- @highlight directive behavior ---

TEST_CASE("@highlight inside a comment has no effect") {
	syntax_highlighting hl(
		"# @highlight keyword : start.\nstart => \"function\".\n");
	REQUIRE(hl.good());
	auto data = hl.get_tokens("function");
	CHECK(data.empty());
}

TEST_CASE("@highlight multi-pair directive applies both pairs") {
	syntax_highlighting hl(
		"@highlight keyword : a; comment : b.\n"
		"start => a b.\n"
		"a => \"x\".\n"
		"b => \"y\".\n");
	REQUIRE(hl.good());
	auto data = hl.get_tokens("xy");
	auto tokens = decode(data, "xy");
	REQUIRE(tokens.size() == 2);
	CHECK(tokens[0].text == "x");
	CHECK(tokens[0].type == "keyword");
	CHECK(tokens[1].text == "y");
	CHECK(tokens[1].type == "comment");
}

TEST_CASE("@highlight with an unknown type warns") {
	syntax_highlighting hl("@highlight keywrod : start.\nstart => \"x\".\n");
	REQUIRE(hl.good());
	CHECK(hl.diagnostics().find("Unknown highlight type") != string::npos);
}

TEST_CASE("@highlight of an undefined plain name warns unproductive") {
	syntax_highlighting hl(
		"@highlight keyword : nosuch.\nstart => \"x\".\n");
	REQUIRE(hl.good());
	CHECK(hl.diagnostics().find("Unproductive nonterminal") != string::npos);
}

TEST_CASE("clean TGF-like document gives tree tokens: @ is keyword, . is delimiter") {
	// A small representative grammar stands in for the repository's tgf.tgf.
	string g_src =
		"@use char class alpha.\n"
		"@highlight keyword : directive_marker; delimiter : dot.\n"
		"start => directive_marker sym dot.\n"
		"directive_marker => \"@\".\n"
		"sym => alpha+.\n"
		"dot => \".\".\n";
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	string input = "@foo.";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	bool found_at = false, found_dot = false;
	for (auto& t : tokens) {
		if (t.text == "@") { found_at = true; CHECK(t.type == "keyword"); }
		if (t.text == ".") { found_dot = true; CHECK(t.type == "delimiter"); }
	}
	CHECK(found_at);
	CHECK(found_dot);
}

TEST_CASE("a typed ancestor colors a terminal through an untyped intermediate nonterminal") {
	// wrapper is typed, middle is not: 'x' must take wrapper's type, not middle's no_type.
	syntax_highlighting hl(
		"@highlight keyword : wrapper.\n"
		"start => wrapper.\n"
		"wrapper => middle.\n"
		"middle => 'x'.\n");
	REQUIRE(hl.good());

	auto data = hl.get_tokens("x");
	auto tokens = decode(data, "x");
	REQUIRE(tokens.size() == 1);
	CHECK(tokens[0].text == "x");
	CHECK(tokens[0].type == "keyword");
}

// --- treemr patterns in @highlight ---

TEST_CASE("treemr pattern with a capture types only the captured nodes") {
	syntax_highlighting hl(
		"@use char class alpha.\n"
		"@highlight variable : sym.\n"
		"@highlight operator : production > (\"=>\").\n"
		"start => production.\n"
		"production => sym \"=>\" sym.\n"
		"sym => alpha+.\n");
	REQUIRE(hl.good());

	string input = "a=>b";
	auto tokens = decode(hl.get_tokens(input), input);
	REQUIRE(tokens.size() == 3);
	CHECK(tokens[0].text == "a");
	CHECK(tokens[0].type == "variable");
	CHECK(tokens[1].text == "=>");
	CHECK(tokens[1].type == "operator");
	CHECK(tokens[2].text == "b");
	CHECK(tokens[2].type == "variable");
}

TEST_CASE("treemr pattern without captures types the whole match root span") {
	syntax_highlighting hl(
		"@use char class alpha.\n"
		"@highlight operator : production > \"=>\".\n"
		"start => production.\n"
		"production => sym \"=>\" sym.\n"
		"sym => alpha+.\n");
	REQUIRE(hl.good());

	string input = "a=>b";
	auto tokens = decode(hl.get_tokens(input), input);
	REQUIRE(tokens.size() == 1);
	CHECK(tokens[0].text == "a=>b");
	CHECK(tokens[0].type == "operator");
}

TEST_CASE("a treemr pattern types each terminal of a repetition") {
	// the '.' children of one group are siblings, so one root holds both
	syntax_highlighting hl(
		"@use char class alpha.\n"
		"@highlight delimiter : group > ('.').\n"
		"start => group.\n"
		"group => (word '.')* word.\n"
		"word => alpha+.\n");
	REQUIRE(hl.good());

	string input = "a.b.c";
	auto tokens = decode(hl.get_tokens(input), input);
	REQUIRE(tokens.size() == 2);
	CHECK(tokens[0].text == ".");
	CHECK(tokens[0].col == 1u);
	CHECK(tokens[0].type == "delimiter");
	CHECK(tokens[1].text == ".");
	CHECK(tokens[1].col == 3u);
	CHECK(tokens[1].type == "delimiter");
}

TEST_CASE("a bad treemr pattern is diagnosed and other entries still work") {
	syntax_highlighting hl(
		"@use char class alpha.\n"
		"@highlight keyword : sym.\n"
		"@highlight operator : (bad.\n"
		"start => sym.\n"
		"sym => alpha+.\n");
	REQUIRE(hl.good());
	CHECK(hl.diagnostics().find("invalid treemr pattern")
		!= string::npos);

	string input = "abc";
	auto tokens = decode(hl.get_tokens(input), input);
	REQUIRE(tokens.size() == 1);
	CHECK(tokens[0].text == "abc");
	CHECK(tokens[0].type == "keyword");
}

TEST_CASE("a later treemr pattern wins on the same node") {
	syntax_highlighting hl(
		"@use char class alpha.\n"
		"@highlight keyword : production > (\"=>\").\n"
		"@highlight operator : production > (\"=>\").\n"
		"start => production.\n"
		"production => sym \"=>\" sym.\n"
		"sym => alpha+.\n");
	REQUIRE(hl.good());

	string input = "a=>b";
	auto tokens = decode(hl.get_tokens(input), input);
	REQUIRE(tokens.size() == 1);
	CHECK(tokens[0].text == "=>");
	CHECK(tokens[0].type == "operator");
}

// --- glob_match ---

TEST_CASE("glob_match: exact and star patterns") {
	CHECK(token_classifier::glob_match("foo", "foo"));
	CHECK_FALSE(token_classifier::glob_match("foo", "foobar"));
	CHECK(token_classifier::glob_match("*", "anything"));
	CHECK(token_classifier::glob_match("*", ""));
}

TEST_CASE("glob_match: prefix and suffix patterns") {
	CHECK(token_classifier::glob_match("*foo", "xxfoo"));
	CHECK_FALSE(token_classifier::glob_match("*foo", "fooxx"));
	CHECK(token_classifier::glob_match("foo*", "fooxx"));
	CHECK_FALSE(token_classifier::glob_match("foo*", "xxfoo"));
}

TEST_CASE("glob_match: foo*bar table") {
	CHECK(token_classifier::glob_match("foo*bar", "foobar"));
	CHECK(token_classifier::glob_match("foo*bar", "fooXbar"));
	CHECK_FALSE(token_classifier::glob_match("foo*bar", "bar_foo"));
	CHECK_FALSE(token_classifier::glob_match("foo*bar", "fooba"));
}

TEST_CASE("glob_match: a*b rejects a name without a") {
	CHECK_FALSE(token_classifier::glob_match("a*b", "xb"));
	CHECK_FALSE(token_classifier::glob_match("a*b", "xyz"));
	CHECK(token_classifier::glob_match("a*b", "ab"));
}

TEST_CASE("glob_match: multiple middle segments in order") {
	CHECK(token_classifier::glob_match("a*b*c*", "aXbYcZ"));
	CHECK(token_classifier::glob_match("a*b*c*", "abc"));
	CHECK_FALSE(token_classifier::glob_match("a*b*c*", "acb"));
}

// --- Content-driven classification heuristics ---

TEST_CASE("content heuristic classifies without naming conventions") {
	// Rule names a/b/c/d carry no hints; classification comes from production structure.
	const char* g_src =
		"@use char class digit, alpha.\n"
		"@inline char classes.\n"
		"start => a sp b sp c sp d.\n"
		"a  => \"function\".\n"   // fixed alpha literal  -> keyword
		"b  => \"==\".\n"          // fixed punct literal  -> operator
		"c  => '\"' alpha+ '\"'.\n" // quote-delimited body -> string
		"d  => digit+.\n"          // digit class (via +)  -> number
		"sp => ' '.\n";
	syntax_highlighting hl(g_src, true);
	REQUIRE(hl.good());

	string input = "function == \"hi\" 42";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	REQUIRE(tokens.size() == 4);

	CAPTURE(tokens[0].type);
	CAPTURE(tokens[1].type);
	CAPTURE(tokens[2].type);
	CAPTURE(tokens[3].type);

	CHECK(tokens[0].text == "function");
	CHECK(tokens[0].type == "keyword");
	CHECK(tokens[1].text == "==");
	CHECK(tokens[1].type == "operator");
	CHECK(tokens[2].text == "\"hi\"");
	CHECK(tokens[2].type == "string");
	CHECK(tokens[3].text == "42");
	CHECK(tokens[3].type == "number");
}

TEST_CASE("digit/xdigit char classes classify as number") {
	syntax_highlighting hl(
		"@use char class digit, xdigit.\n"
		"start => digit+ | xdigit+.\n", true);
	REQUIRE(hl.good());

	bool saw_digit = false, saw_xdigit = false;
	for (size_t i = 0; i < hl.nt_count(); ++i) {
		string nm = hl.get_nt_name(i);
		if (nm == "digit")  { CHECK(hl.get_nt_type(i) == "number");
			saw_digit = true; }
		if (nm == "xdigit") { CHECK(hl.get_nt_type(i) == "number");
			saw_xdigit = true; }
	}
	CHECK(saw_digit);
	CHECK(saw_xdigit);

	// The terminals matched via the digit class are colored number.
	auto data = hl.get_tokens("42");
	auto tokens = decode(data, "42");
	REQUIRE(tokens.size() == 1);
	CAPTURE(tokens[0].type);
	CHECK(tokens[0].text == "42");
	CHECK(tokens[0].type == "number");
}

// --- merge_pass ---

TEST_CASE("merge_pass joins two adjacent string tokens from different parents") {
	syntax_highlighting hl(
		"@highlight string : a, b.\n"
		"start => a b.\n"
		"a => \"foo\".\n"
		"b => \"bar\".\n");
	REQUIRE(hl.good());

	auto data = hl.get_tokens("foobar");
	auto tokens = decode(data, "foobar");
	REQUIRE(tokens.size() == 1);
	CHECK(tokens[0].text == "foobar");
	CHECK(tokens[0].type == "string");
}

// --- UTF-8 / UTF-16 positions ---

TEST_CASE("UTF-8 astral character gives correct UTF-16 length") {
	syntax_highlighting hl("@use char class any.\nstart => any+.\n", true);
	REQUIRE(hl.good());

	// U+1F600, a 4-byte UTF-8 sequence that counts as 2 UTF-16 units.
	string emoji = "\xF0\x9F\x98\x80";
	string input = "a" + emoji + "b";
	auto data = hl.get_tokens(input);
	REQUIRE(data.size() == 5);
	CHECK(data[0] == 0); // line
	CHECK(data[1] == 0); // col
	CHECK(data[2] == 4); // 'a'(1) + astral(2) + 'b'(1) = 4 UTF-16 units
}

// --- get_token_types / get_nt_name ---

TEST_CASE("token type names match idni::highlight_token_types exactly") {
	auto names = syntax_highlighting::get_token_types();
	REQUIRE(names.size() == highlight_token_types.size());
	for (size_t i = 0; i < highlight_token_types.size(); ++i) {
		CAPTURE(i);
		CHECK(names[i] == highlight_token_types[i]);
	}
}

TEST_CASE("get_nt_name returns names for valid ids") {
	string g_src = read_grammar("src/format/json/json.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	// Iterate until we find "start" or exhaust the container.
	bool found_start = false;
	for (size_t i = 0; i < hl.nt_count(); ++i) {
		string name = hl.get_nt_name(i);
		if (name == "start") { found_start = true; break; }
	}
	CHECK(found_start);
}

// --- flush_run: a token never spans a line ---

TEST_CASE("flush_run drops a comment token's trailing newline") {
	string g_src =
		"@highlight comment : c.\n"
		"start => c x.\n"
		"c => \"# hi\" '\\n'.\n"
		"x => \"ok\".\n";
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	string input = "# hi\nok";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);
	REQUIRE(tokens.size() == 1);
	CHECK(tokens[0].text == "# hi");
	CHECK(tokens[0].type == "comment");
	CHECK(tokens[0].line == 0);
	CHECK(tokens[0].text.size() == 4);
}

TEST_CASE("flush_run splits a CRLF-embedded quoted csv field into one token per line") {
	string g_src = read_grammar("src/format/csv/csv.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	string input = "\"ab\r\ncd\",x";
	auto data = hl.get_tokens(input);
	auto tokens = decode(data, input);

	REQUIRE(tokens.size() >= 3);
	CHECK(tokens[0].text == "\"ab");
	CHECK(tokens[0].type == "string");
	CHECK(tokens[0].line == 0);
	CHECK(tokens[1].text == "cd\"");
	CHECK(tokens[1].type == "string");
	CHECK(tokens[1].line == 1);
	CHECK(tokens[2].text == ",");
	CHECK(tokens[2].type == "operator");
	CHECK(tokens[2].line == 1);
	for (auto& t : tokens) {
		CHECK(t.text.find('\r') == string::npos);
		CHECK(t.text.find('\n') == string::npos);
	}
}

// --- get_tokens: an error at end of input skips the redundant prefix parse ---

TEST_CASE("an error at end of input gives fallback tokens for the whole document") {
	string g_src = "start => \"ab\".\n";
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());

	auto data = hl.get_tokens("a");
	auto tokens = decode(data, "a");

	// No tree exists for a failed parse; the byte reaches the caller as a fallback token only.
	REQUIRE(tokens.size() == 1);
	CHECK(tokens[0].text == "a");
	CHECK(tokens[0].type == "variable");
}

// --- classify_by_content: the first literal alternative decides a mixed rule ---

TEST_CASE("classify_by_content: first literal alternative decides for a mixed word/punct rule") {
	string g_src = "start => x.\nx => \"true\" | \"!\".\n";
	syntax_highlighting hl(g_src, true);
	REQUIRE(hl.good());

	auto data = hl.get_tokens("true");
	auto tokens = decode(data, "true");
	REQUIRE(tokens.size() == 1);
	CHECK(tokens[0].text == "true");
	CHECK(tokens[0].type == "keyword");
}

// --- utf16_units: a span boundary cutting a multi-byte character ---

TEST_CASE("utf16_units counts only the bytes inside a span cut mid-character") {
	string g_src = "@use char class any.\nstart => any any any.\n";
	syntax_highlighting hl(g_src, true);
	REQUIRE(hl.good());

	// The first 3 bytes of the 4-byte U+1F600 sequence; the 4th byte never
	// arrives, so the grammar's own span boundary cuts the character.
	string input = "\xF0\x9F\x98";
	auto data = hl.get_tokens(input);
	REQUIRE(data.size() == 5);
	CHECK(data[2] == 3); // 3 raw bytes, not the 2-unit surrogate pair of a complete sequence
}

// --- Every @highlight pair in the five repository grammars has an effect ---

TEST_CASE("every @highlight pair in the five repository grammars has an effect") {
	struct grammar_case { string path; string sample; };
	vector<grammar_case> cases = {
		{ "src/format/csv/csv.tgf",
			"name,age,city\r\n\"Doe, John\",30,\"New York\"\r\nJane,25,LA\r\n" },
		{ "src/format/json/json.tgf",
			"{\"name\": \"Alice\", \"age\": 30, \"active\": true, "
			"\"tags\": [\"x\", \"y\"], \"note\": \"a\\nb\", \"meta\": null}" },
		{ "src/format/tgf/tgf.tgf",
			"# grammar demo\n"
			"@highlight keyword : kw.\n"
			"start  => kw sym esc num rep alt.\n"
			"kw     => \"let\".\n"
			"esc    => '\\n' | \"a\\tb\".\n"
			"num    => 0x1F.\n"
			"rep    => 'x'*.\n"
			"alt    => 'a' | 'b'.\n"
			"sym    => alpha+.\n" },
		{ "src/tgf/tgf_repl.tgf",
			"parse \"hi\\x41\". set tt on. get s" },
		{ "src/format/tgf.test/tgf.test.tgf",
			"# demo comment\n@raw comment : \"# c\", \"\\x41\".\n" },
	};

	for (auto& gc : cases) {
		CAPTURE(gc.path);
		string g_src = read_grammar(gc.path);

		nonterminals<char, char> nts;
		auto gr = tgf<char, char>::from_string(nts, g_src);
		REQUIRE(gr.has_value());
		auto& highlights = gr.value().opt().highlights;
		REQUIRE_FALSE(highlights.empty());

		syntax_highlighting hl(g_src, false);
		REQUIRE(hl.good());
		auto data = hl.get_tokens(gc.sample);
		auto tokens = decode(data, gc.sample);
		std::set<string> doc_types;
		for (auto& t : tokens) doc_types.insert(t.type);

		for (auto& pr : highlights) {
			CAPTURE(pr.first);
			CHECK(doc_types.count(pr.first) > 0);
		}
	}
}

// --- whitespace-rule naming has no special effect on classification ---

TEST_CASE("a whitespace rule's name does not affect the token list, only its type does") {
	string g1 =
		"@highlight keyword : kw.\n"
		"start => kw _ kw.\n"
		"_      => ' '.\n"
		"kw     => \"let\".\n";
	string g2 =
		"@highlight keyword : kw.\n"
		"start => kw blank kw.\n"
		"blank  => ' '.\n"
		"kw     => \"let\".\n";

	syntax_highlighting hl1(g1, false);
	syntax_highlighting hl2(g2, false);
	REQUIRE(hl1.good());
	REQUIRE(hl2.good());

	string input = "let let";
	auto tokens1 = decode(hl1.get_tokens(input), input);
	auto tokens2 = decode(hl2.get_tokens(input), input);

	REQUIRE(tokens1.size() == tokens2.size());
	for (size_t i = 0; i < tokens1.size(); ++i) {
		CAPTURE(i);
		CHECK(tokens1[i].text == tokens2[i].text);
		CHECK(tokens1[i].type == tokens2[i].type);
		CHECK(tokens1[i].line == tokens2[i].line);
		CHECK(tokens1[i].col == tokens2[i].col);
	}
}

TEST_CASE("tgf.tgf highlights a lookaround of a range") {
	string g_src = read_grammar("src/format/tgf/tgf.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());
	string input = "x => >'a'..'z' y | <!('a'..'z' | '_') y.";
	auto tokens = decode(hl.get_tokens(input), input);
	const vector<pair<string, string>> expected = {
		{ "variable", "x" }, { "operator", "=>" }, { "operator", ">" },
		{ "string", "'a'" }, { "operator", ".." }, { "string", "'z'" },
		{ "variable", "y" }, { "operator", "|" }, { "operator", "<!(" },
		{ "string", "'a'" }, { "operator", ".." }, { "string", "'z'" },
		{ "operator", "|" }, { "string", "'_'" }, { "operator", ")" },
		{ "variable", "y" }, { "delimiter", "." } };
	REQUIRE(tokens.size() == expected.size());
	for (size_t i = 0; i != tokens.size(); ++i) {
		CAPTURE(i);
		CHECK(tokens[i].type == expected[i].first);
		CHECK(tokens[i].text == expected[i].second);
	}
}

TEST_CASE("tgf.tgf highlights @use as, with and a prefixed name") {
	string g_src = read_grammar("src/format/tgf/tgf.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());
	string input = "@use \"a.tgf\" as x with s as S, t as T.\n"
		"start => x::w S.";
	auto tokens = decode(hl.get_tokens(input), input);
	map<string, vector<string>> types;
	for (const auto& t : tokens) types[t.text].push_back(t.type);
	CHECK(types["with"] == vector<string>{ "keyword" });
	CHECK(types["as"] == vector<string>(3, "keyword"));
	CHECK(types["\"a.tgf\""] == vector<string>{ "string" });
	CHECK(types["x::w"] == vector<string>{ "variable" });
	REQUIRE_FALSE(types["S"].empty());
	CHECK(types["S"].back() == "variable");
}

TEST_CASE("@highlight of a rule of a prefixed file types its tokens") {
	for (const bool prefixed : { true, false }) {
		CAPTURE(prefixed);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(prefixed
				? "@use \"a.tgf\" as x.\nstart => x::w.\n"
				: "@use \"a.tgf\".\nstart => w.\n"),
			tgf<char>::source_map{ { "a.tgf",
				"@highlight keyword: w.\nw => \"q\".\n" } });
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser<char> p(g);
		syntax_highlighting hl(p);
		REQUIRE(hl.good());
		CHECK(hl.diagnostics().find("invalid treemr") == string::npos);
		auto tokens = decode(hl.get_tokens("q"), "q");
		REQUIRE(tokens.size() == 1);
		CHECK(tokens[0].type == "keyword");
	}
}

TEST_CASE("with heuristics on, a rule named ws still lets a keyword color and emits no token over the space") {
	string g_src =
		"start => kw ws kw.\n"
		"ws     => ' '.\n"
		"kw     => \"let\".\n";
	syntax_highlighting hl(g_src, true);
	REQUIRE(hl.good());

	string input = "let let";
	auto tokens = decode(hl.get_tokens(input), input);

	REQUIRE(tokens.size() == 2);
	CHECK(tokens[0].text == "let");
	CHECK(tokens[0].type == "keyword");
	CHECK(tokens[1].text == "let");
	CHECK(tokens[1].type == "keyword");
}

// --- byte tokens ---

// The grammar of the byte token cases, with Unicode letters.
static const string utf8_grammar =
	"@use char class unicode_alpha.\n"
	"@highlight keyword : kw; string : str; variable : w.\n"
	"start => item (sep item)*.\n"
	"sep   => ' ' | '\\n'.\n"
	"item  => kw | str | w.\n"
	"kw    => \"let\".\n"
	"str   => '\"' unicode_alpha* '\"'.\n"
	"w     => unicode_alpha+.\n";

// The UTF-16 code units of the bytes [a, b) of src, all in the BMP here.
static uint32_t utf16_count(const string& s, size_t a, size_t b) {
	uint32_t n = 0;
	for (size_t i = a; i < b; ++i)
		if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) ++n;
	return n;
}

// The byte tokens give the same tokens as the VS Code form.
template <typename H>
static void check_same_tokens(H& hl, const string& src) {
	auto bytes = hl.byte_tokens(src);
	REQUIRE(bytes.has_value());
	auto vs = hl.get_tokens(src);
	REQUIRE(vs.size() == bytes.value().size() * 5);
	std::vector<size_t> line_start{ 0 };
	for (size_t i = 0; i != src.size(); ++i)
		if (src[i] == '\n') line_start.push_back(i + 1);
	uint32_t line = 0, col = 0;
	for (size_t k = 0; k != bytes.value().size(); ++k) {
		CAPTURE(k);
		const auto& t = bytes.value()[k];
		line += vs[k * 5];
		col = vs[k * 5] == 0 ? col + vs[k * 5 + 1] : vs[k * 5 + 1];
		CHECK(t.line == line);
		CHECK(col == utf16_count(src, line_start[t.line], t.start));
		CHECK(vs[k * 5 + 2] == utf16_count(src, t.start, t.end));
		CHECK(vs[k * 5 + 3] == t.type);
		CHECK(t.col == t.start - line_start[t.line]);
	}
}

TEST_CASE("byte tokens count bytes of UTF-8 text with more than one byte") {
	nonterminals<char, char32_t> nts;
	auto gr = tgf<char, char32_t>::from_string(nts, utf8_grammar);
	REQUIRE(gr.has_value());
	grammar<char, char32_t> g = std::move(gr).value();
	parser<char, char32_t> p(g, default_parser_options<char, char32_t>());
	basic_syntax_highlighting<char32_t> hl(p);
	REQUIRE(hl.good());
	// "žluť" and "kůň" have letters of two bytes
	const string src = "let \"\xc5\xbelu\xc5\xa5\" k\xc5\xaf\xc5\x88\nlet";
	auto r = hl.byte_tokens(src);
	REQUIRE(r.has_value());
	const auto& t = r.value();
	REQUIRE(t.size() == 4);
	const auto& names = token_legend::token_type_names();
	CHECK(t[0].start == 0);  CHECK(t[0].end == 3);
	CHECK(names[t[0].type] == "keyword");
	CHECK(t[1].start == 4);  CHECK(t[1].end == 12);
	CHECK(names[t[1].type] == "string");
	CHECK(t[2].start == 13); CHECK(t[2].end == 18);
	CHECK(names[t[2].type] == "variable");
	CHECK(t[2].line == 0);   CHECK(t[2].col == 13);
	CHECK(t[3].start == 19); CHECK(t[3].end == 22);
	CHECK(t[3].line == 1);   CHECK(t[3].col == 0);
	check_same_tokens(hl, src);
}

TEST_CASE("the parser form and the text form give the same tokens") {
	nonterminals<char, char32_t> nts;
	auto gr = tgf<char, char32_t>::from_string(nts, utf8_grammar);
	REQUIRE(gr.has_value());
	grammar<char, char32_t> g = std::move(gr).value();
	parser<char, char32_t> p(g, default_parser_options<char, char32_t>());
	basic_syntax_highlighting<char32_t> from_parser(p);
	basic_syntax_highlighting<char32_t> from_text(utf8_grammar);
	REQUIRE(from_text.good());
	for (const string& src : { string("let k\xc5\xaf\xc5\x88"),
		string("let \"\xc5\xbe\" x\nk") })
	{
		CAPTURE(src);
		CHECK(from_parser.get_tokens(src) == from_text.get_tokens(src));
		check_same_tokens(from_parser, src);
	}
}

TEST_CASE("a generated parser keeps the highlight types of its grammar") {
	CHECK_FALSE(json_parser_data::grammar_options().highlights.empty());
	basic_syntax_highlighting<char32_t> generated(json_parser::instance());
	basic_syntax_highlighting<char32_t> from_text(
		read_grammar("src/format/json/json.tgf"));
	REQUIRE(from_text.good());
	const string src = "{\"a\":[1,true]}";
	auto a = generated.byte_tokens(src);
	auto b = from_text.byte_tokens(src);
	REQUIRE(a.has_value());
	REQUIRE(b.has_value());
	REQUIRE(a.value().size() == b.value().size());
	CHECK_FALSE(a.value().empty());
	for (size_t i = 0; i != a.value().size(); ++i) {
		const auto& x = a.value()[i];
		const auto& y = b.value()[i];
		CAPTURE(i);
		CHECK(x.start == y.start);
		CHECK(x.end == y.end);
		CHECK(x.type == y.type);
	}
}

TEST_CASE("byte tokens of an input that does not parse") {
	nonterminals<char, char32_t> nts;
	auto gr = tgf<char, char32_t>::from_string(nts, utf8_grammar);
	REQUIRE(gr.has_value());
	grammar<char, char32_t> g = std::move(gr).value();
	parser<char, char32_t> p(g, default_parser_options<char, char32_t>());
	basic_syntax_highlighting<char32_t> hl(p);
	// the parsed part, then the fallback after the second space
	const string src = "let k\xc5\xaf\xc5\x88  12 \"x";
	auto r = hl.byte_tokens(src);
	REQUIRE(r.has_value());
	REQUIRE_FALSE(r.value().empty());
	CHECK(r.value()[0].start == 0);
	const auto& last = r.value().back();
	CHECK(last.end == src.size());
	CHECK(token_legend::token_type_names()[last.type] == "string");
	check_same_tokens(hl, src);
}

TEST_CASE("the byte tokens of a char grammar match the VS Code form") {
	string g_src = read_grammar("src/format/json/json.tgf");
	syntax_highlighting hl(g_src);
	REQUIRE(hl.good());
	check_same_tokens(hl, string("{\"k\xc3\xa9y\": [1, true, null],\n"
		" \"b\": \"\xe2\x82\xac\"}"));
}

TEST_CASE("byte tokens of a highlighter with no grammar give an error") {
	syntax_highlighting hl("start => .");
	REQUIRE_FALSE(hl.good());
	auto r = hl.byte_tokens("x");
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == diagnostics::code::no_grammar);
}

// --- set_option ---

// The type name of the one token of @p src, or "" when the count is not one.
string only_type(syntax_highlighting& hl, const string& src) {
	auto tokens = decode(hl.get_tokens(src), src);
	return tokens.size() == 1 ? tokens[0].type : "";
}

TEST_CASE("set_option start parses from another nonterminal") {
	syntax_highlighting hl(
		"@highlight keyword : kw; comment : word.\n"
		"start => kw.\nother => word.\nkw => \"a\".\nword => \"b\".\n");
	REQUIRE(hl.good());
	CHECK(only_type(hl, "b") != "comment");
	auto r = hl.set_option("start", "other");
	REQUIRE_FALSE(r.has_error());
	CHECK(only_type(hl, "b") == "comment");
}

TEST_CASE("set_option dynamic gives the values of a @dynamic nonterminal") {
	syntax_highlighting hl(
		"@dynamic tn defaults v.\n@highlight keyword : tn.\nstart => tn.\n");
	REQUIRE(hl.good());
	CHECK(only_type(hl, "v") == "keyword");
	CHECK(only_type(hl, "w") != "keyword");
	auto r = hl.set_option("dynamic", "tn=v,tn=w");
	REQUIRE_FALSE(r.has_error());
	CHECK(only_type(hl, "w") == "keyword");
	CHECK(only_type(hl, "v") == "keyword");
}

TEST_CASE("set_option keeps the directives of the grammar") {
	syntax_highlighting hl(
		"@start other.\n@highlight comment : word.\n"
		"start => \"a\".\nother => word.\nword => \"b\".\n");
	REQUIRE(hl.good());
	REQUIRE(only_type(hl, "b") == "comment");
	auto r = hl.set_option("auto-disambiguate", "false");
	REQUIRE_FALSE(r.has_error());
	CHECK(only_type(hl, "b") == "comment");
}

TEST_CASE("set_option of an unknown name or a bad value gives an error") {
	syntax_highlighting hl("@highlight keyword : start.\nstart => \"a\".\n");
	REQUIRE(hl.good());
	CHECK(hl.set_option("no-such-option", "x").has_error());
	CHECK(hl.set_option("start", "nosuch").has_error());
	CHECK(only_type(hl, "a") == "keyword");
}

TEST_CASE("two highlighters keep their options apart") {
	const string g = "@highlight keyword : kw; comment : word.\n"
		"start => kw.\nother => word.\nkw => \"a\".\nword => \"b\".\n";
	syntax_highlighting one(g), two(g);
	REQUIRE(one.good());
	REQUIRE(two.good());
	REQUIRE_FALSE(one.set_option("start", "other").has_error());
	CHECK(only_type(one, "b") == "comment");
	CHECK(only_type(two, "a") == "keyword");
	CHECK(only_type(two, "b") != "comment");
}

TEST_CASE("set_option on the grammar of another parser gives an error") {
	auto& p = json_parser::instance();
	basic_syntax_highlighting<char32_t> hl(p);
	auto r = hl.set_option("start", "value");
	CHECK(r.report().first_error_code()
		== diagnostics::code::unsupported_operation);
}

// --- the variant of the head of a text ---

// Both variants parse the same words, each with its own token type.
string head_grammar(const string& head_rule) {
	return "@use char class alpha, alnum, space, any.\n"
		"@variants v1: g1; v2: g2.\n"
		"@variant v1.\n"
		"@highlight keyword: word_a; string: word_b.\n"
		"@highlight variant: " + head_rule
			+ ", directive > (key > \"variant\") % (value).\n"
		"start     => _ [ directive _ ] item (_ item)* _.\n"
		"head      => _ [ directive ] [ rest ].\n"
		"rest      => any+ & ~('@' any*).\n"
		"head2     => _ directive any*.\n"
		"directive => '@' key ' ' value '.'.\n"
		"key       => \"variant\" | \"other\".\n"
		"value     => alnum+.\n"
		"item[g1]  => word_a.\n"
		"item[g2]  => word_b.\n"
		"word_a    => alpha+.\n"
		"word_b    => alpha+.\n"
		"_         => space*.\n";
}

struct head_result {
	string type;      // the type of the last token
	string warnings;  // the printed report of byte_tokens()
};

head_result head_tokens(syntax_highlighting& hl, const string& src) {
	auto r = hl.byte_tokens(src);
	REQUIRE(r.has_value());
	REQUIRE_FALSE(r.value().empty());
	ostringstream printed;
	r.report().print(printed);
	const auto& names = token_legend::token_type_names();
	return { names[r.value().back().type], printed.str() };
}

size_t count_of(const string& text, string_view part) {
	size_t n = 0;
	for (size_t at = text.find(part); at != string::npos;
		at = text.find(part, at + part.size())) ++n;
	return n;
}

void check_head_cases(syntax_highlighting& hl) {
	const string_view unknown = parser_strings::messages::unknown_variant;
	auto plain = head_tokens(hl, "abc");
	CHECK(plain.type == "keyword");
	CHECK(plain.warnings.empty());
	auto v2 = head_tokens(hl, "@variant v2.\nabc");
	CHECK(v2.type == "string");
	CHECK(v2.warnings.empty());
	// a text with no head goes back to the default variant
	CHECK(head_tokens(hl, "abc").type == "keyword");
	CHECK(head_tokens(hl, "@variant v2.\nabc").type == "string");
	auto v9 = head_tokens(hl, "@variant v9.\nabc");
	CHECK(v9.type == "keyword");
	CHECK(count_of(v9.warnings, unknown) == 1);
	CHECK(v9.warnings.find("v9") != string::npos);
	auto other = head_tokens(hl, "@other v2.\nabc");
	CHECK(other.type == "keyword");
	CHECK(other.warnings.empty());
}

TEST_CASE("the head of a text selects the variant of an own grammar") {
	syntax_highlighting hl(head_grammar("head"));
	REQUIRE(hl.good());
	check_head_cases(hl);
}

TEST_CASE("the head of a text selects the variant of another parser") {
	nonterminals<char> nts;
	auto gr = tgf<char>::from_string(nts, head_grammar("head"));
	REQUIRE(gr.has_value());
	grammar<char> g = std::move(gr).value();
	parser<char> p(g);
	syntax_highlighting hl(p);
	REQUIRE(hl.good());
	check_head_cases(hl);
}

TEST_CASE("a head that does not parse keeps the default variant") {
	syntax_highlighting hl(head_grammar("head2"));
	REQUIRE(hl.good());
	auto plain = head_tokens(hl, "abc");
	CHECK(plain.type == "keyword");
	CHECK(plain.warnings.empty());
	CHECK(head_tokens(hl, "@variant v2.\nabc").type == "string");
}

TEST_CASE("set_option keeps the default variant after a head variant") {
	syntax_highlighting hl(head_grammar("head"));
	REQUIRE(hl.good());
	REQUIRE(head_tokens(hl, "@variant v2.\nabc").type == "string");
	REQUIRE_FALSE(hl.set_option("auto-disambiguate", "false").has_error());
	CHECK(head_tokens(hl, "abc").type == "keyword");
	REQUIRE_FALSE(hl.set_option("variant", "v2").has_error());
	CHECK(head_tokens(hl, "abc").type == "string");
	CHECK(head_tokens(hl, "@variant v1.\nabc").type == "keyword");
	CHECK(head_tokens(hl, "abc").type == "string");
}

TEST_CASE("set_option highlight-variant with an unknown head rule warns once") {
	const string_view unknown =
		parser_strings::messages::unknown_highlight_variant_rule;
	syntax_highlighting hl(head_grammar("head"));
	REQUIRE(hl.good());
	CHECK(count_of(hl.diagnostics(), unknown) == 0);
	REQUIRE_FALSE(hl.set_option("highlight-variant", "nope, (value)")
		.has_error());
	CHECK(count_of(hl.diagnostics(), unknown) == 1);
	CHECK(head_tokens(hl, "@variant v2.\nabc").type == "keyword");
	CHECK(head_tokens(hl, "abc").type == "keyword");
	CHECK(count_of(hl.diagnostics(), unknown) == 1);
	REQUIRE_FALSE(hl.set_option("highlight-variant",
		"head2, directive > (value)").has_error());
	CHECK(count_of(hl.diagnostics(), unknown) == 0);
	CHECK(head_tokens(hl, "@variant v2.\nabc").type == "string");
}

TEST_CASE("a highlighter with no head rule keeps the variant of its host") {
	nonterminals<char> nts;
	auto gr = tgf<char>::from_string(nts, string(
		"@use char class alpha.\n"
		"@variants v1: g1; v2: g2.\n"
		"@variant v1.\n"
		"@highlight keyword: word_a; string: word_b.\n"
		"start    => item.\n"
		"item[g1] => word_a.\n"
		"item[g2] => word_b.\n"
		"word_a   => alpha+.\n"
		"word_b   => alpha+.\n"));
	REQUIRE(gr.has_value());
	grammar<char> g = std::move(gr).value();
	parser<char> p(g);
	syntax_highlighting hl(p);
	REQUIRE(hl.good());
	CHECK(head_tokens(hl, "abc").type == "keyword");
	REQUIRE_FALSE(g.set_variant("v2").has_error());
	CHECK(head_tokens(hl, "abc").type == "string");
	CHECK(g.opt().variant == "v2");
}

TEST_CASE("a head rule with no production gives the warning once") {
	const string_view unknown =
		parser_strings::messages::unknown_highlight_variant_rule;
	syntax_highlighting hl(
		"@highlight keyword: x.\nstart => x.\nx => y.\n");
	REQUIRE(hl.good());
	REQUIRE_FALSE(hl.set_option("highlight-variant", "y, (y)")
		.has_error());
	CHECK(count_of(hl.diagnostics(), unknown) == 1);
}

TEST_CASE("text_diagnostics holds the warnings of the last text") {
	const string_view unknown = parser_strings::messages::unknown_variant;
	syntax_highlighting hl(head_grammar("head"));
	REQUIRE(hl.good());
	hl.get_tokens("@variant v9.\nabc");
	CHECK(count_of(hl.text_diagnostics(), unknown) == 1);
	CHECK(hl.text_diagnostics().find("v9") != string::npos);
	CHECK(hl.text_diagnostics().find("\x1b[") == string::npos);
	CHECK(count_of(hl.diagnostics(), unknown) == 0);
	hl.get_tokens("abc");
	CHECK(hl.text_diagnostics().empty());
	REQUIRE(hl.byte_tokens("@variant v9.\nabc").has_value());
	CHECK(count_of(hl.text_diagnostics(), unknown) == 1);
	hl.get_tokens("");
	CHECK(hl.text_diagnostics().empty());
}

#endif // PROJECT_SOURCE_DIR
