// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "first_sets_testing.h"
#include "format/tgf.test/tgf_test.h"

#include <cstdlib>
#include <filesystem>
#include <map>
#include <sstream>

using namespace idni;
using namespace idni::testing;

namespace {

template <typename T = char>
void check_inputs(grammar<char, T>& g, const std::vector<std::string>& inputs) {
	for (bool derived : { false, true }) {
		g.derive_char_classes(derived);
		for (auto path : { parse_tree_path::bintree_path,
			parse_tree_path::forest_path })
		for (bool gc : { false, true }) {
			auto o = default_parser_options<char, T>();
			o.parse_opts.tree_path = path;
			o.parse_opts.enable_gc = gc;
			first_sets_parser<char, T> p(g, o);
			for (const auto& input : inputs) {
				INFO(input);
				p.parse(input.data(), input.size());
			}
		}
	}
}

size_t predictions(const idni::parser<char>::result& r) {
	std::ostringstream os;
	r.report().print(os, term::colors(false));
	std::string text = os.str(), key = "predict inserts:";
	size_t at = text.find(key), count = 0;
	if (at != std::string::npos) {
		std::istringstream input(text.substr(at + key.size()));
		input >> count;
	}
	return count;
}

} // namespace

TEST_CASE("first sets preserve conjunctions, empty prefixes and lookarounds") {
	const std::vector<std::pair<std::string, std::vector<std::string>>> rows = {
		{ "start => x. x => 'a' 'b' | 'b' 'c'.",
			{ "ab", "bc", "ac", "", "a" } },
		{ "start => r 'b'. r => null | r 'a'.",
			{ "b", "ab", "aab", "a", "bb", "" } },
		{ "start => r. r => \"ab\" & \"cd\".",
			{ "az", "ab", "cd", "", "x" } },
		{ "start => r. r => x & ~n. x => \"ab\" | \"ac\". n => \"ac\".",
			{ "ab", "ac", "ax", "", "a" } },
		{ "start => x. x => >'a' 'a' 'b' | !>'a' 'b' 'c'.",
			{ "ab", "bc", "ax", "bx", "", "a" } },
		{ "start => 'a' x 'b'. x => <'a' | <!'a'.",
			{ "ab", "aab", "bb", "a", "" } },
		{ "start => e 'b'. e => r & z. r => x !>'c'. x => null. z => null.",
			{ "b", "cb", "", "bb" } },
		{ "@use char class eof. start => x. x => eof 'a' | 'a' eof.",
			{ "a", "aa", "", "b" } },
		{ "@use char class digit. start => x. x => digit 'x' | 'a' 'b'.",
			{ "1x", "ab", "1a", "ax", "", "1" } }
	};
	for (const auto& [source, inputs] : rows) {
		INFO(source);
		nonterminals<char> nts;
		auto loaded = tgf<char>::from_string(nts, source);
		REQUIRE(loaded.has_value());
		auto g = std::move(loaded).value();
		check_inputs(g, inputs);
	}
}

TEST_CASE("first sets update with guards and variants") {
	nonterminals<char> nts;
	auto loaded = tgf<char>::from_string(nts,
		"@variants first: a; second: b. "
		"start => x. x[a] => \"ax\". x[b] => \"by\".");
	REQUIRE(loaded.has_value());
	auto g = std::move(loaded).value();
	for (const std::string variant : { "first", "second", "first" }) {
		REQUIRE_FALSE(g.set_variant(variant).has_error());
		check_inputs(g, { "ax", "by", "az", "bz", "", "a", "b" });
	}
}

TEST_CASE("dynamic rules stay unknown when their host values change") {
	nonterminals<char> nts;
	auto start = nts("start"), group = nts("group"), word = nts("word");
	prods<char> ps;
	ps(start, group), ps(group, word);
	grammar<char>::options go;
	go.dynamic["word"] = { "aa", "bb" };
	grammar<char> g(nts, ps, start, {}, go);
	check_inputs(g, { "aa", "bb", "cc", "", "a" });
	REQUIRE_FALSE(g.add_dynamic("word", { "cc" }).has_error());
	check_inputs(g, { "aa", "bb", "cc", "dd", "", "c" });
}

TEST_CASE("a new dynamic head invalidates a cached empty first set") {
	for (bool enabled : { false, true }) {
		nonterminals<char> nts;
		auto start = nts("start"), group = nts("group"), word = nts("word");
		prods<char> ps;
		ps(start, group), ps(group, word);
		grammar<char> g(nts, ps, start, {});
		REQUIRE(g.add_dynamic_production_from(word, "aa").has_value());
		idni::parser<char> p(g);
		CHECK(p.parse("aa", 2, { .first_sets = enabled }).found);
	}
}

TEST_CASE("first sets preserve Unicode inside and outside the table") {
	nonterminals<char, char32_t> nts;
	auto loaded = tgf<char, char32_t>::from_string(nts,
		"@use char class unicode_alpha. start => x. "
		"x => '\\u00E9' 'a' | '\\u03B1' 'b' | '\\u4E2D' 'c' "
		"| unicode_alpha 'd'.");
	REQUIRE(loaded.has_value());
	auto g = std::move(loaded).value();
	check_inputs(g, { "éa", "αb", "中c", "αd", "éx", "αx", "中x", "", "a" });
	nonterminals<char, char32_t> class_nts;
	auto class_loaded = tgf<char, char32_t>::from_string(class_nts,
		"@use char class unicode_alpha. start => x. x => unicode_alpha 'd'.");
	REQUIRE(class_loaded.has_value());
	auto class_g = std::move(class_loaded).value();
	check_inputs(class_g, { "αd", "中d", "éd", "αx", "1d", "" });
}

TEST_CASE("first sets keep a byte NUL and a byte FF distinct from empty") {
	nonterminals<char> nts;
	auto start = nts("start"), x = nts("x");
	prods<char> ps;
	ps(start, x);
	ps(x, prods<char>(std::string{ '\0', 'a' })
		| prods<char>(std::string{ static_cast<char>(0xFF), 'b' }));
	grammar<char> g(nts, ps, start, {});
	check_inputs(g, { std::string{ '\0', 'a' },
		std::string{ static_cast<char>(0xFF), 'b' },
		std::string{ '\0', 'b' }, "", "a" });
}

TEST_CASE("first-set error replay works without a seekable stream") {
	struct stream_buffer : std::stringbuf {
		using std::stringbuf::stringbuf;
		pos_type seekoff(off_type, std::ios_base::seekdir,
			std::ios_base::openmode) override { return pos_type(-1); }
		pos_type seekpos(pos_type, std::ios_base::openmode) override {
			return pos_type(-1);
		}
	};
	nonterminals<char> nts;
	auto loaded = tgf<char>::from_string(nts,
		"start => x. x => \"ab\" & \"cd\".");
	REQUIRE(loaded.has_value());
	auto g = std::move(loaded).value();
	std::optional<parse_snapshot> first;
	for (bool enabled : { false, true }) {
		stream_buffer buffer("az");
		std::istream input(&buffer);
		idni::parser<char> p(g);
		auto r = p.parse(input, { .first_sets = enabled });
		CHECK_FALSE(r.found);
		auto s = snapshot<char, char>(r);
		if (first) CHECK(s == *first);
		else first = s;
	}
}

TEST_CASE("the first-set option binds to the option repository") {
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	auto start = nts("start");
	prods<char> ps;
	ps(start, prods<char>("a"));
	grammar<char> g(nts, ps, start, {});
	idni::parser<char> p(g);
	REQUIRE_FALSE(p.bind_options().has_error());
	REQUIRE_FALSE(repo.set("first-sets", option_value(false)).has_error());
	CHECK(p.parse("a", 1).found);
	REQUIRE_FALSE(repo.set("first-sets", option_value(true)).has_error());
	CHECK(p.parse("a", 1).found);
}

TEST_CASE("the first-set option reduces prediction inserts") {
#ifdef TAU_PARSER_MEASURE_COUNTERS
	nonterminals<char> nts;
	auto loaded = tgf<char>::from_string(nts,
		"start => x. x => a | b | c. a => \"ax\". b => \"by\". c => \"cz\".");
	REQUIRE(loaded.has_value());
	auto g = std::move(loaded).value();
	g.derive_char_classes(false);
	idni::parser<char> p(g);
	// This check compares the predictions of the item engine, not DFA scans.
	auto off = p.parse("ax", 2, { .measure_counters = true,
		.first_sets = false, .regular_scan = false, .lr0_states = false });
	auto on = p.parse("ax", 2, { .measure_counters = true,
		.first_sets = true, .regular_scan = false, .lr0_states = false });
	REQUIRE(off.found);
	REQUIRE(on.found);
	CHECK(predictions(on) < predictions(off));
	std::cout << "predict inserts: off=" << predictions(off)
		<< " on=" << predictions(on) << '\n';
#endif
}

#ifdef PROJECT_SOURCE_DIR
TEST_CASE("first sets preserve every grammar test row and its trees") {
	struct suite {
		std::string grammar, tests, variant;
	};
	const std::vector<suite> suites = {
		{ "src/format/tgf.test/tgf.test.tgf", "tests/tgf.test.tgf.test", "" },
		{ "src/format/treemr/treemr.tgf", "src/format/treemr/treemr.tgf.test", "" },
		{ "tests/fixtures/ambig_bc.tgf", "tests/ambig_bc.tgf.test", "" },
		{ "tests/fixtures/conj.tgf", "tests/conj.tgf.test", "" },
		{ "tests/fixtures/range.tgf", "tests/range.tgf.test", "" },
		{ "tests/fixtures/lookahead.tgf", "tests/lookahead.tgf.test", "" },
		{ "src/format/csv/csv.tgf", "tests/format/csv/csv.tgf.test", "" },
		{ "src/format/csv/csv.tgf", "tests/format/csv/csv-tab.tgf.test", "tab" },
		{ "src/format/csv/csv.tgf", "tests/format/csv/csv-lf.tgf.test", "lf" },
		{ "src/format/csv/csv.tgf", "tests/format/csv/csv-tab-lf.tgf.test", "tab_lf" },
		{ "src/format/csv/csv.tgf", "tests/format/csv/csv-header.tgf.test", "header" },
		{ "src/format/json/json.tgf", "tests/format/json/json.tgf.test", "" },
		{ "src/format/json/json.tgf", "tests/format/json/json-nonfinite.tgf.test", "nonfinite" }
	};
	for (const auto& s : suites) {
		INFO(s.tests);
		nonterminals<char, char32_t> nts;
		auto loaded = tgf<char, char32_t>::from_file(nts,
			std::string(PROJECT_SOURCE_DIR) + "/" + s.grammar);
		REQUIRE(loaded.has_value());
		auto g = std::move(loaded).value();
		if (!s.variant.empty()) REQUIRE_FALSE(g.set_variant(s.variant).has_error());
		first_sets_parser<char, char32_t> p(g,
			default_parser_options<char, char32_t>());
		std::vector<tgf_test<char, char32_t>::case_result> cases;
		auto result = tgf_test<char, char32_t>::run_from_file(p,
			std::string(PROJECT_SOURCE_DIR) + "/" + s.tests, &cases);
		CHECK(result.failed == 0);
		CHECK(result.passed > 0);
	}
}

TEST_CASE("first sets preserve the cpp grammar rows and their trees") {
	const char* path = std::getenv("TAU_TEST_CPP_GRAMMAR");
	if (!path) return;
	nonterminals<char, char32_t> nts;
	auto loaded = tgf<char, char32_t>::from_file(nts, path);
	REQUIRE(loaded.has_value());
	auto g = std::move(loaded).value();
	const std::map<std::string, std::vector<std::string>> hosts = {
		{ "host_typedef_name", { "T" } }, { "host_class_name", { "S", "string" } },
		{ "host_enum_name", { "E" } }, { "host_class_template_name", { "vector" } },
		{ "host_alias_template_name", { "A" } }, { "host_concept_name", { "C" } },
		{ "namespace_name", { "std" } }
	};
	for (const auto& [name, values] : hosts)
		REQUIRE_FALSE(g.add_dynamic(name, values).has_error());
	first_sets_parser<char, char32_t> p(g,
		default_parser_options<char, char32_t>());
	size_t rows = 0;
	for (const std::string variant : { "cpp11", "cpp14", "cpp17", "cpp20", "cpp23", "cpp26" })
	for (const std::string& file : { variant, std::string("pp"),
		std::string("preprocessed"), std::string("phase3") }) {
		std::string selected = file == "preprocessed" || file == "phase3"
			? file + "_" + variant : variant;
		REQUIRE_FALSE(g.set_variant(selected).has_error());
		std::vector<tgf_test<char, char32_t>::case_result> cases;
		auto result = tgf_test<char, char32_t>::run_from_file(p,
			(std::filesystem::path(path).parent_path() / "tests"
				/ (file + ".tgf.test")).string(), &cases);
		INFO(selected);
		CHECK(result.failed == 0);
		rows += result.passed;
	}
	std::cout << "cpp grammar parity rows: " << rows << '\n';
	CHECK(rows > 0);
}
#endif

namespace {

// The prediction index gives the parse of the full first-set check.
template <typename T = char>
void check_index(grammar<char, T>& g, const std::vector<std::string>& inputs)
{
	for (bool gc : { false, true }) {
		idni::parser<char, T> p(g);
		for (const auto& input : inputs) {
			INFO(input);
			INFO(gc);
			auto full = p.parse(input.data(), input.size(),
				{ .enable_gc = gc, .predict_index = false });
			auto expected = snapshot<char, T>(full);
			auto indexed = p.parse(input.data(), input.size(),
				{ .enable_gc = gc, .predict_index = true });
			CHECK(snapshot<char, T>(indexed) == expected);
		}
	}
}

} // namespace

TEST_CASE("the prediction index keeps lookaheads, negations and conjunctions") {
	const std::vector<std::pair<std::string, std::vector<std::string>>> rows = {
		{ "start => x. x => >'a' 'a' 'b' | !>'a' 'b' 'c'.",
			{ "ab", "bc", "ax", "bx", "", "a" } },
		{ "start => 'a' x 'b'. x => <'a' | <!'a'.",
			{ "ab", "aab", "bb", "a", "" } },
		{ "start => e 'b'. e => r & z. r => x !>'c'. x => null. z => null.",
			{ "b", "cb", "", "bb" } },
		{ "start => r. r => x & ~n. x => \"ab\" | \"ac\". n => \"ac\".",
			{ "ab", "ac", "ax", "", "a" } },
		{ "start => r. r => \"ab\" & \"cd\" | \"ab\" & x. x => 'a' 'b'.",
			{ "ab", "cd", "az", "", "a" } },
		{ "start => s+. s => w | ' '. w => x & ~k | k. "
			"x => 'a'+. k => \"aa\".", { "a", "aa", "a aa aaa", " ", "" } },
		{ "@use char class eof. start => x. x => eof 'a' | 'a' eof.",
			{ "a", "aa", "", "b" } },
		{ "@use char class digit, alpha. start => x+. "
			"x => digit 'x' | alpha 'b' | 'a' 'c'.",
			{ "1x", "ab", "acab1x", "1a", "ax", "", "1" } }
	};
	for (const auto& [source, inputs] : rows) {
		INFO(source);
		nonterminals<char> nts;
		auto loaded = tgf<char>::from_string(nts, source);
		REQUIRE(loaded.has_value());
		auto g = std::move(loaded).value();
		for (bool derived : { false, true }) {
			g.derive_char_classes(derived);
			check_index(g, inputs);
		}
	}
}

TEST_CASE("the prediction index keeps characters above 255") {
	nonterminals<char, char32_t> nts;
	auto loaded = tgf<char, char32_t>::from_string(nts,
		"@use char class unicode_alpha. start => x+. "
		"x => '\\u00E9' 'a' | '\\u03B1' 'b' | '\\u4E2D' 'c' "
		"| unicode_alpha 'd' | >'\\u03B1' unicode_alpha 'e'.");
	REQUIRE(loaded.has_value());
	auto g = std::move(loaded).value();
	check_index(g, { "éa", "αb", "中c", "αd", "αe", "éxαb", "éa中cαe",
		"éx", "αx", "", "a" });
}
