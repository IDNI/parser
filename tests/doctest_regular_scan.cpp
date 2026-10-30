// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The DFA scan of the regular nonterminals: a parse with the scan accepts
// the same inputs as a parse without it, and gives the same shaped tree,
// because the scan takes only nonterminals whose children the shaping trims.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"

#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using namespace std;
using namespace idni;

namespace {

struct tally {
	size_t inputs = 0, found = 0, scanned = 0, bad = 0;
	string first;
};

// The regular nonterminals with a name of the grammar text, as the value of
// the option trim-children.
string regular_names(const grammar<char>& g) {
	string out;
	for (const auto& [n, e] : g.regular().exprs) {
		const string name = g.get_nts().get(n);
		if (name.starts_with("__") || g.nt_kinds(n)) continue;
		out += (out.empty() ? "" : ", ") + name;
	}
	return out;
}

// Parses each input with the scan off and on, and compares.
void compare(const string& src, const vector<string>& inputs, tally& t,
	bool trim_regular)
{
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	auto gr = tgf<char>::from_string(nts, src);
	ostringstream rep;
	gr.report().print(rep);
	INFO(rep.str());
	REQUIRE(gr.has_value());
	grammar<char> g(std::move(gr).value());
	REQUIRE(g.bind_options().has_value());
	if (trim_regular) {
		const string names = regular_names(g);
		if (!names.empty())
			REQUIRE(repo.set_text("trim-children", names).has_value());
	}
	parser<char> p(g);
	for (const auto& in : inputs) {
		++t.inputs;
		REQUIRE(repo.set("regular-scan", option_value(false)).has_value());
		auto off = p.parse(in.data(), in.size());
		const tref off_raw = off.found ? off.get_bintree() : nullptr;
		const tref off_shaped = off.found ? off.get_shaped_bintree()
			: nullptr;
		REQUIRE(repo.set("regular-scan", option_value(true)).has_value());
		auto on = p.parse(in.data(), in.size());
		const tref on_raw = on.found ? on.get_bintree() : nullptr;
		const tref on_shaped = on.found ? on.get_shaped_bintree() : nullptr;
		t.found += off.found;
		t.scanned += off_raw != on_raw;
		if ((off.found != on.found || off_shaped != on_shaped) && !t.bad++)
			t.first = "\"" + in + "\" in " + src.substr(0, 80);
	}
}

void check(const tally& t) {
	ostringstream os;
	os << "inputs " << t.inputs << ", parsed " << t.found
		<< ", scan changed the raw tree " << t.scanned
		<< ", first difference " << t.first;
	MESSAGE(os.str());
	CHECK(t.bad == 0);
	CHECK(t.scanned > 0);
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
		tally t;
		for (const auto& [grammar_file, test_file] : files) {
			const auto inputs = test_inputs(test_file);
			CAPTURE(test_file);
			CHECK(!inputs.empty());
			compare(read_file(grammar_file), inputs, t, true);
		}
		check(t);
	}
}
#endif // PROJECT_SOURCE_DIR

TEST_SUITE("regular scan: the cases") {

	TEST_CASE("an empty match") {
		tally t;
		compare("@trim children e.\n"
			"start => 'a' e 'b'.\n"
			"e => 'x'*.\n", words("abx", 4), t, false);
		check(t);
	}

	TEST_CASE("a lookahead at the end of the scan") {
		tally t;
		compare("@trim children w.\n"
			"start => w ('b' | 'c')?.\n"
			"w => 'a'+ !>'b'.\n", words("abc", 4), t, false);
		check(t);
	}

	TEST_CASE("a lookbehind at the start of the scan") {
		tally t;
		compare("@trim children w.\n"
			"start => 'b'? w.\n"
			"w => <!'b' 'a'+.\n", words("ab", 4), t, false);
		check(t);
	}

	TEST_CASE("the end of the input") {
		tally t;
		compare("@use char classes eof.\n"
			"@trim children w.\n"
			"start => w 'b'?.\n"
			"w => 'a'+ eof | 'a'.\n", words("ab", 4), t, false);
		check(t);
	}

	TEST_CASE("a scanned nonterminal inside a conjunction") {
		tally t;
		compare("@trim children w, kw.\n"
			"start => w & ~kw.\n"
			"w => 'a'+ 'b'*.\n"
			"kw => \"ab\".\n", words("ab", 4), t, false);
		check(t);
	}

	TEST_CASE("a scanned nonterminal under a negation") {
		tally t;
		compare("@trim children x, w.\n"
			"start => x & ~w.\n"
			"x => ('a' | 'b')+.\n"
			"w => 'a'+.\n", words("ab", 4), t, false);
		check(t);
	}

	TEST_CASE("a nonterminal that accepts every continuation") {
		tally t;
		compare("@trim children w, x.\n"
			"start => x ' ' w | x.\n"
			"x => 'a'+.\n"
			"w => ~'b'.\n", words("ab ", 4), t, false);
		check(t);
	}
}
