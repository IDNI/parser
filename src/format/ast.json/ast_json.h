// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__AST_JSON_H__
#define __IDNI__PARSER__FORMAT__AST_JSON_H__

#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../json/json.h"
#include "../../utility/characters.h"

namespace idni::format::ast_json {

/// The JSON objects of the parser subtrees that node_to_tree converted.
template <typename tree_t>
using node_tree_map = subtree_unordered_map<
	std::remove_cvref_t<decltype(tree_t::get(tref{}).value)>, tref>;

/// node_to_tree with the JSON objects of @p m. A subtree that @p m holds
/// is not visited again, so many calls with one map visit a node once.
template <typename tree_t>
tref node_to_tree(tref n, node_tree_map<tree_t>& m) {
	using jt = json::tree;
	auto is_kept = [&m](tref c, tref parent = nullptr) {
		return !m.contains(c) && (parent == nullptr
			|| !tree_t::get(c).value.first.is_null());
	};
	auto build = [&m](tref p) {
		const auto& t = tree_t::get(p);
		const auto& l = t.value.first;
		trefs f{ jt::build_pair("symbol",
			jt::build_string(l.nt() ? l.to_std_string() : "")) };
		if (l.nt()) f.push_back(jt::build_pair("id",
			jt::build_number(static_cast<double>(l.n()))));
		const auto& [b, e] = t.value.second;
		f.push_back(jt::build_pair("range", jt::build_array({
			jt::build_number(static_cast<double>(b)),
			jt::build_number(static_cast<double>(e)) })));
		if (!l.nt()) f.push_back(jt::build_pair("text",
			jt::build_string(to_std_string(l.t()))));
		else {
			trefs ch;
			for (tref c : t.children())
				if (!tree_t::get(c).value.first.is_null())
					ch.push_back(m.find(c)->second);
			if (!ch.empty()) f.push_back(jt::build_pair("children",
				jt::build_array(ch)));
		}
		m.emplace(p, jt::build_object(f));
	};
	using pnode_t = std::remove_cvref_t<decltype(tree_t::get(n).value)>;
	post_order<pnode_t>(n).search_unique(build, is_kept);
	return m.find(n)->second;
}

/// The AST JSON object of a parser tree node: a nonterminal with its id, a
/// terminal leaf with "" as symbol and its text. Null children are skipped.
/// The walk uses no recursion, so a deep parse tree converts.
template <typename tree_t>
tref node_to_tree(tref n) {
	// equal parser subtrees are visited once and share one JSON object
	node_tree_map<tree_t> m;
	return node_to_tree<tree_t>(n, m);
}

/// The AST JSON document of a parser tree. @p start is the start symbol
/// name and @p input is the parsed text.
template <typename tree_t>
tref to_tree(tref root, std::string_view start, std::string_view input) {
	using jt = json::tree;
	return jt::build_object({
		jt::build_pair("format", jt::build_string("ast")),
		jt::build_pair("version", jt::build_string("1")),
		jt::build_pair("start", jt::build_string(start)),
		jt::build_pair("input", jt::build_string(input)),
		jt::build_pair("ast", node_to_tree<tree_t>(root)) });
}

} // namespace idni::format::ast_json

#endif // __IDNI__PARSER__FORMAT__AST_JSON_H__
