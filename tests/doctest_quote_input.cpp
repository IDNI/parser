// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "utility/filesystem.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace idni;

namespace {

using cparser = parser<char, char32_t>;
using perror_t = cparser::error;

// The grammars below have no Q and no Z, so each Q or Z is input.
bool holds_marker(const std::string& s) {
	return s.find('Q') != std::string::npos
		|| s.find('Z') != std::string::npos;
}

grammar<char, char32_t> from_text(nonterminals<char, char32_t>& nts,
	const std::string& src)
{
	auto gr = tgf<char, char32_t>::from_string(nts, src);
	REQUIRE(gr.has_value());
	return std::move(gr).value();
}

cparser::parse_options item_engine() {
	cparser::parse_options po;
	po.first_sets = po.regular_scan = po.lr0_states = false;
	return po;
}

cparser::parse_options lr0() {
	cparser::parse_options po;
	po.lr0_states = true;
	return po;
}

std::string report_text(const cparser::result& r) {
	std::ostringstream os;
	os << r.report();
	return os.str();
}

// An exception of a parse must not leave std::cout on a dead buffer.
struct cout_guard {
	std::streambuf* old;
	explicit cout_guard(std::streambuf* to) : old(std::cout.rdbuf(to)) {}
	~cout_guard() { std::cout.rdbuf(old); }
	cout_guard(const cout_guard&) = delete;
	cout_guard& operator=(const cout_guard&) = delete;
};

// The text that a debug parse of @p in prints.
std::string debug_text(cparser& p, const std::string& in,
	cparser::parse_options po, bool quote)
{
	po.debug = true, po.quote_input = quote;
	std::ostringstream out;
	bool found = false;
	{
		const cout_guard redirect(out.rdbuf());
		found = p.parse(in.data(), in.size(), po).found;
	}
	CHECK(found);
	return out.str();
}

// def grows tn with the text of chars at its "=".
struct grow_fixture {
	nonterminals<char, char32_t> nts;
	grammar<char, char32_t> g;
	cparser::options o = default_parser_options<char, char32_t>();

	grow_fixture() : g(from_text(nts, "@use char class alpha.\n@dynamic tn.\n"
		"start => def ';' tn.\ndef => \"t \" chars '='.\n"
		"chars => alpha | chars alpha.\n"))
	{
		const auto tn = g.nt("tn");
		o.dynamic_grow_nts = { { g.nt("def").n(), g.nt("chars").n() } };
		o.on_dynamic_grow = [this, tn](cparser::input& in, size_t,
			size_t from, size_t to)
		{
			g.add_dynamic_production_from(tn,
				to_std_string(in.get_terminals(from, to)));
		};
	}
};

// The place of a quoted message: " at 1:3 (3)".
std::string place_of(const std::string& quoted) {
	const size_t at = quoted.find(" at ");
	REQUIRE(at != std::string::npos);
	const size_t end = quoted.find(": ", at);
	return quoted.substr(at, end == std::string::npos ? end : end - at);
}

// The start of a hidden message up to its place.
std::string head_of(const perror_t& e) {
	if (e.invalid_input) return "Syntax Error: Unexpected invalid UTF-8";
	if (e.at_eof()) return "Syntax Error: Unexpected end of file";
	return "Syntax Error";
}

void check_hidden_error(const perror_t& e, const std::string& quoted) {
	CHECK_FALSE(e.quoted);
	CHECK(e.ctxt == std::vector<char32_t>{ 0 });
	for (const auto& t : e.unexp) CHECK(t.t() == 0);
	CHECK(e.unexp_display.empty());
	CHECK(e.expv.empty());
	const std::string want = head_of(e) + place_of(quoted);
	for (auto lv : { perror_t::INFO_BASIC, perror_t::INFO_DETAILED,
		perror_t::INFO_ROOT_CAUSE })
	{
		CAPTURE(lv);
		CHECK(e.to_str(lv) == want);
	}
	std::ostringstream os;
	os << e;
	CHECK(os.str() == want);
}

// Parses @p in with quote_input true and false, with each verbosity of the
// report. The hidden error names the place of the quoted error.
void check_place_only(const std::string& grammar_text, const std::string& in,
	cparser::parse_options po)
{
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, grammar_text);
	cparser p(g, default_parser_options<char, char32_t>());
	for (auto lv : { perror_t::INFO_BASIC, perror_t::INFO_DETAILED,
		perror_t::INFO_ROOT_CAUSE })
	{
		CAPTURE(lv);
		po.error_verbosity = lv;
		po.quote_input = true;
		std::string quoted;
		{
			auto r = p.parse(in.data(), in.size(), po);
			REQUIRE_FALSE(r.found);
			REQUIRE(r.parse_error.quoted);
			quoted = r.parse_error.to_str(perror_t::INFO_BASIC);
		}
		po.quote_input = false;
		auto r = p.parse(in.data(), in.size(), po);
		REQUIRE_FALSE(r.found);
		check_hidden_error(r.parse_error, quoted);
		const std::string rep = report_text(r);
		CHECK_FALSE(holds_marker(rep));
		CHECK(rep.find(head_of(r.parse_error) + place_of(quoted))
			!= std::string::npos);
	}
}

const std::string three_words = "start => \"ab\" \"cd\" \"ef\".";

} // namespace

TEST_SUITE("quote_input") {

TEST_CASE("an error at the start, in the middle and at the end") {
	for (const auto& po : { item_engine(), lr0(), cparser::parse_options{} }) {
		CAPTURE(po.lr0_states);
		check_place_only(three_words, "QZcdef", po);
		check_place_only(three_words, "abQZef", po);
		check_place_only(three_words, "abcdQZ", po);
		check_place_only(three_words, "abcd", po);
	}
}

TEST_CASE("the places of the hidden errors") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, three_words);
	cparser p(g, default_parser_options<char, char32_t>());
	auto hidden = [&](const std::string& in) {
		cparser::parse_options po;
		po.quote_input = false;
		auto r = p.parse(in.data(), in.size(), po);
		REQUIRE_FALSE(r.found);
		return r.parse_error.to_str();
	};
	CHECK(hidden("QZcdef") == "Syntax Error at 1:1 (1)");
	CHECK(hidden("abQZef") == "Syntax Error at 1:3 (3)");
	CHECK(hidden("abcd") == "Syntax Error: Unexpected end of file at 1:5 (5)");
	CHECK(hidden("") == "Syntax Error: Unexpected end of file at 1:1 (1)");
}

TEST_CASE("the default quotes the input with the same text") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, three_words);
	cparser p(g, default_parser_options<char, char32_t>());
	const std::string in = "abQZef";
	auto r = p.parse(in.data(), in.size());
	REQUIRE_FALSE(r.found);
	CHECK(r.parse_error.quoted);
	CHECK(r.parse_error.to_str(perror_t::INFO_BASIC)
		== "Syntax Error: Unexpected 'Q' at 1:3 (3): abQ");
	CHECK(r.parse_error.to_str(perror_t::INFO_DETAILED)
		== "Syntax Error: Unexpected 'Q' at 1:3 (3): abQ\n"
		"...expecting 'c' due to (start => 'a' 'b' \xe2\x80\xa2 'c' 'd' 'e' "
		"'f' [0,2])");
	CHECK(holds_marker(report_text(r)));
}

TEST_CASE("an empty input") {
	for (const auto& po : { item_engine(), lr0() })
		check_place_only(three_words, "", po);
}

TEST_CASE("a line end before the error") {
	const std::string g = "start => \"ab\" '\\n' \"cd\".";
	for (const auto& po : { item_engine(), lr0() }) {
		check_place_only(g, "ab\nQZ", po);
		check_place_only(g, "ab\n", po);
		check_place_only(g, "ab\nc", po);
	}
}

TEST_CASE("a conjunctive grammar with a negation") {
	const std::string g = "start => x & ~n.\n"
		"x => \"ab\" \"cd\" | \"ab\" \"ce\".\nn => \"ab\" \"ce\".";
	for (const auto& po : { item_engine(), lr0(),
		cparser::parse_options{} })
	{
		check_place_only(g, "abce", po);
		check_place_only(g, "abQZ", po);
		check_place_only(g, "QZ", po);
	}
}

TEST_CASE("a stream input") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, three_words);
	cparser p(g, default_parser_options<char, char32_t>());
	std::string quoted;
	{
		std::istringstream is("abQZef");
		auto r = p.parse(is);
		REQUIRE_FALSE(r.found);
		quoted = r.parse_error.to_str(perror_t::INFO_BASIC);
		CHECK(holds_marker(quoted));
	}
	std::istringstream is("abQZef");
	cparser::parse_options po;
	po.quote_input = false;
	auto r = p.parse(is, po);
	REQUIRE_FALSE(r.found);
	check_hidden_error(r.parse_error, quoted);
	CHECK_FALSE(holds_marker(report_text(r)));
}

TEST_CASE("an invalid UTF-8 byte") {
	for (const auto& po : { item_engine(), lr0() }) {
		check_place_only(three_words, "ab\xff" "QZ", po);
		check_place_only(three_words, "\xc3", po);
	}
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, three_words);
	cparser p(g, default_parser_options<char, char32_t>());
	const std::string in = "ab\xff" "QZ";
	cparser::parse_options po;
	po.quote_input = false;
	auto r = p.parse(in.data(), in.size(), po);
	REQUIRE_FALSE(r.found);
	CHECK(r.parse_error.invalid_input);
	CHECK(r.parse_error.to_str()
		== "Syntax Error: Unexpected invalid UTF-8 at 1:3 (3)");
	CHECK(report_text(r).find("\xff") == std::string::npos);
}

TEST_CASE("a debug parse prints no input") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, three_words);
	cparser p(g, default_parser_options<char, char32_t>());
	auto printed = [&](bool quote) {
		cparser::parse_options po = item_engine();
		po.debug = true;
		po.quote_input = quote;
		const std::string in = "abQZef";
		std::ostringstream out;
		bool found = true;
		{
			const cout_guard redirect(out.rdbuf());
			found = p.parse(in.data(), in.size(), po).found;
		}
		CHECK_FALSE(found);
		return out.str();
	};
	const std::string shown = printed(true);
	CHECK(shown.find("parse: `abQZef`") != std::string::npos);
	CHECK(shown.find("CH: 'Q'") != std::string::npos);
	const std::string hidden = printed(false);
	CHECK(hidden.find("parse: start sym:") != std::string::npos);
	CHECK_FALSE(holds_marker(hidden));
}

TEST_CASE("a debug parse prints no class character of an earlier parse") {
	for (const auto& po : { item_engine(), lr0() }) {
		CAPTURE(po.lr0_states);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, "@use char class alpha.\n"
			"start => alpha | alpha start.\n");
		cparser p(g, default_parser_options<char, char32_t>());
		const std::string marker = "QZQZ";
		REQUIRE(p.parse(marker.data(), marker.size(), po).found);
		CHECK(holds_marker(debug_text(p, "ab", po, true)));
		const std::string hidden = debug_text(p, "ab", po, false);
		CHECK(hidden.find("start(") != std::string::npos);
		CHECK_FALSE(holds_marker(hidden));
	}
}

TEST_CASE("a debug parse prints no dynamic value of a failed parse") {
	grow_fixture f;
	cparser p(f.g, f.o);
	const std::string in = "t QZQZ=;ab";
	REQUIRE_FALSE(p.parse(in.data(), in.size(), item_engine()).found);
	const std::string shown = debug_text(p, "t ab=;ab", item_engine(), true);
	CHECK(shown.find("'Q' 'Z' 'Q' 'Z'") != std::string::npos);
	CHECK_FALSE(holds_marker(
		debug_text(p, "t ab=;ab", item_engine(), false)));
}

TEST_CASE("an error in a dynamic rule names no value") {
	grow_fixture f;
	cparser p(f.g, f.o);
	const std::string in = "t QZQZ=;ab";
	cparser::parse_options po;
	auto names_value = [](const perror_t& e) {
		for (const auto& x : e.expv)
			if (holds_marker(x.exp) || holds_marker(x.prod_body))
				return true;
		return false;
	};
	std::string quoted;
	{
		auto r = p.parse(in.data(), in.size(), po);
		REQUIRE_FALSE(r.found);
		CHECK(names_value(r.parse_error));
		quoted = r.parse_error.to_str(perror_t::INFO_BASIC);
	}
	po.quote_input = false;
	for (auto lv : { perror_t::INFO_BASIC, perror_t::INFO_DETAILED,
		perror_t::INFO_ROOT_CAUSE })
	{
		CAPTURE(lv);
		po.error_verbosity = lv;
		auto r = p.parse(in.data(), in.size(), po);
		REQUIRE_FALSE(r.found);
		CHECK_FALSE(names_value(r.parse_error));
		check_hidden_error(r.parse_error, quoted);
		CHECK_FALSE(holds_marker(report_text(r)));
	}
}

TEST_CASE("a byte parser gives no display text") {
	nonterminals<char> nts;
	auto g = tgf<char>::from_string(nts, three_words);
	REQUIRE(g.has_value());
	parser<char> p(g.value());
	const std::string in = "abQZef";
	parser<char>::parse_options po;
	CHECK(holds_marker(
		p.parse(in.data(), in.size(), po).parse_error.unexp_display));
	po.quote_input = false;
	auto r = p.parse(in.data(), in.size(), po);
	REQUIRE_FALSE(r.found);
	CHECK(r.parse_error.unexp_display.empty());
	CHECK(r.parse_error.to_str() == "Syntax Error at 1:3 (3)");
}

TEST_CASE("the forest path") {
	for (auto po : { item_engine(), lr0() }) {
		po.tree_path = parse_tree_path::forest_path;
		check_place_only(three_words, "abQZef", po);
		check_place_only(three_words, "abcd", po);
	}
}

TEST_CASE("a presplit grammar load gives the option to a used file") {
	namespace sfs = std::filesystem;
	const auto folder = fs::temp_folder("quote_input_use");
	REQUIRE(folder.has_value());
	struct folder_guard {
		sfs::path dir;
		~folder_guard() { std::error_code ec; sfs::remove_all(dir, ec); }
	} files{ sfs::path(folder.value()) };
	std::ofstream(files.dir / "main.tgf") << "@use \"lib.tgf\".\n"
		"start => x.\n";
	std::ofstream(files.dir / "lib.tgf") << "x => \"QZ\" Q Z (.\n";
	auto load = [&](bool quote) {
		nonterminals<char, char32_t> nts;
		cparser::parse_options po;
		po.quote_input = quote;
		auto r = tgf<char, char32_t>::from_file_presplit(nts,
			fs::to_utf8((files.dir / "main.tgf").native()), po);
		REQUIRE_FALSE(r.has_value());
		// the random name of the folder can hold a Q or a Z
		return std::string(r.report().first_error_message());
	};
	CHECK(holds_marker(load(true)));
	const std::string hidden = load(false);
	CHECK_FALSE(holds_marker(hidden));
	CHECK(hidden.find("Syntax Error") != std::string::npos);
}

TEST_CASE("a presplit grammar load gives the option to its statements") {
	const std::string text = "start => \"ab\".\nx => \"QZ\" Q Z (.";
	auto load = [&](bool quote) {
		nonterminals<char, char32_t> nts;
		cparser::parse_options po;
		po.quote_input = quote;
		auto r = tgf<char, char32_t>::from_string_presplit(nts, text, po);
		REQUIRE_FALSE(r.has_value());
		std::ostringstream os;
		os << r.report();
		return os.str();
	};
	CHECK(holds_marker(load(true)));
	const std::string hidden = load(false);
	CHECK_FALSE(holds_marker(hidden));
	CHECK(hidden.find("Syntax Error") != std::string::npos);
}

TEST_CASE("report_parse_error reports a hidden error") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, three_words);
	cparser p(g, default_parser_options<char, char32_t>());
	cparser::parse_options po;
	po.quote_input = false;
	po.report_syntax_error = false;
	const std::string in = "abQZef";
	auto r = p.parse(in.data(), in.size(), po);
	REQUIRE_FALSE(r.found);
	CHECK(report_text(r).find("Syntax Error") == std::string::npos);
	diagnostics::report rep;
	report_parse_error<char, char32_t>(rep, r.parse_error,
		perror_t::INFO_ROOT_CAUSE, "input.txt");
	std::ostringstream os;
	os << rep;
	CHECK(os.str().find("Syntax Error at 1:3 (3)") != std::string::npos);
	CHECK_FALSE(holds_marker(os.str()));
	CHECK(rep.has_error());
}

}
