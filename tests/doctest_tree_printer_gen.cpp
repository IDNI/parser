// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for the printer headers of tgf gen --printer: the trees of the
// generated parsers print as with the printer of a TGF load.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "json_pg_parser_printer.generated.h"
#include "csv_pg_parser_printer.generated.h"
#include "iri_pg_parser_printer.generated.h"
#include "csv_pgc_parser_printer.generated.h"
#include "derived_path_pg_parser_printer.generated.h"
#include "threads_pg_parser_printer.generated.h"
#include "names_pg_parser_printer.generated.h"
#include "format/tgf/tgf.h"
#include "tgf/parser_gen.h"
#include "tree_printer.h"
#include "tree_spans.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace std;
using namespace idni;

namespace {

namespace ps = idni::parser_strings;

template <typename T>
struct loaded {
	nonterminals<char, T> nts;
	optional<grammar<char, T>> g;
};

string source(const string& path) {
	ifstream ifs(string(PROJECT_SOURCE_DIR) + "/" + path);
	REQUIRE(ifs.is_open());
	ostringstream os;
	os << ifs.rdbuf();
	return os.str();
}

// The grammar keeps a reference to its table, so the table does not move.
template <typename T>
unique_ptr<loaded<T>> load(const string& path) {
	auto d = make_unique<loaded<T>>();
	options_repository repo;
	options_scope scope(repo);
	REQUIRE(repo.declare(grammar_option_set()).has_value());
	repo.set("describe-rules", true);
	auto gr = tgf<char, T>::from_string(d->nts, source(path));
	REQUIRE(gr.has_value());
	d->g.emplace(std::move(gr).value());
	return d;
}

// The descriptions as text, with the name of each nonterminal, so the
// descriptions of two nonterminal tables compare
template <typename T>
void dump(ostringstream& os, const vector<rule_alternative<char, T>>& alts);

template <typename T>
void dump(ostringstream& os, const rule_element<char, T>& e) {
	os << "e" << static_cast<int>(e.f) << (e.label ? "L" : "") << "m"
		<< static_cast<int>(e.min) << "[" << e.sym.to_std_string("null")
		<< "]{";
	for (const auto& l : e.text) os << l.to_std_string("null") << ",";
	os << "}";
	dump(os, e.alts);
}

template <typename T>
void dump(ostringstream& os, const vector<rule_alternative<char, T>>& alts) {
	os << "(";
	for (const auto& a : alts) {
		os << (a.conjunction ? "&" : "") << "<" << a.guard << ">";
		for (const auto& e : a.elements) dump(os, e), os << " ";
		os << "|";
	}
	os << ")";
}

template <typename T>
string dump(const rule_descriptions<char, T>& ds,
	const nonterminals<char, T>& nts)
{
	ostringstream os;
	for (const auto& [id, d] : ds) {
		os << nts.get(id) << " => " << d.head.to_std_string() << " ";
		dump(os, d.alts);
		os << "\n";
	}
	return os.str();
}

template <typename T>
tref shaped(grammar<char, T>& g, const string& text) {
	parser<char, T> p(g, default_parser_options<char, T>());
	auto r = p.parse(text.data(), text.size());
	REQUIRE(r.found);
	return r.get_shaped_tree2();
}

template <typename Parser, typename G>
tref shaped_gen(const G& g, const string& text) {
	Parser p(g);
	auto r = p.parse(text.data(), text.size());
	REQUIRE(r.found);
	return r.get_shaped_tree2();
}

string report_text(const idni::diagnostics::report& rep) {
	ostringstream os;
	os << rep;
	return os.str();
}

size_t count(const idni::diagnostics::report& rep, string_view msg,
	const string& rule)
{
	istringstream is(report_text(rep));
	size_t n = 0;
	const string key = "rule=" + rule;
	for (string line; getline(is, line);) {
		if (line.find(string(msg)) == string::npos) continue;
		for (size_t at = line.find(key); at != string::npos;
			at = line.find(key, at + 1))
		{
			const size_t end = at + key.size();
			if (end == line.size() || line[end] == ')' || line[end] == ' ')
			{
				++n;
				break;
			}
		}
	}
	return n;
}

// NS is the namespace of the generated parser, empty or with a trailing ::
#define PRINTER_GRAMMAR(G, NS, P, T_, FILE)                                  \
struct G {                                                                   \
	using parser_t = NS P;                                               \
	using T = T_;                                                        \
	static constexpr const char* file = FILE;                            \
	static auto grammar_of() { return NS P##_data::make_grammar(); }     \
	static auto descriptions() {                                         \
		return NS P##_printer::make_descriptions();                  \
	}                                                                    \
	static const auto& own() { return NS P##_printer::printer(); }       \
	static auto print(tref t) { return NS P##_printer::print(t); }       \
	static const auto& nts() { return NS P##_data::nts(); }              \
};

PRINTER_GRAMMAR(json_g, , json_pg_parser, char32_t,
	"src/format/json/json.tgf")
PRINTER_GRAMMAR(csv_g, , csv_pg_parser, char32_t, "src/format/csv/csv.tgf")
PRINTER_GRAMMAR(iri_g, , iri_pg_parser, char32_t, "src/format/iri/iri.tgf")
PRINTER_GRAMMAR(csvc_g, , csv_pgc_parser, char32_t, "src/format/csv/csv.tgf")
PRINTER_GRAMMAR(path_g, , derived_path_pg_parser, char,
	"tests/fixtures/ast_derived_path.tgf")
PRINTER_GRAMMAR(threads_g, , threads_pg_parser, char,
	"tests/fixtures/ast_derived_path.tgf")
PRINTER_GRAMMAR(names_g, names::, names_pg_parser, char,
	"tests/fixtures/ast_names.tgf")

// The texts of @p inputs with the descriptions of the header. Each text parses
// to the same tree and equals the text of the printer of a TGF load. With
// @p own, the printer of the header gives the same text.
template <typename G>
vector<string> rows(const string& variant, const vector<string>& inputs,
	bool own)
{
	using T = typename G::T;
	using Pt = parser<char, T>;
	INFO((string(G::file) + " " + variant));
	auto g = G::grammar_of();
	auto lib = load<T>(G::file);
	if (!variant.empty()) {
		REQUIRE_FALSE(g->set_variant(variant).has_error());
		REQUIRE_FALSE(lib->g->set_variant(variant).has_error());
	}
	const auto descs = G::descriptions();
	auto pr = tree_printer<char, T>::make(*g, &descs);
	REQUIRE(pr.has_value());
	auto lp = tree_printer<char, T>::make(*lib->g);
	REQUIRE(lp.has_value());
	vector<string> texts;
	for (const string& in : inputs) {
		CAPTURE(in);
		const tref t = shaped_gen<typename G::parser_t>(g, in);
		auto text = pr.value().print(t);
		INFO(report_text(text.report()));
		REQUIRE(text.has_value());
		CAPTURE(text.value());
		const tref again = shaped_gen<typename G::parser_t>(g, text.value());
		CHECK(zero_spans<Pt>(again) == zero_spans<Pt>(t));
		auto second = pr.value().print(again);
		REQUIRE(second.has_value());
		CHECK(second.value() == text.value());
		auto lt = lp.value().print(shaped(*lib->g, in));
		REQUIRE(lt.has_value());
		CHECK(lt.value() == text.value());
		if (own) {
			auto o = G::print(t);
			REQUIRE(o.has_value());
			CHECK(o.value() == text.value());
		}
		texts.push_back(text.value());
	}
	return texts;
}

parser_gen_options gen_options(const string& name) {
	parser_gen_options o;
	// the temporary folder of macOS and Windows ends with a separator
	o.output_dir = (filesystem::temp_directory_path() / "").string();
	o.name = name;
	o.printer = true;
	return o;
}

} // namespace

TEST_SUITE("tree_printer_gen") {

	TEST_CASE("the descriptions of the header equal the descriptions of a load") {
		auto check = [](auto tag) {
			using G = decltype(tag);
			auto lib = load<typename G::T>(G::file);
			CAPTURE(G::file);
			CHECK(dump(G::descriptions(), G::nts())
				== dump(*lib->g->descriptions(), lib->nts));
		};
		check(json_g{});
		check(csv_g{});
		check(iri_g{});
		check(csvc_g{});
		check(path_g{});
		check(threads_g{});
		check(names_g{});
	}

	TEST_CASE("formats: JSON, CSV and IRI print each input of the table") {
		rows<json_g>("standard", { "{}", "[]",
			"{ \"a\" : [ 1 , -0.5e+2 , true , false , null ] }",
			"{\"a\\\\b\":\"line\\n\\u0041\",\"\":\"\"}",
			"[[],[{}],\"\\uD834\\uDD1E\"]", " 7 " }, true);
		rows<json_g>("nonfinite", { "[NaN,Infinity,-Infinity]" }, false);
		const vector<string> csv{ "", "\n", "\n\n", "a", "a\n", "a\n\n",
			"a,b\r\nc,d", ",,\r\n", "\"x\"\"y\",\r\n", "\"a,b\r\nc\"\r\n" };
		rows<csv_g>("rfc4180", csv, true);
		rows<csvc_g>("rfc4180", csv, true);
		rows<csv_g>("tab", { "a\tb\n" }, false);
		rows<csv_g>("lf", { "a,b\n\n" }, false);
		rows<csv_g>("header", { "h1,h2\r\nv1,v2\r\n" }, false);
		const vector<string> iri{ "h://u@1.2.3.4:80/a/b?q#f",
			"http://[::1]/", "http://[v1.x]/", "rel/path?q", "//host", "",
			"mailto:a@b", "h://%41b/", "h://\u00e9/" };
		CHECK(rows<iri_g>("", iri, true) == iri);
	}

	TEST_CASE("formats: the fixed texts of JSON and CSV") {
		CHECK(rows<json_g>("", { "{ \"a\" : [ 1 ] }" }, true)
			== vector<string>{ "{\"a\":[1]}" });
		CHECK(rows<csv_g>("", { "a,b\n" }, true)
			== vector<string>{ "a,b\r\n" });
	}

	TEST_CASE("derived_path: a path inline below a derived class") {
		CHECK(rows<path_g>("", { "ab" }, true) == vector<string>{ "ab" });
	}

	TEST_CASE("json_warnings: the printer of the header has the warnings") {
		const auto& pr = json_g::own();
		REQUIRE(pr.has_value());
		const auto& rep = pr.report();
		CHECK(count(rep, ps::messages::printer_lost_choice, "number") == 0);
		CHECK(count(rep, ps::messages::printer_lost_choice, "_") == 1);
		CHECK(count(rep, ps::messages::printer_lost_choice, "__") == 1);
	}

	// No other case uses threads_pg_parser, so both threads make the first
	// call of printer()
	TEST_CASE("two threads get the one printer of the header") {
		const tref t = shaped_gen<threads_g::parser_t>(
			threads_g::grammar_of(), "ab");
		struct job {
			optional<string> text = {};
			const void* printer = nullptr;
		};
		job a, b;
		auto run = [t](job& j) {
			auto text = threads_g::print(t);
			if (text.has_value()) j.text = text.value();
			j.printer = &threads_g::own();
		};
		thread ta(run, std::ref(a));
		thread tb(run, std::ref(b));
		ta.join();
		tb.join();
		REQUIRE(a.text.has_value());
		REQUIRE(b.text.has_value());
		CHECK(*a.text == "ab");
		CHECK(*b.text == "ab");
		CHECK(a.printer != nullptr);
		CHECK(a.printer == b.printer);
	}

	TEST_CASE("names: a header in a namespace with names of C++ keywords") {
		CHECK(rows<names_g>("", { "crsstnav" }, true)
			== vector<string>{ "crsstnav" });
	}

	TEST_CASE("a grammar made in C++ code gives an error and no file") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> p;
		p(start, prods<char>(string("a")));
		grammar<char> g(nts, p, start, {});
		const auto o = gen_options("pg_cxx_parser");
		const string header = o.output_dir + "pg_cxx_parser.generated.h";
		const string printer = o.output_dir
			+ "pg_cxx_parser_printer.generated.h";
		filesystem::remove(header);
		filesystem::remove(printer);
		auto r = generate_parser_cpp<char>("pg_cxx.tgf", g, o);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== ps::messages::printer_need_rule_descriptions);
		CHECK_FALSE(filesystem::exists(header));
		CHECK_FALSE(filesystem::exists(printer));
	}

	TEST_CASE("the files come in their order") {
		for (bool header_only : { true, false }) {
			CAPTURE(header_only);
			options_repository repo;
			options_scope scope(repo);
			REQUIRE(repo.declare(grammar_option_set()).has_value());
			auto o = gen_options("pg_order_parser");
			o.builders = true;
			o.ast = true;
			o.header_only = header_only;
			auto r = generate_parser_cpp_from_string<char>("pg_order.tgf",
				string("start => a 'b'. a => 'a'."), o);
			REQUIRE(r.has_value());
			const string d = o.output_dir + "pg_order_parser";
			vector<string> want{ d + ".generated.h",
				d + "_builders.generated.h", d + "_ast.generated.h",
				d + "_printer.generated.h" };
			if (!header_only) want.push_back(d + ".generated.cpp");
			CHECK(r.value() == want);
			// the load option gets its old value back
			CHECK_FALSE(repo.get<bool>("describe-rules"));
			for (const auto& f : r.value()) filesystem::remove(f);
		}
	}
}
