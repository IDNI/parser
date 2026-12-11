// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef IDNI_FIRST_SETS_TESTING_H
#define IDNI_FIRST_SETS_TESTING_H

#include "parser.h"
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

namespace idni::testing {

struct tree_entry {
	bool is_nt = false, is_null = false;
	std::string literal;
	std::array<size_t, 2> span = {};
	size_t left = 0, right = 0;
	auto operator<=>(const tree_entry&) const = default;
};

struct tree_entry_hash {
	size_t operator()(const tree_entry& e) const {
		size_t h = std::hash<std::string>{}(e.literal);
		for (size_t v : { size_t(e.is_nt), size_t(e.is_null), e.span[0],
			e.span[1], e.left, e.right })
				h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
		return h;
	}
};

template <typename C, typename T>
std::vector<tree_entry> tree_snapshot(tref root) {
	std::vector<tree_entry> nodes;
	// the order of nodes is the order of the walk, not of these maps
	std::unordered_map<tref, size_t> ids;
	std::unordered_map<tree_entry, size_t, tree_entry_hash> canonical;
	std::vector<std::pair<tref, bool>> todo{ { root, false } };
	auto held = idni::parser<C, T>::tree::geth(root);
	while (!todo.empty()) {
		auto [ref, done] = todo.back();
		todo.pop_back();
		if (!ref || ids.contains(ref)) continue;
		const auto& node = idni::parser<C, T>::tree::get(ref);
		if (!done) {
			todo.emplace_back(ref, true);
			todo.emplace_back(node.r, false);
			todo.emplace_back(node.l, false);
			continue;
		}
		const auto& l = node.value.first;
		tree_entry e{ l.nt(), l.is_null(), l.to_std_string(),
			node.value.second, node.l ? ids.at(node.l) : 0,
			node.r ? ids.at(node.r) : 0 };
		// Temporary names depend on chart order, not on tree structure.
		if (e.is_nt && e.literal.size() > 4 && e.literal.starts_with("__B_")
			&& std::all_of(e.literal.begin() + 4, e.literal.end(),
				[](char c) { return c >= '0' && c <= '9'; }))
			e.literal = "__B_";
		auto [it, fresh] = canonical.emplace(e, nodes.size() + 1);
		if (fresh) nodes.push_back(std::move(e));
		ids[ref] = it->second;
	}
	return nodes;
}

struct parse_snapshot {
	bool found = false, end = false;
	size_t loc = SIZE_MAX, trees = 0;
	std::vector<tree_entry> raw, shaped;
	std::set<std::string> expected;
	bool operator==(const parse_snapshot&) const = default;
};

// a parse_snapshot with the roots of its trees in place of the tree walks
struct root_snapshot {
	parse_snapshot s;
	htref raw, shaped;
};

template <typename C, typename T>
root_snapshot roots(typename idni::parser<C, T>::result& r) {
	using tree = typename idni::parser<C, T>::tree;
	root_snapshot rs;
	parse_snapshot& s = rs.s;
	s.found = r.found;
	if (r.found) {
		s.trees = r.count_trees();
		rs.raw = tree::geth(r.get_bintree());
		rs.shaped = tree::geth(r.get_shaped_bintree());
	} else {
		s.loc = r.parse_error.loc, s.end = r.parse_error.end;
		for (const auto& e : r.parse_error.expv) s.expected.insert(e.exp);
	}
	return rs;
}

template <typename C, typename T>
parse_snapshot snapshot(typename idni::parser<C, T>::result& r) {
	root_snapshot rs = roots<C, T>(r);
	if (r.found) {
		rs.s.raw = tree_snapshot<C, T>(rs.raw->get());
		rs.s.shaped = tree_snapshot<C, T>(rs.shaped->get());
	}
	return std::move(rs.s);
}

// The store interns each node, so one root gives one snapshot, and only two
// roots need the walks.
template <typename C, typename T>
void walk_differing_roots(root_snapshot& a, root_snapshot& b) {
	auto root = [](const htref& h) { return h ? h->get() : nullptr; };
	if (root(a.raw) != root(b.raw))
		a.s.raw = tree_snapshot<C, T>(root(a.raw)),
		b.s.raw = tree_snapshot<C, T>(root(b.raw));
	if (root(a.shaped) != root(b.shaped))
		a.s.shaped = tree_snapshot<C, T>(root(a.shaped)),
		b.s.shaped = tree_snapshot<C, T>(root(b.shaped));
}

#ifdef DOCTEST_LIBRARY_INCLUDED
template <typename C = char, typename T = C>
struct first_sets_parser : idni::parser<C, T> {
	using base_t = idni::parser<C, T>;
	using parse_options = typename base_t::parse_options;
	using result = typename base_t::result;
	using base_t::parse;
	first_sets_parser(grammar<C, T>& g, typename base_t::options o = {})
		: base_t(g, o), defaults(o.parse_opts) {}
	result parse(const C* data, size_t size, parse_options opts) {
		INFO(idni::to_std_string(std::basic_string<C>(data, size)));
		auto other = opts;
		other.first_sets = !opts.first_sets;
		other.on_recognition_end = {};
		auto shadow = base_t::parse(data, size, other);
		auto shadow_roots = roots<C, T>(shadow);
		auto r = base_t::parse(data, size, opts);
		auto r_roots = roots<C, T>(r);
		walk_differing_roots<C, T>(r_roots, shadow_roots);
		const parse_snapshot& expected = shadow_roots.s;
		const parse_snapshot& actual = r_roots.s;
		CHECK_MESSAGE(actual.found == expected.found, "first-set verdict");
		CHECK_MESSAGE(actual.raw == expected.raw, "first-set raw tree");
		CHECK_MESSAGE(actual.shaped == expected.shaped, "first-set shaped tree");
		CHECK_MESSAGE(actual.trees == expected.trees, "first-set tree count");
		CHECK_MESSAGE(actual.loc == expected.loc, "first-set error position");
		CHECK_MESSAGE(actual.end == expected.end, "first-set end of input");
		CHECK_MESSAGE(actual.expected == expected.expected,
			"first-set expected symbols");
		return r;
	}
	result parse(const C* data, size_t size) {
		return parse(data, size, defaults);
	}
private:
	parse_options defaults;
};
#endif

} // namespace idni::testing
#endif
