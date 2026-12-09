// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "tree_traversals.tmpl.h"

namespace idni {

template <typename node>
pre_order<node>::pre_order(tref n) : root(n) {}

template <typename node>
pre_order<node>::pre_order(const htref& h) : root(h->get()) {}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply_unique(auto& f, auto& visit_subtree, auto& up) {
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		tref res = traverse<false, slot, true>(root, f, visit_subtree, up,
								cache_all);
		return res;
	}

	else return root;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply_unique(auto& f, auto& visit_subtree, auto& up,
	auto& cache_ok)
{
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		tref res = traverse<false, slot, true>(root, f, visit_subtree, up,
								cache_ok);
		return res;
	}

	else return root;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply_unique(auto& f, auto& visit_subtree) {
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		tref res = traverse<false, slot, true>(root, f, visit_subtree,
								identity, cache_all);
		return res;
	}
	else return root;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply_unique_if(auto& f, auto& cache_ok) {
	typename bintree<node>::gc_pause pause_gc;
	tref res = traverse<false, slot, true>(root, f, all, identity, cache_ok);
	return res;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply_unique(auto& f) {
	typename bintree<node>::gc_pause pause_gc;
	tref res = traverse<false, slot, true>(root, f, all, identity,
								cache_all);
	return res;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply(auto& f, auto& visit_subtree, auto& up) {
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		tref res = traverse<false, slot, false>(root, f, visit_subtree, up,
								cache_all);
		return res;
	}
	else return root;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply(auto& f) {
	typename bintree<node>::gc_pause pause_gc;
	tref res = traverse<false, slot, false>(root, f, all, identity,
								cache_all);
	return res;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply_unique_until_change(auto& f, auto& visit_subtree,
	auto& up)
{
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		tref res = traverse<true, slot, true>(root, f, visit_subtree, up,
								cache_all);
		return res;
	}
	else return root;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply_unique_until_change(auto& f, auto& visit_subtree){
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		tref res = traverse<true, slot, true>(
					root, f, visit_subtree, identity, cache_all);
		return res;
	}
	else return root;
}


template <typename node>
template<size_t slot>
tref pre_order<node>::apply_unique_until_change(auto& f) {
	typename bintree<node>::gc_pause pause_gc;
	tref res = traverse<true, slot, true>(root, f, all, identity,
								cache_all);
	return res;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply_until_change(auto& f, auto& visit_subtree,
	auto& up)
{
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		tref res = traverse<true, slot, false>(root, f, visit_subtree, up,
								cache_all);
		return res;
	}
	else return root;
}

template <typename node>
template<size_t slot>
tref pre_order<node>::apply_until_change(auto& f) {
	typename bintree<node>::gc_pause pause_gc;
	tref res = traverse<true, slot, false>(root, f, all, identity,
								cache_all);
	return res;
}

template <typename node>
void pre_order<node>::visit(auto& visit, auto& visit_subtree, auto& up,
	auto& between)
{
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		const_traverse<false, false>(root,
					visit, visit_subtree, up, between);
	}
}

template <typename node>
void pre_order<node>::visit(auto& visit, auto& visit_subtree, auto& up) {
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		const_traverse<false, false>(root,
					visit, visit_subtree, up, do_nothing);
	}
}

template <typename node>
void pre_order<node>::visit(auto& visit) {
	typename bintree<node>::gc_pause pause_gc;
	const_traverse<false, false>(root, visit, all, identity, do_nothing);
}

template <typename node>
void pre_order<node>::search(auto& visit, auto& visit_subtree, auto& up,
	auto& between)
{
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		const_traverse<true, false>(root,
					visit, visit_subtree, up, between);
	}
}

template <typename node>
void pre_order<node>::search(auto& visit, auto& visit_subtree, auto& up) {
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		const_traverse<true, false>(root,
					visit, visit_subtree, up, do_nothing);
	}
}

template <typename node>
void pre_order<node>::search(auto& visit) {
	typename bintree<node>::gc_pause pause_gc;
	const_traverse<true, false>(root, visit, all, identity, do_nothing);
}

template <typename node>
void pre_order<node>::visit_unique(auto& visit, auto& visit_subtree, auto& up)
{
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		const_traverse<false, true>(root,
					visit, visit_subtree, up, do_nothing);
	}
}

template <typename node>
void pre_order<node>::visit_unique(auto& visit) {
	typename bintree<node>::gc_pause pause_gc;
	const_traverse<false, true>(root, visit, all, identity, do_nothing);
}

template <typename node>
void pre_order<node>::search_unique(auto&visit, auto& visit_subtree, auto& up)
{
	if (visit_subtree(root)) {
		typename bintree<node>::gc_pause pause_gc;
		const_traverse<true, true>(root,
					visit, visit_subtree, up, do_nothing);
	}
}

template <typename node>
void pre_order<node>::search_unique(auto&visit) {
	typename bintree<node>::gc_pause pause_gc;
	const_traverse<true, true>(root, visit, all, identity, do_nothing);
}


template <typename node>
template<bool break_on_change, size_t slot, bool unique>
tref pre_order<node>::traverse(tref n, auto& f, auto& visit_subtree, auto& up,
	[[maybe_unused]] auto& cache_ok)
{
	if (n == nullptr) return nullptr;
	subtree_unordered_map<node, tref> cache;
	trefs stack;
	// original right sibling of each stack entry
	trefs nxt;
	std::vector<size_t> upos;
	auto get_parent = [&upos, &stack]() -> tref {
		return upos.empty() ? nullptr : stack[upos.back()];
	};
	auto call = [&get_parent](auto& cb, tref n) -> tref {
		tref nn;
		if constexpr (accepts_tref_tref<decltype(cb)>::value)
				nn = cb(n, get_parent());
		else nn = cb(n);
		if (nn == n) return n;
		if (nn == nullptr) {
			DBGT(std::cerr << " call returned nullptr\n";)
			return nullptr;
		}
		nn = tree::get(nn, tree::get(n).right_sibling());
		DBGT(std::cout << "\tcall returned: " << tree::get(nn).dump_to_str() << "\n";)
		return nn;
	};
	// Apply f and save on stack
	tref r = call(f, n);
	if (r == nullptr) return nullptr;
	if constexpr (break_on_change) {
		if (r == n) {
#ifdef MEASURE_TRAVERSER_DEPTH
			inc_depth();
#endif //MEASURE_TRAVERSER_DEPTH
			upos.push_back(0);
		} else {
			r = call(up, r);
		}
	}
	// If the transformed node should not be
	// visited, do not add it to upos
	else if (visit_subtree(r)) {
#ifdef MEASURE_TRAVERSER_DEPTH
		inc_depth();
#endif //MEASURE_TRAVERSER_DEPTH
		upos.push_back(0);
	} else {
		r = call(up, r);
		if (r == nullptr) return nullptr;
	}
	stack.emplace_back(r);
	nxt.push_back(nullptr);
	while (true) {
		// If no unprocessed position exists, we are done
		if (upos.empty()) return stack[0];
		// Find first unprocessed position
		tref& c_node = stack[upos.back()];
		DBGT(std::cout << "\nnon-const loop begin: "
			<< tree::get(c_node).dump_to_str() << "\n";)
		DBGT(print_stack<node>(stack, c_node);)
		// Check cache first
		// If we want to visit all nodes, deactivate caching/memory
		if constexpr (unique) {
			if constexpr (slot != 0) {
				const auto it = m.find(
						std::make_pair(c_node, slot));
				if (it != m.end()) {
					// a cached result keeps the right sibling of the node it was
					// computed for: it takes the one of this node
					c_node = tree::get(it->second, tree::get(c_node).right_sibling());
					upos.pop_back();
#ifdef MEASURE_TRAVERSER_DEPTH
					dec_depth();
#endif //MEASURE_TRAVERSER_DEPTH
					continue;
				}
			} else {
				const auto it = cache.find(c_node);
				if (it != cache.end()) {
					// a cached result keeps the right sibling of the node it was
					// computed for: it takes the one of this node
					c_node = tree::get(it->second, tree::get(c_node).right_sibling());
					upos.pop_back();
#ifdef MEASURE_TRAVERSER_DEPTH
					dec_depth();
#endif //MEASURE_TRAVERSER_DEPTH
					continue;
				}
			}
		}
		// // Check if node has children
		if (!tree::get(c_node).has_child()) {
			// Call up and move to next
			upos.pop_back();
			c_node = call(up, c_node);
			if (c_node == nullptr) return nullptr;
#ifdef MEASURE_TRAVERSER_DEPTH
			dec_depth();
#endif //MEASURE_TRAVERSER_DEPTH
			continue;
		}
		// Get next child position
		size_t c_pos = (stack.size() - 1) - upos.back();
		tref c = c_pos == 0 ? tree::get(c_node).left_child()
				: nxt.back();
		DBGT(std::cout << "\tmove to a child: " << c << " \t"
			<< (stack.back() == c_node ? "LC" : "RS") << "\n";)
		// Are all children visited?
		if (c == nullptr) {
			// Check if children actually changed
			auto ch_range = tree::get(c_node).children();
			if (std::equal(stack.data() + (upos.back() + 1),
				stack.data() + stack.size(),
				ch_range.begin(), ch_range.end()))
			{
				// Call up
				upos.pop_back();
				auto res = call(up, c_node);
				if (res == nullptr) return nullptr;
				if constexpr (unique) {
					if (cache_ok(c_node, res)) {
						if constexpr (slot != 0) m.emplace(
							std::make_pair(c_node, slot),
							res);
						else cache.emplace(c_node, res);
					}
				}
				c_node = res;
				// Pop children from stacks
				stack.resize(stack.size() - c_pos);
				nxt.resize(nxt.size() - c_pos);
#ifdef MEASURE_TRAVERSER_DEPTH
				dec_depth();
#endif //MEASURE_TRAVERSER_DEPTH
				continue;
			}
			// Make new node if children are different
			tref res = tree::get(tree::get(c_node).value,
				&stack[upos.back() + 1],
				c_pos,
				tree::get(c_node).right_sibling());
			DBGT(std::cout << "\tnew node: " << tree::get(res).dump_to_str() << "\n";)
			// Pop children from stacks
			stack.resize(stack.size() - c_pos);
			nxt.resize(nxt.size() - c_pos);
			if (res == nullptr) return nullptr;
			// Call up
			upos.pop_back();
			res = call(up, res);
			if (res == nullptr) return nullptr;
			if constexpr (unique) {
				if (cache_ok(c_node, res)) {
					if constexpr (slot != 0)
						m.emplace(std::make_pair(c_node, slot),
										res);
					else cache.emplace(c_node, res);
				}
			}
			c_node = res;
#ifdef MEASURE_TRAVERSER_DEPTH
			dec_depth();
#endif //MEASURE_TRAVERSER_DEPTH
		} else {
			// Add next child
			if (visit_subtree(c)) {
				// Apply f and save on stack
				r = call(f, c);
				if (r == nullptr) return nullptr;
				if constexpr (break_on_change) {
					if (r == c) {
#ifdef MEASURE_TRAVERSER_DEPTH
						inc_depth();
#endif //MEASURE_TRAVERSER_DEPTH
						upos.push_back(stack.size());
					} else {
						r = call(up, r);
					}
				}
				// If the transformed node should not be
				// visited, do not add it to upos
				else if (visit_subtree(r)) {
#ifdef MEASURE_TRAVERSER_DEPTH
					inc_depth();
#endif //MEASURE_TRAVERSER_DEPTH
					upos.push_back(stack.size());
				} else {
					r = call(up, r);
					if (r == nullptr) return nullptr;
				}
				stack.emplace_back(r);
			}
			else stack.push_back(c);
			nxt.push_back(tree::get(c).right_sibling());
		}
	}
}

template <typename node>
template<bool search, bool unique>
void pre_order<node>::const_traverse(tref n, auto& visitor,
	auto& visit_subtree, auto& up, auto& between)
{
	if (n == nullptr) return;
	subtree_unordered_set<node> cache;
	std::vector<tref> stack;
	std::vector<size_t> upos;
	auto get_parent = [&upos, &stack]() -> tref {
		return upos.empty() ? nullptr : stack[upos.back()];
	};
	// Call callback with parent if it is invocable with tref, tref
	// Otherwise, call it just with tref
	auto call = [](auto& cb, tref x, tref parent,
		[[maybe_unused]] const std::string& name) -> bool
	{
		DBGT(std::cerr << "!! calling " << name << "("
			<< tree::get(x).value << ")";)
		auto lg = [&](bool ret) -> bool {
			DBGT(std::cout << " " << (ret?"true":"false") << "\n";)
			return ret;
		};
		if constexpr (accepts_tref_tref<decltype(cb)>::value) {
			if constexpr (bool_accepts_tref_tref<decltype(cb)>
									::value)
				return lg(cb(x, parent));
			else {
				cb(x, parent);
				DBGT(std::cerr << " N/A\n";)
				return true;
			}
		} else
			if constexpr (bool_accepts_tref<decltype(cb)>::value) {
				return lg(cb(x));
			} else {
				cb(x);
				DBGT(std::cerr << " N/A\n";)
				return true;
			}
	};
	// visit n and save on stack
	if (!call(visit_subtree, n, nullptr, "visit_subtree"))
		return;
	bool ret = !call(visitor, n, nullptr, "visitor0");
	if constexpr (search) { if (ret) return; }
	stack.push_back(n);
	if (!ret) {
#ifdef MEASURE_TRAVERSER_DEPTH
		inc_depth();
#endif //MEASURE_TRAVERSER_DEPTH
		upos.push_back(0);
	}
	if constexpr (unique) cache.emplace(n);
	while (true) {
		// If no unprocessed position exists, we are done
		if (upos.empty()) return;
		// Find first unprocessed position
		tref c_node = stack[upos.back()];
		DBGT(std::cout << "-- non-const loop begin: "
			<< tree::get(c_node).value << "\n";)
		DBGT(print_stack<node>(stack, c_node);)
		const auto& c_tree = tree::get(c_node);
		if (!c_tree.has_child()) { // If node has no children
			// Call up and move to next
			upos.pop_back();
			call(up, c_node, get_parent(), "up1");
			if (c_tree.has_right_sibling())
				call(between, c_node, get_parent(), "between");
#ifdef MEASURE_TRAVERSER_DEPTH
			dec_depth();
#endif //MEASURE_TRAVERSER_DEPTH
			continue;
		}
		// Get next child
		tref c = (stack.back() == c_node) ? c_tree.left_child()
				: tree::get(stack.back()).right_sibling();
		DBGT(std::cout << "-- move to a child: " << c;)
		DBGT(if (c) std::cout << tree::get(c).value;)
		DBGT(std::cout << " " << (stack.back() == c_node
						? "LC" : "RS") << "\n\n";)
		// Are all children visited?
		if (c == nullptr) {
			// Get child position
			size_t c_pos = (stack.size() - 1) - upos.back();
			upos.pop_back();
			// Call up
			call(up, c_node, get_parent(), "up2");

			// Pop children from stacks
			stack.resize(stack.size() - c_pos);
			// Node is finished. Call between if has right sibling
			if (c_tree.has_right_sibling())
				call(between, c_node, get_parent(), "between");
#ifdef MEASURE_TRAVERSER_DEPTH
			dec_depth();
#endif //MEASURE_TRAVERSER_DEPTH
		} else {
			// Add next child
			stack.push_back(c);
			if constexpr (unique) if (cache.contains(c)) continue;
			if (call(visit_subtree, c, c_node, "visit_subtree")) {
				// visit c and save on stack
				ret = !call(visitor, c, c_node, "visitor");
				if constexpr (search) { if (ret) return; }
				if (!ret) {
#ifdef MEASURE_TRAVERSER_DEPTH
					inc_depth();
#endif //MEASURE_TRAVERSER_DEPTH
					upos.push_back(stack.size() - 1);
				}
			}
			if constexpr (unique) cache.emplace(c);
		}
	}
}

} // idni namespace
