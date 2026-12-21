// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__TREE_SPANS_H__
#define __IDNI__PARSER__TESTS__TREE_SPANS_H__

#include "parser.h"

/// The tree @p t with the span { 0, 0 } in each node. So two trees of other
/// texts compare by their node values and the order of their children.
template <typename P>
idni::tref zero_spans(idni::tref t) {
	using tree = typename P::tree;
	using pnode = typename P::pnode;
	auto zero = [](idni::tref n) {
		const auto& v = tree::get(n);
		idni::trefs ch;
		for (idni::tref c : v.children()) ch.push_back(c);
		return tree::get(pnode(v.value.first, { 0, 0 }), ch);
	};
	return idni::post_order<pnode>(t).apply_unique(zero);
}

#endif // __IDNI__PARSER__TESTS__TREE_SPANS_H__
