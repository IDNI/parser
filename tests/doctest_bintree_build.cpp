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
		INFO("gc " << gc);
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

TEST_CASE("a cycle cut keeps the tree of each open path") {
	nonterminals<char> nts;
	// b below a is cut on the path start > a > b, and a below b on the
	// path start > b > a, so the two alternatives differ
	auto g = load(nts, "@ambiguous start.\n"
		"start => a | b.\n"
		"a => b | 'x'.\n"
		"b => a | 'x'.\n");
	for (bool gc : { false, true }) {
		INFO("gc " << gc);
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
		INFO("gc " << gc);
		auto r = build(g, "abc;abc;", gc);
		REQUIRE(r.found);
		CHECK(r.trees == 2);
		CHECK(r.printed == lifted_helper);
	}
}
