// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// A generated parser of a grammar with a used file gives the results of the
// joined grammar text. The test reads no fixture file.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include <fstream>
#include <sstream>
#include <string>
#include "parser.h"
#include "format/tgf/tgf.h"
#include "recoders.h"
#include "use_file_gen_parser.generated.h"

using namespace std;
using namespace idni;

namespace {

// the rules of start of fixtures/use_file_gen with the text of
// lib/escapes.tgf at its directive, in the profile tgf
const string joined =
	"smile => \"\\U0001F600\".\n"
	"digit => '0'..'9'.\n"
	"word  => \"_\".\n"
	"start => item+.\n"
	"item  => \"\\x41\" | smile | digit | word.\n"
	"word  => 'a'..'z'+.\n";

using u8_parser = parser<char, char32_t>;

struct outcome {
	bool found = false;
	size_t trees = 0;
	string shaped;
};

outcome parse_from(u8_parser& p, const string& start, const string& in) {
	u8_parser::parse_options po;
	po.start = p.get_grammar().nt(start).n();
	auto r = p.parse(in.data(), in.size(), po);
	outcome o;
	o.found = r.found;
	if (!r.found) return o;
	o.trees = r.count_trees();
	if (tref t = r.get_shaped_tree2())
		o.shaped = u8_parser::tree::get(t).print_to_str();
	return o;
}

} // namespace

TEST_CASE("a generated parser of a used file gives the joined results") {
	nonterminals<char, char32_t> nts;
	auto gr = tgf<char, char32_t>::from_string(nts, joined);
	REQUIRE(gr.has_value());
	grammar<char, char32_t> g = std::move(gr).value();
	u8_parser run(g, default_parser_options<char, char32_t>());
	auto& gen = use_file_gen_parser::instance();
	const string smile = "\xF0\x9F\x98\x80";
	for (const auto& [start, in] : vector<pair<string, string>>{
		{ "start", "A" }, { "start", smile }, { "start", "7" },
		{ "start", "_" }, { "start", "abc" }, { "start", "A7_x" + smile },
		{ "start", "" }, { "start", "B" }, { "start", "\\x41" },
		{ "word", "_" }, { "word", "ab" }, { "word", "_a" } })
	{
		const outcome a = parse_from(gen, start, in);
		const outcome b = parse_from(run, start, in);
		const string name = start + ": \"" + in + "\"";
		CHECK_MESSAGE(a.found == b.found, name);
		CHECK_MESSAGE(a.trees == b.trees, name);
		CHECK_MESSAGE(a.shaped == b.shaped, name);
	}
	// each file decodes its terminals with its own profile
	CHECK(parse_from(gen, "start", "A" + smile).found);
	CHECK(parse_from(gen, "word", "_").found);
	CHECK(parse_from(gen, "word", "ab").found);
	CHECK_FALSE(parse_from(gen, "start", "\\x41").found);
}

TEST_CASE("a generated parser names a rule of a file used as x") {
	auto& gen = use_file_gen_parser::instance();
	CHECK(gen.get_grammar().nt("x::word").n()
		== use_file_gen_parser_nonterminals::x__word);
	CHECK(parse_from(gen, "x::word", "##").found);
	CHECK(parse_from(gen, "tag", "!#").found);
	CHECK_FALSE(parse_from(gen, "tag", "!").found);
	CHECK_FALSE(parse_from(gen, "start", "#").found);
}

TEST_CASE("a generated parser of a used file holds no fixture path") {
	ifstream in(GEN_HEADER);
	REQUIRE(in.is_open());
	ostringstream ss;
	ss << in.rdbuf();
	const string h = ss.str();
	CHECK(h.find("generated from a file main.tgf by") != string::npos);
	for (const string s : { "fixtures", "escapes.tgf", "lib/", "@use" })
		CHECK_MESSAGE(h.find(s) == string::npos, s);
}
