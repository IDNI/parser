// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The LR(0) states of an Earley recognizer: the split epsilon DFA of
// J. Aycock and R. N. Horspool, "Practical Earley Parsing", The Computer
// Journal 45(6), 2002.
#ifndef __IDNI__PARSER__PARSER_LR0_TMPL_H__
#define __IDNI__PARSER__PARSER_LR0_TMPL_H__
#include "parser.h"

namespace idni {

template <typename C, typename T>
lr0_automaton<C, T>::lr0_automaton(grammar<C, T>& g,
	std::function<bool(size_t)> scanned) : g(g), scanned(std::move(scanned))
{}
template <typename C, typename T>
std::uint64_t lr0_automaton<C, T>::key_of(const lit<C, T>& l) {
	if (l.nt()) return l.n();
	if (l.is_null()) return std::uint64_t(1) << 41;
	static_assert(sizeof(T) <= 4, "a terminal must fit below the flag bits");
	constexpr std::uint64_t low = (std::uint64_t(1) << 40) - 1;
	return std::uint64_t(1) << 40 | (static_cast<std::uint64_t>(l.t()) & low);
}
template <typename C, typename T>
bool lr0_automaton<C, T>::group_production(size_t p) const {
	if (p < groups.size() && groups[p] != unknown_kind) return groups[p];
	if (groups.size() <= p) groups.resize(p + 1, unknown_kind);
	bool r = g.conjunctive(p);
	for (const lits<C, T>& c : g[p]) r = r || c.neg;
	groups[p] = r;
	return r;
}
template <typename C, typename T>
typename lr0_automaton<C, T>::kind lr0_automaton<C, T>::nt_kind(size_t x) {
	if (x < kinds.size() && kinds[x] != unknown_kind)
		return static_cast<kind>(kinds[x]);
	if (kinds.size() <= x) kinds.resize(x + 1, unknown_kind);
	kind k;
	if (g.is_eof_fn(x)) k = kind::eof;
	else if (g.is_lookahead_fn(x)) k = kind::lookaround;
	else if (g.is_cc_fn(x)) k = kind::char_class;
	else if (scanned && scanned(x)) k = kind::scanned;
	else {
		bool plain = false, group = false;
		for (size_t p : g.prod_ids_of_literal(g.nt(x)))
			(group_production(p) ? group : plain) = true;
		k = plain ? group ? kind::mixed : kind::states
			: group ? kind::items : kind::empty;
	}
	kinds[x] = static_cast<uint8_t>(k);
	return k;
}
template <typename C, typename T>
typename lr0_automaton<C, T>::kind lr0_automaton<C, T>::kind_of(
	const lit<C, T>& l)
{
	if (!l.nt()) return l.is_null() ? kind::null : kind::terminal;
	return nt_kind(l.n());
}
template <typename C, typename T>
bool lr0_automaton<C, T>::waits_on(uint32_t s, size_t nt) const {
	const auto& w = states[s].waits;
	auto it = std::partition_point(w.begin(), w.end(),
		[nt](const wait& x) { return x.nt < nt; });
	return it != w.end() && it->nt == nt;
}
template <typename C, typename T>
std::span<const typename lr0_automaton<C, T>::wait>
	lr0_automaton<C, T>::waits_of(uint32_t s, size_t nt) const
{
	const auto& w = states[s].waits;
	auto lo = std::partition_point(w.begin(), w.end(),
		[nt](const wait& x) { return x.nt < nt; });
	auto hi = std::partition_point(lo, w.end(),
		[nt](const wait& x) { return x.nt == nt; });
	return { lo, hi };
}
// The rule of the paper for nullable symbols: an item before a nullable
// literal also stands after it. The item engine skips null the same way.
// Its scan of a terminal skips nothing, so a terminal step does not close.
template <typename C, typename T>
bool lr0_automaton<C, T>::closes(std::uint64_t key) {
	return key < std::uint64_t(1) << 40;
}
template <typename C, typename T>
void lr0_automaton<C, T>::close_nullable(std::vector<std::uint64_t>& v) {
	ankerl::unordered_dense::set<std::uint64_t> in(v.begin(), v.end());
	for (size_t k = 0; k != v.size(); ++k) {
		const lits<C, T>& b = body(v[k]);
		const size_t d = dot_of(v[k]);
		if (d < b.size() && g.nullable(b[d]) && in.insert(v[k] + 1).second)
			v.push_back(v[k] + 1);
	}
}
template <typename C, typename T>
uint32_t lr0_automaton<C, T>::intern(std::vector<std::uint64_t> v,
	bool close)
{
	if (v.empty()) return none;
	if (close) close_nullable(v);
	std::sort(v.begin(), v.end());
	v.erase(std::unique(v.begin(), v.end()), v.end());
	auto [it, fresh] = ids.try_emplace(v, static_cast<uint32_t>(states.size()));
	if (!fresh) return it->second;
	state s;
	ankerl::unordered_dense::set<std::uint64_t> stepped;
	for (const std::uint64_t x : v) {
		const lits<C, T>& b = body(x);
		const size_t d = dot_of(x);
		if (d == b.size()) {
			const uint32_t h = static_cast<uint32_t>(g(prod_of(x)).n());
			if (std::find(s.done.begin(), s.done.end(), h) == s.done.end())
				s.done.push_back(h);
			continue;
		}
		const lit<C, T>& l = b[d];
		const kind k = kind_of(l);
		if (l.nt()) s.waits.push_back({ static_cast<uint32_t>(l.n()),
			static_cast<uint32_t>(prod_of(x)), static_cast<uint32_t>(d) });
		if (k != kind::states && k != kind::empty
			&& stepped.insert(key_of(l)).second)
			s.steps.push_back({ key_of(l), l, k });
	}
	std::stable_sort(s.waits.begin(), s.waits.end(),
		[](const wait& a, const wait& b) { return a.nt < b.nt; });
	s.items = std::move(v);
	states.push_back(std::move(s));
	return it->second;
}
template <typename C, typename T>
uint32_t lr0_automaton<C, T>::go(uint32_t s, std::uint64_t key) {
	if (auto it = states[s].go.find(key); it != states[s].go.end())
		return it->second;
	std::vector<std::uint64_t> v;
	for (const std::uint64_t x : states[s].items) {
		const lits<C, T>& b = body(x);
		const size_t d = dot_of(x);
		if (d < b.size() && key_of(b[d]) == key) v.push_back(x + 1);
	}
	const uint32_t r = intern(std::move(v), closes(key));
	// intern can move the states, so the map is found again
	states[s].go.emplace(key, r);
	if (r != none) ++n_transitions;
	return r;
}
// The predicted part of the split DFA: all items of the closure of the
// nonterminals, each with the dot at the start.
template <typename C, typename T>
uint32_t lr0_automaton<C, T>::closure(std::vector<size_t> todo) {
	std::vector<std::uint64_t> v;
	ankerl::unordered_dense::set<size_t> seen(todo.begin(), todo.end());
	while (!todo.empty()) {
		const size_t x = todo.back();
		todo.pop_back();
		for (size_t p : g.prod_ids_of_literal(g.nt(x))) {
			if (group_production(p)) continue;
			std::vector<std::uint64_t> one{ pack(p, 0) };
			close_nullable(one);
			for (const std::uint64_t y : one) {
				v.push_back(y);
				const lits<C, T>& b = body(y);
				const size_t d = dot_of(y);
				if (d == b.size() || !b[d].nt()) continue;
				const kind k = nt_kind(b[d].n());
				if ((k == kind::states || k == kind::mixed)
					&& seen.insert(b[d].n()).second)
					todo.push_back(b[d].n());
			}
		}
	}
	const uint32_t r = intern(std::move(v), true);
	// a closure holds its own predictions
	if (r != none) states[r].predicted_known = true;
	return r;
}
template <typename C, typename T>
uint32_t lr0_automaton<C, T>::predicted(uint32_t s) {
	if (states[s].predicted_known) return states[s].predicted;
	std::vector<size_t> nts;
	for (const wait& w : states[s].waits) {
		const kind k = nt_kind(w.nt);
		if ((k == kind::states || k == kind::mixed)
			&& (nts.empty() || nts.back() != w.nt)) nts.push_back(w.nt);
	}
	const uint32_t r = nts.empty() ? none : closure(std::move(nts));
	states[s].predicted = r, states[s].predicted_known = true;
	return r;
}
template <typename C, typename T>
uint32_t lr0_automaton<C, T>::start(size_t nt) {
	auto [it, fresh] = starts.try_emplace(nt, none);
	if (fresh) it->second = closure({ nt });
	return it->second;
}
template <typename C, typename T>
std::string lr0_automaton<C, T>::item_text(std::uint64_t x) const {
	std::string r = g(prod_of(x)).to_std_string() + " =>";
	const lits<C, T>& b = body(x);
	for (size_t k = 0; k <= b.size(); ++k) {
		if (k == dot_of(x)) r += " .";
		if (k == b.size()) break;
		r += " ";
		if (b[k].nt()) r += b[k].to_std_string();
		else if (b[k].is_null()) r += "null";
		else r += "'" + to_std_string(std::basic_string<T>(1, b[k].t()))
			+ "'";
	}
	return r;
}
template <typename C, typename T>
std::vector<std::string> lr0_automaton<C, T>::state_text(uint32_t s) const {
	std::vector<std::string> r;
	for (const std::uint64_t x : states[s].items) r.push_back(item_text(x));
	return r;
}

} // namespace idni
#endif // __IDNI__PARSER__PARSER_LR0_TMPL_H__
