// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TGF__AST_GEN_H__
#define __IDNI__PARSER__TGF__AST_GEN_H__

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#include "parser.h"
#include "grammar_inspector.h"
#include "generator_names.h"

namespace idni {

template <typename C, typename T>
struct ast_writer {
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
		/// field, gap, lost and cond: the nonterminal of the node
		size_t id = 0;
		/// field: the rule whose view reads the node, after a path inline
		size_t view = 0;
		/// field: a class node, read as its text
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
		std::vector<item> sub = {};
	};
	using kind = typename item::kind;
	struct range { size_t lo = 0, hi = 0; };
	/// A node kind and the rule of its view
	struct part {
		size_t id, view;
		bool operator==(const part&) const = default;
	};

	enum class how { one, maybe, all, nth };
	struct field_plan {
		part f; how h; size_t n = 0;
		bool operator==(const field_plan&) const = default;
	};
	struct tuple_plan {
		std::vector<part> parts; bool repeat;
		bool operator==(const tuple_plan&) const = default;
	};
	struct literal_plan {
		size_t code; bool repeat; std::string name;
		bool operator==(const literal_plan&) const = default;
	};
	/// An alternative of the rule and the fixed fields of its children
	struct branch_plan {
		size_t n; std::vector<part> parts;
		bool operator==(const branch_plan&) const = default;
	};
	struct view_plan {
		std::vector<part> choice = {};
		std::vector<field_plan> fields = {};
		std::vector<tuple_plan> tuples = {};
		std::vector<literal_plan> literals = {};
		std::vector<branch_plan> branches = {};
		/// list and map: the item, and the named sequence between
		part item_part = { 0, 0 };
		size_t via = 0;
		bool is_list = false, is_map = false;
		part key = { 0, 0 }, value = { 0, 0 };
		/// map: the last value of a key in the place of its first entry
		bool last = false;
		/// the @api shape of the rule, and the decode profile of a string
		std::string shape = {}, decode = {};
		bool operator==(const view_plan&) const = default;
	};

	const grammar<C, T>& g;
	const char_class_fns<T>& cc;
	const std::vector<std::string>& enum_names;
	const std::string& parser;
	const std::string& ns;
	const rule_descriptions<C, T>& descs;
	const shaping_options& sh;
	const nonterminals<C, T>& names_;
	const std::map<size_t, api_override>& api_;
	/// The quote of each string rule and of its body
	std::map<size_t, T> quote_ = {};
	std::map<size_t, bool> blank_ = {}, chars_ = {};
	std::set<size_t> strings_ = {}, bodies_ = {};
	/// The body of each string rule, 0 for a body with no node
	std::map<size_t, size_t> body_ = {};
	/// A string rule whose body the shaping removes, and that body
	std::map<size_t, size_t> lost_body_ = {};
	/// The node kind of the view of each rule, after a path inline
	std::map<size_t, size_t> proj_ = {};
	std::map<size_t, std::string> types_ = {};
	std::map<size_t, view_plan> plans_ = {};
	/// false while a path inline is checked: the runtime matches a path
	/// before it inlines the paths below
	bool paths_ = true;
	/// The guards of the statements of the grammar
	std::set<std::string> guards_ = {};
	/// While a layout of one guard is planned: that guard. A guarded
	/// alternative of another guard is off then.
	const std::string* guard_ = nullptr;

	ast_writer(const grammar<C, T>& g_, const char_class_fns<T>& cc_,
		const nonterminals<C, T>& names, const std::vector<std::string>&
		enum_names_, const std::string& parser_, const std::string& ns_)
		: g(g_), cc(cc_), enum_names(enum_names_), parser(parser_),
		  ns(ns_), descs(*g_.descriptions()), sh(g_.opt().shaping),
		  names_(names), api_(g_.opt().api)
	{
		fixed_point(blank_, [this](size_t id) { return blank_rule(id); });
		for (const auto& [id, d] : descs)
			for (const auto& a : d.alts)
				if (!a.guard.empty()) guards_.insert(a.guard);
		fixed_point(chars_, [this](size_t id) { return chars_rule(id); });
		for (const auto& [id, d] : descs) {
			size_t b = 0;
			bool inlined = false;
			if (!string_shape(id, b, inlined)) continue;
			// a path at the rule keeps the text only when it ends at the
			// body. A path of some trees leaves only complete rule nodes.
			const auto end = path_end(id);
			if (!body_kept(id, b, inlined)
				|| (end && *end != id && (!b || *end != b)))
			{
				lost_body_[id] = b ? b : id;
				continue;
			}
			strings_.insert(id);
			body_[id] = inlined ? 0 : b;
			quote_[id] = *quote(descs.at(id).alts[0].elements[0]);
			if (b && !inlined) bodies_.insert(b), quote_[b] = quote_[id];
		}
	}

	// ---- facts of a rule ----

	// a rule of the text stays a rule, also when the load derives a class
	bool is_class(size_t id) const {
		return cc.is_fn(id) && !descs.contains(id);
	}
	bool trims(size_t parent, size_t child) const {
		return trimmable_child<C, T>(pnode(g.nt(parent), { 0, 0 }),
			pnode(g.nt(child), { 0, 0 }), sh);
	}
	/// The trim step keeps the terminals of the node @p owner
	bool pre_keeps(size_t owner) const {
		return !sh.to_trim_children.contains(owner)
			&& !sh.to_trim_children_terminals.contains(owner);
	}
	/// The terminal trim keeps the terminals of the node @p up. It runs
	/// after the inline step, so @p up is the node that holds them then.
	bool post_keeps(size_t up) const {
		return !(sh.trim_terminals && !sh.dont_trim_terminals_of.contains(up))
			&& !sh.to_trim_children_terminals.contains(up);
	}
	bool keeps_terminals(size_t rule) const {
		return pre_keeps(rule) && post_keeps(rule);
	}
	/// A path inline can replace the node @p id with a node below it, and
	/// so drop the text around that node
	bool path_can_match(size_t id) {
		const bool old = paths_;
		paths_ = false;
		bool r = false;
		for (const auto& p : sh.to_inline)
			if (p.size() > 1 && p.front() == id && matches(p) != match::never)
			{
				r = true;
				break;
			}
		paths_ = old;
		return r;
	}
	/// True when the shaping keeps each terminal below the node @p id,
	/// which the node @p up holds after the inline step
	bool keeps_text(size_t id, size_t up, std::set<size_t>& seen) {
		if (!pre_keeps(id) || !post_keeps(up)) return false;
		if (cc.is_fn(id) || !descs.contains(id)) return true;
		if (!seen.insert(id).second) return true;
		for (const auto& a : descs.at(id).alts)
			if (!keeps_text(id, a.elements, up, seen)) return false;
		return true;
	}
	bool keeps_text(size_t id, const std::vector<element>& es, size_t up,
		std::set<size_t>& seen)
	{
		for (const auto& e : es) switch (e.f) {
		case form::symbol: {
			if (!e.sym.nt()) break;
			const size_t c = e.sym.n();
			if (trims(id, c)) return false;
			const bool inl = node_to_inline<C, T>(pnode(g.nt(c), { 0, 0 }),
				sh);
			// the node inline runs before the path inline
			if (!inl && path_can_match(c)) return false;
			if (!keeps_text(c, inl ? up : c, seen)) return false;
			break;
		}
		case form::group: case form::optional: case form::repeat:
			for (const auto& a : e.alts)
				if (!keeps_text(id, a.elements, up, seen)) return false;
			break;
		default: break;
		}
		return true;
	}
	/// The shaping keeps the body @p b of the string @p rule and all its
	/// text. A body 0 is the repeat between the quotes.
	bool body_kept(size_t rule, size_t b, bool inlined) {
		std::set<size_t> seen;
		if (!b) return keeps_text(rule,
			{ descs.at(rule).alts[0].elements[1] }, rule, seen);
		return !trims(rule, b) && (inlined || !path_can_match(b))
			&& keeps_text(b, inlined ? rule : b, seen);
	}
	static size_t code_of(T c) {
		if constexpr (std::is_same_v<T, char>)
			return static_cast<unsigned char>(c);
		else return static_cast<size_t>(c);
	}
	enum class match { never, some, each };
	/// The trees of the start of @p path where the path matches
	match matches(const std::vector<size_t>& path) {
		// the node inline runs before the path inline, but it keeps the root
		if (path[0] != g.get_start().n()
			&& node_to_inline<C, T>(pnode(g.nt(path[0]), { 0, 0 }), sh))
			return match::never;
		match r = match::each;
		for (size_t i = 1; i != path.size(); ++i) {
			const size_t up = path[i - 1];
			// the node of a class holds a terminal only
			if (cc.is_fn(up)) return match::never;
			if (!descs.contains(up)) {
				r = match::some;
				continue;
			}
			const range c = count_loops(project(up), up, path[i]);
			if (c.hi == 0) return match::never;
			if (c.lo == 0) r = match::some;
		}
		return r;
	}
	/// The node that the path inlines put in the place of a node @p id:
	/// @p id, the end of the first path that can match when it matches in
	/// each tree, or nullopt when that path matches only in some trees.
	std::optional<size_t> path_end(size_t id) {
		const bool old = paths_;
		paths_ = false;
		std::optional<size_t> r = id;
		for (std::set<size_t> seen; r && seen.insert(*r).second;) {
			std::optional<size_t> next;
			for (const auto& p : sh.to_inline) {
				if (p.size() < 2 || p.front() != *r) continue;
				const match m = matches(p);
				if (m == match::never) continue;
				if (m == match::some) r = std::nullopt;
				else next = p.back();
				break;
			}
			if (!r || !next) break;
			r = next;
		}
		paths_ = old;
		return r;
	}
	/// The greatest fixed point: a cycle keeps the property
	template <typename F>
	void fixed_point(std::map<size_t, bool>& m, F test) {
		for (const auto& [id, d] : descs) m[id] = true;
		for (bool changed = true; changed;) {
			changed = false;
			for (auto& [id, v] : m)
				if (v && !test(id)) v = false, changed = true;
		}
	}
	bool blank_rule(size_t id) const {
		for (const auto& a : descs.at(id).alts)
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
	/// A class, or a rule of character text only
	bool is_chars(size_t id) const {
		return cc.is_fn(id) || (chars_.contains(id) && chars_.at(id));
	}
	bool chars_rule(size_t id) const {
		if (cc.is_fn(id)) return true;
		for (const auto& a : descs.at(id).alts)
			if (a.conjunction || !chars(a.elements)) return false;
		return true;
	}
	bool chars(const std::vector<element>& es) const {
		for (const auto& e : es) switch (e.f) {
		case form::terminal: break;
		case form::symbol:
			if (e.sym.nt() && !is_chars(e.sym.n())) return false;
			break;
		case form::group: case form::optional: case form::repeat:
			for (const auto& a : e.alts)
				if (a.conjunction || !chars(a.elements)) return false;
			break;
		case form::lookahead: case form::negation: return false;
		}
		return true;
	}
	/// A body of a string: one repeat of character text
	bool body_rule(size_t id) const {
		if (!descs.contains(id)) return false;
		const auto& as = descs.at(id).alts;
		return as.size() == 1 && !as[0].conjunction
			&& as[0].elements.size() == 1
			&& as[0].elements[0].f == form::repeat
			&& chars_of(as[0].elements[0].alts);
	}
	bool chars_of(const std::vector<alternative>& as) const {
		for (const auto& a : as)
			if (a.conjunction || !chars(a.elements)) return false;
		return true;
	}
	/// A quote character as one terminal
	static std::optional<T> quote(const element& e) {
		if (e.f != form::terminal || e.text.size() != 1
			|| e.text[0].nt() || e.text[0].is_null()) return std::nullopt;
		const T c = e.text[0].t();
		if (c != '"' && c != '\'' && c != '`') return std::nullopt;
		return c;
	}
	/// D B D: one quote character D around a body of character text.
	/// @p body gets the body rule, or 0 for a repeat between the quotes.
	bool string_shape(size_t rule, size_t& body, bool& inlined) {
		if (!keeps_terminals(rule)) return false;
		const auto& as = descs.at(rule).alts;
		if (as.size() != 1 || as[0].conjunction
			|| as[0].elements.size() != 3) return false;
		const auto& es = as[0].elements;
		const auto d0 = quote(es[0]), d1 = quote(es[2]);
		if (!d0 || d0 != d1) return false;
		const element& b = es[1];
		inlined = false;
		if (b.f == form::repeat && chars_of(b.alts)) return body = 0, true;
		if (b.f != form::symbol || !b.sym.nt()
			|| !body_rule(b.sym.n())) return false;
		body = b.sym.n();
		// an inlined body leaves its characters between the quotes
		inlined = node_to_inline<C, T>(pnode(g.nt(body), { 0, 0 }), sh);
		return true;
	}

	// ---- the projection of the shaping ----

	item project(size_t rule) {
		// the node of a derived class holds one terminal
		if (cc.is_fn(rule)) return { .k = kind::seq,
			.sub = { { .k = kind::term } } };
		std::vector<size_t> stack{ rule };
		return alts(rule, descs.at(rule).alts, stack);
	}
	bool on(const alternative& a) const {
		return !guard_ || a.guard.empty() || a.guard == *guard_;
	}
	item alts(size_t rule, const std::vector<alternative>& as,
		std::vector<size_t>& stack)
	{
		std::vector<const alternative*> xs;
		for (const auto& x : as) if (on(x)) xs.push_back(&x);
		if (xs.size() == 1) return seq(rule, xs[0]->elements, stack);
		item a{ .k = kind::alt };
		for (const alternative* x : xs)
			a.sub.push_back(seq(rule, x->elements, stack));
		return a;
	}
	item seq(size_t rule, const std::vector<element>& es,
		std::vector<size_t>& stack)
	{
		item s{ .k = kind::seq };
		for (const auto& e : es) add(rule, e, s, stack);
		return s;
	}
	void add(size_t rule, const element& e, item& s,
		std::vector<size_t>& stack)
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
			if (node_to_inline<C, T>(pnode(g.nt(id), { 0, 0 }), sh)) {
				if (cc.is_fn(id)) {
					s.sub.push_back({ .k = kind::term,
						.kept = pre_keeps(id) && post_keeps(stack.front()) });
					return;
				}
				if (!descs.contains(id)
					|| std::ranges::find(stack, id) != stack.end())
				{
					s.sub.push_back({ .k = kind::lost, .id = id,
						.loop = descs.contains(id) });
					return;
				}
				stack.push_back(id);
				item x = alts(id, descs.at(id).alts, stack);
				x.inl = id;
				s.sub.push_back(std::move(x));
				stack.pop_back();
				return;
			}
			const auto end = paths_ ? path_end(id) : std::optional(id);
			if (!end) {
				s.sub.push_back({ .k = kind::cond, .id = id });
				return;
			}
			s.sub.push_back({ .k = kind::field, .id = *end, .view = id,
				.text = is_class(*end) });
			return;
		}
		case form::group:
			if (e.alts.size() == 1 && !e.alts[0].conjunction) {
				for (const auto& x : e.alts[0].elements)
					add(rule, x, s, stack);
				return;
			}
			s.sub.push_back(alts(rule, e.alts, stack));
			return;
		case form::optional:
			s.sub.push_back({ .k = kind::opt,
				.sub = { alts(rule, e.alts, stack) } });
			return;
		case form::repeat:
			s.sub.push_back({ .k = kind::rep, .min = e.min,
				.sub = { alts(rule, e.alts, stack) } });
			return;
		}
	}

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
	static size_t places(const item& x, size_t id) {
		size_t n = x.k == kind::field && x.id == id;
		for (const auto& s : x.sub) n += places(s, id);
		return n;
	}
	/// The views of each node kind of the fields
	static void fields(const item& x,
		std::map<size_t, std::set<size_t>>& out)
	{
		if (x.k == kind::field) out[x.id].insert(x.view);
		for (const auto& s : x.sub) fields(s, out);
	}
	static const item* broken(const item& x) {
		if (x.k == kind::lost || x.k == kind::cond) return &x;
		for (const auto& s : x.sub)
			if (const item* l = broken(s)) return l;
		return nullptr;
	}
	/// The parts of a sequence, nested sequences flat, blank gaps and
	/// trimmed terminals out. A removed subtree with data gives nothing.
	static std::optional<std::vector<item>> data(const item& x) {
		std::vector<item> out;
		if (x.k != kind::seq) {
			if (x.k == kind::gap && !x.blank) return std::nullopt;
			if (x.k != kind::gap && (x.k != kind::term || x.kept))
				out.push_back(x);
			return out;
		}
		for (const auto& s : x.sub) {
			auto d = data(s);
			if (!d) return std::nullopt;
			out.insert(out.end(), d->begin(), d->end());
		}
		return out;
	}

	// ---- structural detection ----

	bool is_view_field(const item& x) const {
		return x.k == kind::field && !x.text && descs.contains(x.view);
	}
	static bool same(const item& a, const item& b) {
		return a.id == b.id && a.view == b.view;
	}
	/// I (P I)* with a fixed nonempty P: the item, or nothing
	std::optional<item> separated(const std::vector<item>& s) const {
		if (s.size() != 2 || !is_view_field(s[0]) || s[1].k != kind::rep
			|| s[1].min) return std::nullopt;
		const auto b = data(s[1].sub[0]);
		if (!b || b->size() < 2 || b->back().k != kind::field
			|| !same(b->back(), s[0])) return std::nullopt;
		for (size_t i = 0; i + 1 < b->size(); ++i)
			if ((*b)[i].k != kind::term || (*b)[i].codes.empty())
				return std::nullopt;
		return s[0];
	}
	/// I* or I+: the item, or nothing
	std::optional<item> repeated(const std::vector<item>& s) const {
		if (s.size() != 1 || s[0].k != kind::rep) return std::nullopt;
		const auto b = data(s[0].sub[0]);
		if (!b || b->size() != 1 || !is_view_field((*b)[0]))
			return std::nullopt;
		return (*b)[0];
	}
	static bool brackets(const std::string& l, const std::string& r) {
		return (l == "[" && r == "]") || (l == "{" && r == "}")
			|| (l == "(" && r == ")");
	}
	bool list_shape(const item& top, view_plan& p) {
		const auto s = data(top);
		if (!s) return false;
		auto found = [&p](const item& i) {
			p.item_part = { i.id, i.view };
			return true;
		};
		if (auto i = repeated(*s)) return found(*i);
		if (auto i = separated(*s)) return found(*i);
		const item* o = nullptr;
		if (s->size() == 1 && (*s)[0].k == kind::opt) o = &(*s)[0];
		else if (s->size() == 3 && (*s)[0].k == kind::term
			&& (*s)[2].k == kind::term && (*s)[1].k == kind::opt
			&& brackets((*s)[0].chars, (*s)[2].chars)) o = &(*s)[1];
		if (!o) return false;
		const auto b = data(o->sub[0]);
		if (!b) return false;
		if (auto i = separated(*b)) return found(*i);
		// L [S] R, where S => I (P I)* stays a node of its own
		if (s->size() != 3 || b->size() != 1 || !is_view_field((*b)[0])
			|| !descs.contains((*b)[0].id)) return false;
		const size_t via = (*b)[0].id;
		const auto vs = data(project(via));
		if (!vs) return false;
		if (auto i = separated(*vs)) return p.via = via, found(*i);
		return false;
	}
	/// An item with two required fields, and a key with a string shape
	bool map_shape(view_plan& p) {
		if (!descs.contains(p.item_part.id)) return false;
		const auto s = data(project(p.item_part.id));
		if (!s) return false;
		std::vector<part> f;
		for (const auto& x : *s) {
			if (x.k == kind::term) continue;
			if (!is_view_field(x)) return false;
			f.push_back({ x.id, x.view });
		}
		if (f.size() != 2 || f[0].id == f[1].id
			|| !reads_text(f[0].view)) return false;
		p.key = f[0], p.value = f[1];
		return true;
	}
	/// Alternatives that each hold one rule node
	bool choice(const item& top, view_plan& p) const {
		if (top.k != kind::alt) return false;
		std::vector<part> ps;
		for (const auto& a : top.sub) {
			const auto d = data(a);
			if (!d) return false;
			std::vector<item> f;
			for (const auto& x : *d) if (x.k != kind::term) f.push_back(x);
			if (f.size() != 1 || f[0].k != kind::field || f[0].text)
				return false;
			auto it = std::ranges::find(ps, f[0].id, &part::id);
			if (it == ps.end()) ps.push_back({ f[0].id, f[0].view });
			else if (it->view != f[0].view) return false;
		}
		p.choice = std::move(ps);
		return true;
	}
	/// An optional or a repeat of several fields that occur nowhere else
	void tuples(const item& top, view_plan& p, std::set<size_t>& done) const {
		if (top.k != kind::seq) return;
		for (const auto& x : top.sub) {
			if (x.k != kind::opt && x.k != kind::rep) continue;
			const auto b = data(x.sub[0]);
			if (!b) continue;
			std::vector<part> ps;
			bool ok = true;
			for (const auto& y : *b) {
				if (y.k == kind::term) continue;
				if (y.k != kind::field || places(top, y.id) != 1
					|| done.contains(y.id)) ok = false;
				else ps.push_back({ y.id, y.view });
			}
			if (!ok || ps.size() < 2) continue;
			for (const auto& q : ps) done.insert(q.id);
			p.tuples.push_back({ std::move(ps), x.k == kind::rep });
		}
	}
	/// An optional or a repeat of terminals only
	static bool literal(const item& x) {
		bool term = false;
		auto walk = [&term](const auto& self, const item& y) -> bool {
			if (y.k == kind::term) term = true;
			if (y.k == kind::field || y.k == kind::lost
				|| y.k == kind::cond) return false;
			for (const auto& s : y.sub) if (!self(self, s)) return false;
			return true;
		};
		return (x.k == kind::opt || x.k == kind::rep) && walk(walk, x)
			&& term;
	}
	static void literals_in(const item& x, std::vector<const item*>& out) {
		if (literal(x)) return out.push_back(&x);
		for (const auto& s : x.sub) literals_in(s, out);
	}
	static void codes_of(const item& x, const item* skip,
		std::vector<size_t>& out, bool& unknown, bool all = false)
	{
		if (&x == skip) return;
		if (x.k == kind::term && (x.kept || all)) {
			if (x.codes.empty()) unknown = true;
			out.insert(out.end(), x.codes.begin(), x.codes.end());
		}
		for (const auto& s : x.sub) codes_of(s, skip, out, unknown, all);
	}
	/// The form @p f is a part of the sequence @p s, also through the
	/// nested sequence of an inlined rule
	static bool in_seq(const item& s, const item& f) {
		for (const auto& x : s.sub)
			if (&x == &f || (x.k == kind::seq && in_seq(x, f))) return true;
		return false;
	}
	/// A character of the literal form @p f that occurs once in it and in
	/// no other kept terminal of the rule, so its count tells the form
	std::optional<size_t> marker(const item& top, const item& f) const {
		if (top.k != kind::seq || !in_seq(top, f)) return std::nullopt;
		const auto b = data(f.sub[0]);
		std::vector<size_t> own;
		if (!b || b->empty()) return std::nullopt;
		for (const auto& y : *b) {
			if (y.k != kind::term || y.codes.empty()) return std::nullopt;
			own.insert(own.end(), y.codes.begin(), y.codes.end());
		}
		bool unknown = false;
		std::vector<size_t> others;
		codes_of(top, &f, others, unknown);
		if (unknown) return std::nullopt;
		// a trimmed terminal in the form erases its count
		std::vector<size_t> every;
		codes_of(f.sub[0], nullptr, every, unknown, true);
		if (every.size() != own.size()) return std::nullopt;
		for (size_t c : own)
			if (std::ranges::count(own, c) == 1
				&& std::ranges::count(others, c) == 0) return c;
		return std::nullopt;
	}
	void literals(size_t rule, const item& top, view_plan& p,
		idni::diagnostics::report& rep, bool lost = false) const
	{
		using idni::parser_strings::label;
		using idni::parser_strings::messages;
		std::vector<const item*> forms;
		literals_in(top, forms);
		size_t opts = 0, reps = 0;
		for (const item* f : forms) {
			const bool repeat = f->k == kind::rep;
			const std::string name = repeat
				? "repeat_" + std::to_string(reps++)
				: "optional_" + std::to_string(opts++);
			if (auto code = lost ? std::nullopt : marker(top, *f))
				p.literals.push_back({ *code, repeat, name });
			else rep.warning(messages::ast_unrecoverable_literal, {
				{ label::rule, enum_names[rule] },
				{ label::name, name } });
		}
	}
	/// Alternatives whose children are fixed fields, each alternative with
	/// another sequence of kinds, so the kinds of the children tell it
	bool branches(const item& top, view_plan& p) const {
		if (top.k != kind::alt) return false;
		std::vector<branch_plan> bs;
		std::set<std::vector<size_t>> kinds;
		for (const auto& a : top.sub) {
			const auto d = data(a);
			if (!d) return false;
			branch_plan b{ bs.size(), {} };
			std::vector<size_t> ks;
			for (const auto& x : *d) {
				if (x.k == kind::term) continue;
				if (x.k != kind::field) return false;
				b.parts.push_back({ x.id, x.view });
				ks.push_back(x.id);
			}
			if (!kinds.insert(std::move(ks)).second) return false;
			bs.push_back(std::move(b));
		}
		p.branches = std::move(bs);
		return true;
	}
	/// The plan of all alternatives @p all reads each node that an accessor
	/// of @p one reads: a choice through a choice, a field or an alternative
	/// of that kind alone, `maybe` for `one`, a vector for each count.
	static bool covered(const view_plan& one, const view_plan& all) {
		auto in = [](const auto& xs, const auto& x) {
			// std::ranges::find of the MSVC library refuses a 16-byte struct
			return std::ranges::any_of(xs,
				[&x](const auto& y) { return y == x; });
		};
		for (const part& c : one.choice) {
			const bool ok = in(all.choice, c)
				|| std::ranges::any_of(all.fields, [&c](const field_plan& f) {
					return f.f == c && (f.h == how::one || f.h == how::maybe);
				})
				|| std::ranges::any_of(all.branches, [&c](const branch_plan& b) {
					return b.parts == std::vector<part>{ c }; });
			if (!ok) return false;
		}
		for (const field_plan& f : one.fields) {
			const bool single = f.h == how::one || f.h == how::maybe;
			auto it = std::ranges::find(all.fields, f.f, &field_plan::f);
			const bool ok = it == all.fields.end()
				? single && in(all.choice, f.f)
				: *it == f || it->h == how::all
					|| (single && it->h == how::maybe);
			if (!ok) return false;
		}
		for (const auto& t : one.tuples) if (!in(all.tuples, t)) return false;
		for (const auto& l : one.literals)
			if (!in(all.literals, l)) return false;
		for (const branch_plan& b : one.branches)
			if (std::ranges::none_of(all.branches, [&b](const branch_plan& a) {
				return a.parts == b.parts; })) return false;
		return !one.is_list || (all.is_list && all.is_map == one.is_map
			&& all.item_part == one.item_part && all.via == one.via
			&& all.key == one.key && all.value == one.value);
	}
	/// The projection needs an alternative of a rule that has none, so the
	/// rule has no node
	static bool impossible(const item& x) {
		if (x.k == kind::alt) return x.sub.empty()
			|| std::ranges::all_of(x.sub, impossible);
		return x.k == kind::seq && std::ranges::any_of(x.sub, impossible);
	}
	/// The plan of all alternatives. A rule gets no accessor when the
	/// alternatives with no guard, alone or with the alternatives of one
	/// guard, give a plan that the plan of all alternatives does not cover.
	view_plan plan(size_t rule, idni::diagnostics::report& rep) {
		using idni::parser_strings::label;
		using idni::parser_strings::messages;
		view_plan p = plan_all(rule, rep);
		if (guards_.empty() || !descs.contains(rule)
			|| broken(project(rule))) return p;
		// the empty guard is no guard of an alternative
		static const std::string none;
		std::vector<const std::string*> sets{ &none };
		for (const std::string& g : guards_) sets.push_back(&g);
		for (const std::string* g : sets) {
			guard_ = g;
			idni::diagnostics::report scratch;
			const bool same = impossible(project(rule))
				|| covered(plan_all(rule, scratch), p);
			guard_ = nullptr;
			if (same) continue;
			if (g->empty()) rep.warning(messages::ast_guard_layouts, {
				{ label::rule, enum_names[rule] } });
			else rep.warning(messages::ast_guard_layouts, {
				{ label::rule, enum_names[rule] },
				{ label::name, *g } });
			return {};
		}
		return p;
	}
	view_plan plan_all(size_t rule, idni::diagnostics::report& rep) {
		using idni::parser_strings::label;
		using idni::parser_strings::messages;
		view_plan p;
		const item top = project(rule);
		if (const item* l = broken(top)) {
			rep.warning(l->k == kind::cond ? messages::ast_conditional_path
				: messages::ast_lost_inline, {
				{ label::rule, enum_names[rule] },
				{ label::name, enum_names[l->id] } });
			return p;
		}
		if (choice(top, p)) return p;
		const bool alt = branches(top, p);
		std::set<size_t> done;
		if (list_shape(top, p)) {
			p.is_list = true;
			p.is_map = map_shape(p);
			done.insert(p.item_part.id);
		}
		tuples(top, p, done);
		literals(rule, top, p, rep);
		std::map<size_t, std::set<size_t>> fs;
		fields(top, fs);
		for (const auto& [id, views] : fs) {
			if (done.contains(id)) continue;
			const range r = count(top, id);
			const part f{ id, *views.begin() };
			// an accessor of an alternative reads each field of it
			if (alt && (views.size() > 1
				|| (r.hi != 1 && r.lo != r.hi && places(top, id) != 1)))
					continue;
			if (views.size() > 1) rep.warning(
				messages::ast_unrecoverable_field, {
				{ label::rule, enum_names[rule] },
				{ label::name, enum_names[id] } });
			else if (r.hi == 1) p.fields.push_back({ f,
				r.lo == 1 ? how::one : how::maybe });
			else if (r.lo == r.hi) p.fields.push_back({ f, how::nth, r.lo });
			else if (places(top, id) == 1)
				p.fields.push_back({ f, how::all });
			else rep.warning(messages::ast_unrecoverable_field, {
				{ label::rule, enum_names[rule] },
				{ label::name, enum_names[id] } });
		}
		return p;
	}
	const view_plan& plan_of(size_t rule, idni::diagnostics::report& rep) {
		if (auto it = plans_.find(rule); it != plans_.end())
			return it->second;
		view_plan p = plan(rule, rep);
		return plans_.emplace(rule, std::move(p)).first->second;
	}

	// ---- the @api overrides ----

	std::string name_of(size_t id) const {
		return to_std_string(names_.get(id));
	}
	/// The view of @p v has `text()`: a string or a body, with no @api
	/// shape that hides it
	bool reads_text(size_t v) const {
		const auto it = api_.find(v);
		return (strings_.contains(v) || bodies_.contains(v))
			&& (it == api_.end() || it->second.shape == "string");
	}
	bool excluded(size_t id) const {
		const auto it = api_.find(id);
		return it != api_.end() && it->second.shape.empty();
	}
	/// The error @p msg of the override of @p target, at the place of its
	/// directive when the override has one
	void api_error(idni::diagnostics::report& rep, std::string_view msg,
		size_t target, idni::parser_strings::id_t key,
		const std::string& value) const
	{
		using idni::parser_strings::label;
		const auto it = api_.find(target);
		if (it != api_.end() && it->second.place)
			rep.error(idni::diagnostics::code::invalid_argument, msg, {
				{ label::target, name_of(target) }, { key, value },
				{ label::line, it->second.place->first },
				{ label::col, it->second.place->second } });
		else rep.error(idni::diagnostics::code::invalid_argument, msg, {
			{ label::target, name_of(target) }, { key, value } });
	}
	void api_fault(idni::diagnostics::report& rep, std::string_view msg,
		size_t target, const std::string& option) const
	{
		api_error(rep, msg, target, idni::parser_strings::label::option,
			option);
	}
	/// The items of a list or a map: their part, and the field node that
	/// holds them, 0 for the node of the view
	struct site {
		part q; size_t via;
		bool operator==(const site&) const = default;
	};
	/// Calls @p f with @p top and with the projection of each field of it
	/// that occurs at most once, at one place
	template <typename F>
	void scopes(size_t rule, const item& top, F f) {
		f(top, 0);
		std::map<size_t, std::set<size_t>> fs;
		fields(top, fs);
		for (const auto& [id, views] : fs)
			if (id != rule && views.size() == 1 && *views.begin() == id
				&& descs.contains(id) && !is_class(id)
				&& places(top, id) == 1 && count(top, id).hi == 1)
			{
				const item sub = project(id);
				if (!broken(sub)) f(sub, id);
			}
	}
	/// The sites whose item @p ok accepts: the list that the detection
	/// finds, or a field at one place
	template <typename F>
	std::vector<site> sites(size_t rule, const item& top, F ok) {
		std::vector<site> out;
		scopes(rule, top, [&](const item& x, size_t via) {
			auto add = [&](const part& q, size_t v) {
				const site s{ q, v };
				if (ok(q) && std::ranges::none_of(out,
						[&s](const site& o) { return o == s; }))
					out.push_back(s);
			};
			view_plan l;
			if (list_shape(x, l) && !(via && l.via))
				add(l.item_part, via ? via : l.via);
			std::map<size_t, std::set<size_t>> fs;
			fields(x, fs);
			for (const auto& [id, views] : fs)
				if (views.size() == 1 && places(x, id) == 1)
					add({ id, *views.begin() }, via);
		});
		return out;
	}
	bool mentions(const item& x, const std::string& n) const {
		if (x.k == kind::field && name_of(x.view) == n) return true;
		return std::ranges::any_of(x.sub, [&](const item& s) {
			return mentions(s, n); });
	}
	bool mentions(size_t rule, const item& top, const std::string& n) {
		bool r = false;
		scopes(rule, top, [&](const item& x, size_t) {
			r = r || mentions(x, n); });
		return r;
	}
	/// The one field @p n of the item @p it, which occurs exactly once
	std::optional<part> single(const item& it, const std::string& n) const {
		std::map<size_t, std::set<size_t>> fs;
		fields(it, fs);
		std::optional<part> r;
		for (const auto& [id, views] : fs)
			for (size_t v : views) if (name_of(v) == n) {
				if (r || views.size() != 1) return std::nullopt;
				r = part{ id, v };
			}
		if (!r) return r;
		const range c = count(it, r->id);
		if (places(it, r->id) != 1 || c.lo != 1 || c.hi != 1)
			return std::nullopt;
		return r;
	}
	/// The plan of the @api shape of @p id. It reads the same shaped tree
	/// as the inferred plan, so the parser and the shaping stay the same.
	view_plan api_plan(size_t id, const api_override& o,
		idni::diagnostics::report& rep)
	{
		using idni::parser_strings::messages;
		view_plan p;
		p.shape = o.shape;
		auto opt = [&o](const std::string& key) {
			const auto it = o.options.find(key);
			return it == o.options.end() ? std::string() : it->second;
		};
		auto fault = [&](std::string_view msg, const std::string& option) {
			api_fault(rep, msg, id, option);
			return view_plan{};
		};
		const size_t k = proj_.at(id);
		if (sh.to_trim.contains(id) || (id != g.get_start().n()
			&& node_to_inline<C, T>(pnode(g.nt(id), { 0, 0 }), sh)))
			return fault(messages::api_no_node, o.shape);
		if (o.shape == "raw" || o.shape == "bool_true"
			|| o.shape == "bool_false" || o.shape == "null") return p;
		if (o.shape == "string") {
			if (lost_body_.contains(id))
				return fault(messages::api_text_removed, o.shape);
			if (!strings_.contains(id) && !bodies_.contains(id))
				return fault(messages::api_shape_mismatch, o.shape);
			p.decode = opt("decode");
			// the json escapes end at a double quote
			if (p.decode == "json" && quote_.at(id) != '"')
				return fault(messages::api_shape_mismatch, "decode");
			return p;
		}
		if (o.shape == "number") {
			std::set<size_t> seen;
			if (k != id || path_can_match(id) || !keeps_text(id, id, seen))
				return fault(messages::api_text_removed, o.shape);
			return p;
		}
		const item top = project(k);
		if (broken(top)) return fault(messages::api_shape_mismatch, o.shape);
		if (o.shape == "list") {
			const std::string e = opt("element");
			const auto s = sites(k, top, [&](const part& q) {
				return name_of(q.view) == e; });
			if (s.size() != 1) return fault(s.empty() && !mentions(k, top, e)
				? messages::api_no_field : messages::api_not_unique,
				"element");
			p.is_list = true;
			p.item_part = s[0].q, p.via = s[0].via;
			return p;
		}
		const std::string kn = opt("key"), vn = opt("value");
		auto holds = [&](const std::string& n) {
			return [&, n](const part& q) {
				return descs.contains(q.id) && mentions(project(q.id), n); };
		};
		const auto with_key = sites(k, top, holds(kn));
		if (with_key.empty()) return fault(messages::api_no_field, "key");
		std::vector<site> s;
		for (const site& x : with_key) if (holds(vn)(x.q)) s.push_back(x);
		if (s.empty()) return fault(messages::api_no_field, "value");
		if (s.size() > 1) return fault(messages::api_not_unique, "key");
		const item it = project(s[0].q.id);
		const auto key = single(it, kn), value = single(it, vn);
		if (!key) return fault(messages::api_bad_role, "key");
		if (!value || kn == vn) return fault(messages::api_bad_role, "value");
		if (lost_body_.contains(key->view))
			return fault(messages::api_text_removed, "key");
		if (!reads_text(key->view))
			return fault(messages::api_bad_role, "key");
		p.is_list = p.is_map = true;
		p.item_part = s[0].q, p.via = s[0].via;
		p.key = *key, p.value = *value;
		p.last = opt("duplicates") == "last";
		return p;
	}
	/// The views that the accessors of @p p read
	static std::vector<size_t> reads(const view_plan& p) {
		std::vector<size_t> r;
		for (const part& c : p.choice) r.push_back(c.view);
		for (const field_plan& f : p.fields) r.push_back(f.f.view);
		for (const auto& t : p.tuples)
			for (const part& q : t.parts) r.push_back(q.view);
		for (const auto& b : p.branches)
			for (const part& q : b.parts) r.push_back(q.view);
		if (p.is_list) r.push_back(p.item_part.view);
		if (p.is_map) r.push_back(p.key.view), r.push_back(p.value.view);
		return r;
	}

	// ---- the text ----

	std::string nt(size_t id) const {
		return parser + "_nonterminals::" + enum_names[id];
	}
	/// The base of a generated name. C++ reserves a name with `__` or
	/// with a leading `_`.
	std::string word(size_t id) const {
		const std::string& n = enum_names[id];
		if (n.starts_with('_') || n.find("__") != std::string::npos)
			return "rule_" + std::to_string(id);
		return n;
	}
	static std::string fold(std::string s) {
		for (size_t i; (i = s.find("__")) != std::string::npos;)
			s.erase(i, 1);
		return s;
	}
	/// A free name for @p want with no `__`, also after a suffix
	static std::string take(generator_names& names, const std::string& want)
	{
		std::string n = names.take(fold(want));
		while (n.find("__") != std::string::npos) n = names.take(fold(n));
		return n;
	}
	std::string type(size_t view) const {
		if (is_class(view)) return "std::string";
		auto it = types_.find(view);
		return it == types_.end() ? "node_view" : it->second;
	}
	/// The read of the child @p c of the part @p f
	std::string read(const part& f, const std::string& c) const {
		if (is_class(f.id)) return "support_::terminals(" + c + ")";
		return "support_::access::make<" + type(f.view) + ">(" + c + ")";
	}
	/// The body of `text()` of the view of @p id on a node @p k, or empty
	std::string text_of(size_t id, size_t k) const {
		if (strings_.contains(id)) {
			const size_t b = body_.at(id);
			if (k == id) return b ? "support_::terminals(support_::nth(t_, "
				+ nt(b) + ", 0))" : "support_::inner(t_)";
			return b && k == b ? "support_::terminals(t_)" : "";
		}
		if (k != id && strings_.contains(k)) return text_of(k, k);
		return bodies_.contains(k) ? "support_::terminals(t_)" : "";
	}
	std::set<std::string> reserved() const {
		std::set<std::string> seed = { "support_", "tref", "std", "idni",
			"node_view", "terminal_type", parser, parser + "_ast",
			parser + "_data", parser + "_nonterminals",
			parser + "_builders" };
		for (size_t b = 0, e = 0; b <= ns.size(); b = e + 2) {
			e = std::min(ns.find("::", b), ns.size());
			if (e > b) seed.insert(ns.substr(b, e - b));
		}
		return seed;
	}
	void view(size_t id, const view_plan& p, std::string& decls,
		std::string& defs) const
	{
		const std::string& v = types_.at(id);
		const size_t kind_id = proj_.at(id);
		std::set<std::string> seed = reserved();
		for (const auto& [i, t] : types_) seed.insert(t);
		seed.insert({ "ref", "from", "terminals", "text", "size", "at",
			"items", "entries", "find", "contains", "t_", "kind",
			"keyed_" });
		generator_names names;
		names.reset(std::move(seed));
		std::string d, f;
		std::string hidden;
		auto member = [&](const std::string& ret, const std::string& sig,
			const std::string& body, bool own = false)
		{
			(own ? hidden : d) += "\t" + ret + " " + sig + " const;\n";
			f += "inline " + ret + " " + v + "::" + sig + " const {\n"
				+ body + "}\n";
		};
		for (const part& c : p.choice) {
			const std::string n = word(c.view);
			const std::string child = "support_::nth(t_, " + nt(c.id)
				+ ", 0)";
			member("bool", take(names, "is_" + n) + "()",
				"\treturn " + child + " != nullptr;\n");
			member("::idni::diagnostics::result<" + type(c.view) + ">",
				take(names, "as_" + n) + "()",
				"\treturn support_::checked<" + type(c.view) + ">(" + child
					+ ", " + nt(c.id) + ");\n");
		}
		for (const auto& fp : p.fields) {
			const std::string n = word(fp.f.view), t = type(fp.f.view);
			const std::string first = "support_::nth(t_, " + nt(fp.f.id)
				+ ", 0)";
			switch (fp.h) {
			case how::one:
				member(t, take(names, n) + "()",
					"\treturn " + read(fp.f, first) + ";\n");
				break;
			case how::maybe:
				member("std::optional<" + t + ">", take(names, n) + "()",
					"\tconst tref c = " + first + ";\n"
					"\tif (!c) return std::nullopt;\n"
					"\treturn " + read(fp.f, "c") + ";\n");
				break;
			case how::all:
				member("std::vector<" + t + ">", take(names, n) + "()",
					"\tstd::vector<" + t + "> r;\n"
					"\tfor (const tref c : support_::all(t_, " + nt(fp.f.id)
						+ "))\n"
					"\t\tr.push_back(" + read(fp.f, "c") + ");\n"
					"\treturn r;\n");
				break;
			case how::nth:
				for (size_t i = 0; i != fp.n; ++i)
					member(t, take(names, n + "_" + std::to_string(i))
						+ "()", "\treturn " + read(fp.f, "support_::nth(t_, "
						+ nt(fp.f.id) + ", " + std::to_string(i) + ")")
						+ ";\n");
				break;
			}
		}
		for (const auto& b : p.branches) {
			std::string types, ids, parts;
			for (size_t i = 0; i != b.parts.size(); ++i) {
				const part& q = b.parts[i];
				types += (i ? ", " : "") + type(q.view);
				ids += (i ? ", " : "") + nt(q.id);
				parts += (i ? ", " : "")
					+ read(q, "c[" + std::to_string(i) + "]");
			}
			const std::string name = take(names, "alt_"
				+ std::to_string(b.n)) + "()";
			const std::string head = "\tstd::vector<tref> c;\n"
				"\tconst bool on = support_::branch(t_, { " + ids
				+ " }, c);\n";
			if (b.parts.empty()) {
				member("bool", name, head + "\treturn on;\n");
				continue;
			}
			const bool one = b.parts.size() == 1;
			const std::string t = one ? type(b.parts[0].view)
				: "std::tuple<" + types + ">";
			member("std::optional<" + t + ">", name, head
				+ "\tif (!on) return std::nullopt;\n"
				"\treturn " + (one ? parts : t + "(" + parts + ")")
				+ ";\n");
		}
		for (const auto& tp : p.tuples) {
			std::string n, types, ids, parts;
			const std::string m = std::to_string(tp.parts.size());
			for (size_t i = 0; i != tp.parts.size(); ++i) {
				const part& q = tp.parts[i];
				const std::string k = std::to_string(i);
				n += (i ? "_" : "") + word(q.view);
				types += (i ? ", " : "") + type(q.view);
				ids += (i ? ", " : "") + nt(q.id);
				parts += (i ? ", " : "") + read(q, tp.repeat
					? "c[i + " + k + "]" : "c[" + k + "]");
			}
			const std::string tup = "std::tuple<" + types + ">";
			const std::string head = "\tconst auto c = support_::among(t_, { "
				+ ids + " });\n";
			if (tp.repeat) member("std::vector<" + tup + ">",
				take(names, n) + "()", head
				+ "\tstd::vector<" + tup + "> r;\n"
				"\tfor (std::size_t i = 0; i + " + m + " <= c.size(); i += "
					+ m + ")\n"
				"\t\tr.emplace_back(" + parts + ");\n"
				"\treturn r;\n");
			else member("std::optional<" + tup + ">", take(names, n) + "()",
				head + "\tif (c.size() < " + m + ") return std::nullopt;\n"
				"\treturn " + tup + "(" + parts + ");\n");
		}
		for (const auto& lp : p.literals) {
			const std::string count = "support_::leaves(t_, "
				"static_cast<support_::terminal_type>("
				+ std::to_string(lp.code)
				+ "))";
			if (lp.repeat) member("std::size_t", take(names, lp.name) + "()",
				"\treturn " + count + ";\n");
			else member("bool", take(names, lp.name) + "()",
				"\treturn " + count + " != 0;\n");
		}
		const std::string base = p.via ? "support_::nth(t_, " + nt(p.via)
			+ ", 0)" : "t_";
		if (p.is_map) {
			const std::string kt = type(p.key.view), vt = type(p.value.view);
			const std::string e = "std::pair<" + kt + ", " + vt + ">";
			const std::string items = "\tfor (const tref c : support_::all("
				+ base + ", " + nt(p.item_part.id) + "))";
			const std::string key = read(p.key, "support_::nth(c, "
				+ nt(p.key.id) + ", 0)");
			const std::string value = read(p.value, "support_::nth(c, "
				+ nt(p.value.id) + ", 0)");
			const auto ko = api_.find(p.key.view);
			const bool decoded = ko != api_.end()
				&& ko->second.options.contains("decode");
			const std::string key_of = "\tconst auto key_of = [](const " + kt
				+ "& k) -> std::optional<std::string> {\n" + (decoded
				? "\t\tauto s = k.as_string();\n"
				  "\t\tif (!s.has_value()) return std::nullopt;\n"
				  "\t\treturn s.value();\n" : "\t\treturn k.text();\n")
				+ "\t};\n";
			// the key of each entry, decoded once, for the merge and find()
			const std::string ke = "std::vector<std::pair<std::optional<"
				"std::string>, " + e + ">>";
			if (p.last || decoded) {
				member(ke, "keyed_()", key_of + "\t" + ke + " r;\n" + items
					+ " {\n"
					"\t\tconst " + kt + " k = " + key + ";\n"
					"\t\tconst " + vt + " v = " + value + ";\n"
					"\t\tstd::optional<std::string> ks = key_of(k);\n"
					+ (p.last ? "\t\tconst auto same = std::ranges::find_if(r,\n"
					"\t\t\t[&](const auto& x) { return ks && x.first == ks; });\n"
					"\t\tif (same != r.end()) {\n"
					"\t\t\tsame->second.second = v;\n"
					"\t\t\tcontinue;\n"
					"\t\t}\n" : "") +
					"\t\tr.emplace_back(std::move(ks), " + e + "(k, v));\n"
					"\t}\n"
					"\treturn r;\n", true);
				member("std::vector<" + e + ">", "entries()",
					"\tstd::vector<" + e + "> r;\n"
					"\tfor (auto& x : keyed_()) r.push_back(std::move(x.second));\n"
					"\treturn r;\n");
			}
			else member("std::vector<" + e + ">", "entries()",
				"\tstd::vector<" + e + "> r;\n" + items + "\n"
				"\t\tr.emplace_back(" + key + ",\n"
				"\t\t\t" + value + ");\n"
				"\treturn r;\n");
			if (p.last || decoded) member("std::optional<" + vt + ">",
				"find(std::string_view key)",
				"\tfor (auto& x : keyed_())\n"
				"\t\tif (x.first == key) return x.second.second;\n"
				"\treturn std::nullopt;\n");
			else member("std::optional<" + vt + ">",
				"find(std::string_view key)",
				"\tfor (const auto& [k, v] : entries())\n"
				"\t\tif (k.text() == key) return v;\n"
				"\treturn std::nullopt;\n");
			member("bool", "contains(std::string_view key)",
				"\treturn find(key).has_value();\n");
		} else if (p.is_list) {
			const std::string t = type(p.item_part.view);
			const std::string items = "support_::all(" + base + ", "
				+ nt(p.item_part.id) + ")";
			member("std::vector<" + t + ">", "items()",
				"\tstd::vector<" + t + "> r;\n"
				"\tfor (const tref c : " + items + ")\n"
				"\t\tr.push_back(" + read(p.item_part, "c") + ");\n"
				"\treturn r;\n");
			member("std::size_t", "size()",
				"\treturn " + items + ".size();\n");
			member("std::optional<" + t + ">", "at(std::size_t i)",
				"\tconst auto c = " + items + ";\n"
				"\tif (i >= c.size()) return std::nullopt;\n"
				"\treturn " + read(p.item_part, "c[i]") + ";\n");
		}
		const bool text = p.shape.empty() || p.shape == "string";
		if (const std::string body = text_of(id, kind_id);
			text && !body.empty())
			member("std::string", "text()", "\treturn " + body + ";\n");
		if (!p.decode.empty()) member("::idni::diagnostics::result<"
			"std::string>", "as_string()", "\treturn support_::decode(text(), "
			+ std::string(p.decode == "json" ? "true" : "false") + ");\n");
		if (p.shape == "number") member("::idni::diagnostics::result<double>",
			"as_double()", "\treturn support_::to_double(terminals());\n");
		if (p.shape == "bool_true" || p.shape == "bool_false")
			member("bool", "as_bool()", "\treturn "
				+ std::string(p.shape == "bool_true" ? "true" : "false")
				+ ";\n");
		if (p.shape == "null") member("bool", "is_null()",
			"\treturn true;\n");
		decls += "struct " + v + " {\n"
			"\tfriend struct support_::access;\n"
			"\ttref ref() const { return t_; }\n"
			"\texplicit operator bool() const { return t_ != nullptr; }\n"
			"\tstatic ::idni::diagnostics::result<" + v + "> from(tref t);\n"
			"\tstd::string terminals() const {\n"
			"\t\treturn support_::terminals(t_);\n"
			"\t}\n" + d +
			"private:\n" + hidden +
			"\ttref t_ = nullptr;\n"
			"};\n\n";
		defs += "inline ::idni::diagnostics::result<" + v + "> " + v
			+ "::from(tref t) {\n"
			"\treturn support_::checked<" + v + ">(t, " + nt(kind_id)
				+ ");\n"
			"}\n" + f + "\n";
	}

	/// The views of all described rules, in id order. A fault of an @api
	/// override gives an error and no text.
	std::string views(idni::diagnostics::report& rep) {
		using idni::parser_strings::label;
		using idni::parser_strings::messages;
		generator_names names;
		names.reset(reserved());
		for (const auto& [id, d] : descs) {
			proj_[id] = path_end(id).value_or(id);
			if (!excluded(id)) types_[id] = take(names, word(id) + "_view");
		}
		std::map<size_t, view_plan> chosen;
		for (const auto& [id, d] : descs) {
			if (excluded(id)) continue;
			if (auto o = api_.find(id); o != api_.end())
				chosen[id] = api_plan(id, o->second, rep);
			else if (auto it = lost_body_.find(id); it != lost_body_.end()) {
				rep.warning(messages::ast_lost_string_body, {
					{ label::rule, enum_names[id] },
					{ label::name, enum_names[it->second] } });
				chosen[id] = {};
			}
			else {
				// a view on the node of a path end reads that node, so the
				// literal forms of the rule are gone
				if (proj_[id] != id) {
					const item top = project(id);
					view_plan raw;
					if (!broken(top)) literals(id, top, raw, rep, true);
				}
				chosen[id] = plan_of(proj_[id], rep);
			}
		}
		for (const auto& [id, o] : api_)
			if (!o.shape.empty() && !descs.contains(id))
				api_fault(rep, messages::api_shape_mismatch, id, o.shape);
		for (const auto& [id, p] : chosen)
			for (size_t v : reads(p)) if (excluded(v))
				api_error(rep, messages::api_excluded_needed, v,
					label::rule, name_of(id));
		if (rep.has_error()) return {};
		std::string fwd, decls, defs;
		for (const auto& [id, p] : chosen) {
			fwd += "struct " + types_[id] + ";\n";
			view(id, p, decls, defs);
		}
		return fwd + "\n" + decls + defs;
	}
};

/// The AST header of the parser @p p in the namespace @p ns. It includes
/// the parser header @p output.
template <typename C, typename T>
std::string ast_header(const grammar<C, T>& g,
	const grammar_inspector<C, T>& gi, const std::string& p,
	const std::string& ns, const std::string& output,
	const std::vector<std::string>& enum_names, const std::string& source,
	const std::string& guard, idni::diagnostics::report& rep)
{
	ast_writer<C, T> w(g, gi.cc_fns(), gi.nts(), enum_names, p, ns);
	const std::string views = w.views(rep);
	if (rep.has_error()) return {};
	std::stringstream os;
	os <<	"// This file is generated from a file " << source << " by\n"
		"//       https://github.com/IDNI/parser/src/tgf\n"
		"//\n"
		"#ifndef __" << guard << "_AST_H__\n"
		"#define __" << guard << "_AST_H__\n"
		"\n"
		"#include <algorithm>\n"
		"#include <cstddef>\n"
		"#include <initializer_list>\n"
		"#include <optional>\n"
		"#include <string>\n"
		"#include <string_view>\n"
		"#include <tuple>\n"
		"#include <utility>\n"
		"#include <vector>\n"
		"#include \"" << output << "\"\n"
		"#include \"utility/decimal.h\"\n"
		"\n";
	if (ns.size()) os << "namespace " << ns << " {\n\n";
	os <<	"namespace " << p << "_ast {\n"
		"\n"
		"using tref = ::idni::tref;\n"
		"\n"
		"namespace support_ {\n"
		"using tree = " << p << "::tree;\n"
		"using terminal_type = " << p << "_data::terminal_type;\n"
		"struct access {\n"
		"	template <typename V> static V make(tref t) {\n"
		"		V v;\n"
		"		v.t_ = t;\n"
		"		return v;\n"
		"	}\n"
		"};\n"
		"inline bool is(tref t, std::size_t nt) {\n"
		"	return t && tree::get(t).is(nt);\n"
		"}\n"
		"inline std::vector<tref> among(tref t,\n"
		"	std::initializer_list<std::size_t> nts)\n"
		"{\n"
		"	std::vector<tref> r;\n"
		"	if (t) for (const tref c : tree::get(t).get_children())\n"
		"		for (std::size_t nt : nts)\n"
		"			if (is(c, nt)) r.push_back(c);\n"
		"	return r;\n"
		"}\n"
		"inline std::vector<tref> all(tref t, std::size_t nt) {\n"
		"	return among(t, { nt });\n"
		"}\n"
		"inline tref nth(tref t, std::size_t nt, std::size_t i) {\n"
		"	const auto c = all(t, nt);\n"
		"	return i < c.size() ? c[i] : nullptr;\n"
		"}\n"
		"inline std::string terminals(tref t) {\n"
		"	return t ? tree::get(t).get_terminals() : std::string();\n"
		"}\n"
		"// the text between the first and the last child\n"
		"inline std::string inner(tref t) {\n"
		"	std::string r;\n"
		"	if (!t) return r;\n"
		"	const auto c = tree::get(t).get_children();\n"
		"	for (std::size_t i = 1; i + 1 < c.size(); ++i)\n"
		"		r += terminals(c[i]);\n"
		"	return r;\n"
		"}\n"
		"// true when the kinds of the nonterminal children are @p nts\n"
		"inline bool branch(tref t, std::initializer_list<std::size_t> nts,\n"
		"	std::vector<tref>& out)\n"
		"{\n"
		"	out.clear();\n"
		"	if (!t) return false;\n"
		"	for (const tref c : tree::get(t).get_children())\n"
		"		if (tree::get(c).value.first.nt()) out.push_back(c);\n"
		"	return std::equal(out.begin(), out.end(), nts.begin(), nts.end(),\n"
		"		[](tref c, std::size_t nt) { return is(c, nt); });\n"
		"}\n"
		"inline std::size_t leaves(tref t, terminal_type c) {\n"
		"	std::size_t n = 0;\n"
		"	if (t) for (const tref x : tree::get(t).get_children()) {\n"
		"		const auto& v = tree::get(x).value.first;\n"
		"		if (!v.nt() && !v.is_null() && v.t() == c) ++n;\n"
		"	}\n"
		"	return n;\n"
		"}\n"
		"template <typename V>\n"
		"::idni::diagnostics::result<V> checked(tref t, std::size_t nt) {\n"
		"	::idni::diagnostics::result<V> r;\n"
		"	if (is(t, " << p << "_nonterminals::__AMB__))\n"
		"		return r.with_error(\n"
		"			::idni::diagnostics::code::invalid_argument,\n"
		"			::idni::parser_strings::messages::ast_ambiguity_node);\n"
		"	if (!is(t, nt)) return r.with_error(\n"
		"		::idni::diagnostics::code::invalid_argument,\n"
		"		::idni::parser_strings::messages::ast_wrong_kind);\n"
		"	return r.with_value(access::make<V>(t));\n"
		"}\n"
		"inline ::idni::diagnostics::result<std::string> decode(\n"
		"	const std::string& s, bool json)\n"
		"{\n"
		"	if (json) return ::idni::escapes::decode(s, ::idni::escapes::json);\n"
		"	::idni::diagnostics::result<std::string> r;\n"
		"	return r.with_value(s);\n"
		"}\n"
		"inline ::idni::diagnostics::result<double> to_double(\n"
		"	const std::string& s)\n"
		"{\n"
		"	::idni::diagnostics::result<double> r;\n"
		"	double d = 0;\n"
		"	switch (::idni::parse_double(s, d)) {\n"
		"	case ::idni::double_text::no_number: return r.with_error(\n"
		"		::idni::diagnostics::code::invalid_argument,\n"
		"		::idni::parser_strings::messages::ast_not_a_number);\n"
		"	case ::idni::double_text::too_large: return r.with_error(\n"
		"		::idni::diagnostics::code::out_of_range,\n"
		"		::idni::parser_strings::messages::ast_number_range);\n"
		"	case ::idni::double_text::value: break;\n"
		"	}\n"
		"	return r.with_value(d);\n"
		"}\n"
		"} // namespace support_\n"
		"\n"
		"// the view of a node of a rule with no description\n"
		"struct node_view {\n"
		"	friend struct support_::access;\n"
		"	tref ref() const { return t_; }\n"
		"	explicit operator bool() const { return t_ != nullptr; }\n"
		"	std::size_t kind() const {\n"
		"		return t_ ? support_::tree::get(t_).get_nt() : 0;\n"
		"	}\n"
		"	std::string terminals() const {\n"
		"		return support_::terminals(t_);\n"
		"	}\n"
		"private:\n"
		"	tref t_ = nullptr;\n"
		"};\n"
		"\n"
		<< views <<
		"} // namespace " << p << "_ast\n";
	if (ns.size()) os << "\n} // " << ns << " namespace\n";
	os <<	"#endif // __" << guard << "_AST_H__\n";
	return os.str();
}

} // idni namespace
#endif // __IDNI__PARSER__TGF__AST_GEN_H__
