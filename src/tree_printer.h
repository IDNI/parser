// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TREE_PRINTER_H__
#define __IDNI__PARSER__TREE_PRINTER_H__

#include <cstdint>
#include <map>
#include <optional>
#include <ostream>
#include <set>
#include <string>
#include <vector>
#include "parser.h"
#include "grammar_inspector.h"
#include "shaping_projection.h"

namespace idni {

/// Writes a shaped tree as a text of its grammar. Each node writes one form
/// of its rule: the kept terminals of the tree, and the text that the
/// shaping removes, from the rule descriptions.
template <typename C, typename T>
class tree_printer {
public:
	using tree       = typename parser<C, T>::tree;
	using projection = shaping_projection<C, T>;
	using item       = typename projection::item;
	using kind       = typename item::kind;
	using guard_set  = typename projection::guard_set;
	using element_t     = rule_element<C, T>;
	using alternative_t = rule_alternative<C, T>;

	/// A printer of the shaped trees of @p g, which keeps @p g, @p descs and
	/// @p sh. A null argument takes the descriptions, the shaping or the
	/// enabled guards of @p g. The report warns of each lost choice.
	static idni::diagnostics::result<tree_printer> make(
		const grammar<C, T>& g,
		const rule_descriptions<C, T>* descs = nullptr,
		const shaping_options* sh = nullptr,
		const guard_set* guards = nullptr);

	/// The text of the shaped tree @p t
	idni::diagnostics::result<std::string> print(tref t) const;
	/// Writes the text of @p t to @p os. An error writes nothing.
	idni::diagnostics::result<void> print(std::ostream& os, tref t) const;

private:
	/// One step of a form. A match goes from the start to accept, and
	/// consumes the children of the node in order.
	struct state {
		enum class op : uint8_t {
			accept, term, any, node, emit, split, jump, fail };
		op o = op::accept;
		/// term: the code point of the terminal child
		size_t code = 0;
		/// node: the kind of the child, and the rule of the element. any:
		/// the class of the terminal, 0 for each terminal.
		size_t id = 0, view = 0;
		/// emit: the text that the shaping removes
		std::string text = {};
		/// fail: the error of a part that cannot print, so only a node
		/// that needs the part fails
		std::string_view error = {};
		/// The next state. split: first next, then alt.
		size_t next = 0, alt = 0;
	};
	struct form {
		std::vector<state> states = { state{} };
		size_t start = 0;
	};
	/// The rules from a path start to its path end, and the kind of the
	/// node that the form of each rule reads for the next rule
	struct link { size_t rule, kind; };
	/// A child of a node. With a chain, the child is a path end below the
	/// rule of chain[at].
	struct entry {
		tref t;
		bool nt;
		size_t kind;
		const std::vector<link>* chain = nullptr;
		size_t at = 0;
	};
	/// A node on the stack of print(). With no form, it prints its children
	/// in order. Else it writes the states of its match, from i.
	struct frame {
		const form* f = nullptr;
		size_t rule = 0;
		std::vector<entry> ch = {};
		std::vector<std::pair<size_t, size_t>> path = {};
		size_t i = 0;
	};
	using result_t = idni::diagnostics::result<std::string>;

	tree_printer(const grammar<C, T>& g, projection p, guard_set guards);

	form compile(size_t rule, bool wrapped) const;
	size_t compile(const item& x, size_t next, form& f, bool wrapped,
		bool conj) const;
	size_t add(form& f, state s) const;
	bool loses(const form& f) const;
	bool accepts(size_t cls, size_t code) const;
	bool overlaps(size_t a, size_t b) const;
	template <typename F> void tested_classes(F&& fn) const;
	bool ranged(size_t cls) const;
	bool guards_change(size_t cls) const;
	void lost_gaps(const item& x, std::set<size_t>& gaps) const;
	void defaults();
	bool ends(const std::vector<element_t>& es, size_t pass) const;
	bool ends(const alternative_t& a, size_t pass) const;
	std::string default_text(const std::vector<element_t>& es,
		size_t pass) const;
	bool fixed_text(size_t rule, std::set<size_t>& seen) const;

	bool open(tref t, std::vector<frame>& st, std::string& out,
		result_t& r) const;
	bool wrap(const std::vector<link>& chain, size_t at, tref t,
		std::vector<frame>& st, std::string& out, result_t& r) const;
	bool match(const form& f, size_t rule, std::vector<entry> ch,
		std::vector<frame>& st, result_t& r) const;
	std::optional<std::vector<std::pair<size_t, size_t>>> run(
		const form& f, const std::vector<entry>& ch,
		std::string_view& failed) const;
	static void put(T c, std::string& out);
	std::string name(size_t id) const;

	const grammar<C, T>* g_;
	projection p_;
	guard_set guards_;
	std::map<size_t, form> forms_ = {}, wrapped_ = {};
	std::map<size_t, std::vector<link>> chains_ = {};
	/// The code points of each tested class with known code ranges
	std::map<size_t, regular::char_set> sets_ = {};
	/// The pass of each rule in which a default text of it ends, and that
	/// text
	std::map<size_t, size_t> rank_ = {};
	std::map<size_t, std::string> text_ = {};
};

} // idni namespace

#include "tree_printer.tmpl.h"

#endif // __IDNI__PARSER__TREE_PRINTER_H__
