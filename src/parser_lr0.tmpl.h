// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// An Earley recognizer with the split epsilon DFA states of Aycock and
// Horspool, "Practical Earley Parsing", Comput. J. 45(6), 2002. A conjunction
// or a negation runs as items of the item engine, in the same chart.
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
	bool close, bool predicted)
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
			s.ends.push_back({ h, static_cast<uint32_t>(prod_of(x)) });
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
	// stable_sort takes a nothrow buffer and hides its allocation failure
	std::sort(s.waits.begin(), s.waits.end(),
		[](const wait& a, const wait& b) {
			return std::tie(a.nt, a.prod, a.dot)
				< std::tie(b.nt, b.prod, b.dot);
		});
	if (predicted) for (symbol& y : s.steps) {
		if (y.k != kind::items && y.k != kind::mixed) continue;
		y.guard_lo = static_cast<uint32_t>(s.guards.size());
		for (const std::uint64_t x : v)
			if (dot_of(x) < body(x).size()
				&& key_of(body(x)[dot_of(x)]) == y.key)
					s.guards.push_back(static_cast<uint32_t>(prod_of(x)));
		y.guard_n = static_cast<uint32_t>(s.guards.size()) - y.guard_lo;
	}
	// no move of a go map, because that move can fail in noexcept
	state& t = states.emplace_back();
	t.items = std::move(v), t.done = std::move(s.done);
	t.ends = std::move(s.ends), t.steps = std::move(s.steps);
	t.guards = std::move(s.guards), t.waits = std::move(s.waits);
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
	const uint32_t r = intern(std::move(v), true, true);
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

// One Earley set holds entries, a state and an origin, and the items of the
// nonterminals that the states do not hold. The group decisions are those
// of the item engine: parser::decide_spans with parser::possible_sets.
template <typename C, typename T>
struct lr0_recognizer {
	using parser_type = parser<C, T>;
	using automaton = lr0_automaton<C, T>;
	using kind = typename automaton::kind;
	using item = typename parser_type::item;
	using item_hash = typename parser_type::item_hash;
	using conj_value = typename parser_type::conj_value;
	static constexpr uint32_t none = automaton::none;
	struct entry { uint32_t s, from; };
	// the waiters of one nonterminal at a closed origin
	struct targets { uint32_t entries, n_entries, items, n_items; };
	// The entries and items of an open position. The completed items are
	// those that the item engine keeps in S: the items that complete, the
	// accepted conjuncts, the scanned ends and the steps over a class.
	struct open_set {
		ankerl::unordered_dense::set<std::uint64_t> entry_keys;
		ankerl::unordered_dense::set<item, item_hash> item_keys;
		std::vector<entry> entries;
		std::vector<item> items, done;
	};
	// The closed sets of one kind, in large blocks. A set is one span in one
	// block, and no block moves when the arena grows. A sparse arena indexes
	// only its live sets, and a dead set goes at the next compaction.
	template <typename X, bool sparse = false>
	struct arena {
		static constexpr size_t block = size_t(1) << 16;
		struct ref { uint32_t block, offset, size; };
		std::conditional_t<sparse,
			ankerl::unordered_dense::map<uint32_t, ref>,
			std::vector<ref>> refs;
		std::vector<std::vector<X>> blocks;
		size_t sets = 0, live = 0, dead = 0, block_bytes = 0;
		void place(ref& r, std::span<const X> set) {
			if (blocks.empty() || blocks.back().size() + set.size()
				> blocks.back().capacity())
			{
				blocks.emplace_back();
				blocks.back().reserve(std::max(block, set.size()));
				block_bytes += blocks.back().capacity() * sizeof(X);
			}
			auto& b = blocks.back();
			r = { static_cast<uint32_t>(blocks.size() - 1),
				static_cast<uint32_t>(b.size()),
				static_cast<uint32_t>(set.size()) };
			b.insert(b.end(), set.begin(), set.end());
		}
		void close(std::span<const X> set) {
			const uint32_t k = static_cast<uint32_t>(sets++);
			live += set.size();
			if constexpr (sparse) {
				if (!set.empty()) place(refs[k], set);
			} else place(refs.emplace_back(), set);
		}
		const ref* find(size_t k) const {
			if constexpr (sparse) {
				auto it = refs.find(static_cast<uint32_t>(k));
				return it == refs.end() ? nullptr : &it->second;
			} else return k < refs.size() ? &refs[k] : nullptr;
		}
		std::span<const X> at(size_t k) const {
			const ref* r = find(k);
			if (!r) return {};
			return { blocks[r->block].data() + r->offset, r->size };
		}
		// true when the dead elements outgrow the live ones
		bool kill(size_t k, size_t compact_min) requires sparse {
			auto it = refs.find(static_cast<uint32_t>(k));
			if (it == refs.end()) return false;
			dead += it->second.size, live -= it->second.size;
			refs.erase(it);
			return dead > live && dead >= compact_min;
		}
		// An old block is freed as soon as its last live set has moved.
		void compact() requires sparse {
			std::vector<ref*> order;
			order.reserve(refs.size());
			for (auto& [k, r] : refs) order.push_back(&r);
			std::sort(order.begin(), order.end(), [](const ref* x,
				const ref* y) { return std::pair(x->block, x->offset)
					< std::pair(y->block, y->offset); });
			std::vector<std::vector<X>> old;
			std::swap(old, blocks);
			block_bytes = 0;
			size_t b = 0;
			for (ref* r : order) {
				const uint32_t ob = r->block;
				for (; b < ob; ++b) std::vector<X>().swap(old[b]);
				place(*r, { old[ob].data() + r->offset, r->size });
			}
			dead = 0;
		}
		void drop() {
			detail::drop_container(refs), detail::drop_container(blocks);
			sets = live = dead = block_bytes = 0;
		}
		size_t bytes() const {
			size_t r = block_bytes;
			if constexpr (sparse) r += refs.values().capacity()
				* sizeof(std::pair<uint32_t, ref>)
				+ refs.bucket_count() * sizeof(std::uint64_t);
			else r += refs.capacity() * sizeof(ref);
			return r;
		}
	};

	parser_type& p;
	grammar<C, T>& g;
	automaton& a;
	size_t start_nt;
	// the closed sets: the entries and the items that wait for a
	// nonterminal, and the completed items by head and origin, as
	// parser::pack_set sorts them
	arena<entry, true> waiting;
	arena<item, true> waiting_items;
	arena<item> done;
	// the sets of the positions from n on that an entry or an item reaches,
	// so a long scanned span keeps a set only at its ends
	std::map<size_t, open_set> open;
	open_set* here = nullptr;
	ankerl::unordered_dense::map<std::uint64_t, targets> memo;
	std::vector<entry> memo_entries;
	std::vector<item> memo_items;
	// The entries and the items of each origin in an open set, and the
	// waiters at a later closed position. An origin without them can
	// complete no rule, so its waiters and its memo are dead.
	std::vector<uint32_t> claims;
	std::vector<size_t> dying;
	// The full closed sets from the error window on, and the claims that
	// each set gives back when it leaves, so a reject keeps every origin
	// that the item engine reads in the window.
	struct kept_set {
		std::vector<entry> entries;
		std::vector<item> items, done;
		std::vector<uint32_t> held;
		size_t bytes() const {
			return entries.capacity() * sizeof(entry)
				+ (items.capacity() + done.capacity()) * sizeof(item)
				+ held.capacity() * sizeof(uint32_t);
		}
	};
	bool keep_tail = false;
	std::map<size_t, kept_set> tail;
	// tail_bytes is the sum over tail, so no step walks the kept sets
	size_t tail_lo = 0, tail_bytes = 0;
	std::vector<item> waiting_scratch;
	size_t dead_origins = 0, compactions = 0, peak_bytes = 0;
	std::vector<uint32_t> done_here;
	ankerl::unordered_dense::set<uint32_t> done_set;
	ankerl::unordered_dense::set<std::uint64_t> predicted_here;
	ankerl::unordered_dense::map<size_t, std::vector<uint32_t>> ends_here;
	ankerl::unordered_dense::set<size_t> kept_here;
	ankerl::unordered_dense::map<std::uint64_t, std::vector<uint32_t>>
		step_cache;
	std::vector<uint32_t> step_scratch;
	std::vector<item> accepted_items;
	size_t n = 0, reach = 0;
	T ch{};
	bool at_end = false, last = false, accepted = false;
	size_t entries = 0, entry_items = 0, items = 0;
	MC(std::vector<size_t> head_items;)

	lr0_recognizer(parser_type& p, size_t start_nt) : p(p), g(p.g),
		a(p.lr0_automaton_of(start_nt)), start_nt(start_nt) {}

	open_set& open_at(size_t at) {
		if (at == n && here) return *here;
		return open.try_emplace(at).first->second;
	}
	open_set& cur() { return *here; }
	std::span<const entry> entries_at(size_t at) {
		return at == n ? std::span<const entry>(cur().entries)
			: waiting.at(at);
	}
	std::span<const item> items_at(size_t at) {
		return at == n ? std::span<const item>(cur().items)
			: waiting_items.at(at);
	}
	void add_entry(size_t at, uint32_t s, size_t from) {
		// a span parse sees the terminal after its span, but no set there
		if (s == none || (last && at > n)) return;
		open_set& o = open_at(at);
		if (!o.entry_keys.insert(std::uint64_t(s) << 32 | from).second)
			return;
		reach = std::max(reach, at);
		o.entries.push_back({ s, static_cast<uint32_t>(from) });
		++claims[from], ++entries, entry_items += a[s].items.size();
	}
	// as parser::add, which a scan of a terminal does not call
	void add_item(size_t at, item it, bool close = true) {
		if (last && at > n) return;
		reach = std::max(reach, at);
		open_set& o = open_at(at);
		for (;;) {
			if (!o.item_keys.insert(it).second) return;
			o.items.push_back(it), ++claims[it.from], ++items;
			if (it.dot == 0 && !g.suffix_tests().empty()) p.open_suffix(it);
			MC(p.count_head(head_items, it.prod);)
			if (!close) return;
			const lits<C, T>& b = g[it.prod][it.con];
			if (it.dot >= b.size() || !g.nullable(b[it.dot])) return;
			++it.dot;
		}
	}
	bool first_ok(size_t x) const {
		if (!p.po.first_sets || x >= g.first_sets_.size()) return true;
		const auto& f = g.first_sets_[x];
		const size_t k = g.first_char_index(ch);
		return f.unknown || f.can_be_empty
			|| (!at_end && (k == SIZE_MAX || f.chars[k]));
	}
	// The item engine predicts a group from an advanced item, and from a
	// guard only where the guard can start here. It predicts the start
	// without the first sets.
	bool guard_holds(uint32_t s, const typename automaton::symbol& y) const {
		if (!y.guard_n) return true;
		for (const uint32_t q : a.guards_of(s, y))
			if ((n == 0 && g(q).n() == start_nt)
				|| p.first_can_match(q, 0, n, ch, at_end)) return true;
		return false;
	}
	// A guard that starts with a lookaround needs the position, so the
	// cache of the character keeps its step with the flag.
	static constexpr uint32_t at_position = 0x80000000u,
		no_step = UINT32_MAX;
	uint32_t guard_fit(uint32_t s, const typename automaton::symbol& y,
		uint32_t k) const
	{
		if (!y.guard_n) return k;
		// first_can_match checks one literal without the first sets
		if (!p.po.first_sets) return k | at_position;
		bool position = false;
		for (const uint32_t q : a.guards_of(s, y))
			switch (p.first_fit_of(q, 0, ch)) {
			case parser_type::first_fit::yes: return k;
			case parser_type::first_fit::at_position: position = true;
				break;
			default: break;
			}
		return position ? k | at_position : no_step;
	}
	// Steps that cannot hold at this character are dropped. A class and a
	// lookaround keep their check in step().
	bool can_step(const typename automaton::symbol& y) const {
		switch (y.k) {
		case kind::terminal: return !at_end && y.l.t() == ch;
		case kind::char_class: return !at_end;
		case kind::null:
		case kind::eof: return at_end;
		case kind::lookaround:
		case kind::items:
		case kind::mixed: return true;
		default: return first_ok(y.l.n());
		}
	}
	// The steps of s at this character. A step with the flag at_position
	// still needs guard_holds.
	const std::vector<uint32_t>& steps_of(uint32_t s) {
		const auto& st = a[s].steps;
		assert(st.size() <= at_position);
		const size_t k = g.first_char_index(ch);
		// the start and the end of the input are no entry of the cache
		if (n == 0 || at_end || k >= 256) {
			step_scratch.clear();
			for (size_t j = 0; j != st.size(); ++j)
				if (can_step(st[j]) && guard_holds(s, st[j]))
					step_scratch.push_back(static_cast<uint32_t>(j));
			return step_scratch;
		}
		auto [it, fresh] = step_cache.try_emplace(std::uint64_t(s) << 8 | k);
		if (fresh) for (size_t j = 0; j != st.size(); ++j) {
			if (!can_step(st[j])) continue;
			const uint32_t f = guard_fit(s, st[j], static_cast<uint32_t>(j));
			if (f != no_step) it->second.push_back(f);
		}
		return it->second;
	}
	// the ends of a scanned nonterminal, null when the scan gives them all
	const std::vector<uint32_t>* scanned_ends(size_t x) {
		auto& r = p.regular_scan_[x];
		if (r.earley) return nullptr;
		if (auto it = ends_here.find(x); it != ends_here.end())
			return &it->second;
		bool universal = false, ended = false;
		size_t span = 0;
		std::vector<uint32_t> ends;
		p.regular_ends(r, n, ends, universal, span, ended);
		// as in regular_predict: Earley takes every continuation
		if (universal) { r.earley = true; return nullptr; }
		p.note_scan_span(n, span, ended);
		if (span && p.grow_rules_->contains(x)) p.grow_child_completes_ = true;
		p.keep_longest_end(x, r, ends);
		for (const uint32_t k : ends)
			// an end alone reaches no set, so reach stays
			if (!last || k == 0)
				open_at(n + k).done.push_back(item(n + k, r.prod, 0, n, 1));
		return &(ends_here[x] = std::move(ends));
	}
	// The item engine keeps a completed item for a step over a class, eof
	// or a lookaround, and the build reads it.
	void keep_step(size_t x, size_t at, size_t prod) {
		if ((last && at > n) || !kept_here.insert(x).second) return;
		open_at(at).done.push_back(item(at, prod, 0, n, 1));
	}
	// as parser::predict, with its index of the first characters
	void predict_items(size_t x, bool groups_only, bool filter = true) {
		if (!predicted_here.insert(std::uint64_t(x) << 1 | groups_only)
			.second) return;
		if (filter && p.po.first_sets && p.po.predict_index && !at_end
			&& g.first_char_index(ch) < 256)
		{
			for (const auto& e : p.predict_candidates(x, ch))
				if ((!groups_only || a.group_production(e.prod))
					&& (!e.check || p.first_can_match(e.prod, e.con, n,
						ch, at_end)))
					add_item(n, item(n, e.prod, e.con, n, 0));
			return;
		}
		for (size_t q : g.prod_ids_of_literal(g.nt(x))) {
			if (groups_only && !a.group_production(q)) continue;
			for (size_t c = 0; c != g.n_conjs(q); ++c)
				if (!filter || p.first_can_match(q, c, n, ch, at_end))
					add_item(n, item(n, q, c, n, 0));
		}
	}
	// A symbol that no closure holds: a terminal, a zero-width test, the
	// scan, or the items of a nonterminal.
	template <typename Advance>
	void step(const lit<C, T>& l, kind k, Advance advance) {
		switch (k) {
		case kind::terminal:
			if (!at_end && ch == l.t()) advance(n + 1);
			break;
		case kind::char_class:
			if (at_end) break;
			if (const size_t q = g.get_char_class_production(l, ch);
				q != static_cast<size_t>(-1))
					keep_step(l.n(), n + 1, q), advance(n + 1);
			break;
		case kind::null: if (at_end) advance(n); break;
		case kind::eof:
			if (!at_end) break;
			// the production of eof as parser::scan_cc_function finds it
			if (const auto& ps = g.prod_ids_of_literal(l); ps.size() == 1)
				keep_step(l.n(), n, *ps.begin());
			else keep_step(l.n(), n, g.add_char_class_production(l, ch));
			advance(n);
			break;
		case kind::lookaround:
			if (!p.look_holds(l.n(), n, ch, at_end)) break;
			keep_step(l.n(), n, g.lookahead_production(l.n()));
			advance(n);
			break;
		case kind::scanned:
			if (const auto* ends = scanned_ends(l.n()))
				for (const uint32_t e : *ends) advance(n + e);
			else predict_items(l.n(), false);
			break;
		case kind::items: predict_items(l.n(), false); break;
		case kind::mixed: predict_items(l.n(), true); break;
		default: break;
		}
	}
	void complete(size_t x, size_t from) {
		if (p.grow_children_.contains(x)) p.grow_child_completes_ = true;
		if (p.any_conj) p.note_done(x, from);
		if (x == start_nt && from == 0 && last) accepted = true;
		if (from == n) {
			if (!done_set.insert(static_cast<uint32_t>(x)).second) return;
			// a later waiter reads done_here
			done_here.push_back(static_cast<uint32_t>(x));
			for (size_t k = 0; k < cur().entries.size(); ++k) {
				const entry e = cur().entries[k];
				if (a.waits_on(e.s, x))
					add_entry(n, a.go(e.s, x), e.from);
			}
			for (size_t k = 0; k < cur().items.size(); ++k) {
				const item it = cur().items[k];
				const lits<C, T>& b = g[it.prod][it.con];
				if (it.dot < b.size() && b[it.dot].nt()
					&& b[it.dot].n() == x)
					add_item(n, item(n, it.prod, it.con, it.from,
						it.dot + 1u));
			}
			return;
		}
		auto [mit, fresh] = memo.try_emplace(std::uint64_t(from) << 32 | x);
		if (fresh) {
			targets t{ static_cast<uint32_t>(memo_entries.size()), 0,
				static_cast<uint32_t>(memo_items.size()), 0 };
			for (const entry& e : waiting.at(from))
				if (a.waits_on(e.s, x))
					memo_entries.push_back({ a.go(e.s, x), e.from });
			for (const item& it : waiting_items.at(from)) {
				const lits<C, T>& b = g[it.prod][it.con];
				if (it.dot < b.size() && b[it.dot].nt()
					&& b[it.dot].n() == x)
					memo_items.push_back(item(0, it.prod, it.con,
						it.from, it.dot + 1u));
			}
			t.n_entries = static_cast<uint32_t>(memo_entries.size())
				- t.entries;
			t.n_items = static_cast<uint32_t>(memo_items.size()) - t.items;
			mit->second = t;
		}
		const targets t = mit->second;
		for (uint32_t k = t.entries; k != t.entries + t.n_entries; ++k)
			add_entry(n, memo_entries[k].s, memo_entries[k].from);
		for (uint32_t k = t.items; k != t.items + t.n_items; ++k) {
			item j = memo_items[k];
			j.set = static_cast<uint32_t>(n);
			add_item(n, j);
		}
	}
	void on_entry(const entry e) {
		const uint32_t s = e.s;
		if (const uint32_t ps = a.predicted(s); ps != none)
			add_entry(n, ps, n);
		for (size_t k = 0; k != a[s].done.size(); ++k)
			complete(a[s].done[k], e.from);
		const std::vector<uint32_t>& tl = steps_of(s);
		for (uint32_t k : tl) {
			if (k & at_position) {
				k &= ~at_position;
				if (!guard_holds(s, a[s].steps[k])) continue;
			}
			const typename automaton::symbol y = a[s].steps[k];
			step(y.l, y.k, [&](size_t at) {
				add_entry(at, a.go(s, y.key), e.from); });
		}
		for (size_t k = 0; k != done_here.size(); ++k)
			if (a.waits_on(s, done_here[k]))
				add_entry(n, a.go(s, done_here[k]), e.from);
	}
	// parser::divert without the gc and without the parked items, which
	// wait here in the set of their own position
	bool divert(const item& x) {
		if (g.negation_prefix(x.prod, x.con))
			p.negation_hits_.insert(p.hit_key(x.prod, x.con, x.from));
		auto [it, fresh] = p.groups_.try_emplace({ x.prod, x.from });
		auto& grp = it->second;
		if (fresh && x.from == n) grp.value = p.conjuncts_empty_here(x.prod)
			? conj_value::yes : conj_value::no;
		// a negated conjunct that matches the span fails it at once, so a
		// negation open since an early position costs no solver run here
		if (grp.value == conj_value::unknown && p.negative(x)) {
			MC(p.count(p.cnt.conjunction_failures);)
			MC(p.count_head(p.cnt.head_conjunction_failures, x.prod);)
			grp.value = conj_value::no;
			grp.items.clear();
		}
		if (grp.value == conj_value::yes) return false;
		if (grp.value == conj_value::no) return true;
		if (std::find(grp.items.begin(), grp.items.end(), x)
			== grp.items.end()) grp.items.push_back(x);
		return true;
	}
	void on_item(const item it) {
		const lits<C, T>& b = g[it.prod][it.con];
		if (it.dot == b.size()) {
			if (p.any_conj && g.conjunctive(it.prod) && divert(it)) return;
			cur().done.push_back(it);
			complete(g(it.prod).n(), it.from);
			return;
		}
		// a class step can add a production, so the body is not read later
		const lit<C, T> l = b[it.dot];
		const kind k = a.kind_of(l);
		const bool close = l.nt();
		auto advance = [&](size_t at) {
			add_item(at, item(at, it.prod, it.con, it.from, it.dot + 1u),
				close);
		};
		if (k == kind::states || k == kind::mixed)
			add_entry(n, a.start(l.n()), n);
		step(l, k, advance);
		if (l.nt() && done_set.contains(static_cast<uint32_t>(l.n())))
			advance(n);
	}
	// The waiters at from that start at from, for parser::possible_sets. A
	// wait counts only where the item engine predicts it, as a state has no
	// first sets. A wait marks its head only: one visit per possible_sets call.
	void possible_at(size_t from) {
		const T fch = from == n ? ch : p.in_->tat(from);
		const bool fend = from == n && at_end;
		std::vector<uint32_t> here;
		for (const entry& e : entries_at(from))
			if (e.from == from) here.push_back(e.s);
		size_t seen = 0;
		p.possible_sets(from, [&](auto&& visit) {
			for (const item& it : items_at(from)) {
				const lits<C, T>& b = g[it.prod][it.con];
				if (it.from == from && it.dot < b.size() && b[it.dot].nt())
					visit(it, b[it.dot].n());
			}
			// a visit can mark a nonterminal, so the list can grow
			for (; seen < p.possible_list_.size(); ++seen)
				for (const uint32_t s : here)
					for (const auto& w : a.waits_of(s,
						p.possible_list_[seen]))
						if (p.first_can_match(w.prod, 0, from, fch, fend))
							visit(item(from, w.prod, 0, from, w.dot),
								w.nt);
		});
	}
	void decide() {
		accepted_items.clear();
		p.decide_spans([this](size_t from) { possible_at(from); },
			[this](const item& x) { accepted_items.push_back(x); },
			[](const item&) {});
	}
	// The item engine predicts the start and a probe without the first sets.
	// A scanned probe runs its productions, as the item engine seeds them.
	void predict_rule(size_t x) {
		const kind k = a.nt_kind(x);
		if (k != kind::items && k != kind::empty) add_entry(n, a.start(x), n);
		if (k == kind::mixed || k == kind::items)
			predict_items(x, k == kind::mixed, false);
	}
	void start() { predict_rule(start_nt); }
	void seed_suffixes() {
		p.seed_suffixes(n, !at_end && !last, reach,
			[this](size_t w) { predict_rule(w); });
	}
	// A scan ends a probe in a later set, and no complete() reads that end.
	void scanned_probe_ends() {
		const auto& ts = g.suffix_tests();
		if (!p.any_conj || ts.empty()) return;
		for (const item& x : cur().done) {
			const size_t h = head(x);
			if (std::any_of(ts.begin(), ts.end(), [h](const auto& t) {
				return h == t.probe || h == t.qualified; }))
					p.note_done(h, x.from);
		}
	}
	// The input is read as the item engine reads it. Null when the start
	// is not a nonterminal with productions.
	std::optional<bool> run() {
		const kind sk = a.nt_kind(start_nt);
		if (sk != kind::states && sk != kind::mixed && sk != kind::items)
			return std::nullopt;
		auto& in = *p.in_;
		for (n = 0;; ++n) {
			ch = in.tcur(), at_end = last = in.teof();
			// a span parse sees the terminal after its span
			if (at_end && in.after) at_end = false, ch = *in.after;
			claims.resize(n + 1);
			done_here.clear(), done_set.clear(), predicted_here.clear();
			ends_here.clear(), kept_here.clear();
			p.pos_prev_ = n && n == p.pos_ + 1 ? p.pos_ch_ : in.prev(n);
			// a probe can start at a position that no item reaches
			seed_suffixes();
			if (n && (open.empty() || open.begin()->first != n)) {
				close_empty();
				if (last || reach == n || !in.tnext()) break;
				continue;
			}
			here = &open_at(n);
			// a free tail or a free head cannot read an invalid terminal
			if constexpr (terminal_traits<T>::has_invalid_value)
				if (n && is_invalid_terminal(p.pos_prev_))
					p.negation_hits_.clear(), p.suffix_floor_ = n;
			p.pos_ = n, p.pos_ch_ = ch, p.pos_at_end_ = at_end;
			p.groups_.clear(), p.done_nts_.clear(), p.suffix_max_.clear();
			scanned_probe_ends();
			if (n == 0) start();
			size_t se = 0, si = 0;
			for (;;) {
				while (se < cur().entries.size() || si < cur().items.size()) {
					while (se < cur().entries.size())
						on_entry(cur().entries[se++]);
					while (si < cur().items.size()) on_item(cur().items[si++]);
				}
				if (!p.any_conj) break;
				decide();
				if (p.cycle_.hit || accepted_items.empty()) break;
				for (const item& x : accepted_items)
					cur().done.push_back(x), complete(g(x.prod).n(), x.from);
			}
			if (p.cycle_.hit) return false;
			close_set();
			// no later set can be reached from a closed one
			if (last || reach == n || !in.tnext()) break;
		}
		// only a reject reports from the kept sets
		if (accepted) leave_tail(true), collect(), note_peak();
		return accepted;
	}
	size_t head(const item& x) const { return g(x.prod).n(); }
	// The gc of a closed set, as parser::pack_set: a later completion reads
	// only the waiters, and the build reads only the completed items.
	void close_set() {
		open_set& o = cur();
		std::vector<uint32_t> held;
		auto let_go = [&](size_t from) {
			if (keep_tail) held.push_back(static_cast<uint32_t>(from));
			else release(from);
		};
		std::vector<entry> w;
		// a waiter of its own position waits for a completion that only
		// another claim on that origin can give, so it claims nothing
		for (const entry& e : o.entries) {
			const bool waits = !a[e.s].waits.empty();
			if (waits) w.push_back(e);
			if (!waits || e.from == n) let_go(e.from);
			for (const auto& [h, q] : a[e.s].ends)
				o.done.push_back(item(n, q, 0, e.from, g.len(q, 0)));
		}
		waiting.close(w);
		waiting_scratch.clear();
		for (const item& it : o.items) {
			const lits<C, T>& b = g[it.prod][it.con];
			const bool drop = it.dot >= b.size() || !b[it.dot].nt();
			if (drop || it.from == n) let_go(it.from);
			if (!drop) waiting_scratch.push_back(it);
		}
		waiting_items.close(waiting_scratch);
		// an origin that no entry claims dies here as well, and a kept set
		// pins its own position until it leaves
		if (keep_tail) ++claims[n];
		else if (!claims[n]) dying.push_back(n);
		auto key = [this](const item& x) {
			return std::tuple<size_t, uint32_t, uint32_t, uint16_t>(
				head(x), x.from, x.prod, x.con);
		};
		std::sort(o.done.begin(), o.done.end(),
			[&key](const item& x, const item& y) { return key(x) < key(y); });
		// two states of one origin can hold the same item
		o.done.erase(std::unique(o.done.begin(), o.done.end()),
			o.done.end());
		done.close(o.done);
		// the move of a dense table allocates, so a kept set takes only
		// the vectors
		if (keep_tail) tail_bytes += tail.emplace(n, kept_set{
			std::move(o.entries), std::move(o.items), std::move(o.done),
			std::move(held) }).first->second.bytes();
		open.erase(open.begin()), here = nullptr;
		leave_tail();
		collect();
		note_peak();
	}
	// close_set of a position that no entry and no item reaches
	void close_empty() {
		waiting.close({}), waiting_items.close({}), done.close({});
		dying.push_back(n);
		leave_tail();
		collect();
		note_peak();
	}
	void note_peak() {
		peak_bytes = std::max(peak_bytes, closed_bytes() + tail_bytes);
	}
	// The window of a later reach starts at the window of n or after it.
	void leave_tail(bool all = false) {
		if (!keep_tail) return;
		const size_t w = all ? SIZE_MAX : p.error_window_of(n);
		while (!tail.empty() && tail.begin()->first < w) {
			auto it = tail.begin();
			const size_t m = it->first;
			for (const uint32_t f : it->second.held) release(f);
			// the pin, also of the open position at the end of an accept
			if (!--claims[m]) dying.push_back(m);
			tail_lo = m + 1;
			tail_bytes -= it->second.bytes();
			tail.erase(it);
		}
	}
	// The full set at w, null when no kept set holds it.
	const kept_set* kept_at(size_t w) const {
		if (w < tail_lo) return nullptr;
		auto it = tail.find(w);
		return it == tail.end() ? nullptr : &it->second;
	}
	// The items of a full set at its position, as the item engine has them.
	template <typename F>
	void items_of(const kept_set& o, size_t at, F&& f) const {
		for (const entry& e : o.entries)
			for (const std::uint64_t x : a[e.s].items)
				f(item(at, a.prod_of(x), 0, e.from, a.dot_of(x)));
		for (const item& it : o.items) f(it);
		for (const item& it : o.done) f(it);
	}
	// The waiters of a closed origin d, each with its nonterminal.
	template <typename F>
	void waiters_of(size_t d, F&& f) const {
		for (const entry& e : waiting.at(d))
			for (const typename automaton::wait& x : a[e.s].waits)
				f(x.nt, item(d, x.prod, 0, e.from, x.dot));
		for (const item& it : waiting_items.at(d))
			f(g[it.prod][it.con][it.dot].n(), it);
	}
	// the open position dies in close_set, after all its releases
	void release(size_t from) {
		if (!--claims[from] && from != n) dying.push_back(from);
	}
	// The waiters of a dead origin release the origins that they hold,
	// so a death can reach back to the start.
	void collect() {
		bool entries_full = false, items_full = false;
		while (!dying.empty()) {
			const size_t d = dying.back();
			dying.pop_back();
			++dead_origins;
			for (const entry& e : waiting.at(d))
				if (e.from < d) release(e.from);
			for (const item& it : waiting_items.at(d))
				if (it.from < d) release(it.from);
			entries_full |= waiting.kill(d, p.po.lr0_compact_min);
			items_full |= waiting_items.kill(d, p.po.lr0_compact_min);
		}
		if (entries_full) waiting.compact();
		if (items_full) waiting_items.compact();
		if (entries_full || items_full) ++compactions, sweep_memo();
	}
	// A key of a dead origin gives no more completions.
	void sweep_memo() {
		decltype(memo) live;
		std::vector<entry> le;
		std::vector<item> li;
		for (const auto& [k, t] : memo) {
			if (!claims[k >> 32]) continue;
			live.emplace(k, targets{ static_cast<uint32_t>(le.size()),
				t.n_entries, static_cast<uint32_t>(li.size()), t.n_items });
			const auto entries = std::span<const entry>(memo_entries)
				.subspan(t.entries, t.n_entries);
			const auto items = std::span<const item>(memo_items)
				.subspan(t.items, t.n_items);
			le.insert(le.end(), entries.begin(), entries.end());
			li.insert(li.end(), items.begin(), items.end());
		}
		// a copy, because the move of a dense table allocates in noexcept
		memo = live;
		std::swap(memo_entries, le), std::swap(memo_items, li);
	}
	size_t closed_bytes() const {
		return memo.size() * (sizeof(std::uint64_t) + sizeof(targets))
			+ memo_entries.capacity() * sizeof(entry)
			+ memo_items.capacity() * sizeof(item)
			+ waiting.bytes() + waiting_items.bytes() + done.bytes()
			+ claims.capacity() * sizeof(uint32_t);
	}
	// The build reads only the completed items and the automaton.
	void finish() {
		auto drop = [](auto& c) {
			if constexpr (requires { c.drop(); }) c.drop();
			else detail::drop_container(c);
		};
		drop(waiting), drop(waiting_items), drop(open), drop(memo),
		drop(memo_entries), drop(memo_items), drop(claims), drop(dying),
		drop(done_here),
		drop(done_set), drop(predicted_here), drop(ends_here),
		drop(kept_here), drop(step_cache), drop(step_scratch),
		drop(accepted_items), drop(tail), drop(waiting_scratch);
	}
	// The completed items of nt in a set with an origin in [lo, hi], as
	// parser::packed_items gives them.
	std::span<const item> completed(size_t set, size_t nt, size_t lo,
		size_t hi) const
	{
		const std::span<const item> v = done.at(set);
		auto b = std::partition_point(v.begin(), v.end(),
			[&](const item& x) {
				const size_t h = head(x);
				return h < nt || (h == nt && x.from < lo);
			});
		auto e = std::partition_point(b, v.end(), [&](const item& x) {
			return head(x) == nt && x.from <= hi;
		});
		return { b, e };
	}
	size_t chart_bytes() const {
		size_t b = closed_bytes();
		for (const auto& [at, o] : open)
			b += o.entries.capacity() * sizeof(entry)
				+ (o.items.capacity() + o.done.capacity()) * sizeof(item);
		for (const auto& [at, k] : tail) b += k.bytes();
		return b;
	}
};

// The automaton reads the grammar and the regular scan of the parse only.
template <typename C, typename T>
lr0_automaton<C, T>& parser<C, T>::lr0_automaton_of(size_t start) {
	std::vector<bool> scanned(regular_scan_.size());
	for (size_t x = 0; x != scanned.size(); ++x) scanned[x] = regular_leaf(x);
	const std::pair key{ g.changes(), start };
	if (lr0_automata_.size() >= most_kept_automata
		&& !lr0_automata_.contains(key)) lr0_automata_.clear();
	lr0_kept& k = lr0_automata_[key];
	if (k.grow_children != grow_children_) k.grow_children = grow_children_,
		k.grow_rules = g.nonterminals_over(grow_children_);
	grow_rules_ = &k.grow_rules;
	if (!k.a || k.scanned != scanned) {
		k.scanned = scanned;
		k.a = std::make_unique<lr0_automaton<C, T>>(g,
			[scanned = std::move(scanned)](size_t x) {
				return x < scanned.size() && scanned[x]; });
	}
	return *k.a;
}
// The build of a binarized tree reads the incomplete items. A start with only
// negated conjuncts accepts when its item is missing, and the recognizer
// accepts only on a completed start.
template <typename C, typename T>
bool parser<C, T>::lr0_applies() const {
	return po.lr0_states && po.tree_path == parse_tree_path::bintree_path
		&& o.dynamic_grow_nts.empty() && !in_->isstream() && !o.binarize
		&& !g.start_has_negation_only(po.start != SIZE_MAX
			? g.nt(po.start) : g.start_literal());
}
template <typename C, typename T>
std::optional<bool> parser<C, T>::lr0_recognize() {
	const lit<C, T> start_lit = po.start != SIZE_MAX ? g.nt(po.start)
		: g.start_literal();
	if (!start_lit.nt()) return std::nullopt;
	// a later run of the item engine counts the decisions of the groups
	MC(const counters saved = cnt;)
	MC(if (po.measure_counters)
		report_.kb(label::lr0_rss_before, measures::current_rss_kb());)
	regular_scan_init(start_lit);
	// a variant or a grown rule changes the productions between parses
	predictions_by_first.clear(), rest_fits_.clear();
	cycle_ = {}, negation_hits_.clear();
	scan_spans_.clear(), reset_suffixes();
	auto lr = std::make_unique<lr0_recognizer<C, T>>(*this, start_lit.n());
	// only the error report of a reject reads the sets of the window
	lr->keep_tail = !any_conj && !po.recognize_only && po.find_error
		&& !po.enable_gc && !po.lr0_check;
	MC(const size_t kept_states = lr->a.size();)
	const std::optional<bool> r = lr->run();
	lr0_reach_ = lr->reach;
	const bool tree = r && *r && !po.lr0_check;
#ifdef TAU_PARSER_MEASURE_COUNTERS
	if (!tree) cnt = saved;
	if (r && po.measure_counters) {
		cnt.lr0_runs = 1;
		cnt.lr0_accepts = *r ? 1 : 0;
		cnt.lr0_entries = lr->entries;
		cnt.lr0_entry_items = lr->entry_items;
		cnt.lr0_items = lr->items;
		cnt.head_lr0_items = std::move(lr->head_items);
		cnt.lr0_states = lr->a.size();
		cnt.lr0_new_states = lr->a.size() - kept_states;
		cnt.lr0_transitions = lr->a.transitions();
		cnt.lr0_chart_kb = lr->chart_bytes() / 1024;
		cnt.lr0_chart_peak_kb = lr->peak_bytes / 1024;
		cnt.lr0_dead_origins = lr->dead_origins;
		cnt.lr0_compactions = lr->compactions;
	}
#endif
	if (tree) lr->finish(), lr0_ = std::move(lr);
	else {
		// only a replay in the fast mode starts at the window, and a failed
		// lookahead check gets no replay
		if (r && !*r && lr->keep_tail && !cycle_.hit && !look_failed_
			&& (po.first_sets || !regular_scan_.empty()))
			lr0_reject_ = std::move(lr);
		lr.reset(), in_->rewind();
	}
	MC(if (po.measure_counters)
		report_.kb(label::lr0_peak_rss_after, measures::peak_rss_kb());)
	// the caller reads the cycle, and the item engine clears it
	groups_.clear(), done_nts_.clear(), reset_suffixes();
	return r;
}
// The waiters of an origin before the window, sorted by nonterminal as
// close_waiters leaves a closed position.
template <typename C, typename T>
void parser<C, T>::seed_waiters(size_t d) {
	if (seeded_[d]) return;
	seeded_[d] = true;
	auto& v = cache[d];
	lr0_reject_->waiters_of(d, [&v](size_t nt, const item& x) {
		v.push_back(wait_entry{ static_cast<uint32_t>(nt), x }); });
	auto key = [](const wait_entry& e) {
		const item& x = e.it;
		return std::tie(e.nt, x.prod, x.con, x.from, x.dot);
	};
	std::sort(v.begin(), v.end(), [&key](const wait_entry& a,
		const wait_entry& b) { return key(a) < key(b); });
	// two states of one origin can hold the same item
	v.erase(std::unique(v.begin(), v.end(), [&key](const wait_entry& a,
		const wait_entry& b) { return key(a) == key(b); }), v.end());
}

} // namespace idni
#endif // __IDNI__PARSER__PARSER_LR0_TMPL_H__
