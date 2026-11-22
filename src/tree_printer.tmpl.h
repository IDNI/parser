// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TREE_PRINTER_TMPL_H__
#define __IDNI__PARSER__TREE_PRINTER_TMPL_H__

#include <algorithm>
#include <type_traits>
#include <utility>
#include "tree_printer.h"

namespace idni {

template <typename C, typename T>
idni::diagnostics::result<tree_printer<C, T>> tree_printer<C, T>::make(
	const grammar<C, T>& g, const rule_descriptions<C, T>* descs,
	const shaping_options* sh, const guard_set* guards)
{
	using idni::parser_strings::label;
	using idni::parser_strings::messages;
	idni::diagnostics::result<tree_printer> r;
	auto p = projection::make(g, grammar_inspector<C, T>(g).cc_fns(), descs,
		sh);
	if (!p.has_value()) return idni::diagnostics::result<tree_printer>(
		std::move(p).report());
	tree_printer t(g, std::move(p).value(),
		guards ? *guards : g.opt().enabled_guards);
	const auto& d = t.p_.descriptions();
	const auto& s = t.p_.shaping();
	const auto* gs = &t.guards_;
	std::set<size_t> lost, gaps;
	for (const auto& [id, _] : d) {
		t.forms_.emplace(id, t.compile(id, false));
		t.lost_gaps(t.p_.project(id, gs), gaps);
	}
	for (const auto& path : s.to_inline) {
		if (path.size() < 2 || t.chains_.contains(path.front())) continue;
		const auto ns = t.p_.path_nodes(path.front(), gs, true);
		if (!ns || ns->size() < 2) continue;
		std::vector<link> chain;
		for (size_t i = 0; i + 1 < ns->size(); ++i) {
			const size_t next = (*ns)[i + 1];
			chain.push_back({ (*ns)[i],
				t.p_.path_end(next, gs).value_or(ns->back()) });
			if (d.contains((*ns)[i]) && !t.wrapped_.contains((*ns)[i]))
				t.wrapped_.emplace((*ns)[i], t.compile((*ns)[i], true));
		}
		chain.push_back({ ns->back(), ns->back() });
		t.chains_.emplace(path.front(), std::move(chain));
	}
	std::set<size_t> changed;
	if (t.guards_ != g.opt().enabled_guards)
		t.tested_classes([&](size_t cls) {
			if (t.guards_change(cls)) changed.insert(cls);
		});
	for (size_t cls : changed)
		r.error(idni::diagnostics::code::invalid_argument,
			messages::printer_guard_class, { { label::rule, t.name(cls) } });
	if (!changed.empty()) return r;
	if constexpr (sizeof(T) > 1) {
		const grammar_inspector<C, T> gi(g);
		t.tested_classes([&](size_t cls) {
			if (!t.sets_.contains(cls) && t.ranged(cls))
				t.sets_.emplace(cls, gi.class_chars(cls, false));
		});
	}
	for (const auto& [id, f] : t.forms_)
		// a trimmed rule has no node, so it loses no choice of a node
		if (!s.to_trim.contains(id) && t.loses(f)) lost.insert(id);
	// a wrapped form writes the kept terminals of its rule as text
	for (const auto& [id, f] : t.wrapped_) if (t.loses(f)) lost.insert(id);
	for (size_t id : lost) r.warning(messages::printer_lost_choice, {
		{ label::rule, t.name(id) } });
	for (size_t gap : gaps) r.warning(messages::printer_lost_choice, {
		{ label::rule, t.name(gap) } });
	// a node with no description prints its children as they are
	const size_t amb = g.ambiguity_nt().n();
	std::set<size_t> seen;
	for (size_t i = 0; i != g.size(); ++i) {
		const auto h = g(i);
		if (!h.nt()) continue;
		const size_t id = h.n();
		if (id == amb || d.contains(id) || !seen.insert(id).second
			|| grammar_inspector<C, T>(g).cc_fns().is_fn(id)
			|| node_to_inline<C, T>(typename parser<C, T>::pnode(h,
				{ 0, 0 }), s)) continue;
		if (!t.p_.pre_keeps(id) || !t.p_.post_keeps(id)
			|| !s.to_trim.empty() || !s.to_trim_children.empty())
			r.warning(messages::printer_no_description, {
				{ label::rule, t.name(id) } });
	}
	return r.with_value(std::move(t));
}

template <typename C, typename T>
tree_printer<C, T>::tree_printer(const grammar<C, T>& g, projection p,
	guard_set guards) : g_(&g), p_(std::move(p)), guards_(std::move(guards))
{
	defaults();
}

// ---- the default text of a removed node ----

// A rule ends in the first pass where one of its alternatives holds only
// rules of earlier passes. So each default text has a finite derivation.
template <typename C, typename T>
void tree_printer<C, T>::defaults() {
	const auto& d = p_.descriptions();
	bool changed = true;
	for (size_t pass = 1; changed; ++pass) {
		changed = false;
		for (const auto& [id, desc] : d) {
			if (rank_.contains(id)) continue;
			for (const auto& a : desc.alts)
				if (projection::on(a, &guards_) && ends(a, pass)) {
					rank_[id] = pass, changed = true;
					break;
				}
		}
	}
	// a text reads only the texts of the rules of earlier passes
	std::vector<std::pair<size_t, size_t>> order;
	for (const auto& [id, pass] : rank_) order.emplace_back(pass, id);
	std::ranges::sort(order);
	for (const auto& [pass, id] : order)
		for (const auto& a : d.at(id).alts)
			if (projection::on(a, &guards_) && ends(a, pass)) {
				text_[id] = default_text(a.elements, pass);
				break;
			}
}

template <typename C, typename T>
bool tree_printer<C, T>::ends(const alternative_t& a, size_t pass) const {
	return !a.conjunction && ends(a.elements, pass);
}

template <typename C, typename T>
bool tree_printer<C, T>::ends(const std::vector<element_t>& es,
	size_t pass) const
{
	using form_t = typename element_t::form;
	for (const auto& e : es) switch (e.f) {
	case form_t::terminal: case form_t::lookahead: case form_t::negation:
		break;
	case form_t::symbol: {
		if (!e.sym.nt()) break;
		const auto it = rank_.find(e.sym.n());
		if (it == rank_.end() || it->second >= pass) return false;
		break;
	}
	case form_t::optional: break;
	case form_t::repeat:
		if (e.min == 0) break;
		[[fallthrough]];
	case form_t::group: {
		bool any = false;
		for (const auto& a : e.alts)
			if (projection::on(a, &guards_) && ends(a, pass)) {
				any = true;
				break;
			}
		if (!any) return false;
		break;
	}
	}
	return true;
}

template <typename C, typename T>
std::string tree_printer<C, T>::default_text(
	const std::vector<element_t>& es, size_t pass) const
{
	using form_t = typename element_t::form;
	std::string s;
	auto first = [&](const element_t& e) -> std::string {
		for (const auto& a : e.alts)
			if (projection::on(a, &guards_) && ends(a, pass))
				return default_text(a.elements, pass);
		return {};
	};
	for (const auto& e : es) switch (e.f) {
	case form_t::terminal:
		for (const auto& l : e.text)
			if (!l.nt() && !l.is_null()) put(l.t(), s);
		break;
	case form_t::symbol:
		if (e.sym.nt()) s += text_.at(e.sym.n());
		break;
	case form_t::group: s += first(e); break;
	case form_t::repeat: {
		const std::string x = first(e);
		for (size_t i = 0; i != e.min; ++i) s += x;
		break;
	}
	case form_t::optional: case form_t::lookahead: case form_t::negation:
		break;
	}
	return s;
}

/// True when the rule has one text only, so its removal loses nothing
template <typename C, typename T>
bool tree_printer<C, T>::fixed_text(size_t rule, std::set<size_t>& seen)
	const
{
	using form_t = typename element_t::form;
	const auto& d = p_.descriptions();
	if (!d.contains(rule) || !seen.insert(rule).second) return false;
	const alternative_t* one = nullptr;
	for (const auto& a : d.at(rule).alts)
		if (projection::on(a, &guards_)) {
			if (one || a.conjunction) return false;
			one = &a;
		}
	if (!one) return false;
	auto fixed = [&](const auto& self, const std::vector<element_t>& es)
		-> bool
	{
		for (const auto& e : es) switch (e.f) {
		case form_t::terminal: case form_t::lookahead:
		case form_t::negation: break;
		case form_t::symbol:
			if (e.sym.nt() && !fixed_text(e.sym.n(), seen)) return false;
			break;
		case form_t::group:
			if (e.alts.size() != 1 || e.alts[0].conjunction
				|| !self(self, e.alts[0].elements)) return false;
			break;
		case form_t::optional: case form_t::repeat: return false;
		}
		return true;
	};
	const bool r = fixed(fixed, one->elements);
	seen.erase(rule);
	return r;
}

// ---- the forms ----

template <typename C, typename T>
size_t tree_printer<C, T>::add(form& f, state s) const {
	f.states.push_back(std::move(s));
	return f.states.size() - 1;
}

/// The form of a node of @p rule. In a @p wrapped form, the node has only
/// the child of a path inline, so each terminal is text to write.
template <typename C, typename T>
typename tree_printer<C, T>::form tree_printer<C, T>::compile(size_t rule,
	bool wrapped) const
{
	form f;
	f.start = compile(p_.project(rule, &guards_), 0, f, wrapped, false);
	return f;
}

template <typename C, typename T>
size_t tree_printer<C, T>::compile(const item& x, size_t next, form& f,
	bool wrapped, bool conj) const
{
	using idni::parser_strings::messages;
	using op = typename state::op;
	auto removed_data = [&] {
		return add(f, { .o = op::fail,
			.error = messages::printer_removed_data });
	};
	switch (x.k) {
	case kind::term:
		if (x.codes.empty()) {
			if (!x.kept || wrapped) return removed_data();
			return add(f, { .o = op::any, .id = x.id, .next = next });
		}
		if (!x.kept || wrapped) {
			if (conj) return removed_data();
			return add(f, { .o = op::emit, .text = x.chars, .next = next });
		}
		for (size_t i = x.codes.size(); i-- > 0;)
			next = add(f, { .o = op::term, .code = x.codes[i],
				.next = next });
		return next;
	case kind::gap: {
		const auto it = text_.find(x.id);
		if (conj || it == text_.end()) return removed_data();
		return add(f, { .o = op::emit, .text = it->second, .next = next });
	}
	case kind::field:
		return add(f, { .o = op::node, .id = x.id, .view = x.view,
			.next = next });
	case kind::cond: {
		const auto ns = p_.path_nodes(x.id, &guards_, true);
		const size_t self = add(f, { .o = op::node, .id = x.id,
			.view = x.id, .next = next });
		if (!ns || ns->size() < 2) return self;
		const size_t end = add(f, { .o = op::node, .id = ns->back(),
			.view = x.id, .next = next });
		return add(f, { .o = op::split, .next = self, .alt = end });
	}
	case kind::lost:
		return add(f, { .o = op::fail,
			.error = messages::printer_lost_inline });
	case kind::seq:
		for (size_t i = x.sub.size(); i-- > 0;)
			next = compile(x.sub[i], next, f, wrapped, conj || x.conj);
		return next;
	case kind::alt: {
		size_t s = compile(x.sub.back(), next, f, wrapped, conj);
		for (size_t i = x.sub.size() - 1; i-- > 0;)
			s = add(f, { .o = op::split,
				.next = compile(x.sub[i], next, f, wrapped, conj),
				.alt = s });
		return s;
	}
	case kind::opt:
		return add(f, { .o = op::split,
			.next = compile(x.sub[0], next, f, wrapped, conj),
			.alt = next });
	case kind::rep: {
		// the loop tries one more item first, and a lap with no child
		// fails, so a body with no kept part runs the least count
		const size_t loop = add(f, { .o = op::split });
		const size_t body = compile(x.sub[0], loop, f, wrapped, conj);
		f.states[loop].next = body;
		f.states[loop].alt = next;
		size_t s = loop;
		for (size_t i = 0; i != x.min; ++i)
			s = compile(x.sub[0], s, f, wrapped, conj);
		return s;
	}
	}
	return next;
}

// ---- the warnings of lost choices ----

/// True when two matches of the form @p f take the same children and
/// write other text. The text between two children is the only part of
/// the output that two matches of the same children can make differ.
template <typename C, typename T>
bool tree_printer<C, T>::loses(const form& f) const {
	using op = typename state::op;
	auto moves = [](const state& x) {
		return x.o == op::emit || x.o == op::jump || x.o == op::split;
	};
	auto same = [this](const state& x, const state& y) {
		if (x.o == op::node || y.o == op::node)
			return x.o == y.o && x.id == y.id;
		if (x.o == op::any && y.o == op::any)
			return overlaps(x.id, y.id);
		if (x.o == op::any) return accepts(x.id, y.code);
		if (y.o == op::any) return accepts(y.id, x.code);
		return x.code == y.code;
	};
	// The texts from a state to each state that takes a child or ends. A
	// second text means two or more, so a set stops at two and the fixed
	// point ends also when a loop makes the text grow.
	using texts = std::vector<std::string>;
	const size_t n = f.states.size();
	std::vector<std::map<size_t, texts>> to(n);
	for (size_t i = 0; i != n; ++i)
		if (!moves(f.states[i])) to[i][i] = { std::string() };
	auto add = [](texts& ts, std::string t) {
		if (ts.size() == 2 || std::ranges::find(ts, t) != ts.end())
			return false;
		ts.push_back(std::move(t));
		return true;
	};
	for (bool changed = true; changed;) {
		changed = false;
		for (size_t i = 0; i != n; ++i) {
			const state& x = f.states[i];
			if (!moves(x)) continue;
			const std::string w = x.o == op::emit ? x.text : std::string();
			std::vector<size_t> next{ x.next };
			if (x.o == op::split) next.push_back(x.alt);
			for (size_t m : next) {
				const auto from = to[m];
				for (const auto& [v, ts] : from)
					for (const auto& t : ts)
						if (add(to[i][v], w + t)) changed = true;
			}
		}
	}
	// The pairs of two matches at the same child, and whether their texts
	// differ before it. Each triple enters once, so the walk ends.
	using pos = std::tuple<size_t, size_t, bool>;
	std::set<pos> seen{ { f.start, f.start, false } };
	std::vector<pos> todo{ { f.start, f.start, false } };
	while (!todo.empty()) {
		const auto [a, b, differs] = todo.back();
		todo.pop_back();
		for (const auto& [va, ta] : to[a])
			for (const auto& [vb, tb] : to[b]) {
				const state& x = f.states[va];
				const state& y = f.states[vb];
				if (x.o == op::fail || y.o == op::fail) continue;
				const bool d = differs || ta.size() > 1 || tb.size() > 1
					|| ta[0] != tb[0];
				if (x.o == op::accept || y.o == op::accept) {
					if (x.o == y.o && d) return true;
					continue;
				}
				if (!same(x, y)) continue;
				const pos p{ x.next, y.next, d };
				if (seen.insert(p).second) todo.push_back(p);
			}
	}
	return false;
}

/// True when the class @p cls takes the code point @p code. The class 0
/// and a class with no function take each code point.
template <typename C, typename T>
bool tree_printer<C, T>::accepts(size_t cls, size_t code) const {
	if (!cls) return true;
	const auto& cc = grammar_inspector<C, T>(*g_).cc_fns();
	const T c = static_cast<T>(code);
	if (const auto ps = cc.ps.find(cls);
		ps != cc.ps.end() && ps->second.contains(c)) return true;
	const auto fn = cc.fns.find(cls);
	return fn == cc.fns.end() || fn->second(c);
}

/// True when the classes @p a and @p b can take a same code point. For a
/// wide terminal type, a class with no known code ranges overlaps each
/// class, so the check can warn with no lost choice.
template <typename C, typename T>
bool tree_printer<C, T>::overlaps(size_t a, size_t b) const {
	if (!a || !b || a == b) return true;
	if constexpr (sizeof(T) == 1) {
		for (size_t c = 0; c != 256; ++c)
			if (accepts(a, c) && accepts(b, c)) return true;
		return false;
	}
	else {
		const auto x = sets_.find(a), y = sets_.find(b);
		if (x == sets_.end() || y == sets_.end()) return true;
		return !x->second.intersect(y->second).none();
	}
}

/// Calls @p fn with each class that a form tests at a terminal child. A
/// trimmed rule has no node, so its form tests nothing.
template <typename C, typename T>
template <typename F>
void tree_printer<C, T>::tested_classes(F&& fn) const {
	const auto& trimmed = p_.shaping().to_trim;
	for (const auto* fs : { &forms_, &wrapped_ })
		for (const auto& [id, f] : *fs)
			if (fs == &wrapped_ || !trimmed.contains(id))
				for (const state& x : f.states)
					if (x.o == state::op::any && x.id) fn(x.id);
}

/// True when the code ranges of the class @p cls are known with no test of
/// each code point
template <typename C, typename T>
bool tree_printer<C, T>::ranged(size_t cls) const {
	const grammar_inspector<C, T> gi(*g_);
	const auto& cc = gi.cc_fns();
	auto leaf = [&](size_t nt) {
		return cc.ranges.contains(nt) || cc.range_forms.contains(nt);
	};
	if (!cc.fns.contains(cls)) return false;
	if (leaf(cls)) return true;
	const auto x = gi.class_exprs().find(cls);
	if (x == gi.class_exprs().end()) return false;
	using ekind = typename cc_expr<T>::kind;
	auto known = [&](const auto& self, const cc_expr<T>& e) -> bool {
		if (e.k == ekind::fn) return e.nt != SIZE_MAX && leaf(e.nt);
		for (const auto& s : e.sub) if (!self(self, s)) return false;
		return true;
	};
	return known(known, x->second);
}

/// True when the derived class @p cls reads a production of a guard that the
/// printer and the grammar do not both enable. The grammar derives its
/// classes only for its own guards.
template <typename C, typename T>
bool tree_printer<C, T>::guards_change(size_t cls) const {
	const grammar_inspector<C, T> gi(*g_);
	const auto& cc = gi.cc_fns();
	if (!cc.is_derived(cls)) return false;
	const auto& on = g_->opt().enabled_guards;
	const auto& G = gi.G();
	std::set<size_t> seen{ cls };
	std::vector<size_t> todo{ cls };
	while (!todo.empty()) {
		const size_t nt = todo.back();
		todo.pop_back();
		for (size_t p = 0; p != G.size(); ++p) {
			if (!G[p].first.nt() || G[p].first.n() != nt
				|| gi.cc_char_prod_ids().contains(p)
				|| gi.regular_leaf_prod_ids().contains(p)) continue;
			if (const auto it = gi.grdm().find(p); it != gi.grdm().end()) {
				const std::string& name = gi.guards()[it->second];
				if (on.contains(name) != guards_.contains(name))
					return true;
			}
			for (const auto& conj : G[p].second)
				for (const auto& l : conj)
					if (l.nt() && (cc.is_derived(l.n())
						|| gi.cc_inner_nts().contains(l.n()))
						&& seen.insert(l.n()).second)
							todo.push_back(l.n());
		}
	}
	return false;
}

/// The removed rules with more than one text below @p x
template <typename C, typename T>
void tree_printer<C, T>::lost_gaps(const item& x, std::set<size_t>& gaps)
	const
{
	// a gap with no default text is an error of the print, no choice
	if (x.k == kind::gap && text_.contains(x.id)) {
		std::set<size_t> seen;
		if (!fixed_text(x.id, seen)) gaps.insert(x.id);
	}
	for (const auto& y : x.sub) lost_gaps(y, gaps);
}

// ---- the print ----

// The frames of the nodes on a stack, so the depth of the tree does not use
// the C++ stack
template <typename C, typename T>
idni::diagnostics::result<std::string> tree_printer<C, T>::print(tref t)
	const
{
	using op = typename state::op;
	result_t r;
	if (!t) return r.with_error(idni::diagnostics::code::invalid_argument,
		idni::parser_strings::messages::printer_no_tree);
	std::string out;
	std::vector<frame> st;
	if (!open(t, st, out, r)) return r;
	while (!st.empty()) {
		frame& fr = st.back();
		if (!fr.f) {
			if (fr.i == fr.ch.size()) { st.pop_back(); continue; }
			const tref c = fr.ch[fr.i++].t;
			if (!open(c, st, out, r)) return r;
			continue;
		}
		if (fr.i == fr.path.size()) { st.pop_back(); continue; }
		const auto [s, p] = fr.path[fr.i++];
		const state& x = fr.f->states[s];
		if (x.o == op::emit) out += x.text;
		else if (x.o == op::term || x.o == op::any)
			put(tree::get(fr.ch[p].t).value.first.t(), out);
		else if (x.o == op::node) {
			// a push moves the frames, so the entry is a copy
			const entry e = fr.ch[p];
			bool ok;
			if (e.chain) ok = wrap(*e.chain, e.at, e.t, st, out, r);
			else if (const auto c = chains_.find(x.view);
				x.view != x.id && c != chains_.end())
				ok = wrap(c->second, 0, e.t, st, out, r);
			else ok = open(e.t, st, out, r);
			if (!ok) return r;
		}
	}
	return r.with_value(std::move(out));
}

template <typename C, typename T>
idni::diagnostics::result<void> tree_printer<C, T>::print(std::ostream& os,
	tref t) const
{
	auto s = print(t);
	const bool ok = s.has_value();
	std::string text = ok ? std::move(s.value()) : std::string();
	idni::diagnostics::result<void> r(std::move(s).report());
	if (!ok) return r;
	os << text;
	return r.with_value();
}

/// Writes the terminal @p t, or pushes the frame of the node @p t
template <typename C, typename T>
bool tree_printer<C, T>::open(tref t, std::vector<frame>& st,
	std::string& out, result_t& r) const
{
	using idni::parser_strings::label;
	using idni::parser_strings::messages;
	const auto& v = tree::get(t);
	if (v.is_t()) {
		if (!v.value.first.is_null()) put(v.value.first.t(), out);
		return true;
	}
	const size_t id = v.get_nt();
	if (v.value.first == g_->ambiguity_nt()) {
		r.error(idni::diagnostics::code::invalid_argument,
			messages::printer_ambiguity_node);
		return false;
	}
	// a class node holds its terminal, else the shaping removed it
	if (grammar_inspector<C, T>(*g_).cc_fns().is_fn(id)
		&& v.children_size() == 0)
	{
		r.error(idni::diagnostics::code::invalid_argument,
			messages::printer_removed_data, { { label::rule, name(id) } });
		return false;
	}
	std::vector<entry> ch;
	for (tref c : v.children()) {
		const auto& cv = tree::get(c);
		if (cv.is_null()) continue;
		if (cv.is_t()) ch.push_back({ c, false,
			projection::code_of(cv.value.first.t()) });
		// an ambiguity child matches no form, so the parent names it
		else if (cv.value.first == g_->ambiguity_nt()) {
			r.error(idni::diagnostics::code::invalid_argument,
				messages::printer_ambiguity_node,
				{ { label::rule, name(id) } });
			return false;
		}
		else ch.push_back({ c, true, cv.get_nt() });
	}
	const auto it = forms_.find(id);
	if (it == forms_.end()) {
		st.push_back({ .rule = id, .ch = std::move(ch) });
		return true;
	}
	return match(it->second, id, std::move(ch), st, r);
}

/// The node @p t below the rule of chain[at], a path start or a node inside
/// the path
template <typename C, typename T>
bool tree_printer<C, T>::wrap(const std::vector<link>& chain, size_t at,
	tref t, std::vector<frame>& st, std::string& out, result_t& r) const
{
	if (at + 1 == chain.size()) return open(t, st, out, r);
	const size_t rule = chain[at].rule;
	const auto it = wrapped_.find(rule);
	if (it == wrapped_.end()) {
		r.error(idni::diagnostics::code::invalid_argument,
			idni::parser_strings::messages::printer_no_match,
			{ { idni::parser_strings::label::rule, name(rule) } });
		return false;
	}
	std::vector<entry> ch{ { t, true, chain[at].kind, &chain, at + 1 } };
	return match(it->second, rule, std::move(ch), st, r);
}

template <typename C, typename T>
bool tree_printer<C, T>::match(const form& f, size_t rule,
	std::vector<entry> ch, std::vector<frame>& st, result_t& r) const
{
	std::string_view failed;
	auto path = run(f, ch, failed);
	if (!path) {
		r.error(idni::diagnostics::code::invalid_argument, failed.empty()
			? idni::parser_strings::messages::printer_no_match : failed,
			{ { idni::parser_strings::label::rule, name(rule) } });
		return false;
	}
	st.push_back({ .f = &f, .rule = rule, .ch = std::move(ch),
		.path = std::move(*path) });
	return true;
}

/// The states and the child positions of the first match in the order of
/// the form: the first alternative, an optional present, a repeat with one
/// more item. A pair of a state and a position fails at its second visit.
template <typename C, typename T>
std::optional<std::vector<std::pair<size_t, size_t>>> tree_printer<C, T>::run(
	const form& f, const std::vector<entry>& ch,
	std::string_view& failed) const
{
	using op = typename state::op;
	struct step { size_t s, p; uint8_t k; };
	const size_t n = ch.size();
	std::vector<bool> seen(f.states.size() * (n + 1), false);
	std::vector<step> st{ { f.start, 0, 0 } };
	while (!st.empty()) {
		step& fr = st.back();
		const state& x = f.states[fr.s];
		if (fr.k == 0) {
			const size_t key = fr.s * (n + 1) + fr.p;
			if (seen[key]) { st.pop_back(); continue; }
			seen[key] = true;
			if (x.o == op::accept) {
				if (fr.p != n) { st.pop_back(); continue; }
				std::vector<std::pair<size_t, size_t>> path;
				for (const step& y : st) path.emplace_back(y.s, y.p);
				return path;
			}
			// the first part that cannot print names the error
			if (x.o == op::fail) {
				if (failed.empty()) failed = x.error;
				st.pop_back();
				continue;
			}
		}
		std::optional<step> to;
		const size_t p = fr.p;
		switch (x.o) {
		case op::term:
			if (fr.k == 0 && p < n && !ch[p].nt && ch[p].kind == x.code)
				to = step{ x.next, p + 1, 0 };
			break;
		case op::any:
			if (fr.k == 0 && p < n && !ch[p].nt
				&& accepts(x.id, ch[p].kind))
				to = step{ x.next, p + 1, 0 };
			break;
		case op::node:
			if (fr.k == 0 && p < n && ch[p].nt && ch[p].kind == x.id)
				to = step{ x.next, p + 1, 0 };
			break;
		case op::emit: case op::jump:
			if (fr.k == 0) to = step{ x.next, p, 0 };
			break;
		case op::split:
			if (fr.k < 2) to = step{ fr.k ? x.alt : x.next, p, 0 };
			break;
		case op::accept: case op::fail: break;
		}
		if (!to) { st.pop_back(); continue; }
		++fr.k;
		st.push_back(*to);
	}
	return std::nullopt;
}

template <typename C, typename T>
void tree_printer<C, T>::put(T c, std::string& out) {
	if constexpr (std::is_same_v<T, char>) out += c;
	else out += to_std_string(c);
}

template <typename C, typename T>
std::string tree_printer<C, T>::name(size_t id) const {
	return g_->nt(id).to_std_string();
}

} // idni namespace
#endif // __IDNI__PARSER__TREE_PRINTER_TMPL_H__
