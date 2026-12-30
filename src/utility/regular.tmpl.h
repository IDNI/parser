// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <algorithm>
#include <iterator>
#include <map>

#include "hashing.h"
#include "regular.h"

namespace idni::regular {

// ---- char_set ---------------------------------------------------------------

inline char_set char_set::of(code c) { return range(c, c); }

inline char_set char_set::range(code lo, code hi) {
	char_set s;
	if (lo <= hi) s.ranges.push_back({ lo, hi });
	return s;
}

inline char_set char_set::at_edge() {
	char_set s;
	s.edge = true;
	return s;
}

inline char_set& char_set::add(code lo, code hi) {
	*this = unite(range(lo, hi));
	return *this;
}

inline bool char_set::contains(symbol s) const {
	if (s == regular::edge) return edge;
	auto it = std::upper_bound(ranges.begin(), ranges.end(), s,
		[](symbol v, const std::pair<code, code>& r) { return v < r.first; });
	return it != ranges.begin() && s <= std::prev(it)->second;
}

inline bool char_set::none() const { return ranges.empty() && !edge; }

inline bool char_set::full(code max) const {
	return ranges.size() == 1 && ranges[0].first == 0
		&& ranges[0].second == max;
}

inline char_set char_set::unite(const char_set& o) const {
	// both lists are sorted, so a merge keeps the order without a sort
	std::vector<std::pair<code, code>> all;
	all.reserve(ranges.size() + o.ranges.size());
	std::merge(ranges.begin(), ranges.end(), o.ranges.begin(), o.ranges.end(),
		std::back_inserter(all));
	char_set r;
	r.edge = edge || o.edge;
	for (const auto& [lo, hi] : all) {
		// adjacent intervals merge, so equal sets have equal ranges
		if (!r.ranges.empty() && (lo <= r.ranges.back().second
				|| lo - 1 == r.ranges.back().second))
			r.ranges.back().second = std::max(r.ranges.back().second, hi);
		else r.ranges.push_back({ lo, hi });
	}
	return r;
}

inline char_set char_set::intersect(const char_set& o) const {
	char_set r;
	r.edge = edge && o.edge;
	size_t i = 0, j = 0;
	while (i < ranges.size() && j < o.ranges.size()) {
		code lo = std::max(ranges[i].first, o.ranges[j].first);
		code hi = std::min(ranges[i].second, o.ranges[j].second);
		if (lo <= hi) r.ranges.push_back({ lo, hi });
		if (ranges[i].second < o.ranges[j].second) ++i;
		else ++j;
	}
	return r;
}

inline char_set char_set::complement(code max) const {
	char_set r;
	r.edge = !edge;
	code next = 0;
	bool open = true;
	for (const auto& [lo, hi] : ranges) {
		if (lo > next) r.ranges.push_back({ next, lo - 1 });
		if (hi == max) { open = false; break; }
		next = hi + 1;
	}
	if (open && next <= max) r.ranges.push_back({ next, max });
	return r;
}

inline std::uint64_t char_set_hash::operator()(const char_set& s) const {
	std::uint64_t h = portable_hash(s.ranges);
	hash_combine(h, s.edge);
	return h;
}

// ---- node -------------------------------------------------------------------

template <typename C>
bool store<C>::slot_equal::operator()(const probe& p, const slot& x) const
	noexcept
{
	if (p.hash != x.hash) return false;
	const node& n = p.nodes[x.id];
	return n.k == p.k && n.set == p.set
		&& std::ranges::equal(n.args, p.args);
}

// The table holds the new element and the index gets it last. A throw of the
// index insert removes the element, so each element has an index entry.
template <typename V, typename F>
void index_last(V& table, F&& insert) {
#ifdef __cpp_exceptions
	try { insert(); } catch (...) { table.pop_back(); throw; }
#else
	insert();
#endif
}

// ---- store ------------------------------------------------------------------

template <typename C>
store<C>::store() {
	empty_ = make(kind::empty, 0, {});
	eps_ = make(kind::eps, 0, {});
	const expr none[] = { empty_ };
	all_ = make(kind::neg, 0, none);
	any_ = set(char_set::range(0, max_code));
}

template <typename C>
store<C>::store(const store& o)
	: nodes_(o.nodes_), ids_(std::make_unique<id_table>(*o.ids_)),
	  sets_(o.sets_), set_ids_(std::make_unique<set_id_table>(*o.set_ids_)),
	  empty_(o.empty_), eps_(o.eps_), all_(o.all_), any_(o.any_) {}

template <typename C>
expr store<C>::make(kind k, std::uint32_t set, std::span<const expr> args) {
	bool look = false, back = false, null = false;
	// children exist before their parent, so the attributes need no walk
	for (expr a : args)
		look = look || nodes_[a].look, back = back || nodes_[a].back;
	switch (k) {
	case kind::empty: case kind::set: break;
	case kind::eps: case kind::star: null = true; break;
	case kind::ahead: look = true; break;
	case kind::behind: look = back = true; break;
	case kind::cat: null = nodes_[args[0]].null && nodes_[args[1]].null; break;
	case kind::alt:
		for (expr a : args) null = null || nodes_[a].null;
		break;
	case kind::conj:
		null = true;
		for (expr a : args) null = null && nodes_[a].null;
		break;
	case kind::neg: null = !nodes_[args[0]].null; break;
	}
	std::uint64_t h = args.size();
	for (expr a : args) hash_combine(h, a);
	hash_combine(h, k, set);
	if (auto it = ids_->find(probe{ h, k, set, args, nodes_ });
			it != ids_->end())
		return it->id;
	reserve_one_more(ids_);
	const expr id = static_cast<expr>(nodes_.size());
	nodes_.push_back({ k, set, std::vector<expr>(args.begin(), args.end()),
		look, back, null });
	index_last(nodes_, [&] { ids_->insert(slot{ h, id }); });
	return id;
}

template <typename C>
std::uint32_t store<C>::intern_set(char_set s) {
	if (auto it = set_ids_->find(s); it != set_ids_->end()) return it->second;
	reserve_one_more(set_ids_);
	const auto id = static_cast<std::uint32_t>(sets_.size());
	sets_.push_back(s);
	index_last(sets_, [&] { set_ids_->emplace(std::move(s), id); });
	return id;
}

template <typename C>
expr store<C>::set(char_set s) {
	s.edge = false;
	if (s.none()) return empty_;
	return make(kind::set, intern_set(std::move(s)), {});
}

template <typename C>
expr store<C>::chars(code lo, code hi) { return set(char_set::range(lo, hi)); }

template <typename C>
expr store<C>::ahead(char_set s) {
	if (s.none()) return empty_;
	if (s.edge && s.full(max_code)) return eps_;
	return make(kind::ahead, intern_set(std::move(s)), {});
}

template <typename C>
expr store<C>::behind(char_set s) {
	if (s.none()) return empty_;
	if (s.edge && s.full(max_code)) return eps_;
	return make(kind::behind, intern_set(std::move(s)), {});
}

template <typename C>
expr store<C>::cat(expr a, expr b) {
	if (a == empty_ || b == empty_) return empty_;
	if (a == eps_) return b;
	if (b == eps_) return a;
	if (a == all_ && b == all_) return all_;
	if (nodes_[a].k != kind::cat) {
		const expr ab[] = { a, b };
		return make(kind::cat, 0, ab);
	}
	// (x y) b is x (y b), so a chain stays right-nested
	std::vector<expr> chain;
	while (nodes_[a].k == kind::cat)
		chain.push_back(nodes_[a].args[0]), a = nodes_[a].args[1];
	chain.push_back(a);
	expr r = b;
	for (size_t i = chain.size(); i-- > 0; ) {
		const expr xr[] = { chain[i], r };
		r = make(kind::cat, 0, xr);
	}
	return r;
}

template <typename C>
expr store<C>::seq(const std::vector<expr>& xs) {
	expr r = eps_;
	for (size_t i = xs.size(); i-- > 0; ) r = cat(xs[i], r);
	return r;
}

template <typename C>
expr store<C>::word(std::basic_string_view<C> w) {
	expr r = eps_;
	for (size_t i = w.size(); i-- > 0; )
		r = cat(set(char_set::of(to_code(w[i]))), r);
	return r;
}

template <typename C>
expr store<C>::alt(std::vector<expr> xs) { return nary(kind::alt, std::move(xs)); }

template <typename C>
expr store<C>::conj(std::vector<expr> xs) { return nary(kind::conj, std::move(xs)); }

template <typename C>
expr store<C>::neg(expr a) {
	if (nodes_[a].k == kind::neg) return nodes_[a].args[0];
	const expr x[] = { a };
	return make(kind::neg, 0, x);
}

template <typename C>
expr store<C>::star(expr a) {
	if (a == empty_ || a == eps_) return eps_;
	if (nodes_[a].k == kind::star) return a;
	if (a == any_ || a == all_) return all_;
	const expr x[] = { a };
	return make(kind::star, 0, x);
}

template <typename C>
expr store<C>::opt(expr a) { return alt({ a, eps_ }); }

template <typename C>
expr store<C>::nary(kind k, std::vector<expr> xs) {
	const bool is_alt = k == kind::alt;
	// the unit of the operation is dropped, its zero absorbs the rest
	const expr unit = is_alt ? empty_ : all_, zero = is_alt ? all_ : empty_;
	std::vector<expr> f;
	char_set sets = is_alt ? char_set{} : char_set::range(0, max_code);
	bool has_set = false;
	for (size_t i = 0; i < xs.size(); ++i) {
		const expr x = xs[i];
		const node& n = nodes_[x];
		if (n.k == k) {
			for (expr y : n.args) xs.push_back(y);
			continue;
		}
		if (x == unit) continue;
		if (x == zero) return zero;
		if (n.k == kind::set) {
			sets = is_alt ? sets.unite(sets_[n.set])
				: sets.intersect(sets_[n.set]);
			has_set = true;
			continue;
		}
		f.push_back(x);
	}
	if (has_set) {
		expr s = set(std::move(sets));
		if (s != empty_) f.push_back(s);
		else if (!is_alt) return empty_;
	}
	std::sort(f.begin(), f.end());
	f.erase(std::unique(f.begin(), f.end()), f.end());
	for (expr x : f)
		if (nodes_[x].k == kind::neg && std::binary_search(
				f.begin(), f.end(), nodes_[x].args[0]))
			return zero;
	if (f.empty()) return unit;
	if (f.size() == 1) return f[0];
	return make(k, 0, f);
}

template <typename C>
bool store<C>::nullable(expr r, symbol prev, symbol next) {
	if (!nodes_[r].look) return nodes_[r].null;
	if (++null_gen_ == 0)
		std::fill(null_stamp_.begin(), null_stamp_.end(), 0), null_gen_ = 1;
	return nullable_memo(r, prev, next);
}

template <typename C>
bool store<C>::nullable_memo(expr r, symbol prev, symbol next) {
	if (!nodes_[r].look) return nodes_[r].null;
	null_stamp_.resize(nodes_.size(), 0);
	null_val_.resize(nodes_.size(), 0);
	if (null_stamp_[r] == null_gen_) return null_val_[r];
	auto value = [&](expr x) -> bool {
		return nodes_[x].look ? null_val_[x] : nodes_[x].null;
	};
	// post-order over the nodes that hold a lookaround
	null_stack_.assign(1, r);
	while (!null_stack_.empty()) {
		const expr x = null_stack_.back();
		if (null_stamp_[x] == null_gen_) { null_stack_.pop_back(); continue; }
		const node& n = nodes_[x];
		bool ready = true;
		for (expr a : n.args)
			if (nodes_[a].look && null_stamp_[a] != null_gen_)
				null_stack_.push_back(a), ready = false;
		if (!ready) continue;
		null_stack_.pop_back();
		bool v = false;
		switch (n.k) {
		case kind::empty: case kind::set: break;
		case kind::eps: case kind::star: v = true; break;
		case kind::ahead: v = sets_[n.set].contains(next); break;
		case kind::behind: v = sets_[n.set].contains(prev); break;
		case kind::cat: v = value(n.args[0]) && value(n.args[1]); break;
		case kind::alt:
			for (expr a : n.args) v = v || value(a);
			break;
		case kind::conj:
			v = true;
			for (expr a : n.args) v = v && value(a);
			break;
		case kind::neg: v = !value(n.args[0]); break;
		}
		null_stamp_[x] = null_gen_;
		null_val_[x] = v;
	}
	return null_val_[r];
}

template <typename C>
expr store<C>::deriv(expr r, symbol prev, code c) {
	// Every nullable query in this call has the same previous and next symbols.
	if (++null_gen_ == 0)
		std::fill(null_stamp_.begin(), null_stamp_.end(), 0), null_gen_ = 1;
	if (++der_gen_ == 0)
		std::fill(der_stamp_.begin(), der_stamp_.end(), 0), der_gen_ = 1;
	// the nodes made below are never derived in this call
	der_stamp_.resize(nodes_.size(), 0);
	der_val_.resize(nodes_.size(), 0);
	auto done = [&](expr x, expr d) { der_stamp_[x] = der_gen_, der_val_[x] = d; };
	// post-order: a node opens first and closes when its operands are done
	der_stack_.assign(1, { r, false });
	while (!der_stack_.empty()) {
		const auto [x, opened] = der_stack_.back();
		if (der_stamp_[x] == der_gen_) { der_stack_.pop_back(); continue; }
		const kind k = nodes_[x].k;
		if (!opened) {
			der_stack_.back().second = true;
			switch (k) {
			case kind::empty: case kind::eps:
			case kind::ahead: case kind::behind:
				done(x, empty_), der_stack_.pop_back();
				break;
			case kind::set:
				done(x, sets_[nodes_[x].set].contains(c) ? eps_ : empty_);
				der_stack_.pop_back();
				break;
			case kind::cat: {
				const expr a = nodes_[x].args[0], b = nodes_[x].args[1];
				der_stack_.push_back({ a, false });
				if (nullable_memo(a, prev, c)) der_stack_.push_back({ b, false });
				break;
			}
			default:
				for (expr a : nodes_[x].args)
					der_stack_.push_back({ a, false });
			}
			continue;
		}
		der_stack_.pop_back();
		expr d = empty_;
		switch (k) {
		case kind::cat: {
			const expr a = nodes_[x].args[0], b = nodes_[x].args[1];
			d = cat(der_val_[a], b);
			if (nullable_memo(a, prev, c)) d = alt({ d, der_val_[b] });
			break;
		}
		case kind::star: d = cat(der_val_[nodes_[x].args[0]], x); break;
		case kind::neg: d = neg(der_val_[nodes_[x].args[0]]); break;
		case kind::alt: case kind::conj: {
			std::vector<expr> ds;
			for (expr a : nodes_[x].args) ds.push_back(der_val_[a]);
			d = k == kind::alt ? alt(std::move(ds)) : conj(std::move(ds));
			break;
		}
		default: break;
		}
		done(x, d);
	}
	return der_val_[r];
}

template <typename C>
void store<C>::sets_of(expr r, std::vector<std::uint32_t>& all,
	std::vector<std::uint32_t>& behind, std::vector<std::uint32_t>* ahead) const
{
	std::vector<bool> seen(nodes_.size(), false);
	std::vector<expr> st{ r };
	seen[r] = true;
	while (!st.empty()) {
		const node& n = nodes_[st.back()];
		st.pop_back();
		if (n.k == kind::set || n.k == kind::ahead || n.k == kind::behind)
			all.push_back(n.set);
		if (n.k == kind::behind) behind.push_back(n.set);
		if (n.k == kind::ahead && ahead) ahead->push_back(n.set);
		for (expr a : n.args)
			if (!seen[a]) seen[a] = true, st.push_back(a);
	}
	for (auto* v : { &all, &behind, ahead }) {
		if (!v) continue;
		std::sort(v->begin(), v->end());
		v->erase(std::unique(v->begin(), v->end()), v->end());
	}
}

template <typename C>
dfa<C>& store<C>::automaton(expr r) {
	if (auto it = dfas_->find(r); it != dfas_->end()) return *it->second;
	auto d = std::make_unique<dfa<C>>(*this, r);
	reserve_one_more(dfas_);
	return *dfas_->emplace(r, std::move(d)).first->second;
}

template <typename C>
std::size_t store<C>::count(expr r) const {
	std::vector<bool> seen(nodes_.size(), false);
	std::vector<expr> st{ r };
	seen[r] = true;
	std::size_t n = 0;
	while (!st.empty()) {
		const node& x = nodes_[st.back()];
		st.pop_back(), ++n;
		for (expr a : x.args)
			if (!seen[a]) seen[a] = true, st.push_back(a);
	}
	return n;
}

inline void show_code(std::string& out, code c) {
	static const char* hex = "0123456789abcdef";
	if (c >= 0x20 && c < 0x7f && c != '\\' && c != ']' && c != '['
		&& c != '-' && c != '^' && c != '\'' && c != '"')
			out += static_cast<char>(c);
	else if (c <= 0xff) out += "\\x", out += hex[c >> 4], out += hex[c & 15];
	else {
		out += "\\u{";
		bool lead = true;
		for (int sh = 28; sh >= 0; sh -= 4) {
			const code d = (c >> sh) & 15;
			if (lead && d == 0 && sh) continue;
			lead = false, out += hex[d];
		}
		out += '}';
	}
}

inline void show_set(std::string& out, const char_set& s) {
	out += '[';
	for (const auto& [lo, hi] : s.ranges) {
		show_code(out, lo);
		if (hi != lo) out += '-', show_code(out, hi);
	}
	out += ']';
	if (s.edge) out += s.ranges.empty() ? "eof" : "|eof";
}

template <typename C>
std::string store<C>::show(expr r, std::size_t max) const {
	std::string out;
	// a frame is a node and the number of its operands written so far
	std::vector<std::pair<expr, std::size_t>> st{ { r, 0 } };
	while (!st.empty() && out.size() < max) {
		auto& [x, i] = st.back();
		const node& n = nodes_[x];
		const bool nary = n.k == kind::cat || n.k == kind::alt
			|| n.k == kind::conj;
		if (i == 0) switch (n.k) {
			case kind::empty: out += "empty"; break;
			case kind::eps: out += "eps"; break;
			case kind::set: show_set(out, sets_[n.set]); break;
			case kind::ahead: out += '>', show_set(out, sets_[n.set]);
				break;
			case kind::behind: out += '<', show_set(out, sets_[n.set]);
				break;
			case kind::neg: out += x == all_ ? "all" : "~"; break;
			default: if (nary) out += '(';
		}
		if (x == all_ || i == n.args.size()) {
			if (nary) out += ')';
			else if (n.k == kind::star) out += '*';
			st.pop_back();
			continue;
		}
		if (i > 0) out += n.k == kind::cat ? " "
			: n.k == kind::alt ? " | " : " & ";
		const expr a = n.args[i++];
		st.push_back({ a, 0 });
	}
	if (!st.empty()) out += " ...";
	return out;
}

// ---- dfa --------------------------------------------------------------------

template <typename C>
dfa<C>::dfa(store<C>& rs, expr root) : rs_(rs), root_(root) {
	std::vector<std::uint32_t> sets, behind, ahead;
	rs_.sets_of(root_, sets, behind, &ahead);
	if constexpr (sizeof(C) == 1) {
		nclass_ = 256;
		rep_.resize(256);
		for (code c = 0; c != 256; ++c) rep_[c] = c;
	} else {
		// the minterms: the intervals between all bounds of the sets,
		// grouped by the sets that hold them
		std::vector<code> cuts{ 0 };
		for (auto id : sets)
			for (const auto& [lo, hi] : rs_.set_of(id).ranges) {
				cuts.push_back(lo);
				if (hi != store<C>::max_code) cuts.push_back(hi + 1);
			}
		std::sort(cuts.begin(), cuts.end());
		cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
		const size_t words = (sets.size() + 63) / 64;
		std::vector<std::uint64_t> sig(cuts.size() * words, 0);
		for (size_t j = 0; j != sets.size(); ++j)
			for (const auto& [lo, hi] : rs_.set_of(sets[j]).ranges) {
				auto first = std::lower_bound(cuts.begin(), cuts.end(), lo);
				auto last = std::upper_bound(first, cuts.end(), hi);
				for (auto i = static_cast<size_t>(first - cuts.begin());
						i != static_cast<size_t>(last - cuts.begin()); ++i)
					sig[i * words + j / 64] |= std::uint64_t(1) << (j % 64);
			}
		std::map<std::vector<std::uint64_t>, std::uint32_t> minterm;
		for (size_t i = 0; i != cuts.size(); ++i) {
			std::vector<std::uint64_t> key(
				sig.begin() + static_cast<std::ptrdiff_t>(i * words),
				sig.begin() + static_cast<std::ptrdiff_t>((i + 1) * words));
			auto [it, fresh] = minterm.try_emplace(std::move(key), nclass_);
			if (fresh) rep_.push_back(cuts[i]), ++nclass_;
			if (bound_class_.empty() || bound_class_.back() != it->second)
				bounds_.push_back(cuts[i]),
				bound_class_.push_back(it->second);
		}
		for (code c = 0; c != 128; ++c) {
			auto it = std::upper_bound(bounds_.begin(), bounds_.end(), c);
			ascii_[c] = bound_class_[static_cast<size_t>(
				it - bounds_.begin()) - 1];
		}
	}
	// the previous character matters only through the lookbehind sets
	std::map<std::vector<bool>, std::uint32_t> sigs;
	for (std::uint32_t c = 0; c <= nclass_; ++c) {
		std::vector<bool> key;
		for (auto id : behind) key.push_back(rs_.set_of(id).contains(
			rep_symbol(c)));
		prev_sig_.push_back(sigs.try_emplace(std::move(key),
			static_cast<std::uint32_t>(sigs.size())).first->second);
	}
	// a derivative makes no lookahead, so the next character matters to
	// nullable only through the lookahead sets of the root
	std::map<std::vector<bool>, std::uint32_t> looks;
	for (std::uint32_t c = 0; c <= nclass_; ++c) {
		std::vector<bool> key;
		for (auto id : ahead) key.push_back(rs_.set_of(id).contains(
			rep_symbol(c)));
		look_group_.push_back(looks.try_emplace(std::move(key),
			static_cast<std::uint32_t>(looks.size())).first->second);
	}
	group_first_.assign(looks.size() + 1, 0);
	for (auto g : look_group_) ++group_first_[g + 1];
	for (size_t g = 1; g != group_first_.size(); ++g)
		group_first_[g] += group_first_[g - 1];
	group_classes_.resize(look_group_.size());
	std::vector<std::uint32_t> fill(group_first_.begin(),
		group_first_.end() - 1);
	for (std::uint32_t c = 0; c <= nclass_; ++c)
		group_classes_[fill[look_group_[c]]++] = c;
	starts_.assign(nclass_ + 1, -1);
	dead_ = get(rs_.empty_set(), nclass_);
}

template <typename C>
symbol dfa<C>::rep_symbol(std::uint32_t c) const {
	return c == nclass_ ? edge : rep_[c];
}

template <typename C>
std::uint32_t dfa<C>::class_of(C ch) const {
	const code c = store<C>::to_code(ch);
	if constexpr (sizeof(C) == 1) return c;
	else {
		if (c < 128) return ascii_[c];
		auto it = std::upper_bound(bounds_.begin(), bounds_.end(), c);
		return bound_class_[static_cast<size_t>(it - bounds_.begin()) - 1];
	}
}

template <typename C>
typename dfa<C>::state_id dfa<C>::get(expr r, std::uint32_t pclass) {
	const std::uint32_t prev = rs_[r].back ? prev_sig_[pclass] : 0;
	const std::uint64_t key = std::uint64_t(r) << 32 | prev;
	if (auto it = index_->find(key); it != index_->end()) return it->second;
	reserve_one_more(index_);
	// A table that is longer than the states is harmless.
	const auto id = static_cast<state_id>(states_.size());
	next_.resize((states_.size() + 1) * stride(), -1);
	acc_.resize((states_.size() + 1) * (stride() + 1), 2);
	states_.push_back({ r, prev, rep_symbol(pclass) });
	index_last(states_, [&] { index_->emplace(key, id); });
	return id;
}

template <typename C>
typename dfa<C>::state_id dfa<C>::start(std::uint32_t pclass) {
	auto& s = starts_[pclass];
	if (s < 0) s = get(root_, pclass);
	return s;
}

template <typename C>
typename dfa<C>::state_id dfa<C>::step(state_id s, std::uint32_t c) {
	const state st = states_[static_cast<size_t>(s)];
	++derivs_;
	const state_id t = get(rs_.deriv(st.r, st.prep, rep_[c]), c);
	next_[static_cast<size_t>(s) * stride() + c] = t;
	return t;
}

// An entry of acc_ is 0 or 1 when known, 2 when not computed, and 3 or 4
// when the test of another class of its lookahead group gave 0 or 1. Each
// class still takes its own accept test, so the step counts stay the same.
template <typename C>
std::uint8_t dfa<C>::accepts(state_id s, std::uint32_t c) {
	std::uint8_t* row = acc_.data() + static_cast<size_t>(s) * (stride() + 1);
	if (row[c] > 2) return row[c] -= 3;
	const state& st = states_[static_cast<size_t>(s)];
	const std::uint8_t a = rs_.nullable(st.r, st.prep, rep_symbol(c)) ? 1 : 0;
	const std::uint32_t g = look_group_[c];
	for (auto i = group_first_[g]; i != group_first_[g + 1]; ++i) {
		std::uint8_t& e = row[group_classes_[i]];
		if (e == 2) e = static_cast<std::uint8_t>(a + 3);
	}
	row[c] = a;
	return a;
}

template <typename C>
template <typename F>
void dfa<C>::scan(std::uint32_t pclass, std::basic_string_view<C> in,
	std::size_t start, F&& on_end)
{
	const std::uint32_t at_edge = nclass_;
	const state_id dead = dead_;
	const size_t n = stride();
	state_id s = starts_[pclass];
	if (s < 0) s = this->start(pclass);
	for (size_t e = start; ; ++e) {
		if (s == dead) return;
		const std::uint32_t c = e < in.size() ? class_of(in[e]) : at_edge;
		const size_t i = static_cast<size_t>(s);
		std::uint8_t a = acc_[i * (n + 1) + c];
		if (a > 1) a = accepts(s, c);
		if (a) on_end(e);
		if (e == in.size()) return;
		const state_id t = next_[i * n + c];
		s = t < 0 ? step(s, c) : t;
	}
}

template <typename C>
template <typename F>
void dfa<C>::ends(std::optional<C> prev, std::basic_string_view<C> rest,
	F&& on_end)
{
	scan(prev ? class_of(*prev) : nclass_, rest, 0, std::forward<F>(on_end));
}

template <typename C>
template <typename F>
void dfa<C>::ends(std::basic_string_view<C> in, std::size_t start, F&& on_end)
{
	scan(start ? class_of(in[start - 1]) : nclass_, in, start,
		std::forward<F>(on_end));
}

template <typename C>
template <typename N, typename F>
std::size_t dfa<C>::ends_from(std::optional<C> prev, N&& next, F&& on_end,
	bool* universal)
{
	if (universal) *universal = false;
	const std::uint32_t at_edge = nclass_;
	const state_id dead = dead_;
	const size_t n = stride();
	state_id s = start(prev ? class_of(*prev) : at_edge);
	for (size_t k = 0; ; ++k) {
		if (s == dead) return k;
		if (universal && states_[static_cast<size_t>(s)].r == rs_.all())
			return *universal = true, k;
		const std::optional<C> ch = next(k);
		const std::uint32_t c = ch ? class_of(*ch) : at_edge;
		const size_t i = static_cast<size_t>(s);
		std::uint8_t a = acc_[i * (n + 1) + c];
		if (a > 1) a = accepts(s, c);
		if (a) {
			if constexpr (std::is_same_v<std::invoke_result_t<F&, size_t>,
				bool>) { if (!on_end(k)) return k; }
			else on_end(k);
		}
		if (!ch) return k;
		const state_id t = next_[i * n + c];
		s = t < 0 ? step(s, c) : t;
	}
}

template <typename C>
bool dfa<C>::has_state(expr r) const {
	for (const state& s : states_) if (s.r == r) return true;
	return false;
}

template <typename C>
std::optional<std::size_t> dfa<C>::longest(std::basic_string_view<C> in,
	std::size_t start)
{
	std::optional<std::size_t> r;
	ends(in, start, [&](std::size_t e) { r = e; });
	return r;
}

template <typename C>
std::size_t dfa<C>::complete() {
	std::vector<state_id> todo;
	for (std::uint32_t p = 0; p <= nclass_; ++p) todo.push_back(start(p));
	std::vector<bool> done;
	while (!todo.empty()) {
		const state_id s = todo.back();
		todo.pop_back();
		const size_t i = static_cast<size_t>(s);
		if (done.size() <= i) done.resize(i + 1, false);
		if (done[i]) continue;
		done[i] = true;
		for (std::uint32_t c = 0; c != nclass_; ++c) {
			const state_id t = next_[i * stride() + c];
			todo.push_back(t < 0 ? step(s, c) : t);
		}
	}
	return states_.size();
}

template <typename C>
std::optional<char_set> dfa<C>::continuations(std::size_t& steps,
	std::optional<code> stop)
{
	// A byte DFA has a class for each byte. Bytes in the same sets step
	// alike, so one byte of each such group is enough.
	std::vector<std::uint32_t> reps, group(nclass_);
	if constexpr (sizeof(C) == 1) {
		std::vector<std::uint32_t> sets, behind;
		rs_.sets_of(root_, sets, behind);
		sets.insert(sets.end(), behind.begin(), behind.end());
		std::map<std::vector<bool>, std::uint32_t> sig;
		for (std::uint32_t c = 0; c != nclass_; ++c) {
			std::vector<bool> key(sets.size());
			for (size_t j = 0; j != sets.size(); ++j)
				key[j] = rs_.set_of(sets[j]).contains(c);
			auto [it, fresh] = sig.try_emplace(std::move(key), c);
			if (fresh) reps.push_back(c);
			group[c] = it->second;
		}
	} else for (std::uint32_t c = 0; c != nclass_; ++c)
		reps.push_back(c), group[c] = c;
	const std::uint32_t stop_class = stop && *stop <= store<C>::max_code
		? group[class_of(static_cast<C>(*stop))] : nclass_;
	std::vector<bool> done, cont(nclass_);
	auto result = [&] {
		char_set r;
		auto add = [&r](code lo, code hi) {
			if (!r.ranges.empty() && r.ranges.back().second + 1 == lo)
				r.ranges.back().second = hi;
			else r.ranges.push_back({ lo, hi });
		};
		if constexpr (sizeof(C) == 1) {
			for (code x = 0; x <= store<C>::max_code; ++x)
				if (cont[group[class_of(static_cast<C>(x))]]) add(x, x);
		} else for (size_t i = 0; i != bounds_.size(); ++i)
			if (cont[bound_class_[i]]) add(bounds_[i], i + 1 < bounds_.size()
				? bounds_[i + 1] - 1 : store<C>::max_code);
		return r;
	};
	std::vector<state_id> todo;
	for (std::uint32_t p = 0; p <= nclass_; ++p) todo.push_back(start(p));
	while (!todo.empty()) {
		const state_id s = todo.back();
		todo.pop_back();
		const size_t i = static_cast<size_t>(s);
		if (done.size() <= i) done.resize(i + 1, false);
		if (done[i]) continue;
		done[i] = true;
		if (s == dead_) continue;
		for (std::uint32_t c : reps) {
			state_id t = next_[i * stride() + c];
			if (t < 0) {
				if (!steps) return std::nullopt;
				--steps, t = step(s, c);
			}
			// a step to the dead state continues nothing
			if (t == dead_) continue;
			todo.push_back(t);
			std::uint8_t a = acc_[i * (stride() + 1) + c];
			if (a > 1) {
				if (!steps) return std::nullopt;
				--steps, a = accepts(s, c);
			}
			if (a) {
				cont[c] = true;
				if (c == stop_class) return result();
			}
		}
	}
	return result();
}

template <typename C>
std::size_t dfa<C>::memory() const {
	return states_.size() * (sizeof(state) + 16) + next_.size()
		* sizeof(state_id) + acc_.size() + rep_.size() * sizeof(code)
		+ bounds_.size() * (sizeof(code) + sizeof(std::uint32_t));
}

} // namespace idni::regular
