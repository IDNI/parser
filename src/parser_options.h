// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__PARSER_OPTIONS_H__
#define __IDNI__PARSER__PARSER_OPTIONS_H__

#include <cstddef>
#include <string>

#include "parse_defaults.h"
#include "utility/options.h"

namespace idni {

template <typename C, typename T> class parser;

// cl leaves the guard of a static in progress when its aggregate init throws
#if defined(_MSC_VER) && !defined(__clang__)
__declspec(noinline)
#endif
inline option_set make_parser_option_set() {
	return { .options = {
		{ "first-sets", "parse", true,
			"skip predictions with a first-character set that cannot match" },
		{ "regular-end-filter", "parse", true,
			"advance past a scanned end only when the next character fits" },
		{ "regular-longest-end", "parse", true,
			"give only the longest end of a scan that the grammar proves" },
		{ "lr0-states", "parse", parse_defaults().lr0_states,
			"recognize with LR(0) states and build the tree from them" },
		{ "lr0-check", "parse", false,
			"with lr0-states, also run the item engine and compare" },
		{ "regular-span-direct", "parse", true,
			"build the tree of a scanned span from its rules with their DFA" },
		{ "regular-span-direct-check", "parse", false,
			"with regular-span-direct, also parse each span and compare" },
		{ "recognize-only", "parse", false,
			"give only whether the input parses, with no tree and no error" },
		{ "find-error", "parse", true,
			"look for the error of a rejected input" },
		{ "stop-at-dead", "parse", parse_defaults().stop_at_dead,
			"stop a failed parse at the first position where no item is "
			"alive, so a stream keeps the rest of its input. For a stream "
			"or a decoded input, input length then gives the read position" },
		{ "build-shaping", "parse", false,
			"apply the trim of the grammar shaping during the tree build" },
		{ "gc", "parse", bool(DEFAULT_ENABLE_GC),
			"enable garbage collection" },
		{ "gc-lag", "parse", size_t(DEFAULT_GC_LAG),
			"garbage collection lag" },
		{ "max-length", "parse", size_t(0),
			"maximum input length (0 = unlimited)" },
		{ "measure", "parse", false,
			"measure parse time and counters, turns every measure flag on" },
		{ "measure-each-pos", "parse", false,
			"measure parse time at each position" },
		{ "measure-forest", "parse", false, "measure forest building time" },
		{ "measure-preprocess", "parse", false,
			"measure forest preprocess time" },
		{ "measure-scopes", "parse", false,
			"record timed scopes in the report" },
		{ "measure-counters", "parse", false,
			"record parse counters and memory in the report" },
		{ "debug", "parse", false, "print debug diagnostics" },
		{ "error-verbosity", "parse", std::string("detailed"),
			"parse error verbosity: basic, detailed, root-cause" },
		{ "tree-path", "parse", std::string("bintree"),
			"parse tree path: bintree or forest" },
	} };
}

/// The options of a parse. The defaults are those of parse_options.
// parser.h includes this file after it defines the two DEFAULT_ macros.
inline const option_set& parser_option_set() {
	static const option_set v = make_parser_option_set();
	return v;
}

namespace detail {

/// The parse error verbosity, as basic, detailed or root-cause.
template <typename C, typename T>
struct error_verbosity_codec {
	using level = typename parser<C, T>::error::info_lvl;
	option_value to_value(const level& l) const;
	diagnostics::result<level> from_value(const option_value& v) const;
};

/// The parse tree path, as bintree or forest.
struct tree_path_codec {
	option_value to_value(const parse_tree_path& p) const;
	diagnostics::result<parse_tree_path> from_value(
		const option_value& v) const;
};

} // namespace detail

} // namespace idni

#include "parser_options.tmpl.h"

#endif // __IDNI__PARSER__PARSER_OPTIONS_H__
