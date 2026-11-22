// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__GRAMMAR_INSPECTOR_H__
#define __IDNI__PARSER__GRAMMAR_INSPECTOR_H__
#include "parser.h"

namespace idni {

/// Grammar inspector - friend access to grammar's private members.
/// Used by parser_gen
template <typename C, typename T>
struct grammar_inspector {
	grammar_inspector(const grammar<C, T>& g) : g(g) {}
	const grammar<C, T>& g;
	lit<C, T> start() const { return g.start; }
	nonterminals<C, T>& nts() const { return g.nts; }
	const std::vector<std::pair<lit<C, T>,
		std::vector<lits<C, T>>>>& G() const { return g.G; }
	const char_class_fns<T>& cc_fns() const { return g.cc_fns; }
	const std::map<size_t, size_t>& grdm() const { return g.grdm; }
	const std::vector<std::string>& guards() const { return g.guards; }
	/// Production indices of the derived class `A => ch` productions.
	const std::set<size_t>& cc_char_prod_ids() const
		{ return g.cc_char_prod_ids_; }
	/// Production indices of the internal DFA leaf rules.
	const std::set<size_t>& regular_leaf_prod_ids() const
		{ return g.regular_leaf_prod_ids_; }
	/// Production indices of the rules that the prefix tests make.
	const std::set<size_t>& prefix_rule_prod_ids() const
		{ return g.prefix_rule_prods_; }
	/// The repository the options are bound to, null when unbound.
	const options_repository* options_repo() const
		{ return g.options_repo_; }
	/// True when the grammar keeps a regular analysis.
	bool has_regular() const { return !g.regular_.empty(); }
	/// Gives the long lookahead @p n the argument @p r with no load check.
	/// A test uses it to reach a walk with no DFA match.
	static void set_long_lookahead_argument(grammar<C, T>& g, size_t n,
		size_t r) { g.long_lookaheads_[n] = r; }
	/// The set of the class @p nt in the regular scan. With @p walk, the
	/// set of a test of each code point, the reference of a test.
	regular::char_set class_chars(size_t nt, bool walk,
		size_t* tests = nullptr) const
	{
		std::map<size_t, regular::char_set> sets;
		size_t n = 0;
		regular::char_set s = g.class_chars(nt, sets, n, walk);
		if (tests) *tests = n;
		return s;
	}
	/// The predicate trees of the lookahead and derived classes.
	const std::map<size_t, cc_expr<T>>& class_exprs() const
		{ return g.class_exprs_; }
	/// The rules that a derived class reads and that are no class.
	const std::set<size_t>& cc_inner_nts() const { return g.cc_inner_nts_; }
	/// Gives the class @p nt the predicate tree @p e, so a test can fold
	/// a tree of its own.
	static void set_class_expr(grammar<C, T>& g, size_t nt, cc_expr<T> e)
		{ g.class_exprs_[nt] = std::move(e); }
};

} // namespace idni

#endif // __IDNI__PARSER__GRAMMAR_INSPECTOR_H__
