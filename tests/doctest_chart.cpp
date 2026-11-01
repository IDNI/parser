// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "first_sets_testing.h"

#include <string>
#include <vector>

using namespace idni;
using namespace idni::testing;

namespace {

using item = idni::parser<char>::item;

grammar<char> load(nonterminals<char>& nts, const std::string& src) {
	auto loaded = tgf<char>::from_string(nts, src);
	REQUIRE(loaded.has_value());
	auto g = std::move(loaded).value();
	g.derive_char_classes(false);
	return g;
}

// The chart at the end of the recognition and the result of one parse.
struct chart_run {
	bool packed = false;
	std::vector<std::vector<item>> sets;
	parse_snapshot snap;
	std::string error;
};

chart_run run(grammar<char>& g, const std::string& in,
	idni::parser<char>::options o = {},
	idni::parser<char>::parse_options po = {})
{
	chart_run cr;
	// the suite reads the chart of the item engine
	po.lr0_states = false;
	po.on_recognition_end = [&cr, &in](const idni::parser<char>& p) {
		cr.packed = p.packs_chart();
		for (size_t n = 0; n <= in.size(); ++n)
			cr.sets.push_back(p.chart_set(n));
	};
	idni::parser<char> p(g, o);
	auto r = p.parse(in.data(), in.size(), po);
	cr.snap = snapshot<char, char>(r);
	if (!r.found) cr.error = r.parse_error.to_str(
		idni::parser<char>::error::INFO_ROOT_CAUSE);
	return cr;
}

bool completed(const grammar<char>& g, const item& i) {
	return g.len(i.prod, i.con) == i.dot;
}

const std::vector<parse_tree_path> paths = { parse_tree_path::bintree_path,
	parse_tree_path::forest_path };

} // namespace

TEST_CASE("a closed set keeps only its completed items, by head and start") {
	nonterminals<char> nts;
	auto g = load(nts, "start => a b. a => 'x' 'y'. b => 'z'.");
	for (auto tp : paths) for (bool gc : { false, true }) {
		auto cr = run(g, "xyz", {}, { .tree_path = tp, .enable_gc = gc });
		REQUIRE(cr.packed);
		REQUIRE(cr.snap.found);
		REQUIRE(cr.sets.size() == 4);
		// the sets 0 and 1 have no completed item
		CHECK(cr.sets[0].empty());
		CHECK(cr.sets[1].empty());
		CHECK(cr.sets[2].size() == 1);
		CHECK(cr.sets[3].size() == 2);
		for (const auto& set : cr.sets) {
			for (const item& i : set) CHECK(completed(g, i));
			CHECK(std::is_sorted(set.begin(), set.end(),
				[&g](const item& a, const item& b) {
					return std::pair(g(a.prod).n(), a.from)
						< std::pair(g(b.prod).n(), b.from);
				}));
		}
	}
}

TEST_CASE("a run with first sets off keeps the incomplete items") {
	nonterminals<char> nts;
	auto g = load(nts, "start => a b. a => 'x' 'y'. b => 'z'.");
	// Earley supplies the interior items that this chart check needs.
	auto packed = run(g, "xyz", {}, { .regular_scan = false });
	auto full = run(g, "xyz", {}, { .first_sets = false,
		.regular_scan = false });
	CHECK_FALSE(full.packed);
	REQUIRE(full.sets[1].size() == 1);
	CHECK_FALSE(completed(g, full.sets[1][0]));
	CHECK(full.snap == packed.snap);
}

TEST_CASE("a failed parse reports its error from a full chart") {
	nonterminals<char> nts;
	auto g = load(nts, "start => a b. a => 'x' 'y'. b => 'z' | 'w'.");
	for (auto tp : paths) for (bool gc : { false, true }) {
		auto packed = run(g, "xyq", {}, { .tree_path = tp,
			.enable_gc = gc });
		auto full = run(g, "xyq", {}, { .tree_path = tp,
			.enable_gc = gc, .first_sets = false });
		CHECK_FALSE(packed.snap.found);
		// the report reads the chart of the replay without first sets
		CHECK_FALSE(packed.packed);
		CHECK(packed.snap.loc == 2);
		CHECK(packed.snap.expected.size() == 2);
		CHECK(packed.snap == full.snap);
		CHECK(packed.error == full.error);
	}
}

TEST_CASE("binarization keeps the full chart") {
	nonterminals<char> nts;
	auto g = load(nts, "start => a b 'c' 'd'. a => 'x' 'y'. b => 'z'.");
	idni::parser<char>::options bin;
	bin.binarize = true;
	for (auto tp : paths) for (bool gc : { false, true }) {
		auto with = run(g, "xyzcd", bin, { .tree_path = tp,
			.enable_gc = gc });
		auto without = run(g, "xyzcd", {}, { .tree_path = tp,
			.enable_gc = gc });
		CHECK_FALSE(with.packed);
		CHECK(without.packed);
		REQUIRE(with.snap.found);
		CHECK(with.snap.shaped == without.snap.shaped);
	}
}

TEST_CASE("a grow hook keeps the full chart") {
	nonterminals<char> nts;
	auto g = load(nts, "start => a b. a => 'x' 'y'. b => 'z'.");
	idni::parser<char>::options o;
	o.dynamic_grow_nts = { { g.nt("start").n(), g.nt("a").n() } };
	o.on_dynamic_grow = [](idni::parser<char>::input&, size_t, size_t,
		size_t) {};
	auto hook = run(g, "xyz", o);
	auto plain = run(g, "xyz");
	CHECK_FALSE(hook.packed);
	CHECK(plain.packed);
	CHECK(hook.snap == plain.snap);
}

TEST_CASE("a packed and a full chart give the same results") {
	const std::vector<std::pair<std::string, std::vector<std::string>>> rows = {
		{ "start => r 'b'. r => null | r 'a'.", { "b", "aab", "bb", "" } },
		{ "start => r. r => \"ab\" & \"cd\".", { "ab", "az", "" } },
		{ "start => r. r => x & ~n. x => \"ab\" | \"ac\". n => \"ac\".",
			{ "ab", "ac", "ax" } },
		{ "@ambiguous e.\nstart => e. e => e '+' e | 'n'.",
			{ "n+n+n", "n+n+n+n", "n+" } },
		{ "start => e. e => e '+' e | 'n'.", { "n+n+n+n", "n+n" } },
		{ "start => x 'b'. x => >'a' 'a' | 'c'.", { "ab", "cb", "ac" } }
	};
	for (const auto& [source, inputs] : rows) {
		INFO(source);
		nonterminals<char> nts;
		auto g = load(nts, source);
		for (auto tp : paths) for (bool gc : { false, true })
		for (size_t lag : { 0u, 1u }) for (const auto& in : inputs) {
			INFO(in);
			auto packed = run(g, in, {}, { .tree_path = tp,
				.enable_gc = gc, .gc_lag = lag });
			auto full = run(g, in, {}, { .tree_path = tp,
				.enable_gc = gc, .gc_lag = lag, .first_sets = false });
			CHECK(packed.snap == full.snap);
			CHECK(packed.error == full.error);
			if (packed.snap.found) CHECK(packed.packed);
		}
	}
}

TEST_CASE("a packed chart finds a start that is not the grammar start") {
	nonterminals<char> nts;
	auto g = load(nts, "start => a b. a => 'x' 'y'. b => 'z'.");
	const size_t a = g.nt("a").n();
	auto packed = run(g, "xy", {}, { .start = a });
	auto full = run(g, "xy", {}, { .start = a, .first_sets = false });
	CHECK(packed.packed);
	CHECK(packed.snap.found);
	CHECK(packed.snap == full.snap);
}

TEST_CASE("a completion reads the waiters of its head at a closed position") {
	nonterminals<char> nts;
	// start waits for a, b and c at position 0, which closes before
	// they complete
	auto g = load(nts, "start => a 'x' | b 'y' | c 'z'.\n"
		"a => 'q' 'q'. b => 'q' 'q'. c => 'q' 'q' | 'q' 'q' 'q'.");
	const std::vector<std::pair<std::string, std::string>> rows = {
		{ "qqx", "a" }, { "qqy", "b" }, { "qqz", "c" }, { "qqqz", "c" } };
	for (const auto& [in, head] : rows) for (auto tp : paths)
	for (bool gc : { false, true }) for (size_t lag : { 0u, 1u }) {
		INFO(in);
		auto cr = run(g, in, {}, { .tree_path = tp, .enable_gc = gc,
			.gc_lag = lag });
		REQUIRE(cr.snap.found);
		size_t heads = 0;
		for (const tree_entry& e : cr.snap.raw)
			if (e.is_nt && e.literal != "start") {
				CHECK(e.literal == head);
				CHECK(e.span == std::array<size_t, 2>{ 0,
					in.size() - 1 });
				++heads;
			}
		CHECK(heads == 1);
	}
	auto bad = run(g, "qqw", {}, { .enable_gc = true });
	CHECK_FALSE(bad.snap.found);
	CHECK(bad.snap.loc == 2);
	// 'x', 'y', 'z' and the third 'q' of c
	CHECK(bad.snap.expected.size() == 4);
}
