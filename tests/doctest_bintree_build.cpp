// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"

#include <cstdint>
#include <string>

using namespace idni;

namespace {

grammar<char> load(nonterminals<char>& nts, const std::string& src) {
	auto loaded = tgf<char>::from_string(nts, src);
	REQUIRE(loaded.has_value());
	return std::move(loaded).value();
}

struct built_tree {
	bool found = false;
	size_t trees = 0;
	std::string printed;
	size_t get_hits = 0;
};

// A print repeats a shared node at each place, so print only small trees.
built_tree build(grammar<char>& g, const std::string& in, bool gc,
	bool print = true)
{
	built_tree b;
	parser<char> p(g);
	const size_t hits = parser<char>::tree::get_hits();
	auto r = p.parse(in.data(), in.size(), { .enable_gc = gc });
	b.found = r.found;
	if (!r.found) return b;
	const tref root = r.get_bintree();
	b.get_hits = parser<char>::tree::get_hits() - hits;
	b.trees = r.count_trees();
	if (print) b.printed = parser<char>::tree::get(root).print_to_str();
	return b;
}

std::string repeat(const std::string& s, size_t n) {
	std::string out;
	for (size_t i = 0; i < n; ++i) out += s;
	return out;
}

// Each element has two readings that end one character apart, so the rest
// of the list has two parents in each element.
const std::string listed_list = "@ambiguous list.\n"
	"start => list.\n"
	"list => item [list].\n"
	"item => \"abc;\" | \"abc\" | ';'.\n";

// The expected trees: a shared node prints at each of its places.
const std::string two_alternatives = R"(start[0,8]
	__AMB__[0,8]
		list[0,8]
			item[0,3]
				'a'[0,1]
				'b'[1,2]
				'c'[2,3]
			list[3,8]
				item[3,4]
					';'[3,4]
				__AMB__[4,8]
					list[4,8]
						item[4,7]
							'a'[4,5]
							'b'[5,6]
							'c'[6,7]
						list[7,8]
							item[7,8]
								';'[7,8]
							[8,8]
					list[4,8]
						item[4,8]
							'a'[4,5]
							'b'[5,6]
							'c'[6,7]
							';'[7,8]
						[8,8]
		list[0,8]
			item[0,4]
				'a'[0,1]
				'b'[1,2]
				'c'[2,3]
				';'[3,4]
			__AMB__[4,8]
				list[4,8]
					item[4,7]
						'a'[4,5]
						'b'[5,6]
						'c'[6,7]
					list[7,8]
						item[7,8]
							';'[7,8]
						[8,8]
				list[4,8]
					item[4,8]
						'a'[4,5]
						'b'[5,6]
						'c'[6,7]
						';'[7,8]
					[8,8]
)";

const std::string cycle_cut = R"(__AMB__[0,1]
	start[0,1]
		a[0,1]
			b[0,1]
				a[0,1]
	start[0,1]
		b[0,1]
			a[0,1]
				b[0,1]
)";

const std::string lifted_helper = R"(start[0,8]
	__AMB__[0,8]
		list[0,8]
			item[0,4]
				'a'[0,1]
				'b'[1,2]
				'c'[2,3]
				';'[3,4]
			item[4,8]
				'a'[4,5]
				'b'[5,6]
				'c'[6,7]
				';'[7,8]
		list[0,8]
			item[0,4]
				'a'[0,1]
				'b'[1,2]
				'c'[2,3]
				';'[3,4]
			item[4,7]
				'a'[4,5]
				'b'[5,6]
				'c'[6,7]
			item[7,8]
				';'[7,8]
)";

} // namespace

TEST_CASE("a nonterminal literal hashes with no table identity") {
	nonterminals<char> one, two;
	REQUIRE(one("x").n() == two("x").n());
	CHECK(one("x").hashit() == two("x").hashit());
	CHECK(one("x") != two("x"));
}

TEST_CASE("a terminal hashes as its unsigned value") {
	std::uint64_t want = grcprime;
	hash_combine(want, false);
	hash_combine(want, static_cast<unsigned char>(0xC3), false);
	CHECK(lit<char, char>(static_cast<char>(0xC3)).hashit() == want);
	CHECK(lit<char, signed char>(static_cast<signed char>(0xC3)).hashit()
		== want);
	CHECK(lit<char, unsigned char>(static_cast<unsigned char>(0xC3))
		.hashit() == want);
}

// A parse keeps the packs of one production, so a tie of equal spans is
// one pack there: this test builds the packs.
TEST_CASE("a tie of equal spans picks the least pack by content") {
	using pnode = parser<char>::pnode;
	nonterminals<char> nts;
	// b gets the least id, so the pick does not follow the id
	const auto b = nts("b"), a = nts("a");
	parser<char>::pnodes_set packs{ { pnode(a, { 0, 1 }) },
		{ pnode(b, { 0, 1 }) } };
	auto best = pick_best_pack(packs);
	REQUIRE(best.size() == 1);
	CHECK(best[0]->first == a);
	// a shorter span wins also over a pack that is less by content
	packs = { { pnode(a, { 0, 2 }) }, { pnode(b, { 1, 2 }) } };
	best = pick_best_pack(packs);
	REQUIRE(best.size() == 1);
	CHECK(best[0]->first == b);
}

TEST_CASE("content_less orders a terminal as its unsigned value") {
	auto check = [](auto zero) {
		using T = decltype(zero);
		using pn = pnode_type<char, T>;
		const std::array<size_t, 2> r{ 0, 1 };
		const pn null(lit<char, T>(), r);
		const pn c3(lit<char, T>(static_cast<T>(0xC3)), r);
		const pn a(lit<char, T>(static_cast<T>('a')), r);
		CHECK(pn::content_less(null, c3));
		CHECK_FALSE(pn::content_less(c3, null));
		CHECK(pn::content_less(a, c3));
		CHECK_FALSE(pn::content_less(c3, a));
	};
	check(char{});
	check(static_cast<signed char>(0));
	check(static_cast<unsigned char>(0));
}

TEST_CASE("a node that two alternatives share keeps its tree") {
	nonterminals<char> nts;
	auto g = load(nts, listed_list);
	for (bool gc : { false, true }) {
		INFO((std::string("gc ") + std::to_string(gc)));
		auto two = build(g, "abc;abc;", gc);
		REQUIRE(two.found);
		CHECK(two.trees == 4);
		CHECK(two.printed == two_alternatives);
		for (size_t n = 1; n <= 4; ++n)
			CHECK(build(g, repeat("abc;", n), gc, false).trees
				== size_t{ 1 } << n);
		// each element doubles the paths to the rest of the list
		auto many = build(g, repeat("abc;", 20), gc, false);
		REQUIRE(many.found);
		CHECK(many.trees == size_t{ 1 } << 20);
#ifdef TAU_PARSER_MEASURE_COUNTERS
		CHECK(many.get_hits < 20 * 100);
#endif
	}
}

TEST_CASE("the tree count is 1 for a parse with no __AMB__ node") {
	nonterminals<char> nts;
	auto g = load(nts, listed_list);
	parser<char> p(g);
	struct row { std::string in; size_t trees; bool ambiguous; };
	for (const row& x : { row{ "abc", 1, false }, row{ "abc;", 2, true },
		row{ "abc;abc;", 4, true }, row{ ";;", 1, false } })
	{
		INFO(x.in);
		auto r = p.parse(x.in.data(), x.in.size());
		REQUIRE(r.found);
		CHECK(r.count_trees() == x.trees);
		CHECK(r.is_ambiguous() == x.ambiguous);
		CHECK(r.ambiguous_nodes().empty() == !x.ambiguous);
		// the count of the rebuilt forest gives the same number
		CHECK(r.get_forest()->count_trees() == x.trees);
	}
}

TEST_CASE("a cycle cut keeps the tree of each open path") {
	nonterminals<char> nts;
	// b below a is cut on the path start > a > b, and a below b on the
	// path start > b > a, so the two alternatives differ
	auto g = load(nts, "@ambiguous start.\n"
		"start => a | b.\n"
		"a => b | 'x'.\n"
		"b => a | 'x'.\n");
	for (bool gc : { false, true }) {
		INFO((std::string("gc ") + std::to_string(gc)));
		auto r = build(g, "x", gc);
		REQUIRE(r.found);
		CHECK(r.trees == 2);
		CHECK(r.printed == cycle_cut);
	}
}

TEST_CASE("a lifted helper of a listed node keeps the shared nodes") {
	nonterminals<char> nts;
	auto g = load(nts, "@ambiguous list.\n"
		"start => list.\n"
		"list => item+.\n"
		"item => \"abc;\" | \"abc\" | ';'.\n");
	for (bool gc : { false, true }) {
		INFO((std::string("gc ") + std::to_string(gc)));
		auto r = build(g, "abc;abc;", gc);
		REQUIRE(r.found);
		CHECK(r.trees == 2);
		CHECK(r.printed == lifted_helper);
	}
}

namespace {

shaping_options shaping_of(grammar<char>& g,
	const std::vector<std::string>& trim,
	const std::vector<std::string>& trim_children,
	const std::vector<std::string>& trim_children_terminals)
{
	shaping_options s;
	for (const auto& n : trim) s.to_trim.insert(g.nt(n).n());
	for (const auto& n : trim_children)
		s.to_trim_children.insert(g.nt(n).n());
	for (const auto& n : trim_children_terminals)
		s.to_trim_children_terminals.insert(g.nt(n).n());
	return s;
}

// The build with the shaping gives the shaped tree of the full build. With
// a tree path to inline, the build gives the trimmed tree.
void check_build_shaping(grammar<char>& g, const std::string& in,
	const shaping_options& s)
{
	for (bool gc : { false, true }) {
		INFO(in);
		INFO(gc);
		parser<char> p(g);
		auto full = p.parse(in.data(), in.size(), { .enable_gc = gc });
		REQUIRE(full.found);
		const tref shaped = full.get_shaped_bintree(s);
		const tref expected = s.has_inline_path()
			? full.get_trimmed_bintree(full.get_bintree(), s) : shaped;
		parser<char> q(g);
		auto built = q.parse(in.data(), in.size(),
			{ .enable_gc = gc, .build_shaping = &s });
		REQUIRE(built.found);
		const tref direct = built.get_bintree();
		CHECK(parser<char>::tree::get(direct).print_to_str()
			== parser<char>::tree::get(expected).print_to_str());
		CHECK(direct == expected);
		CHECK(built.get_shaped_bintree(s) == shaped);
	}
}

// Adds the nodes to inline, each a path of one or more names.
shaping_options inlined(grammar<char>& g, shaping_options s,
	const std::vector<std::vector<std::string>>& paths)
{
	for (const auto& names : paths) {
		std::vector<size_t> ids;
		for (const auto& n : names) ids.push_back(g.nt(n).n());
		s.to_inline.insert(ids);
	}
	return s;
}

const std::string spaced = "@use char class alpha.\n"
	"start => _ words _.\n"
	"words => word (__ word)*.\n"
	"word => alpha+ | '(' _ words _ ')'.\n"
	"__ => ' '+.\n"
	"_ => ' '*.\n";

} // namespace

TEST_CASE("the build shaping drops the trimmed nodes") {
	nonterminals<char> nts;
	auto g = load(nts, spaced);
	for (const std::string in : { "ab", "  ab cd  ", "a ( b  c ) d" }) {
		check_build_shaping(g, in, shaping_of(g, { "_", "__" }, {}, {}));
		check_build_shaping(g, in, shaping_of(g, {}, { "word" }, {}));
		check_build_shaping(g, in, shaping_of(g, {}, { "start" }, {}));
		check_build_shaping(g, in, shaping_of(g, {}, {}, { "word", "__" }));
		check_build_shaping(g, in, shaping_of(g, { "_" }, { "__" },
			{ "word" }));
		check_build_shaping(g, in, shaping_of(g, { "start" }, {}, {}));
	}
}

TEST_CASE("the build shaping drops a null terminal") {
	nonterminals<char> nts;
	auto g = load(nts, "start => a opt 'b'.\n"
		"opt => null | 'x'.\n"
		"a => 'a'.\n");
	for (const std::string in : { "ab", "axb" })
		check_build_shaping(g, in, shaping_of(g, {}, {}, {}));
}

TEST_CASE("the build shaping drops the terminals of a flattened helper") {
	nonterminals<char> nts;
	auto g = load(nts, "start => x.\n"
		"x => ('a' | y)+.\n"
		"y => 'b'.\n");
	for (const std::string in : { "a", "abba", "bab" }) {
		check_build_shaping(g, in, shaping_of(g, {}, {}, { "x" }));
		check_build_shaping(g, in, shaping_of(g, { "y" }, {}, {}));
	}
}

TEST_CASE("the build shaping keeps the alternatives of a listed node") {
	nonterminals<char> nts;
	auto g = load(nts, listed_list);
	for (const std::string in : { "abc;", "abc;abc;" }) {
		check_build_shaping(g, in, shaping_of(g, {}, { "list" }, {}));
		check_build_shaping(g, in, shaping_of(g, {}, { "item" }, {}));
		check_build_shaping(g, in, shaping_of(g, {}, {}, { "item" }));
	}
	nonterminals<char> lifted_nts;
	auto lifted = load(lifted_nts, "@ambiguous list.\n"
		"start => list.\n"
		"list => item+.\n"
		"item => \"abc;\" | \"abc\" | ';'.\n");
	for (const std::string in : { "abc;", "abc;abc;" }) {
		check_build_shaping(lifted, in, shaping_of(lifted, {}, { "list" }, {}));
		check_build_shaping(lifted, in, shaping_of(lifted, {}, { "item" }, {}));
		check_build_shaping(lifted, in, shaping_of(lifted, { "item" }, {}, {}));
	}
}

TEST_CASE("the build shaping keeps the cycle cuts") {
	nonterminals<char> nts;
	auto g = load(nts, "@ambiguous start.\n"
		"start => a | b.\n"
		"a => b | 'x'.\n"
		"b => a | 'x'.\n");
	check_build_shaping(g, "x", shaping_of(g, {}, { "a" }, {}));
	check_build_shaping(g, "x", shaping_of(g, {}, {}, { "b" }));
	check_build_shaping(g, "x", shaping_of(g, { "a" }, {}, {}));
}

TEST_CASE("the build-shaping option builds with the grammar shaping") {
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char> nts;
	auto g = load(nts, spaced + "@trim _, __.\n");
	parser<char> p(g);
	REQUIRE_FALSE(p.bind_options().has_error());
	const std::string in = " ab  ( cd ) ";
	REQUIRE_FALSE(repo.set("build-shaping", option_value(false)).has_error());
	auto full = p.parse(in.data(), in.size());
	REQUIRE(full.found);
	REQUIRE_FALSE(repo.set("build-shaping", option_value(true)).has_error());
	auto built = p.parse(in.data(), in.size());
	REQUIRE(built.found);
	const tref shaped = full.get_shaped_bintree();
	CHECK(built.get_bintree() == shaped);
	CHECK(built.get_shaped_bintree() == shaped);
	CHECK(full.get_bintree() != shaped);
}

TEST_CASE("the build shaping inlines the nodes and trims the terminals") {
	nonterminals<char> nts;
	auto g = load(nts, spaced);
	const auto none = shaping_of(g, {}, {}, {});
	auto terminals = shaping_of(g, { "_", "__" }, {}, {});
	terminals.trim_terminals = true;
	terminals.dont_trim_terminals_of.insert(g.nt("word").n());
	auto classes = inlined(g, none, { { "words" } });
	classes.inline_char_classes = true;
	for (const std::string in : { "ab", "  ab cd  ", "a ( b  c ) d" }) {
		check_build_shaping(g, in, inlined(g, none, { { "word" } }));
		check_build_shaping(g, in, inlined(g, none, { { "words" } }));
		check_build_shaping(g, in, inlined(g, terminals, { { "words" } }));
		check_build_shaping(g, in, inlined(g, shaping_of(g, {}, {},
			{ "start", "word" }), { { "words" }, { "_" } }));
		check_build_shaping(g, in, classes);
	}
}

TEST_CASE("the build shaping trims the terminals of a root to inline") {
	nonterminals<char> nts;
	auto g = load(nts, spaced);
	auto root = inlined(g, shaping_of(g, {}, {}, { "start" }),
		{ { "start" }, { "words" } });
	for (const std::string in : { "ab", "  ab cd  " })
		check_build_shaping(g, in, root);
}

TEST_CASE("the build shaping keeps the children of an ambiguity") {
	nonterminals<char> nts;
	auto g = load(nts, listed_list);
	const auto none = shaping_of(g, {}, {}, {});
	for (const std::string in : { "abc;", "abc;abc;", "abc;abc;abc;" }) {
		check_build_shaping(g, in, inlined(g, none, { { "list" } }));
		check_build_shaping(g, in, inlined(g, none, { { "item" } }));
		check_build_shaping(g, in, inlined(g, shaping_of(g, {}, {},
			{ "list", "item" }), { { "list" } }));
		check_build_shaping(g, in, inlined(g, shaping_of(g, {}, {},
			{ "list" }), { { "item" } }));
	}
	nonterminals<char> lifted_nts;
	auto lifted = load(lifted_nts, "@ambiguous list.\n"
		"start => list.\n"
		"list => item+.\n"
		"item => \"abc;\" | \"abc\" | ';'.\n");
	const auto lifted_none = shaping_of(lifted, {}, {}, {});
	for (const std::string in : { "abc;", "abc;abc;" }) {
		check_build_shaping(lifted, in, inlined(lifted, lifted_none,
			{ { "item" } }));
		check_build_shaping(lifted, in, inlined(lifted, shaping_of(lifted,
			{}, {}, { "list", "item" }), { { "list" } }));
	}
}

TEST_CASE("the build shaping inlines below a cycle cut") {
	nonterminals<char> nts;
	auto g = load(nts, "@ambiguous start.\n"
		"start => a | b.\n"
		"a => b | 'x'.\n"
		"b => a | 'x'.\n");
	const auto none = shaping_of(g, {}, {}, {});
	check_build_shaping(g, "x", inlined(g, none, { { "a" } }));
	check_build_shaping(g, "x", inlined(g, none, { { "start" } }));
	check_build_shaping(g, "x", inlined(g, shaping_of(g, {}, {}, { "b" }),
		{ { "a" } }));
}

TEST_CASE("the build shaping with a tree path applies only the trim") {
	nonterminals<char> nts;
	auto g = load(nts, spaced);
	auto path = inlined(g, shaping_of(g, { "_", "__" }, {}, {}),
		{ { "words", "word" }, { "word" } });
	REQUIRE(path.has_inline_path());
	for (const std::string in : { "ab", "  ab cd  ", "a ( b  c ) d" })
		check_build_shaping(g, in, path);
}

TEST_CASE("the inline table gives the decision of node_to_inline") {
	nonterminals<char> nts;
	auto g = load(nts, "@use char class alpha, digit.\n"
		"@inline item, digit.\n"
		"start => list [x] y z.\n"
		"list => item (',' item)*.\n"
		"item => alpha+ | digit.\n"
		"x => >'x' 'x'.\n"
		"y => 'y'.\n"
		"z => 'z'.\n");
	auto opts = g.opt().shaping;
	opts.to_inline.insert({ g.nt("y").n(), g.nt("z").n() });
	for (bool classes : { false, true }) {
		INFO(classes);
		opts.inline_char_classes = classes;
		inline_table<char, char> table(opts);
		size_t inlined_nts = 0;
		for (size_t i = 0; i != nts.size(); ++i) {
			const parser<char>::pnode n(lit<char, char>(i, &nts), { 0, 0 });
			INFO(nts.get(i));
			const bool expected = node_to_inline<char, char>(n, opts);
			CHECK(table(n) == expected);
			CHECK(table(n) == expected);
			inlined_nts += expected;
		}
		CHECK(inlined_nts > 2);
		CHECK_FALSE(table(parser<char>::pnode(lit<char, char>('a'),
			{ 0, 1 })));
	}
}
