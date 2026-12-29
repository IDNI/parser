// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The regular test of the loaded productions and their rewrite into
// expressions. A recursive part is a system of linear equations, solved with
//   D. N. Arden, "Delayed-logic and finite-state machines", 1961.

#include <optional>
#include <sstream>

#include "parser.h"

namespace idni {

template <typename C, typename T>
regular_info<T>& grammar<C, T>::regular() const { return regular(start); }

template <typename C, typename T>
regular_info<T>& grammar<C, T>::regular(const lit<C, T>& from) const {
	auto [it, fresh] = regular_.try_emplace(
		{ changes(), from.nt() ? from.n() : SIZE_MAX });
	if (!fresh) return it->second;
#ifdef __cpp_exceptions
	// a failed allocation keeps no partial analysis
	try {
#endif
		compute_regular(it->second, from);
#ifdef __cpp_exceptions
	} catch (...) {
		regular_.erase(it);
		throw;
	}
#endif
	return it->second;
}

template <typename C, typename T>
void grammar<C, T>::adopt_regular(const grammar& prototype) {
	// the number of a state is local to each grammar
	const size_t from = prototype.changes(), to = changes();
	for (const auto& [key, ri] : prototype.regular_)
		if (key.first == from) regular_.try_emplace({ to, key.second }, ri);
}

template <typename C, typename T>
const std::vector<bool>& grammar<C, T>::regular_dfa_rules(
	const lit<C, T>& from) const
{
	auto& ri = regular(from);
	if (ri.dfa_rules) return *ri.dfa_rules;
	// Earley and the DFA give a rule with complements only other spans, so
	// a rule that uses one, also in a group or a complement, stays with Earley.
	std::vector<bool> fixed(nts.size());
	for (const auto& [nt, e] : ri.exprs) fixed[nt] = true;
	auto fixed_lit = [&](const lit<C, T>& l) {
		return !l.nt() || nt_kinds(l.n())
			|| (l.n() < fixed.size() && fixed[l.n()]);
	};
	auto fixed_rule = [&](size_t nt) {
		for (size_t p : prod_ids_of_literal(this->nt(nt))) {
			bool positive = false;
			for (size_t c = 0; c != n_conjs(p); ++c) {
				const auto& conj = (*this)[p][c];
				positive = positive || !conj.neg;
				for (const auto& l : conj) if (!fixed_lit(l)) return false;
			}
			if (!positive) return false;
		}
		return true;
	};
	// a repetition helper uses itself, so the flags shrink to a fixpoint
	for (bool changed = true; changed; ) {
		changed = false;
		for (const auto& [nt, e] : ri.exprs)
			if (fixed[nt] && !fixed_rule(nt))
				fixed[nt] = false, changed = true;
	}
	return *(ri.dfa_rules = std::move(fixed));
}

template <typename C, typename T>
idni::diagnostics::result<void> grammar<C, T>::check_regular() const {
	namespace ps = idni::parser_strings;
	idni::diagnostics::result<void> r;
	if (opt_.regular.empty()) return r.with_value();
	const regular_info<T>& ri = regular();
	bool ok = true;
	for (size_t n : opt_.regular) {
		if (ri.is_regular(n)) continue;
		auto it = ri.reasons.find(n);
		ok = false;
		r.report().error(idni::diagnostics::code::invalid_argument,
			ps::messages::not_regular,
			{ { ps::label::name, to_std_string(nts.get(n)) },
			  { ps::label::value, it != ri.reasons.end() ? it->second
				: std::string("not reachable from the start") } });
	}
	if (!ok) return r;
	return r.with_value();
}

template <typename C, typename T>
size_t grammar<C, T>::regular_leaf_production(size_t nt) {
	if (auto it = regular_leaf_prods_.find(nt);
		it != regular_leaf_prods_.end()) return it->second;
	const size_t p = G.size();
	G.emplace_back(lit<C, T>(nt, &nts),
		std::vector<lits<C, T>>{ lits<C, T>{ { lit<C, T>(T()) } } });
#ifdef __cpp_exceptions
	// a failed allocation keeps no entry of a missing production
	try {
#endif
		regular_leaf_prod_ids_.insert(p);
		regular_leaf_prods_.emplace(nt, p);
#ifdef __cpp_exceptions
	} catch (...) {
		regular_leaf_prod_ids_.erase(p);
		G.pop_back();
		throw;
	}
#endif
	return p;
}

template <typename C, typename T>
void grammar<C, T>::compute_regular(regular_info<T>& ri,
	const lit<C, T>& from) const
{
	MC(++regular_analyses_;)
	using regular::expr;
	auto& rs = ri.store;
	auto name = [this](size_t n) { return to_std_string(nts.get(n)); };
	auto prods_of = [this](size_t n) -> const std::set<size_t>* {
		// Cached class matches do not define the language of the class.
		if (cc_fns.is_fn(n) && !cc_fns.is_derived(n)) return nullptr;
		return n < ntsm_by_nt.size() && !ntsm_by_nt[n].empty()
			? &ntsm_by_nt[n] : nullptr;
	};
	auto is_look = [this](size_t n) { return lookahead_prods_.contains(n); };
	// a lookaround references its argument, a class references nothing
	auto target = [&](const lit<C, T>& l) -> std::optional<size_t> {
		if (!l.nt()) return std::nullopt;
		size_t n = l.n();
		if (is_look(n)) {
			const lit<C, T>& a =
				G[lookahead_prods_.at(n).second].second[0][0];
			if (!a.nt()) return std::nullopt;
			n = a.n();
		}
		if (is_look(n) || !prods_of(n)) return std::nullopt;
		return n;
	};

	// the reference graph of the nonterminals reachable from the start
	std::vector<size_t> nodes;
	std::map<size_t, size_t> index;
	if (from.nt() && prods_of(from.n()))
		index.emplace(from.n(), 0), nodes.push_back(from.n());
	std::vector<std::vector<graph_edge>> out;
	for (size_t i = 0; i < nodes.size(); ++i) {
		std::vector<graph_edge> edges;
		for (size_t p : *prods_of(nodes[i]))
			for (const lits<C, T>& c : G[p].second)
				for (const lit<C, T>& l : c) {
					auto t = target(l);
					if (!t) continue;
					auto [it, fresh] = index.try_emplace(*t,
						nodes.size());
					if (fresh) nodes.push_back(*t);
					edges.push_back({ it->second, false });
				}
		out.push_back(std::move(edges));
	}
	ri.reachable.insert(nodes.begin(), nodes.end());
	const std::vector<size_t> comp = components(out);
	size_t ncomp = 0;
	for (size_t c : comp) ncomp = std::max(ncomp, c + 1);
	std::vector<std::vector<size_t>> members(ncomp);
	for (size_t i = 0; i != nodes.size(); ++i)
		members[comp[i]].push_back(nodes[i]);

	std::set<size_t> dynamic;
	for (const auto& [n, values] : opt_.dynamic)
		if (auto id = nts.find(n)) dynamic.insert(*id);
	for (const auto& [p, entry] : dynamic_)
		if (entry.l.nt()) dynamic.insert(entry.l.n());

	std::map<size_t, regular::char_set> class_sets;
	auto chars_of = [&](size_t n) -> const regular::char_set& {
		if (auto it = class_sets.find(n); it != class_sets.end())
			return it->second;
		const size_t before = ri.class_tests;
		regular::char_set s = class_chars(n, class_sets, ri.class_tests,
			false);
		class_tests_ += ri.class_tests - before;
		if (s.none()) ri.empty_classes.insert(n);
		return class_sets.insert_or_assign(n, std::move(s)).first->second;
	};
	std::map<size_t, bool> open_of;
	auto open_above = [&](size_t n) {
		if (auto it = open_of.find(n); it != open_of.end()) return it->second;
		return open_of[n] = class_open_above(n);
	};
	// the characters that a lookaround lets through
	auto look_set = [&](size_t n) {
		const auto& [k, lp] = lookahead_prods_.at(n);
		const lit<C, T>& a = G[lp].second[0][0];
		// many lookarounds share an argument, so its set is made once
		regular::char_set s = !a.nt() ? regular::char_set::of(
				regular::store<T>::to_code(a.t()))
			: cc_fns.is_fn(a.n()) && !is_look(a.n())
				? chars_of(a.n()) : chars_of(n);
		if (k == lookahead::not_ahead || k == lookahead::not_behind)
			s = s.complement(regular::store<T>::max_code);
		return std::pair{ k, std::move(s) };
	};
	auto lit_expr = [&](const lit<C, T>& l) -> expr {
		if (l.is_null()) return rs.epsilon();
		if (!l.nt()) return rs.set(regular::char_set::of(
			regular::store<T>::to_code(l.t())));
		const size_t n = l.n();
		if (is_look(n)) {
			auto [k, s] = look_set(n);
			return k == lookahead::ahead || k == lookahead::not_ahead
				? rs.ahead(std::move(s)) : rs.behind(std::move(s));
		}
		if (cc_fns.is_eof_fn(n))
			return rs.ahead(regular::char_set::at_edge());
		if (auto it = ri.exprs.find(n); it != ri.exprs.end())
			return it->second;
		return rs.set(chars_of(n));
	};
	auto prod_expr = [&](size_t p) {
		std::vector<expr> cs;
		for (size_t ci = 0; ci != G[p].second.size(); ++ci) {
			const lits<C, T>& c = G[p].second[ci];
			std::vector<expr> xs;
			for (const lit<C, T>& l : c) xs.push_back(lit_expr(l));
			// a prefix test is the complement of its body and any tail
			if (negation_prefix(p, ci)) xs.push_back(free_tail(rs));
			// a suffix test is its body after any head, or after a head
			// that ends with the boundary
			expr x = rs.seq(xs);
			if (const suffix_test* t = suffix_of(p, ci))
				x = !t->optional() ? rs.seq({ free_tail(rs), x })
					: rs.alt({ x, rs.seq({ free_tail(rs),
						lit_expr(t->boundary), x }) });
			cs.push_back(c.neg ? rs.neg(x) : x);
		}
		return rs.conj(std::move(cs));
	};
	// The item engine keeps the items of each conjunct alone, and an item
	// waits before a lookaround that fails. A fold of the store drops both,
	// so the live form comes from the productions.
	auto lit_live = [&](const lit<C, T>& l) -> expr {
		if (l.nt() && (is_look(l.n()) || cc_fns.is_eof_fn(l.n())))
			return rs.epsilon();
		if (l.nt())
			if (auto it = ri.live.find(l.n()); it != ri.live.end())
				return it->second;
		return lit_expr(l);
	};
	// an item inside literal j has read the literals before it
	auto seq_live = [&](const lits<C, T>& c) {
		std::vector<expr> done, alts;
		for (const lit<C, T>& l : c) {
			std::vector<expr> xs(done);
			xs.push_back(lit_live(l));
			alts.push_back(rs.seq(xs));
			done.push_back(lit_expr(l));
		}
		alts.push_back(rs.seq(done));
		return rs.alt(std::move(alts));
	};
	// a production with negated conjuncts only completes outside of them
	auto prod_live = [&](size_t p) {
		std::vector<expr> cs;
		bool positive = false;
		for (size_t ci = 0; ci != G[p].second.size(); ++ci) {
			const lits<C, T>& c = G[p].second[ci];
			// each string is a prefix of a match after a free head
			cs.push_back(suffix_of(p, ci) ? free_tail(rs)
				: seq_live(c));
			positive |= !c.neg;
		}
		if (!positive) cs.push_back(prod_expr(p));
		return rs.alt(std::move(cs));
	};
	// With no conjunction, no lookaround and no rule of the empty language,
	// the item engine keeps the correct prefix property. A cycle with the
	// empty language shows only after its solve.
	auto needs_live = [&](size_t p, const std::set<size_t>& cycle) {
		const auto& cj = G[p].second;
		if (cj.size() != 1 || cj[0].neg) return true;
		for (const lit<C, T>& l : cj[0]) {
			if (l.nt() && cycle.contains(l.n())) continue;
			if ((l.nt() && (is_look(l.n()) || cc_fns.is_eof_fn(l.n())
					|| ri.live.contains(l.n())))
				|| lit_expr(l) == rs.empty_set()) return true;
		}
		return false;
	};

	// components() numbers the callers first, so callees come from the end
	for (size_t ci = ncomp; ci-- > 0; ) {
		const std::vector<size_t>& m = members[ci];
		const std::set<size_t> cs(m.begin(), m.end());
		bool recursive = false, left = false, right = false;
		std::string reason;
		size_t at = m[0];
		auto fail = [&](size_t h, std::string why) {
			if (reason.empty()) reason = std::move(why), at = h;
		};
		// the place of the one recursive reference of each production
		std::map<size_t, size_t> ref_at;
		for (size_t h : m) {
			if (dynamic.contains(h))
				fail(h, "dynamic: rules grow at parse time");
			for (size_t p : *prods_of(h)) {
				const auto& cj = G[p].second;
				for (const lits<C, T>& c : cj) {
					std::vector<size_t> refs;
					for (size_t i = 0; i != c.size(); ++i) {
						if (!c[i].nt()) continue;
						const size_t n = c[i].n();
						if (is_look(n)) {
							if (open_above(n)) {
								fail(h, "a lookaround in " + name(h)
									+ " can read a value above U+10FFFF");
								continue;
							}
							auto t = target(c[i]);
							auto it = lookahead_rejects_.find(n);
							if (t && cs.contains(*t)) fail(h,
								"recursion inside a lookaround in "
								+ name(h));
							else if (it != lookahead_rejects_.end())
								fail(h, "a lookaround over more than "
									"one character in " + name(h)
									+ ": " + it->second);
							// the store has one-character lookarounds only
							else if (long_lookaheads_.contains(n))
								fail(h, "a lookahead over a regular rule "
									"of more than one character in "
									+ name(h));
							continue;
						}
						if (cs.contains(n)) refs.push_back(i);
						else if (prods_of(n)) {
							if (!ri.is_regular(n)) fail(h, "references "
								+ name(n) + ", which is not regular");
						} else if (!cc_fns.is_fn(n))
							fail(h, "undefined " + name(n));
						else if (open_above(n)) fail(h, "the class " + name(n)
							+ " can read a value above U+10FFFF");
					}
					if (refs.empty()) continue;
					recursive = true;
					if (c.neg) fail(h, "recursion through ~ in "
						+ name(h));
					else if (cj.size() > 1) fail(h,
						"recursion through & in " + name(h));
					else if (refs.size() > 1) fail(h, "more than one "
						"recursive reference in one sequence of "
						+ name(h));
					else if (c.size() == 1 || refs[0] + 1 == c.size()
							|| refs[0] == 0) {
						if (c.size() > 1)
							(refs[0] == 0 ? left : right) = true;
						ref_at[p] = refs[0];
					} else fail(h, "self-embedding: "
						+ name(c[refs[0]].n())
						+ " in the middle of a rule of " + name(h));
				}
			}
		}
		if (left && right) fail(m[0],
			"left and right recursion in one cycle (self-embedding)");
		if (!reason.empty()) {
			for (size_t h : m) ri.reasons[h] = h == at ? reason
				: "in a cycle with " + name(at) + ": " + reason;
			continue;
		}
		bool live = false;
		for (size_t h : m)
			for (size_t p : *prods_of(h)) live = live || needs_live(p, cs);
		if (!recursive) {
			std::vector<expr> alts, lives;
			for (size_t p : *prods_of(m[0])) {
				alts.push_back(prod_expr(p));
				if (live) lives.push_back(prod_live(p));
			}
			ri.exprs[m[0]] = rs.alt(std::move(alts));
			if (live) ri.live[m[0]] = rs.alt(std::move(lives));
			continue;
		}
		// X = sum of a(Y) Y | b, or of Y a(Y) | b when left-linear
		auto cat = [&](expr a, expr b) {
			return left ? rs.cat(b, a) : rs.cat(a, b);
		};
		using row = std::map<size_t, expr>;
		using system = std::map<size_t, std::pair<row, expr>>;
		// Gaussian elimination, Arden's lemma for each own variable
		auto solve = [&](system& eq, std::map<size_t, expr>& out) {
			for (size_t i = 0; i != m.size(); ++i) {
				auto& [coef, konst] = eq[m[i]];
				if (auto it = coef.find(m[i]); it != coef.end()) {
					const expr loop = rs.star(it->second);
					coef.erase(it);
					for (auto& [v, a] : coef) a = cat(loop, a);
					konst = cat(loop, konst);
				}
				for (size_t j = i + 1; j != m.size(); ++j) {
					auto& [cy, ky] = eq[m[j]];
					auto it = cy.find(m[i]);
					if (it == cy.end()) continue;
					const expr k = it->second;
					cy.erase(it);
					for (const auto& [v, a] : coef) {
						auto [jt, fresh] = cy.try_emplace(v,
							rs.empty_set());
						jt->second = rs.alt({ jt->second, cat(k, a) });
					}
					ky = rs.alt({ ky, cat(k, konst) });
				}
			}
			for (size_t i = m.size(); i-- > 0; ) {
				const auto& [coef, konst] = eq[m[i]];
				std::vector<expr> parts{ konst };
				for (const auto& [v, a] : coef)
					parts.push_back(cat(a, out.at(v)));
				out[m[i]] = rs.alt(std::move(parts));
			}
		};
		auto rest_of = [&](size_t p, size_t at) {
			lits<C, T> rest;
			for (size_t i = 0; i != G[p].second[0].size(); ++i)
				if (i != at) rest.push_back(G[p].second[0][i]);
			return rest;
		};
		system eq;
		for (size_t h : m) {
			row coef;
			std::vector<expr> konst;
			for (size_t p : *prods_of(h)) {
				auto r = ref_at.find(p);
				if (r == ref_at.end()) {
					konst.push_back(prod_expr(p));
					continue;
				}
				std::vector<expr> rest;
				for (const lit<C, T>& l : rest_of(p, r->second))
					rest.push_back(lit_expr(l));
				auto [it, fresh] = coef.try_emplace(
					G[p].second[0][r->second].n(), rs.empty_set());
				it->second = rs.alt({ it->second, rs.seq(rest) });
			}
			eq[h] = { std::move(coef), rs.alt(std::move(konst)) };
		}
		solve(eq, ri.exprs);
		// A cycle with no base case has the empty language, but the item
		// engine still advances its items.
		for (size_t h : m) live = live || ri.exprs.at(h) == rs.empty_set();
		if (!live) continue;
		// Right-linear: X = a Y lives in a, then in Y after a. Left-linear:
		// X = Y a lives in Y, then in a after Y, and Y is solved above.
		system leq;
		for (size_t h : m) {
			row coef;
			std::vector<expr> konst;
			for (size_t p : *prods_of(h)) {
				auto r = ref_at.find(p);
				if (r == ref_at.end()) {
					konst.push_back(prod_live(p));
					continue;
				}
				const size_t y = G[p].second[0][r->second].n();
				const lits<C, T> rest = rest_of(p, r->second);
				std::vector<expr> exact;
				for (const lit<C, T>& l : rest) exact.push_back(lit_expr(l));
				expr a = rs.seq(exact);
				if (left) konst.push_back(rs.cat(ri.exprs.at(y),
					seq_live(rest))), a = rs.epsilon();
				else konst.push_back(seq_live(rest));
				auto [it, fresh] = coef.try_emplace(y, rs.empty_set());
				it->second = rs.alt({ it->second, a });
			}
			leq[h] = { std::move(coef), rs.alt(std::move(konst)) };
		}
		solve(leq, ri.live);
	}

	for (size_t n : nodes) {
		if (ri.is_regular(n)) continue;
		for (size_t p : *prods_of(n))
			for (const lits<C, T>& c : G[p].second)
				for (const lit<C, T>& l : c)
					if (auto t = target(l); t && ri.is_regular(*t))
						ri.predicted[*t].insert(n);
	}
	regular::char_set above;
	if constexpr (terminal_traits<T>::has_invalid_value)
		above = regular::char_set::range(char_class_range_limit<T>() + 1,
			regular::store<T>::to_code(terminal_traits<T>::invalid_value()) - 1);
	// a larger set of an open class can only stop a proof
	auto wide_chars = [&](size_t n) {
		auto s = chars_of(n);
		return open_above(n) ? s.unite(above) : s;
	};
	auto wide_look = [&](size_t n) {
		auto [k, s] = look_set(n);
		if ((k == lookahead::ahead || k == lookahead::behind) && open_above(n))
			s = s.unite(above);
		return std::pair{ k, std::move(s) };
	};
	compute_longest(ri, wide_look, wide_chars);
}

namespace detail {

// A one-byte terminal has 256 codes, a wider one the code points.
template <typename T>
constexpr regular::code regular_class_top() {
	return std::min(regular::store<T>::max_code, sizeof(T) == 1
		? regular::code(0xff)
		: static_cast<regular::code>(char_class_range_limit<T>()));
}

} // namespace detail

template <typename C, typename T>
template <typename Leaf, typename Terminal>
bool grammar<C, T>::class_reaches(size_t n, Leaf&& leaf, Terminal&& terminal) const {
	std::set<size_t> seen{ n };
	std::vector<size_t> todo{ n };
	auto visit = [&](const lit<C, T>& l) {
		if (l.nt()) {
			if (seen.insert(l.n()).second) todo.push_back(l.n());
		} else if (!l.is_null()) terminal(l.t());
	};
	while (!todo.empty()) {
		const size_t m = todo.back();
		todo.pop_back();
		if (cc_fns.is_fn(m) && !cc_fns.is_derived(m)
			&& !lookahead_prods_.contains(m)) {
			if (leaf(m)) return true;
		} else if (auto it = lookahead_prods_.find(m); it != lookahead_prods_.end()) {
			visit(G[it->second.second].second[0][0]);
		} else if (m < ntsm_by_nt.size())
			for (size_t p : ntsm_by_nt[m])
				for (const auto& c : G[p].second)
					for (const auto& l : c) visit(l);
	}
	return false;
}

template <typename C, typename T>
bool grammar<C, T>::class_open_above(size_t n) const {
	if constexpr (!terminal_traits<T>::has_invalid_value) return false;
	return class_reaches(n, [&](size_t m) { return cc_fns.is_open_above(m); },
		[](T) {});
}

template <typename C, typename T>
regular::char_set grammar<C, T>::class_chars_above(size_t n,
	const char_class_fn<T>& fn) const
{
	regular::char_set s;
	if constexpr (terminal_traits<T>::has_invalid_value) {
		using regular::char_set;
		using regular::code;
		const code first = char_class_range_limit<T>() + 1,
			bad = regular::store<T>::to_code(terminal_traits<T>::invalid_value());
		const char_set above = char_set::range(first, bad - 1);
		if (auto a = cc_fns.above_ranges.find(n); a != cc_fns.above_ranges.end())
			for (const auto& [lo, hi] : a->second)
				s = s.unite(char_set::range(regular::store<T>::to_code(lo),
					regular::store<T>::to_code(hi)).intersect(above));
		if ((cc_fns.is_derived(n) || lookahead_prods_.contains(n))
			&& !class_open_above(n)) {
			std::set<code> cuts{ first };
			auto cut = [&](code c) { if (first < c && c < bad) cuts.insert(c); };
			auto cut_range = [&](T lo, T hi) {
				const code a = regular::store<T>::to_code(lo),
					b = regular::store<T>::to_code(hi);
				if (a <= b) cut(a), cut(b + 1);
			};
			class_reaches(n, [&](size_t m) {
				if (auto a = cc_fns.above_ranges.find(m); a != cc_fns.above_ranges.end())
					for (const auto& [lo, hi] : a->second) cut_range(lo, hi);
				if (auto a = cc_fns.ranges.find(m); a != cc_fns.ranges.end())
					cut_range(a->second.first, a->second.second);
				return false;
			}, [&](T t) { cut_range(t, t); });
			for (auto c = cuts.begin(); c != cuts.end(); ++c) {
				const auto next = std::next(c);
				const code last = next == cuts.end() ? bad - 1 : *next - 1;
				if (fn(static_cast<T>(*c))) s = s.unite(char_set::range(*c, last));
			}
		}
		// one call reads the invalid value exactly, also for a class of the
		// caller
		if (fn(static_cast<T>(bad))) s = s.unite(char_set::of(bad));
	}
	return s;
}

template <typename C, typename T>
regular::char_set grammar<C, T>::leaf_class_chars(size_t nt,
	const char_class_fn<T>& fn, size_t& tests, bool walk) const
{
	constexpr regular::code top = detail::regular_class_top<T>();
	regular::char_set s;
	if (auto r = cc_fns.ranges.find(nt); r != cc_fns.ranges.end())
		return regular::char_set::range(
			regular::store<T>::to_code(r->second.first),
			regular::store<T>::to_code(r->second.second));
	if (auto f = cc_fns.range_forms.find(nt);
		!walk && f != cc_fns.range_forms.end())
	{
		for (const auto& [lo, hi] : f->second(top))
			s.ranges.push_back({ lo, hi });
		return s.unite(class_chars_above(nt, fn));
	}
	tests += size_t(top) + 1;
	regular::code lo = 0;
	bool open = false;
	for (regular::code c = 0; ; ++c) {
		const bool in = fn(static_cast<T>(c));
		if (in && !open) lo = c, open = true;
		else if (!in && open) s.ranges.push_back({ lo, c - 1 }), open = false;
		if (c == top) break;
	}
	if (open) s.ranges.push_back({ lo, top });
	return s.unite(class_chars_above(nt, fn));
}

template <typename C, typename T>
regular::char_set grammar<C, T>::class_chars(size_t nt,
	std::map<size_t, regular::char_set>& sets, size_t& tests,
	bool walk) const
{
	using regular::char_set;
	using kind = typename cc_expr<T>::kind;
	auto x = class_exprs_.find(nt);
	if (walk || x == class_exprs_.end())
		return leaf_class_chars(nt, cc_fns.fns.at(nt), tests, walk);
	constexpr regular::code top = detail::regular_class_top<T>();
	// the sets of the children of a frame are in done from its base on
	struct frame { const cc_expr<T>* e; size_t next, base; };
	std::vector<frame> stack{ { &x->second, 0, 0 } };
	std::vector<char_set> done;
	while (!stack.empty()) {
		frame& f = stack.back();
		const cc_expr<T>& e = *f.e;
		if (f.next != e.sub.size()) {
			const cc_expr<T>* child = &e.sub[f.next++];
			stack.push_back({ child, 0, done.size() });
			continue;
		}
		char_set v;
		switch (e.k) {
		case kind::eq:
			if (const regular::code c = regular::store<T>::to_code(e.ch);
				c <= top) v = char_set::of(c);
			break;
		case kind::fn:
			if (e.nt == SIZE_MAX) v = leaf_class_chars(e.nt, e.fn, tests,
				false);
			else {
				auto [s, fresh] = sets.try_emplace(e.nt);
				if (fresh) s->second = leaf_class_chars(e.nt, e.fn,
					tests, false);
				v = s->second;
			}
			break;
		case kind::neg:
			// a code point walk never gives the edge
			v = done[f.base].complement(top), v.edge = false;
			break;
		case kind::any_of:
			for (size_t i = f.base; i != done.size(); ++i)
				v = v.unite(done[i]);
			break;
		case kind::all_of:
			v = char_set::range(0, top);
			for (size_t i = f.base; i != done.size(); ++i)
				v = v.intersect(done[i]);
			break;
		}
		done.resize(f.base);
		done.push_back(std::move(v));
		stack.pop_back();
	}
	const auto fn = cc_fns.fns.find(nt);
	if (fn == cc_fns.fns.end()) return std::move(done.back());
	return done.back().unite(class_chars_above(nt, fn->second));
}

// A scan of R can give only its longest end when no complete parse uses a
// shorter one. After a shorter end comes a character that continues R, and the
// proof shows that no such character can follow R at any place of the grammar.
template <typename C, typename T>
template <typename L, typename S>
void grammar<C, T>::compute_longest(regular_info<T>& ri, L& look_set,
	S& chars_of) const
{
	using regular::char_set;
	auto& rs = ri.store;
	constexpr regular::code top = regular::store<T>::max_code;
	const char_set every = char_set::range(0, top);
	const size_t n_nts = nts.size();
	auto name = [this](size_t n) { return to_std_string(nts.get(n)); };
	auto is_look = [this](size_t n) { return lookahead_prods_.contains(n); };
	auto is_class = [this](size_t n) {
		return cc_fns.is_fn(n) && !lookahead_prods_.contains(n);
	};
	// the characters that can occur in a match, a superset of the ones that
	// continue a match
	std::vector<char_set> alpha(rs.size());
	for (size_t x = 0; x != rs.size(); ++x) {
		const auto& node = rs[static_cast<regular::expr>(x)];
		using regular::kind;
		switch (node.k) {
		case kind::set: alpha[x] = rs.set_of(node.set); break;
		case kind::neg: alpha[x] = every; break;
		case kind::conj: {
			char_set a = every;
			for (auto y : node.args)
				if (rs[y].k != kind::neg) a = a.intersect(alpha[y]);
			alpha[x] = std::move(a);
			break;
		}
		case kind::cat: case kind::star: case kind::alt:
			for (auto y : node.args) alpha[x] = alpha[x].unite(alpha[y]);
			break;
		default: break;
		}
	}
	// The set of an expression of one character, so that the predicate of a
	// derived class or a lookaround need not run at each code point. A
	// superset would weaken a !> lookahead, so only an exact set counts.
	std::vector<std::optional<char_set>> one(rs.size());
	for (size_t x = 0; x != rs.size(); ++x) {
		const auto& node = rs[static_cast<regular::expr>(x)];
		using regular::kind;
		if (node.k == kind::set) { one[x] = rs.set_of(node.set); continue; }
		if (node.k == kind::alt) {
			char_set u;
			bool all = true;
			for (auto y : node.args)
				if (one[y]) u = u.unite(*one[y]); else all = false;
			if (all) one[x] = std::move(u);
			continue;
		}
		if (node.k != kind::conj) continue;
		char_set u = every;
		bool all = true, positive = false;
		for (auto y : node.args) {
			const auto& arg = rs[y];
			if (arg.k == kind::neg && one[arg.args[0]])
				u = u.intersect(one[arg.args[0]]->complement(top));
			else if (one[y]) u = u.intersect(*one[y]), positive = true;
			else all = false;
		}
		if (all && positive) one[x] = std::move(u);
	}
	auto exact = [&](size_t n) -> const char_set* {
		auto it = ri.exprs.find(n);
		return it != ri.exprs.end() && one[it->second]
			? &*one[it->second] : nullptr;
	};
	auto class_set = [&](size_t n) {
		const char_set* s = exact(n);
		return s ? *s : chars_of(n);
	};
	auto look = [&](size_t n) {
		const auto& [k, lp] = lookahead_prods_.at(n);
		// the next character alone does not decide a long lookahead
		if (long_lookaheads_.contains(n)) return std::pair{ k, every };
		const lit<C, T>& a = G[lp].second[0][0];
		const char_set* s = a.nt() ? exact(a.n()) : nullptr;
		if (!s) return look_set(n);
		return std::pair{ k, k == lookahead::not_ahead
			|| k == lookahead::not_behind ? s->complement(top) : *s };
	};
	// the productions of the parse: no lookaround, class or DFA leaf rule
	std::vector<std::pair<size_t, size_t>> prods;
	for (size_t h = 0; h != n_nts && h < ntsm_by_nt.size(); ++h) {
		if (is_look(h) || cc_fns.is_fn(h) || !ri.reachable.contains(h))
			continue;
		for (size_t p : ntsm_by_nt[h]) prods.push_back({ h, p });
	}

	// The characters that can start the literals of c from i, under the
	// lookaheads before them. `end` tells that all of them can be empty.
	std::vector<char_set> first(n_nts);
	struct run { char_set chars, mask; bool end; };
	auto from = [&](const lits<C, T>& c, size_t i) {
		run r{ {}, every, false };
		for (; i < c.size(); ++i) {
			const lit<C, T>& l = c[i];
			if (l.is_null()) continue;
			if (!l.nt()) {
				r.chars = r.chars.unite(char_set::of(
					regular::store<T>::to_code(l.t())).intersect(r.mask));
				return r;
			}
			const size_t n = l.n();
			if (is_look(n)) {
				auto [k, s] = look(n);
				if (k == lookahead::ahead || k == lookahead::not_ahead)
					r.mask = r.mask.intersect(s);
				continue;
			}
			// a shorter end has a next character, so eof never follows it
			if (cc_fns.is_eof_fn(n)) return r;
			if (is_class(n)) {
				r.chars = r.chars.unite(class_set(n).intersect(r.mask));
				return r;
			}
			r.chars = r.chars.unite(first[n].intersect(r.mask));
			if (!nullable(l)) return r;
		}
		r.end = true;
		return r;
	};
	for (bool grown = true; grown; ) {
		grown = false;
		for (const auto& [h, p] : prods) {
			// a match of all positive conjuncts starts in each of them
			char_set f = every;
			bool positive = false;
			for (const lits<C, T>& c : G[p].second)
				if (!c.neg) f = f.intersect(from(c, 0).chars),
					positive = true;
			if (!positive) f = every;
			char_set u = first[h].unite(f);
			if (!(u == first[h])) first[h] = std::move(u), grown = true;
		}
	}

	// The place of each use: the characters after it, its mask and whether
	// the rule can end there.
	struct use { size_t nt, head; run after; bool neg; };
	std::vector<use> uses;
	for (const auto& [h, p] : prods)
		for (const lits<C, T>& c : G[p].second)
			for (size_t i = 0; i != c.size(); ++i)
				if (c[i].nt() && !is_look(c[i].n()) && !is_class(c[i].n()))
					uses.push_back({ c[i].n(), h, from(c, i + 1), c.neg });
	std::vector<char_set> follow(n_nts);
	// the first reason of a failed proof, and its rule
	std::vector<std::string> fails(n_nts), fail_at(n_nts);
	for (bool grown = true; grown; ) {
		grown = false;
		for (const use& u : uses) {
			char_set f = u.after.chars;
			if (u.after.end) {
				// a complement decides its span, so any end of R counts
				if (u.neg && fails[u.nt].empty())
					fails[u.nt] = "a complement can end after it",
					fail_at[u.nt] = name(u.head), grown = true;
				f = f.unite(follow[u.head].intersect(u.after.mask));
				if (!fails[u.head].empty() && fails[u.nt].empty())
					fails[u.nt] = fails[u.head],
					fail_at[u.nt] = fail_at[u.head], grown = true;
			}
			char_set grow = follow[u.nt].unite(f);
			if (!(grow == follow[u.nt]))
				follow[u.nt] = std::move(grow), grown = true;
		}
	}

	for (const auto& [n, e] : ri.exprs) {
		if (cc_fns.is_fn(n)) continue;
		if (!fails[n].empty()) {
			ri.all_ends[n] = fails[n] + " in " + fail_at[n];
			continue;
		}
		char_set both = alpha[e].intersect(follow[n]);
		if (both.none()) { ri.longest.insert(n); continue; }
		// the alphabet is a cheap bound, and the DFA of a rule that a parse
		// uses gives the exact characters
		ri.undecided[n] = { std::move(follow[n]), std::move(both) };
	}
}

template <typename C, typename T>
bool grammar<C, T>::regular_longest(size_t nt) const {
	return regular_longest(start, nt);
}

template <typename C, typename T>
bool grammar<C, T>::regular_longest(const lit<C, T>& from, size_t nt) const {
	auto& ri = regular(from);
	if (ri.longest.contains(nt)) return true;
	auto it = ri.undecided.find(nt);
	if (it == ri.undecided.end()) return false;
	auto [follow, both] = std::move(it->second);
	ri.undecided.erase(it);
	std::size_t steps = 1 << 16;
	// only the lowest character of both shows in the result, so the walk can
	// stop when it continues a match
	std::optional<regular::code> lowest;
	if (!both.ranges.empty()) lowest = both.ranges[0].first;
	if (auto cont = ri.store.automaton(ri.exprs.at(nt)).continuations(steps,
			lowest))
		both = cont->intersect(follow);
	if (both.none()) return ri.longest.insert(nt), true;
	std::ostringstream os;
	os << "U+" << std::hex << std::uppercase << both.ranges[0].first;
	ri.all_ends[nt] = "a character that continues it can follow it: "
		+ os.str();
	return false;
}

} // namespace idni
