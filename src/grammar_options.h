// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__GRAMMAR_OPTIONS_H__
#define __IDNI__PARSER__GRAMMAR_OPTIONS_H__

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "utility/options.h"

namespace idni {

template <typename C, typename T> struct nonterminals;
template <typename C, typename T> struct lit;
template <typename T> struct char_class_fns;

// cl leaves the guard of a static in progress when its aggregate init throws
#if defined(_MSC_VER) && !defined(__clang__)
__declspec(noinline)
#endif
inline option_set make_grammar_option_set() {
	return { .options = {
		{ "unproductive-error", "load", false,
			"make an unproductive nonterminal a grammar load error" },
		{ "describe-rules", "load", false,
			"keep a description of each rule of the TGF text in the "
			"grammar" },
		{ "auto-disambiguate", "grammar", true,
			"enables auto-disambiguation" },
		{ "nodisambig-list", "grammar", option_list{},
			"nonterminals whose ambiguity is kept" },
		{ "trim-terminals", "grammar", false, "trim all terminals" },
		{ "inline-char-classes", "grammar", false,
			"inline character classes" },
		{ "derive-char-classes", "load", true,
			"scan rules that match one character as character classes" },
		{ "trim", "grammar", option_list{},
			"nonterminals to trim from the tree" },
		{ "trim-children", "grammar", option_list{},
			"nonterminals whose children are trimmed" },
		{ "trim-children-terminals", "grammar", option_list{},
			"nonterminals whose children and terminals are trimmed" },
		{ "dont-trim-terminals-of", "grammar", option_list{},
			"nonterminals whose terminals are kept" },
		{ "inline", "grammar", option_list{},
			"tree paths to inline, each written as a > b" },
		{ "enabled-productions", "grammar", option_list{},
			"comma-separated enabled productions" },
		{ "start", "grammar", std::string("start"), "starting literal" },
		{ "char-classes", "grammar", option_list{},
			"character classes, an entry is a class, class as name or "
			"range as name" },
		{ "regular", "grammar", option_list{},
			"nonterminals that must be regular" },
		{ "regular-except", "grammar", option_list{},
			"regular nonterminals that the DFA scan skips" },
		{ "regular-scan", "grammar", true,
			"scan the regular nonterminals with their DFA" },
		{ "negation-prefix", "grammar", true,
			"test a negation with a free tail once for each start" },
		{ "conjunct-prefix", "grammar", true,
			"rewrite a positive conjunct with a free tail or a free head" },
		{ "highlight-auto", "grammar", false,
			"highlight by name and content heuristics" },
		{ "highlight", "grammar", option_list{},
			"highlight types, each entry written as type: nonterminal" },
		{ "highlight-variant", "grammar", option_list{},
			"the head rule and the treemr pattern of the variant of a text" },
		{ "dynamic", "grammar", option_list{},
			"default values for a @dynamic nonterminal, each entry written "
			"as name=value" },
		{ "variants", "grammar", option_list{},
			"profiles of enabled productions, each entry written as "
			"name=guard" },
		{ "variant", "grammar", std::string(),
			"the selected profile of enabled productions" },
		{ "api", "grammar", option_list{},
			"the public API of the rules, each entry written as name, "
			"or as name: shape key=value ..." },
	} };
}

/// The options of a grammar. The directive names are the option names.
/// No directive sets an option of the owner load, so a grammar load keeps
/// the value of the user.
inline const option_set& grammar_option_set() {
	static const option_set v = make_grammar_option_set();
	return v;
}

/// @highlight token type legend, in index order.
constexpr std::array<std::string_view, 8> highlight_token_types = {
	"keyword", "operator", "string", "comment",
	"number", "type", "variable", "delimiter",
};

/// The `@api` override of one rule. An empty shape excludes the rule from
/// the public API.
struct api_override {
	std::string shape = {};
	std::map<std::string, std::string> options = {};
	/// The line and the column of the directive. An entry of the option
	/// api has none, and the place is no part of the override.
	std::optional<std::pair<size_t, size_t>> place = {};
	bool operator==(const api_override& o) const {
		return shape == o.shape && options == o.options;
	}
};

namespace detail {

/// The id of the nonterminal @p name, or an error in @p rep when the
/// grammar has no nonterminal of that name.
template <typename C, typename T>
std::optional<size_t> nonterminal_id(const nonterminals<C, T>& nts,
	const std::string& name, diagnostics::report& rep);

/// A set of nonterminal ids, as names in the option.
template <typename C, typename T>
struct nonterminal_ids_codec {
	const nonterminals<C, T>* nts;
	option_value to_value(const std::set<size_t>& ids) const;
	diagnostics::result<std::set<size_t>> from_value(
		const option_value& v) const;
};

/// A set of id paths, as entries `a > b` in the option.
template <typename C, typename T>
struct nonterminal_paths_codec {
	const nonterminals<C, T>* nts;
	option_value to_value(const std::set<std::vector<size_t>>& paths) const;
	diagnostics::result<std::set<std::vector<size_t>>> from_value(
		const option_value& v) const;
};

/// A set of strings, as a list.
struct string_set_codec {
	option_value to_value(const std::set<std::string>& s) const;
	diagnostics::result<std::set<std::string>> from_value(
		const option_value& v) const;
};

/// The start literal, as the name of its nonterminal.
template <typename C, typename T>
struct start_codec {
	const nonterminals<C, T>* nts;
	option_value to_value(const lit<C, T>& start) const;
	diagnostics::result<lit<C, T>> from_value(const option_value& v) const;
};

/// The predefined classes, as entries `digit` or `digit as d`. A derived
/// class is no entry.
template <typename C, typename T>
struct char_classes_codec {
	// not const, because a write adds the names of the classes
	nonterminals<C, T>* nts;
	option_value to_value(const char_class_fns<T>& cc) const;
	diagnostics::result<char_class_fns<T>> from_value(
		const option_value& v) const;
};

/// The highlight pairs, as entries `type: name`, one per name.
struct highlights_codec {
	using pairs = std::vector<std::pair<std::string,
		std::vector<std::string>>>;
	option_value to_value(const pairs& hs) const;
	diagnostics::result<pairs> from_value(const option_value& v) const;
};

/// The head rule and the pattern, as two entries, or no entry for none.
struct highlight_variant_codec {
	using value = std::pair<std::string, std::string>;
	option_value to_value(const value& hv) const;
	diagnostics::result<value> from_value(const option_value& v) const;
};

/// The values of the `@dynamic` nonterminals, as entries `name=value`, one
/// per value. `name=` is a name with no value.
template <typename C>
struct dynamic_codec {
	/// A value of a grammar with C = char and T = char32_t must be UTF-8.
	bool utf8 = false;
	using values = std::map<std::basic_string<C>,
		std::vector<std::basic_string<C>>>;
	option_value to_value(const values& m) const;
	diagnostics::result<values> from_value(const option_value& v) const;
};

/// The guards of each profile, as entries `name=guard`, one per guard. Two
/// profiles with one set of guards are an error.
struct variants_codec {
	using profiles = std::map<std::string, std::set<std::string>>;
	option_value to_value(const profiles& m) const;
	diagnostics::result<profiles> from_value(const option_value& v) const;
};

/// The selected profile, a name that @p variants holds, or empty.
struct variant_codec {
	const variants_codec::profiles* variants;
	option_value to_value(const std::string& name) const;
	diagnostics::result<std::string> from_value(const option_value& v) const;
};

/// The first fault of an api override, and the option it names.
struct api_problem {
	std::string_view message;
	std::string option;
};

/// Read @p shape and the `key=value` words of @p options into @p out.
std::optional<api_problem> read_api_override(std::string_view shape,
	const std::vector<std::string>& options, api_override& out);

/// The entry `name`, or `name: shape key=value ...` in key order.
std::string api_entry(const std::string& target, const api_override& o);

/// The place of the colon after the target of an api entry, or npos
size_t api_entry_colon(std::string_view entry);

/// The overrides by nonterminal id, as entries of api_entry(). A name the
/// grammar lacks, a name that @p accepts refuses and a second entry of one
/// target are errors.
template <typename C, typename T>
struct api_codec {
	const nonterminals<C, T>* nts;
	std::function<bool(size_t)> accepts = {};
	using overrides = std::map<size_t, api_override>;
	option_value to_value(const overrides& m) const;
	diagnostics::result<overrides> from_value(const option_value& v) const;
};

} // namespace detail

} // namespace idni

#include "grammar_options.tmpl.h"

#endif // __IDNI__PARSER__GRAMMAR_OPTIONS_H__
