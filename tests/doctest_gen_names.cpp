// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for the C++ names that the parser generator gives to nonterminals.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include "parser.h"
#include "format/tgf/tgf.h"
#include "tgf/parser_gen.h"
#include "cpp_keywords_parser.generated.h"
#include "range_parser.generated.h"
#include "non_ascii_parser.generated.h"
#include "ranges_only_parser.generated.h"
#include "range32_parser.generated.h"

namespace char_text { using letter = char; }

namespace bit_text {

using bit = bool;

/// One bit for each character: '1' is true.
inline std::vector<bool> decode(idni::parser<char, bool>::input& in) {
	if (in.eof()) return {};
	const bool bit = in.cur() == '1';
	in.next();
	return { bit };
}

} // namespace bit_text

#include "bits_ones_parser.generated.h"
#include "bits_frame_parser.generated.h"
#include "bits_alias_parser.generated.h"
#include "terminal_alias_parser.generated.h"
#include "char_alias_parser.generated.h"

using namespace std;
using namespace idni;

namespace {

string read_file(const string& path) {
	ifstream in(path);
	REQUIRE(in.is_open());
	ostringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

struct generated {
	string header;
	string report;
};

generated generate(const string& tgf_src) {
	namespace fs = std::filesystem;
	parser_gen_options gopt;
	gopt.output_dir = fs::temp_directory_path().string() + "/";
	gopt.output = "gen_names_test.generated.h";
	gopt.name = "gen_names_test_parser";
	auto r = generate_parser_cpp_from_string<char>(
		"gen_names_test.tgf", tgf_src, gopt);
	REQUIRE(r.has_value());
	generated out;
	out.header = read_file(gopt.output_dir + gopt.output);
	fs::remove(gopt.output_dir + gopt.output);
	ostringstream printed;
	r.report().print(printed);
	out.report = printed.str();
	return out;
}

set<string> enum_names(const string& header) {
	set<string> names;
	size_t b = header.find("enum nonterminal {");
	REQUIRE(b != string::npos);
	const size_t e = header.find("};", b);
	b += string("enum nonterminal {").size();
	istringstream items(header.substr(b, e - b));
	for (string item; getline(items, item, ',');) {
		const size_t f = item.find_first_not_of(" \t\n");
		if (f != string::npos) names.insert(item.substr(f));
	}
	return names;
}

// the offset of the first byte from 0x80 up, or npos
size_t non_ascii_at(const string& s) {
	for (size_t i = 0; i != s.size(); ++i)
		if (static_cast<unsigned char>(s[i]) >= 0x80) return i;
	return string::npos;
}

struct generated_files {
	string header;
	string source;
};

// the header and the companion source of a parser of @p tgf_src
template <typename T>
generated_files generate_files(const string& tgf_name, const string& tgf_src,
	bool utf8)
{
	namespace fs = std::filesystem;
	parser_gen_options gopt;
	gopt.output_dir = fs::temp_directory_path().string() + "/";
	gopt.output = "gen_ascii_test.generated.h";
	gopt.name = "gen_ascii_test_parser";
	gopt.utf8 = utf8;
	gopt.header_only = false;
	auto r = generate_parser_cpp_from_string<char, T>(tgf_name, tgf_src,
		gopt);
	REQUIRE(r.has_value());
	REQUIRE(r->size() == 2);
	generated_files out{ read_file((*r)[0]), read_file((*r)[1]) };
	for (const auto& f : *r) fs::remove(f);
	return out;
}

string shaped_tree(const string& in) {
	auto& p = cpp_keywords_parser::instance();
	auto r = p.parse(in.data(), in.size());
	REQUIRE(r.found);
	return cpp_keywords_parser::tree::get(r.get_shaped_tree2())
		.print_to_str();
}

} // namespace

TEST_SUITE("parser_gen: C++ names of nonterminals") {

	TEST_CASE("a keyword rule compiles and keeps its name in the tree") {
		using nt = cpp_keywords_parser_nonterminals;
		auto& p = cpp_keywords_parser::instance();
		CHECK(p.name(nt::operator_2) == "operator");
		CHECK(p.name(nt::class_) == "class");
		CHECK(p.name(nt::new_) == "new");
		CHECK(p.name(nt::operator_) == "operator_");
		CHECK(p.name(nt::nonterminal_) == "nonterminal");
		CHECK(p.name(nt::nul_) == "nul");
		CHECK(p.name(nt::char_type_) == "char_type");
		CHECK(p.name(nt::terminal_type_) == "terminal_type");
		CHECK(p.name(nt::symbol_type_) == "symbol_type");
		CHECK(p.name(nt::size_t_) == "size_t");
		CHECK(p.name(nt::cpp_keywords_parser_nonterminals_)
			== "cpp_keywords_parser_nonterminals");
		CHECK(shaped_tree("nl").find("nul") != string::npos);
		const string op = shaped_tree("op");
		CHECK(op.find("operator") != string::npos);
		CHECK(op.find("operator_") == string::npos);
		CHECK(shaped_tree("cl").find("class") != string::npos);
		CHECK(shaped_tree("nw").find("new") != string::npos);
		CHECK(shaped_tree("ou").find("operator_") != string::npos);
		CHECK(shaped_tree("nt").find("nonterminal") != string::npos);
	}

	TEST_CASE("the generator warns once for each renamed nonterminal") {
		generated g = generate(read_file(
			string(PROJECT_SOURCE_DIR)
				+ "/tests/fixtures/cpp_keywords.tgf"));
		const string& rep = g.report;
		auto count = [&rep](string_view s) {
			size_t n = 0;
			for (size_t p = rep.find(s); p != string::npos;
				p = rep.find(s, p + 1)) ++n;
			return n;
		};
		CHECK(count(parser_strings::messages::nonterminal_cpp_keyword)
			== 3);
		// this load has another struct name, so the struct rule keeps its name
		CHECK(count(parser_strings::messages::nonterminal_generator_name)
			== 6);
		for (const char* s : { "operator_2", "class_", "new_",
			"nonterminal_", "nul_", "char_type_", "terminal_type_",
			"symbol_type_", "size_t_" })
			CHECK_MESSAGE(rep.find(s) != string::npos, s);
		CHECK(g.header.find("\"operator\"") != string::npos);
		CHECK(g.header.find("\"class\"") != string::npos);
	}

	TEST_CASE("a renamed nonterminal takes a name that no rule has") {
		generated g = generate(
			"start => operator | operator_ | operator_2.\n"
			"operator => 'a'.\noperator_ => 'b'.\n"
			"operator_2 => 'c'.\n");
		const set<string> names = enum_names(g.header);
		CHECK(names.contains("operator_3"));
		CHECK(names.contains("operator_"));
		CHECK(names.contains("operator_2"));
		CHECK(!names.contains("operator"));
		CHECK(g.report.find("operator_3") != string::npos);
	}

	TEST_CASE("a rule with the name of the nonterminals struct is renamed") {
		generated g = generate("start => gen_names_test_parser_nonterminals.\n"
			"gen_names_test_parser_nonterminals => 'a'.\n");
		const set<string> names = enum_names(g.header);
		CHECK(names.contains("gen_names_test_parser_nonterminals_"));
		CHECK(!names.contains("gen_names_test_parser_nonterminals"));
		CHECK(g.report.find(
			parser_strings::messages::nonterminal_generator_name)
				!= string::npos);
	}

	TEST_CASE("x::word of a used file is the enumerator x__word") {
		namespace fs = std::filesystem;
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@use \"a.tgf\" as x.\n@use \"a.tgf\" as y.\n"
			"start => x::word y::word y__word.\ny__word => 'b'.\n"),
			tgf<char>::source_map{ { "a.tgf", "word => 'a'.\n" } });
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		parser_gen_options gopt;
		gopt.output_dir = fs::temp_directory_path().string() + "/";
		gopt.output = "gen_names_prefix.generated.h";
		gopt.name = "gen_names_prefix_parser";
		auto r = generate_parser_cpp<char>("gen_names_prefix.tgf", g, gopt);
		REQUIRE(r.has_value());
		const string header = read_file(gopt.output_dir + gopt.output);
		fs::remove(gopt.output_dir + gopt.output);
		const set<string> names = enum_names(header);
		CHECK(names.contains("x__word"));
		// the plain rule keeps its name, and the prefixed one is renamed
		CHECK(names.contains("y__word"));
		CHECK(names.contains("y__word_"));
		CHECK(header.find("\"x::word\"") != string::npos);
		CHECK(header.find("\"y::word\"") != string::npos);
		ostringstream printed;
		r.report().print(printed);
		CHECK(printed.str().find(parser_strings::messages
			::nonterminal_prefix_id_taken) != string::npos);
		CHECK(printed.str().find("y__word_") != string::npos);
		CHECK(printed.str().find("x__word") == string::npos);
	}

	TEST_CASE("a grammar without a reserved name gives no warning") {
		generated g = generate("start => a.\na => 'a'.\n");
		CHECK(g.report.find(
			parser_strings::messages::nonterminal_cpp_keyword)
				== string::npos);
	}
}

TEST_SUITE("parser_gen: code point ranges") {

	TEST_CASE("a --utf8 parser of a grammar with ranges takes code points") {
		auto& p = range_parser::instance();
		auto parses = [&p](const string& in) {
			return p.parse(in.data(), in.size()).found;
		};
		for (const string in : { "a", "z", "\xC3\xA0", "\xC3\xA5",
			"\xF0\x9F\x98\x80", "\xF0\x9F\x98\x8F", "#09AF" })
		{
			CAPTURE(in);
			CHECK(parses(in));
		}
		for (const string in : { "`", "{", "\xC3\x9F", "\xC3\xA6",
			"\xF0\x9F\x97\xBF", "\xF0\x9F\x98\x90", "#0G" })
		{
			CAPTURE(in);
			CHECK_FALSE(parses(in));
		}
	}
}

TEST_SUITE("parser_gen: terminal types") {

	TEST_CASE_TEMPLATE("the parser of a grammar with ranges only parses", P,
		ranges_only_parser, terminal_alias_parser, char_alias_parser)
	{
		auto& p = P::instance();
		auto parses = [&p](const string& in) {
			return p.parse(in.data(), in.size()).found;
		};
		for (const string in : { "a", "aZ", "Zz" }) {
			CAPTURE(in);
			CHECK(parses(in));
		}
		for (const string in : { "", "a1", "_" }) {
			CAPTURE(in);
			CHECK_FALSE(parses(in));
		}
	}

	TEST_CASE("a parser of --terminal-type char32_t reads code points") {
		auto& p = range32_parser::instance();
		auto parses = [&p](const string& in) {
			return p.parse(in.data(), in.size()).found;
		};
		for (const string in : { "a", "\xC3\xA0", "\xF0\x9F\x98\x80" }) {
			CAPTURE(in);
			CHECK(parses(in));
		}
		CHECK_FALSE(parses("\xC3\xA6"));
	}

	TEST_CASE("a parser of --terminal-type bool reads bits") {
		auto& p = bits_ones_parser::instance();
		auto parses = [&p](const string& in) {
			return p.parse(in.data(), in.size()).found;
		};
		for (const string in : { "1", "111" }) {
			CAPTURE(in);
			CHECK(parses(in));
		}
		for (const string in : { "", "0", "101" }) {
			CAPTURE(in);
			CHECK_FALSE(parses(in));
		}
	}

	TEST_CASE_TEMPLATE("a parser of --terminal-type bool tells 0 from 1", P,
		bits_frame_parser, bits_alias_parser)
	{
		auto& p = P::instance();
		auto parses = [&p](const string& in) {
			return p.parse(in.data(), in.size()).found;
		};
		for (const string in : { "101", "1001" }) {
			CAPTURE(in);
			CHECK(parses(in));
		}
		for (const string in : { "", "11", "111", "10" }) {
			CAPTURE(in);
			CHECK_FALSE(parses(in));
		}
	}
}

// A compiler with no charset option reads a source in its own code page.
TEST_SUITE("parser_gen: ASCII sources") {

	TEST_CASE("a --utf8 parser of terminals outside ASCII takes them") {
		auto& p = non_ascii_parser::instance();
		const string in = "\xC3\xA9" "\xE2\x82\xAC" "\xF0\x9F\x98\x80"
			"\"'\\" "\x01" "\xC3\xBC";
		CHECK(p.parse(in.data(), in.size()).found);
		CHECK_FALSE(p.parse(in.data(), in.size() - 1).found);
		CHECK_FALSE(p.parse(in.data() + 2, in.size() - 2).found);
	}

	TEST_CASE("the generated parser of a --utf8 fixture is ASCII") {
		const string header = read_file(NON_ASCII_PARSER_H);
		CHECK(non_ascii_at(header) == string::npos);
	}

	TEST_CASE("a --utf8 grammar gives ASCII escapes of its terminals") {
		const auto f = generate_files<char32_t>(
			"gen_ascii_\xC3\xBC.tgf",
			"@dynamic dyn defaults \"\xC3\xA9\xE2\x82\xAC\", plain.\n"
			"start => 'a' '\xC3\xA9' '\xE2\x82\xAC' '\xF0\x9F\x98\x80'"
			" \"\\\"'\\\\\" '\\x01' '\\x7f' dyn.\n", true);
		CHECK(non_ascii_at(f.header) == string::npos);
		CHECK(non_ascii_at(f.source) == string::npos);
		for (const string c : { "U'a'", "U'\\xE9'", "U'\\x20AC'",
			"U'\\x1F600'", "U'\"'", "U'\\''", "U'\\\\'", "U'\\x1'",
			"U'\\x7F'" })
		{
			CAPTURE(c);
			CHECK(f.header.find(c) != string::npos);
		}
		CHECK(f.header.find("\"\\303\\251\\342\\202\\254\"")
			!= string::npos);
		CHECK(f.source.find("'\\u00E9' '\\u20AC' '\\U0001F600'")
			!= string::npos);
		CHECK(f.header.find("a file gen_ascii_\\u00FC.tgf by")
			!= string::npos);
	}

	TEST_CASE("a byte grammar gives an escape of each byte from 0x80 up") {
		const auto f = generate_files<char>("gen_ascii.tgf",
			"start => \"\xC3\xA9\" 'x'.\n", false);
		CHECK(non_ascii_at(f.header) == string::npos);
		CHECK(non_ascii_at(f.source) == string::npos);
		for (const string c : { "'\\xC3'", "'\\xA9'", "'x'" }) {
			CAPTURE(c);
			CHECK(f.header.find(c) != string::npos);
		}
	}
}
