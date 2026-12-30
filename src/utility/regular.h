// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REGULAR_H__
#define __IDNI__PARSER__UTILITY__REGULAR_H__

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "ankerl/unordered_dense.h"
#include "utility/dense_map.h"

// Regular expressions with intersection, complement and one-character
// lookarounds, in a lazy DFA of derivatives (Brzozowski, JACM 11(4), 1964).
// Similarity: Owens et al., JFP 19(2), 2009. Minterms: RE#, POPL 2025.
namespace idni::regular {

using code = std::uint32_t;

/// A character, or `edge`: the end of the input for a lookahead, the start
/// of the input for a lookbehind.
using symbol = std::uint64_t;
inline constexpr symbol edge = symbol(1) << 32;

/// Characters as sorted, disjoint, non-adjacent closed intervals, and the edge.
struct char_set {
	std::vector<std::pair<code, code>> ranges;
	bool edge = false;

	static char_set of(code c);
	static char_set range(code lo, code hi);
	static char_set at_edge();
	char_set& add(code lo, code hi);
	bool contains(symbol s) const;
	bool none() const;
	bool full(code max) const;
	char_set unite(const char_set& o) const;
	char_set intersect(const char_set& o) const;
	char_set complement(code max) const;
	bool operator==(const char_set&) const = default;
};

struct char_set_hash {
	std::uint64_t operator()(const char_set& s) const;
};

enum class kind : std::uint8_t {
	empty,   // no word
	eps,     // the empty word
	set,     // one character of a set
	cat,     // a b, a cat chain is right-nested
	star,    // a*
	alt,     // a | b | ..., flat, sorted, without duplicates
	conj,    // a & b & ..., flat, sorted, without duplicates
	neg,     // ~a
	ahead,   // the next character is in a set, zero width
	behind   // the previous character is in a set, zero width
};

/// An expression is the id of a node in its store.
using expr = std::uint32_t;

struct node {
	kind k;
	std::uint32_t set;       // the char set id of set, ahead and behind
	std::vector<expr> args;
	bool look;               // holds a lookaround
	bool back;               // holds a lookbehind
	bool null;               // nullable, valid when it holds no lookaround
};

template <typename C> class dfa;

/// The codes of the characters C: 0 to max, a signed C as unsigned.
template <typename C>
struct code_traits {
	using unsigned_type = std::make_unsigned_t<C>;
	static constexpr code max = static_cast<code>(std::min<std::uintmax_t>(
		std::numeric_limits<unsigned_type>::max(),
		std::numeric_limits<code>::max()));
	static code to_code(C c) {
		return static_cast<code>(static_cast<unsigned_type>(c));
	}
};

template <>
struct code_traits<bool> {
	static constexpr code max = 1;
	static code to_code(bool c) { return c ? 1 : 0; }
};

/// Hash-consed expressions over the characters C. Equal expressions after
/// the similarity rules get the same id, so an id is a DFA state.
template <typename C>
class store {
public:
	using char_type = C;
	static constexpr code max_code = code_traits<C>::max;

	static code to_code(C c) { return code_traits<C>::to_code(c); }

	store();
	/// The expressions and the char sets, with no DFA and no memo. A DFA
	/// keeps a reference to its store, so a copy builds its own DFAs.
	explicit store(const store& o);
	store& operator=(const store&) = delete;

	expr empty_set() const { return empty_; }
	expr epsilon() const { return eps_; }
	expr all() const { return all_; }
	expr any() const { return any_; }

	expr set(char_set s);
	expr chars(code lo, code hi);
	expr ahead(char_set s);
	expr behind(char_set s);
	expr cat(expr a, expr b);
	expr seq(const std::vector<expr>& xs);
	expr word(std::basic_string_view<C> w);
	expr alt(std::vector<expr> xs);
	expr conj(std::vector<expr> xs);
	expr neg(expr a);
	expr star(expr a);
	expr opt(expr a);

	const node& operator[](expr r) const { return nodes_[r]; }
	const char_set& set_of(std::uint32_t id) const { return sets_[id]; }
	std::size_t size() const { return nodes_.size(); }

	/// nullable between the characters prev and next
	bool nullable(expr r, symbol prev, symbol next);
	/// the derivative by the character c that follows prev
	expr deriv(expr r, symbol prev, code c);
	/// the ids of all char sets of r, of its lookbehind sets and of its
	/// lookahead sets
	void sets_of(expr r, std::vector<std::uint32_t>& all,
		std::vector<std::uint32_t>& behind,
		std::vector<std::uint32_t>* ahead = nullptr) const;
	/// the lazy DFA of r, kept for the life of the store
	dfa<C>& automaton(expr r);
	/// the number of distinct nodes of r
	std::size_t count(expr r) const;
	/// r in a TGF-like text, cut after about max characters
	std::string show(expr r, std::size_t max = SIZE_MAX) const;

private:
	bool nullable_memo(expr r, symbol prev, symbol next);
	expr make(kind k, std::uint32_t set, std::span<const expr> args);
	std::uint32_t intern_set(char_set s);
	expr nary(kind k, std::vector<expr> xs);

	// An entry of ids_ holds only the hash and the id of a node, so the store
	// keeps one copy of each node, and a lookup by a probe copies no operands.
	struct slot {
		std::uint64_t hash;
		expr id;
	};
	struct probe {
		std::uint64_t hash;
		kind k;
		std::uint32_t set;
		std::span<const expr> args;
		const std::vector<node>& nodes;
	};
	struct slot_hash {
		using is_transparent = void;
		std::uint64_t operator()(const slot& x) const noexcept { return x.hash; }
		std::uint64_t operator()(const probe& p) const noexcept { return p.hash; }
	};
	struct slot_equal {
		using is_transparent = void;
		bool operator()(const slot& a, const slot& b) const noexcept {
			return a.id == b.id;
		}
		bool operator()(const probe& p, const slot& x) const noexcept;
		bool operator()(const slot& x, const probe& p) const noexcept {
			return (*this)(p, x);
		}
	};

	using id_table = ankerl::unordered_dense::set<slot, slot_hash, slot_equal>;
	using set_id_table = ankerl::unordered_dense::map<char_set, std::uint32_t,
		char_set_hash>;

	// a pointer to each table, so a new table can take the place of a full one
	std::vector<node> nodes_;
	std::unique_ptr<id_table> ids_ = std::make_unique<id_table>();
	std::vector<char_set> sets_;
	std::unique_ptr<set_id_table> set_ids_ = std::make_unique<set_id_table>();
	expr empty_, eps_, all_, any_;
	std::unique_ptr<ankerl::unordered_dense::map<expr,
		std::unique_ptr<dfa<C>>>> dfas_ = std::make_unique<
		ankerl::unordered_dense::map<expr, std::unique_ptr<dfa<C>>>>();

	// memos of one nullable or deriv call, valid where the stamp is the gen
	std::vector<std::uint32_t> null_stamp_, der_stamp_;
	std::vector<std::uint8_t> null_val_;
	std::vector<expr> der_val_;
	std::uint32_t null_gen_ = 0, der_gen_ = 0;
	std::vector<expr> null_stack_;
	std::vector<std::pair<expr, bool>> der_stack_;
};

/// A lazy DFA of one expression. A state is an expression and the class of
/// the previous character. The class of a character is a byte for a one-byte
/// C, else a minterm of the char sets of the expression.
template <typename C>
class dfa {
public:
	using state_id = std::int32_t;

	dfa(store<C>& rs, expr root);

	/// Calls on_end(k) for each match of the first k characters of rest.
	/// prev is the character before rest, none at the start of the input.
	/// The end of rest is the end of the input.
	template <typename F>
	void ends(std::optional<C> prev, std::basic_string_view<C> rest,
		F&& on_end);
	/// Calls on_end(e) for each match of in[start, e).
	template <typename F>
	void ends(std::basic_string_view<C> in, std::size_t start, F&& on_end);
	/// the end of the longest match of in from start
	std::optional<std::size_t> longest(std::basic_string_view<C> in,
		std::size_t start);
	/// Calls on_end(k) for each match of the first k characters of next(k),
	/// nullopt at the input end, and gives the steps. With universal, stop at a
	/// state that accepts each continuation. A false of a bool on_end stops.
	template <typename N, typename F>
	std::size_t ends_from(std::optional<C> prev, N&& next, F&& on_end,
		bool* universal = nullptr);
	/// True when a built state has the expression r.
	bool has_state(expr r) const;

	std::uint32_t classes() const { return nclass_; }
	std::uint32_t class_of(C ch) const;
	std::size_t states() const { return states_.size(); }
	std::size_t derivs() const { return derivs_; }
	std::size_t memory() const;
	/// Builds every state that a start can reach and gives the count.
	std::size_t complete();
	/// The characters on which an accepting state steps to a live state. Each
	/// new transition or accept test takes one of steps, nullopt when they end.
	/// A continuing stop ends the walk: the result has stop, maybe not others.
	std::optional<char_set> continuations(std::size_t& steps,
		std::optional<code> stop = std::nullopt);

private:
	struct state {
		expr r;
		std::uint32_t prev;  // the lookbehind signature of the previous class
		symbol prep;         // a previous character of this signature
	};

	state_id get(expr r, std::uint32_t pclass);
	state_id start(std::uint32_t pclass);
	// on_end(e) for each match of in[start, e) after a character of pclass
	template <typename F>
	void scan(std::uint32_t pclass, std::basic_string_view<C> in,
		std::size_t start, F&& on_end);
	// the transition and the accept test of a new entry
	state_id step(state_id s, std::uint32_t c);
	std::uint8_t accepts(state_id s, std::uint32_t c);
	// a constant for bytes, so the table index needs no load
	std::size_t stride() const {
		if constexpr (sizeof(C) == 1) return 256;
		else return nclass_;
	}
	symbol rep_symbol(std::uint32_t c) const;

	store<C>& rs_;
	expr root_;
	std::uint32_t nclass_ = 0;     // class nclass_ is the edge
	std::vector<code> rep_;        // a character of each class
	std::vector<code> bounds_;     // the first character of each interval
	std::vector<std::uint32_t> bound_class_;
	std::array<std::uint32_t, 128> ascii_{};
	std::vector<std::uint32_t> prev_sig_;  // for each class and the edge
	// the classes and the edge grouped by the lookahead sets, as lists
	std::vector<std::uint32_t> look_group_, group_first_, group_classes_;
	std::vector<state> states_;
	std::vector<state_id> next_;   // nclass_ entries for each state
	std::vector<std::uint8_t> acc_; // nclass_ + 1 entries for each state
	// a pointer, so a new table can take the place of a full one
	std::unique_ptr<ankerl::unordered_dense::map<std::uint64_t, state_id>>
		index_ = std::make_unique<
		ankerl::unordered_dense::map<std::uint64_t, state_id>>();
	std::vector<state_id> starts_;
	state_id dead_ = -1;
	std::size_t derivs_ = 0;
};

} // namespace idni::regular

#include "regular.tmpl.h"
#endif // __IDNI__PARSER__UTILITY__REGULAR_H__
