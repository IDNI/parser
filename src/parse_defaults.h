// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__PARSE_DEFAULTS_H__
#define __IDNI__PARSER__PARSE_DEFAULTS_H__

#include <string_view>

#include "utility/options.h"

namespace idni {

/// The defaults of the parse options that a program can set before its
/// first parse. A parse_options value and the option set read them.
struct parse_defaults_t {
	bool lr0_states = false;
};
inline parse_defaults_t& parse_defaults() {
	static parse_defaults_t d;
	return d;
}

/// Reads the defaults from the variables of @p prefix, for example
/// TGF_LR0_STATES. A test main calls it, so a variable reaches each parse.
inline diagnostics::result<void> load_parse_defaults(std::string_view prefix)
{
	diagnostics::result<void> r;
	options_repository repo;
	if (!r.merge_ok(repo.declare(option_set{ .options = {
		{ "lr0-states", "parse", parse_defaults().lr0_states, "" } } })))
			return r;
	if (!r.merge_ok(repo.load_env(prefix))) return r;
	parse_defaults().lr0_states = repo.get<bool>("lr0-states");
	return r;
}

} // namespace idni
#endif // __IDNI__PARSER__PARSE_DEFAULTS_H__
