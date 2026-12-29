// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__SHAPING_PROJECTION_H__
#define __IDNI__PARSER__SHAPING_PROJECTION_H__

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#include "parser.h"

namespace idni {

/// The children of each rule node after the shaping, from the rule
/// descriptions of the grammar
template <typename C, typename T>
struct shaping_projection {
	using element     = rule_element<C, T>;
	using alternative = rule_alternative<C, T>;
	using form        = typename element::form;
	using pnode       = typename parser<C, T>::pnode;
	static constexpr size_t many = std::numeric_limits<size_t>::max();

	/// One part of the children of a rule node after the shaping
	struct item {
		enum class kind {
			field, term, gap, seq, opt, rep, alt, lost, cond };
		kind k = kind::seq;
		/// field, gap, lost and cond: the nonterminal of the node. term:
		/// the class of a class terminal, else 0.
		size_t id = 0;
		/// field: the rule of the element. A path inline can put the node id
		/// in its place.
		size_t view = 0;
		/// field: the view is a class, so it reads text
		bool text = false;
		/// gap: the removed subtree holds only space, tab, CR or LF
		bool blank = false;
		/// term: false when the shaping trims the terminal
		bool kept = true;
		/// term: the code points, none for an unknown character
		std::vector<size_t> codes = {};
		std::string chars = {};
		/// rep: the least count
		uint8_t min = 0;
		/// lost: an inline of a rule inside its own inline. seq and alt:
		/// the inlined rule of this expansion, else 0.
		bool loop = false;
		size_t inl = 0;
		/// seq: the alternative is a conjunction. Its description holds
		/// only the first conjunct.
		bool conj = false;
		std::vector<item> sub = {};
	};
	using kind = typename item::kind;
	struct range { size_t lo = 0, hi = 0; };

	/// The enabled guards of a call. A guarded alternative of another guard
	/// is off. Null enables all alternatives.
	using guard_set = std::set<std::string>;

	shaping_projection(const grammar<C, T>& g, const char_class_fns<T>& cc,
		const rule_descriptions<C, T>& descs, const shaping_options& sh)
		: g_(&g), cc_(&cc), descs_(&descs), sh_(&sh)
	{
		fixed_point(blank_, [this](size_t id) { return blank_rule(id); });
	}
	/// A projection of @p g, with the descriptions and the shaping of @p g
	/// for a null @p descs or @p sh. An error when no descriptions exist.
	static idni::diagnostics::result<shaping_projection> make(
		const grammar<C, T>& g, const char_class_fns<T>& cc,
		const rule_descriptions<C, T>* descs = nullptr,
		const shaping_options* sh = nullptr)
	{
		idni::diagnostics::result<shaping_projection> r;
		if (!descs) descs = g.descriptions().get();
		if (!descs) return r.with_error(
			idni::diagnostics::code::invalid_argument,
			idni::parser_strings::messages
				::projection_need_rule_descriptions);
		return r.with_value(shaping_projection(g, cc, *descs,
			sh ? *sh : g.opt().shaping));
	}
	const rule_descriptions<C, T>& descriptions() const { return *descs_; }
	const shaping_options& shaping() const { return *sh_; }

	// ---- facts of a rule ----

	// a rule of the text stays a rule, also when the load derives a class
	bool is_class(size_t id) const {
		return cc_->is_fn(id) && !descs_->contains(id);
	}
	bool trims(size_t parent, size_t child) const {
		return trimmable_child<C, T>(pnode(g_->nt(parent), { 0, 0 }),
			pnode(g_->nt(child), { 0, 0 }), *sh_);
	}
	/// The trim step keeps the terminals of the node @p owner
	bool pre_keeps(size_t owner) const {
		return !sh_->to_trim_children.contains(owner)
			&& !sh_->to_trim_children_terminals.contains(owner);
	}
	/// The terminal trim keeps the terminals of the node @p up. It runs
	/// after the inline step, so @p up is the node that holds them then.
	bool post_keeps(size_t up) const {
		return !(sh_->trim_terminals
				&& !sh_->dont_trim_terminals_of.contains(up))
			&& !sh_->to_trim_children_terminals.contains(up);
	}
	/// A path inline can replace the node @p id with a node below it, and
	/// so drop the text around that node
	bool path_can_match(size_t id, const guard_set* guards = nullptr) const
	{
		for (const auto& p : sh_->to_inline)
			if (p.size() > 1 && p.front() == id
				&& matches(p, guards) != match::never) return true;
		return false;
	}
	static size_t code_of(T c) {
		if constexpr (std::is_same_v<T, char>)
			return static_cast<unsigned char>(c);
		else return static_cast<size_t>(c);
	}
	enum class match { never, some, each };
	/// The trees of the start of @p path where the path matches
	match matches(const std::vector<size_t>& path,
		const guard_set* guards = nullptr) const
	{
		// the node inline runs before the path inline, but it keeps the root
		if (path[0] != g_->get_start().n()
			&& node_to_inline<C, T>(pnode(g_->nt(path[0]), { 0, 0 }), *sh_))
			return match::never;
		match r = match::each;
		for (size_t i = 1; i != path.size(); ++i) {
			const size_t up = path[i - 1];
			// the node of a class with no description holds a terminal
			if (is_class(up)) return match::never;
			if (!descs_->contains(up)) {
				r = match::some;
				continue;
			}
			const range c = count_loops(
				project_in(up, { guards, false }), up, path[i]);
			if (c.hi == 0) return match::never;
			if (c.lo == 0) r = match::some;
		}
		return r;
	}
	/// The node that the path inlines put in the place of a node @p id:
	/// @p id, the end of the first path that can match when it matches in
	/// each tree, or nullopt when that path matches only in some trees.
	std::optional<size_t> path_end(size_t id,
		const guard_set* guards = nullptr) const
	{
		const auto ns = path_nodes(id, guards);
		if (!ns) return std::nullopt;
		return ns->back();
	}
	/// The nodes from @p id to its path end, by path_end(). With @p some,
	/// a path that matches only in some trees also counts.
	std::optional<std::vector<size_t>> path_nodes(size_t id,
		const guard_set* guards = nullptr, bool some = false) const
	{
		std::vector<size_t> r{ id };
		for (std::set<size_t> seen; seen.insert(r.back()).second;) {
			const std::vector<size_t>* next = nullptr;
			for (const auto& p : sh_->to_inline) {
				if (p.size() < 2 || p.front() != r.back()) continue;
				const match m = matches(p, guards);
				if (m == match::never) continue;
				if (m == match::some && !some) return std::nullopt;
				next = &p;
				break;
			}
			if (!next) break;
			r.insert(r.end(), next->begin() + 1, next->end());
		}
		return r;
	}
	/// The greatest fixed point: a cycle keeps the property
	template <typename F>
	void fixed_point(std::map<size_t, bool>& m, F test) const {
		for (const auto& [id, d] : *descs_) m[id] = true;
		for (bool changed = true; changed;) {
			changed = false;
			for (auto& [id, v] : m)
				if (v && !test(id)) v = false, changed = true;
		}
	}
	bool blank_rule(size_t id) const {
		for (const auto& a : descs_->at(id).alts)
			if (a.conjunction || !blank(a.elements)) return false;
		return true;
	}
	bool blank(const std::vector<element>& es) const {
		for (const auto& e : es) switch (e.f) {
		case form::terminal:
			for (const auto& l : e.text) {
				if (l.nt()) return false;
				if (l.is_null()) continue;
				const T c = l.t();
				if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
					return false;
			}
			break;
		case form::symbol:
			if (e.sym.nt() && !(blank_.contains(e.sym.n())
				&& blank_.at(e.sym.n()))) return false;
			break;
		case form::group: case form::optional: case form::repeat:
			for (const auto& a : e.alts)
				if (a.conjunction || !blank(a.elements)) return false;
			break;
		case form::lookahead: case form::negation: break;
		}
		return true;
	}

	// ---- the projection of the shaping ----

	/// The children of a node of @p rule, with the alternatives of
	/// @p guards and those with no guard
	item project(size_t rule, const guard_set* guards = nullptr) const {
		return project_in(rule, { guards, true });
	}
	static bool on(const alternative& a, const guard_set* guards) {
		return !guards || a.guard.empty() || guards->contains(a.guard);
	}

private:
	struct call;
	item project_in(size_t rule, const call& c) const {
		// the parse keeps the derivation of a rule of the text, so only
		// the node of a class with no description holds one terminal
		if (is_class(rule)) return { .k = kind::seq,
			.sub = { { .k = kind::term, .id = rule } } };
		std::vector<size_t> stack{ rule };
		return alts(rule, descs_->at(rule).alts, stack, c);
	}
	item alts(size_t rule, const std::vector<alternative>& as,
		std::vector<size_t>& stack, const call& c) const
	{
		std::vector<const alternative*> xs;
		for (const auto& x : as) if (on(x, c.guards)) xs.push_back(&x);
		if (xs.size() == 1) return seq(rule, *xs[0], stack, c);
		item a{ .k = kind::alt };
		for (const alternative* x : xs)
			a.sub.push_back(seq(rule, *x, stack, c));
		return a;
	}
	item seq(size_t rule, const alternative& x, std::vector<size_t>& stack,
		const call& c) const
	{
		item s{ .k = kind::seq, .conj = x.conjunction };
		for (const auto& e : x.elements) add(rule, e, s, stack, c);
		return s;
	}
	void add(size_t rule, const element& e, item& s,
		std::vector<size_t>& stack, const call& c) const
	{
		switch (e.f) {
		case form::lookahead: case form::negation: return;
		case form::terminal: {
			item t{ .k = kind::term,
				.kept = pre_keeps(rule) && post_keeps(stack.front()) };
			for (const auto& l : e.text)
				if (!l.nt() && !l.is_null()) {
					t.codes.push_back(code_of(l.t()));
					t.chars += to_std_string(l.t());
				}
			if (!t.codes.empty()) s.sub.push_back(std::move(t));
			return;
		}
		case form::symbol: {
			if (!e.sym.nt()) return;
			const size_t id = e.sym.n();
			if (trims(rule, id)) {
				s.sub.push_back({ .k = kind::gap, .id = id,
					.blank = blank_.contains(id) && blank_.at(id) });
				return;
			}
			if (node_to_inline<C, T>(pnode(g_->nt(id), { 0, 0 }), *sh_)) {
				if (is_class(id)) {
					s.sub.push_back({ .k = kind::term, .id = id,
						.kept = pre_keeps(id) && post_keeps(stack.front()) });
					return;
				}
				if (!descs_->contains(id)
					|| std::ranges::find(stack, id) != stack.end())
				{
					s.sub.push_back({ .k = kind::lost, .id = id,
						.loop = descs_->contains(id) });
					return;
				}
				stack.push_back(id);
				item x = alts(id, descs_->at(id).alts, stack, c);
				x.inl = id;
				s.sub.push_back(std::move(x));
				stack.pop_back();
				return;
			}
			const auto end = c.paths ? path_end(id, c.guards)
				: std::optional(id);
			if (!end) {
				s.sub.push_back({ .k = kind::cond, .id = id });
				return;
			}
			s.sub.push_back({ .k = kind::field, .id = *end, .view = id,
				.text = is_class(id) });
			return;
		}
		case form::group:
			if (e.alts.size() == 1 && !e.alts[0].conjunction) {
				for (const auto& x : e.alts[0].elements)
					add(rule, x, s, stack, c);
				return;
			}
			s.sub.push_back(alts(rule, e.alts, stack, c));
			return;
		case form::optional:
			s.sub.push_back({ .k = kind::opt,
				.sub = { alts(rule, e.alts, stack, c) } });
			return;
		case form::repeat:
			s.sub.push_back({ .k = kind::rep, .min = e.min,
				.sub = { alts(rule, e.alts, stack, c) } });
			return;
		}
	}

public:
	// ---- counts ----

	static size_t plus(size_t a, size_t b) {
		return a == many || b == many || a > many - b ? many : a + b;
	}
	/// @p loops: the count of each rule whose inline repeats inside itself
	static range count(const item& x, size_t id,
		const std::map<size_t, range>* loops = nullptr)
	{
		switch (x.k) {
		case kind::field:
			return x.id == id ? range{ 1, 1 } : range{ 0, 0 };
		case kind::lost: {
			if (!loops || !x.loop) return {};
			const auto it = loops->find(x.id);
			return it == loops->end() ? range{} : it->second;
		}
		case kind::term: case kind::gap: case kind::cond: return {};
		case kind::seq: {
			range r;
			for (const auto& s : x.sub) {
				const range c = count(s, id, loops);
				r = { plus(r.lo, c.lo), plus(r.hi, c.hi) };
			}
			return r;
		}
		case kind::opt: return { 0, count(x.sub[0], id, loops).hi };
		case kind::rep: {
			const range c = count(x.sub[0], id, loops);
			return { x.min ? c.lo : 0, c.hi ? many : 0 };
		}
		case kind::alt: {
			range r{ many, 0 };
			for (const auto& s : x.sub) {
				const range c = count(s, id, loops);
				r = { std::min(r.lo, c.lo), std::max(r.hi, c.hi) };
			}
			return r;
		}
		}
		return {};
	}
	/// The count of @p id in @p top, the projection of @p rule. The runtime
	/// lifts each inner node of an inline that repeats inside itself, so
	/// such an inline counts as its expansion, by a least fixed point.
	static range count_loops(const item& top, size_t rule, size_t id) {
		std::map<size_t, range> loops;
		std::map<size_t, const item*> at{ { rule, &top } };
		auto walk = [&](const auto& self, const item& x) -> void {
			if (x.k == kind::lost && x.loop)
				loops.emplace(x.id, range{ many, 0 });
			if (x.inl) at.emplace(x.inl, &x);
			for (const auto& s : x.sub) self(self, s);
		};
		walk(walk, top);
		if (loops.empty()) return count(top, id);
		for (size_t round = 0; round != 128; ++round) {
			bool changed = false;
			for (auto& [r, v] : loops) {
				const auto e = at.find(r);
				range c = e == at.end() ? range{}
					: count(*e->second, id, &loops);
				// round 0 gives each loop a value. An upper count that still
				// grows takes the safe bound many, and matches() reads only
				// whether a count is zero.
				if (round > 0 && c.hi > v.hi) c.hi = many;
				if (c.lo != v.lo || c.hi != v.hi) v = c, changed = true;
			}
			if (!changed) return count(top, id, &loops);
		}
		return { 0, many };
	}
private:
	/// The guards of a call, and false while a path inline is checked: the
	/// runtime matches a path before it inlines the paths below
	struct call { const guard_set* guards = nullptr; bool paths = true; };

	const grammar<C, T>* g_;
	const char_class_fns<T>* cc_;
	const rule_descriptions<C, T>* descs_;
	const shaping_options* sh_;
	/// True for a rule whose text is only space, tab, CR or LF
	std::map<size_t, bool> blank_ = {};
};

} // idni namespace
#endif // __IDNI__PARSER__SHAPING_PROJECTION_H__
