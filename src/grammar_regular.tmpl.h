// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The regular test of the loaded productions and their rewrite into
// expressions. A recursive part is a system of linear equations, solved with
//   D. N. Arden, "Delayed-logic and finite-state machines", 1961.

#include "parser.h"

namespace idni {

template <typename C, typename T>
regular_info<T>& grammar<C, T>::regular() const {
	if (!regular_) {
		regular_ = std::make_unique<regular_info<T>>();
		compute_regular(*regular_);
	}
	return *regular_;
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
	auto [it, fresh] = regular_leaf_prods_.try_emplace(nt, G.size());
	if (fresh) {
		G.emplace_back(lit<C, T>(nt, &nts),
			std::vector<lits<C, T>>{ lits<C, T>{ { lit<C, T>(T()) } } });
		regular_leaf_prod_ids_.insert(it->second);
	}
	return it->second;
}

template <typename C, typename T>
void grammar<C, T>::compute_regular(regular_info<T>& ri) const {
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
	if (start.nt() && prods_of(start.n()))
		index.emplace(start.n(), 0), nodes.push_back(start.n());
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
	// a range class gives its bounds, another class is a predicate
	auto chars_of = [&](size_t n) -> const regular::char_set& {
		auto [it, fresh] = class_sets.try_emplace(n);
		if (!fresh) return it->second;
		if (auto r = cc_fns.ranges.find(n); r != cc_fns.ranges.end()) {
			it->second = regular::char_set::range(
				regular::store<T>::to_code(r->second.first),
				regular::store<T>::to_code(r->second.second));
			return it->second;
		}
		const auto& fn = cc_fns.fns.at(n);
		constexpr regular::code top = std::min(regular::store<T>::max_code,
			sizeof(T) == 1 ? regular::code(0xff)
			: static_cast<regular::code>(char_class_range_limit<T>()));
		regular::code lo = 0;
		bool open = false;
		for (regular::code c = 0; ; ++c) {
			const bool in = fn(static_cast<T>(c));
			if (in && !open) lo = c, open = true;
			else if (!in && open)
				it->second.ranges.push_back({ lo, c - 1 }),
				open = false;
			if (c == top) break;
		}
		if (open) it->second.ranges.push_back({ lo, top });
		return it->second;
	};
	auto lit_expr = [&](const lit<C, T>& l) -> expr {
		if (l.is_null()) return rs.epsilon();
		if (!l.nt()) return rs.set(regular::char_set::of(
			regular::store<T>::to_code(l.t())));
		const size_t n = l.n();
		if (is_look(n)) {
			const auto& [k, lp] = lookahead_prods_.at(n);
			const lit<C, T>& a = G[lp].second[0][0];
			// many lookarounds share an argument, so its set is made once
			regular::char_set s = !a.nt() ? regular::char_set::of(
					regular::store<T>::to_code(a.t()))
				: cc_fns.is_fn(a.n()) && !is_look(a.n())
					? chars_of(a.n()) : chars_of(n);
			if (k == lookahead::not_ahead || k == lookahead::not_behind)
				s = s.complement(regular::store<T>::max_code);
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
		for (const lits<C, T>& c : G[p].second) {
			std::vector<expr> xs;
			for (const lit<C, T>& l : c) xs.push_back(lit_expr(l));
			const expr x = rs.seq(xs);
			cs.push_back(c.neg ? rs.neg(x) : x);
		}
		return rs.conj(std::move(cs));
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
							auto t = target(c[i]);
							auto it = lookahead_rejects_.find(n);
							if (t && cs.contains(*t)) fail(h,
								"recursion inside a lookaround in "
								+ name(h));
							else if (it != lookahead_rejects_.end())
								fail(h, "a lookaround over more than "
									"one character in " + name(h)
									+ ": " + it->second);
							continue;
						}
						if (cs.contains(n)) refs.push_back(i);
						else if (prods_of(n)) {
							if (!ri.is_regular(n)) fail(h, "references "
								+ name(n) + ", which is not regular");
						} else if (!cc_fns.is_fn(n))
							fail(h, "undefined " + name(n));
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
		if (!recursive) {
			std::vector<expr> alts;
			for (size_t p : *prods_of(m[0])) alts.push_back(prod_expr(p));
			ri.exprs[m[0]] = rs.alt(std::move(alts));
			continue;
		}
		// X = sum of a(Y) Y | b, or of Y a(Y) | b when left-linear
		auto cat = [&](expr a, expr b) {
			return left ? rs.cat(b, a) : rs.cat(a, b);
		};
		using row = std::map<size_t, expr>;
		std::map<size_t, std::pair<row, expr>> eq;
		for (size_t h : m) {
			row coef;
			std::vector<expr> konst;
			for (size_t p : *prods_of(h)) {
				auto r = ref_at.find(p);
				if (r == ref_at.end()) {
					konst.push_back(prod_expr(p));
					continue;
				}
				const lits<C, T>& c = G[p].second[0];
				std::vector<expr> rest;
				for (size_t i = 0; i != c.size(); ++i)
					if (i != r->second) rest.push_back(lit_expr(c[i]));
				auto [it, fresh] = coef.try_emplace(c[r->second].n(),
					rs.empty_set());
				it->second = rs.alt({ it->second, rs.seq(rest) });
			}
			eq[h] = { std::move(coef), rs.alt(std::move(konst)) };
		}
		// Gaussian elimination, Arden's lemma for each own variable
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
					auto [jt, fresh] = cy.try_emplace(v, rs.empty_set());
					jt->second = rs.alt({ jt->second, cat(k, a) });
				}
				ky = rs.alt({ ky, cat(k, konst) });
			}
		}
		for (size_t i = m.size(); i-- > 0; ) {
			const auto& [coef, konst] = eq[m[i]];
			std::vector<expr> parts{ konst };
			for (const auto& [v, a] : coef)
				parts.push_back(cat(a, ri.exprs.at(v)));
			ri.exprs[m[i]] = rs.alt(std::move(parts));
		}
	}

	for (size_t n : nodes) {
		if (ri.is_regular(n)) continue;
		for (size_t p : *prods_of(n))
			for (const lits<C, T>& c : G[p].second)
				for (const lit<C, T>& l : c)
					if (auto t = target(l); t && ri.is_regular(*t))
						ri.predicted[*t].insert(n);
	}
}

} // namespace idni
