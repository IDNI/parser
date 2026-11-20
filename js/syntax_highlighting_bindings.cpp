// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <emscripten.h>
#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <sstream>
#include <string>
#include <vector>

#include "syntax_highlighting.h"

namespace em = emscripten;

using highlighter_type = idni::syntax_highlighting;

static std::vector<std::string> get_token_types() {
	return highlighter_type::get_token_types();
}
static std::vector<std::string> get_token_modifiers() {
	return highlighter_type::get_token_modifiers();
}
// The printed report of the failure, or "" when the option is set.
static std::string set_option(highlighter_type& hl, const std::string& name,
	const std::string& text)
{
	auto r = hl.set_option(name, text);
	if (!r.has_error()) return "";
	std::ostringstream ss;
	// an editor panel shows no terminal colors
	r.report().print(ss, idni::term::colors(false));
	return ss.str();
}

EMSCRIPTEN_BINDINGS(syntax_highlighting) {
	em::class_<highlighter_type>("syntax_highlighting")
		.constructor<const std::string&>()
		.function("good",         &highlighter_type::good)
		.function("diagnostics",  &highlighter_type::diagnostics)
		.function("text_diagnostics", &highlighter_type::text_diagnostics)
		.function("get_tokens",   &highlighter_type::get_tokens)
		.function("nt_count",     &highlighter_type::nt_count)
		.function("get_nt_name",  &highlighter_type::get_nt_name)
		.function("get_nt_type",  &highlighter_type::get_nt_type)
		.function("set_option",   &set_option)
		;

	em::function("get_token_types",     &get_token_types);
	em::function("get_token_modifiers", &get_token_modifiers);

	em::register_vector<uint32_t>("vector<uint32_t>");
	em::register_vector<std::string>("vector<string>");
}
