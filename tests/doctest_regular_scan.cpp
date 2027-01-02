// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// A parse with the DFA scan accepts the inputs of a parse with no scan and
// gives the same raw and shaped trees. The build parses a scanned span again,
// or makes a leaf where the build shaping drops its children.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "recoders.h"
#include "grammar_inspector.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <optional>
#include <iterator>
#include <map>
#include <set>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using namespace std;
using namespace idni;

namespace {

struct tally {
	size_t inputs = 0, found = 0, bad = 0, span_parses = 0, end_drops = 0;
	string first;
};

// The value of a counter in the printed report of a parse.
size_t counter(const diagnostics::report& rep, const string& name) {
	ostringstream os;
	rep.print(os);
	const string text = os.str();
	smatch m;
	const regex re(name + R"re(:\s+(\d+))re");
	return regex_search(text, m, re) ? stoul(m[1]) : 0;
}

template<typename Tt>
string tree_text(tref t) {
	return t ? parser<char, Tt>::tree::get(t).print_to_str() : string();
}

// A scan that accepts a span its rule rejects fails in the build.
bool internal_error(const diagnostics::report& rep) {
	for (const auto& node : rep.nodes())
		if (node.tag == diagnostics::code::internal_error) return true;
	return false;
}

string text(tref t) {
	return tree_text<char>(t);
}

// Parses each input with the scan off, on, on without the end filter, and on
// with all ends, and compares the trees.
template<typename Tt = char>
void compare(const string& src, const vector<string>& inputs, tally& t,
	bool build_shaping = false, const string& variant = "",
	const string& start = "", const option_list& except = {})
{
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char, Tt> nts;
	auto gr = tgf<char, Tt>::from_string(nts, src);
	ostringstream rep;
	gr.report().print(rep);
	INFO(rep.str());
	REQUIRE(gr.has_value());
	grammar<char, Tt> g(std::move(gr).value());
	if (!variant.empty()) REQUIRE_FALSE(g.set_variant(variant).has_error());
	REQUIRE(g.bind_options().has_value());
	if (!except.empty()) REQUIRE(repo.set("regular-except",
		option_value(except)).has_value());
	typename parser<char, Tt>::options popt{};
	if constexpr (std::is_same_v<Tt, char32_t>)
		popt = default_parser_options<char, char32_t>();
	if (!start.empty()) popt.parse_opts.start = g.nt(start).n();
	parser<char, Tt> p(g, popt);
	REQUIRE(p.bind_options().has_value());
	REQUIRE(repo.set("build-shaping", option_value(build_shaping))
		.has_value());
	REQUIRE(repo.set("measure-counters", option_value(true)).has_value());
	for (const auto& in : inputs) {
		++t.inputs;
		REQUIRE(repo.set("regular-scan", option_value(false)).has_value());
		// a tref of one parse is not valid after the next parse
		auto off = p.parse(in.data(), in.size());
		const string off_raw = tree_text<Tt>(
			off.found ? off.get_bintree() : nullptr);
		const string off_shaped = tree_text<Tt>(off.found
			? off.get_shaped_bintree() : nullptr);
		REQUIRE(repo.set("regular-scan", option_value(true)).has_value());
		auto on = p.parse(in.data(), in.size());
		const string on_raw = tree_text<Tt>(
			on.found ? on.get_bintree() : nullptr);
		const string on_shaped = tree_text<Tt>(on.found
			? on.get_shaped_bintree() : nullptr);
		REQUIRE(repo.set("regular-end-filter", option_value(false))
			.has_value());
		auto all = p.parse(in.data(), in.size());
		const string all_raw = tree_text<Tt>(
			all.found ? all.get_bintree() : nullptr);
		const string all_shaped = tree_text<Tt>(all.found
			? all.get_shaped_bintree() : nullptr);
		REQUIRE(repo.set("regular-end-filter", option_value(true))
			.has_value());
		REQUIRE(repo.set("regular-longest-end", option_value(false))
			.has_value());
		auto every = p.parse(in.data(), in.size());
		const string every_raw = tree_text<Tt>(every.found
			? every.get_bintree() : nullptr);
		const string every_shaped = tree_text<Tt>(every.found
			? every.get_shaped_bintree() : nullptr);
		REQUIRE(repo.set("regular-longest-end", option_value(true))
			.has_value());
		t.span_parses += counter(on.report(), "regular span parses");
		t.end_drops += counter(on.report(),
			"regular end filter dropped advances");
		t.found += off.found;
		if ((off.found != on.found || off_raw != on_raw
			|| internal_error(on.report()) || internal_error(all.report())
			|| off_shaped != on_shaped || all.found != on.found
			|| all_raw != on_raw || all_shaped != on_shaped
			|| every.found != on.found || every_raw != on_raw
			|| every_shaped != on_shaped || internal_error(every.report()))
			&& !t.bad++)
		{
			ostringstream detail;
			detail << '"' << in << "\" in " << src.substr(0, 80)
				<< "\noff found " << off.found << ", on found " << on.found
				<< ", on without the end filter found " << all.found
				<< ", on with all ends found " << every.found
				<< "\noff tree:\n" << off_raw << "\non tree:\n" << on_raw
				<< "\non tree without the end filter:\n" << all_raw
				<< "\non tree with all ends:\n" << every_raw;
			on.report().print(detail);
			t.first = detail.str();
		}
	}
	p.unbind_options();
	g.unbind_options();
}

void check(const tally& t, bool spans = true) {
	ostringstream os;
	os << "inputs " << t.inputs << ", parsed " << t.found
		<< ", span parses " << t.span_parses
		<< ", dropped advances " << t.end_drops
		<< ", first difference " << t.first;
	MESSAGE(os.str());
	CHECK(t.bad == 0);
	if (spans) CHECK(t.span_parses > 0);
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

#ifdef PROJECT_SOURCE_DIR
string read_file(const string& rel) {
	ifstream f(string(PROJECT_SOURCE_DIR) + "/" + rel);
	stringstream ss;
	ss << f.rdbuf();
	return ss.str();
}

// The inputs of each row of a .tgf.test file: each text in quotes after
// the colon.
vector<string> test_inputs(const string& rel) {
	vector<string> out;
	istringstream lines(read_file(rel));
	const regex quoted(R"re("((?:[^"\\]|\\.)*)")re");
	for (string line; getline(lines, line); ) {
		const size_t colon = line.find(": \"");
		if (line.starts_with("#") || colon == string::npos) continue;
		const string rest = line.substr(colon);
		for (sregex_iterator it(rest.begin(), rest.end(), quoted), end;
			it != end; ++it)
		{
			string s;
			const string q = (*it)[1];
			for (size_t i = 0; i < q.size(); ++i) {
				if (q[i] != '\\' || i + 1 == q.size()) {
					s += q[i];
					continue;
				}
				const char c = q[++i];
				s += c == 'n' ? '\n' : c == 't' ? '\t'
					: c == 'r' ? '\r' : c;
			}
			out.push_back(s);
		}
	}
	return out;
}
#endif // PROJECT_SOURCE_DIR

} // namespace

#ifdef PROJECT_SOURCE_DIR
TEST_SUITE("regular scan: the grammar test files") {

	TEST_CASE("the scan accepts the same inputs and gives the same tree") {
		const pair<string, string> files[] = {
			{ "tests/fixtures/conj.tgf", "tests/conj.tgf.test" },
			{ "tests/fixtures/lookahead.tgf", "tests/lookahead.tgf.test" },
			{ "tests/fixtures/ambig_bc.tgf", "tests/ambig_bc.tgf.test" },
			{ "src/format/tgf.test/tgf.test.tgf",
				"tests/tgf.test.tgf.test" },
			{ "src/format/treemr/treemr.tgf",
				"src/format/treemr/treemr.tgf.test" },
			{ "src/format/json/json.tgf",
				"tests/format/json/json.tgf.test" },
		};
		tally t, ts;
		for (const auto& [grammar_file, test_file] : files) {
			const auto inputs = test_inputs(test_file);
			const string src = read_file(grammar_file);
			CAPTURE(test_file);
			CHECK(!inputs.empty());
			if (grammar_file == string("tests/fixtures/lookahead.tgf")) {
				compare<char32_t>(src, inputs, t);
				compare<char32_t>(src, inputs, ts, true);
			} else {
				compare<char>(src, inputs, t);
				compare<char>(src, inputs, ts, true);
			}
		}
		check(t);
		check(ts, false);
	}

	TEST_CASE("the end filter keeps the tree of each other grammar test file") {
		struct suite { string grammar, tests, variant; };
		const suite files[] = {
			{ "src/format/csv/csv.tgf", "tests/format/csv/csv.tgf.test", "" },
			{ "src/format/csv/csv.tgf", "tests/format/csv/csv-tab.tgf.test",
				"tab" },
			{ "src/format/csv/csv.tgf", "tests/format/csv/csv-lf.tgf.test",
				"lf" },
			{ "src/format/csv/csv.tgf",
				"tests/format/csv/csv-tab-lf.tgf.test", "tab_lf" },
			{ "src/format/csv/csv.tgf",
				"tests/format/csv/csv-header.tgf.test", "header" },
			{ "src/format/json/json.tgf",
				"tests/format/json/json-nonfinite.tgf.test", "nonfinite" },
		};
		tally t, ts;
		for (const auto& f : files) {
			const auto inputs = test_inputs(f.tests);
			CAPTURE(f.tests);
			CHECK(!inputs.empty());
			compare(read_file(f.grammar), inputs, t, false, f.variant);
			compare(read_file(f.grammar), inputs, ts, true, f.variant);
		}
		// A range above a byte needs code point terminals.
		const auto ranges = test_inputs("tests/range.tgf.test");
		CHECK(!ranges.empty());
		compare<char32_t>(read_file("tests/fixtures/range.tgf"), ranges, t);
		compare<char32_t>(read_file("tests/fixtures/range.tgf"), ranges, ts,
			true);
		check(t, false);
		check(ts, false);
		// the end filter is a step of the item engine
		if (!parse_defaults().lr0_states) CHECK(t.end_drops > 0);
	}
}
#endif // PROJECT_SOURCE_DIR

TEST_SUITE("regular scan: the cases") {

	TEST_CASE("an empty match") {
		tally t, ts;
		const string g = "@trim children e.\n"
			"start => 'a' e 'b'.\n"
			"e => 'x'*.\n";
		compare<char>(g, words("abx", 4), t);
		compare<char>(g, words("abx", 4), ts, true);
		check(t);
		check(ts, false);
	}

	TEST_CASE("a lookahead at the end of the scan") {
		tally t, ts;
		const string g = "@trim children w.\n"
			"start => w ('b' | 'c')?.\n"
			"w => 'a'+ !>'b'.\n";
		compare<char>(g, words("abc", 4), t);
		compare<char>(g, words("abc", 4), ts, true);
		check(t);
		check(ts, false);
	}

	TEST_CASE("a lookbehind at the start of the scan") {
		tally t, ts;
		const string g = "@trim children w.\n"
			"start => 'b'? w.\n"
			"w => <!'b' 'a'+.\n";
		compare<char>(g, words("ab", 4), t);
		compare<char>(g, words("ab", 4), ts, true);
		check(t);
		check(ts, false);
	}

	TEST_CASE("the end of the input") {
		tally t, ts;
		const string g = "@use char classes eof.\n"
			"@trim children w.\n"
			"start => w 'b'?.\n"
			"w => 'a'+ eof | 'a'.\n";
		compare<char>(g, words("ab", 4), t);
		compare<char>(g, words("ab", 4), ts, true);
		check(t);
		check(ts, false);
	}

	TEST_CASE("a scanned nonterminal inside a conjunction") {
		tally t, ts;
		const string g = "@trim children w, kw.\n"
			"start => w & ~kw.\n"
			"w => 'a'+ 'b'*.\n"
			"kw => \"ab\".\n";
		compare<char>(g, words("ab", 4), t);
		compare<char>(g, words("ab", 4), ts, true);
		check(t);
		check(ts, false);
	}

	TEST_CASE("a scanned nonterminal under a negation") {
		tally t, ts;
		const string g = "@trim children x, w.\n"
			"start => x & ~w.\n"
			"x => ('a' | 'b')+.\n"
			"w => 'a'+.\n";
		compare<char>(g, words("ab", 4), t);
		compare<char>(g, words("ab", 4), ts, true);
		check(t);
		check(ts, false);
	}

	TEST_CASE("a nonterminal that accepts every continuation") {
		tally t, ts;
		const string g = "@use char class any.\n"
			"@trim children w, x.\n"
			"start => x ' ' w | x.\n"
			"x => 'a'+.\n"
			"w => any* & ~'b'.\n";
		compare<char>(g, words("ab ", 4), t);
		compare<char>(g, words("ab ", 4), ts, true);
		check(t);
		check(ts, false);
	}

	TEST_CASE("unbounded complements keep the Earley span context") {
		tally t, ts;
		const string g = "@use char class any.\n"
			"start => x '|' w.\n"
			"x => 'a'+.\n"
			"w => 'a' | 'b' nc.\n"
			"nc => any* & ~'c'.\n";
		auto inputs = words("abc|", 4);
		inputs.push_back("a|bxx");
		inputs.push_back("a|bc");
		compare<char>(g, inputs, t);
		compare<char>(g, inputs, ts, true);
		check(t);
		check(ts);
	}

	TEST_CASE("@inline and the helpers of groups, options and repetitions") {
		tally t, ts;
		const string g = "@inline w.\n"
			"start => w (' ' w)* ('-' | '+')? x.\n"
			"w => ('a' | 'b')+ 'c'?.\n"
			"x => ('a' 'b')* 'c'.\n";
		compare<char>(g, words("ab -c", 4), t);
		compare<char>(g, words("ab -c", 4), ts, true);
		check(t);
		check(ts, false);
	}

	TEST_CASE("@trim, trim children and trim children terminals") {
		tally t, ts;
		const string g = "@trim tr.\n"
			"@trim children c.\n"
			"@trim children terminals ct.\n"
			"start => tr c ct.\n"
			"tr => 'a'+.\n"
			"c => 'b' 'b'?.\n"
			"ct => 'c'+.\n";
		compare<char>(g, words("abc", 5), t);
		compare<char>(g, words("abc", 5), ts, true);
		check(t);
		check(ts, false);
	}

	TEST_CASE("cached alpha matches do not restrict later conjunctions") {
		tally t, ts;
		const string g = "@use char classes alpha, any.\n"
			"start => (id & ew) \"+\".\n"
			"id => alpha+.\n"
			"ew => any* alpha.\n";
		compare<char>(g, { "ab+", "if+" }, t);
		compare<char>(g, { "ab+", "if+" }, ts, true);
		check(t);
		check(ts);
	}

	TEST_CASE("cached digit matches do not restrict later nested lists") {
		tally t, ts;
		const string g = "@use char class digit, space.\n"
			"start => list.\n"
			"list => item (_ ',' _ item)*.\n"
			"item => digit+ | '(' _ list _ ')'.\n"
			"_ => space*.\n";
		const vector<string> inputs{ "1", "1,2", "12 , (3, 4), 5", "((1))" };
		compare<char>(g, inputs, t);
		compare<char>(g, inputs, ts, true);
		check(t);
		check(ts);
	}

	TEST_CASE("a scanned nonterminal inside another") {
		tally t, ts;
		const string g = "start => x (' ' x)*.\n"
			"x => w ('-' w)?.\n"
			"w => 'a'+ !>'b' | 'b'.\n";
		compare<char>(g, words("ab -", 4), t);
		compare<char>(g, words("ab -", 4), ts, true);
		check(t);
		check(ts, false);
	}
}

// True when a parse with the scan on gives w a DFA scan.
static bool scans_w(const string& src) {
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	auto gr = tgf<char>::from_string(nts, src);
	REQUIRE(gr.has_value());
	grammar<char> g(std::move(gr).value());
	REQUIRE(g.bind_options().has_value());
	REQUIRE(repo.set("regular-scan", option_value(true)).has_value());
	parser<char> p(g);
	// the error replay of a failed parse turns the scan off
	REQUIRE(p.parse(";", 1).found);
	const bool scans = p.regular_scans(g.nt("w").n());
	g.unbind_options();
	return scans;
}

TEST_SUITE("regular scan: the complement guard") {

	static string guard_grammar(const string& w) {
		return "@use char class alpha.\n"
			"@regular except kw.\n"
			"start => w ';' | ';'.\n"
			"w => " + w + ".\n"
			"kw => \"if\" | \"do\".\n";
	}

	static void guard_case(const string& w, bool scanned) {
		const string g = guard_grammar(w);
		CAPTURE(w);
		CHECK(scans_w(g) == scanned);
		tally t, ts;
		compare(g, words("ifdab;", 3), t);
		compare(g, words("ifdab;", 3), ts, true);
		check(t, false);
		check(ts, false);
	}

	TEST_CASE("a complement with a positive operand uses its DFA") {
		guard_case("alpha+ & ~kw", true);
	}

	TEST_CASE("a conjunction under a star uses its DFA") {
		guard_case("(alpha & ~'d')+", true);
	}

	TEST_CASE("a nested conjunction with a positive operand uses its DFA") {
		guard_case("(alpha+ & ~kw) & ~\"ab\"", true);
	}

	TEST_CASE("a rule or a group of complements only does not load") {
		for (const string w : { "~'b'", "~kw & ~'a'", "'a' (~'b')",
			"(~'b')+", "alpha+ & (~kw & ~\"ab\")",
			"(~kw & ~\"ab\") & ~'i'", "alpha+ & ~('a' (~'b'))" })
		{
			CAPTURE(w);
			nonterminals<char> nts;
			auto gr = tgf<char>::from_string(nts, guard_grammar(w));
			CHECK_FALSE(gr.has_value());
			ostringstream printed;
			gr.report().print(printed);
			CHECK(printed.str().find(parser_strings::messages
				::negation_only_below_start) != string::npos);
		}
	}
}

// The proof of the longest end of each regular nonterminal, by name.
struct longest_proof {
	set<string> proven;
	map<string, string> reasons;
	// empty for a proven nonterminal, so a check of it does not stop the test
	string reason(const string& n) const {
		auto it = reasons.find(n);
		return it == reasons.end() ? string() : it->second;
	}
};
static longest_proof prove(const string& src, const string& from = "") {
	nonterminals<char> nts;
	auto gr = tgf<char>::from_string(nts, src);
	REQUIRE(gr.has_value());
	grammar<char> g(std::move(gr).value());
	longest_proof r;
	const auto& ri = from.empty() ? g.regular() : g.regular(g.nt(from));
	for (const auto& [n, e] : ri.exprs)
		if (from.empty()) g.regular_longest(n);
		else g.regular_longest(g.nt(from), n);
	for (size_t n : ri.longest) r.proven.insert(nts.get(n));
	for (const auto& [n, why] : ri.all_ends) r.reasons[nts.get(n)] = why;
	return r;
}

// The ends that one parse with the scan on does not give.
static size_t dropped_ends(const string& src, const string& in, bool on) {
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	auto gr = tgf<char>::from_string(nts, src);
	REQUIRE(gr.has_value());
	grammar<char> g(std::move(gr).value());
	REQUIRE(g.bind_options().has_value());
	REQUIRE(repo.set("regular-scan", option_value(true)).has_value());
	parser<char> p(g);
	REQUIRE(p.bind_options().has_value());
	REQUIRE(repo.set("regular-longest-end", option_value(on)).has_value());
	REQUIRE(repo.set("measure-counters", option_value(true)).has_value());
	auto r = p.parse(in.data(), in.size());
	CHECK(r.found);
	p.unbind_options();
	g.unbind_options();
	return counter(r.report(), "regular longest end dropped ends");
}

TEST_SUITE("regular scan: the longest end") {

	// the count of inputs that the parse with the scan off finds
	static size_t same_trees(const string& g, const vector<string>& inputs,
		const string& start = "", const option_list& except = {})
	{
		INFO("regular-except has ", except.size(), " names");
		tally t, ts;
		compare(g, inputs, t, false, "", start, except);
		compare(g, inputs, ts, true, "", start, except);
		check(t, false);
		check(ts, false);
		return t.found;
	}

	TEST_CASE("a word before a separator gives its longest end only") {
		const string g = "@use char class alpha.\n"
			"start => id (' ' id)* ';'.\n"
			"id => alpha+.\n";
		CHECK(prove(g).proven.contains("id"));
		// the scan of the first id drops the ends after a and ab
		CHECK(dropped_ends(g, "abc de;", true) >= 2);
		CHECK(dropped_ends(g, "abc de;", false) == 0);
		same_trees(g, words("ab ;", 5));
	}

	TEST_CASE("a nullable rest takes the characters of the rule above") {
		const string g = "@use char class alpha.\n"
			"start => a ';' | a ',' a ';'.\n"
			"a => id [' '].\n"
			"id => alpha+.\n";
		CHECK(prove(g).proven.contains("id"));
		same_trees(g, words("ab ;,", 4));
	}

	TEST_CASE("a lookahead after the rule takes part in the proof") {
		const string g = "@use char class alpha.\n"
			"start => toks.\n"
			"toks => id | id ' ' toks | (id & ~kw) >punct toks"
				" | punct toks | punct.\n"
			"id => alpha+.\n"
			"punct => ';' | ','.\n"
			"kw => \"if\".\n";
		const auto r = prove(g);
		CHECK(r.proven.contains("id"));
		CHECK(r.reasons.contains("kw"));
		same_trees(g, words("if ;", 4));
	}

	TEST_CASE("a next rule that starts with the same letters keeps all ends") {
		const string g = "start => w x.\n"
			"w => 'a'+.\n"
			"x => 'a' 'b'.\n";
		const auto r = prove(g);
		CHECK_FALSE(r.proven.contains("w"));
		REQUIRE(r.reasons.contains("w"));
		CHECK(r.reasons.at("w").find("continues") != string::npos);
		same_trees(g, words("ab", 5));
	}

	TEST_CASE("a slash before a line comment gives its longest end") {
		// only '=' continues a '/', and no rule starts with '='
		const string g = "@use char class any.\n"
			"start => (tok | comment | ' ')*.\n"
			"tok => '/' | \"/=\".\n"
			"comment => \"//\" (any & ~'\\n')* '\\n'.\n";
		CHECK(prove(g).proven.contains("tok"));
		same_trees(g, { "/", "/=", "/ //x\n", "///x\n", "/=//\n", "//\n/" });
	}

	TEST_CASE("a slash that the next slash can continue keeps all ends") {
		const string g = "start => (op | ' ')*.\n"
			"op => '/' | \"//\" | '='.\n";
		const auto r = prove(g);
		CHECK_FALSE(r.proven.contains("op"));
		REQUIRE(r.reasons.contains("op"));
		CHECK(r.reasons.at("op").find("continues") != string::npos);
		CHECK(r.reason("op")
			== "a character that continues it can follow it: U+2F");
		same_trees(g, words("/= ", 4));
	}

	TEST_CASE("a rule that can end a complement keeps all ends") {
		const string g = "start => x & ~w.\n"
			"x => 'a'+.\n"
			"w => 'a'+.\n";
		const auto r = prove(g);
		CHECK_FALSE(r.proven.contains("w"));
		REQUIRE(r.reasons.contains("w"));
		CHECK(r.reasons.at("w").find("complement") != string::npos);
		same_trees(g, words("a", 4));
	}

	// start, the negation __N_0 and its prefix test __P_0 are out of the
	// scan, so a regular rule above r does not hide the ends of r
	static const option_list out_of_scan{ "start", "__N_0", "__P_0" };

	// The free tail of a prefix test puts the character after its end
	// inside the span, so a lookahead there does not limit the follow.
	TEST_CASE("a lookahead at the end of a prefix test keeps all ends") {
		const string g = "@use char class any.\n"
			"start => any_run & ~(r >x any_run).\n"
			"any_run => any_run any | null.\n"
			"r => 'a' | 'a' 'b'.\n"
			"x => 'b'.\n";
		const auto r = prove(g);
		CHECK_FALSE(r.proven.contains("r"));
		CHECK(r.reason("r") == "a complement can end after it in start");
		// r ends before b, so the prefix test holds
		CHECK(same_trees(g, { "ab" }) == 0);
		CHECK(same_trees(g, { "ab" }, "", out_of_scan) == 0);
		same_trees(g, words("ab", 4));
		same_trees(g, words("ab", 4), "", out_of_scan);
	}

	TEST_CASE("a long lookahead at the end of a prefix test keeps all ends") {
		const string g = "@use char class any.\n"
			"start => any_run & ~(r >x any_run).\n"
			"any_run => any_run any | null.\n"
			"r => 'a' 'b' | 'a' 'b' 'a' 'b'.\n"
			"x => 'a' 'b'.\n";
		const auto r = prove(g);
		CHECK_FALSE(r.proven.contains("r"));
		CHECK(r.reason("r") == "a complement can end after it in start");
		CHECK(same_trees(g, { "abab" }) == 0);
		CHECK(same_trees(g, { "abab" }, "", out_of_scan) == 0);
		same_trees(g, words("ab", 5));
		same_trees(g, words("ab", 5), "", out_of_scan);
	}

	TEST_CASE("a lookahead below a rule of a prefix test keeps all ends") {
		// the brackets make h recursive, so h is not a regular rule
		const string g = "@use char class any.\n"
			"start => any_run & ~(h any_run).\n"
			"any_run => any_run any | null.\n"
			"h => r >x | '(' h ')'.\n"
			"r => 'a' | 'a' 'b'.\n"
			"x => 'b'.\n";
		const auto r = prove(g);
		CHECK_FALSE(r.proven.contains("r"));
		CHECK(r.reason("r") == "a complement can end after it in start");
		CHECK(same_trees(g, { "ab" }) == 0);
		CHECK(same_trees(g, { "ab" }, "", out_of_scan) == 0);
		same_trees(g, words("ab(", 4));
		same_trees(g, words("ab(", 4), "", out_of_scan);
	}

	TEST_CASE("a lookbehind in a prefix test keeps the follow of the rest") {
		const string g = "@use char class any.\n"
			"start => any_run & ~(r <y z q any_run).\n"
			"any_run => any_run any | null.\n"
			"q => '(' q ')' | null.\n"
			"r => 'a' | 'a' 'b'.\n"
			"y => 'a'.\n"
			"z => 'b'.\n";
		const auto r = prove(g);
		CHECK_FALSE(r.proven.contains("r"));
		// z puts b after r, and the lookbehind does not limit it
		CHECK(r.reason("r")
			== "a character that continues it can follow it: U+62");
		CHECK(same_trees(g, { "ab" }) == 0);
		same_trees(g, words("ab(", 4));
	}

	// r ends before b in ab, so no input that starts with ab is in start
	TEST_CASE("a prefix test with a lookahead below a rule rejects ab") {
		const string g = "@use char classes any.\n"
			"@start start.\n"
			"any_run => any_run any | null.\n"
			"start => any_run & ~(h any_run).\n"
			"h => r >x | '(' h ')'.\n"
			"r => 'a' | 'a' 'b'.\n"
			"x => 'b'.\n";
		CHECK(same_trees(g, { "ab" }) == 0);
		CHECK(same_trees(g, { "ab" }, "", out_of_scan) == 0);
	}

	TEST_CASE("a use after another parse start keeps all ends") {
		const string g = "start => r.\n"
			"s2 => r 'b'.\n"
			"r => 'a' | 'a' 'b'.\n";
		// each parse start has its own proof
		CHECK(prove(g).proven.contains("r"));
		CHECK_FALSE(prove(g, "s2").proven.contains("r"));
		CHECK(same_trees(g, { "ab" }, "s2") == 1);
		same_trees(g, words("ab", 3), "s2");
	}

	TEST_CASE("a use below a parse start that the start does not reach") {
		// only val, under pair, puts a letter after id
		const string g = "@use char class alpha.\n"
			"start => id ';'.\n"
			"pair => id '=' val.\n"
			"val => id 'x' | id.\n"
			"id => alpha+.\n";
		CHECK(prove(g).proven.contains("id"));
		CHECK_FALSE(prove(g, "pair").proven.contains("id"));
		CHECK(same_trees(g, { "a=bx", "ab=cdx" }, "pair") == 2);
		same_trees(g, words("ax=", 4), "pair");
	}

	TEST_CASE("a rule that the start does not reach does not stop the proof") {
		const string g = "@use char class alpha.\n"
			"start => id ';'.\n"
			"dead => id 'x'.\n"
			"id => alpha+.\n";
		CHECK(prove(g).proven.contains("id"));
		CHECK_FALSE(prove(g, "dead").proven.contains("id"));
		CHECK(dropped_ends(g, "abc;", true) > 0);
		same_trees(g, words("ax;", 4));
	}

	TEST_CASE("a grammar with no regular rule") {
		const string g = "start => '(' start ')' | 'a'.\n";
		CHECK(prove(g).proven.empty());
		same_trees(g, words("()a", 5));
	}
}

TEST_SUITE("regular scan: the end filter") {

	TEST_CASE("a prefix end that the next character cannot follow is dropped") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, "@use char class alpha.\n"
			"start => id ';' | id '.' id.\n"
			"id => alpha+.\n");
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		REQUIRE(g.bind_options().has_value());
		REQUIRE(repo.set("regular-scan", option_value(true)).has_value());
		parser<char> p(g);
		REQUIRE(p.bind_options().has_value());
		REQUIRE(repo.set("measure-counters", option_value(true)).has_value());
		// a proven id gives no shorter end to filter
		REQUIRE(repo.set("regular-longest-end", option_value(false))
			.has_value());
		// the counters belong to the end filter of the item engine
		REQUIRE(repo.set("lr0-states", option_value(false)).has_value());
		string expected;
		for (bool filter : { false, true }) {
			REQUIRE(repo.set("regular-end-filter", option_value(filter))
				.has_value());
			auto r = p.parse("abc;", 4);
			REQUIRE(r.found);
			const string tree = text(r.get_bintree());
			if (expected.empty()) expected = tree;
			CHECK(tree == expected);
			// Two waiters see the ends after a, ab and abc. Only the
			// ';' rule goes on after abc.
			CHECK(counter(r.report(), "regular end filter dropped ends")
				== (filter ? 2u : 0u));
			CHECK(counter(r.report(), "regular end filter dropped advances")
				== (filter ? 5u : 0u));
			CHECK(counter(r.report(), "regular end filter kept advances")
				== (filter ? 1u : 0u));
		}
		p.unbind_options();
		g.unbind_options();
	}
}

TEST_SUITE("regular scan: streams") {

	TEST_CASE("scan lookahead stops at the input limit") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"@use char class eof. start => w. w => 'a'+ eof.");
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		parser<char> p(g);
		for (bool scan : { false, true }) {
			parser<char>::parse_options po{ .max_length = 2 };
			po.regular_scan = scan;
			CHECK(p.parse("aax", 3, po).found);
			istringstream input("aax");
			CHECK(p.parse(input, po).found);
			po.max_length = 0;
			po.eof = '#';
			CHECK(p.parse("aa#x", 4, po).found);
			istringstream stopped("aa#x");
			CHECK(p.parse(stopped, po).found);
		}
	}

	TEST_CASE("scan lookahead keeps the stream position") {
		struct stream_buffer : stringbuf {
			bool seekable;
			stream_buffer(const string& input, bool seekable)
				: stringbuf(input), seekable(seekable) {}
			pos_type seekoff(off_type off, ios_base::seekdir dir,
				ios_base::openmode mode) override {
				return seekable ? stringbuf::seekoff(off, dir, mode)
					: pos_type(-1);
			}
			pos_type seekpos(pos_type pos, ios_base::openmode mode) override {
				return seekable ? stringbuf::seekpos(pos, mode) : pos_type(-1);
			}
		};
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"start => w 'd'. w => 'a' 'b' 'c'.");
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		parser<char> p(g);
		auto baseline = p.parse("abcd", 4, { .regular_scan = false });
		REQUIRE(baseline.found);
		const string expected = text(baseline.get_bintree());
		for (bool seekable : { false, true })
		for (bool scan : { false, true }) {
			stream_buffer buffer("abcd", seekable);
			istream input(&buffer);
			auto r = p.parse(input, { .regular_scan = scan });
			CHECK(r.found);
			CHECK(text(r.get_bintree()) == expected);
		}
	}
}

TEST_SUITE("regular scan: grammar views") {

	TEST_CASE("DFA leaf rules are not unreachable rules") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, "@use char class digit.\n"
			"start => num '+' num.\n"
			"num => digit+.\n");
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		REQUIRE(g.bind_options().has_value());
		REQUIRE(repo.set("regular-scan", option_value(true)).has_value());
		REQUIRE(g.unreachable_productions(g.nt("start")).empty());
		parser<char> p(g);
		REQUIRE(p.parse("1+2", 3).found);
		REQUIRE_FALSE(grammar_inspector<char, char>(g)
			.regular_leaf_prod_ids().empty());
		CHECK(g.unreachable_productions(g.nt("start")).empty());
		g.unbind_options();
	}
}

TEST_SUITE("regular scan: dynamic rules") {

	TEST_CASE("a new dynamic head invalidates the cached DFA") {
		nonterminals<char> nts;
		auto start = nts("start"), group = nts("group"), word = nts("word");
		prods<char> ps;
		ps(start, group);
		ps(group, word);
		ps(word, prods<char>(string("bb")));
		grammar<char> g(nts, ps, start, {});
		parser<char> p(g);
		REQUIRE(p.parse("bb", 2).found);
		REQUIRE(g.regular().is_regular(word.n()));
		REQUIRE(g.add_dynamic_production_from(word, "aa").has_value());
		CHECK_FALSE(g.regular().is_regular(word.n()));
		for (const string input : { "aa", "bb" }) {
			INFO(input);
			auto r = p.parse(input.data(), input.size());
			ostringstream report;
			r.report().print(report);
			INFO(report.str());
			CHECK(r.found);
			CHECK_FALSE(r.has_error());
		}
		// no parse confirmed the value, so the word has its one rule again
		CHECK(g.regular().is_regular(word.n()));
	}

	TEST_CASE("a host value after a scan keeps the leaf rule of the scan") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"start => w k. w => 'a' 'b'. k => 'k'.");
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		parser<char> p(g);
		REQUIRE(p.parse("abk", 3).found);
		REQUIRE_FALSE(grammar_inspector<char, char>(g)
			.regular_leaf_prod_ids().empty());
		REQUIRE(g.add_dynamic("k", { "z" }).has_value());
		auto baseline = p.parse("abz", 3, { .regular_scan = false });
		REQUIRE(baseline.found);
		auto r = p.parse("abz", 3);
		CHECK(r.found);
		CHECK_FALSE(r.has_error());
		CHECK(text(r.get_bintree()) == text(baseline.get_bintree()));
		for (size_t id : grammar_inspector<char, char>(g)
			.regular_leaf_prod_ids())
		{
			REQUIRE(id < g.size());
			CHECK(g(id) == g.nt("w"));
		}
	}
}

TEST_SUITE("regular scan: errors") {

	TEST_CASE("a rejected scan reports the original partial prefix") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"start => w 'z'. w => 'a' 'b'.");
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		parser<char> p(g);
		for (const string in : { "aq", "abq", "" })
		for (bool first : { false, true }) {
			auto off = p.parse(in.data(), in.size(),
				{ .first_sets = first, .regular_scan = false });
			REQUIRE_FALSE(off.found);
			const string expected = off.parse_error.to_str(
				parser<char>::error::INFO_ROOT_CAUSE);
			auto on = p.parse(in.data(), in.size(),
				{ .first_sets = first });
			CHECK_FALSE(on.found);
			CHECK(on.parse_error.loc == off.parse_error.loc);
			CHECK(on.parse_error.to_str(parser<char>::error::INFO_ROOT_CAUSE)
				== expected);
		}
	}
}

TEST_SUITE("regular scan: garbage collection") {

	TEST_CASE("future scan ends keep their waiting rules alive") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts,
			"@use char class alpha.\n"
			"start => _ words _.\n"
			"words => word (__ word)*.\n"
			"word => alpha+ | '(' _ words _ ')'.\n"
			"__ => ' '+.\n"
			"_ => ' '*.\n");
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		REQUIRE(g.bind_options().has_value());
		parser<char> p(g);
		const string input = " ab  ( cd ) ";
		string expected;
		for (bool scan : { false, true }) {
			REQUIRE(repo.set("regular-scan", option_value(scan)).has_value());
			for (bool gc : { false, true })
			for (size_t lag : { 0u, 1u })
			for (bool first : { false, true }) {
				INFO("scan " << scan << ", gc " << gc << ", lag "
					<< lag << ", first sets " << first);
				auto r = p.parse(input.data(), input.size(),
					{ .enable_gc = gc, .gc_lag = lag,
					  .first_sets = first });
				REQUIRE(r.found);
				const string raw = text(r.get_bintree());
				if (expected.empty()) expected = raw;
				CHECK(raw == expected);
			}
		}
		g.unbind_options();
	}
}

TEST_SUITE("regular scan: the span parse") {

	TEST_CASE("a failed span build returns an error without a leaf") {
		nonterminals<char> nts;
		auto start = nts("start"), word = nts("word"), letter = nts("letter");
		prods<char> ps;
		ps(start, word);
		ps(word, prods<char>(letter) + prods<char>(letter));
		bool accepts = true;
		char_class_fns<char> cc;
		cc(letter.n(), [&accepts](char ch) { return accepts && ch == 'a'; });
		grammar<char>::options go;
		go.regular_scan = true;
		go.derive_char_classes = false;
		grammar<char> g(nts, ps, start, cc, go);
		parser<char> p(g);
		parser<char>::parse_options po;
		// A changed predicate makes the saved DFA disagree with the span parse.
		po.on_recognition_end = [&accepts](const parser<char>&) {
			accepts = false;
		};
		auto bad = p.parse("aa", 2, po);
		CHECK_FALSE(bad.found);
		CHECK(bad.has_error());
		CHECK(bad.get_bintree() == nullptr);
		bool internal = false;
		for (const auto& node : bad.report().nodes())
			internal |= node.tag == diagnostics::code::internal_error;
		CHECK(internal);
		accepts = true;
		auto good = p.parse("aa", 2);
		CHECK(good.found);
		CHECK_FALSE(good.has_error());
	}

	TEST_CASE("a span parse sees the terminals around the span") {
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, "start => w v.\n"
			"w => 'a'+ !>'b'.\n"
			"v => <!'x' 'a'.\n");
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		parser<char> p(g);
		const size_t w = *nts.find("w"), v = *nts.find("v");
		const parser<char>::parse_options po{};
		CHECK(p.parse_span({ 'a', 'a' }, w, {}, {}, po).found);
		CHECK(p.parse_span({ 'a', 'a' }, w, {}, 'c', po).found);
		CHECK(!p.parse_span({ 'a', 'a' }, w, {}, 'b', po).found);
		CHECK(p.parse_span({ 'a' }, v, 'y', {}, po).found);
		CHECK(!p.parse_span({ 'a' }, v, 'x', {}, po).found);
		auto r = p.parse_span({ 'a', 'a' }, w, 'z', 'c', po);
		REQUIRE(r.found);
		const auto& root = parser<char>::tree::get(r.get_bintree());
		CHECK(root.value.first.n() == w);
		CHECK(root.value.second[0] == 0);
		CHECK(root.value.second[1] == 2);
		// start is not regular, so the build parses the span of w, which
		// needs the 'b' after it
		nonterminals<char> build_nts;
		auto build_gr = tgf<char>::from_string(build_nts,
			"start => w 'b' | '(' start ')'.\nw => 'a'+ >'b'.\n");
		REQUIRE(build_gr.has_value());
		grammar<char> build_g(std::move(build_gr).value());
		parser<char> build_p(build_g);
		auto built = build_p.parse("(aab)", 5, { .measure_counters = true });
		REQUIRE(built.found);
		const string tree = text(built.get_bintree());
		CHECK_FALSE(internal_error(built.report()));
		CHECK(counter(built.report(), "regular span parses") == 1);
		auto off = build_p.parse("(aab)", 5, { .regular_scan = false });
		REQUIRE(off.found);
		CHECK(tree == text(off.get_bintree()));
	}

	TEST_CASE("a nested scan of a span parse reads the terminal after it") {
		// x ends at the end of the span of s, so its lookahead reads the 'b'
		// after that span
		const vector<string> grammars{
			"@trim children x.\nstart => s 'b'.\ns => 'q' x.\n"
				"x => 'a'+ >'b'.\n",
			"@trim children x.\nstart => s 'b'.\ns => 'q' x | 'q' y.\n"
				"x => 'a'+ !>'b'.\ny => 'a'+.\n" };
		const vector<string> inputs{ "qaab", "qab", "qaaab", "qa", "qaa" };
		for (const auto& src : grammars) {
			tally t;
			compare<char>(src, inputs, t, true);
			check(t);
		}
	}

	TEST_CASE("equal spans at two positions and a span at position 0") {
		// start is not regular, so each x is a span parse
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => w ('-' w)?.\n"
			"w => 'a'+ !>'b' | 'b'.\n";
		tally t, ts;
		const vector<string> inputs{ "aa aa aa aa", "aa-a aa-a aa-a aa",
			"(aa aa aa)", "b aa aa b", "aa", "a-b b a-b b" };
		compare<char>(src, inputs, t);
		compare<char>(src, inputs, ts, true);
		check(t);
		check(ts, false);
		// x at 6 has the terminals around x at 3, so it takes its tree
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		parser<char> p(g);
		parser<char>::parse_options po{};
		po.measure_counters = true;
		const string in = "aa aa aa aa";
		auto r = p.parse(in.data(), in.size(), po);
		REQUIRE(r.found);
		CHECK(counter(r.report(), "regular span parses") == 3);
		// each aa reads the same, so only the starts show a wrong offset
		vector<size_t> starts;
		parser<char>::tree::get(r.get_bintree()).find_top([&](tref n) {
			const auto& v = parser<char>::tree::get(n).value;
			if (v.first.nt() && v.first.n() == g.nt("w").n()) {
				CHECK(v.second[1] - v.second[0] == 2);
				CHECK(in.substr(v.second[0], 2) == "aa");
				starts.push_back(v.second[0]);
			}
			return false;
		});
		sort(starts.begin(), starts.end());
		CHECK(starts == vector<size_t>{ 0, 3, 6, 9 });
	}
}

namespace {

struct direct_tally {
	size_t inputs = 0, found = 0, bad = 0, direct = 0, fallbacks = 0,
		amb = 0, emitted = 0;
	string first;
};

// Parses each input with the direct build of the spans off, on, and on with
// the check, and compares the raw and the shaped trees.
template<typename Tt = char>
void direct_compare(const string& src, const vector<string>& inputs,
	direct_tally& t, bool build_shaping = false,
	bool auto_disambiguate = true, const string& variant = "")
{
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char, Tt> nts;
	auto gr = tgf<char, Tt>::from_string(nts, src);
	ostringstream rep;
	gr.report().print(rep);
	INFO(rep.str());
	REQUIRE(gr.has_value());
	grammar<char, Tt> g(std::move(gr).value());
	if (!variant.empty()) REQUIRE_FALSE(g.set_variant(variant).has_error());
	REQUIRE(g.bind_options().has_value());
	typename parser<char, Tt>::options popt{};
	if constexpr (std::is_same_v<Tt, char32_t>)
		popt = default_parser_options<char, char32_t>();
	parser<char, Tt> p(g, popt);
	REQUIRE(p.bind_options().has_value());
	REQUIRE(repo.set("build-shaping", option_value(build_shaping))
		.has_value());
	REQUIRE(repo.set("auto-disambiguate", option_value(auto_disambiguate))
		.has_value());
	REQUIRE(repo.set("measure-counters", option_value(true)).has_value());
	struct run { bool found = false, error = false; string raw, shaped; };
	auto parse = [&](const string& in, bool direct, bool check,
		size_t* builds, size_t* fallbacks, size_t* emitted)
	{
		REQUIRE(repo.set("regular-span-direct", option_value(direct))
			.has_value());
		REQUIRE(repo.set("regular-span-direct-check", option_value(check))
			.has_value());
		// a tref of one parse is not valid after the next parse
		auto r = p.parse(in.data(), in.size());
		run out{ r.found, internal_error(r.report()),
			tree_text<Tt>(r.found ? r.get_bintree() : nullptr),
			tree_text<Tt>(r.found ? r.get_shaped_bintree() : nullptr) };
		if (builds) *builds += counter(r.report(),
			"regular span direct builds");
		if (fallbacks) *fallbacks += counter(r.report(),
			"regular span direct fallbacks");
		if (emitted) *emitted += counter(r.report(),
			"regular span emitter builds");
		return out;
	};
	for (const auto& in : inputs) {
		++t.inputs;
		const run off = parse(in, false, false, nullptr, nullptr, nullptr);
		const run on = parse(in, true, false, &t.direct, &t.fallbacks,
			&t.emitted);
		const run checked = parse(in, true, true, nullptr, nullptr,
			nullptr);
		t.found += off.found;
		t.amb += on.raw.find("__AMB__") != string::npos;
		if ((off.found != on.found || off.raw != on.raw
			|| off.shaped != on.shaped || on.error || checked.error
			|| checked.found != on.found || checked.raw != on.raw)
			&& !t.bad++)
		{
			ostringstream detail;
			detail << '"' << in.substr(0, 200) << "\" in "
				<< src.substr(0, 80) << "\noff found " << off.found
				<< ", on found " << on.found << ", checked found "
				<< checked.found << ", on error " << on.error
				<< ", checked error " << checked.error
				<< "\noff tree:\n" << off.raw.substr(0, 4000)
				<< "\non tree:\n" << on.raw.substr(0, 4000);
			t.first = detail.str();
		}
	}
	REQUIRE(repo.set("regular-span-direct", option_value(true)).has_value());
	REQUIRE(repo.set("regular-span-direct-check", option_value(false))
		.has_value());
	p.unbind_options();
	g.unbind_options();
}

void check(const direct_tally& t) {
	ostringstream os;
	os << "inputs " << t.inputs << ", parsed " << t.found
		<< ", direct builds " << t.direct << ", fallbacks " << t.fallbacks
		<< ", first difference " << t.first;
	MESSAGE(os.str());
	CHECK(t.bad == 0);
}

#ifdef PROJECT_SOURCE_DIR
const string xml_inputs[] = {
	"<?xml version=\"1.0\"?>\n<!DOCTYPE rdf:RDF [\n"
	"    <!ENTITY owl \"http://www.w3.org/2002/07/owl#\" >\n]>\n"
	"<rdf:RDF xmlns=\"https://example.org/a#\" xml:base='https://example.org'>\n"
	"    <!-- a comment - with a dash -->\n"
	"    <owl:Class rdf:about=\"#American\">\n"
	"        <rdfs:label xml:lang=\"pt\">Americana &amp; &#65; &#x42;</rdfs:label>\n"
	"        <empty a='single' b=\"double\" />\n"
	"        <![CDATA[ a ] b ]] c ]]]>\n"
	"        <?target some data?>\n"
	"    </owl:Class >\n"
	"    <owl:Class rdf:about=\"#American\"/>\n"
	"</rdf:RDF>\n",
	"<a/>",
	"<a></a>",
	"<a>text</a>",
	"<a b='1' c=\"2\">x<b/>y<!---->z<!-- - -->w</a>",
	"<a><![CDATA[]]><![CDATA[]]]]></a>",
	"<a>&lt;&#10;&#xAB;</a>",
	"<a><?pi?><?pi data ? x?></a>",
	"<a><b>1</b><b>1</b><b>2</b></a>",
	"<a>no end",
	"<a b=\"x\"",
	"<a><!-- -- --></a>",
};
#endif // PROJECT_SOURCE_DIR

} // namespace

TEST_SUITE("regular scan: the direct build of a span") {

	TEST_CASE("a direct build gives the tree of the parse of the span") {
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => w ('-' w)?.\n"
			"w => 'a'+ !>'b' | 'b'.\n";
		const vector<string> inputs{ "aa aa aa aa", "aa-a aa-a aa-a aa",
			"(aa aa aa)", "b aa aa b", "aa", "a-b b a-b b", "ab" };
		for (bool shaping : { false, true }) {
			direct_tally t;
			direct_compare<char>(src, inputs, t, shaping);
			check(t);
			CHECK(t.direct > 0);
			CHECK(t.fallbacks == 0);
		}
	}

	TEST_CASE("a span with classes and nested lists gives the tree of the parse") {
		const string src = "@use char class digit, alpha.\n"
			"start => x | start ' ' x.\n"
			"x => k (',' k)* | n+.\n"
			"k => c+ digit*.\n"
			"c => 'a' | 'b' | d.\n"
			"d => 'q' | 'r'.\n"
			"n => alpha digit.\n";
		const vector<string> inputs{ "ab12,qa,r", "aaa", "x1y2 z3",
			"ab,ab,ab,ab,ab", "a, b", "1", "qrq9 b1,a22", "a1a1 a" };
		for (bool shaping : { false, true }) {
			direct_tally t;
			direct_compare<char>(src, inputs, t, shaping);
			check(t);
			CHECK(t.direct > 0);
			CHECK(t.fallbacks == 0);
		}
	}

	TEST_CASE("span builds in a row with other shaping options give their trees") {
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => v ('-' w)* | w.\n"
			"v => ('a' | 'b')+ 'c'?.\n"
			"w => 'a'+ | 'q' v.\n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		const string in = "(ab-aa-qbc) bc-a a";
		shaping_options plain{}, inl{};
		inl.to_inline.insert({ g.nt("v").n() });
		inl.inline_char_classes = true;
		auto tree = [&](parser<char>& p, const shaping_options* s) {
			parser<char>::parse_options po{};
			po.build_shaping = s;
			auto r = p.parse(in.data(), in.size(), po);
			REQUIRE(r.found);
			return tree_text<char>(r.get_bintree());
		};
		// a new parser keeps no table of an earlier build
		auto fresh = [&](const shaping_options* s) {
			parser<char> q(g);
			return tree(q, s);
		};
		const string want_plain = fresh(&plain), want_inl = fresh(&inl),
			want_none = fresh(nullptr);
		CHECK(want_plain != want_inl);
		parser<char> p(g);
		CHECK(tree(p, &plain) == want_plain);
		CHECK(tree(p, &inl) == want_inl);
		CHECK(tree(p, nullptr) == want_none);
		CHECK(tree(p, &plain) == want_plain);
		// the same options object with other content
		shaping_options changed = plain;
		CHECK(tree(p, &changed) == want_plain);
		changed.to_inline.insert({ g.nt("v").n() });
		changed.inline_char_classes = true;
		CHECK(tree(p, &changed) == want_inl);
	}

	TEST_CASE("a direct span takes the emitter with the inline and the trims") {
		const string src = "@inline v.\n@trim children t.\n"
			"@trim children terminals ct.\n"
			"start => x | start ' ' x | '(' start ')'.\n"
			"x => v ('-' w)* ct? t.\n"
			"v => ('a' | 'b')+ 'c'?.\n"
			"w => 'a'+ | 'q' v.\n"
			"ct => 'k'+.\n"
			"t => 'z' 'z'?.\n";
		const vector<string> inputs{ "az", "ab-aa-qbckzz", "(abckkzz) bz",
			"a-qa-aakz (bz)", "a-" };
		for (bool shaping : { false, true }) {
			direct_tally t;
			direct_compare<char>(src, inputs, t, shaping);
			check(t);
			CHECK(t.direct > 0);
			CHECK(t.emitted == t.direct);
		}
	}

	// a kept child of a class must not outlive a guard change
	TEST_CASE("a guard change after a parse gives the new child of a class") {
		const string src = "start => '(' start ')' | w.\n"
			"w => c+ 'z'.\nc[g] => d.\nc => 'a' | 'b'.\nd => 'a'.\n";
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		REQUIRE(g.bind_options().has_value());
		parser<char>::options popt{};
		parser<char> p(g, popt);
		REQUIRE(p.bind_options().has_value());
		REQUIRE(repo.set("measure-counters", option_value(true))
			.has_value());
		size_t emitted = 0;
		auto tree = [&](bool direct) {
			REQUIRE(repo.set("regular-span-direct", option_value(direct))
				.has_value());
			const string in = "(abaz)";
			auto r = p.parse(in.data(), in.size());
			REQUIRE(r.found);
			if (direct) emitted += counter(r.report(),
				"regular span emitter builds");
			return tree_text<char>(r.get_bintree());
		};
		const string before = tree(true);
		CHECK(before == tree(false));
		g.productions_enable("g");
		const string after = tree(true);
		CHECK(after == tree(false));
		CHECK(after != before);
		CHECK(emitted == 2);
		REQUIRE(repo.set("regular-span-direct", option_value(true))
			.has_value());
		p.unbind_options();
		g.unbind_options();
	}

	TEST_CASE("the lowest production that parses the span gives the tree") {
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => a | b.\na => 'q'+.\nb => 'q'+.\n";
		direct_tally t;
		direct_compare<char>(src, { "qq", "q qqq", "(q)" }, t);
		check(t);
		CHECK(t.direct > 0);
	}

	TEST_CASE("the split with the shortest first child gives the tree") {
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => b c.\nb => 'x'*.\nc => 'x'*.\n";
		direct_tally t;
		direct_compare<char>(src, { "xx", "x xxx", "(xxx)" }, t);
		check(t);
		CHECK(t.direct > 0);
		CHECK(t.amb == 0);
	}

	TEST_CASE("a null production before another one") {
		const string src = "start => '(' x ')' | start ' ' start.\n"
			"x => o.\no => null | d.\nd => 'a'+.\n";
		direct_tally t;
		direct_compare<char>(src, { "()", "(aa)", "() (a)" }, t);
		check(t);
		CHECK(t.direct > 0);
	}

	TEST_CASE("a lookahead in the span and at its end") {
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => '<' body '-' '-' '>'.\n"
			"body => ch*.\n"
			"ch => 'a' | '-' !>'-' | '-' '-' !>'>'.\n";
		direct_tally t;
		direct_compare<char>(src,
			{ "<a-a-->", "<---a-->", "<-->", "<a--a-->", "<a---->" }, t);
		check(t);
		CHECK(t.direct > 0);
	}

	TEST_CASE("a list of many items keeps a linear count of steps") {
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => item+.\nitem => 'a' 'b'* | 'c'.\n";
		string in;
		for (size_t i = 0; i != 2000; ++i) in += i % 3 ? "ab" : "c";
		direct_tally t;
		direct_compare<char>(src, { in, "(" + in + ")" }, t);
		check(t);
		// a search of quadratic steps passes the step limit and falls back
		CHECK(t.direct == 2);
		CHECK(t.fallbacks == 0);
	}

	TEST_CASE("an ambiguous span keeps its __AMB__ node from the item engine") {
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => b c.\nb => 'x'*.\nc => 'x'*.\n";
		direct_tally t;
		direct_compare<char>(src, { "xx", "x xxx", "(xxx)" }, t, false,
			false);
		check(t);
		CHECK(t.amb > 0);
		CHECK(t.direct == 0);
		CHECK(t.fallbacks > 0);
	}

	// a direct build keeps no visiting set, so a cycle takes the item engine
	TEST_CASE("a span with a unit cycle takes the item engine") {
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => y | 'a'.\ny => x | 'b'.\n";
		for (bool shaping : { false, true }) {
			direct_tally t;
			direct_compare<char>(src, { "a", "b", "a b", "(b)" }, t,
				shaping);
			check(t);
			CHECK(t.found == 4);
			CHECK(t.direct == 0);
			CHECK(t.fallbacks > 0);
		}
	}

	TEST_CASE("a span with a null cycle takes the item engine") {
		const string src = "start => x | start ' ' x | '(' start ')'.\n"
			"x => x z | 'a'.\nz => null | 'q'.\n";
		for (bool shaping : { false, true }) {
			direct_tally t;
			direct_compare<char>(src, { "a", "aq", "aqq", "a aq" }, t,
				shaping);
			check(t);
			CHECK(t.found == 4);
			CHECK(t.direct == 0);
			CHECK(t.fallbacks > 0);
		}
	}

	TEST_CASE("an @ambiguous rule below a class keeps its __AMB__ node") {
		const string src = "@ambiguous i.\n"
			"start => '(' start ')' | w.\n"
			"w => c 'z'.\nc => i | 'x'.\ni => 'a' | j.\nj => 'a'.\n";
		for (bool shaping : { false, true }) {
			direct_tally t;
			direct_compare<char>(src, { "az", "(az)" }, t, shaping);
			check(t);
			CHECK(t.found == 2);
			CHECK(t.amb > 0);
			CHECK(t.direct == 0);
			CHECK(t.fallbacks > 0);
		}
	}

	TEST_CASE("a span root of @ambiguous keeps its __AMB__ node") {
		const string src = "@ambiguous x.\n"
			"start => x | start ' ' x | '(' start ')'.\n"
			"x => b c.\nb => 'x'*.\nc => 'x'*.\n";
		for (bool shaping : { false, true }) {
			direct_tally t;
			direct_compare<char>(src, { "xx", "x xxx", "(xxx)" }, t,
				shaping);
			check(t);
			CHECK(t.amb > 0);
			CHECK(t.direct == 0);
			CHECK(t.fallbacks > 0);
		}
	}

#ifdef PROJECT_SOURCE_DIR
	TEST_CASE("the grammar test files give the same trees") {
		const pair<string, string> files[] = {
			{ "tests/fixtures/conj.tgf", "tests/conj.tgf.test" },
			{ "tests/fixtures/ambig_bc.tgf", "tests/ambig_bc.tgf.test" },
			{ "src/format/tgf.test/tgf.test.tgf",
				"tests/tgf.test.tgf.test" },
			{ "src/format/treemr/treemr.tgf",
				"src/format/treemr/treemr.tgf.test" },
			{ "src/format/json/json.tgf",
				"tests/format/json/json.tgf.test" },
			{ "src/format/csv/csv.tgf", "tests/format/csv/csv.tgf.test" },
		};
		direct_tally t;
		for (const auto& [grammar_file, test_file] : files) {
			const auto inputs = test_inputs(test_file);
			CAPTURE(test_file);
			CHECK(!inputs.empty());
			for (bool shaping : { false, true })
				direct_compare<char>(read_file(grammar_file), inputs, t,
					shaping);
		}
		const auto nonfinite = test_inputs(
			"tests/format/json/json-nonfinite.tgf.test");
		CHECK(!nonfinite.empty());
		for (bool shaping : { false, true })
			direct_compare<char>(read_file("src/format/json/json.tgf"),
				nonfinite, t, shaping, true, "nonfinite");
		const auto looks = test_inputs("tests/lookahead.tgf.test");
		const auto ranges = test_inputs("tests/range.tgf.test");
		for (bool shaping : { false, true }) {
			direct_compare<char32_t>(read_file("tests/fixtures/lookahead.tgf"),
				looks, t, shaping);
			direct_compare<char32_t>(read_file("tests/fixtures/range.tgf"),
				ranges, t, shaping);
		}
		check(t);
		CHECK(t.direct > 0);
	}

	TEST_CASE("the XML grammar gives the same trees") {
		const string src = read_file("src/format/xml/xml.tgf");
		vector<string> inputs(begin(xml_inputs), end(xml_inputs));
		// a large file of a host, when the measure names one
		if (const char* path = std::getenv("TAU_XML_MEASURE_FILE")) {
			ifstream f(path);
			stringstream ss;
			ss << f.rdbuf();
			inputs.push_back(ss.str());
		}
		for (bool shaping : { false, true }) {
			direct_tally t;
			direct_compare<char32_t>(src, inputs, t, shaping);
			check(t);
			CHECK(t.direct > 0);
			// pi_target is a conjunction with a complement of a rule
			CHECK(t.fallbacks > 0);
		}
	}

	TEST_CASE("an OWL grammar of a host gives the same trees") {
		// a grammar and an input of a host, when the measure names them
		const char* grammar_path = std::getenv("TAU_OWL_MEASURE_GRAMMAR");
		const char* input_path = std::getenv("TAU_OWL_MEASURE_FILE");
		if (grammar_path == nullptr || input_path == nullptr) return;
		auto read = [](const char* path) {
			ifstream f(path, std::ios::binary);
			REQUIRE(f.good());
			stringstream ss;
			ss << f.rdbuf();
			return ss.str();
		};
		const string src = read(grammar_path);
		const vector<string> inputs{ read(input_path) };
		for (bool shaping : { false, true }) {
			direct_tally t;
			direct_compare<char32_t>(src, inputs, t, shaping);
			check(t);
			CHECK(t.found == 1);
			CHECK(t.direct > 0);
		}
	}

	TEST_CASE("the XML read builds its spans directly") {
		nonterminals<char, char32_t> nts;
		auto gr = tgf<char, char32_t>::from_string(nts,
			read_file("src/format/xml/xml.tgf"));
		REQUIRE(gr.has_value());
		grammar<char, char32_t> g(std::move(gr).value());
		parser<char, char32_t> p(g, default_parser_options<char, char32_t>());
		parser<char, char32_t>::parse_options po{};
		po.measure_counters = true;
		po.build_shaping = &g.opt().shaping;
		const string in = xml_inputs[4];
		auto r = p.parse(in.data(), in.size(), po);
		REQUIRE(r.found);
		const size_t parses = counter(r.report(), "regular span parses"),
			direct = counter(r.report(), "regular span direct builds");
		CHECK(parses > 0);
		CHECK(direct > 0);
		CHECK(direct + counter(r.report(), "regular span direct fallbacks")
			== parses);
	}
#endif // PROJECT_SOURCE_DIR
}

// The scan of one parse from the start `from`: its counters and its tree.
struct scan_run {
	bool found = false, scans_id = false;
	size_t runs = 0, ends = 0, longest = 0, dropped = 0;
	string tree;
	bool operator==(const scan_run&) const = default;
};
static scan_run scan_from(const string& src, const string& from,
	const string& in, bool lr0)
{
	nonterminals<char> nts;
	auto gr = tgf<char>::from_string(nts, src);
	REQUIRE(gr.has_value());
	grammar<char> g(std::move(gr).value());
	parser<char> p(g);
	parser<char>::parse_options po{};
	po.start = g.nt(from).n();
	po.measure_counters = true;
	po.lr0_states = lr0;
	auto r = p.parse(in.data(), in.size(), po);
	const auto& rep = r.report();
	return { r.found, p.regular_scans(g.nt("id").n()),
		counter(rep, "regular scan runs"), counter(rep, "regular scan ends"),
		counter(rep, "regular longest end rules"),
		counter(rep, "regular longest end dropped ends"),
		text(r.found ? r.get_bintree() : nullptr) };
}

TEST_SUITE("regular scan: the start of the parse") {

	// A parse from doc scans as a parse of the grammar that starts at doc.
	static void same_scan(const string& src, const vector<string>& inputs) {
		const string at_doc = src + "@start doc.\n";
		size_t runs = 0;
		for (const auto& in : inputs) for (bool lr0 : { false, true }) {
			INFO(in);
			INFO(lr0);
			const scan_run a = scan_from(src, "doc", in, lr0);
			CHECK(a == scan_from(at_doc, "doc", in, lr0));
			// a failed parse replays its error without the scan
			CHECK((!a.found || a.scans_id));
			runs += a.runs;
		}
		CHECK(runs > 0);
	}

	TEST_CASE("a parse scans a rule that only its own start reaches") {
		const string src = "@use char class alpha.\n"
			"start => 'x'.\n"
			"doc => id (' ' id)* ';'.\n"
			"id => alpha+.\n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		const size_t id = g.nt("id").n();
		CHECK_FALSE(g.regular().reachable.contains(id));
		CHECK(g.regular(g.nt("doc")).is_regular(id));
		same_scan(src, { "ab;", "abc de;", "a b c;", "ab", "a  b;" });
	}

	TEST_CASE("the longest end proof reads the uses from the start of the parse") {
		// after an id in start, an 'a' can continue the id
		const string src = "@use char class alpha.\n"
			"start => id 'a' | doc.\n"
			"doc => id (' ' id)* ';'.\n"
			"id => alpha+.\n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		const size_t id = g.nt("id").n();
		CHECK_FALSE(g.regular_longest(id));
		CHECK(g.regular_longest(g.nt("doc"), id));
		CHECK(scan_from(src, "doc", "abc de;", false).dropped >= 2);
		CHECK(scan_from(src, "start", "abca", false).dropped == 0);
		same_scan(src, { "ab;", "abc de;", "a b c;", "abca" });
	}
}

TEST_SUITE("regular scan: the DFA match") {

	using P = parser<char>;

	static grammar<char> grammar_of(nonterminals<char>& nts,
		const string& src)
	{
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		return grammar<char>(std::move(gr).value());
	}

	static optional<size_t> match_end(P& p, const string& in,
		const string& rule, size_t start, P::regular_stop stop)
	{
		P::input text(in.data(), in.size());
		const lit<char> r = p.get_grammar().nt(rule);
		const auto m = p.regular_match(text, r.n(), start, stop, r);
		REQUIRE(m.scanned);
		return m.end;
	}

	TEST_CASE("the stop rule gives the first end or the end of the input") {
		nonterminals<char> nts;
		auto g = grammar_of(nts, "@use char class alpha.\n"
			"start => id ';'.\n"
			"id => alpha+.\n"
			"kw => \"if\" | \"ifx\".\n");
		P p(g);
		using S = P::regular_stop;
		CHECK(match_end(p, "abc", "id", 0, S::first_end) == 1);
		CHECK(match_end(p, "abc", "id", 0, S::whole_input) == 3);
		CHECK(match_end(p, "ab1", "id", 0, S::first_end) == 1);
		CHECK_FALSE(match_end(p, "ab1", "id", 0, S::whole_input));
		CHECK(match_end(p, "1ab", "id", 1, S::first_end) == 2);
		CHECK(match_end(p, "1ab", "id", 1, S::whole_input) == 3);
		CHECK_FALSE(match_end(p, "1ab", "id", 0, S::first_end));
		CHECK(match_end(p, "ifx", "kw", 0, S::first_end) == 2);
		CHECK(match_end(p, "ifx", "kw", 0, S::whole_input) == 3);
		CHECK_FALSE(match_end(p, "if;", "kw", 0, S::whole_input));
		CHECK_FALSE(match_end(p, "", "id", 0, S::first_end));
	}

	// matches() gives the answer of the full parse, with the DFA when the
	// start rule has a DFA match and with the parse else.
	static void same_answer(grammar<char>& g, const vector<string>& inputs,
		bool scanned)
	{
		P p(g);
		const lit<char> s = g.start_literal();
		for (const auto& in : inputs) {
			CAPTURE(in);
			P::input text(in.data(), in.size());
			CHECK(p.regular_match(text, s.n(), 0,
				P::regular_stop::whole_input, s).scanned == scanned);
			const bool full = p.parse(in.data(), in.size()).found;
			CHECK(p.matches(in.data(), in.size(), {}) == full);
			P::parse_options no_scan;
			no_scan.regular_scan = false;
			CHECK(p.matches(in.data(), in.size(), no_scan) == full);
		}
	}
	static void same_answer(const string& src, const vector<string>& inputs,
		bool scanned)
	{
		nonterminals<char> nts;
		auto g = grammar_of(nts, src);
		same_answer(g, inputs, scanned);
	}

	TEST_CASE("a regular start rule runs its DFA") {
		same_answer("@use char class alpha.\n"
			"start => id (' ' id)* ';'.\n"
			"id => alpha+.\n",
			{ "ab;", "a b;", "ab", "a  b;", ";", "", "ab; " }, true);
	}

	TEST_CASE("a start rule that is not regular takes the parse") {
		same_answer("start => '(' start ')' | 'x'.\n",
			{ "x", "(x)", "((x))", "(x", "x)", "", "()" }, false);
	}

	TEST_CASE("a start rule with a complement takes the parse") {
		same_answer("start => ~\"ab\" & ~'b'.\n",
			{ "ac", "ab", "a", "b", "acc", "" }, false);
		// a grammar of C++ code has no load check, so the guard of the
		// DFA rules keeps such a start with the parse
		nonterminals<char> nts;
		prods<char> ps, start(nts("start")), a('a'), b('b');
		ps(start, ~(a + b) & ~b);
		grammar<char> g(nts, ps, start, {});
		REQUIRE_FALSE(g.negation_cycles().has_error());
		same_answer(g, { "ac", "ab", "a", "b", "acc", "" }, false);
		P p(g);
		CHECK(p.parse("ac", 2).found);
		CHECK_FALSE(p.parse("ab", 2).found);
		CHECK_FALSE(p.parse("b", 1).found);
	}

	TEST_CASE("a parse with recognize-only builds no tree and no error") {
		for (const string& src : { string("@use char class alpha.\n"
				"start => id (' ' id)* ';'.\n"
				"id => alpha+.\n"),
			string("start => '(' start ')' | 'x'.\n") })
		{
			nonterminals<char> nts;
			auto g = grammar_of(nts, src);
			P p(g);
			for (const string in : { "ab;", "a b;", "a  b", "x", "((x))",
				"(x" })
			for (const auto path : { parse_tree_path::bintree_path,
				parse_tree_path::forest_path })
			{
				CAPTURE(src);
				CAPTURE(in);
				P::parse_options full_po;
				full_po.tree_path = path;
				auto full = p.parse(in.data(), in.size(), full_po);
				const bool found = full.found;
				CHECK(found != full.report().has_error());
				P::parse_options po = full_po;
				po.recognize_only = true;
				const size_t nodes = P::tree::node_count();
				auto r = p.parse(in.data(), in.size(), po);
				CHECK(r.found == found);
				CHECK(r.get_tree2() == nullptr);
				CHECK(P::tree::node_count() == nodes);
				CHECK_FALSE(r.report().has_error());
			}
		}
	}

	TEST_CASE("the option recognize-only sets the parse option") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto g = grammar_of(nts, "start => '(' start ')' | 'x'.\n");
		REQUIRE(g.bind_options().has_value());
		P p(g);
		REQUIRE(p.bind_options().has_value());
		REQUIRE(repo.set("recognize-only", option_value(true)).has_value());
		auto r = p.parse("(x)", 3);
		CHECK(r.found);
		CHECK(r.get_tree2() == nullptr);
		REQUIRE(repo.set("recognize-only", option_value(false)).has_value());
		auto t = p.parse("(x)", 3);
		CHECK(t.found);
		CHECK(t.get_tree2() != nullptr);
	}
}

namespace {

// Lookaheads over a rule of classes, as the keywords of a SPARQL grammar.
const string word_grammar =
	"@use char classes alpha, alnum, digit, space, any, ascii.\n"
	"start => _ (item _)*.\n"
	"item => kw | name | num.\n"
	"kw => \"select\" !>word_char | \"where\" !>word_char.\n"
	"name => alpha word_char*.\n"
	"num => digit+ !>(digit | 'e').\n"
	"word_char => alpha | '_' | '-' | ':' | high.\n"
	"high => any & ~ascii.\n"
	"_ => space*.\n";

template <typename T>
struct class_grammar {
	unique_ptr<nonterminals<char, T>> nts =
		make_unique<nonterminals<char, T>>();
	optional<grammar<char, T>> g;
};

template <typename T>
class_grammar<T> load_classes(const string& src) {
	class_grammar<T> L;
	auto r = tgf<char, T>::from_string(*L.nts, src);
	if (r.has_value()) L.g.emplace(std::move(r).value());
	return L;
}

} // namespace

TEST_SUITE("regular scan: the class sets") {

	TEST_CASE("the first parse tests few code points") {
		auto L = load_classes<char32_t>(word_grammar);
		REQUIRE(L.g.has_value());
		parser<char, char32_t> p(*L.g);
		const string in = "select x where 12";
		auto r = p.parse(in.data(), in.size());
		CHECK(r.found);
		CHECK(L.g->regular().class_tests < 1114112);
	}

	TEST_CASE("the class sets equal a test of each code point") {
		// a source with a range above U+007F loads only with char32_t
		vector<pair<string, bool>> sources = { { word_grammar, true },
			{ "@use char classes eof.\n"
			"start => a | b | e.\n"
			"a => 'x'+ !>'y'.\n"
			"b => <!'x' 'y'.\n"
			"e => 'x' eof.\n", true },
			{ "start => la | lb.\n"
			"la => 'a'+ !>'b'.\n"
			"lb => <!'a' 'b' 'c'*.\n", true } };
#ifdef PROJECT_SOURCE_DIR
		sources.push_back({ read_file("src/format/json/json.tgf"), true });
		sources.push_back({ read_file("tests/fixtures/lookahead.tgf"),
			false });
		sources.push_back({ read_file("tests/fixtures/conj.tgf"), true });
		sources.push_back({ read_file("tests/fixtures/tau.tgf"), true });
#endif
		auto check = [](const auto& L) {
			REQUIRE(L.g.has_value());
			const auto in = grammar_inspector(*L.g);
			for (const auto& [n, fn] : in.cc_fns().fns) {
				if (in.cc_fns().is_eof_fn(n)) continue;
				CAPTURE(L.nts->get(n));
				CHECK(in.class_chars(n, false) == in.class_chars(n, true));
			}
		};
		for (const auto& [src, with_char] : sources) {
			const string head = src.substr(0, 60);
			CAPTURE(head);
			check(load_classes<char32_t>(src));
			if (with_char) check(load_classes<char>(src));
		}
		auto L = load_classes<char32_t>(word_grammar);
		REQUIRE(L.g.has_value());
		CHECK(grammar_inspector(*L.g).class_exprs().size() >= 3);
	}

	TEST_CASE("the fold of a predicate tree equals a test of each code point") {
		using E = cc_expr<char32_t>;
		using K = E::kind;
		auto L = load_classes<char32_t>(
			"@use char classes alpha, alnum, digit, any, ascii.\n"
			"start => alpha | alnum | digit | any | ascii.\n");
		REQUIRE(L.g.has_value());
		const auto& cc = grammar_inspector(*L.g).cc_fns();
		auto eq = [](char32_t c) { E e; e.k = K::eq, e.ch = c; return e; };
		auto fn = [&](const string& name, bool keep_nt) {
			const size_t nt = L.nts->get(name);
			E e;
			e.k = K::fn, e.fn = cc.fns.at(nt);
			if (keep_nt) e.nt = nt;
			return e;
		};
		auto node = [](K k, vector<E> sub) {
			E e;
			e.k = k, e.sub = std::move(sub);
			return e;
		};
		const E high = node(K::all_of, { fn("any", true),
			node(K::neg, { fn("ascii", true) }) });
		const vector<E> trees = {
			eq('a'),
			eq(0x110000),
			fn("alpha", true),
			fn("digit", false),
			node(K::neg, { fn("ascii", true) }),
			node(K::any_of, { eq('_'), eq('-'), fn("alpha", true), high }),
			node(K::all_of, {}),
			node(K::any_of, {}),
			node(K::all_of, { fn("alnum", true),
				node(K::neg, { fn("digit", false) }) }),
			node(K::neg, { node(K::any_of, { eq('x'), eq(0x110000) }) }),
		};
		const size_t probe = L.nts->get("probe");
		for (size_t i = 0; i != trees.size(); ++i) {
			CAPTURE(i);
			regular::char_set want;
			for (char32_t c = 0; ; ++c) {
				if (trees[i](c)) {
					if (!want.ranges.empty()
						&& want.ranges.back().second + 1 == c)
							want.ranges.back().second = c;
					else want.ranges.push_back({ c, c });
				}
				if (c == 0x10FFFF) break;
			}
			grammar_inspector<char, char32_t>::set_class_expr(*L.g, probe,
				trees[i]);
			CHECK(grammar_inspector(*L.g).class_chars(probe, false) == want);
		}
	}

	TEST_CASE("a second parse counts no code point tests of the first") {
		using P32 = parser<char, char32_t>;
		using ps32 = prods<char, char32_t>;
		nonterminals<char, char32_t> nts;
		auto cc = predefined_char_classes<char, char32_t>({}, nts);
		// a class with only a predicate has no range form and no tree
		cc(nts.get("vowel"), [](char32_t c) { return c == 'a' || c == 'e'; });
		ps32 start(nts("start")), w(nts("w")), vowel(nts("vowel")), ps;
		ps(start, w);
		ps(w, (vowel + w) | vowel);
		grammar<char, char32_t> g(nts, ps, start, cc);
		P32 p(g, default_parser_options<char, char32_t>());
		P32::parse_options po{};
		po.measure_counters = true;
		const string in = "aea";
		const string name = "regular class code point tests";
		auto first = p.parse(in.data(), in.size(), po);
		REQUIRE(first.found);
		CHECK(counter(first.report(), name) > 0);
		auto second = p.parse(in.data(), in.size(), po);
		REQUIRE(second.found);
		CHECK(counter(second.report(), name) == 0);
	}
}

namespace {

// 'X' gives U+110000, 'E' U+110005, 'F' U+110006, 'Y' 0xFFFFFFFE and 'Z'
// the invalid value.
vector<char32_t> raw_values(parser<char, char32_t>::input& in) {
	if (in.eof()) return {};
	const char ch = in.cur();
	in.next();
	switch (ch) {
		case 'X': return { char32_t(0x110000) };
		case 'E': return { char32_t(0x110005) };
		case 'F': return { char32_t(0x110006) };
		case 'Y': return { char32_t(0xFFFFFFFE) };
		case 'Z': return { char32_t(0xFFFFFFFF) };
		default: return { char32_t(static_cast<unsigned char>(ch)) };
	}
}

using above_hint = optional<vector<pair<char32_t, char32_t>>>;

above_hint values(vector<pair<char32_t, char32_t>> r) { return r; }

// The class wild accepts each value, and hi accepts only U+110000.
struct caller_grammar {
	nonterminals<char, char32_t> nts;
	diagnostics::report rep;
	optional<grammar<char, char32_t>> g;
	size_t n(const string& name) { return g->nt(name).n(); }
};

enum class shape { wild_run, two_wild_runs, one_or_two_hi };

void build(caller_grammar& cg, shape s, const above_hint& wild,
	const above_hint& hi, bool scan)
{
	auto& nts = cg.nts;
	auto cc = predefined_char_classes<char, char32_t>({ "any" }, nts);
	const auto w = nts("wild"), h = nts("hi");
	cc(w.n(), [](char32_t) { return true; });
	cc(h.n(), [](char32_t c) { return c == 0x110000; });
	if (wild) cc.above(w.n(), *wild);
	if (hi) cc.above(h.n(), *hi);
	prods<char, char32_t> ps, start(nts("start")), wrun(nts("wild_run")),
		r(nts("one_or_two")), any(nts("any")), pw(w), ph(h),
		nll(lit<char, char32_t>{});
	switch (s) {
		case shape::wild_run:
			ps(wrun, nll | (wrun + pw));
			ps(start, wrun);
			break;
		case shape::two_wild_runs:
			ps(wrun, nll | (wrun + pw));
			ps(start, wrun + wrun);
			break;
		case shape::one_or_two_hi:
			ps(r, any | (any + any));
			ps(start, r + ph);
			break;
	}
	grammar<char, char32_t>::options o;
	o.regular_scan = scan;
	cg.g.emplace(nts, ps, start, cc, o, &cg.rep);
}

// The accepted inputs with the scan on and off, on the LR(0) path and on
// the item engine, in this order.
vector<vector<bool>> accepts(shape s, const above_hint& wild,
	const above_hint& hi, const vector<string>& in)
{
	vector<vector<bool>> r;
	for (const bool scan : { true, false })
		for (const bool lr0 : { true, false }) {
			caller_grammar cg;
			build(cg, s, wild, hi, scan);
			parser<char, char32_t>::options po;
			po.codec.decode = raw_values;
			po.parse_opts.lr0_states = lr0;
			parser<char, char32_t> p(*cg.g, po);
			vector<bool> found;
			for (const auto& x : in)
				found.push_back(p.parse(x.data(), x.size()).found);
			r.push_back(std::move(found));
		}
	return r;
}

string printed(const diagnostics::report& rep) {
	ostringstream os;
	rep.print(os);
	return os.str();
}

const above_hint all_above = values({ { 0x110000, 0xFFFFFFFE } });

} // namespace

TEST_CASE("a class of the caller reads each value above U+10FFFF") {
	const vector<string> in{ "XZ", "X", "Y", "XY", "Z", "ab", "aXYb" };
	for (const shape s : { shape::wild_run, shape::two_wild_runs })
		for (const above_hint& hint : { all_above, above_hint() }) {
			const string shown = string("hint ") + (hint ? "on" : "off")
				+ ", shape " + to_string(static_cast<int>(s));
			INFO(shown);
			const auto r = accepts(s, hint, {}, in);
			for (const auto& found : r)
				CHECK(found == vector<bool>(in.size(), true));
			caller_grammar cg;
			build(cg, s, hint, {}, true);
			const auto& ri = cg.g->regular();
			const size_t wrun = cg.n("wild_run");
			CHECK(ri.is_regular(wrun) == hint.has_value());
			if (!hint) CHECK(ri.reasons.at(wrun)
				== "the class wild can read a value above U+10FFFF");
		}
}

TEST_CASE("a hint for an absent class has no effect") {
	nonterminals<char, char32_t> nts;
	auto cc = predefined_char_classes<char, char32_t>({}, nts);
	const size_t missing = nts.get("missing_hint");
	cc.above(missing, { { 0x110001, 0x110000 }, { 0xFFFFFFFF, 0xFFFFFFFF } });
	REQUIRE_FALSE(cc.is_fn(missing));
	prods<char, char32_t> ps, start(nts("start"));
	ps(start, prods<char, char32_t>(U'a'));
	diagnostics::report rep;
	grammar<char, char32_t> g(nts, ps, start, cc, {}, &rep);
	CHECK_FALSE(rep.has_error());
	CHECK_FALSE(rep.has_warning());
	CHECK_FALSE(grammar_inspector(g).cc_fns().is_fn(missing));
	parser<char, char32_t> p(g, default_parser_options<char, char32_t>());
	CHECK(p.parse("a", 1).found);
	CHECK_FALSE(p.parse("b", 1).found);
}

TEST_CASE("a hint that differs from its predicate gives a warning") {
	caller_grammar exact;
	build(exact, shape::wild_run, all_above,
		values({ { 0x110000, 0x110000 } }), true);
	CHECK(printed(exact.rep).find("hint") == string::npos);
	caller_grammar wrong;
	build(wrong, shape::wild_run, values({}),
		values({ { 0x110000, 0x110001 } }), true);
	const string text = printed(wrong.rep);
	INFO(text);
	const string msg = "The predicate of a character class differs from its "
		"hint above U+10FFFF";
	size_t warnings = 0;
	for (size_t at = text.find(msg); at != string::npos;
		at = text.find(msg, at + 1)) ++warnings;
	CHECK(warnings == 3);
	for (const char* place : { "(name=wild value=U+110000)",
		"(name=wild value=U+FFFFFFFE)", "(name=hi value=U+110001)" })
		CHECK(text.find(msg + " " + place) != string::npos);
}

TEST_CASE("an open class after a scanned rule keeps the shorter end") {
	// one_or_two can read U+110000, and hi reads it after one_or_two
	const vector<string> in{ "aX", "abX", "XX", "a", "aXb", "abcX" };
	const vector<bool> want{ true, true, true, false, false, false };
	for (const above_hint& hint : { above_hint(),
		values({ { 0x110000, 0x110000 } }) })
	{
		const string shown = string("hint ") + (hint ? "on" : "off");
		INFO(shown);
		for (const auto& found : accepts(shape::one_or_two_hi, {}, hint, in))
			CHECK(found == want);
		caller_grammar cg;
		build(cg, shape::one_or_two_hi, {}, hint, true);
		CHECK(cg.g->regular().is_regular(cg.n("one_or_two")));
		CHECK_FALSE(cg.g->regular_longest(cg.n("one_or_two")));
	}
}

namespace {

using P = prods<char, char32_t>;

// The parts of a grammar of the caller: the table, the classes, the
// productions and the start.
struct parts {
	nonterminals<char, char32_t>& nts;
	char_class_fns<char32_t>& cc;
	P& ps;
	P start;
	P cls(const string& name, char_class_fn<char32_t> fn,
		const above_hint& hint = {})
	{
		const auto c = nts(name);
		cc(c.n(), fn);
		if (hint) cc.above(c.n(), *hint);
		return P(c);
	}
	P look(const string& name, lookahead k, const P& x) {
		P la(nts(name));
		ps(la, k == lookahead::ahead ? ahead<char, char32_t>(x)
			: k == lookahead::not_ahead ? not_ahead<char, char32_t>(x)
			: k == lookahead::behind ? behind<char, char32_t>(x)
			: not_behind<char, char32_t>(x));
		return la;
	}
};

using maker = function<void(parts&)>;

void make(caller_grammar& cg, const maker& mk, bool scan) {
	auto cc = predefined_char_classes<char, char32_t>({ "any" }, cg.nts);
	P ps, start(cg.nts("start"));
	parts g{ cg.nts, cc, ps, start };
	mk(g);
	grammar<char, char32_t>::options o;
	o.regular_scan = scan;
	cg.g.emplace(cg.nts, ps, start, cc, o, &cg.rep);
}

// The accepted inputs with the scan on and off, on the LR(0) path and on
// the item engine, in this order.
vector<vector<bool>> four_runs(const maker& mk, const vector<string>& in) {
	vector<vector<bool>> r;
	for (const bool scan : { true, false })
		for (const bool lr0 : { true, false }) {
			caller_grammar cg;
			make(cg, mk, scan);
			parser<char, char32_t>::options po;
			po.codec.decode = raw_values;
			po.parse_opts.lr0_states = lr0;
			parser<char, char32_t> p(*cg.g, po);
			vector<bool> found;
			for (const auto& x : in)
				found.push_back(p.parse(x.data(), x.size()).found);
			r.push_back(std::move(found));
		}
	return r;
}

void same_four(const maker& mk, const vector<string>& in) {
	const auto r = four_runs(mk, in);
	for (size_t k = 0; k != in.size(); ++k) {
		const string shown = "input " + in[k];
		INFO(shown);
		for (size_t m = 1; m != r.size(); ++m) CHECK(r[m][k] == r[0][k]);
	}
}

const vector<string> mixed{ "X", "Y", "Z", "a", "b", "aX", "Xa", "XX", "aa",
	"ab", "bX" };
const char_class_fn<char32_t> every = [](char32_t) { return true; };
const char_class_fn<char32_t> only_hi = [](char32_t c) {
	return c == 0x110000;
};

} // namespace

TEST_CASE("a positive lookaround over a rule or a derived class reads the "
	"values above U+10FFFF")
{
	const vector<pair<string, maker>> cases{
		{ "rule of any", [](parts& g) {
			P r(g.nts("r")), x(g.nts("x")), any(g.nts("any"));
			g.ps(x, any);
			g.ps(r, g.look("la", lookahead::ahead, x) + any);
			g.ps(g.start, r);
		} },
		{ "derived class of any", [](parts& g) {
			P r(g.nts("r")), d(g.nts("d")), any(g.nts("any"));
			g.ps(d, any & ~P('b'));
			g.ps(r, g.look("la", lookahead::ahead, d) + any | d + d);
			g.ps(g.start, r);
		} },
		{ "derived class of wild with a hint", [](parts& g) {
			P r(g.nts("r")), d(g.nts("d")), any(g.nts("any")),
				w = g.cls("wild", every, all_above);
			g.ps(d, w & ~P('b'));
			g.ps(r, g.look("la", lookahead::ahead, d) + any | d + d);
			g.ps(g.start, r);
		} } };
	for (const auto& [name, mk] : cases) {
		INFO(name);
		const auto r = four_runs(mk, { "X", "Y" });
		for (const auto& found : r) CHECK(found == vector<bool>{ true, true });
		same_four(mk, mixed);
	}
}

TEST_CASE("a lookaround or a derived class of an open class") {
	SUBCASE("a negative lookbehind over an open class") {
		const maker mk = [](parts& g) {
			P r(g.nts("r")), any(g.nts("any")), h = g.cls("hi", only_hi);
			g.ps(r, any + g.look("la", lookahead::not_behind, h) + any);
			g.ps(g.start, r);
		};
		same_four(mk, mixed);
		caller_grammar cg;
		make(cg, mk, true);
		CHECK(cg.g->regular().reasons.at(cg.n("r"))
			== "a lookaround in r can read a value above U+10FFFF");
	}
	for (const lookahead k : { lookahead::not_ahead, lookahead::ahead }) {
		const string shown = k == lookahead::ahead ? "ahead" : "not_ahead";
		INFO(shown);
		const maker mk = [k](parts& g) {
			P r(g.nts("r")), any(g.nts("any")), h = g.cls("hi", only_hi);
			g.ps(r, any | (any + any));
			g.ps(g.start, r + g.look("la", k, h) + any);
		};
		same_four(mk, mixed);
		caller_grammar cg;
		make(cg, mk, true);
		CHECK(cg.g->regular().is_regular(cg.n("r")));
		CHECK_FALSE(cg.g->regular_longest(cg.n("r")));
	}
	SUBCASE("a derived class of an open class") {
		const maker mk = [](parts& g) {
			P d(g.nts("d")), w = g.cls("wild", every);
			g.ps(d, w & ~P('b'));
			g.ps(g.start, d | d + d);
		};
		same_four(mk, mixed);
		caller_grammar cg;
		make(cg, mk, true);
		CHECK(cg.g->regular().reasons.at(cg.n("d"))
			== "the class wild can read a value above U+10FFFF");
	}
}

TEST_CASE("a hint range that is not inside the values above U+10FFFF gives "
	"a warning")
{
	caller_grammar cg;
	make(cg, [](parts& g) {
		const char_class_fn<char32_t> fn = [](char32_t c) {
			return c == 'a' || c == 0x110000;
		};
		P below = g.cls("below", fn, values({ { 'b', 0x110000 } })),
			back = g.cls("back", only_hi, values({ { 0x110000, 0x110000 },
				{ 0x110005, 0x110001 } })),
			bad = g.cls("bad", only_hi, values({ { 0x110000, 0x110000 },
				{ 0x110002, 0xFFFFFFFF } }));
		g.ps(g.start, below | back | bad);
	}, true);
	const string text = printed(cg.rep);
	INFO(text);
	for (const char* line : {
		"A hint of a character class has a bound below U+110000 "
			"(name=below value=U+0062..U+110000)",
		"A hint range of a character class ends before it starts "
			"(name=back value=U+110005..U+110001)",
		"A hint range of a character class holds the invalid value "
			"(name=bad value=U+110002..U+FFFFFFFF)" })
		CHECK(text.find(line) != string::npos);
}

TEST_CASE("a lookaround over a range class above U+10FFFF") {
	// the class rc reads U+110000 to U+110005
	auto with_range = [](lookahead k, bool derived) -> maker {
		return [k, derived](parts& g) {
			const auto rc = g.nts("rc");
			g.cc.range(rc.n(), 0x110000, 0x110005);
			P r(g.nts("r")), x(g.nts("x")), any(g.nts("any")), pr(rc);
			if (derived) {
				g.ps(x, pr & ~P('b'));
				g.ps(r, g.look("la", k, x) + any | x + x);
			} else {
				g.ps(x, pr | P('a'));
				g.ps(r, g.look("la", k, x) + any);
			}
			g.ps(g.start, r);
		};
	};
	const vector<string> in{ "X", "E", "F", "Y", "a", "b", "EF", "FE" };
	for (const lookahead k : { lookahead::ahead, lookahead::not_ahead })
		for (const bool derived : { true, false }) {
			const string shown = string(k == lookahead::ahead ? "ahead"
				: "not_ahead") + (derived ? ", derived class" : ", rule");
			INFO(shown);
			const auto r = four_runs(with_range(k, derived), in);
			const bool ahead = k == lookahead::ahead;
			// X and E are in rc, F and Y are not
			CHECK(r[3][0] == ahead);
			CHECK(r[3][1] == ahead);
			CHECK(r[3][2] == !ahead);
			CHECK(r[3][3] == !ahead);
			same_four(with_range(k, derived), in);
		}
}
