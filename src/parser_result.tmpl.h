// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <optional>
#include "parser.h"
namespace idni {

// ---------------------------------------------------------------------------
// Record a parser error in a diagnostics report, with the file of the input
// when @p path is not empty
// ---------------------------------------------------------------------------
template <typename C, typename T>
inline void report_parse_error(idni::diagnostics::report& r,
	const typename parser<C, T>::error& err,
	typename parser<C, T>::error::info_lvl verbosity =
		parser<C, T>::error::INFO_DETAILED,
	std::string_view path = {})
{
	using namespace idni::diagnostics;
	using namespace idni::parser_strings;
	// A non-syntax abort (such as an input limit) already reported its own
	// error; a default error carries no syntax message.
	if (err.ctxt.empty()) return;
	auto msg = err.to_str(verbosity);
	// input that the decoder could not decode also carries its byte
	if (err.invalid_input && !path.empty()) r.error(code::invalid_utf8, msg,
		{{label::loc,  err.loc},
		 {label::path, path},
		 {label::line, err.line},
		 {label::col,  err.col},
		 {label::byte, err.input_pos}});
	else if (err.invalid_input) r.error(code::invalid_utf8, msg,
		{{label::loc,  err.loc},
		 {label::line, err.line},
		 {label::col,  err.col},
		 {label::byte, err.input_pos}});
	else if (!path.empty()) r.error(code::parse_error, msg,
		{{label::loc,  err.loc},
		 {label::path, path},
		 {label::line, err.line},
		 {label::col,  err.col}});
	else r.error(code::parse_error, msg,
		{{label::loc,  err.loc},
		 {label::line, err.line},
		 {label::col,  err.col}});
}

// The grammar constructor adds __AMB__, so a result only reads its id.
// Both result constructors are defined unconditionally. At instantiation
// time `if constexpr` in _parse selects the one used for the active mode.

template <typename C, typename T>
const lit<C, T>& parser<C, T>::result::ambiguity_literal() const
{
	return amb_node;
}


// bintree-mode constructor — stores tref root, forest is null
template <typename C, typename T>
parser<C, T>::result::result(parser<C, T>& p, std::unique_ptr<input> in_,
	tref f, bool fnd, error err) :
		found(fnd), parse_error(std::move(err)),
		shaping(p.get_grammar().opt().shaping),
		measure_scopes(p.po.measure_scopes),
		measure_counters(p.po.measure_counters),
		diag_report(std::move(p.report_)),
		p(p), in_(std::move(in_)), froot(tree::geth(f))
{
	if (!fnd && p.po.report_syntax_error && !p.po.recognize_only)
		report_parse_error<C, T>(diag_report, parse_error,
			p.po.error_verbosity);
	if (!froot) return;
	if (const shaping_options* s = p.po.build_shaping;
		s && !s->has_inline_path()) shaped_by = s;
	if (!p.bintree_amb_) return;
	const lit<C, T> amb = p.get_grammar().ambiguity_nt();
	if (tree::get(froot->get()).find_top([&](tref n) {
		return tree::get(n).value.first == amb;
	}) != nullptr)
		amb_node = amb;
}

// default-mode constructor — stores forest directly
template <typename C, typename T>
parser<C, T>::result::result(parser<C, T>& p, std::unique_ptr<input> in_,
	std::unique_ptr<pforest> f, bool fnd, error err) :
		found(fnd), parse_error(std::move(err)),
		shaping(p.get_grammar().opt().shaping),
		measure_scopes(p.po.measure_scopes),
		measure_counters(p.po.measure_counters),
		diag_report(std::move(p.report_)),
		p(p), in_(std::move(in_)), f(std::move(f))
{
	if (!fnd && p.po.report_syntax_error && !p.po.recognize_only)
		report_parse_error<C, T>(diag_report, parse_error,
			p.po.error_verbosity);
	if (is_ambiguous())
		amb_node = p.get_grammar().ambiguity_nt();
}

// Distinct parse trees under an AMB-wrapped bintree: product over a node's
// child chain (`l`, `l->r`, ...; `r` is a sibling, never a child), sum over
// AMB alternatives, memoized per node. Saturates like forest::count_trees().
template <typename C, typename T>
size_t count_bintree_parses(tref n, const lit<C, T>& amb) {
	using tree = typename parser<C, T>::tree;
	if (!n) return 1;
	auto sat_add = [](size_t a, size_t b) {
		if (a == SIZE_MAX || b == SIZE_MAX) return SIZE_MAX;
		size_t s = a + b;
		return s < a ? SIZE_MAX : s;
	};
	auto sat_mul = [](size_t a, size_t b) {
		if (a == 0 || b == 0) return (size_t) 0;
		if (a == SIZE_MAX || b == SIZE_MAX) return SIZE_MAX;
		size_t pr = a * b;
		return pr / a != b ? SIZE_MAX : pr;
	};
	// count of trees rooted at a node, siblings excluded
	std::unordered_map<tref, size_t> cnt;
	// explicit stack of (node, children_pushed) - no recursion
	std::vector<std::pair<tref, bool>> st;
	st.emplace_back(n, false);
	while (!st.empty()) {
		auto [x, pushed] = st.back();
		if (cnt.find(x) != cnt.end()) { st.pop_back(); continue; }
		const auto& xt = tree::get(x);
		if (!pushed) {
			st.back().second = true;
			for (tref c = xt.l; c; c = tree::get(c).r)
				if (cnt.find(c) == cnt.end())
					st.emplace_back(c, false);
			continue;
		}
		st.pop_back();
		bool is_amb = xt.value.first.nt() && xt.value.first == amb;
		size_t acc;
		if (!xt.l) acc = 1; // leaf, or empty AMB
		else if (is_amb) {
			acc = 0;
			for (tref c = xt.l; c; c = tree::get(c).r)
				acc = sat_add(acc, cnt[c]);
		} else {
			acc = 1;
			for (tref c = xt.l; c; c = tree::get(c).r)
				acc = sat_mul(acc, cnt[c]);
		}
		cnt.emplace(x, acc);
	}
	return cnt[n];
}


// Lazy reconstruction of a pforest from the tref (bintree path).
// In forest_path the forest is already populated and this returns it.
template <typename C, typename T>
typename parser<C, T>::pforest* parser<C, T>::result::get_forest() const {
	if (f) return f.get();
	if (froot != 0) {
		auto _rf = diag_report.open_if(
			measure_scopes, label::reconstruct_forest);
		auto reconstruct = [&]() {
			f = std::make_unique<pforest>();
			if (!froot) return;
			tref root_t = froot->get();
			const auto& rt = tree::get(root_t);
			using pnt = pnode_type<C, T>;
			auto root_value = [&]() -> pnt {
				if (rt.value.first.nt() && rt.value.first == amb_node) {
					if (tref alt0 = rt.first(); alt0) {
						const auto& at = tree::get(alt0);
						return pnt(at.value.first, at.value.second);
					}
				}
				return pnt(rt.value.first, rt.value.second);
			};
			f->root(root_value());
			std::set<pnt> visited;

			auto child_pn = [&](tref c) -> pnt {
				const auto& ct = tree::get(c);
				if (ct.value.first.nt() && ct.value.first == amb_node) {
					tref alt0 = ct.first();
					if (alt0) {
						const auto& at = tree::get(alt0);
						return pnt(at.value.first, at.value.second);
					}
				}
				return pnt(ct.value.first, ct.value.second);
			};

			// Iterative pre-order walk replaces the std::function recursion.
			// Returning false from enter skips the current subtree (used
			// both for non-NT leaves and for nodes whose pn is already in
			// the forest map).
			auto enter = [&](tref n, tref parent) -> bool {
				if (!n) return false;
				const auto& nt = tree::get(n);
				if (!nt.value.first.nt()) return false;
				if (nt.value.first == amb_node) {
					tref alt0 = nt.first();
					if (!alt0) return false;
					const auto& a0 = tree::get(alt0);
					pnt shared(a0.value.first, a0.value.second);
					if (!visited.insert(shared).second) return false;
					typename pforest::nodes_set packs;
					for (tref alt : nt.children()) {
						const auto& at = tree::get(alt);
						typename pforest::nodes pack;
						for (tref c : at.children())
							pack.push_back(child_pn(c));
						packs.insert(pack);
					}
					(*f)[shared] = packs;
					return true;  // descend into alts to reach their children
				}
				// Alt-wrapper node: a direct child of __AMB__. Its pnode
				// equals shared (already in visited), so skip the forest
				// insertion — but return true to descend into its children
				// (the actual pack-member nodes that need forest entries).
				if (parent && tree::get(parent).value.first == amb_node)
					return true;
				pnt me(nt.value.first, nt.value.second);
				if (!visited.insert(me).second) return false;
				typename pforest::nodes pack;
				for (tref c : nt.children()) pack.push_back(child_pn(c));
				typename pforest::nodes_set packs;
				packs.insert(pack);
				(*f)[me] = packs;
				return true;
			};
			auto all_pass = [](tref) { return true; };
			auto noop_leave = [](tref, tref) {};
			auto noop_between = [](tref, tref) {};
			pre_order<pnode>(root_t).visit(enter, all_pass,
				noop_leave, noop_between);
		};
		reconstruct();
	}
	return f.get();
}

template <typename C, typename T>
bool parser<C, T>::result::good() const { return in_->good(); }

template <typename C, typename T>
std::basic_string<C> parser<C, T>::result::get_input() {
	return in_->get_string();
}

template <typename C, typename T>
bool trimmable_node(const typename parser<C, T>::pnode& n,
	const shaping_options& opts)
{
	if (!n.first.nt()) return n.first.is_null();
	if (opts.to_trim.find(n.first.n()) != opts.to_trim.end()) return true;
	return false;
}

template <typename C, typename T>
bool trimmable_child(const typename parser<C, T>::pnode& n,
	const typename parser<C, T>::pnode& c,
	const shaping_options& opts)
{
	if (trimmable_node<C, T>(c, opts)) return true;
	if (n.first.nt() && opts.to_trim_children.find(n.first.n())
			!= opts.to_trim_children.end()) return true;
	return !c.first.nt() && opts.to_trim_children_terminals.find(n.first.n())
		!= opts.to_trim_children_terminals.end();
}

template <typename C, typename T>
bool node_to_inline(const typename parser<C, T>::pnode& n,
	const shaping_options& opts)
{
	if (!n.first.nt()) return false;
	auto name = n.first.to_std_string();
	auto matches_inline_prefix = [&name]() {
		static const std::vector<std::string> prefixes = {
			"__E_", // ebnf prefix
			"__B_", // binarization prefix
			"__L_"  // lookahead prefix: a node with no children
		};
		for (auto& prefix : prefixes)
			if (name.find(prefix) != std::string::npos) return true;
		return false;
	};
	auto is_char_class = [&name]() {
		static const std::vector<std::string> list = {
			"eof",  "alnum", "alpha", "blank",
				"cntrl", "digit", "graph", "lower", "printable",
				"punct", "space", "upper", "xdigit",
				"unicode_alnum", "unicode_alpha", "unicode_blank",
				"unicode_cntrl", "unicode_digit", "unicode_graph",
				"unicode_lower", "unicode_printable", "unicode_punct",
				"unicode_space", "unicode_upper", "unicode_xdigit",
				"unicode_xid_start", "unicode_xid_continue"
		};
		return std::find(list.begin(), list.end(), name) != list.end();
	};
	if ((opts.inline_char_classes && is_char_class())
		|| matches_inline_prefix()) return true;
	for (const auto& i : opts.to_inline)
		if (i.size() == 1 && i[0] == n.first.n()) return true;
	return false;
}

template <typename C, typename T>
bool inline_table<C, T>::operator()(const typename parser<C, T>::pnode& n)
{
	if (!n.first.nt()) return false;
	constexpr size_t base = grammar<C, T>::runtime_nt_base;
	const bool runtime = n.first.n() >= base;
	const size_t id = runtime ? n.first.n() - base : n.first.n();
	auto& table = runtime ? known_runtime : known;
	if (id >= table.size()) table.resize(id + 1, -1);
	if (table[id] < 0) table[id] = node_to_inline<C, T>(n, opts) ? 1 : 0;
	return table[id] == 1;
}

template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::get_trimmed_forest_tree(
		const pnode& n0, const shaping_options& opts) const
{
	// a manual stack, since a deep forest overflows the call stack
	struct job {
		pnode parent;
		const pnodes* nodes;
		size_t i;
		std::vector<psptree>* out;
	};
	std::vector<job> jobs;
	auto pf = get_forest();
	auto open = [&](const pnode& n) -> psptree {
		if (n.first.is_null()) return nullptr;
		if (!n.first.nt()) return std::make_shared<ptree>(n);
		auto it = pf->g.find(n);
		if (it == pf->g.end()) return nullptr;
		const pnodes_set& pack = it->second;
		std::vector<std::pair<const pnodes*, std::vector<psptree>*>> kids;
		psptree t;
		if (pack.size() > 1) {
			// each pack of an ambiguous node is a child of an amb node
			t = std::make_shared<ptree>(pnode(amb_node, n.second));
			for (const auto& nodes : pack) {
				auto tc = std::make_shared<ptree>(n);
				t->child.push_back(tc);
				kids.emplace_back(&nodes, &tc->child);
			}
		} else {
			t = std::make_shared<ptree>(n);
			for (const auto& nodes : pack)
				kids.emplace_back(&nodes, &t->child);
		}
		// the first pack goes on top, so it is built first
		for (auto k = kids.rbegin(); k != kids.rend(); ++k)
			jobs.push_back({ n, k->first, 0, k->second });
		return t;
	};
	// the root stays also when trim names it, trimmable_child drops a child
	psptree root = open(n0);
	while (!jobs.empty()) {
		job& j = jobs.back();
		if (j.i == j.nodes->size()) {
			jobs.pop_back();
			continue;
		}
		const pnode& c = (*j.nodes)[j.i++];
		if (trimmable_child<C, T>(j.parent, c, opts)) continue;
		std::vector<psptree>* out = j.out;
		if (psptree x = open(c); x) out->push_back(x);
	}
	return root;
}
template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::get_trimmed_forest_tree(const pnode& n) const
{
	return get_trimmed_forest_tree(n, shaping);
}

template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::inline_forest_tree_nodes(const psptree& t0,
		psptree& parent0, const shaping_options& opts) const
{
	// out is the node that takes the children: the node itself, or the
	// node it is inlined into
	struct job {
		psptree src;
		psptree out;
		size_t i;
	};
	std::vector<job> jobs;
	auto open = [&](const psptree& t, const psptree& parent) -> psptree {
		if (!t) return nullptr;
		const auto& l = t->value->first;
		if (l.is_null()) return nullptr;
		if (!l.nt()) return std::make_shared<ptree>(t->value);
		const bool do_inline = (t != parent)
			&& node_to_inline<C, T>(t->value, opts);
		psptree r = do_inline ? nullptr : std::make_shared<ptree>(t->value);
		jobs.push_back({ t, do_inline ? parent : r, 0 });
		return r;
	};
	psptree root = open(t0, parent0);
	while (!jobs.empty()) {
		job& j = jobs.back();
		if (j.i == j.src->child.size()) {
			jobs.pop_back();
			continue;
		}
		psptree c = j.src->child[j.i++];
		psptree out = j.out;
		if (psptree x = open(c, out); x) out->child.push_back(x);
	}
	return root;
}
template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::inline_forest_tree_nodes(const psptree& t,
		psptree& parent) const
{
	return inline_forest_tree_nodes(t, parent, shaping);
}

template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::inline_forest_tree_paths(const psptree& t0,
		const shaping_options& opts) const
{
	// The end of the first tree path of to_inline that starts at t, in
	// pre order.
	auto path_end = [&opts](const psptree& t) -> psptree {
		for (const auto& tp : opts.to_inline) {
			if (tp.size() < 2) continue;
			std::vector<std::pair<psptree, size_t>> todo{ { t, 0 } };
			while (!todo.empty()) {
				auto [n, i] = todo.back();
				todo.pop_back();
				if (!n->value->first.nt()
					|| n->value->first.n() != tp[i]) continue;
				if (i == tp.size() - 1) return n;
				for (auto c = n->child.rbegin(); c != n->child.rend(); ++c)
					todo.emplace_back(*c, i + 1);
			}
		}
		return nullptr;
	};
	struct job {
		psptree src;
		psptree out;
		size_t i;
	};
	std::vector<job> jobs;
	auto open = [&](psptree t) -> psptree {
		if (!t) return nullptr;
		const auto& l = t->value->first;
		if (l.is_null()) return nullptr;
		if (!l.nt()) return std::make_shared<ptree>(t->value);
		while (psptree hit = path_end(t)) t = hit;
		psptree r = std::make_shared<ptree>(t->value);
		jobs.push_back({ t, r, 0 });
		return r;
	};
	psptree root = open(t0);
	while (!jobs.empty()) {
		job& j = jobs.back();
		if (j.i == j.src->child.size()) {
			jobs.pop_back();
			continue;
		}
		psptree c = j.src->child[j.i++];
		psptree out = j.out;
		if (psptree x = open(c); x) out->child.push_back(x);
	}
	return root;
}
template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::inline_forest_tree_paths(const psptree& t) const
{
	return inline_forest_tree_paths(t, shaping);
}

template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::inline_forest_tree(psptree& t,
		const shaping_options opts) const
{
	auto inlined = inline_forest_tree_nodes(t, t, opts);
	return inline_forest_tree_paths(inlined, opts);
}
template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::inline_forest_tree(psptree& t) const
{
	return inline_forest_tree(t, shaping);
}

template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::trim_forest_tree_child_terminals(
		const psptree& t0, const shaping_options& opts) const
{
	struct job {
		psptree src;
		psptree out;
		bool trim;
		size_t i;
	};
	std::vector<job> jobs;
	auto open = [&](const psptree& t) -> psptree {
		if (!t) return nullptr;
		const auto& l = t->value->first;
		if (!l.nt()) return t;
		const bool trim = (opts.trim_terminals
				&& opts.dont_trim_terminals_of.find(l.n())
					== opts.dont_trim_terminals_of.end())
			|| opts.to_trim_children_terminals.find(l.n())
				!= opts.to_trim_children_terminals.end();
		psptree r = std::make_shared<ptree>(t->value);
		jobs.push_back({ t, r, trim, 0 });
		return r;
	};
	psptree root = open(t0);
	while (!jobs.empty()) {
		job& j = jobs.back();
		if (j.i == j.src->child.size()) {
			jobs.pop_back();
			continue;
		}
		psptree c = j.src->child[j.i++];
		const auto& cl = c->value->first;
		if (!cl.nt() && !cl.is_null() && j.trim) continue;
		psptree out = j.out;
		if (psptree x = open(c); x) out->child.push_back(x);
	}
	return root;
}
template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::trim_forest_tree_child_terminals(
		const psptree& t) const
{
	return trim_forest_tree_child_terminals(t, shaping);
}

template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::get_shaped_forest_tree(const pnode& n,
		const shaping_options opts) const
{
	//std::cout << "getting tree for " << n.first.to_std_string() << std::endl;
	auto trimmed = get_trimmed_forest_tree(n, opts);
	auto inlined = inline_forest_tree(trimmed, opts);
	auto shaped  = trim_forest_tree_child_terminals(inlined, opts);
	return shaped;
}
template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::get_shaped_forest_tree(const pnode& n) const
{
	return get_shaped_forest_tree(n, shaping);
}
template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::get_shaped_forest_tree(
		const shaping_options opts) const
{
	return get_shaped_forest_tree(get_forest()->root(), opts);
}
template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::get_shaped_forest_tree() const
{
	return get_shaped_forest_tree(shaping);
}

/// get a first parse tree from the parse_forest optionally provide root of the tree.
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::get_forest_tree() {
	return get_forest_tree(get_forest()->root());
}

template <typename C, typename T>
typename parser<C, T>::psptree
	parser<C, T>::result::get_forest_tree(const pnode& n)
{
	psptree t;
	auto extract = [this, &t, &n] {
		get_forest()->extract_graphs(n, [this, &t](auto& g) {
			inline_grammar_transformations(g);
			t = g.extract_trees();
			return false;
		});
	};
	diag_report.step(measure_scopes, label::extract_graph,
		[&] { extract(); });
	return t;
}

template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::get_trimmed_tree(
	const pnode& n, const shaping_options opts) const
{
	return get_trimmed_forest_tree(n, opts);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::get_trimmed_tree(
	const pnode& n) const
{
	return get_trimmed_forest_tree(n);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::inline_tree_nodes(
	const psptree& t, psptree& parent, const shaping_options opts) const
{
	return inline_forest_tree_nodes(t, parent, opts);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::inline_tree_nodes(
	const psptree& t, psptree& parent) const
{
	return inline_forest_tree_nodes(t, parent);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::inline_tree_paths(
	const psptree& t, const shaping_options opts) const
{
	return inline_forest_tree_paths(t, opts);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::inline_tree_paths(
	const psptree& t) const
{
	return inline_forest_tree_paths(t);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::inline_tree(
	psptree& t, const shaping_options opts) const
{
	return inline_forest_tree(t, opts);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::inline_tree(
	psptree& t) const
{
	return inline_forest_tree(t);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::trim_children_terminals(
	const psptree& t, const shaping_options opts) const
{
	return trim_forest_tree_child_terminals(t, opts);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::trim_children_terminals(
	const psptree& t) const
{
	return trim_forest_tree_child_terminals(t);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::get_shaped_tree(
	const pnode& n, const shaping_options opts) const
{
	return get_shaped_forest_tree(n, opts);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::get_shaped_tree(
	const pnode& n) const
{
	return get_shaped_forest_tree(n);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::get_shaped_tree(
	const shaping_options opts) const
{
	return get_shaped_forest_tree(opts);
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::get_shaped_tree() const
{
	return get_shaped_forest_tree();
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::get_tree() {
	return get_forest_tree();
}
template <typename C, typename T>
typename parser<C, T>::psptree parser<C, T>::result::get_tree(
	const pnode& n)
{
	return get_forest_tree(n);
}

template <typename C, typename T>
terminal_string<T> parser<C, T>::result::get_terminals() const {
	if (f) return in_->get_terminals(f->root()->second);
	if (froot != 0)
		return in_->get_terminals(tree::get(froot).value.second);
	return {};
}

template <typename C, typename T>
terminal_string<T> parser<C, T>::result::get_terminals(const pnode& n) const {
	return in_->get_terminals(n.second);
}

template <typename C, typename T>
std::optional<int_t> parser<C, T>::result::get_terminals_to_int(const pnode& n)
	const
{
	std::stringstream is(to_std_string(get_terminals(n)));
	int_t result = 0;
	if (!(is >> result)) return {};
	return result;
}

template <typename C, typename T>
bool parser<C, T>::result::is_ambiguous() const {
	if (froot != 0) {
		if (!froot || !amb_node.nt()) return false;
		return tree::get(froot->get()).find_top([this](tref n) {
			return tree::get(n).value.first == amb_node;
		}) != nullptr;
	}
	if (!f) return false;
	for (auto& kv : f->g) if (kv.second.size() > 1) return true;
	return false;
}

template <typename C, typename T>
bool parser<C, T>::result::has_single_parse_tree() const {
	return !is_ambiguous();
}

template <typename C, typename T>
std::set<std::pair<typename parser<C, T>::pnode,
	typename parser<C, T>::pnodes_set>>
		parser<C, T>::result::ambiguous_nodes_from_bintree() const
{
	std::set<std::pair<pnode, pnodes_set>> r;
	if (!froot || !amb_node.nt()) return r;

	// Iterative pre-order over the bintree, gathering an entry per AMB:
	//   - amb_ctx tracks the active AMB (shared pnode + accumulated packs);
	//   - alt_ctx tracks the active alt under its AMB (collecting children
	//     of the alt into a pack).
	// Stacks handle nested AMBs (an alt that is itself an AMB). No
	// .children() walks here — the traversal visits every node and the
	// (n, parent) callback signature provides the structural context.
	struct amb_ctx {
		tref amb;
		tref first_alt = nullptr; // tref, since pnode is non-assignable
		pnodes_set packs{};
	};
	struct alt_ctx { tref alt; pnodes pack{}; };
	std::vector<amb_ctx> ambs;
	std::vector<alt_ctx> alts;

	// When a pack member is itself a nested __AMB__ node, project it to
	// the AMB's first alternative — mirrors child_pn() in get_forest, so
	// the public ambiguity packs match the forest reconstruction.
	auto unwrap_amb = [&](tref n, const pnode& v) -> pnode {
		if (v.first != amb_node) return v;
		tref alt0 = tree::get(n).first();
		if (!alt0) return v;
		return tree::get(alt0).value;
	};
	auto enter = [&](tref n, tref parent) {
		if (!n) return true;
		const auto& nt = tree::get(n);
		// Pack-member of the innermost active alt (not a nested AMB):
		if (!alts.empty() && parent == alts.back().alt
			&& tree::get(alts.back().alt).value.first != amb_node)
			alts.back().pack.push_back(unwrap_amb(n, nt.value));
		// Alt of the innermost active AMB (skip when alt is __AMB__):
		if (!ambs.empty() && parent == ambs.back().amb
			&& nt.value.first != amb_node) {
			if (!ambs.back().first_alt) ambs.back().first_alt = n;
			alts.push_back({n, {}});
		}
		// Open a new amb_ctx if this node is itself an AMB:
		if (nt.value.first == amb_node)
			ambs.push_back({n});
		return true;
	};
	auto leave = [&](tref n, tref) {
		// Close inner AMB first (depth matches: amb opened in enter
		// after the alt push, so it must close before the alt).
		if (!ambs.empty() && ambs.back().amb == n) {
			if (ambs.back().first_alt)
				r.insert({tree::get(ambs.back().first_alt)
						.value,
					std::move(ambs.back().packs)});
			ambs.pop_back();
		}
		// Then close the alt for the now-current AMB (not a nested AMB).
		if (!alts.empty() && alts.back().alt == n
			&& tree::get(n).value.first != amb_node) {
			if (!ambs.empty()) ambs.back().packs.insert(
					std::move(alts.back().pack));
			alts.pop_back();
		}
	};
	auto every = [](tref) { return true; };
	auto no_between = [](tref, tref) {};
	pre_order<pnode>(froot->get()).visit(enter, every, leave, no_between);
	return r;
}

template <typename C, typename T>
std::set<std::pair<typename parser<C, T>::pnode,
	typename parser<C, T>::pnodes_set>>
		parser<C, T>::result::ambiguous_nodes_from_forest() const
{
	std::set<std::pair<pnode, pnodes_set>> r;
	if (!f) return r;
	for (auto& kv : f->g) if (kv.second.size() > 1) r.insert(kv);
	return r;
}

template <typename C, typename T>
std::set<std::pair<typename parser<C, T>::pnode,
	typename parser<C, T>::pnodes_set>>
		parser<C, T>::result::ambiguous_nodes() const
{
	if (froot != 0) return ambiguous_nodes_from_bintree();
	return ambiguous_nodes_from_forest();
}

template <typename C, typename T>
std::vector<std::pair<typename parser<C, T>::pnode,
	std::vector<typename parser<C, T>::pnodes>>>
		parser<C, T>::result::sorted_ambiguous_nodes() const
{
	auto pack_less = [](const pnodes& a, const pnodes& b) {
		return pnode::pack_content_less(a, b);
	};
	const auto amb = ambiguous_nodes();
	// a pnode cannot be assigned, so the sort moves set iterators
	std::vector<decltype(amb.begin())> order;
	for (auto it = amb.begin(); it != amb.end(); ++it) order.push_back(it);
	std::sort(order.begin(), order.end(), [](auto a, auto b) {
		return pnode::content_less(a->first, b->first);
	});
	std::vector<std::pair<pnode, std::vector<pnodes>>> r;
	for (auto it : order) {
		r.emplace_back(it->first, std::vector<pnodes>(
			it->second.begin(), it->second.end()));
		std::sort(r.back().second.begin(), r.back().second.end(),
			pack_less);
	}
	return r;
}

template <typename C, typename T>
size_t parser<C, T>::result::count_trees() const {
	// the constructor sets amb_node only when the tree has an __AMB__ node
	if (froot != 0) return amb_node.nt()
		? count_bintree_parses(froot->get(), amb_node) : 1;
	return f ? f->count_trees() : 0;
}

template <typename C, typename T>
std::ostream& parser<C, T>::result::print_ambiguous_nodes(std::ostream& os)
	const
{
	if (!is_ambiguous()) return os;
	if (froot != 0) os << "# n trees: "
		<< count_bintree_parses(froot->get(), amb_node);
	else if (auto* pf = get_forest()) os << "# n trees: "
		<< pf->count_trees();
	else return os;
	os << "\n# ambiguous nodes:\n";
	for (auto& n : sorted_ambiguous_nodes()) {
		os << "\t `" << n.first.first << "` [" << n.first.second[0]
			<< "," << n.first.second[1] << "]\n";
		size_t d = 0;
		for (auto& ns : n.second) {
			std::stringstream ss;
			ss << "\t\t " << d++ << "\t";
			for (auto& nt : ns) ss << " `" << nt->first << "`["
				<< nt->second[0] << "," << nt->second[1] << "] ";
			os << ss.str() << "\n";
		}
	}
	return os;
}

template <typename C, typename T>
typename parser<C, T>::result::nodes_and_edges
	parser<C, T>::result::get_nodes_and_edges() const
{
	using node = std::pair<lit<C, T>, std::array<size_t, 2>>;
	std::map<node, size_t> nid;
	std::map<size_t, node> ns;
	std::vector<node> n;
	edges es;
	size_t id = 0;
	auto* pf = get_forest();
	if (!pf) return nodes_and_edges{ n, es };
	for (auto& it : pf->g) {
		nid[it.first] = id;
		// skip ids for one child ambig node
		id += it.second.size() == 1 ? 0 : it.second.size(); // ambig node ids;
		//DBG(assert(it.second.size()!= 0));
		id++;
	}
	for (auto& it : pf->g) {
		ns[nid[it.first]] = it.first;
		size_t k = 0;
		for (auto& pack : it.second) {
			if (it.second.size() > 1) {  //skipping if only one ambigous node, an optimization
				++k;
				ns[nid[it.first] + k] = it.first;
				es.emplace_back(nid[it.first], nid[it.first]+k);
			}
			for (auto& nn : pack) {
				if (nid.find(nn) == nid.end()) nid[nn] = id++; // for terminals, not seen before
				ns[nid[nn]] = nn;
				es.emplace_back(nid[it.first] + k, nid[nn]);
			}
		}
	}
	n.resize(id);
	for (auto& e : ns) n[e.first] = e.second;
	return nodes_and_edges{ n, es };
}

template <typename C, typename T>
bool parser<C, T>::result::inline_grammar_transformations(pgraph& g) {
	return inline_nodes(g, grammar_transformation_nts());
}

template <typename C, typename T>
std::set<size_t> parser<C, T>::result::grammar_transformation_nts() const {
	static const std::set<std::basic_string<C>> prefixes = {
		from_cstr<C>("__E_"), // ebnf prefix
		from_cstr<C>("__B_")  // binarization prefix
		//from_cstr<C>("__N_")  // negation prefix
	};
	return get_nts_by_prefixes(prefixes);
}

template <typename C, typename T>
std::set<size_t> parser<C, T>::result::get_nts_by_prefixes(
	const std::set<std::basic_string<C>>& prefixes) const
{
	std::set<size_t> r;
	const auto& g = p.get_grammar();
	for (const nonterminals<C, T>* t : { &g.get_nts(), g.runtime_nts() })
		if (t) for (size_t i = t->first_id();
			i < t->first_id() + t->size(); ++i)
			for (const auto& prefix : prefixes)
				if (t->get(i).find(prefix)
					!= std::basic_string<C>::npos)
				{
					// std::cout << "found prefix " << prefix << " in " << t->get(i) << std::endl;
					r.insert(i);
				}
	return r;
}

template <typename C, typename T>
bool parser<C, T>::result::inline_prefixed_nodes(pgraph& g,
	const std::basic_string<C>& prefix)
{
	return inline_nodes(g, get_nts_by_prefixes({ prefix }));
}

template <typename C, typename T>
bool parser<C, T>::result::inline_nodes(pgraph& g,
	const std::set<size_t>& nts_to_inline)
{
	//collect all nodes for replacement
	// replace_nodes() replaces only the nodes that are keys of g
	pnodes s;
	MC(inline_scan_steps = 0;)
	for (auto& kv : g) {
		MC(++inline_scan_steps;)
		const lit<C, T>& l = kv.first->first;
		if (l.nt() && nts_to_inline.find(l.n()) != nts_to_inline.end())
		{
			s.insert(s.end(), kv.first);
			// std::cout << "inserted node " << l.to_std_string() << std::endl;
		}
	}
	bool changed = f->replace_nodes(g, s);
	MC(if (measure_counters) {
		report().count(label::replace_nodes, f->last_replace_nodes);
		report().count(label::replacing_nodes,
			f->last_replacing_nodes);
		report().count(label::total_replacements,
			f->last_total_replacements);
	})
	return changed;
}

} // idni namespace
