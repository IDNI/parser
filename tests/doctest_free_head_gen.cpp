// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// A generated parser of a grammar with free-head conjuncts holds the source
// body of each suffix test, makes the test again at its load, and gives the
// results of the runtime grammar with conjunct-prefix on and off.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>
#include "parser.h"
#include "format/tgf/tgf.h"
#include "free_head_gen_parser.generated.h"

using namespace std;
using namespace idni;

namespace {

struct outcome {
	bool found = false;
	size_t trees = 0;
	string tree;
};

outcome parse_from(parser<char>& p, const string& start, const string& in) {
	parser<char>::parse_options po;
	po.start = p.get_grammar().nt(start).n();
	auto r = p.parse(in.data(), in.size(), po);
	outcome o;
	o.found = r.found;
	if (!r.found) return o;
	o.trees = r.count_trees();
	if (tref t = r.get_shaped_tree2())
		o.tree = parser<char>::tree::get(t).print_to_str();
	return o;
}

// each string over the alphabet up to the length
vector<string> words(const string& alphabet, size_t len) {
	vector<string> r{ "" };
	for (size_t l = 0, b = 0; l != len; ++l) {
		const size_t to = r.size();
		for (size_t k = b; k != to; ++k)
			for (char ch : alphabet) r.push_back(r[k] + ch);
		b = to;
	}
	return r;
}

size_t suffix_tests(const grammar<char>& g) {
	size_t n = 0;
	for (size_t p = 0; p != g.size(); ++p)
		for (size_t c = 0; c != g.n_conjs(p); ++c)
			n += g.suffix_of(p, c) != nullptr;
	return n;
}

// the accepted inputs of each start rule, to compare the option values
vector<bool> check_all(parser<char>& gen, parser<char>& run) {
	vector<bool> found;
	for (const string start : { "start", "s", "plain", "opt", "tail" })
	for (const string& in : words("abx ", 4)) {
		const outcome a = parse_from(gen, start, in);
		const outcome b = parse_from(run, start, in);
		const string name = start + ": \"" + in + "\"";
		CHECK_MESSAGE(a.found == b.found, name);
		CHECK_MESSAGE(a.trees == b.trees, name);
		CHECK_MESSAGE(a.tree == b.tree, name);
		found.push_back(a.found);
	}
	return found;
}

} // namespace

TEST_CASE("a generated parser makes the suffix tests again at its load") {
	nonterminals<char> nts;
	auto gr = tgf<char>::from_file(nts,
		PROJECT_SOURCE_DIR "/tests/fixtures/free_head_gen.tgf");
	REQUIRE(gr.has_value());
	grammar<char> g = std::move(gr).value();
	parser<char> run(g);
	auto& gen = free_head_gen_parser::instance();
	CHECK(suffix_tests(gen.get_grammar()) == 3);
	CHECK(suffix_tests(g) == 3);
	const vector<bool> on = check_all(gen, run);
	gen.get_grammar().apply_conjunct_prefixes(false);
	g.apply_conjunct_prefixes(false);
	CHECK(suffix_tests(gen.get_grammar()) == 0);
	const vector<bool> off = check_all(gen, run);
	CHECK(on == off);
	gen.get_grammar().apply_conjunct_prefixes(true);
	g.apply_conjunct_prefixes(true);
	CHECK(suffix_tests(gen.get_grammar()) == 3);
	CHECK(check_all(gen, run) == on);
	// the expected results of some cases, so both cannot fail alike
	CHECK(parse_from(gen, "start", "xab").found);
	CHECK_FALSE(parse_from(gen, "start", "abx").found);
	CHECK(parse_from(gen, "plain", "aab").found);
	CHECK(parse_from(gen, "opt", "x b").found);
	CHECK_FALSE(parse_from(gen, "opt", "xb").found);
}

TEST_CASE("a generated parser holds the source body of a suffix test") {
	ifstream in(GEN_HEADER);
	REQUIRE(in.is_open());
	ostringstream ss;
	ss << in.rdbuf();
	const string h = ss.str();
	// the name table keeps each nonterminal, the rules name no probe rule
	CHECK_FALSE(regex_search(h, regex(R"(//G\d+:[^\n]*__H_)")));
	CHECK(regex_search(h, regex(
		R"(//G\d+: +plain\(\d+\) +=> any_run\(\d+\) & any_run\(\d+\) q\(\d+\)\.)")));
	CHECK(h.find("# suffix test") == string::npos);
	CHECK(h.find("# prefix test") == string::npos);
}
