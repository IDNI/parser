// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "parser.h"

// TODO change all recursive transformations to post_order and pre_order traversals where applicable

namespace idni {

template <typename C, typename T>
tref parser<C, T>::result::get_trimmed_bintree(tref ref,
	const shaping_options& opts)
{
	if (!ref) return nullptr;
	// the root stays also when trim names it, so a parse keeps a tree
	if (tree::get(ref).is_null()) return nullptr;
	auto dropped = [&opts](tref parent, tref c) {
		const auto& ct = tree::get(c);
		return ct.is_null() || trimmable_node<C, T>(ct.value, opts)
			|| trimmable_child<C, T>(tree::get(parent).value,
				ct.value, opts);
	};
	// A child that the trim drops is not worth a visit. The root has no
	// parent and is never dropped.
	auto visit = [&dropped](tref c, tref parent = nullptr) {
		return !parent || !dropped(parent, c);
	};
	auto trim = [&dropped](tref n) {
		const auto& t = tree::get(n);
		if (t.is_t()) return n; // terminal leaf node
		trefs ch;
		bool changed = false;
		for (tref c : t.children()) {
			if (dropped(n, c)) changed = true;
			else ch.push_back(c);
		}
		return changed ? tree::get(t.value, ch) : n;
	};
	return post_order<pnode>(ref).apply_unique(trim, visit);
}
template <typename C, typename T>
tref parser<C, T>::result::get_trimmed_bintree(tref n) const {
	return get_trimmed_bintree(n, shaping);
}

template <typename C, typename T>
tref parser<C, T>::result::inline_bintree_nodes(tref ref,
	const shaping_options& opts) const
{
	return inline_bintree_nodes(ref, opts, amb_node);
}
template <typename C, typename T>
tref parser<C, T>::result::inline_bintree_nodes(tref ref,
	const shaping_options& opts, const lit<C, T>& amb)
{
	if (!ref) return nullptr;
	inline_table<C, T> to_inline(opts);
	auto is_amb = [&amb](const pnode& v) {
		return v.first.nt() && v.first == amb;
	};
	// A node builds its children list through all its inlined descendants
	// at once. A node for an inlined child would copy the lifted sibling
	// chain again on each level, so nested inlined nodes cost d^2 nodes.
	struct frame { tref n; size_t todo; size_t out; };
	struct item { tref n; bool lift; };
	typename bintree<pnode>::gc_pause pause_gc;
	subtree_unordered_map<pnode, tref> done;
	std::vector<frame> frames;
	std::vector<item> todo;
	trefs out;
	auto push_children = [&todo](tref n, bool lift) {
		const size_t at = todo.size();
		for (tref c : tree::get(n).children()) todo.push_back({ c, lift });
		std::reverse(todo.data() + at, todo.data() + todo.size());
	};
	auto open = [&](tref n) {
		frames.push_back({ n, todo.size(), out.size() });
		// AMB protects children
		push_children(n, !is_amb(tree::get(n).value));
	};
	open(ref);
	while (!frames.empty()) {
		if (todo.size() > frames.back().todo) {
			const item it = todo.back();
			todo.pop_back();
			const auto& ct = tree::get(it.n);
			if (it.lift && to_inline(ct.value))
				push_children(it.n, !is_amb(ct.value));
			else if (auto d = done.find(it.n); d != done.end())
				out.push_back(d->second);
			else open(it.n);
			continue;
		}
		const frame f = frames.back();
		frames.pop_back();
		auto ch = tree::get(f.n).children();
		const tref res = std::equal(out.data() + f.out,
				out.data() + out.size(), ch.begin(), ch.end())
			? f.n
			: tree::get(tree::get(f.n).value, out.data() + f.out,
				out.size() - f.out);
		if (!res) return nullptr;
		out.resize(f.out);
		done.emplace(f.n, res);
		out.push_back(res);
	}
	return tree::base_t::get(out.front(), tree::get(ref).right_sibling());
}
template <typename C, typename T>
tref parser<C, T>::result::inline_bintree_nodes(tref ref) const {
	return inline_bintree_nodes(ref, shaping);
}

template <typename C, typename T>
tref parser<C, T>::result::inline_bintree_paths(tref ref,
	const shaping_options& opts)
{
	if (!ref || tree::get(ref).is_null()) return nullptr;
	std::vector<const std::vector<size_t>*> paths;
	for (const auto& tp : opts.to_inline)
		if (tp.size() > 1) paths.push_back(&tp);
	// The end of the first tree path of to_inline that starts at n.
	auto path_end = [&paths](tref n) -> tref {
		for (const auto* path : paths) {
			const auto& tp = *path;
			// a child goes above its right sibling, so the walk is pre order
			std::vector<std::pair<tref, size_t>> todo{ { n, 0 } };
			while (!todo.empty()) {
				auto [r, i] = todo.back();
				todo.pop_back();
				const auto& t = tree::get(r);
				if (i > 0) if (tref s = t.right_sibling(); s)
					todo.emplace_back(s, i);
				if (!t.is_nt() || !t.is(tp[i])) continue;
				if (i == tp.size() - 1) return r;
				if (tref c = t.first(); c) todo.emplace_back(c, i + 1);
			}
		}
		return nullptr;
	};
	// Pre order, so the children of a path end are inlined as well.
	auto inliner = [&path_end](tref n) {
		if (tree::get(n).is_t()) return tree::get(tree::get(n).value);
		while (tref hit = path_end(n)) n = hit;
		const auto& t = tree::get(n);
		trefs ch;
		bool changed = false;
		for (tref c : t.children())
			if (tree::get(c).is_null()) changed = true;
			else ch.push_back(c);
		return changed ? tree::get(t.value, ch) : n;
	};
	return pre_order<pnode>(ref).apply(inliner);
}
template <typename C, typename T>
tref parser<C, T>::result::inline_bintree_paths(tref ref) const {
	return inline_bintree_paths(ref, shaping);
}

template <typename C, typename T>
tref parser<C, T>::result::inline_bintree(tref ref,
	const shaping_options& opts) const
{
	ref = inline_bintree_nodes(ref, opts);
	// tree::get(ref).print(std::cout << "inlined tree nodes: ") << "\n\n";
	return inline_bintree_paths(ref, opts);
}
template <typename C, typename T>
tref parser<C, T>::result::inline_bintree(tref ref) const {
	return inline_bintree(ref, shaping);
}

template <typename C, typename T>
tref parser<C, T>::result::trim_bintree_child_terminals(tref ref,
	const shaping_options& opts)
{
	if (!ref) return nullptr;
	auto trim = [&opts](tref n) {
		const auto& t = tree::get(n);
		if (t.is_t()) return n;
		const size_t nt = t.get_nt();
		if (!((opts.trim_terminals
				&& opts.dont_trim_terminals_of.find(nt)
					== opts.dont_trim_terminals_of.end())
			|| opts.to_trim_children_terminals.find(nt)
				!= opts.to_trim_children_terminals.end()))
			return n;
		trefs ch;
		bool changed = false;
		for (tref c : t.children()) {
			const auto& ct = tree::get(c);
			if (ct.is_nt() || ct.is_null()) ch.push_back(c);
			else changed = true;
		}
		return changed ? tree::get(t.value, ch) : n;
	};
	return post_order<pnode>(ref).apply_unique(trim);
}
template <typename C, typename T>
tref parser<C, T>::result::trim_bintree_child_terminals(tref ref) const {
	return trim_bintree_child_terminals(ref, shaping);
}

template <typename C, typename T>
tref parser<C, T>::result::shape_tree2_impl(tref t,
	const shaping_options& opts)
{
	auto _ = diag_report.open_if(measure_scopes, label::shaped_tree);
	return shape(t, opts, amb_node,
		measure_scopes ? &diag_report : nullptr);
}

template <typename C, typename T>
tref parser<C, T>::shape(tref t, const shaping_options& opts,
	const symbol_type& amb, idni::diagnostics::report* rep)
{
	auto step = [rep](auto name, auto f) {
		return rep ? rep->step(true, name, f) : f();
	};
	t = step(label::trim, [&] {
		return result::get_trimmed_bintree(t, opts);
	});
	t = step(label::inline_nodes, [&] {
		return result::inline_bintree_nodes(t, opts, amb);
	});
	t = step(label::inline_paths, [&] {
		return result::inline_bintree_paths(t, opts);
	});
	t = step(label::trim_terminals, [&] {
		return result::trim_bintree_child_terminals(t, opts);
	});
	return t;
}

template <typename C, typename T>
tref parser<C, T>::result::get_shaped_bintree(tref t,
	const shaping_options& opts)
{
	return shape_tree2_impl(t, opts);
}
template <typename C, typename T>
tref parser<C, T>::result::get_shaped_bintree(tref t)
{
	return get_shaped_bintree(t, shaping);
}
template <typename C, typename T>
tref parser<C, T>::result::get_shaped_bintree(const shaping_options& opts) {
	if (shaped_by == &opts) return get_bintree();
	return shape_tree2_impl(get_bintree(), opts);
}
template <typename C, typename T>
tref parser<C, T>::result::get_shaped_bintree() {
	return get_shaped_bintree(shaping);
}

template <typename C, typename T>
tref parser<C, T>::result::get_bintree() {
	if (froot != 0)
		return froot->get();
	if (!f) return nullptr;
	if (forest_tree == 0) forest_tree = tree::geth(get_bintree(f->root()));
	return forest_tree->get();
}

template <typename C, typename T>
tref parser<C, T>::result::get_bintree(const pnode& n) {
	auto same_pnode = [](const pnode& a, const pnode& b) {
		return a.first == b.first && a.second == b.second;
	};
	if (froot != 0) {
		tref root = froot->get();
		if (!root) return nullptr;
		tref hit = nullptr;
		auto search = [&](tref ref) {
			const auto& t = tree::get(ref);
			if (amb_node.nt() && t.value.first == amb_node) {
				for (tref c : t.children())
					if (same_pnode(tree::get(c).value, n)) {
						hit = ref;
						return false;
					}
			} else if (same_pnode(t.value, n)) {
				hit = ref;
				return false;
			}
			return true;
		};
		pre_order<pnode>(root).search_unique(search);
		return hit;
	}
	if (!f) return nullptr;
	return get_forest_bintree(n, grammar_transformation_nts());
}

template <typename C, typename T>
tref parser<C, T>::result::get_forest_bintree(const pnode& n,
	const std::set<size_t>& inline_nts)
{
	htref t;
	auto _rb = diag_report
			.open_if(measure_scopes, label::reconstruct_bintree);
	typename pforest::graph fg;
	fg = diag_report.step(measure_scopes, label::extract_graph, [&] {
		return f->extract_first_graph(n);
	});
	diag_report.step(measure_scopes, label::inline_grammar, [&] {
		inline_nodes(fg, inline_nts);
	});
	t = diag_report.step(measure_scopes, label::extract_tree2, [&] {
		return fg.extract_tree2();
	});
	return t->get();
}

template <typename C, typename T>
tref parser<C, T>::result::get_tree2() {
	return get_bintree();
}

template <typename C, typename T>
tref parser<C, T>::result::get_tree2(const pnode& n) {
	return get_bintree(n);
}

// The first hit of each node in the pre order of get_bintree(n), so each
// tree is the one that get_bintree(n) gives.
template <typename C, typename T>
std::unordered_map<typename parser<C, T>::pnode, tref>
	parser<C, T>::result::get_trees2(const std::unordered_set<pnode>& ns)
{
	std::unordered_map<pnode, tref> r;
	if (froot == 0) {
		if (!f) return r;
		const auto inline_nts = grammar_transformation_nts();
		[[maybe_unused]] size_t visited = 0;
		for (const auto& n : ns) {
			if (tref t = get_forest_bintree(n, inline_nts); t)
				r.emplace(n, t);
			MC(visited += f->last_first_graph_steps
				+ inline_scan_steps;)
		}
		MC(if (measure_counters) diag_report.count(
			label::trees2_visits, visited);)
		return r;
	}
	tref root = froot->get();
	if (!root || ns.empty()) return r;
	[[maybe_unused]] size_t visited = 0;
	auto hit = [&](const pnode& v, tref ref) {
		if (ns.contains(v)) r.try_emplace(v, ref);
	};
	auto search = [&](tref ref) {
		MC(++visited;)
		const auto& t = tree::get(ref);
		if (amb_node.nt() && t.value.first == amb_node)
			for (tref c : t.children()) hit(tree::get(c).value, ref);
		else hit(t.value, ref);
		return r.size() < ns.size();
	};
	pre_order<pnode>(root).search_unique(search);
	MC(if (measure_counters) diag_report.count(label::trees2_visits,
		visited);)
	return r;
}

template <typename C, typename T>
tref parser<C, T>::result::get_trimmed_tree2(tref ref,
	const shaping_options& opts) const
{
	return get_trimmed_bintree(ref, opts);
}
template <typename C, typename T>
tref parser<C, T>::result::get_trimmed_tree2(tref ref) const {
	return get_trimmed_bintree(ref);
}
template <typename C, typename T>
tref parser<C, T>::result::inline_tree_nodes2(tref t,
	const shaping_options& opts) const
{
	return inline_bintree_nodes(t, opts);
}
template <typename C, typename T>
tref parser<C, T>::result::inline_tree_nodes2(tref t) const {
	return inline_bintree_nodes(t);
}
template <typename C, typename T>
tref parser<C, T>::result::inline_tree_paths2(tref t,
	const shaping_options& opts) const
{
	return inline_bintree_paths(t, opts);
}
template <typename C, typename T>
tref parser<C, T>::result::inline_tree_paths2(tref t) const {
	return inline_bintree_paths(t);
}
template <typename C, typename T>
tref parser<C, T>::result::inline_tree2(tref t,
	const shaping_options& opts) const
{
	return inline_bintree(t, opts);
}
template <typename C, typename T>
tref parser<C, T>::result::inline_tree2(tref t) const {
	return inline_bintree(t);
}
template <typename C, typename T>
tref parser<C, T>::result::trim_children_terminals2(tref ref,
	const shaping_options& opts) const
{
	return trim_bintree_child_terminals(ref, opts);
}
template <typename C, typename T>
tref parser<C, T>::result::trim_children_terminals2(tref ref) const {
	return trim_bintree_child_terminals(ref);
}
template <typename C, typename T>
tref parser<C, T>::result::get_shaped_tree2(tref t,
	const shaping_options& opts)
{
	return get_shaped_bintree(t, opts);
}
template <typename C, typename T>
tref parser<C, T>::result::get_shaped_tree2(tref t) {
	return get_shaped_bintree(t);
}
template <typename C, typename T>
tref parser<C, T>::result::get_shaped_tree2(const shaping_options& opts) {
	return get_shaped_bintree(opts);
}
template <typename C, typename T>
tref parser<C, T>::result::get_shaped_tree2() {
	return get_shaped_bintree();
}

} // idni namespace
