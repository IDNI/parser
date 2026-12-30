// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__PARSER_H__
#define __IDNI__PARSER__PARSER_H__
#include <array>
#include <bitset>
#include <deque>
#include <concepts>
#include <type_traits>
#include <exception>
#include <variant>
#include <iostream>
#include <istream>
#include <streambuf>
#include <algorithm>
#include <numeric>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <tuple>
#include <unordered_map>

#include "ankerl/unordered_dense.h"

#include "defs.h"
#include "parse_defaults.h"
#include "prod_table.h"
#include "utility/memory_map.h"
#include "utility/string_out.h"
#include "utility/characters.h"
#include "utility/charclasses.h"
#include "utility/terminal_traits.h"
#include "utility/term_colors.h"
#include "utility/tree.h"
#include "utility/forest.h"
#include "utility/graph.h"
#include "utility/regular.h"

#include "parser_strings.h"
#include "grammar_options.h"
#include "grammar_description.h"

#define DEFAULT_BINARIZE false
#define DEFAULT_INCR_GEN_FOREST false
#define DEFAULT_ENABLE_GC false
#define DEFAULT_GC_LAG 1
#define DEFAULT_LR0_COMPACT_MIN 65536

namespace idni {

template <typename C, typename T>
struct lit;

/**
 * @brief A container for maping ids of non-terminal literals to their names.
 *
 * Since this library sees nonterminals only as their ids this container
 * provides some convenience to use string names and get string names back when
 * using the library.
 */
template <typename C = char, typename T = C>
struct nonterminals : public std::vector<std::basic_string<C>> {
	/// Create new empty container for non-terminals.
	nonterminals() = default;
	/// Create a container and initialize it with the provided list.
	nonterminals(const std::vector<std::basic_string<C>>& init_list);
	/// Create a container and initialize it with the provided list.
	nonterminals(std::initializer_list<std::basic_string<C>> init_list);
	/// Create an empty container whose ids start at \p first_id.
	explicit nonterminals(size_t first_id) : first_id_(first_id) {}
	/// The id of the first name of the container.
	size_t first_id() const { return first_id_; }
	/// Adds new name \p s of a non-terminal into the container and returns its id
	size_t get(const std::basic_string<C>& s);
	/// Returns the id of a named non-terminal, or nullopt when the name is
	/// not in the container. Does not add the name.
	std::optional<size_t> find(const std::basic_string<C>& s) const;
	/// Returns a name of a non-terminal by a provided id \p nt
	const std::basic_string<C>& get(size_t n) const;
	/// Returns a non-terminal literal by it's name. If the name does not exist in the container yet it adds it.
	lit<C, T> operator()(const std::basic_string<C>& s);
	/// Returns a non-terminal literal by it's id.
	lit<C, T> operator()(size_t n);
private:
	std::map<std::basic_string<C>, size_t> m;
	size_t first_id_ = 0;
};

/// Literal containing terminal (c where if c = 0 then null) or nonterminal (n)
template <typename C = char, typename T = C>
struct lit {
	std::variant<size_t, T> data;
	const nonterminals<C, T>* nts = 0;
	bool is_null_ = false;
	/**
	 * @brief Creates a null literal.
	 *
	 * Null literal can be used as a body of a production rule or as one of its
	 * disjuncted bodies to satisfy a production rule when there is no sequence
	 * matched.
	 */
	lit();
	/// Creates a terminal literal where \p t is a template type of the terminal.
	lit(T t);
	/// A wider integer is a nonterminal id, which needs the nonterminals.
	template <std::integral U>
		requires (sizeof(U) > sizeof(T))
	lit(U) = delete;
	/// Creates a non-terminal literal.
	lit(size_t n, const nonterminals<C, T>* nts);
	/**
	 * @brief Returns true if the literal is nonterminal or false if it is terminal.
	 *
	 * Before accessing a value of the literal by calling n() or t() it is
	 * required to determine if it is a nonterminal or a terminal first.
	 */
	bool  nt() const;
	/**
	 * @brief Returns the id of an non-terminal if the literal is non-terminal.
	 *
	 * Before calling this method one has to be sure that it is a non-terminal.
	 * Use nt() to find out.
	 */
	size_t n() const;
	/**
	 * @brief Returns the terminal character (or terminal of a type T) if the literal is terminal.
	 *
	 * Before calling this method one has to be sure that it is a terminal. Use
	 * nt() to find out.
	 */
	T      t() const;
	/// Returns true if the literal is null.
	bool is_null() const;
	// No table identity, as a table counter depends on the process state:
	// operator== still compares the table. A terminal hashes unsigned,
	// because the sign of char differs by platform.
	std::uint64_t hashit() const {
		std::uint64_t seed = grcprime;
		hash_combine(seed, static_cast<bool>(nt()));
		if (nt()) hash_combine(seed, n());
		else if constexpr (std::is_integral_v<T>
				&& !std::is_same_v<T, bool>)
			hash_combine(seed, static_cast<std::make_unsigned_t<T>>(t()),
				is_null_);
		else hash_combine(seed, t(), is_null_);
		return seed;
	}

	// IDEA maybe we could use directly the default operator<=> for lit
	auto operator<=>(const lit<C, T>& l) const;
	// IDEA maybe we could use directly the default operator== for lit
	bool operator==(const lit<C, T>& l) const;

	/**
	 * @brief Returns a vector of terminals.
	 *
	 * It would have no elements if is non-terminal or null or it would have a
	 * single terminal element if the literal is terminal.
	 */
	std::vector<T> to_terminals() const;
	/**
	 * @brief Returns the literal as a string.
	 *
	 * \p nll is a string returned when the literal is null. If the literal is
	 * a terminal it returns the string containing just the terminal (escaped)
	 * in apostrophes ('). If the literal is a non-terminal it returns the name
	 * of the non-terminal literal.
	 */
	std::basic_string<C> to_string(const std::basic_string<C>& nll={})const;
	/**
	 * @brief Returns the literal as a standard string (basic_string<char>).
	 *
	 * This is useful for printing literals into standard output.
	 * This method works in a same way as the previous method to_string() and
	 * converts the result into a std::string if it isn't already.
	 */
	std::string to_std_string(const std::basic_string<C>& nll = {}) const;
};

template <typename C = char, typename T = C>
std::ostream& operator<<(std::ostream& os,
	const std::pair<lit<C, T>, std::array<size_t, 2>>& obj);

/// Kind of a lookahead conjunct, which checks the next character or the
/// previous character only.
enum class lookahead : uint8_t { none, ahead, not_ahead, behind, not_behind };
/// The TGF operator of a lookaround kind: ">", "!>", "<" or "<!".
inline const char* lookaround_op(lookahead k) {
	static constexpr const char* op[] = { "", ">", "!>", "<", "<!" };
	return op[static_cast<size_t>(k)];
}

// production rules in a disjunctive normal form of conjunction clauses of lits
/// Literals
template <typename C = char, typename T = C>
struct lits : public std::vector<lit<C, T>> {
	/**
	 * @brief Whether the sequence is negated or not.
	 *
	 * Negated literal sequence satisfies a part of a production rule if it
	 * does not match the input.
	 */
	bool neg = false;
	/// Place of the conjunct in its conjunction in the grammar text. A
	/// conjs set orders its conjuncts by value, so this keeps the text
	/// order. It is not part of the comparison.
	size_t ord = 0;
	/// A negated sequence inside a longer sequence has no span of its
	/// own, so the grammar rejects it. It is not part of the comparison.
	bool neg_in_sequence = false;
	/// A lookahead holds one literal for one character and has zero width.
	/// ahead and not_ahead check that the next character matches or does not
	/// match the literal. behind and not_behind check the previous character.
	lookahead la = lookahead::none;
};
// a conjunct differs from the same literals with another flag, so a conjs
// set keeps both and simplify() finds the contradiction
template <typename C, typename T>
bool operator<(const lits<C, T>& x, const lits<C, T>& y) {
	using base = std::vector<lit<C, T>>;
	const base& a = x, & b = y;
	return a < b || (a == b && (x.neg < y.neg
		|| (x.neg == y.neg && x.la < y.la)));
}
template <typename C, typename T>
bool operator==(const lits<C, T>& x, const lits<C, T>& y) {
	using base = std::vector<lit<C, T>>;
	return x.neg == y.neg && x.la == y.la
		&& static_cast<const base&>(x) == static_cast<const base&>(y);
}
template <typename C = char, typename T = C>
using conjs = std::set<lits<C, T>>; /// conjunctions of literals
template <typename C = char, typename T = C>
using disjs = std::set<conjs<C, T>>; /// disjunctions of literal conjunctions
/// Production rule of a grammar.
template <typename C = char, typename T = C>
struct prod {
	/// Rule's head literal
	lit<C, T>                  first;
	/// Rule's body in a form of a disjunction
	disjs<C, T>                second;
	std::optional<std::string> guard;
	bool operator==(const prod& p) const;
};
/**
 * @brief Represents a grammar in DNF.
 *
 * It is a list of production rules. It can also represent a single production
 * rule or any element of a production rule since prods is used for expressions
 * to make building of a grammar programatically more convenient.
 */
template <typename C = char, typename T = C>
struct prods : public std::vector<prod<C, T>> {
	typedef std::vector<prod<C, T>> prods_t;
	/// Creates an empty prods.
	prods();
	/**
	 * Creates prods with a single prod rule with an empty head literal and
	 * with a single literal l as body of the rule. Such a prods represents a
	 * literal lit usable in expressions.
	 */
	prods(const lit<C, T>& l);
	/// The same as prods(lit<C, T>(t)).
	prods(T t);
	/// A wider integer is a nonterminal id, which needs the nonterminals.
	template <std::integral U>
		requires (sizeof(U) > sizeof(T))
	prods(U) = delete;
	/// A string literal builds a string and not the bool value of a pointer.
	prods(const C* s) requires std::same_as<T, bool>;
	/// A pointer that is no text converts to bool with no warning, but it is
	/// no terminal.
	template <typename P>
		requires (std::same_as<T, bool>
			&& ((std::is_pointer_v<P>
				&& !std::convertible_to<P, const C*>)
				|| std::is_null_pointer_v<P>))
	prods(P) = delete;
	/**
	 * Same as previous constructor but instead of a single literal l in body
	 * of the rule it represents a sequence of terminal literals from the
	 * string \p s.
	 */
	prods(const std::basic_string<C>& s);
	/**
	 * Same as previous constructor but terminal literals are taken from the
	 * vector v.
	 */
	prods(const std::vector<T>& v);
	/**
	 * Adds a prod rule with an empty head literal and with a body with a
	 * single literal \p l.
	 */
	void operator()(const lit<C, T>& l);
	/**
	 * Adds a prod rule with an empty head literal and with a body with a
	 * sequence of terminal literals. Sequence is provided as a string \p s.
	 */
	void operator()(const std::basic_string<C>& s);
	/**
	 * Adds a prod rule with an empty head literal and with a body with a
	 * sequence of terminal literals. Sequence is provided as a vector \p v.
	 */
	void operator()(const std::vector<T>& v);
	/**
	 * Adds a rule prod with a head literal \p l and body \p p represented by
	 * prods.
	 */
	void operator()(const prods<C, T>& l, const prods<C, T>& p);
	/**
	 * Adds a rule prod with a head literal \p l (represented by prods) and
	 * body \p p (represented by prods)
	 */
	void operator()(const lit<C, T>& l, const prods<C, T>& p);
	///
	bool operator==(const lit<C, T>& l) const;
	/**
	 * Returns the last literal from a body of the last rule. This simplifies
	 * getting of a lit if prods represents a single lit element.
	 */
	lit<C, T> to_lit() const;
	/// Returns a disjs (body) of the last rule prod.
	disjs<C, T> to_disjs() const;
};

/// Char class functions
template <typename T = char>
using char_class_fn = std::function<bool(T)>;
/**
 * @brief A single character predicate built from classes and literals.
 *
 * It holds copies of every class function it uses, so it never points into
 * a grammar. A grammar may be copied or moved after construction.
 */
template <typename T = char>
struct cc_expr {
	enum class kind : uint8_t { eq, fn, any_of, all_of, neg };
	kind k = kind::any_of;
	T ch = {};                    // eq
	char_class_fn<T> fn = {};     // fn: a copy of an existing class
	size_t nt = SIZE_MAX;         // fn: the nonterminal of that class
	std::vector<cc_expr> sub = {};
	/// True when the predicate accepts c.
	bool operator()(T c) const;
};
/**
 * @brief Result of the derived character class analysis for one nonterminal.
 *
 * A rejected entry carries the reason. An accepted entry carries the
 * predicate. The state tells how a source production uses the rule.
 */
template <typename T = char>
struct cc_rule_info {
	enum class state : uint8_t { derived, inner, rejected, unused };
	size_t nt = 0;
	state st = state::rejected;
	std::string reason = {};
	char_class_fn<T> fn = {};
	/// Names of the guards of the enabled source productions the predicate
	/// reads, directly or through inner rules.
	std::set<std::string> guards = {};
};
/// Number of nodes in a predicate tree.
template <typename T>
size_t cc_expr_node_count(const cc_expr<T>& e);
/// Depth of a predicate tree. A single node has depth 1.
template <typename T>
size_t cc_expr_depth(const cc_expr<T>& e);
/**
 * @brief Container for character class functions.
 *
 * It can be passed to a grammar when instantiated.
 */
template <typename T = char>
struct char_class_fns {
	/// Functions container.
	std::map<size_t, char_class_fn<T>> fns = {};
	/// char -> production
	std::map<size_t, std::map<T, size_t>> ps = {};
	/// Nonterminals that the analysis turned into a derived class.
	std::set<size_t> derived = {};
	/// Source class of a renamed class, by its new name. Only the parser
	/// generator reads it, to write the renames of the grammar.
	std::map<size_t, std::string> renamed = {};
	/// Bounds of each range class. The codec and the parser generator
	/// rebuild the predicate from them.
	std::map<size_t, std::pair<T, T>> ranges = {};
	std::map<size_t, std::vector<std::pair<T, T>>> above_ranges = {};
	/// The range form of each predefined class: it gives the code points
	/// from 0 to a top code point that the class accepts. A pointer and not
	/// the ranges, so only a regular scan pays for the ranges.
	std::map<size_t, charclasses::code_ranges (*)(char32_t)> range_forms = {};
	/// Adds new char class function.
	void operator()(size_t nt, const char_class_fn<T>& fn);
	/// Adds the class of the terminals from \p lo to \p hi, both included,
	/// under \p nt. It checks nothing. add_char_class_range() checks the
	/// bounds and the name.
	void range(size_t nt, T lo, T hi);
	/// Hints let the regular analysis include values above U+10FFFF.
	void above(size_t nt, std::vector<std::pair<T, T>> r);
	/// Returns true if the values of \p nt above U+10FFFF are not known.
	bool is_open_above(size_t nt) const;
	/// Returns true if a \p nt is a character class function.
	bool is_fn(size_t nt) const;
	/// Returns true if a \p nt is a range class.
	bool is_range(size_t nt) const;
	/// Returns true if a \p nt is an eof character class function.
	bool is_eof_fn(size_t nt) const;
	/// Returns true if a \p nt is a derived character class.
	bool is_derived(size_t nt) const;
	/// Returns true if a \p nt is a lookahead class.
	bool is_lookahead_fn(size_t nt) const;
	/// id of an eof function.
	size_t eof_fn = SIZE_MAX;
	/// Lookahead classes by nonterminal, from the lookahead productions. fns
	/// holds the predicate of the argument. A lookahead class matches with
	/// zero width, as eof does.
	std::map<size_t, lookahead> lookaheads = {};
};

/**
 * @brief Return a char_class_fns container with specified functions.
 *
 * Helper function which returns a `char_class_fns` container with one or more
 * of specified predefined character functions.
 */
template <typename C = char, typename T = C>
char_class_fns<T> predefined_char_classes(
	const std::vector<std::string>& cc_fn_names, nonterminals<C, T>& nts,
	idni::diagnostics::report* diag = nullptr);

/**
 * @brief Return a char_class_fns container with specified functions and
 * renamed functions.
 *
 * \p renames maps a predefined class to its new name. A renamed class loads
 * only under its new name, also when \p cc_fn_names lists it.
 */
template <typename C = char, typename T = C>
char_class_fns<T> predefined_char_classes(
	const std::vector<std::string>& cc_fn_names,
	const std::map<std::string, std::string>& renames,
	nonterminals<C, T>& nts, idni::diagnostics::report* diag = nullptr);

/// The last terminal value of a range: a byte for `char`, a code point for
/// each other type.
template <typename T>
constexpr char32_t char_class_range_limit() {
	return std::is_same_v<T, char> ? 0xFF : 0x10FFFF;
}

/// Add the class of the code points from \p lo to \p hi, both included.
/// The value is the id of the class nonterminal. docs/char_class_fns.md
/// gives the stable name and the errors.
template <typename C = char, typename T = C>
idni::diagnostics::result<size_t> add_char_class_range(char_class_fns<T>& cc,
	nonterminals<C, T>& nts, char32_t lo, char32_t hi,
	const std::string& name = {});

/// @brief Settings which are used to shape parsed trees when shaping is used.
struct shaping_options {
	/**
	 * @brief Nonterminal ids of symbols to trim (including their children) away from the resulting tree.
	 *
	 * List can be provided in TGF with `@trim whitespace, comment.`
	 */
	std::set<size_t> to_trim{};
	/// nonterminal ids which children to trim by shaping coming from `@trim children ...`
	std::set<size_t> to_trim_children{};
	/**
	 * @brief Nonterminal ids of symbols which children will be trimmed away from the resulting tree.
	 *
	 * List can be provided in TGF with `@trim children sym1, sym2.`
	 */
	std::set<size_t> to_trim_children_terminals{};
	/**
	 * @brief Whetther to trim all terminals from the resulting parse tree.
	 *
	 * If trim_terminals is true it trims all terminals from the resulting parse tree. It is false by default.
	 *
	 * This can be set to true in TGF by `@trim all terminals.`
	 */
	bool trim_terminals = false;
	std::set<size_t> dont_trim_terminals_of{}; /// except children of ...
	/// nonterminal ids to inline by shaping coming from `@inline ...`
	/**
	 * @brief Replaces a node with its children.
	 *
	 * Contains vectors of nonterminal ids.
	 *
	 * If a vector contains only a single nonterminal, it means that the
	 * nonterminal is replaced by its children.
	 *
	 * If a vector contains more than one nonterminal, it searches the parsed
	 * tree for occurance of a tree path of nonterminals denoted by nonterminal
	 * ids in the vector. First nonterminal is replaced by the last nonterminal
	 * node in the vector.
	 *
	 * This can be populated by `@inline` directive.
	 *
	 * `@inline chars.` Node chars is replaced by its children.
	 *
	 * `@inline expr > block > expr.` Node expr containing a child node block
	 * which contains a child node expr is replaced by the expr child.
	 */
	std::set<std::vector<size_t>> to_inline{};
	/**
	 * @brief Whether shaping will also inline all character class functions.
	 *
	 * If inline_char_classes is true shaping will also inline all character
	 * class functions. Is a short alternative to adding them into to_inline or
	 * `@inline` one by one.
	 *
	 * Default value is false.
	 *
	 * In TGF this can be set to true by adding char classes to `@inline` directive.
	 *
	 * `@inline char classes.`
	 */
	bool inline_char_classes = false;
	/// True when to_inline holds a tree path of two or more nonterminals.
	bool has_inline_path() const {
		for (const auto& path : to_inline)
			if (path.size() > 1) return true;
		return false;
	}
};


/**
 * @brief Values a dynamic_grow_nts hook has confirmed across parses.
 *
 * Supplied through parser::parse_options::dynamic_ctx; a parser owns one
 * internally for when that pointer is null. Two parsers (or two parses)
 * using different containers never see each other's grown values.
 */
template <typename C = char>
struct dynamic_context {
	/// Nonterminal id -> values kept from earlier successful parses.
	std::map<size_t, std::set<std::basic_string<C>>> values = {};
};

template <typename C, typename T> struct grammar_inspector;
template <typename C, typename T> class parser;
template <typename C, typename T> struct lr0_recognizer;
template <typename C, typename T> class inline_table;

/// The regular nonterminals of a grammar and their expressions. The test
/// covers the enabled productions reachable from one parse start.
template <typename T = char>
struct regular_info {
	regular_info() = default;
	/// The same analysis with a store of its own, so the copy builds its
	/// own DFA states.
	explicit regular_info(const regular_info&) = default;
	regular_info& operator=(const regular_info&) = delete;

	regular::store<T> store;
	/// Nonterminals with productions, reachable from the start
	std::set<size_t> reachable = {};
	/// The expression of each regular nonterminal
	std::map<size_t, regular::expr> exprs = {};
	std::set<size_t> empty_classes = {};
	/// The prefixes of each regular nonterminal where the item engine keeps
	/// an item of it, for each rule that the expression alone does not give
	std::map<size_t, regular::expr> live = {};
	/// The reason of each reachable nonterminal that is not regular
	std::map<size_t, std::string> reasons = {};
	/// Each regular nonterminal that a nonterminal that is not regular
	/// references, with these references
	std::map<size_t, std::set<size_t>> predicted = {};
	/// The regular nonterminals whose shorter ends no complete parse uses,
	/// so a scan gives only the longest end
	std::set<size_t> longest = {};
	/// The code point tests that made the class sets. Only a class with no
	/// range form and no predicate tree tests each code point.
	size_t class_tests = 0;
	/// The first reason of each other regular nonterminal
	std::map<size_t, std::string> all_ends = {};
	/// The rules that the walk of their DFA decides on first use: the
	/// characters that can follow each, and the ones that its alphabet
	/// shares with them
	std::map<size_t, std::pair<regular::char_set, regular::char_set>>
		undecided = {};
	/// By nonterminal id: true for a regular rule that a DFA can match.
	/// grammar::regular_dfa_rules() fills it on first use.
	std::optional<std::vector<bool>> dfa_rules = {};
	bool is_regular(size_t n) const { return exprs.contains(n); }
};

/**
 * @brief Grammar struct required by parser.
 *
 * Accepts nonterminals ref, prods and char class functions.
 */
template <typename C = char, typename T = C>
struct grammar {
	friend struct grammar_inspector<C, T>;
	template <typename, typename> friend class parser;
	template <typename, typename> friend struct lr0_recognizer;
	typedef std::pair<lit<C, T>, std::vector<lits<C, T>>> production;
	struct options {
		/**
		 * @brief Whether negations in a grammar are transformed into a negation tracking rule.
		 *
		 * If this is true, and it is true by default, any negation in a
		 * grammar is transformed into a negation tracking rule when the
		 * grammar is instantiated. false is used for example to instantiate
		 * grammar from a generated parser because its rules are already
		 * product of this negation transormation.
		 */
		bool transform_negation = true;
		/**
		 * @brief Disambiguates according to an order of production rule in the grammar.
		 *
		 * This is true by default. Parser disambiguates parse trees according
		 * to an order of production rule appearance in the grammar. Setting
		 * this to false would make parser to provide all possible parse trees.
		 *
		 * This can be also disabled by TGF directive `@disable disambiguation.`
		 */
		bool auto_disambiguate = true;
		/**
		 * If auto_disambiguate is set to true this list contains nonterminal
		 * ids of symbols we don't want to disambiguate and we want to keep
		 * ambiguity in the resulting parse forest.
		 *
		 * This list can be set by TGF directive: `@ambiguous symbol1, symbol2.`
		 */
		std::set<size_t> nodisambig_list{};
		/// Parsed tree shaping_options
		shaping_options shaping = {};
		/// Production guard names
		std::set<std::string> enabled_guards = {};
		/// Alternatives supplied by the host for a `@dynamic` nonterminal.
		std::map<std::basic_string<C>, std::vector<std::basic_string<C>>>
			dynamic = {};
		/// `@highlight` directive: type_name -> nonterminal names
		/// Populated by `@highlight type : nt1, nt2; type2 : nt3.`
		std::vector<std::pair<std::string, std::vector<std::string>>>
			highlights = {};
		/// `@highlight auto`: enable name and content heuristics.
		bool highlight_heuristics = false;
		/// `@highlight variant`: the head rule and the treemr pattern that
		/// give the variant of a text, both empty for none.
		std::pair<std::string, std::string> highlight_variant = {};
		/// `@variant`: the production guards of each profile.
		std::map<std::string, std::set<std::string>> variants = {};
		/// The selected profile, empty when no profile has the guards.
		std::string variant = {};
		/// `@api`: the public API override of each rule, by nonterminal id
		std::map<size_t, api_override> api = {};
		/**
		 * @brief Scan a rule that always matches one character as a class.
		 *
		 * A generated parser does not write this field, so it uses the
		 * default.
		 */
		bool derive_char_classes = true;
		/// `@regular`: nonterminals that must be regular
		std::set<size_t> regular = {};
		/// `@regular except`: nonterminals that the scan skips
		std::set<size_t> regular_except = {};
		/// Scan the regular nonterminals with their DFA. The tree is the
		/// same: the build parses the span of a scanned node again, unless
		/// the build shaping drops its children.
		bool regular_scan = true;
		/// Read a negated conjunct whose tail accepts each string as a
		/// test of the prefixes of its span, once for each start.
		bool negation_prefix = true;
		/// Read a positive conjunct whose tail accepts each string as a
		/// test of the prefixes of its span, once for each start.
		bool conjunct_prefix = true;
	};
private:
	// private, so a write runs the codec and the hook of its option
	options opt_;
public:
	const options& opt() const;
	grammar(nonterminals<C, T>& nts, options opt = {});
	/// A null @p nts makes the grammar create and own its table.
	grammar(std::shared_ptr<nonterminals<C, T>> nts, options opt = {});
	grammar(nonterminals<C, T>& nts, const prods<C, T>& ps,
		const prods<C, T>& start, const char_class_fns<T>& cc_fns,
		options opt = {}, idni::diagnostics::report* diag = nullptr);
	/// A null @p nts makes the grammar create and own its table.
	grammar(std::shared_ptr<nonterminals<C, T>> nts, const prods<C, T>& ps,
		const prods<C, T>& start, const char_class_fns<T>& cc_fns,
		options opt = {}, idni::diagnostics::report* diag = nullptr);
	/// The options of @p o stay bound, now to the fields of this grammar.
	grammar(grammar&& o);
	grammar(const grammar&) = delete;
	grammar& operator=(const grammar&) = delete;
	~grammar();
	/// Declare the grammar options in options() and bind each to its field.
	[[nodiscard]] idni::diagnostics::result<void> bind_options();
	/// Unbind every option that bind_options() bound.
	void unbind_options();
	/// Sets guards of enabled productions
	void set_enabled_productions(const std::set<std::string>&);
	/// Enables the guards of the profile @p name and selects it. An
	/// unknown name is an error, and nothing changes.
	[[nodiscard]] idni::diagnostics::result<void> set_variant(
		const std::string& name);
	/**
	 * Turns the derived character class scanner on or off and applies it.
	 * The grammar object is shared by every parser that uses it, so this
	 * must not run during a parse. A dynamic_grow_nts child that is a
	 * derived class is not supported.
	 */
	void derive_char_classes(bool on);
	/**
	 * Rejects the given nonterminals as derived classes and applies the
	 * classes again. The parser passes the children of dynamic_grow_nts,
	 * which grow during a parse.
	 */
	void exclude_from_char_classes(const std::set<size_t>& nts);
	void productions_enable(const std::string& guard);
	void productions_disable(const std::string& guard);
	/**
	 * Adds an alternative for every value of a `@dynamic` nonterminal nt.
	 * Every value becomes a terminal string production. A value added
	 * already is skipped. An empty value is an error, and nothing is
	 * added. The grammar object is shared by every parser
	 * using it, so this affects all of them and it must not run while a
	 * parse is running.
	 */
	[[nodiscard]] idni::diagnostics::result<void> add_dynamic(
		const std::basic_string<C>& nt,
		const std::vector<std::basic_string<C>>& values);
	/// Returns number of productions (every disjunction has a prod rule)
	size_t size() const;
	/// Returns head of the prod rule - literal
	lit<C, T> operator()(const size_t& i) const;
	/// Returns body of the prod rule - conjunctions of literals
	const std::vector<lits<C, T>>& operator[](const size_t& i) const;
	/// Returns length of the conjunction
	size_t len(const size_t& p, const size_t& c) const;
	/// Returns true if the literal is nullable
	bool nullable(lit<C, T> l) const;
	/// The negation cycles of the enabled productions. A parse fails
	/// while a cycle on the empty string is an error here. A cycle over
	/// a longer span is a warning.
	const idni::diagnostics::report& negation_cycles() const;
	/// Names of @p ids, where generated helper names (`__`) show only
	/// when no user-facing names are present.
	std::string nonterminal_name_list(const std::set<size_t>& ids) const;
	/// Returns true if each literal of @p s other than the one at @p k is
	/// nullable, so the literal at @p k can match the span of all of @p s
	bool nullable_except(const lits<C, T>& s, size_t k) const;
	/// Returns true if the production rule has more then 1 conjunction
	bool conjunctive(size_t p) const;
	/// Returns number of conjunctions for a given production p
	size_t n_conjs(size_t p) const;
	/// True when the conjunct c of p is a prefix test. A negated one holds
	/// on a span when no prefix of the span matches its body, a positive
	/// one when a prefix matches it.
	bool negation_prefix(size_t p, size_t c) const;
	/// True when a conjunct of p is a prefix test, or when p is the source
	/// production of a live split.
	bool has_negation_prefix(size_t p) const;
	/// True when a conjunct of p is a suffix test.
	bool has_suffix_test(size_t p) const;
	/// (R P), where R accepts each string, holds on [i, j] when probe matches
	/// some [k, j], k >= i. ([R c] P) holds when probe matches [i, j], or when
	/// qualified, which starts only after a c, matches some [k, j], k > i.
	struct suffix_test {
		/// the production and the conjunct of the test
		std::pair<size_t, size_t> at;
		size_t probe;
		size_t qualified = SIZE_MAX;
		/// c, and the terminals and fixed classes that c reads
		lit<C, T> boundary = {};
		std::vector<lit<C, T>> boundary_set = {};
		bool optional() const { return qualified != SIZE_MAX; }
	};
	/// The suffix test of the conjunct c of p, or null.
	const suffix_test* suffix_of(size_t p, size_t c) const;
	/// True when n is a rule whose largest start the parser keeps.
	bool is_suffix_probe(size_t n) const {
		return conjunct_applied_ && !suffix_sources_
			&& n < suffix_nt_.size() && suffix_nt_[n];
	}
	/// The applied suffix tests, which the parser seeds at each position.
	const std::vector<suffix_test>& suffix_tests() const;
	/// Gives each applied suffix test its old body, or the probe again. The
	/// error replay reads the old body, as a parse with the option off.
	void use_suffix_sources(bool on);
	/// True when the terminal ch matches the boundary class of t.
	bool suffix_boundary(const suffix_test& t, T ch) const {
		for (const lit<C, T>& l : t.boundary_set)
			if (l.nt() ? !char_class_check(l, ch) : l.t() == ch) return true;
		return false;
	}
	/// The conjunct c of p in its source form, also when a prefix test
	/// replaces its body.
	const lits<C, T>& source_conjunct(size_t p, size_t c) const;
	/// Turns the prefix tests on or off. The hook of negation-prefix.
	void apply_negation_prefixes(bool on);
	/// Turns the prefix tests of the positive conjuncts on or off. The
	/// hook of conjunct-prefix.
	void apply_conjunct_prefixes(bool on);
	/// Checks if the char class function returns true on the char ch
	bool char_class_check(lit<C, T> l, T ch) const;
	/**
	 * Does the same check as char_class_check and if the check is true then
	 * it adds new rule: "cc_fn_name => ch." into the grammar
	 * returns id of the rule or (size_t)-1 if the check fails
	 */
	size_t get_char_class_production(lit<C, T> l, T ch);
	/// Adds a new production rule: l => ch and returns index of it.
	size_t add_char_class_production(lit<C, T> l, T ch);
	/**
	 * Runs the derived character class analysis on the source productions.
	 * Returns one entry per nonterminal it visited, in nonterminal id order.
	 * The analysis only reads the grammar and never changes it.
	 */
	std::vector<cc_rule_info<T>> derive_char_classes_report() const;
	/// True when the current guard state accepts production p for ch.
	bool rule_prod_accepts(size_t p, T ch) const;
	/// Enabled source productions of a rule, in production order.
	std::vector<size_t> enabled_source_prods(size_t nt) const;
	/// True when nt is scanned through the derived class recipe.
	bool uses_derived_recipe(size_t nt) const;
	/**
	 * Adds one pending alternative to a `@dynamic` nonterminal l, skipping
	 * the full rebuild add_dynamic does (same trade as
	 * add_char_class_production). Dedups against dynamic_idx_: a value
	 * already host or committed adds nothing; a value already pending for
	 * l from another registered parent is not re-added, but the calling
	 * parent's pair joins that entry's grown_by so either parent can
	 * still confirm it; a retired value is re-linked with its old index.
	 * Returns the production index, or nullopt if nothing was added (an
	 * empty value, or a value already host or committed). The caller
	 * resolves the value's span against its own input, so this takes a
	 * plain string rather than depending on parser::input.
	 */
	std::optional<size_t> add_dynamic_production_from(const lit<C, T>& l,
		const std::basic_string<C>& value,
		// a value that dynamic_terminals rejects gives nullopt and an
		// error in diag
		idni::diagnostics::report* diag = nullptr);
	/// The outcome of a dynamic value that try_add_dynamic_production_from
	/// accepts. Only `added` has a production index.
	struct dynamic_add {
		enum class reason : uint8_t { added, empty, live };
		reason why = reason::added;
		std::optional<size_t> prod;
	};
	/// add_dynamic_production_from, with the reason of a value that adds
	/// no production. A value that dynamic_terminals rejects gives an error.
	idni::diagnostics::result<dynamic_add> try_add_dynamic_production_from(
		const lit<C, T>& l, const std::basic_string<C>& value);
	/**
	 * Decides every value add_dynamic_production_from added since the last
	 * commit or rollback: a confirmed one moves to the committed state and
	 * is written into ctx's values, staying linked in ntsm; an unconfirmed
	 * one is retired the same way rollback_dynamic retires it. Never
	 * writes into opt_.dynamic, which holds `@dynamic` host values only.
	 * Returns true if anything was confirmed.
	 */
	bool commit_dynamic(dynamic_context<C>& ctx);
	/**
	 * Retires every value add_dynamic_production_from added since the last
	 * commit or rollback, confirmed or not. A retired production keeps its
	 * place in G, so this call never invalidates a production index: only
	 * its index leaves ntsm and its entry moves to the retired state.
	 * predict() reads ntsm fresh on every call, so a retired production
	 * stops matching from that point on. A retired value reuses its
	 * production's index if it is added again.
	 */
	void rollback_dynamic();
	/// True when add_dynamic_production_from added a value not yet
	/// decided by commit_dynamic or rollback_dynamic.
	bool has_pending_dynamic() const { return !pending_.empty(); }
	/// Returns indexes of all production rules for a nonterminal l.
	const std::set<size_t>& prod_ids_of_literal(const lit<C, T>& l) const;
	/// True when a production of @p start has only negated conjuncts. Such
	/// a start accepts an input that no item of the chart reaches.
	bool start_has_negation_only(const lit<C, T>& start) const;
	/// The heads of the enabled productions with negations only that a
	/// parse from @p start reaches. Only @p start itself is valid, and only
	/// when no reached production uses it, because its span is the input.
	const std::set<size_t>& negation_only_errors(const lit<C, T>& start)
		const;
	/// The error for negation_only_errors(), empty when it has no head.
	const idni::diagnostics::report& negation_only_report(
		const lit<C, T>& start) const;
	/// Returns the starting nonterminal literal.
	const lit<C, T>& start_literal() const;
	/// True when the directive `@api` and the option api can name @p nt:
	/// the head of a source production, or a name of @p dynamic.
	bool api_target(size_t nt, const std::set<std::string>& dynamic) const;
	/// The directive `@api` of @p nt is at @p line and @p col of the text.
	void set_api_place(size_t nt, size_t line, size_t col);
	/// Returns true if the production rule with index p is a character class function.
	bool is_cc_fn(const size_t& p) const;
	/// Returns true if the production rule with index p is the eof character class.
	bool is_eof_fn(const size_t& p) const;
	/// Returns true if the nonterminal n is a lookahead class.
	bool is_lookahead_fn(size_t n) const;
	/// Bits of nt_kinds: a lookahead and the eof class are also classes. A long
	/// lookahead also has lookahead_kind: the DFA walks its regular argument.
	/// A rejected lookahead has an argument the enabled productions disallow.
	enum nt_kind : uint8_t { cc_kind = 1, lookahead_kind = 2, eof_kind = 4,
		long_lookahead_kind = 8, rejected_lookahead_kind = 16 };
	/// The nt_kind bits of the nonterminal n.
	uint8_t nt_kinds(size_t n) const;
	/// True when the lookahead class n holds between prev and ch. At the
	/// end of the input, only a not_ahead lookahead holds, and at the
	/// start of the input, only a not_behind lookbehind holds.
	bool lookahead_holds(size_t n, T ch, bool at_end, T prev,
		bool at_start) const;
	/// Index of the one production of the lookahead class n.
	size_t lookahead_production(size_t n) const;
	/// True when the nonterminal n is not nullable, but can match the
	/// empty span where its lookarounds hold.
	bool lookaround_nullable(size_t n) const;
	/// A shared symbol table can place these ids above the production count.
	const std::set<size_t>& lookaround_nullables() const {
		return lookaround_nullables_;
	}
	/// The TGF form of the lookaround class n, for example "!>word_char".
	std::string lookaround_form(size_t n) const;
	/// The lookaround class n in words, for example "next is not
	/// word_char", for an error report.
	std::string lookaround_words(size_t n) const;
	/// True when the nonterminal n is the rule of a TGF literal with the
	/// suffix /i.
	bool is_icase_literal(size_t n) const;
	/// The TGF form of the literal rule n, for example "select"/i.
	std::string icase_form(size_t n) const;
	std::set<size_t> reachable_productions(const lit<C, T>& l) const;
	/// The nonterminals of @p nts and those whose enabled rules reach one.
	std::set<size_t> nonterminals_over(std::set<size_t> nts) const;
	std::set<size_t> unreachable_productions(const lit<C, T>& l) const;
	/// Returns one entry for each nullable recursive production: the head
	/// symbol and the index of the production that recurses.
	std::vector<std::pair<lit<C, T>, size_t>>
		nullable_recursive_productions() const;
	/// The regular test of the enabled productions reachable from the start,
	/// computed on first use and kept until the productions change.
	regular_info<T>& regular() const;
	/// The regular test from the start @p from of a parse, which can reach
	/// other rules than the start of the grammar.
	regular_info<T>& regular(const lit<C, T>& from) const;
	/// The regular rules from the start @p from that a DFA can match, by
	/// nonterminal id. A rule that uses a complement, also in a group or in
	/// a complement, stays with Earley.
	const std::vector<bool>& regular_dfa_rules(const lit<C, T>& from) const;
	/// Takes each kept regular analysis of the state in use of a grammar
	/// with the same productions, so the first parse from that start
	/// computes no analysis.
	void adopt_regular(const grammar& prototype);
#ifdef TAU_PARSER_MEASURE_COUNTERS
	/// The number of regular analyses that this grammar computed.
	size_t regular_analyses() const { return regular_analyses_; }
#endif
	/// True when a scan of the regular nonterminal nt can give its longest
	/// end only. The first call for a rule may walk its DFA.
	bool regular_longest(size_t nt) const;
	/// The same test for a parse from the start @p from.
	bool regular_longest(const lit<C, T>& from, size_t nt) const;
	/// An error for each nonterminal of the option regular that is not
	/// regular, with the reason.
	[[nodiscard]] idni::diagnostics::result<void> check_regular() const;
	/// An error for each lookahead whose argument the enabled productions
	/// reject, if no earlier check reported it.
	[[nodiscard]] idni::diagnostics::result<void> check_lookaheads();
	/// The production `nt => 0` that stands for a DFA match of the regular
	/// nonterminal nt. No prediction finds it.
	size_t regular_leaf_production(size_t nt);
	std::ostream& check_nullable_recursive_production(
		std::ostream& os) const;
	/// Guard name of production @p p, or nullptr when it is not guarded.
	const std::string* production_guard(size_t p) const;
	/// The number of the state of the enabled productions. Each change makes
	/// a new number. A guard set that was enabled before has its old one
	/// again, and so has the grammar once a dynamic production is gone. So
	/// what a parser derives from the productions is right for them whenever
	/// the number is the same.
	size_t changes() const {
		if (unnumbered_) number_state();
		return changes_;
	}
	/// Prints a production rule with index p into ostream os. With
	/// @p source, each conjunct prints in its source form.
	std::ostream& print_production(std::ostream& os,
		size_t p, bool print_ids = false,
		const term::colors& TC = {false}, bool source = false) const;
	std::ostream& print_internal_grammar(std::ostream& os,
		std::string prep = {}, bool print_ids = false,
		const term::colors& TC = {false}) const;
	std::ostream& print_internal_grammar_for(std::ostream& os,
		const std::string& nt,	std::string prep = {},
		bool print_ids = false,
		const term::colors& TC = {false}) const;
#ifdef DEBUG
	std::ostream& print_data(std::ostream& os, std::string prep = {}) const;
#endif // DEBUG
	/// Returns a literal of a nonterminal with id n.
	lit<C, T> nt(size_t n) const;
	/**
	 * Returns a literal of a nonterminal named s. It is added into
	 * nonterminals if it's not contained already.
	 */
	lit<C, T> nt(const std::basic_string<C>& s);
	/// The literal of the ambiguity node __AMB__. The constructor adds it.
	lit<C, T> ambiguity_nt() const;
	/// The first id of the names that a parse adds, such as the binarize
	/// temporaries. The ids of nts stay below it.
	/// It depends on the width of size_t, so it fits a 32-bit wasm build too.
	static constexpr size_t runtime_nt_base =
		size_t{1} << (std::numeric_limits<size_t>::digits - 2);
	/// A literal of the name s in the table of the names that a parse adds.
	lit<C, T> runtime_nt(const std::basic_string<C>& s);
	/// The name of the nonterminal n, from nts or from the run-time table.
	const std::basic_string<C>& nt_name(size_t n) const;
	/// The names that a parse added, with their ids, or null before the
	/// first one.
	const nonterminals<C, T>* runtime_nts() const {
		return runtime_nts_.get();
	}
	const lit<C, T>& get_start() const;
	/// Returns the nonterminal symbol table this grammar was built with.
	const nonterminals<C, T>& get_nts() const { return nts; }
	/// The table's handle. It owns the table only when the grammar created
	/// it. A caller-provided table gives a handle that owns nothing.
	std::shared_ptr<nonterminals<C, T>> nts_ptr() const { return nts_handle_; }
	/// The rule descriptions of a TGF load with describe-rules, or null.
	const std::shared_ptr<const rule_descriptions<C, T>>& descriptions()
		const { return descriptions_; }
	void set_descriptions(
		std::shared_ptr<const rule_descriptions<C, T>> d)
	{
		descriptions_ = std::move(d);
	}
	// Bottom-up derivation fixpoint.
	// seeds: (nonterminal_literal, position) pairs representing known memberships.
	// Returns: set of all derivable (literal, span) pairs via unit-rule closure.
	std::set<std::pair<lit<C,T>, std::array<size_t,2>>>
	derive_all(const std::vector<std::pair<lit<C,T>, size_t>>& seeds) const;
private:
	/// Moves @p o, whose options @p repo held, and binds them here.
	grammar(grammar&& o, options_repository* repo);
	/// Unbind the options and give the repository that held them.
	options_repository* release_options();
	[[nodiscard]] idni::diagnostics::result<void> bind_to(
		options_repository& repo);
	bool all_nulls(const lits<C, T>& a) const;
	/// True when the conjunction matches the empty string.
	bool all_conjuncts_null(const std::vector<lits<C, T>>& cs) const;
	/// Collects the lookahead productions. A wrong shape is an error in
	/// diag, and that production stays an ordinary one.
	void find_lookaheads(idni::diagnostics::report* diag);
	/// Adds each value as a host value for l: a brand new production, or
	/// an existing pending/committed/retired one promoted to host so
	/// sync_dynamic_context never retires it. Shared by the
	/// constructor's opt_.dynamic loop and add_dynamic.
	void host_dynamic_values(const lit<C, T>& l,
		const std::vector<std::basic_string<C>>& values);
	/// Hosts the values of opt_.dynamic and retires a host value that it
	/// does not list. The hook of the option dynamic.
	void apply_dynamic_values();
	/// A production of the source grammar, not a dynamic or a run-time one.
	bool is_source(size_t p) const {
		return p < runtime_base_ && !dynamic_.contains(p)
			&& !prefix_rule_prods_.contains(p);
	}
	using kept_dynamic = std::vector<std::pair<lit<C, T>,
		std::basic_string<C>>>;
	/// Cuts G back to runtime_base_ and removes each cut id from every
	/// index. Gives the committed dynamic values, which a setup call keeps.
	kept_dynamic clear_runtime();
	/// Adds the committed dynamic value of l that is not live. A value
	/// that dynamic_terminals rejects adds nothing and gives false.
	bool add_committed_dynamic(const lit<C, T>& l,
		const std::basic_string<C>& value);
	/// The production body and the terminal string of a dynamic value.
	/// The input of a grammar with C = char and T = char32_t has one
	/// terminal for each code point, so its value decodes as UTF-8.
	static std::optional<std::pair<lits<C, T>, terminal_string<T>>>
		dynamic_terminals(const std::basic_string<C>& value);
	/// Unlinks the `A => ch` productions and drops the accept caches of
	/// the old classes after a write of cc_fns. The hook of char-classes.
	void drop_char_class_caches();
	/// The value of a nonterminal on the empty string.
	enum class empty_value : uint8_t { no, yes, unknown };
	/// The value of each nonterminal on the empty string under the
	/// productions @p prods. A negation that depends on itself there
	/// stays unknown.
	std::vector<empty_value> empty_values(const std::vector<size_t>& prods)
		const;
	void compute_nullables();
	/// Keeps an error for each nonterminal that is unknown on the empty
	/// string, and a warning for each cycle of the enabled productions
	/// through a negated conjunct whose steps can stay on one span.
	void check_negation_cycles();
	/// Warns for each class whose predicate differs from its values above
	/// U+10FFFF at a bound of the values, at U+110000 or at the last value.
	void check_above_ranges(idni::diagnostics::report& diag) const;
	template <typename Leaf, typename Terminal>
	bool class_reaches(size_t n, Leaf&& leaf, Terminal&& terminal) const;
	bool class_open_above(size_t n) const;
	regular::char_set class_chars_above(size_t n, const char_class_fn<T>& fn) const;
	/// Collects the nonterminals of the enabled productions that match
	/// the empty span only where a lookaround holds.
	void compute_lookaround_nullables();
	struct first_set {
		std::bitset<256> chars = {};
		bool can_be_empty = false, unknown = false;
		bool operator==(const first_set&) const = default;
	};
	static size_t first_char_index(T ch);
	/// The conjuncts that a first character must suit: each positive one,
	/// as a complete match needs, or any one, as a live item needs.
	enum class first_join : uint8_t { all, any };
	using first_set_table = std::vector<first_set>;
	first_set first_set_of(const lit<C, T>& l,
		const first_set_table& sets) const;
	first_set first_set_of(const lits<C, T>& seq,
		const first_set_table& sets) const;
	first_set production_first_set(size_t p, first_join join,
		const first_set_table& sets) const;
	std::vector<bool> initialize_first_sets(first_set_table& sets) const;
	first_set_table make_first_sets(first_join join) const;
	void compute_nt_kinds();
	/**
	 * Relinks every nonterminal dynamic_idx_ or ctx has an opinion about
	 * so exactly ctx's values are committed, alongside host values, which
	 * stay live regardless. A committed value absent from ctx is retired;
	 * a ctx value without a live production is (re)linked, reusing a
	 * retired index when dynamic_idx_ already has one. Called once per
	 * parser::_parse() call, before the Earley algorithm itself starts.
	 */
	[[nodiscard]] idni::diagnostics::result<void> sync_dynamic_context(
		// an error for each ctx value that dynamic_terminals rejects
		const dynamic_context<C>& ctx);
	/**
	 * Marks a pending value added by add_dynamic_production_from as
	 * confirmed, identified by the completing (parent, l) pair (matched
	 * against an entry's grown_by tags, not l's own target literal) and
	 * value, given in the terminal alphabet (matching what
	 * parser::input::get_terminals resolves a span to). A no-op if no
	 * pending entry matches. parser calls this when an item whose head is
	 * a registered parent completes, passing that head as parent.
	 */
	void confirm_dynamic(size_t parent, const lit<C, T>& l,
		const terminal_string<T>& value);
	/// True iff idx names a dynamic production currently retired.
	bool is_retired(size_t idx) const;
	/// Links idx into ntsm. The only place a dynamic entry gets linked.
	void link(size_t idx);
	/// Marks idx's entry retired and unlinks it from ntsm. The only
	/// place a dynamic entry gets unlinked.
	void retire(size_t idx);
	/// Removes idx from pending_, for an entry promoted out of the
	/// pending state without going through commit_dynamic or
	/// rollback_dynamic (a host or context value grown earlier this
	/// parse, then claimed before the parse's own end decides it).
	void unpend(size_t idx);
	static std::shared_ptr<nonterminals<C, T>> table_or_new(
		std::shared_ptr<nonterminals<C, T>> nts);
	// a new data member is also moved in the private move constructor
	/// Owns the table when the grammar was built without a caller-provided
	/// one. Aliases the caller's table otherwise.
	std::shared_ptr<nonterminals<C, T>> nts_handle_;
	std::shared_ptr<const rule_descriptions<C, T>> descriptions_ = {};
	nonterminals<C, T>& nts;
	lit<C, T> start;
	char_class_fns<T> cc_fns = {};
	std::map<lit<C, T>, std::set<size_t>> ntsm = {};
	/// ntsm restricted to nonterminals, indexed by nonterminal id, so the
	/// per-prediction lookup is O(1) instead of a map walk over lit<=>.
	std::vector<std::set<size_t>> ntsm_by_nt = {};
	std::map<size_t, size_t> grdm = {};
	std::vector<std::string> guards = {};
	std::set<size_t> nullables = {};
	/// Not nullable, but empty where a lookaround holds: the parser
	/// decides these at a position.
	std::set<size_t> lookaround_nullables_ = {};
	/// The dependencies do not change with the input position.
	std::vector<size_t> lookaround_components_ = {};
	std::vector<std::vector<size_t>> lookaround_component_members_ = {};
	first_set_table first_sets_ = {};
	/// The kinds of cc_fns by nonterminal id, so a prediction reads no
	/// map. Empty while cc_fns can differ from it.
	std::vector<uint8_t> nt_kinds_ = {};
	std::set<size_t> conjunctives = {};
	struct prefix_edit {
		size_t prod, conj;
		lits<C, T> old_body, new_body;
		std::pair<size_t, size_t> mark;
		std::set<size_t> uses;
		bool positive;
		/// the production that holds the prefix test of a split conjunct
		size_t split = SIZE_MAX;
	};
	/// The split productions, each with false after a dynamic value drops it.
	std::map<size_t, bool> split_prods_ = {};
	/// The source production of each split production.
	std::map<size_t, size_t> split_sources_ = {};
	using rule_bodies = std::vector<std::pair<size_t, lits<C, T>>>;
	bool prefix_dynamic_nt(size_t n) const;
	bool prefix_has_dynamic(const lits<C, T>& b) const;
	std::optional<lits<C, T>> strip_free_tail(lits<C, T> b) const;
	std::optional<rule_bodies> source_bodies(size_t m) const;
	std::optional<rule_bodies> tail_alternatives(size_t x) const;
	lit<C, T> add_prefix_rule(const char* prefix, const rule_bodies& bs,
		size_t& made);
	bool split_prefix_conjunct(size_t p, size_t c, size_t x,
		std::set<size_t> uses, size_t& made);
	bool has_split(size_t p) const;
	/// The id that orders p for the choice of a tree. A split production
	/// takes the id of its source production, so the default tree stays.
	size_t choice_id(size_t p) const;
	std::vector<prefix_edit> prefix_edits_ = {};
	std::set<std::pair<size_t, size_t>> negation_prefixes_ = {};
	/// production and conjunct of each suffix test -> its index in
	/// suffix_list_
	std::map<std::pair<size_t, size_t>, size_t> suffix_index_ = {};
	std::vector<bool> suffix_nt_ = {};
	std::vector<suffix_test> suffix_list_ = {};
	/// P of a body R P or [R c] P, and the class c of the optional form
	struct free_head {
		lits<C, T> rest;
		std::optional<lit<C, T>> boundary;
		std::vector<lit<C, T>> boundary_set;
	};
	std::optional<free_head> strip_free_head(const lits<C, T>& b) const;
	std::optional<free_head> optional_head(size_t o) const;
	std::optional<std::vector<lit<C, T>>> one_terminal(const lit<C, T>& l)
		const;
	/// head -> its productions
	using head_prods = std::vector<std::vector<size_t>>;
	/// Each source production of each head, also a guarded production that
	/// is off.
	head_prods source_heads() const;
	/// source_heads() of a terminal type with an invalid value, which
	/// find_negation_prefixes() makes before its proofs.
	head_prods source_heads_ = {};
	/// True when a literal of ls, or a rule that it reaches through the
	/// productions of heads, can read the invalid terminal.
	bool reads_invalid_terminal(const std::vector<lit<C, T>>& ls,
		const head_prods& heads) const;
	bool add_suffix_test(size_t p, size_t c, const free_head& h,
		const lits<C, T>& body, std::set<size_t> uses, size_t& made);
	std::vector<bool> prefix_prods_ = {};
	std::set<size_t> prefix_rule_prods_ = {};
	bool prefixes_found_ = false, prefixes_applied_ = false,
		conjunct_applied_ = false;
	/// true while use_suffix_sources() gives the suffix tests their old body
	bool suffix_sources_ = false;
	bool prefix_applied(bool positive) const
		{ return positive ? conjunct_applied_ : prefixes_applied_; }
	void apply_prefixes(bool negation, bool conjunct);
	bool prefix_candidate(size_t p, size_t c) const;
	void find_negation_prefixes();
	bool accepts_each_string(size_t n) const;
	regular::expr free_tail(regular::store<T>& rs) const;
	void drop_negation_prefixes_of(size_t n);
	/// Adds n to the uses of each suffix test whose body reaches n under
	/// each guard set.
	void note_suffix_reach(size_t n);
	/// The productions of the rules `__N_<k>` that the constructor adds for
	/// the negative conjuncts. They are no rules of the source text.
	std::set<size_t> negation_prods_ = {};
	std::vector<production> G;
	/// The productions below it come from the setup calls: the source and
	/// the host dynamic values. A parse adds the productions above it.
	size_t runtime_base_ = 0;
	/// The names that a parse adds, apart from the shared table nts. Made
	/// on first use, so a grammar whose parses add no name makes no table.
	std::unique_ptr<nonterminals<C, T>> runtime_nts_;
	mutable size_t changes_ = 0;
	/// The last number that changes_ got.
	mutable size_t last_change_ = 0;
	/// The number of a guard set with the dynamic productions linked in it,
	/// and those that are linked now. Once a name is gone, the grammar has
	/// the number from before it again.
	mutable std::map<std::pair<std::set<std::string>, std::set<size_t>>,
		size_t> numbers_ = {};
	std::set<size_t> linked_ = {};
	/// A dynamic production came or went since changes_ was found. Many can
	/// come and go at once, and only the state that is asked for counts.
	mutable bool unnumbered_ = false;
	void number_state() const;
	/// One cached `A => ch` production per derived class and character,
	/// shared by every guard state. Keyed by nonterminal then character.
	std::map<size_t, std::map<T, size_t>> cc_char_prods_ = {};
	/// Production indices of the derived class `A => ch` productions, and
	/// of the class productions that a write of cc_fns made stale, so the
	/// enabled-production index never links them.
	std::set<size_t> cc_char_prod_ids_ = {};
	/// The leaf production of each scanned regular nonterminal, and the
	/// set of these productions, so the enabled-production index never
	/// links them.
	std::map<size_t, size_t> regular_leaf_prods_ = {};
	std::set<size_t> regular_leaf_prod_ids_ = {};
	/// Accept caches of a derived class per guard state, kept aside while
	/// another guard state is active.
	std::map<size_t,
		std::map<std::set<std::string>, std::map<T, size_t>>>
			cc_ps_states_ = {};
	/// Guard set of the active accept cache of each derived class.
	std::map<size_t, std::set<std::string>> cc_active_guards_ = {};
	/// Per-production predicate of every accepted derived and inner rule,
	/// keyed by production index for the current guard state.
	std::map<size_t, cc_expr<T>> cc_prod_exprs_ = {};
	/// The predicate tree of each lookahead and derived class for the
	/// current guard state, so the regular scan folds it into a set.
	std::map<size_t, cc_expr<T>> class_exprs_ = {};
	/// Rules the analysis accepts but only accepted rules use.
	std::set<size_t> cc_inner_nts_ = {};
	/// Rules the analysis must reject. The parser sets the children of
	/// dynamic_grow_nts, which grow during a parse.
	std::set<size_t> cc_excluded_nts_ = {};
	/// Enabled source productions of each rule for the current guard
	/// state, rebuilt whenever the guards or the derived classes change.
	std::map<size_t, std::vector<size_t>> cc_source_prods_ = {};
	/// Lookahead classes by head: the kind and the one production.
	std::map<size_t, std::pair<lookahead, size_t>> lookahead_prods_ = {};
	/// Lookahead classes whose argument is not one character, with the
	/// reason. Such a class matches no character.
	std::map<size_t, std::string> lookahead_rejects_ = {};
	/// Lookahead classes by head whose argument is a regular rule of more
	/// than one character, with the nonterminal of that rule.
	std::map<size_t, size_t> long_lookaheads_ = {};
	/// The lookahead classes that check_lookaheads() reported.
	std::set<size_t> reported_lookahead_rejects_ = {};
	/// Writes the lookahead classes into cc_fns, with the predicate of
	/// each argument for the current guard state.
	void apply_lookaheads();
	/// Moves each long lookahead whose argument has no DFA match into
	/// lookahead_rejects_, with the reason.
	void check_long_lookaheads();
	/// The argument of the lookaround class n in TGF: a name, a
	/// terminal, or the choice of a group.
	std::string lookaround_argument(size_t n) const;
	/// Applies the derived classes to the enabled-production index. Called
	/// at the end of set_enabled_productions().
	void apply_derived_char_classes();
	/// Analysis mark for one nonterminal: open while its rule is being
	/// built, ok when accepted, fail when rejected.
	enum class cc_mark : uint8_t { open, ok, fail };
	struct cc_walk {
		std::map<size_t, cc_mark> mark = {};
		std::map<size_t, cc_expr<T>> expr = {};
		std::map<size_t, std::string> reason = {};
		std::map<size_t, std::set<std::string>> guards = {};
		std::map<size_t, cc_expr<T>> prod_expr = {};
	};
	/// Turns a finished walk into the report entries.
	std::vector<cc_rule_info<T>> classify_cc_walk(const cc_walk& w) const;
	/// True when the literal accepts ch, using the class or rule predicate.
	bool cc_lit_accepts(const lit<C, T>& l, T ch) const;
	/**
	 * Returns a predicate for a rule that matches exactly one character, or
	 * nullopt when the rule is not such a rule. Marks the walk so a rule is
	 * analyzed once and a cycle is detected.
	 */
	std::optional<cc_expr<T>> single_char_rule(size_t nt, cc_walk& w) const;
	/// Marks a rule rejected with first reason kept and returns nullopt.
	std::optional<cc_expr<T>> cc_reject(size_t nt, cc_walk& w,
		const char* reason) const;
	/// A dynamic production's full lifecycle state. host: from opt_.dynamic
	/// or add_dynamic, never retired by sync_dynamic_context. committed:
	/// confirmed by a parse, or supplied by sync_dynamic_context's ctx.
	/// pending: grown by add_dynamic_production_from this parse, not yet
	/// decided. retired: linked into neither ntsm nor any live parse.
	struct dynamic_entry {
		enum class state { host, committed, pending, retired };
		state st;
		lit<C, T> l;
		std::basic_string<C> value;
		/// value in the terminal alphabet, matching what
		/// parser::input::get_terminals resolves a span to; this is
		/// what confirm_dynamic compares against.
		terminal_string<T> terminals;
		/// Meaningful in pending: every (parent, child) dynamic_grow_nts
		/// pair this grow is associated with, for confirm_dynamic's
		/// lookup. active_grow_ at each add call for this (l, value), or
		/// ((size_t)-1, l's own id) when a call happens outside a
		/// grow-hook firing. More than one pair joins here when separate
		/// registered parents grow the same value.
		std::set<std::pair<size_t, size_t>> grown_by;
		/// Meaningful in pending: whether some registered parent has
		/// completed over this value's span during the current parse.
		bool confirmed = false;
	};
	/// The single owner of dynamic lifecycle state, keyed by the
	/// production's index in G.
	std::map<size_t, dynamic_entry> dynamic_ = {};
	/// (l, value) -> production index. Only clear_runtime() erases an
	/// entry, together with its production and its dynamic_ entry, so it
	/// cannot drift from dynamic_.
	std::map<lit<C, T>, std::map<std::basic_string<C>, size_t>>
		dynamic_idx_ = {};
	/// Production indices with dynamic_[idx].st == pending, in the order
	/// add_dynamic_production_from grew them this parse. Cleared by
	/// commit_dynamic and rollback_dynamic.
	std::vector<size_t> pending_ = {};
	/// The (parent, child) pair parser is currently firing
	/// on_dynamic_grow for, read by add_dynamic_production_from to tag
	/// new entries; parser sets this immediately around the callback.
	/// ((size_t)-1, (size_t)-1) outside a firing.
	std::pair<size_t, size_t> active_grow_ =
		{ static_cast<size_t>(-1), static_cast<size_t>(-1) };
	/// The errors and the warnings that check_negation_cycles() keeps.
	idni::diagnostics::report cycle_report_ = {};
	/// The results of regular() by the number of the state of the grammar
	/// and the start nonterminal, SIZE_MAX for a start that is not a
	/// nonterminal. A node of the map does not move.
	mutable std::map<std::pair<size_t, size_t>, regular_info<T>> regular_ = {};
#ifdef TAU_PARSER_MEASURE_COUNTERS
	mutable size_t regular_analyses_ = 0;
#endif
	/// The code point tests of all class sets. A parse counts its own tests
	/// from this sum.
	mutable size_t class_tests_ = 0;
	/// The results of start_has_negation_only() and of
	/// negation_only_errors() for the count changes_ in
	/// negation_only_changes_, by the start.
	mutable std::map<size_t, bool> negation_only_ = {};
	struct negation_only_check {
		std::set<size_t> heads;
		idni::diagnostics::report rep;
	};
	mutable std::map<size_t, negation_only_check> negation_only_checks_ = {};
	mutable size_t negation_only_changes_ = SIZE_MAX;
	void sync_negation_only() const;
	const negation_only_check& negation_only_of(const lit<C, T>& start)
		const;
	void compute_regular(regular_info<T>& ri, const lit<C, T>& from) const;
	/// The characters of the class \p nt from 0 to the top code point of the
	/// regular scan. \p walk tests each code point of a class that is not a
	/// range class, as the reference of a test.
	regular::char_set class_chars(size_t nt,
		std::map<size_t, regular::char_set>& sets, size_t& tests,
		bool walk) const;
	/// The characters of a class with no predicate tree.
	regular::char_set leaf_class_chars(size_t nt, const char_class_fn<T>& fn,
		size_t& tests, bool walk) const;
	/// Proves the regular nonterminals whose scan can give the longest end
	/// only, with the lookaround sets and the class sets of compute_regular.
	template <typename L, typename S>
	void compute_longest(regular_info<T>& ri, L& look_set, S& chars_of)
		const;
	/// All that set_enabled_productions() derives for a guard set.
	auto guard_tables() { return std::tie(cc_fns, ntsm, ntsm_by_nt,
		lookaround_nullables_, lookaround_components_,
		lookaround_component_members_, first_sets_, nt_kinds_,
		cc_active_guards_, cc_prod_exprs_, class_exprs_, cc_inner_nts_,
		cc_source_prods_, lookahead_rejects_, long_lookaheads_,
		cycle_report_); }
	using kept_tables = std::tuple<decltype(cc_fns), decltype(ntsm),
		decltype(ntsm_by_nt), decltype(lookaround_nullables_),
		decltype(lookaround_components_),
		decltype(lookaround_component_members_), decltype(first_sets_),
		decltype(nt_kinds_), decltype(cc_active_guards_),
		decltype(cc_prod_exprs_), decltype(class_exprs_),
		decltype(cc_inner_nts_), decltype(cc_source_prods_),
		decltype(lookahead_rejects_), decltype(long_lookaheads_),
		decltype(cycle_report_)>;
	/// The tables of the guard sets that were enabled before, so a host that
	/// goes back and forth between guard sets derives each one time. A change
	/// of the productions drops them, but for dynamic ones, which every set
	/// links.
	std::map<std::set<std::string>, kept_tables> kept_tables_ = {};
	static constexpr size_t most_kept_tables = 8;
	/// The guard set of the tables in use.
	std::set<std::string> tables_guards_ = {};
	/// Puts the tables in use aside and takes the kept ones of @p grds, if
	/// there are any.
	bool swap_guard_tables(const std::set<std::string>& grds);
	/// The repository of the bound options, or null when none is bound.
	options_repository* options_repo_ = nullptr;
};

/**
* @brief A structure used as a forest node.
*
* It maps nodes to pointers to make sure the forest does not contain
* duplicities.
*/
template<typename C, typename T = C>
struct pnode_type : public std::pair<lit<C, T>, std::array<size_t, 2>> {
	using node_type = std::pair<lit<C, T>, std::array<size_t, 2>>;
	const std::uint64_t hash;

	pnode_type() : hash(hashit()) {}
	pnode_type(const lit<C, T>& _f, const std::array<size_t, 2>& _s)
		: node_type(_f, _s), hash(hashit()) {}
	inline operator typename forest<pnode_type>::node() const {
		return forest<pnode_type>::intern(*this);
	}
	friend std::ostream& operator<<<>(std::ostream& os, const node_type& n);
	/// The count of the forest nodes of the calling thread.
	inline size_t _mpsize() const {
		return forest<pnode_type>::local_size();
	}
	std::uint64_t hashit() const {
		std::uint64_t seed = this->first.hashit();
		hash_combine(seed, this->second[0], this->second[1]);
		return seed;
	}
	/// Orders by the nonterminal name or the terminal, then by the range,
	/// so the order depends on no table id and no hash function.
	static bool content_less(const node_type& a, const node_type& b) {
		const lit<C, T>& x = a.first, & y = b.first;
		if (x.nt() != y.nt()) return x.nt();
		if (x.nt()) {
			if (x != y) {
				const auto c = x.nts->get(x.n()) <=> y.nts->get(y.n());
				if (c != 0) return c < 0;
			}
		} else if (x != y) {
			// unsigned, because the sign of char differs by platform
			if constexpr (std::is_integral_v<T>
					&& !std::is_same_v<T, bool>) {
				using U = std::make_unsigned_t<T>;
				const U u = static_cast<U>(x.t());
				const U v = static_cast<U>(y.t());
				if (u != v) return u < v;
			} else if (x.t() != y.t()) return x.t() < y.t();
			// null holds T(0), so only the null flag differs
			return x.is_null();
		}
		return a.second < b.second;
	}
	/// Orders two packs child by child with content_less. @p get gives
	/// the node of a pack member.
	template <typename Pack, typename Get>
	static bool pack_content_less(const Pack& a, const Pack& b, Get get) {
		return std::lexicographical_compare(a.begin(), a.end(),
			b.begin(), b.end(), [&get](const auto& x, const auto& y) {
				return content_less(get(x), get(y));
			});
	}
	/// Orders two packs of forest nodes with content_less.
	template <typename Pack>
	static bool pack_content_less(const Pack& a, const Pack& b) {
		return pack_content_less(a, b,
			[](const auto& x) -> const pnode_type& {
				return *x.operator->();
			});
	}
	//inline lit<C,T> &first() const { return this->first; }
	//inline std::array<size_t, 2>& second() const { return this->second; }
};

/// Runtime selection between building a parse forest eagerly or a binary tree (tref).
/// - forest_path: build forest from Earley S-items via sbl_chd_forest, derive tree later if needed.
/// - bintree_path: build a binary tree (tref) directly from S-items via build_bintree, reconstruct forest later if needed.
enum class parse_tree_path { forest_path, bintree_path };

/// The lazy LR(0) automaton of a grammar, the split epsilon DFA of Aycock and
/// Horspool. A state is a sorted set of LR(0) items of plain productions. A
/// state and a transition are built on their first use.
template <typename C = char, typename T = C>
struct lr0_automaton {
	static constexpr uint32_t none = UINT32_MAX;
	/// How a literal runs: a step of a state, the closure of the states
	/// (states), both (mixed), or the items of the item engine (items).
	enum class kind : uint8_t { terminal, null, char_class, eof, lookaround,
		scanned, states, mixed, items, empty };
	/// A symbol after a dot that a state steps over without a closure. In a
	/// predicted state, the guards of a group step are the productions that
	/// wait on it, and the item engine predicts the group only from them.
	struct symbol {
		std::uint64_t key;
		lit<C, T> l;
		kind k;
		uint32_t guard_lo = 0, guard_n = 0;
	};
	/// An item of a state before a nonterminal.
	struct wait { uint32_t nt, prod, dot; };
	struct state {
		/// prod << 32 | dot, sorted
		std::vector<std::uint64_t> items;
		/// the heads of the completed items
		std::vector<uint32_t> done;
		/// the head and the production of each completed item
		std::vector<std::pair<uint32_t, uint32_t>> ends;
		std::vector<symbol> steps;
		std::vector<uint32_t> guards;
		/// sorted by the nonterminal
		std::vector<wait> waits;
		ankerl::unordered_dense::map<std::uint64_t, uint32_t> go = {};
		uint32_t predicted = none;
		bool predicted_known = false;
	};
	/// @p scanned tells the nonterminals that the regular scan reads.
	lr0_automaton(grammar<C, T>& g, std::function<bool(size_t)> scanned = {});
	static std::uint64_t key_of(const lit<C, T>& l);
	kind kind_of(const lit<C, T>& l);
	kind nt_kind(size_t nt);
	/// True for a production with a conjunction or a negation.
	bool group_production(size_t p) const;
	/// The closure of the productions of @p nt.
	uint32_t start(size_t nt);
	/// The state after the symbol @p key, none when no item steps.
	uint32_t go(uint32_t s, std::uint64_t key);
	/// The predicted part of @p s, none when it has no prediction.
	uint32_t predicted(uint32_t s);
	bool waits_on(uint32_t s, size_t nt) const;
	std::span<const wait> waits_of(uint32_t s, size_t nt) const;
	std::span<const uint32_t> guards_of(uint32_t s, const symbol& y) const {
		return { states[s].guards.data() + y.guard_lo, y.guard_n };
	}
	const state& operator[](uint32_t s) const { return states[s]; }
	size_t size() const { return states.size(); }
	size_t transitions() const { return n_transitions; }
	std::string item_text(std::uint64_t x) const;
	std::vector<std::string> state_text(uint32_t s) const;
	static size_t prod_of(std::uint64_t x) {
		return static_cast<size_t>(x >> 32);
	}
	static size_t dot_of(std::uint64_t x) {
		return static_cast<size_t>(x & UINT32_MAX);
	}
private:
	struct items_hash {
		size_t operator()(const std::vector<std::uint64_t>& v) const {
			std::uint64_t seed = grcprime;
			for (const std::uint64_t x : v) hash_combine(seed, x);
			return static_cast<size_t>(seed);
		}
	};
	static constexpr uint8_t unknown_kind = UINT8_MAX;
	static std::uint64_t pack(size_t prod, size_t dot) {
		return std::uint64_t(prod) << 32 | dot;
	}
	const lits<C, T>& body(std::uint64_t x) const { return g[prod_of(x)][0]; }
	static bool closes(std::uint64_t key);
	void close_nullable(std::vector<std::uint64_t>& v);
	uint32_t intern(std::vector<std::uint64_t> v, bool close,
		bool predicted = false);
	uint32_t closure(std::vector<size_t> todo);
	grammar<C, T>& g;
	std::function<bool(size_t)> scanned;
	// a growth moves no state, because a moved go map can fail in noexcept
	std::deque<state> states;
	ankerl::unordered_dense::map<std::vector<std::uint64_t>, uint32_t,
		items_hash> ids;
	ankerl::unordered_dense::map<size_t, uint32_t> starts;
	std::vector<uint8_t> kinds;
	mutable std::vector<uint8_t> groups;
	size_t n_transitions = 0;
};

#ifdef _MSC_VER
// the chart indexes start on a cache line on purpose, so the padding is wanted
#	pragma warning(push)
#	pragma warning(disable : 4324)
#endif
template <typename C = char, typename T = C>
class parser {
public:
	struct input;
	using char_type       = C;
	using terminal_type   = T;
	using traits_type     = terminal_char_traits<char_type>;
	using int_type        = typename traits_type::int_type;
	using grammar_type    = idni::grammar<char_type, terminal_type>;
	using grammar_options = grammar_type::options;
	using symbol_type     = idni::lit<char_type, terminal_type>;
	using location_type   = std::array<size_t, 2>;
	using node_type       = std::pair<symbol_type, location_type>;
	using parser_type     = idni::parser<char_type, terminal_type>;
	using label           = idni::parser_strings::label;
	using messages        = idni::parser_strings::messages;

	using pnode = pnode_type<C, T>;
	struct tree : public lcrs_tree<pnode> {
		using base_t = lcrs_tree<pnode>;

		tref get() const;
		static const tree& get(const tref id);
		static const tree& get(const htref& h);
		static const htref geth(tref h);

		static tref get(const pnode& v, const tref* ch, size_t len);
		static tref get(const pnode& v, const trefs& ch);
		static tref get(const pnode& v, tref ch); // with single child
		static tref get(const pnode& v, tref ch1, tref ch2); // with two children
		static tref get(const pnode& v); // leaf node

		static tref get(const pnode& v, const pnode* ch, size_t len);
		static tref get(const pnode& v, const std::vector<pnode>& ch);
		static tref get(const pnode& v, const pnode& ch);
		static tref get(const pnode& v, const pnode& ch1, const pnode& ch2);

		size_t children_size() const;

		bool get_children(tref *ch, size_t& len) const;
		trefs get_children() const;
		tref_range<pnode> children() const;
		tree_range<tree> children_trees() const;

		tref child(size_t n) const;
		tref first()  const;
		tref second() const;
		tref third()  const;
		tref only_child() const;

		const tree& operator[](size_t n) const;
		const tree& child_tree(size_t n) const;
		const tree& first_tree()  const;
		const tree& second_tree() const;
		const tree& third_tree()  const;
		const tree& only_child_tree() const;
		const tree& right_sibling_tree() const;

		std::ostream& print(std::ostream& o, size_t s = 0) const;

		// fast access helpers
		bool is_nt() const;
		bool is(size_t nt) const;
		bool is_t() const;
		std::string get_terminals() const;
		size_t get_nt() const;
		T get_t() const;

		// provide also same api as literal
		bool nt() const { return this->value.first.nt(); }
		T t() const { return this->value.first.t(); }
		size_t n() const { return this->value.first.n(); }
		bool is_null() const { return this->value.first.is_null(); }

		// const pnode& get_value() const { return this->value; }
		lit<C, T> get_literal() const { return this->value.first; }
		location_type get_location() const { return this->value.second; }

		// tree wrapper for simple traversing using | and || operators
		// and | extractor<result_type>
		//                only_child, opt_nonterminal, nonterminal,
		//                terminals, first, second, third)
		struct traverser {
			traverser();
			traverser(tref r);
			traverser(const trefs& n);
			bool has_value() const;
			explicit operator bool() const;
			tref value() const;
			const tree& value_tree() const;
			const tree& operator[](size_t n) const;
			// Before C++23 P2718R0, a temporary of a range-for ends before the
			// loop starts, so an rvalue gives its vector by value. A const
			// rvalue cannot move it out.
			const trefs& values() const &;
			trefs values() &&;
			const trefs& values() const && = delete;
			std::vector<traverser> traversers() const;
			std::vector<traverser> operator()() const;

			template <typename result_type>
			struct extractor {
				using function = std::function<
						result_type(const traverser&)>;
				extractor(const function& e) : e(e) {}
				result_type operator()(const traverser& t) const
								{ return e(t); }
			private:
				function e;
			};

			static const extractor<tref> ref;
			static const extractor<traverser> only_child;
			static const extractor<traverser> children;
			static const extractor<tref_range<pnode>> children_range;
			static const extractor<tree_range<tree>> children_trees_range;
			static const extractor<traverser> first;
			static const extractor<traverser> second;
			static const extractor<traverser> third;
			static const extractor<std::string> terminals;
			static const extractor<size_t> nonterminal;
			static const extractor<std::optional<size_t>> opt_nonterminal;
			static const extractor<traverser> dump;

			traverser operator|(size_t nt) const;
			traverser operator||(size_t nt) const;
			template <typename result_type>
			result_type operator|(const extractor<result_type>&)
									const;
			template <typename result_type>
			result_type operator||(const extractor<result_type>&)
									const;
		private:
			bool has_value_ = true;
			trefs values_{};
		};
	};
	using tt = tree::traverser;
	using pforest         = forest<pnode_type<C, T>>;
	using pnode_graph     = pforest::node_graph;
	using pgraph          = pforest::graph;
	using forest_type     = pforest;
	using pnodes          = pforest::nodes;
	using pnodes_set      = pforest::nodes_set;
	using ptree           = pforest::tree;
	using psptree         = pforest::sptree;
	using sptree_type     = psptree;
	using encoder_type    = std::function<std::basic_string<char_type>(
					const std::vector<terminal_type>&)>;
	using counters        = idni::parser_strings::counters;

	/// earley item. Fields are 32 and 16 bit so one item fits in 16 bytes.
	struct item {
		item(size_t set, size_t prod,size_t con,size_t from,size_t dot);
		bool operator<(const item& i) const;
		bool operator==(const item& i) const;
		uint32_t set, prod, from;
		uint16_t con, dot;
	};
	static_assert(sizeof(item) == 16, "item must stay 16 bytes");
	struct item_hash {
		size_t operator()(const item& i) const {
			std::uint64_t seed = grcprime;
			hash_combine(seed, i.set, i.prod, i.con, i.from, i.dot);
			return static_cast<size_t>(seed);
		}
	};

	/// Input manager and decoder used by the parser
	struct input {
		using decoder_type =
				std::function<std::vector<T>(input&)>;
		input(const C* data, size_t size, size_t max_length = 0,
			decoder_type decoder = 0,
			int_type e = traits_type::eof());
		input(std::basic_istream<C>& is, size_t max_length = 0,
			decoder_type decoder = 0,
			int_type e = traits_type::eof());
		/// An input of terminals that needs no decoding.
		explicit input(std::vector<T> terminals);
		input(const std::string& filename, size_t max_length = 0,
			decoder_type decoder = 0,
			int_type e = traits_type::eof(),
			idni::diagnostics::report* diag = nullptr);
#ifdef _WIN32
		input(const std::wstring& filename, size_t max_length = 0,
			decoder_type decoder = 0,
			int_type e = traits_type::eof(),
			idni::diagnostics::report* diag = nullptr);
#else
		input(int filedescriptor, size_t max_length = 0,
			decoder_type decoder = 0,
			int_type e = traits_type::eof());
#endif
		~input();
		inline bool good() const;
		inline bool isstream() const;
		/// Resets stream (if used) to reenable at()/tat()
		void clear();
		/// Returns input data as a string
		std::basic_string<C> get_string();
		terminal_string<T> get_terminals(size_t start, size_t end);
		terminal_string<T> get_terminals(
			std::array<size_t, 2> pos_span);
		// source stream access
		/// The current character.
		C cur();
		/// The position of the current character.
		size_t pos();
		/**
		 * @brief Moves to the next character.
		 *
		 * Increments position and updates the current character.
		 */
		bool next();
		/// Whether the input has reached the end of file or a size stated in parse() call.
		bool eof();
		/// Reads value at pos (uses seek, if stream, and keeps the read
		/// position of the stream)
		C at(size_t p);
		/// Transformed stream access
		T tcur();
		size_t tpos();
		bool tnext();
		/// True when the terminal at p exists. Decodes up to p. The end is
		/// a position for each source, so a byte 0xFF in a stream is input.
		bool tavail(size_t p);
		/// The terminals around a span parse, so a lookaround and eof see
		/// them. None is the edge of the input.
		std::optional<T> before = {}, after = {};
		/// The terminal before p, or before at p == 0.
		T prev(size_t p) {
			return p ? tat(p - 1) : before ? *before : static_cast<T>(0);
		}
		/// True at the start of the input, also outside of a span.
		bool at_start(size_t p) const { return p == 0 && !before; }
		/// Moves back to the first terminal. Not for a stream.
		void rewind();
		bool teof();
		/// Reads value at tpos
		T tat(size_t p);
		/// Number of input positions known before the parse, or 0 for an
		/// unbounded stream.
		size_t known_length() const;
		/// Number of input positions of a mapped or an in-memory input, or
		/// 0 for a stream.
		size_t fixed_length() const;
		/// True when a decoder makes the terminals, so the count of the
		/// terminals is known only after a read.
		bool has_decoder() const { return static_cast<bool>(decoder); }
		/// The terminal position of the first terminal that the decoder
		/// gave as invalid input, SIZE_MAX when there is none.
		size_t invalid_tpos() const;
		/// The input position where the sequence of invalid_tpos() starts.
		size_t invalid_pos() const;
	private:
		void decode();
		/// The int_type value at p of a stream, so the end and a byte 0xFF
		/// stay apart. The read position of the stream stays.
		int_type stream_at(size_t p);
		/// input type
		enum type { POINTER, STREAM, MMAP } itype = POINTER;
		/// end of a stream
		int_type e = traits_type::eof();
		decoder_type decoder = 0;
		fs::memory_map mm{};
		/// input position
		size_t n = 0;
		/// size of input data (0 for streams)
		size_t l = 0;
		/// read up to max length of the input size
		size_t max_l = 0;
		/// input data pointer if needed
		const C* d = 0;
		/// libc++ and MSVC define no ctype<C> for char32_t, so the stream
		/// is read through its buffer and never through basic_istream<C>
		std::basic_streambuf<C>* sb = nullptr;
		bool sgood = false;
		/// all collected terminals
		std::vector<T> ts{};
		/// current terminal pos
		size_t tp = 0;
		/// number of characters that next() consumed
		size_t cn = 0;
		/// see invalid_tpos() and invalid_pos()
		size_t bad_tp = SIZE_MAX;
		size_t bad_n = SIZE_MAX;
	};
	using decoder_type = input::decoder_type;
	/// Parse error
	struct error {
		enum info_lvl {
			INFO_BASIC,
			INFO_DETAILED,
			INFO_ROOT_CAUSE
		};
		/// Location of error, SIZE_MAX when unset.
		size_t loc;
		/// Line of error.
		size_t line = 0;
		/// Column of error.
		size_t col = 0;
		 /// Closest matching context.
		std::vector<T> ctxt;
		/// Terminal which was scanned in a place where it was not expected.
		lits<C, T> unexp;
		/// For byte input, the unexpected token as valid UTF-8 (see locate()).
		std::string unexp_display;
		typedef struct _exp_prod {
			std::string exp;
			std::string prod_nt;
			std::string prod_body;
			/// Back track information to higher derivations
			std::vector<_exp_prod> bktrk;
			/// An earlier line of expv has the same item from another
			/// origin, and with it also the same items in bktrk.
			bool same_item = false, same_chain = false;
		} exp_prod_t;

		/// List of expected token and respective productions
		std::vector<exp_prod_t> expv;
		/// Whether the error is at the end of the input.
		bool end = false;
		/// Whether the unexpected terminal is input that the decoder
		/// could not decode, and the input position where it starts.
		bool invalid_input = false;
		size_t input_pos = SIZE_MAX;
		/// False when the parse did not quote its input, see
		/// parse_options::quote_input. Then ctxt holds one zero, each
		/// terminal of unexp is zero, and expv is empty.
		bool quoted = true;
		error() : loc(SIZE_MAX) {}
		bool at_eof() const;
		/// Produces a string containing human readable information about the error.
		std::string to_str(info_lvl lv = INFO_DETAILED,
			size_t line_start = 0) const;
	};
	/// Parse options for parse() call
	struct parse_options {
		/// Read up to max length of the input size
		size_t max_length = 0;
		/// Start non-terminal, SIZE_MAX = use default
		size_t start = SIZE_MAX;
		/// End of a stream
		int_type eof = traits_type::eof();
		/// Record timed scopes in diagnostics report
		bool measure_scopes = false;
		/// Record parse counters and RSS metrics in report
		bool measure_counters = false;
		/// Measure time taken for parsing (legacy aggregate flag,
		/// distinct from the scope-level measure_scopes).
		bool measure = false;
		/// For each string pos
		bool measure_each_pos = false;
		/// Forest building scope
		bool measure_forest = false;
		/// Preprocessing scope
		bool measure_preprocess = false;
		/// Enables `if (po.debug)` diagnostic print paths inside the
		/// build_bintree / init_forest helpers (e.g. the preprocess info
		/// node size attribute). Independent from the DBG()/DBGP() macros,
		/// which are compile-time gated.
		bool debug = false;
		/// Verbosity used when recording a parse error into the diagnostics
		/// report. Plumbed from the CLI/REPL `error-verbosity` option so
		/// `basic` / `detailed` / `root-cause` settings actually take effect.
		typename error::info_lvl error_verbosity = error::INFO_DETAILED;
		/// Record a syntax error into the diagnostics report. A caller that
		/// reports the error itself, with its own positions, sets false.
		bool report_syntax_error = true;
		/// Quote the input at a syntax error. With false, the error names only
		/// the place, and a debug parse prints only the start symbol, as the
		/// grammar keeps earlier input. It guards a mistake: parse no secret.
		bool quote_input = true;
		/// Give only found: build no tree and no forest, and look for no
		/// error. The result has no tree, no error and no syntax error in
		/// its report.
		bool recognize_only = false;
		/// Look for the error of a rejected input. Off, a reject gives
		/// no error and no syntax error in its report, and an accept
		/// keeps its tree.
		bool find_error = true;
		/// Runtime tree path selection: build forest eagerly (forest_path) or
		/// build binary tree directly (bintree_path, the default).
		parse_tree_path tree_path = parse_tree_path::bintree_path;
		/// Enable garbage collection
		bool enable_gc = DEFAULT_ENABLE_GC;
		/// Garbage collection lag
		size_t gc_lag = DEFAULT_GC_LAG;
		/// Values this parse can match, and where its confirmed grows
		/// are kept. Null uses the parser's own internal container.
		dynamic_context<C>* dynamic_ctx = nullptr;
		/// Called once the recognition ends, before the parser frees its
		/// recognition state, so a test can read that state.
		std::function<void(const parser&)> on_recognition_end = {};
		/// Skip predictions whose first-character set cannot match.
		bool first_sets = true;
		/// Keep the first-set result of each nonterminal and character
		/// for the parse, so a prediction checks each conjunct once.
		bool predict_index = true;
		/// Shaping in the bintree build (only the trim if to_inline has a tree
		/// path). Null: full tree. It must outlive the result. A raw-tree
		/// reader, such as an ambiguity print, must not set it.
		const shaping_options* build_shaping = nullptr;
		/// Scan the regular nonterminals when the grammar option
		/// regular-scan is on. A span parse of the build turns it off.
		bool regular_scan = true;
		/// Advance a waiter past a scanned end only when the next
		/// character can start the rest of its rule.
		bool regular_end_filter = true;
		/// Give only the longest end of a scan whose grammar proves that
		/// no complete parse uses a shorter one.
		bool regular_longest_end = true;
		/// Recognize with LR(0) states on the bintree path, with no binarize.
		/// A rejected input runs the item engine for the error. An accept has
		/// no item chart: chart_set, packs_chart, live_item_count give nothing.
		bool lr0_states = parse_defaults().lr0_states;
		/// A test mode of lr0_states: the item engine also runs and gives
		/// the result, and a different accept is an error.
		bool lr0_check = false;
		/// Build the tree of a scanned span from the rules, with the DFA
		/// of each rule, when each node of the span gets one pack. Else
		/// the item engine parses the span.
		bool regular_span_direct = true;
		/// A test mode of regular_span_direct: the item engine also parses
		/// each span of a direct build, and another tree is an error.
		bool regular_span_direct_check = false;
		/// Stop a failed parse at the first position where no item is
		/// alive. The error stays the same. A stream keeps the rest of
		/// its input unread.
		bool stop_at_dead = parse_defaults().stop_at_dead;
		/// A test sets it lower, so a short input reaches the LR(0) compaction.
		size_t lr0_compact_min = DEFAULT_LR0_COMPACT_MIN;
	};
	/// Bundled decode + encode for character-terminal conversion.
	template <typename C2, typename T2>
	struct terminal_codec {
		/// Decode input chars -> terminals.  Called by parser::input::tcur().
		/// May consume 0..N input bytes, emit 0..N terminals.
		using decode_fn = std::function<std::vector<T2>(
			typename parser<C2,T2>::input&)>;

		/// Encode terminals → input chars.
		using encode_fn = std::function<std::basic_string<C2>(
			const std::vector<T2>&)>;

		decode_fn decode = {};
		encode_fn encode = {};
	};

	/// Parser options for its constructor
	struct options {
		/// Applying binarization to ensure every forest node
		/// has atmost 2 or less children nodes
		bool binarize = DEFAULT_BINARIZE;
		/// Build forest incrementally as soon any
		/// item is completed
		bool incr_gen_forest = DEFAULT_INCR_GEN_FOREST;
		/// Bundled decode + encode for character-terminal conversion.
		terminal_codec<C,T> codec;

		/// Default parse options for parse call.
		/// Default per-parse options for this parser. The parse(...)
		/// overloads that take a parse_options use it for that one parse
		/// and restore this default afterwards.
		parse_options parse_opts = {};

		/// Parent nonterminal id, child nonterminal id. The parent
		/// advancing past a registered child grows the grammar; the
		/// parent's own completion later confirms exactly the spans it
		/// grew. A pair whose parent equals its child is dropped
		/// wherever this option is consumed (the constructor,
		/// set_dynamic_grow). Empty disables the hook.
		std::set<std::pair<size_t, size_t>> dynamic_grow_nts = {};

		/// Fired when a parent in dynamic_grow_nts advances to a
		/// strictly greater input position after consuming a registered
		/// child. Args: the input, the child id, and the child span
		/// [from, to).
		using dynamic_grow_fn =
			std::function<void(input&, size_t, size_t, size_t)>;
		/// Called for progress past a child of any pair in
		/// dynamic_grow_nts. Unset (default) disables the hook.
		dynamic_grow_fn on_dynamic_grow = {};
	};

	/// Result of the parse call.
	/// The shape steps of a parse result, for a tree with no result, as a
	/// built tree. A non null @p rep gets one measure scope for each step.
	static tref shape(tref t, const shaping_options& opts,
		const symbol_type& amb = {},
		idni::diagnostics::report* rep = nullptr);
	struct result {
		using label = idni::parser_strings::label;
		/// True if the parse was successful
		const bool found;
		/// Contains error information if the parse was unsuccessful
		const error parse_error;
		/// Tree shaping options of the grammar. A result holds its parser,
		/// so a reference is safe, and a copy for each parse is costly.
		const shaping_options& shaping;
		/// Whether parse recorded timed scopes. Copied at construction
		/// from parse_options because `parser::po` may be overwritten by
		/// a subsequent parse before the result is consumed lazily.
		const bool measure_scopes;
		/// Whether parse recorded counters and RSS metrics. Same
		/// lifetime rationale as measure_scopes.
		const bool measure_counters;
		[[nodiscard]] idni::diagnostics::report& report() & {
			return diag_report;
		}
		[[nodiscard]] const idni::diagnostics::report& report() const& {
			return diag_report;
		}
		[[nodiscard]] idni::diagnostics::report&& report() && {
			return std::move(diag_report);
		}

		[[nodiscard]] bool has_error() const {
			return diag_report.has_error();
		}

		result(parser& p, std::unique_ptr<input> in_,
			tref f, bool found, error err);
		result(parser& p, std::unique_ptr<input> in_,
			std::unique_ptr<pforest> f, bool found, error err);

		/// FOREST APIs

		/// Returns the parsed forest. In bintree mode this reconstructs a
		/// forest lazily; use bintree APIs to avoid that reconstruction.
		pforest* get_forest() const;

		/// `psptree` APIs. These are the original
		/// forest-backed tree APIs and may reconstruct the forest when the
		/// result was produced in bintree mode.
		psptree get_trimmed_forest_tree(const pnode& n) const;
		psptree get_trimmed_forest_tree(const pnode& n,
			const shaping_options& opts) const;
		psptree inline_forest_tree_nodes(const psptree& t,
			psptree& parent) const;
		psptree inline_forest_tree_nodes(const psptree& t,
			psptree& parent, const shaping_options& opts) const;
		psptree inline_forest_tree_paths(const psptree& t) const;
		psptree inline_forest_tree_paths(const psptree& t,
			const shaping_options& opts) const;
		psptree inline_forest_tree(psptree& t) const;
		psptree inline_forest_tree(psptree& t,
			const shaping_options opts) const;
		psptree trim_forest_tree_child_terminals(const psptree& t) const;
		psptree trim_forest_tree_child_terminals(const psptree& t,
			const shaping_options& opts) const;
		psptree get_shaped_forest_tree() const;
		psptree get_shaped_forest_tree(const shaping_options opts) const;
		psptree get_shaped_forest_tree(const pnode& n) const;
		psptree get_shaped_forest_tree(const pnode& n,
			const shaping_options opts) const;
		psptree get_forest_tree();
		psptree get_forest_tree(const pnode& n);

		/// Legacy names for forest-tree (`psptree`) APIs.
		psptree get_trimmed_tree(const pnode& n) const;
		psptree get_trimmed_tree(const pnode& n,
			const shaping_options opts) const;
		psptree inline_tree_nodes(const psptree& t, psptree& parent)
			const;
		psptree inline_tree_nodes(const psptree& t, psptree& parent,
			const shaping_options opts) const;
		psptree inline_tree_paths(const psptree& t) const;
		psptree inline_tree_paths(const psptree& t,
			const shaping_options opts) const;
		psptree inline_tree(psptree& t) const;
		psptree inline_tree(psptree& t,
			const shaping_options opts) const;
		psptree trim_children_terminals(const psptree& t) const;
		psptree trim_children_terminals(const psptree& t,
			const shaping_options opts) const;
		psptree get_shaped_tree() const;
		psptree get_shaped_tree(const shaping_options opts) const;
		psptree get_shaped_tree(const pnode& n) const;
		psptree get_shaped_tree(const pnode& n,
			const shaping_options opts) const;
		psptree get_tree();
		psptree get_tree(const pnode& n);

		/// BINTREE APIs

		/// aka `tref` APIs. These are native in bintree mode and
		/// derive a bintree from the forest when the result was produced in
		/// forest mode.
		tref get_trimmed_bintree(tref ref) const;
		static tref get_trimmed_bintree(tref ref,
			const shaping_options& opts);
		tref inline_bintree_nodes(tref t) const;
		tref inline_bintree_nodes(tref t, const shaping_options& opts) const;
		static tref inline_bintree_nodes(tref t,
			const shaping_options& opts, const lit<C, T>& amb);
		tref inline_bintree_paths(tref t) const;
		static tref inline_bintree_paths(tref t,
			const shaping_options& opts);
		tref inline_bintree(tref t) const;
		tref inline_bintree(tref t, const shaping_options& opts) const;
		tref trim_bintree_child_terminals(tref ref) const;
		static tref trim_bintree_child_terminals(tref ref,
			const shaping_options& opts);
		tref get_shaped_bintree();
		tref get_shaped_bintree(const shaping_options& opts);
		tref get_shaped_bintree(tref t);
		tref get_shaped_bintree(tref t, const shaping_options& opts);
		tref get_bintree();
		/// Returns the bintree rooted at pnode n. In bintree mode this
		/// searches froot directly and preserves an __AMB__ wrapper when n
		/// is ambiguous; it does not reconstruct the forest.
		tref get_bintree(const pnode& n);

		/// Legacy names for bintree (`tref`) APIs.
		tref get_trimmed_tree2(tref ref) const;
		tref get_trimmed_tree2(tref ref, const shaping_options& opts) const;
		tref inline_tree_nodes2(tref t) const;
		tref inline_tree_nodes2(tref t, const shaping_options& opts) const;
		tref inline_tree_paths2(tref t) const;
		tref inline_tree_paths2(tref t, const shaping_options& opts) const;
		tref inline_tree2(tref t) const;
		tref inline_tree2(tref t, const shaping_options& opts) const;
		tref trim_children_terminals2(tref ref) const;
		tref trim_children_terminals2(tref ref,
			const shaping_options& opts) const;
		tref get_shaped_tree2();
		tref get_shaped_tree2(const shaping_options& opts);
		tref get_shaped_tree2(tref t);
		tref get_shaped_tree2(tref t, const shaping_options& opts);
		tref get_tree2();
		tref get_tree2(const pnode& n);
		/// The tree that get_tree2(n) gives for each n of @p ns. A node
		/// with no tree has no entry. A bintree is walked once.
		std::unordered_map<pnode, tref> get_trees2(
			const std::unordered_set<pnode>& ns);

		/// Is input good = stream is good or mmap is opened
		bool good() const;
		/// Returns the input as a string (input's char type, ie. C)
		std::basic_string<C> get_input();
		/// Read terminals from input (input's terminal type, ie. T)
		terminal_string<T> get_terminals() const;
		/// Read terminals from input according to the position span of
		/// a provided node
		terminal_string<T> get_terminals(const pnode& n) const;
		/// Reads terminals of a node and converts them to int
		/// if the conversion fails or the int is out of range
		/// returns no value
		std::optional<int_t> get_terminals_to_int(const pnode& n) const;

		/// Returns true if the parse foreest is ambiguous (contains >1 tree)
		bool is_ambiguous() const;
		/// Returns true if the parse forest is not ambiguous (contains 1 tree)
		bool has_single_parse_tree() const;
		/// Returns ambiguous nodes
		std::set<std::pair<pnode, pnodes_set>> ambiguous_nodes() const;
		/// The ambiguous nodes and their alternatives in the order of
		/// pnode::content_less, which is the same in each process.
		std::vector<std::pair<pnode, std::vector<pnodes>>>
			sorted_ambiguous_nodes() const;
		/// Number of distinct parse trees, the count the text prints as
		/// "# n trees:". One when the parse is unambiguous.
		size_t count_trees() const;
		/// Prints ambiguous nodes.
		std::ostream& print_ambiguous_nodes(std::ostream& os) const;

		using node_edge       = std::pair<pnode, pnode>;
		using edges           = std::vector<typename pforest::edge>;
		using nodes_and_edges = std::pair<std::vector<node_type>, edges>;
		/// Returns all nodes and edges of the forest
		nodes_and_edges get_nodes_and_edges() const;

		/// Removes EBNF and binarize transformation prefixes
		bool inline_grammar_transformations(pgraph& g);
		// removes all prefixed symbols from the graph everywhere
		// by replacing them with their immediate children nodes
		bool inline_prefixed_nodes(pgraph& g,
			const std::basic_string<C>& prefix);
		// removes all nodes with the given nt from the graph everywhere
		bool inline_nodes(pgraph& g,
				  const std::set<size_t>& nts_to_inline);
		// private members are accessible by parser
		friend parser;
		const lit<C, T>& ambiguity_literal() const;
	private:
		/// Bintree-mode helper used by ambiguous_nodes() when the
		/// result holds a bintree (froot != 0).
		std::set<std::pair<pnode, pnodes_set>>
			ambiguous_nodes_from_bintree() const;
		/// Forest-mode helper used by ambiguous_nodes() when the
		/// result holds a built forest (f != null).
		std::set<std::pair<pnode, pnodes_set>>
			ambiguous_nodes_from_forest() const;
		/// Metrics and diagnostics from the parse. Mutable so that
		/// lazy operations on a const @ref result (e.g. @ref get_forest)
		/// can still record timing scopes.
		mutable idni::diagnostics::report diag_report;
		parser& p;
		// input moved here from the parse call
		std::unique_ptr<input> in_ = 0;
		// In bintree mode, the parse stores the tref root here.
		// In forest mode this is 0 (the forest is built eagerly).
		htref froot = 0;
		// The parsed forest. In forest mode it is populated by parse().
		// In bintree mode it is null until get_forest() lazily builds it
		// from `froot`. `mutable` so lazy build stays inside const
		// get_forest().
		mutable std::unique_ptr<pforest> f = 0;
		/// The bintree of the forest root, built at the first get_bintree()
		/// in forest mode. A shaped tree reads it again.
		htref forest_tree = 0;
		/// The nodes that the last inline_nodes() call reads. Set only
		/// in a measure-counters build.
		size_t inline_scan_steps = 0;
		/// Filters nonterminals by prefixes
		std::set<size_t> get_nts_by_prefixes(
			const std::set<std::basic_string<C>>& prefixes) const;
		/// The nonterminals that inline_grammar_transformations() inlines
		std::set<size_t> grammar_transformation_nts() const;
		/// The tree of n from the first graph of the forest, with the
		/// nodes of @p inline_nts inlined
		tref get_forest_bintree(const pnode& n,
			const std::set<size_t>& inline_nts);
		// if ambiguous, this is __AMB__ node lit used in a shaped tree
		lit<C, T> amb_node{};
		/// The options that the build applied in full, or null. Then
		/// the built tree is already shaped with them.
		const shaping_options* shaped_by = nullptr;
		tref shape_tree2_impl(tref t, const shaping_options& opts);
	};

	// constructor
	parser(grammar<C, T>& g, options o = {});
	parser(std::shared_ptr<grammar<C, T>> g, options o = {});
	/// The options of @p other stay bound, now to the fields of this parser.
	parser(parser&& other);
	parser(const parser&) = delete;
	parser& operator=(const parser&) = delete;
	virtual ~parser();
	/// Declare the parser options in options() and bind each to its field.
	[[nodiscard]] idni::diagnostics::result<void> bind_options();
	/// Unbind every option that bind_options() bound.
	void unbind_options();

	/// The parse options of a parse call that gives none.
	const parse_options& default_parse_options() const {
		return o.parse_opts;
	}
	// parse call
	result parse(const C* data, size_t size);
	result parse(const C* data, size_t size, parse_options popts);
	/// Parses the terminals @p span from @p start. A lookaround and eof see
	/// @p before and @p after around the span, and none is the edge of the
	/// input. The spans of the tree count from the start of @p span.
	result parse_span(std::vector<T> span, size_t start,
		std::optional<T> before, std::optional<T> after,
		parse_options popts);
	result parse(std::basic_istream<C>& is);
	result parse(std::basic_istream<C>& is, parse_options popts);
	result parse(const std::string& fn);
	result parse(const std::string& fn, parse_options popts);
#ifdef _WIN32
	result parse(const std::wstring& fn);
	result parse(const std::wstring& fn, parse_options popts);
#else
	result parse(int filedescriptor);
	result parse(int filedescriptor, parse_options popts);
#endif
	/// Where regular_match() stops.
	enum class regular_stop {
		/// a match up to the end of the input only
		whole_input,
		/// the shortest match
		first_end,
	};
	/// The result of regular_match().
	struct regular_match_result {
		/// False when the rule has no DFA match: the caller parses.
		bool scanned = false;
		/// The terminal position where the match ends, none for no match.
		std::optional<size_t> end = {};
	};
	/// Walks the DFA of @p nt on @p in from @p start, with no parse. @p from is
	/// as in grammar::regular(). No DFA match with regular-scan off, a grown
	/// grammar, a class, regular-except, no regular form, or a used complement.
	regular_match_result regular_match(input& in, size_t nt, size_t start,
		regular_stop stop, const lit<C, T>& from);
	/// True when the whole input parses from popts.start, with no tree and no
	/// error. A regular start rule runs its DFA. Each other start runs a parse
	/// with recognize_only.
	bool matches(const C* data, size_t size, parse_options popts);
	grammar<C, T>& get_grammar() { return g; }
	const grammar<C, T>& get_grammar() const { return g; }
	/// True when the last parse gave the nonterminal @p nt a DFA scan.
	/// A failed parse replays its error without the scan.
	bool regular_scans(size_t nt) const { return regular_leaf(nt); }
	/**
	 * Sets the dynamic grow hook (options::on_dynamic_grow and
	 * options::dynamic_grow_nts) on a parser already constructed, such
	 * as a generated singleton whose options are built at construction.
	 * Call this between parses. Returns false and changes nothing if any
	 * pair has an equal parent and child.
	 */
	bool set_dynamic_grow(typename options::dynamic_grow_fn fn,
		std::set<std::pair<size_t, size_t>> nts)
	{
		if (!dynamic_grow_nts_valid(nts)) return false;
		o.on_dynamic_grow = fn;
		o.dynamic_grow_nts = std::move(nts);
		std::set<size_t> children;
		for (const auto& [p, c] : o.dynamic_grow_nts)
			children.insert(c);
		if (!children.empty()) g.exclude_from_char_classes(children);
		return true;
	}
	// the move constructor lists every data member: a new member goes there
	bool debug = false;
	template <typename, typename> friend struct lr0_recognizer;
	std::pair<size_t, size_t> debug_at = { DEBUG_POS_FROM, DEBUG_POS_TO };
private:
	/// Moves @p other, whose options @p repo held, and binds them here.
	parser(parser&& other, options_repository* repo);
	/// Unbind the options and give the repository that held them.
	options_repository* release_options();
	[[nodiscard]] idni::diagnostics::result<void> bind_to(
		options_repository& repo);
	/// True unless some pair has an equal parent and child. Such a pair
	/// would confirm on the child's own completion, confirming every
	/// prefix: exactly the defect dynamic_grow_nts's split design removes.
	static bool dynamic_grow_nts_valid(
		const std::set<std::pair<size_t, size_t>>& nts)
	{
		for (const auto& [p, c] : nts) if (p == c) return false;
		return true;
	}
	using container_t    = ankerl::unordered_dense::set<item, item_hash>;
	using container_iter = typename container_t::iterator;
public:
	/// The items that gc counts as live. Valid in on_recognition_end.
	size_t live_item_count() const { return live_items.size(); }
	/// True when a closed set keeps only its completed items. Valid in
	/// on_recognition_end.
	bool packs_chart() const { return pack_chart_; }
	/// The items of chart set @p n. Valid in on_recognition_end.
	std::vector<item> chart_set(size_t n) const;
	std::ostream& print(std::ostream& os, const item& i) const;
	std::ostream& print(std::ostream& os, const container_t& c,
		bool only_completed = false) const;
	std::ostream& print_data(std::ostream& os) const;
	std::ostream& print_S(std::ostream& os, bool only_completed=false)const;
	friend std::ostream& operator<<(std::ostream& os, const error& err) {
		return os << err.to_str(error::info_lvl::INFO_BASIC);
	}
	/// Streams the full diagnostics report (scopes, counters, errors,
	/// infos). For error-only output use res.parse_error.to_str(...).
	friend std::ostream& operator<<(std::ostream& os, const result& res) {
		return os << res.report();
	}
private:
	mutable idni::diagnostics::report report_;
	MC(mutable counters cnt;)
	/// Owns the grammar when the parser was constructed with one.
	std::shared_ptr<grammar<C, T>> owned_grammar_;
	grammar<C, T>& g;
	options o;
	parse_options po; /// current parse options
	std::unique_ptr<input> in_ = 0;
	void prepare();
	bool found(size_t start = SIZE_MAX);
	error get_error();
	/// The rules that the start reaches outside a negated conjunct.
	std::set<size_t> positive_rules() const;
	/// The facts that tell a positive item from an item of a negated
	/// conjunct. The error report builds them after a rejection only.
	struct positive_support {
		size_t start = SIZE_MAX;
		/// positive_rules(), and the rules of them that a negated
		/// conjunct reaches too
		std::set<size_t> rules, shared;
		/// for each set, the shared rules that a supported item waits for
		std::map<size_t, std::set<size_t>> waits;
	};
	positive_support support_facts() const;
	/// Whether a chain of positive parents reaches x.
	bool supported(const item& x, positive_support& s);
	const std::set<size_t>& supported_waits(size_t k, positive_support& s);
	/// Whether a supported item reaches S[j].
	bool positive_reach(size_t j, positive_support& s);
	/// The last set with an item, or SIZE_MAX.
	size_t last_set();
	/// The last set that a supported item reaches, or the read position.
	size_t error_set();
	/// Only a negated conjunct reaches the last set.
	bool negation_tail();
	/// A completed item of a negated span.
	bool negation_item(const item& t) const;
	/// Whether conjunct c of p ends over the span from f to i.
	bool conjunct_ended(size_t p, size_t c, size_t f, size_t i);
	/// A negated span of the last set starts before the error window, or the
	/// last set has a negated span and an item of a negated rule starts there.
	bool negation_before_window();
	/// Adds rule h and each rule that it reaches to seen.
	void reach_rules(size_t h, std::set<size_t>& seen);
	/// The parse itself predicts rule r at set k, also when no item does.
	bool starts_parse(size_t r, size_t k) const;
	/// Each prediction that leads to x comes from a negated conjunct.
	bool negation_only(const item& x);
	/// A dense set allocates in its noexcept move, so the chart grows by
	/// copy and never moves a row.
	void ensure_chart_rows(size_t rows);
	/// Replaces the indexes that an exception left without buckets.
	void reset_indexes();
	bool indexes_corrupt_ = false;
	/// Marks the indexes as corrupt when an exception ends its scope.
	struct unwind_mark {
		parser& p;
		const int pending = std::uncaught_exceptions();
		~unwind_mark() {
			if (std::uncaught_exceptions() <= pending) return;
			p.indexes_corrupt_ = true;
			p.direct_ = false;
			p.po = p.o.parse_opts;
		}
	};
	std::vector<container_t> S;
	/// the completed items of each closed set, by head and start, when
	/// pack_chart_ drops the other items of a closed set
	std::vector<std::vector<item>> packed_;
	/// True when no reader of this run needs the incomplete items of a
	/// closed set. The error report and binarization read them.
	bool pack_chart_ = false;
	/// reused across fixpoint iterations so the item snapshot allocates once
	std::vector<item> snapshot_ = {};
	/// indices into S[n] of the completed empty-span items the position
	/// loop in _parse revisits every round
	std::vector<size_t> revisit_ = {};
	/// Bumped whenever an Earley set loses an item or the grammar or a
	/// dynamic span annotation changes; see the position loop in _parse.
	size_t reprocess_epoch_ = 0;
	/// The value of a conjunction group on its span.
	enum class conj_value : uint8_t { unknown, yes, no };
	/// The completed conjuncts of one production over one span that ends
	/// at the current position, and the value of the span.
	struct conj_group {
		std::vector<item> items;
		conj_value value = conj_value::unknown;
	};
	/// production and start -> its group at the current position
	ankerl::unordered_dense::map<std::pair<size_t, size_t>, conj_group>
		groups_;
	/// head and start of each nonterminal completed at the current position
	ankerl::unordered_dense::set<std::pair<size_t, size_t>> done_nts_;
	/// probe rule of a suffix test -> the largest start of its match that
	/// ends at the current position
	ankerl::unordered_dense::map<size_t, size_t> suffix_max_;
	/// True when the suffix test w holds on [from, pos_]. False also when
	/// the probe of w at from is still open.
	bool suffix_hit(size_t w, size_t from) const {
		auto it = suffix_max_.find(w);
		return it != suffix_max_.end() && it->second >= from;
	}
	/// The value of the suffix test t of the conjunct of p on [from, pos_].
	conj_value suffix_value(const typename grammar<C, T>::suffix_test& t,
		size_t from) const;
	/// For each suffix test of g, true after a parent conjunct of it gets
	/// into the chart. The old body reads its free head from that start to
	/// the end of the input, so the probes start there.
	std::vector<bool> suffix_open_;
	bool suffix_any_open_ = false;
	/// The position after the last invalid terminal, which R does not cross
	size_t suffix_floor_ = 0;
	void open_suffix(const item& x);
	void reset_suffixes();
	/// Calls seed with each probe rule that starts at n. The reach moves
	/// past n when next is true and a test is open.
	template <typename Seed>
	void seed_suffixes(size_t n, bool next, size_t& reach, Seed&& seed);
	/// Records the completion of nt over [from, pos_].
	void note_done(size_t nt, size_t from);
	/// production, conjunct and start of each prefix test whose body
	/// matched a prefix of the span, at this or an earlier position
	ankerl::unordered_dense::set<std::pair<std::uint64_t, std::uint64_t>>
		negation_hits_;
	// 64 bits, so that the key is unique also with a 32-bit size_t
	static std::pair<std::uint64_t, std::uint64_t> hit_key(size_t p,
		size_t c, size_t from)
	{
		return { std::uint64_t(p) << 16 | c, from };
	}
	/// the nonterminals, and the production and conjunct of each
	/// conjunct, that can still match the span the solver decides
	std::vector<bool> possible_nt_;
	/// The nonterminals of possible_nt_, in the order of their marks.
	std::vector<size_t> possible_list_;
	ankerl::unordered_dense::set<std::pair<size_t, size_t>> possible_conj_;
	/// completed conjuncts that a scan ends at the next position
	container_t parked_next_;
	/// The largest chart row that got an item in this run. A regular scan
	/// fills a far row, so the next row alone does not show a live chart.
	size_t chart_reach_ = 0;
	/// The start of each recent DFA scan and the last position where the
	/// item engine has a live item inside it, merged when they overlap.
	std::vector<std::pair<size_t, size_t>> scan_spans_;
	void note_scan_span(size_t from, size_t steps, bool ended);
	/// The first set of the error window: a failed parse replays the sets
	/// before it as the first run did, and the window with the full chart.
	size_t error_window_ = 0;
	size_t error_window_of(size_t reach) const;
	/// The replay reached the window, and no scan before it read into it.
	bool window_entered_ = false, window_missed_ = false;
	/// The first sets that join any conjunct, for the grammar changes
	/// live_first_changes_. Each parser has its own table, so a parse only
	/// reads the table of a shared grammar.
	typename grammar<C, T>::first_set_table live_first_sets_ = {};
	size_t live_first_changes_ = SIZE_MAX;
	/// The run reads live_first_sets_ in place of the sets of the grammar.
	bool use_live_first_ = false;
	const typename grammar<C, T>::first_set_table& first_sets() const {
		return use_live_first_ ? live_first_sets_ : g.first_sets_;
	}
	/// The last set with an item of the recognizer with LR(0) states.
	size_t lr0_reach_ = 0;
	/// The replay counts its items in the window when the parse measures.
	bool count_replay_ = false;
	/// The item engine of a replay from the window reads the waiters of an
	/// origin before seed_end_ from the rejected recognizer, once.
	size_t seed_end_ = 0;
	std::vector<bool> seeded_;
	void seed_waiters(size_t d);
	/// the current position
	size_t pos_ = 0;
	/// the character at the current position, and whether the input ends
	T pos_ch_ = 0;
	bool pos_at_end_ = false;
	/// the character before the current position
	T pos_prev_ = 0;
	/// lookaround nullables decided at empty_memo_pos_
	mutable std::map<size_t, bool> empty_memo_;
	mutable size_t empty_memo_pos_ = SIZE_MAX;
	/// a span whose groups no order decides
	struct span_cycle {
		bool hit = false;
		size_t from = 0, to = 0;
		std::string names;
	};
	span_cycle cycle_;
	/// The run makes the chart of the error report of a rejected parse.
	bool error_replay_ = false;
		///mapping from to position of end in S for items
	ankerl::unordered_dense::map<size_t,
		ankerl::unordered_dense::set<size_t>> fromS;
	/// true iff fromS writes are needed this parse (enable_gc || any_conj)
	bool need_fromS = false;
	/// One item waiting for a nonterminal at a position. The nonterminal
	/// id sits beside the item so one position vector holds every symbol.
	struct wait_entry {
		uint32_t nt;
		item it;
	};
	static_assert(sizeof(wait_entry) == 20, "wait_entry must stay 20 bytes");
	/// Sentinel dot of a tombstoned entry. Erasing marks the entry dead
	/// instead of moving it, so complete_memo stays valid. The entry keeps
	/// its nonterminal, so a closed position stays sorted.
	static constexpr uint16_t dead_wait = static_cast<uint16_t>(-1);
	static bool dead(const wait_entry& e) { return e.it.dot == dead_wait; }
	/// items that wait for a nonterminal, grouped by position. A closed
	/// position holds its items sorted by nonterminal, with exact capacity.
	std::vector<std::vector<wait_entry>> cache;
	/// indexes into cache[pos_] for each nonterminal id, so a completion
	/// at the open position reads only the waiters of its own head
	std::vector<std::vector<uint32_t>> open_nt_;
	/// the nonterminal ids with indexes in open_nt_
	std::vector<uint32_t> open_nts_;
	/// the items of cache at the current position, the only position a
	/// wait enters at; the literal at the dot of an item is the
	/// nonterminal it waits for, so the item alone keys its entry
	container_t waiting_;
	void cache_insert(size_t nt, size_t pos, const item& i);
	void cache_erase(size_t nt, size_t pos, const item& i);
	/// Moves the waiters of the closed position @p n into one vector of
	/// exact size, sorted by nonterminal.
	void close_waiters(size_t n);
	void clear_open_waiters();
	/// The index range of the waiters for @p nt in a closed position.
	static std::pair<size_t, size_t> waiters_of(
		const std::vector<wait_entry>& v, size_t nt);

	/// gc: a rule key is the head nonterminal id and the start position
	using rule_key = std::pair<size_t, size_t>;
	/// gc: the items of each rule that can still advance or still complete
	/// a waiting item. A rule with none left frees its waiting items.
	ankerl::unordered_dense::map<rule_key, size_t> live_count;
	container_t live_items;
	/// rules whose count fell to zero, checked at the end of a position
	std::vector<rule_key> dead_rules;
	/// items ready for collection
	container_t gcready;
	/// The tree builders scan these indexes by (nt, position) in their hot
	/// loops; a cache-line start fixes their offset as other members change.
	using cc_index_t = ankerl::unordered_dense::map<
		std::pair<size_t, size_t>, std::vector<item>>;
	struct cc_index_align_probe { alignas(64) cc_index_t v; };
	static_assert(alignof(cc_index_align_probe) == 64,
		"the chart index must start on a cache line");
	alignas(64) cc_index_t sorted_citem, rsorted_citem;
	/// The tree builders read the index with this, because operator[]
	/// adds an empty entry for each missing key.
	static const std::vector<item>& citems(const cc_index_t& index,
		size_t nt, size_t pos)
	{
		static const std::vector<item> none;
		auto it = index.find({ nt, pos });
		return it == index.end() ? none : it->second;
	}
	struct set_less {
		// with `using namespace std` before this header, `i.set <` reads
		// as std::set<
		bool operator()(const item& i, size_t s) const { return (i.set) < s; }
		bool operator()(size_t s, const item& i) const { return s < i.set; }
	};
	/// The items of sorted_citem from `from` that end at `set`. The
	/// preprocess walks the chart by set, so each entry is sorted by set.
	static std::span<const item> citems_to(const cc_index_t& index,
		size_t nt, size_t from, size_t set)
	{
		const auto& v = citems(index, nt, from);
		auto [lo, hi] = std::equal_range(v.begin(), v.end(), set,
			set_less{});
		return { lo, hi };
	}
	/// A debug parse reports the index size after the preprocess and
	/// again after the tree build, so a test sees a build that grows it.
	void report_citem_sizes() {
		report_.info("sorted_citem", {{label::size, sorted_citem.size()}});
		report_.info("rsorted_citem", {{label::size, rsorted_citem.size()}});
	}

	/// child scans read the item indexes instead of S
	bool use_citem_index = false;
	/// The last build_bintree made an __AMB__ node, so its result searches it.
	bool bintree_amb_ = false;
	/// True iff any production in `g` is conjunctive. The conjunction
	/// solver is skipped when this is false.
	bool any_conj = false;
	/// True iff any conjunct in `g` is negated.
	bool any_neg = false;
	/// Per-item memoization for complete(): index into the position wait
	/// vector at the last call. complete() only re-processes entries
	/// [last, current_size) instead of the whole vector. Tombstones keep
	/// the vector from shrinking, so the index stays valid.
	ankerl::unordered_dense::map<item, size_t, item_hash> complete_memo;
	/// One registered child's span, consumed on the way to some item's
	/// own parent in o.dynamic_grow_nts. fired marks that on_dynamic_grow
	/// already ran for this span, so a later propagation step (the entry
	/// is copied forward as-is) does not run it again.
	struct dyn_child_entry { size_t child_nt, from, to; bool fired = false; };
	/// Per-parse: item -> the registered children's spans consumed on
	/// the way to that item, one entry per child completion crossed.
	/// Propagated forward through complete() and scan() as an item's
	/// remaining literals match. on_dynamic_grow fires there, for an
	/// entry whose span the parent has just progressed strictly past;
	/// read again when a parent completes, filtered to entries whose
	/// (parent, child_nt) is a registered pair, to confirm them.
	/// Cleared at the start of each parse.
	ankerl::unordered_dense::map<item, std::vector<dyn_child_entry>,
		item_hash> dyn_child_span;
	/// The children of the grow hook and the rules over them while the
	/// recognizer with LR(0) states reads without it, and whether one of
	/// them completed there, on its own or inside a scanned rule.
	std::set<size_t> grow_children_ = {};
	const std::set<size_t>* grow_rules_ = &grow_children_;
	bool grow_child_completes_ = false;
	/// Nonterminal ids that are a child in some o.dynamic_grow_nts pair.
	/// Left empty when on_dynamic_grow is unset, so a registered pair
	/// with no callback never grows an annotation to fire on. Recomputed
	/// at the start of each parse.
	std::set<size_t> dyn_child_ids;
	/// Used by parse_options::dynamic_ctx when null.
	dynamic_context<C> internal_dynamic_ctx;
	/// Merges incoming into dyn_child_span[j]: an entry whose
	/// (child_nt, from, to) is not already there is appended; a present
	/// one keeps fired once either side has set it. Never drops an
	/// entry another derivation already recorded for j.
	void merge_dyn_child_span(const item& j,
		const std::vector<dyn_child_entry>& incoming)
	{
		++reprocess_epoch_;
		auto it = dyn_child_span.find(j);
		std::vector<dyn_child_entry> merged = it != dyn_child_span.end()
			? it->second : std::vector<dyn_child_entry>{};
		for (const auto& e : incoming) {
			auto mit = std::find_if(merged.begin(), merged.end(),
				[&e](const dyn_child_entry& m) {
					return m.child_nt == e.child_nt &&
						m.from == e.from && m.to == e.to;
				});
			if (mit == merged.end()) merged.push_back(e);
			else mit->fired = mit->fired || e.fired;
		}
		// copy-then-insert: dyn_child_span is a flat hashmap, so this
		// operator[] can reallocate its backing storage; incoming and
		// the old entries are already fully read by this point.
		dyn_child_span[j] = std::move(merged);
	}
	/// Calls o.on_dynamic_grow with g.active_grow_ scoped to
	/// (parent_nt, child_nt), restoring the previous pair after so a
	/// nested firing does not clobber an outer one. A no-op when
	/// on_dynamic_grow is unset, so a registered pair with no callback
	/// never calls an empty std::function.
	void fire_dynamic_grow(size_t parent_nt, size_t child_nt, size_t from,
		size_t to)
	{
		if (!o.on_dynamic_grow) return;
		++reprocess_epoch_;
		auto prev = g.active_grow_;
		g.active_grow_ = { parent_nt, child_nt };
		o.on_dynamic_grow(*in_, child_nt, from, to);
		g.active_grow_ = prev;
	}

	/// binarized temporary intermediate non-terminals
	std::map<std::vector<lit<C, T>>, lit<C, T>> bin_tnt;
	size_t tid; /// id for temporary non-terminals
	/// The repository of the bound options, or null when none is bound.
	options_repository* options_repo_ = nullptr;
	/// The value of the option build-shaping. It sets build_shaping of
	/// the parse options to the shaping of the grammar.
	bool build_grammar_shaping = false;

	// helpers
	// Shared body of the preprocess step in build_bintree() and
	// init_forest(): walks every item in every position calling
	// pre_process(), wrapped in a measured scope. Returns the
	// number of items visited (for the caller's debug printing).
	int do_preprocess();
	/// Keeps only the completed items of the closed set @p n.
	void pack_set(size_t n);
	/// The completed items of the closed set @p set with head @p nt and a
	/// start from @p from_lo to @p from_hi.
	std::span<const item> packed_items(size_t set, size_t nt,
		size_t from_lo, size_t from_hi) const;
	size_t head_of(const item& i) const { return g.G[i.prod].first.n(); }
	/// The items of chart set @p n that this run keeps.
	std::span<const item> chart_items(size_t n) const;
	void release_recognition();
	void release_chart();

#ifdef TAU_PARSER_MEASURE_COUNTERS
	void count(size_t& c, size_t n = 1) {
		if (po.measure_counters) c += n;
	}
	void maks(size_t& peak, size_t v) {
		if (po.measure_counters)
			peak = std::max(peak, v);
	}
	void count_head(std::vector<size_t>& by_head, size_t prod) {
		if (!po.measure_counters) return;
		const size_t h = g.G[prod].first.n();
		if (h >= by_head.size()) by_head.resize(h + 1);
		++by_head[h];
	}
	static constexpr size_t measure_counters_heads = 20;
	void flush_head_counters(idni::diagnostics::report::key name,
		const std::vector<size_t>& by_head);
#endif
	lit<C, T> get_lit(const item& i) const;
	lit<C, T> get_nt(const item& i) const;
	std::basic_string<C> get_fresh_tnt();
	/// The waiter that back_track() takes: the smallest origin, then the
	/// order of item.
	static bool origin_first(const item& a, const item& b) {
		return a.from != b.from ? a.from < b.from : a < b;
	}
	std::vector<item> back_track(const item& obj);
	void gc_count(const item& i);
	void gc_uncount(const item& i);
	void gc_free_dead_rules();
	// parsing
	result _parse();
	bool lr0_applies() const;
	/// The accept of the recognizer with LR(0) states, null when it does
	/// not run. When it gives the tree, lr0_ keeps its chart. Else the
	/// input moves back to its start.
	std::optional<bool> lr0_recognize();
	std::pair<container_iter, bool> add(container_t& t, const item& i);
	bool nullable(const item& i) const;
	/// Parks a completed conjunct until its group is decided, or drops
	/// it when the group failed. False when the item goes into S.
	bool divert(const item& x);
	/// True when the literal matches the empty span at the current
	/// position: it is nullable, or it is a lookahead that holds here.
	bool empty_here(const lit<C, T>& l) const;
	bool empty_here(const lit<C, T>& l,
		const std::map<size_t, bool>* lookaround_work) const;
	/// True when an enabled production of the lookaround nullable n
	/// matches the empty span at the current position.
	bool lookaround_empty_here(size_t n) const;
	/// The text of a literal in a report: a lookaround shows its form.
	std::string lit_text(const lit<C, T>& l) const;
	/// The expected literal of a report: a lookaround in words.
	std::string lit_words(const lit<C, T>& l) const;
	/// True when each conjunct of the production matches the empty span
	/// at the current position, or does not match it when negated.
	bool conjuncts_empty_here(size_t p) const;
	bool conjuncts_empty_here(size_t p,
		const std::map<size_t, bool>* lookaround_work,
		const std::vector<size_t>* comp = nullptr) const;
	/// Decides the groups of the highest start with an undecided group.
	/// An accepted group goes to @p t, so the closure runs before the
	/// next decision. A span that stays undecided is a cycle.
	void decide_spans(container_t& t);
	/// @p possible_at fills the possible sets of a start. @p accept and
	/// @p reject take the conjuncts of a decided group.
	template <typename Possible, typename Accept, typename Reject>
	void decide_spans(Possible&& possible_at, Accept&& accept,
		Reject&& reject);
	/// The nonterminals and the conjuncts that can still match the span
	/// [from, pos_].
	void possible_sets(size_t from);
	/// @p waiters calls its argument with each waiting item at @p from
	/// and the nonterminal that the item waits for.
	template <typename Waiters>
	void possible_sets(size_t from, Waiters&& waiters);
	bool possible(size_t nt) const;
	/// The value of production @p p over [from, pos_]. @p grp is its
	/// group, or null when it has no completed conjunct.
	conj_value group_value(size_t p, size_t from, const conj_group* grp)
		const;
	/// The names of the undecided heads at @p from that lie on a cycle
	/// through a negation, over the nonterminals that can still match.
	std::string cycle_members(size_t from) const;
	/// Sets the line, the column and the context of the location of
	/// @p err.
	void locate(error& err);
	/// Predict the productions of the nonterminal after the dot of `i`.
	/// A first-character check avoids predictions that cannot match here.
	void predict(const item& i, container_t& t, T ch, bool at_end);
	/// true iff conjunct `c` of production `p`, from literal `from`, may
	/// start with `ch`, or with the end of the input when `at_end`.
	bool first_can_match(size_t p, size_t c, size_t pos, T ch,
		bool at_end, size_t from = 0) const;
	/// True when the lookahead class nt holds at pos, before ch.
	bool look_holds(size_t nt, size_t pos, T ch, bool at_end) const;
	/// A conjunct that can start with a character. A conjunct with a
	/// lookahead first gets the full check at its position.
	struct predict_entry {
		uint32_t prod;
		uint16_t con;
		bool check;
	};
	/// The conjuncts of a nonterminal, keyed by nonterminal and first
	/// character index, whose first set can hold that character.
	ankerl::unordered_dense::map<size_t, std::vector<predict_entry>>
		predictions_by_first;
	/// The entry of predictions_by_first for @p nt and @p ch. The first
	/// call fills it.
	const std::vector<predict_entry>& predict_candidates(size_t nt, T ch);
	/// The DFA scan of this parse, by nonterminal id: the DFA and the leaf
	/// production of each scanned regular nonterminal, or a null DFA.
	struct regular_scan_entry {
		regular::dfa<T>* d = nullptr;
		// The DFA of regular_info::live, the prefixes where the item engine
		// keeps an item. The span comes from it. Null when it is d.
		regular::dfa<T>* live = nullptr;
		size_t prod = 0;
		bool earley = false;
		// the longest end only: 0 when not asked, 1 yes, 2 no
		std::uint8_t longest = 2;
	};
	std::vector<regular_scan_entry> regular_scan_ = {};
	/// The start of the regular test that regular_scan_ reads.
	lit<C, T> regular_start_ = {};
	/// The (nonterminal, position) pairs that the scan ran for.
	ankerl::unordered_dense::set<std::uint64_t> regular_done_ = {};
	/// The DFA walk of regular_match(), with no check of the scan options.
	/// A long lookahead needs its walk also when the scan is off.
	regular_match_result regular_walk(input& in, size_t nt, size_t start,
		regular_stop stop, const lit<C, T>& from) const;
	/// The verdict of each long lookahead of this parse, keyed by
	/// nonterminal and position.
	mutable ankerl::unordered_dense::map<std::uint64_t, bool> long_looks_ = {};
	/// True when the long lookahead nt holds at pos. A rejected lookahead
	/// or a walk with no DFA match sets look_failed_.
	bool long_look_holds(size_t nt, size_t pos) const;
	/// A lookahead of this parse had no valid check, so the parse fails.
	mutable bool look_failed_ = false;
	void regular_scan_init(const lit<C, T>& start_lit);
	/// Drops the shorter ends of a scan that the grammar proves.
	template <typename Ends>
	void keep_longest_end(size_t nt, regular_scan_entry& r, Ends& ends);
	/// Gives the ends of the scan of r from n and the count of its steps, the
	/// same for both engines. span and ended give the steps of the inner items
	/// of the exact item engine, and ended tells that the scan reads the end.
	template <typename Ends>
	size_t regular_ends(const regular_scan_entry& r, size_t n, Ends& ends,
		bool& universal, size_t& span, bool& ended);
	/// Scans a predicted regular nonterminal, false when it has no scan.
	bool regular_predict(const item& i, container_t& t);
	bool regular_leaf(size_t nt) const {
		return nt < regular_scan_.size() && regular_scan_[nt].d;
	}
	/// The parser of the span parses of the build, made on first use.
	std::unique_ptr<parser> span_parser_ = {};
	/// The chart of the recognizer with LR(0) states, which the build
	/// reads in place of S.
	std::unique_ptr<lr0_recognizer<C, T>> lr0_ = {};
	/// The chart of a reject, which the error replay reads before its window.
	std::unique_ptr<lr0_recognizer<C, T>> lr0_reject_ = {};
	/// The LR(0) automaton of a start and the regular scan that it reads,
	/// and the rules over the children of the grow hook.
	struct lr0_kept {
		std::set<size_t> grow_children, grow_rules;
		std::vector<bool> scanned;
		std::unique_ptr<lr0_automaton<C, T>> a;
	};
	/// The automata by the number of the state of the grammar and the start.
	/// A parse makes only the states that it reads, so the next parse
	/// reads them again.
	std::map<std::pair<size_t, size_t>, lr0_kept> lr0_automata_ = {};
	static constexpr size_t most_kept_automata = 8;
	lr0_automaton<C, T>& lr0_automaton_of(size_t start);
	/// The error texts of each literal and each rule name for the grammar
	/// changes error_texts_changes_, so failed parses format each one time.
	std::map<lit<C, T>, std::string> lit_texts_ = {}, nt_texts_ = {};
	size_t error_texts_changes_ = SIZE_MAX;
	/// A span parse keeps all trees of its root, so the root of a helper
	/// gives its children.
	bool span_root_ = false;
	bool span_failed_ = false;
	trefs span_result_ = {};
	/// The position of the span in the input of the parent parse. The
	/// build of a span parse adds it to each span of its tree, so the
	/// parent takes the tree with no move.
	size_t span_offset_ = 0;
	/// The trees of a span parse and the position that they start at.
	struct span_trees_at {
		size_t from = 0;
		trefs trees;
	};
	/// The trees of each span parse of one build, by the nonterminal, the
	/// terminals around the span and the span.
	std::map<std::tuple<size_t, std::optional<T>, std::optional<T>,
		std::vector<T>>, span_trees_at> span_cache_ = {};
	/// The trees of the span of the scanned node n, from a parse with n
	/// as the start. A helper gives the children of its node.
	trefs span_trees(const pnode& n);
	/// How the last call of parse_span_tree made its tree.
	enum class span_build : std::uint8_t { parsed, direct, fallback };
	span_build span_build_ = span_build::parsed;
	/// The emitter builds have their own counter, so a test can see that a
	/// direct span takes the emitter.
	bool span_emitted_ = false;
	/// parse_span with the direct build of the tree when the rules of the
	/// start allow it.
	result parse_span_tree(std::vector<T> span, size_t start,
		std::optional<T> before, std::optional<T> after,
		parse_options popts);
	/// True when the direct build can give each node below the span root
	/// the pack that the item engine gives. The verdict of each root holds
	/// for one grammar state and one start of the regular test.
	bool span_direct_ok(size_t root);
	/// The DFA and the longest-end state of each rule below a direct root.
	std::vector<regular_scan_entry> direct_rules_ = {};
	/// A left-recursive EBNF helper `x => x y` with the base `null` or
	/// `y`. A walk from a start gives the ends of its items at once.
	struct direct_list {
		bool on = false;
		bool null_base = false;
		size_t base = 0, rec = 0;
	};
	std::vector<direct_list> direct_list_ = {};
	/// By root nonterminal: 0 not decided, 1 direct, 2 item engine.
	std::vector<std::uint8_t> direct_ok_ = {};
	size_t direct_changes_ = SIZE_MAX;
	lit<C, T> direct_start_ = {};
	bool direct_longest_ = true;
	std::set<size_t> direct_nodisambig_ = {};
	/// The build of a span takes the packs from direct_packs.
	bool direct_ = false;
	bool direct_failed_ = false;
	/// The steps of a direct build and their limit, so a search that
	/// tries many ends goes back to the item engine.
	size_t direct_steps_ = 0, direct_budget_ = 0;
	static constexpr size_t direct_steps_per_char = 64;
	static constexpr size_t direct_steps_min = 4096;
	/// The ends of the items of each list helper walk, by the helper and
	/// its start.
	struct direct_walk {
		std::vector<size_t> ends;
		/// The index of the end of the last node, so the nested helper
		/// node reads the end before it with no search.
		size_t last = 0;
	};
	ankerl::unordered_dense::map<std::uint64_t, direct_walk>
		direct_walks_ = {};
	/// The buffers of direct_split and direct_child_ends.
	struct direct_choice { size_t first, count, next; };
	std::vector<direct_choice> direct_choices_ = {};
	std::vector<size_t> direct_ends_ = {}, direct_scan_ = {},
		direct_items_ = {};
	/// A direct build tests the source productions of a class one time for
	/// each character, not one time for each node.
	struct direct_class {
		bool derived = false;
		std::vector<size_t> sources;
		mutable ankerl::unordered_dense::map<T, std::pair<size_t, size_t>>
			child = {};
	};
	std::vector<direct_class> direct_classes_ = {};
	/// The class test of a direct build for each class and character below
	/// 128: 0 not tested, 1 the class matches, 2 it does not match.
	std::vector<std::array<std::uint8_t, 128>> direct_cc_ = {};
	bool direct_class_matches(const lit<C, T>& l, T ch);
	/// Appends the ends of the child l from s that fit in [s, b]. The last
	/// child of a split ends at b only.
	void direct_child_ends(const lit<C, T>& l, size_t s, size_t b,
		bool last, std::vector<size_t>& ends);
	/// Appends to pack the split of the conjunct c over [a, b] with the
	/// lowest child ends, as pick_best_pack takes it. Two splits with
	/// equal ends are one pack.
	bool direct_split(const lits<C, T>& c, size_t a, size_t b,
		std::vector<pnode>& pack);
	/// The first-set check of first_can_match for a character that is not
	/// the end of the input, without the position.
	enum class first_fit : uint8_t { no, yes, at_position };
	first_fit first_fit_of(size_t p, size_t c, T ch, size_t from = 0) const;
	/// The first_fit_of the rest of a rule, by production, conjunct, dot
	/// and first character index.
	ankerl::unordered_dense::map<std::uint64_t, first_fit> rest_fits_ = {};
	/// True when the advanced waiter j of a scanned end can go on at the
	/// current position.
	bool end_can_advance(const item& j);
	/// Predict, without lookahead, everything predictable at set `n`,
	/// so an error report lists every alternative the lookahead skipped.
	void predict_all_at(size_t n);
	void scan(const item& i, size_t n, T ch, bool at_end);
	void scan_cc_function(const item& i, size_t n, T ch, bool at_end,
		container_t& t);
	void complete(const item& i, container_t& t);
	/// Confirms every registered child span x's completion grew, once x
	/// is genuinely completed (not a conjunct parked for later
	/// resolution). Called from complete(), never for a negative x.
	void confirm_dynamic_parent(const item& x);
	bool completed(const item& i) const;
	bool negative(const item& i) const;
	/// For each conjunctive production among the completed @p items of
	/// one node, the first positive conjunct in grammar order. Only that
	/// conjunct gives the node its children. The others are checks.
	template <typename R>
	std::map<size_t, size_t> lead_conjuncts(const R& items, size_t nt,
		size_t from, size_t set) const;
	/// False for a conjunct of a production in @p leads that is not its
	/// lead conjunct.
	bool gives_children(const std::map<size_t, size_t>& leads,
		const item& i) const;
	/// returns number of literals for a given item
	size_t n_literals(const item& i) const;
	/// The item with the largest dot of each conjunct of a conjunctive rule
	/// in a set, by its rule, its conjunct and its origin.
	std::map<std::tuple<size_t, size_t, size_t>, item> conj_items(
		size_t set) const;
	void pre_process(const item& i);
	// Init/build forest:
	//   bintree path:  build_bintree returns a tref
	//   forest path: init_forest/build_forest operate on a pforest reference
	tref build_bintree(const lit<C, T>& start_lit, const parse_options& po);
	bool init_forest(pforest& f, const lit<C, T>& start_lit,
						const parse_options& po);
	bool build_forest(pforest& f, const idni::pnode_type<C, T>& root);
	/// Orders node values as pnodes_set orders forest nodes, so both
	/// paths see the packs in one order.
	struct pack_less {
		bool operator()(const std::vector<pnode>& a,
			const std::vector<pnode>& b) const;
	};
	/// The packs of build_bintree hold node values, so it interns no
	/// forest node.
	using value_packs = std::set<std::vector<pnode>, pack_less>;
	template <typename Packs>
	bool binarize_comb(const item&, Packs&);
	template <typename Packs>
	void sbl_chd_forest(const item&, typename Packs::value_type&, size_t,
		Packs&);
	/// Builds the packs of a derived class or inner rule from its source
	/// productions and the character at pos, instead of from the chart.
	template <typename Packs>
	void derived_class_packs(size_t nt, size_t pos, bool ad_allowed,
		Packs& packs) const;
	/// Appends the one pack of the node n in a direct build to out, from
	/// the DFA of the rules in place of the chart. No pack sets
	/// direct_failed_.
	void direct_packs(const pnode& n, std::vector<pnode>& out);
	/// One buffer holds the packs of all open nodes, so a node makes no
	/// vector.
	std::vector<pnode> direct_pool_ = {};
	/// Takes the one pack of derived_class_packs into direct_pool_.
	struct direct_pool_insert {
		std::vector<pnode>& pool;
		void insert(std::initializer_list<pnode> pack) {
			for (const pnode& v : pack) pool.push_back(v);
		}
	};
	/// Drops the packs of direct_pool_ from first on. A pnode has no
	/// assignment, so resize and erase do not apply.
	void direct_pool_drop(size_t first) {
		while (direct_pool_.size() > first) direct_pool_.pop_back();
	}
	/// True for the node of an EBNF helper, which has no node of its own.
	bool is_ebnf_helper(const pnode& n) const;
	/// The decisions of node_shaper for each nonterminal id. A span parser
	/// builds many trees, so the tables stay over its builds while the
	/// grammar and the shaping options that they read stay the same.
	struct shaper_tables {
		shaper_tables(size_t changes, bool shape, const shaping_options& s)
			: changes(changes), shape(shape), opts(s), to_inline(opts) {}
		// the key holds the options that node_to_inline reads
		bool fits(size_t c, bool sh, const shaping_options& s) const {
			return c == changes && sh == shape
				&& s.inline_char_classes == opts.inline_char_classes
				&& s.to_inline == opts.to_inline;
		}
		const size_t changes;
		const bool shape;
		const shaping_options opts;
		inline_table<C, T> to_inline;
		// a second table, because the ids that a parse adds start at
		// runtime_nt_base
		std::vector<int8_t> ebnf_known = {}, ebnf_known_runtime = {};
	};
	// to_inline reads opts of its own object, so the object never moves
	mutable std::unique_ptr<shaper_tables> shaper_tables_ = {};
	shaper_tables& tables_for(bool shape, const shaping_options* s) const;
	/// Each loop that builds the nodes of a build calls the same shaping
	/// rules, so the rules have one copy.
	struct node_shaper {
		node_shaper(const parser& p, const shaping_options* s);
		const parser& p;
		const shaping_options* shaping;
		// a tree path in to_inline is not local to one node
		const bool shape;
		shaper_tables& tables;
		inline_table<C, T>& to_inline;
		const size_t amb_id;
		// a span parse stores each node at its position in the parent
		// input, and its chart keeps the positions in the span
		const size_t offset;
		// each make reuses it, so a node makes no new vector
		trefs made = {};
		bool check_allowed(const pnode& n) const;
		bool listed(const pnode& n) const;
		bool is_ebnf(const pnode& n);
		bool childless(const pnode& n) const;
		bool inlines(const pnode& n);
		bool trims_child(const pnode& parent, const pnode& c) const;
		bool trims_terminals(const pnode& v) const;
		static void without_terminals(trefs& ch);
		tref drop_terminals(tref c);
		tref node_at(const pnode& v, const tref* ch, size_t n) const;
		tref node_at(const pnode& v, const trefs& ch) const {
			return node_at(v, ch.data(), ch.size());
		}
		tref leaf_at(const pnode& v) const { return node_at(v, nullptr, 0); }
		tref make(const pnode& v, const tref* ch, size_t n);
		tref make(const pnode& v, const trefs& ch) {
			return make(v, ch.data(), ch.size());
		}
	};
	struct emit_entry {
		pnode node;
		size_t pack_first, pack_size, next_child;
		// a helper or a node to inline has no node, so kids_owner takes its
		// children. A helper is no tree parent for the trim of its children.
		size_t kids_owner, tree_parent;
		size_t kids_first;
		bool flatten, inl;
	};
	std::vector<emit_entry> emit_stack_ = {};
	trefs emit_kids_ = {};
	/// A direct build has one pack for each node, so it needs no frames.
	tref emit_direct(const pnode& root, node_shaper& sh);
#ifdef DEBUG
	template <typename CharU>
	friend std::ostream& operator<<(std::ostream& os, lit<C, T>& l);
	template <typename CharU>
	friend std::ostream& operator<<(std::ostream& os,
		const std::vector<lit<C, T>>& v);
#endif
};
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

template <typename C, typename T>
bool operator==(const lit<C, T>& l, const prods<C, T>& p);
template <typename C, typename T>
prods<C, T> operator~(const prods<C, T>&);
/// Makes the single literal of @p x a lookahead that the next character
/// matches.
template <typename C, typename T>
prods<C, T> ahead(const prods<C, T>& x);
/// Makes the single literal of @p x a lookahead that the next character
/// does not match. It also holds at the end of the input.
template <typename C, typename T>
prods<C, T> not_ahead(const prods<C, T>& x);
/// Makes the single literal of @p x a lookbehind that the previous
/// character matches.
template <typename C, typename T>
prods<C, T> behind(const prods<C, T>& x);
/// Makes the single literal of @p x a lookbehind that the previous
/// character does not match. It also holds at the start of the input.
template <typename C, typename T>
prods<C, T> not_behind(const prods<C, T>& x);
/// Builds the productions of a generated table @p t. @p ts gives the
/// terminals and @p ns the nonterminals of the table. A table that is not
/// well formed gives no production and an error in @p diag, or on std::cerr.
template <typename C, typename T>
prods<C, T> prods_from_table(const prod_table& t, const std::vector<T>& ts,
	nonterminals<C, T>& ns, idni::diagnostics::report* diag = nullptr);
template <typename C, typename T>
prods<C, T> operator&(const prods<C, T>&, const prods<C, T>&);
/// The same result as x = x & y, with no copy of x. The conjunction of x
/// must have no contradiction, as each result of the operators.
template <typename C, typename T>
prods<C, T>& operator&=(prods<C, T>& x, const prods<C, T>& y);
template <typename C, typename T>
prods<C, T> operator&(const prods<C, T>& x, const T& c);
template <typename C, typename T>
prods<C, T> operator&(const prods<C, T>& x, const T* c);
template <typename C, typename T>
prods<C, T> operator&(const prods<C, T>& x, const std::basic_string<C>& s);
prods<char32_t> operator&(const prods<char32_t>& x,
					const std::basic_string<char>& s);
template <typename C, typename T>
prods<C, T> operator|(const prods<C, T>&, const prods<C, T>&);
template <typename C, typename T>
prods<C, T> operator|(const prods<C, T>& x, const C& c);
template <typename C, typename T>
prods<C, T> operator|(const prods<C, T>& x, const C* s);
template <typename C, typename T>
prods<C, T> operator|(const prods<C, T>& x, const std::basic_string<C>& s);
prods<char32_t> operator|(const prods<char32_t>& x,
	const std::basic_string<char>& s);
template <typename C, typename T>
prods<C, T> operator+(const prods<C, T>& x, const T& c);
template <typename C, typename T>
prods<C, T> operator+(const prods<C, T>& x, const T* s);
template <typename C, typename T>
prods<C, T> operator+(const prods<C, T>& x,const std::basic_string<C>& s);
prods<char32_t> operator+(const prods<char32_t>& x,
	const std::basic_string<char>& s);
prods<char32_t, char32_t> operator+(const prods<char32_t, char32_t>& x,
	const std::string& s);
prods<char32_t, char32_t> operator|(const prods<char32_t, char32_t>& x,
	const std::string& s);
prods<char32_t, char32_t> operator&(const prods<char32_t, char32_t>& x,
	const std::string& s);

#ifdef DEBUG
template<typename C = char, typename T = C>
std::ostream& print_grammar(std::ostream& os, const grammar<C, T>& g);
template<typename C>
std::ostream& print_dictmap(std::ostream& os,
	const std::map<std::basic_string<C>, size_t>& dm);
#endif // DEBUG

/// True when the trim of @p opts drops the node @p n.
template <typename C, typename T>
bool trimmable_node(const typename parser<C, T>::pnode& n,
	const shaping_options& opts);
/// True when the trim of @p opts drops the child @p c of the node @p n.
template <typename C, typename T>
bool trimmable_child(const typename parser<C, T>::pnode& n,
	const typename parser<C, T>::pnode& c, const shaping_options& opts);
/// True when the shaping of @p opts replaces the node @p n with its
/// children.
template <typename C, typename T>
bool node_to_inline(const typename parser<C, T>::pnode& n,
	const shaping_options& opts);

/// The node_to_inline decision for each nonterminal id of one grammar. It
/// asks node_to_inline one time for each id, on the first use of the id.
template <typename C, typename T>
class inline_table {
public:
	explicit inline_table(const shaping_options& o) : opts(o) {}
	bool operator()(const typename parser<C, T>::pnode& n);
private:
	const shaping_options& opts;
	std::vector<int8_t> known;
	// the ids of the names that a parse adds start at runtime_nt_base
	std::vector<int8_t> known_runtime;
};

} // idni namespace

/// Hash specialization for lit
template<typename C, typename T>
struct std::hash<idni::lit<C, T>> {
	size_t operator()(const idni::lit<C,T>& l) const noexcept {
		return static_cast<size_t>(l.hashit());
	}
};

// Hash for pnode
template <typename C, typename T>
struct std::hash<idni::pnode_type<C,T>> {
	size_t operator()(const idni::pnode_type<C,T>& pn) const noexcept {
		return static_cast<size_t>(pn.hash);
	}
};

// template definitions
#include "grammar.tmpl.h"       // for grammar and related
#include "grammar_regular.tmpl.h"
#include "parser_options.h"
#include "utility/tree_options.h"
#include "parser.tmpl.h"        // for parser
#include "parser_lr0.tmpl.h"
#include "parser_tree.tmpl.h" // for parser::tree
#include "parser_result.tmpl.h" // for parser::result
#include "get_shaped_tree2.tmpl.h"
// every generated parser needs idni::default_parser_options() from here,
// which used to arrive only via tgf.h
#include "recoders.h"
#ifndef TAU_PARSER_NO_TGF
#include "format/tgf/tgf.h" // Tau Grammar Format
#endif // TAU_PARSER_NO_TGF

#ifdef DEBUG
#include "utility/devhelpers.h"   // various helpers for converting forest
#endif // DEBUG

namespace idni {
TAU_PARSER_LIB_INLINE prods<char32_t, char32_t> operator+(
	const prods<char32_t, char32_t>& x, const std::string& s);
TAU_PARSER_LIB_INLINE prods<char32_t, char32_t> operator|(
	const prods<char32_t, char32_t>& x, const std::string& s);
TAU_PARSER_LIB_INLINE prods<char32_t, char32_t> operator&(
	const prods<char32_t, char32_t>& x, const std::string& s);
} // idni namespace

#ifdef TAU_PARSER_BUILD_HEADER_ONLY
#include "parser.impl.h"
#endif

// undef local macros
#undef DEFAULT_BINARIZE
#undef DEFAULT_INCR_GEN_FOREST

#ifndef TAU_PARSER_BUILD_HEADER_ONLY
// explicit template instantiations to avoid recompilation
extern template struct idni::grammar<char, char>;
extern template struct idni::grammar<char, char32_t>;
extern template struct idni::grammar<char32_t, char32_t>;
extern template class idni::parser<char, char>;
extern template class idni::parser<char, char32_t>;
extern template class idni::parser<char32_t, char32_t>;
extern template struct idni::lr0_recognizer<char, char>;
extern template struct idni::lr0_recognizer<char, char32_t>;
extern template struct idni::lr0_recognizer<char32_t, char32_t>;
extern template struct idni::prods<char, char>;
extern template struct idni::prods<char, char32_t>;
extern template struct idni::prods<char32_t, char32_t>;
extern template idni::prods<char, char> idni::prods_from_table<char, char>(
	const idni::prod_table&, const std::vector<char>&,
	idni::nonterminals<char, char>&, idni::diagnostics::report*);
extern template idni::prods<char, char32_t>
	idni::prods_from_table<char, char32_t>(const idni::prod_table&,
	const std::vector<char32_t>&, idni::nonterminals<char, char32_t>&,
	idni::diagnostics::report*);
extern template idni::prods<char32_t, char32_t>
	idni::prods_from_table<char32_t, char32_t>(const idni::prod_table&,
	const std::vector<char32_t>&,
	idni::nonterminals<char32_t, char32_t>&, idni::diagnostics::report*);
extern template idni::char_class_fns<char> idni::predefined_char_classes<char,
	char>(const std::vector<std::string>&, idni::nonterminals<char, char>&,
	idni::diagnostics::report*);
extern template idni::char_class_fns<char> idni::predefined_char_classes<char,
	char>(const std::vector<std::string>&,
	const std::map<std::string, std::string>&,
	idni::nonterminals<char, char>&, idni::diagnostics::report*);
extern template idni::char_class_fns<char32_t>
	idni::predefined_char_classes<char, char32_t>(
	const std::vector<std::string>&, idni::nonterminals<char, char32_t>&,
	idni::diagnostics::report*);
extern template idni::char_class_fns<char32_t>
	idni::predefined_char_classes<char, char32_t>(
	const std::vector<std::string>&,
	const std::map<std::string, std::string>&,
	idni::nonterminals<char, char32_t>&, idni::diagnostics::report*);
extern template idni::char_class_fns<char32_t>
	idni::predefined_char_classes<char32_t, char32_t>(
	const std::vector<std::string>&, idni::nonterminals<char32_t, char32_t>&,
	idni::diagnostics::report*);
extern template idni::char_class_fns<char32_t>
	idni::predefined_char_classes<char32_t, char32_t>(
	const std::vector<std::string>&,
	const std::map<std::string, std::string>&,
	idni::nonterminals<char32_t, char32_t>&, idni::diagnostics::report*);
#endif

#endif // __IDNI__PARSER__PARSER_H__
