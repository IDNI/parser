// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// A generated parser of a grammar with lookarounds gives the same result
// as the runtime grammar of the same file. GEN_PARSER names the parser of
// the header GEN_HEADER, so one test reads the productions of a table source.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "parser.h"
#include "format/tgf/tgf.h"
#include GEN_HEADER

#ifndef GEN_PARSER
#define GEN_PARSER lookaround_gen_parser
#endif

using namespace std;
using namespace idni;

namespace {

struct outcome {
	bool found = false;
	size_t trees = 0;
	string shaped;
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
		o.shaped = parser<char>::tree::get(t).print_to_str();
	return o;
}

const vector<pair<string, vector<string>>> cases = {
	{ "start", { "constint", "const int", "const  int", "const::x",
		"const :: x", "int*p", "int *p", "intx*p", "const intx",
		"const int_" } },
	{ "end_na", { "const", "consta" } },
	{ "end_a", { "consta", "const1", "var" } },
	{ "first", { "a1", "1a" } },
	{ "only", { "ab", "acb" } },
	{ "two", { "ad", "ab", "ac" } },
	{ "group", { "ad", "ab" } },
	{ "empty_conj", { "", "a" } },
	{ "after_conj", { "x", "xc", "xb" } },
	{ "guarded", { "kd", "kc", "ke" } },
	{ "ambig", { "xz", "xy" } },
	{ "negconj", { "a" } },
	{ "arrow", { "bc", "bb" } },
	{ "lb_char", { "abc", "xyz" } },
	{ "lb_start", { "x", "y" } },
	{ "lb_first", { "ac", "bc", "bd", "ad" } },
	{ "seq", { "a(b)", "a b", "a+b", "(a)+b", "ab", "a  b" } },
	{ "lb_empty", { "ab", "bb" } },
	{ "gap1", { "", "b" } },
	{ "gap2", { "", "b" } },
	{ "gap3", { "ab", "bb" } },
	{ "rg_ahead", { "qa", "qz", "q`", "q{", "r" } },
	{ "rg_nahead", { "q0", "qf", "qg", "q/", "r" } },
	{ "rg_behind", { "aq", "_q", "`q", "{q", "r" } },
	{ "rg_nbehind", { "aq", "zq", "`q", "{q", "r" } },
};

void check_all(parser<char>& gen, parser<char>& run) {
	for (const auto& [start, inputs] : cases)
	for (const string& in : inputs) {
		const outcome a = parse_from(gen, start, in);
		const outcome b = parse_from(run, start, in);
		const string name = start + ": \"" + in + "\"";
		CHECK_MESSAGE(a.found == b.found, name);
		CHECK_MESSAGE(a.trees == b.trees, name);
		CHECK_MESSAGE(a.shaped == b.shaped, name);
	}
}

} // namespace

TEST_CASE("a generated parser gives the results of the runtime grammar") {
	nonterminals<char> nts;
	auto gr = tgf<char>::from_file(nts,
		PROJECT_SOURCE_DIR "/tests/fixtures/lookaround_gen.tgf");
	REQUIRE(gr.has_value());
	grammar<char> g = std::move(gr).value();
	parser<char> run(g);
	auto& gen = GEN_PARSER::instance();
	check_all(gen, run);
	// the expected results of some cases, so both cannot fail alike
	CHECK(parse_from(gen, "start", "const int").found);
	CHECK_FALSE(parse_from(gen, "start", "constint").found);
	CHECK(parse_from(gen, "gap1", "").found);
	CHECK(parse_from(gen, "lb_first", "ac").found);
	CHECK_FALSE(parse_from(gen, "lb_first", "bc").found);
	CHECK(parse_from(gen, "seq", "ab").trees == 1);
	CHECK(parse_from(gen, "rg_ahead", "qz").found);
	CHECK_FALSE(parse_from(gen, "rg_ahead", "r").found);
	CHECK(parse_from(gen, "rg_nahead", "r").found);
	CHECK_FALSE(parse_from(gen, "rg_nahead", "qf").found);
	CHECK(parse_from(gen, "rg_behind", "_q").found);
	CHECK_FALSE(parse_from(gen, "rg_behind", "r").found);
	CHECK(parse_from(gen, "rg_nbehind", "r").found);
	CHECK_FALSE(parse_from(gen, "rg_nbehind", "zq").found);
	gen.get_grammar().productions_enable("g");
	g.productions_enable("g");
	check_all(gen, run);
	CHECK(parse_from(gen, "guarded", "ke").found);
	CHECK_FALSE(parse_from(gen, "guarded", "kd").found);
	gen.get_grammar().productions_disable("g");
}

TEST_CASE("a generated parser lists no lookaround class by name") {
	ifstream in(GEN_HEADER);
	REQUIRE(in.is_open());
	ostringstream ss;
	ss << in.rdbuf();
	const string h = ss.str();
	const size_t b = h.find("predefined_char_classes");
	REQUIRE(b != string::npos);
	const string classes = h.substr(b, h.find("nts());", b) - b);
	CHECK(classes.find("__L_") == string::npos);
	for (const string fn : { "idni::ahead(", "idni::not_ahead(",
		"idni::behind(", "idni::not_behind(" })
			CHECK_MESSAGE(h.find(fn) != string::npos, fn);
}
