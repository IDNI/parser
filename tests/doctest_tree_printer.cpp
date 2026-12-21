// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for tree_printer: the text of a shaped tree parses to the same
// shaped tree.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "format/tgf/tgf.h"
#include "tree_printer.h"
#include "tree_spans.h"

#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>
#if (defined(__unix__) || defined(__APPLE__)) \
	&& (!defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__))
#	define TREE_PRINTER_THREADS_TEST 1
#include <pthread.h>
#endif

using namespace std;
using namespace idni;

namespace {

using P = parser<char>;
using printer = tree_printer<char, char>;
using msgs = idni::parser_strings::messages;

template <typename T = char>
struct loaded {
	nonterminals<char, T> nts;
	optional<grammar<char, T>> g;
};

// The grammar keeps a reference to its table, so the table does not move.
template <typename T = char>
unique_ptr<loaded<T>> load(const string& src, bool describe = true) {
	auto d = make_unique<loaded<T>>();
	options_repository repo;
	options_scope scope(repo);
	REQUIRE(repo.declare(grammar_option_set()).has_value());
	repo.set("describe-rules", describe);
	auto gr = tgf<char, T>::from_string(d->nts, src);
	REQUIRE(gr.has_value());
	d->g.emplace(std::move(gr).value());
	return d;
}

template <typename T = char>
string dump(tref t) {
	ostringstream os;
	if (t) parser<char, T>::tree::get(t).print(os);
	return os.str();
}

// A wide terminal type reads the text as UTF-8
template <typename T>
tref shaped(grammar<char, T>& g, const string& text) {
	typename parser<char, T>::options po{};
	if constexpr (is_same_v<T, char32_t>)
		po = default_parser_options<char, char32_t>();
	parser<char, T> p(g, po);
	auto r = p.parse(text.data(), text.size());
	REQUIRE(r.found);
	return r.get_shaped_tree2();
}

string report_text(const idni::diagnostics::report& rep) {
	ostringstream os;
	os << rep;
	return os.str();
}

bool warns(const idni::diagnostics::report& rep, string_view msg,
	const string& rule)
{
	const string s = report_text(rep);
	return s.find(string(msg)) != string::npos
		&& (rule.empty() || s.find("rule=" + rule) != string::npos);
}

// The count of the messages @p msg of the rule @p rule
size_t count(const idni::diagnostics::report& rep, string_view msg,
	const string& rule)
{
	istringstream is(report_text(rep));
	size_t n = 0;
	const string key = "rule=" + rule;
	for (string line; getline(is, line);) {
		if (line.find(string(msg)) == string::npos) continue;
		// rule=_ must not count rule=__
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

// The text of the shaped tree of @p in, which parses to the same tree and
// prints the same text again
template <typename T>
string round_trip(grammar<char, T>& g, const tree_printer<char, T>& pr,
	const string& in)
{
	using Pt = parser<char, T>;
	const tref t = shaped(g, in);
	auto text = pr.print(t);
	INFO((in + "\n" + dump<T>(t) + "\n" + report_text(text.report())));
	REQUIRE(text.has_value());
	const tref again = shaped(g, text.value());
	CAPTURE(in);
	CAPTURE(text.value());
	CAPTURE(dump<T>(t));
	CAPTURE(dump<T>(again));
	CHECK(zero_spans<Pt>(again) == zero_spans<Pt>(t));
	auto second = pr.print(again);
	REQUIRE(second.has_value());
	CHECK(second.value() == text.value());
	return text.value();
}

#ifdef PROJECT_SOURCE_DIR
// The text of the file @p path of the source tree
string source(const string& path) {
	ifstream ifs(string(PROJECT_SOURCE_DIR) + "/" + path);
	REQUIRE(ifs.is_open());
	ostringstream os;
	os << ifs.rdbuf();
	return os.str();
}
#endif

// The nest of 20000 brackets: the print must not follow the depth of the
// tree on the C++ stack
const string deep_grammar = "start => a.\na => '[' a ']' | 'x'.\n";
constexpr size_t deep = 20000;

string deep_text() {
	return string(deep, '[') + "x" + string(deep, ']');
}

#ifdef TREE_PRINTER_THREADS_TEST
struct print_job {
	const printer* pr;
	tref t;
	optional<string> text = {};
};

void* run_print(void* arg) {
	auto* job = static_cast<print_job*>(arg);
	auto text = job->pr->print(job->t);
	if (text.has_value()) job->text = text.value();
	return nullptr;
}
#endif

} // namespace

TEST_SUITE("tree_printer") {

	TEST_CASE("a trimmed terminal prints from its rule") {
		auto d = load("@use char class digit.\n"
			"@inline char classes.\n"
			"@trim _.\n"
			"@trim all terminals except children of num.\n"
			"start => '(' _ num _ ')'.\n"
			"num => digit+.\n"
			"_ => ' '*.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(round_trip(*d->g, pr.value(), "( 42 )") == "(42)");
		CHECK(round_trip(*d->g, pr.value(), "(7)") == "(7)");
	}

	TEST_CASE("a path inline prints its fixed siblings") {
		auto d = load("@use char class alpha.\n"
			"@inline char classes, q > body.\n"
			"start => q.\n"
			"q => '\"' body '\"'.\n"
			"body => alpha*.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		const tref t = shaped(*d->g, "\"ab\"");
		CAPTURE(dump(t));
		CHECK(dump(t).find("q") == string::npos);
		CHECK(round_trip(*d->g, pr.value(), "\"ab\"") == "\"ab\"");
		CHECK(round_trip(*d->g, pr.value(), "\"\"") == "\"\"");
	}

	TEST_CASE("a lost choice gives a warning and the first form") {
		auto d = load("@use char class digit.\n"
			"@inline char classes.\n"
			"@trim all terminals except children of n.\n"
			"start => op.\n"
			"op => '+' n | '-' n.\n"
			"n => digit.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(warns(pr.report(), msgs::printer_lost_choice, "op"));
		CHECK(round_trip(*d->g, pr.value(), "-1") == "+1");
		CHECK(round_trip(*d->g, pr.value(), "+2") == "+2");
	}

	TEST_CASE("a removed class terminal gives an error") {
		// the load derives a class from n => digit, and not from two digits
		for (const string body : { "digit", "digit digit" }) {
			auto d = load("@use char class digit.\n"
				"@inline char classes.\n"
				"@trim all terminals.\n"
				"start => n.\n"
				"n => " + body + ".\n");
			auto pr = printer::make(*d->g);
			REQUIRE(pr.has_value());
			const string in = body == "digit" ? "5" : "56";
			auto text = pr.value().print(shaped(*d->g, in));
			CAPTURE(body);
			CHECK(!text.has_value());
			CHECK(warns(text.report(), msgs::printer_removed_data, "n"));
		}
	}

	TEST_CASE("an optional and a repeat with no kept part") {
		auto d = load("@trim sep.\n"
			"start => a [sep] b sep*.\n"
			"a => 'a'.\n"
			"b => 'b'.\n"
			"sep => ';'.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(warns(pr.report(), msgs::printer_lost_choice, "start"));
		// the optional is present, and the repeat has its least count
		CHECK(round_trip(*d->g, pr.value(), "a;b;;") == "a;b");
		CHECK(round_trip(*d->g, pr.value(), "ab") == "a;b");
	}

	TEST_CASE("a removed rule prints the text of the enabled guard") {
		const string src = "@use char class alpha.\n"
			"@inline char classes.\n"
			"@enable comma.\n"
			"@trim SEP.\n"
			"start => x (SEP x)*.\n"
			"SEP[comma] => ','.\n"
			"SEP[tab] => '\\t'.\n"
			"x => alpha.\n";
		auto d = load(src);
		auto comma = printer::make(*d->g);
		REQUIRE(comma.has_value());
		CHECK(round_trip(*d->g, comma.value(), "a,b") == "a,b");
		const tref t = shaped(*d->g, "a,b");
		const set<string> tab{ "tab" };
		auto other = printer::make(*d->g, nullptr, nullptr, &tab);
		INFO(report_text(other.report()));
		REQUIRE(other.has_value());
		auto text = other.value().print(t);
		REQUIRE(text.has_value());
		CHECK(text.value() == "a\tb");
		d->g->set_enabled_productions(tab);
		CHECK(zero_spans<P>(shaped(*d->g, text.value()))
			== zero_spans<P>(t));
		auto own = printer::make(*d->g);
		REQUIRE(own.has_value());
		CHECK(round_trip(*d->g, own.value(), "c\td") == "c\td");
	}

	TEST_CASE("the stream overload writes the same text") {
		auto d = load("@trim sep.\nstart => a sep a.\na => 'a'.\n"
			"sep => ';'.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		ostringstream os;
		CHECK(pr.value().print(os, shaped(*d->g, "a;a")).has_value());
		CHECK(os.str() == "a;a");
	}

	TEST_CASE("the printer refuses no descriptions and no tree") {
		auto d = load("start => 'a'.\n", false);
		auto none = printer::make(*d->g);
		CHECK(!none.has_value());
		CHECK(warns(none.report(),
			msgs::projection_need_rule_descriptions, ""));
		auto e = load("start => 'a'.\n");
		auto pr = printer::make(*e->g);
		REQUIRE(pr.has_value());
		auto text = pr.value().print(nullptr);
		CHECK(!text.has_value());
		CHECK(warns(text.report(), msgs::printer_no_tree, ""));
	}

	TEST_CASE("deep_main: a deep tree prints on the main thread") {
		auto d = load(deep_grammar);
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		const string in = deep_text();
		const tref t = shaped(*d->g, in);
		auto text = pr.value().print(t);
		REQUIRE(text.has_value());
		CHECK(text.value() == in);
		CHECK(zero_spans<P>(shaped(*d->g, text.value()))
			== zero_spans<P>(t));
	}

#ifdef TREE_PRINTER_THREADS_TEST
	TEST_CASE("deep_thread: a deep tree prints with a stack of 256 KB") {
		auto d = load(deep_grammar);
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		const string in = deep_text();
		print_job job{ &pr.value(), shaped(*d->g, in) };
		pthread_attr_t attr;
		REQUIRE(pthread_attr_init(&attr) == 0);
		REQUIRE(pthread_attr_setstacksize(&attr, 256 * 1024) == 0);
		pthread_t th;
		REQUIRE(pthread_create(&th, &attr, run_print, &job) == 0);
		REQUIRE(pthread_join(th, nullptr) == 0);
		pthread_attr_destroy(&attr);
		REQUIRE(job.text.has_value());
		CHECK(*job.text == in);
	}
#endif

	TEST_CASE("blank_gap: a blank removed rule warns, and can join nodes") {
		auto d = load("@use char class alpha.\n"
			"@trim _.\n"
			"start => id _ id.\n"
			"_ => ' '*.\n"
			"id => alpha+.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(warns(pr.report(), msgs::printer_lost_choice, "_"));
		// the default text of _ is empty, so the two ids join: a limit
		const tref t = shaped(*d->g, "ab c");
		auto text = pr.value().print(t);
		REQUIRE(text.has_value());
		CHECK(text.value() == "abc");
		CHECK(zero_spans<P>(shaped(*d->g, text.value()))
			!= zero_spans<P>(t));
	}

	TEST_CASE("removed_class: a removed class part refuses only its nodes") {
		auto d = load("@use char class digit.\n"
			"@trim d.\n"
			"start => x.\n"
			"x => a | d b.\n"
			"a => \"aa\".\n"
			"b => \"bb\".\n"
			"d => digit.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(!warns(pr.report(), msgs::printer_lost_choice, "d"));
		CHECK(round_trip(*d->g, pr.value(), "aa") == "aa");
		auto text = pr.value().print(shaped(*d->g, "5bb"));
		CHECK(!text.has_value());
		CHECK(warns(text.report(), msgs::printer_removed_data, "x"));
	}

	TEST_CASE("other_forms: two alternatives of other forms lose a choice") {
		auto d = load("@trim all terminals.\n"
			"start => n '+' | n+ '-'.\n"
			"n => \"xy\".\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(warns(pr.report(), msgs::printer_lost_choice, "start"));
		CHECK(round_trip(*d->g, pr.value(), "xy-") == "xy+");
	}

	TEST_CASE("no_match: a tree with a wrong child gives an error") {
		auto d = load("start => a.\na => 'x'.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		const tref t = shaped(*d->g, "x");
		const tref y = P::tree::get(P::pnode(lit<char>('y'), { 0, 0 }),
			trefs{});
		const tref wrong = P::tree::get(P::pnode(
			P::tree::get(t).value.first, { 0, 0 }), trefs{ y });
		auto text = pr.value().print(wrong);
		CHECK(!text.has_value());
		CHECK(warns(text.report(), msgs::printer_no_match, "start"));
	}

	TEST_CASE("lost_inline: an inline of a rule inside itself") {
		auto d = load("@inline r.\nstart => r.\nr => 'a' r | 'b'.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(round_trip(*d->g, pr.value(), "b") == "b");
		auto text = pr.value().print(shaped(*d->g, "ab"));
		CHECK(!text.has_value());
		CHECK(warns(text.report(), msgs::printer_lost_inline, "start"));
	}

	TEST_CASE("ambiguity_node: a tree with an ambiguity node") {
		auto d = load("start => a.\na => 'x'.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		const tref t = shaped(*d->g, "x");
		const tref a = P::tree::get(t).first();
		const tref amb = P::tree::get(P::pnode(d->g->ambiguity_nt(),
			{ 0, 0 }), trefs{ a, a });
		const tref root = P::tree::get(P::pnode(
			P::tree::get(t).value.first, { 0, 0 }), trefs{ amb });
		auto text = pr.value().print(root);
		CHECK(!text.has_value());
		CHECK(warns(text.report(), msgs::printer_ambiguity_node, ""));
	}

	TEST_CASE("cond: a path that matches only in some trees") {
		auto d = load("@inline a > b.\nstart => a.\na => b | c.\n"
			"b => \"bb\".\nc => \"cc\".\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(dump(shaped(*d->g, "bb")).find("a(") == string::npos);
		CHECK(round_trip(*d->g, pr.value(), "bb") == "bb");
		CHECK(round_trip(*d->g, pr.value(), "cc") == "cc");
	}

	TEST_CASE("no_description: a rule with no description") {
		auto d = load("@use char class alpha.\n"
			"@inline char classes.\n"
			"@trim sep.\n"
			"start => w sep w.\n"
			"w => alpha+.\n"
			"sep => ';'.\n");
		auto descs = *d->g->descriptions();
		REQUIRE(descs.erase(d->nts.get("w")) == 1);
		auto pr = printer::make(*d->g, &descs);
		REQUIRE(pr.has_value());
		CHECK(warns(pr.report(), msgs::printer_no_description, "w"));
		CHECK(round_trip(*d->g, pr.value(), "ab;cd") == "ab;cd");
	}

	TEST_CASE("conjunction: a removed conjunction gives an error") {
		auto d = load("@trim all terminals.\n"
			"start => x.\n"
			"x => \"ab\" & ~\"cd\".\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		auto text = pr.value().print(shaped(*d->g, "ab"));
		CHECK(!text.has_value());
		CHECK(warns(text.report(), msgs::printer_removed_data, "x"));
	}

	TEST_CASE("after_alt: two alternatives that meet in the part after them") {
		auto d = load("@trim all terminals.\n"
			"start => (n '+' | n m '-') m?.\n"
			"n => \"xy\".\n"
			"m => \"zw\".\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(warns(pr.report(), msgs::printer_lost_choice, "start"));
		CHECK(round_trip(*d->g, pr.value(), "xyzw-") == "xy+zw");
	}

	TEST_CASE("two_repeats: a removed part between two repeats") {
		auto d = load("@trim all terminals.\n"
			"start => n* '+' n*.\n"
			"n => \"xy\".\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(warns(pr.report(), msgs::printer_lost_choice, "start"));
		CHECK(round_trip(*d->g, pr.value(), "xy+xy") == "xyxy+");
	}

#ifdef PROJECT_SOURCE_DIR
	TEST_CASE("json_warnings: the lost choices of json.tgf") {
		auto d = load(source("src/format/json/json.tgf"));
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		const auto& rep = pr.report();
		CHECK(count(rep, msgs::printer_lost_choice, "number") == 0);
		CHECK(count(rep, msgs::printer_lost_choice, "integral") == 0);
		CHECK(count(rep, msgs::printer_lost_choice, "_") == 1);
		CHECK(count(rep, msgs::printer_lost_choice, "__") == 1);
	}

	TEST_CASE("formats: JSON, CSV and IRI print each input of the table") {
		struct row { string file, variant; vector<string> inputs; };
		const vector<row> rows{
			{ "json/json.tgf", "standard", { "{}", "[]",
				"{ \"a\" : [ 1 , -0.5e+2 , true , false , null ] }",
				"{\"a\\\\b\":\"line\\n\\u0041\",\"\":\"\"}",
				"[[],[{}],\"\\uD834\\uDD1E\"]", " 7 " } },
			{ "json/json.tgf", "nonfinite", { "[NaN,Infinity,-Infinity]" } },
			{ "csv/csv.tgf", "rfc4180", { "", "\n", "\n\n", "a", "a\n",
				"a\n\n", "a,b\r\nc,d", ",,\r\n", "\"x\"\"y\",\r\n",
				"\"a,b\r\nc\"\r\n" } },
			{ "csv/csv.tgf", "tab", { "a\tb\n" } },
			{ "csv/csv.tgf", "lf", { "a,b\n\n" } },
			{ "csv/csv.tgf", "header", { "h1,h2\r\nv1,v2\r\n" } },
			{ "iri/iri.tgf", "", { "h://u@1.2.3.4:80/a/b?q#f",
				"http://[::1]/", "http://[v1.x]/", "rel/path?q", "//host", "",
				"mailto:a@b", "h://%41b/", "h://\u00e9/" } },
		};
		for (const auto& [file, variant, inputs] : rows) {
			INFO((file + " " + variant));
			auto d = load<char32_t>(source("src/format/" + file));
			if (!variant.empty())
				REQUIRE_FALSE(d->g->set_variant(variant).has_error());
			auto pr = tree_printer<char, char32_t>::make(*d->g);
			REQUIRE(pr.has_value());
			for (const string& in : inputs) {
				const string text = round_trip(*d->g, pr.value(), in);
				if (file == "iri/iri.tgf") CHECK(text == in);
			}
		}
	}

	TEST_CASE("formats: the fixed texts of JSON and CSV") {
		auto json = load<char32_t>(source("src/format/json/json.tgf"));
		auto jp = tree_printer<char, char32_t>::make(*json->g);
		REQUIRE(jp.has_value());
		CHECK(round_trip(*json->g, jp.value(), "{ \"a\" : [ 1 ] }")
			== "{\"a\":[1]}");
		auto csv = load<char32_t>(source("src/format/csv/csv.tgf"));
		auto cp = tree_printer<char, char32_t>::make(*csv->g);
		REQUIRE(cp.has_value());
		CHECK(round_trip(*csv->g, cp.value(), "a,b\n") == "a,b\r\n");
	}
#endif

	TEST_CASE("class_test: an inlined class takes only its own terminals") {
		auto d = load("@use char class digit, alpha.\n"
			"@inline char classes.\n"
			"@trim all terminals except children of x.\n"
			"@trim s1, s2.\n"
			"start => x.\n"
			"x => digit s1 | alpha s2.\n"
			"s1 => \"++\".\n"
			"s2 => \"--\".\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(!warns(pr.report(), msgs::printer_lost_choice, "x"));
		CHECK(round_trip(*d->g, pr.value(), "a--") == "a--");
		CHECK(round_trip(*d->g, pr.value(), "7++") == "7++");
	}

	TEST_CASE("wrapped_form: a path inline loses the text of its start") {
		auto d = load("@use char class alpha.\n"
			"@inline char classes, q > body.\n"
			"start => q.\n"
			"q => '\"' body '\"' | '\\'' body '\\''.\n"
			"body => alpha*.\n");
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(warns(pr.report(), msgs::printer_lost_choice, "q"));
		CHECK(round_trip(*d->g, pr.value(), "'ab'") == "\"ab\"");
	}

	TEST_CASE("wide_classes: the class test of a wide terminal type") {
		const string head = "@use char class digit, alpha, alnum.\n"
			"@inline char classes.\n"
			"@trim all terminals except children of x.\n"
			"@trim s1, s2.\n"
			"start => x.\n"
			"s1 => \"++\".\n"
			"s2 => \"--\".\n";
		auto apart = load<char32_t>(head + "x => digit s1 | alpha s2.\n");
		auto pa = tree_printer<char, char32_t>::make(*apart->g);
		REQUIRE(pa.has_value());
		CHECK(!warns(pa.report(), msgs::printer_lost_choice, "x"));
		CHECK(round_trip(*apart->g, pa.value(), "a--") == "a--");
		auto common = load<char32_t>(head + "x => digit s1 | alnum s2.\n");
		auto pc = tree_printer<char, char32_t>::make(*common->g);
		REQUIRE(pc.has_value());
		CHECK(count(pc.report(), msgs::printer_lost_choice, "x") == 1);
	}

	TEST_CASE("guard_class: a derived class and the guards of the printer") {
		auto d = load("@enable comma.\n"
			"@inline c.\n"
			"start => x.\n"
			"x => c c.\n"
			"c[comma] => ','.\n"
			"c[tab] => '\\t'.\n");
		const size_t c = d->nts.get("c");
		REQUIRE(grammar_inspector<char, char>(*d->g).cc_fns().is_derived(c));
		const set<string> comma{ "comma" }, tab{ "tab" };
		// a rule of the text follows the guards of the printer
		auto own = printer::make(*d->g, nullptr, nullptr, &tab);
		REQUIRE(own.has_value());
		auto text = own.value().print(shaped(*d->g, ",,"));
		CHECK(!text.has_value());
		CHECK(warns(text.report(), msgs::printer_no_match, "x"));
		// with no description, the printer tests the class of the grammar
		auto descs = *d->g->descriptions();
		REQUIRE(descs.erase(c) == 1);
		auto same = printer::make(*d->g, &descs, nullptr, &comma);
		REQUIRE(same.has_value());
		CHECK(round_trip(*d->g, same.value(), ",,") == ",,");
		auto other = printer::make(*d->g, &descs, nullptr, &tab);
		CHECK(!other.has_value());
		CHECK(warns(other.report(), msgs::printer_guard_class, "c"));
	}

#ifdef PROJECT_SOURCE_DIR
	TEST_CASE("derived_path: a path inline below a derived class") {
		auto d = load(source("tests/fixtures/ast_derived_path.tgf"));
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(round_trip(*d->g, pr.value(), "ab") == "ab");
	}
#endif

	TEST_CASE("undescribed_class: a derived class with no description") {
		auto d = load("@enable comma.\n"
			"@inline c.\n"
			"start => x.\n"
			"x => c c.\n"
			"c => d.\n"
			"d[comma] => ','.\n"
			"d[tab] => '\\t'.\n");
		auto descs = *d->g->descriptions();
		REQUIRE(descs.erase(d->nts.get("c")) == 1);
		auto pr = printer::make(*d->g, &descs);
		REQUIRE(pr.has_value());
		// the derivation of c holds the node d, so no form matches it
		auto text = pr.value().print(shaped(*d->g, ",,"));
		CHECK(!text.has_value());
		CHECK(warns(text.report(), msgs::printer_no_match, "x"));
	}

	TEST_CASE("derived_rule: a derived class that keeps a class node") {
		auto d = load("@use char class digit, any.\n"
			"@inline char classes, u.\n"
			"start => w.\n"
			"w => u*.\n"
			"u => any & ~digit.\n");
		REQUIRE(grammar_inspector<char, char>(*d->g).cc_fns()
			.is_derived(d->nts.get("u")));
		auto pr = printer::make(*d->g);
		REQUIRE(pr.has_value());
		CHECK(round_trip(*d->g, pr.value(), "ab") == "ab");
	}
}
