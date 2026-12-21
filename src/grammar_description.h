// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__GRAMMAR_DESCRIPTION_H__
#define __IDNI__PARSER__GRAMMAR_DESCRIPTION_H__

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace idni {

template <typename C, typename T>
struct lit;
template <typename C, typename T>
struct lits;

template <typename C, typename T>
struct rule_alternative;

/// One element of an alternative, in the form of the TGF text. The
/// lowering into helper rules does not show here.
template <typename C, typename T>
struct rule_element {
	enum class form : uint8_t {
		symbol, terminal, group, optional, repeat, lookahead, negation };
	form f = form::symbol;
	/// A symbol that `factor :name` made
	bool label = false;
	/// The least count of a repeat: 1 for `X+` and `{ }`, 0 for `X*`
	uint8_t min = 0;
	/// A symbol: its nonterminal, or the null literal
	lit<C, T> sym = {};
	/// A terminal: its decoded literals
	lits<C, T> text = {};
	/// The body of a group, an optional, a repeat, a lookahead or a negation
	std::vector<rule_alternative<C, T>> alts = {};
};

template <typename C, typename T>
struct rule_alternative {
	/// With a conjunction, the elements of its first conjunct only
	std::vector<rule_element<C, T>> elements = {};
	bool conjunction = false;
	/// The production guard of the statement
	std::string guard = {};
};

template <typename C, typename T>
struct rule_description {
	lit<C, T> head = {};
	/// The alternatives of all statements of the head, in source order
	std::vector<rule_alternative<C, T>> alts = {};
};

/// The rules of a TGF text and its labels, by nonterminal id
template <typename C, typename T>
using rule_descriptions = std::map<size_t, rule_description<C, T>>;

} // idni namespace
#endif // __IDNI__PARSER__GRAMMAR_DESCRIPTION_H__
