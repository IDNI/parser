// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <cctype>
#include <cmath>
#include <iostream>
#include <limits>
#include <istream>
#include <ostream>
#include <set>
#include <streambuf>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "build_stamp.h"
#include "defs.h"
#include "parser.h"
#include "parser_strings.h"
#include "tgf_cli.h"
#include "format/json/json.h"
#include "utility/diagnostics.h"

namespace idni {

using jt = format::json::tree;
using diagnostics::code;
using rp = tgf_repl_parser;
using tp = tgf_protocol;

// Success result carrying @p v. result<std::string> has no value
// constructor, so every string value goes through emplace().
template <typename T>
static diagnostics::result<T> ok_result(T v) {
	diagnostics::result<T> r;
	r.emplace(std::move(v));
	return r;
}

static bool is_symbol(std::string_view s) {
	if (s.empty()) return false;
	unsigned char c0 = static_cast<unsigned char>(s[0]);
	if (!(std::isalpha(c0) || s[0] == '_')) return false;
	for (size_t i = 1; i < s.size(); ++i) {
		unsigned char c = static_cast<unsigned char>(s[i]);
		if (!(std::isalnum(c) || s[i] == '_')) return false;
	}
	return true;
}

// An absent field gives an empty text, a field of another type an error.
static diagnostics::result<std::string> optional_string_field(
	tref q, const char* name)
{
	if (!jt::get(q).find(name)) return ok_result(std::string());
	const std::string* f = format::json::string_member(q, name);
	if (!f) return diagnostics::error<std::string>(
		code::invalid_argument,
		parser_strings::messages::invalid_field_type);
	return ok_result(std::string(*f));
}

// A missing field and a field of another type are different errors.
static diagnostics::result<std::string> required_string_field(
	tref q, const char* name)
{
	if (!jt::get(q).find(name)) return diagnostics::error<std::string>(
		code::invalid_argument, parser_strings::messages::missing_field);
	return optional_string_field(q, name);
}

// A logical name of a source bundle names a file relative to the main text,
// on each system: no root, no drive and no NUL byte.
static bool valid_source_name(const std::string& n) {
	if (n.empty() || n.find('\0') != std::string::npos) return false;
	if (n.front() == '/' || n.front() == '\\') return false;
	return !(n.size() >= 2 && n[1] == ':'
		&& std::isalpha(static_cast<unsigned char>(n[0])));
}

// The optional member sources of @p q: an object from a logical name to the
// text of that used file. An absent member gives no texts.
static diagnostics::result<tgf_repl_evaluator::source_map> sources_field(
	tref q)
{
	using map = tgf_repl_evaluator::source_map;
	const tref f = jt::get(q).find(tp::sources);
	if (!f) return ok_result(map{});
	if (!jt::get(f).is_object()) return diagnostics::error<map>(
		code::invalid_argument,
		parser_strings::messages::invalid_field_type);
	map texts;
	for (const jt& kv : jt::get(f).children_trees()) {
		const std::string& name = kv.get_string();
		if (!valid_source_name(name)) {
			diagnostics::result<map> r;
			return r.with_error(code::invalid_argument,
				parser_strings::messages::invalid_source_name,
				{ { parser_strings::label::name, name } });
		}
		if (!jt::get(kv.first()).is_string()) return diagnostics::error<map>(
			code::invalid_argument,
			parser_strings::messages::invalid_field_type);
		texts.emplace(name, jt::get(kv.first()).get_string());
	}
	return ok_result(std::move(texts));
}

// Convert a structured request into the canonical REPL text. Every field
// check runs before any text is built.
static diagnostics::result<std::string> request_to_src(
	const tgf_repl_evaluator& re, const std::string& cmd, tref q)
{
	auto unknown = [] {
		return diagnostics::error<std::string>(
			code::invalid_argument,
			parser_strings::messages::unknown_command);
	};
	auto unknown_opt = [](std::string_view name) {
		diagnostics::result<std::string> r;
		return r.with_error(code::not_found,
			parser_strings::messages::option_not_found,
			{ { parser_strings::label::name, name } });
	};
	const size_t nt = tgf_repl_evaluator_base::command_of(cmd);
	if (!nt) return unknown();

	if (nt == rp::start_cmd || nt == rp::igrammar_cmd
			|| nt == rp::unreachable_cmd) {
		auto sym = optional_string_field(q, tp::symbol);
		if (!sym.has_value()) return sym;
		if (sym.value().empty()) return ok_result(cmd);
		if (!is_symbol(sym.value()))
			return diagnostics::error<std::string>(
				code::invalid_argument,
				parser_strings::messages::invalid_symbol);
		return ok_result(cmd + " " + sym.value());
	}

	if (nt == rp::help_cmd) {
		auto c = optional_string_field(q, tp::command);
		if (!c.has_value()) return c;
		if (c.value().empty()) return ok_result(cmd);
		if (!tgf_repl_evaluator_base::help_argument_of(c.value()))
			return diagnostics::error<std::string>(
				code::invalid_argument,
				parser_strings::messages::invalid_help_argument);
		return ok_result(cmd + " " + c.value());
	}

	// A declared name is the only text of the option that reaches the
	// REPL text. set, add and delete run without REPL text.
	if (nt == rp::get_cmd) {
		auto name = optional_string_field(q, tp::option);
		if (!name.has_value()) return name;
		if (name.value().empty()) return ok_result(cmd);
		if (!re.session_option(name.value()))
			return unknown_opt(name.value());
		return ok_result(cmd + " " + name.value());
	}

	if (nt == rp::toggle_cmd || nt == rp::enable_cmd
			|| nt == rp::disable_cmd) {
		auto name = required_string_field(q, tp::option);
		if (!name.has_value()) return name;
		if (!re.session_option(name.value()))
			return unknown_opt(name.value());
		return ok_result(cmd + " " + name.value());
	}

	// grammar, reload, version, license, quit, clear: no fields
	return ok_result(cmd);
}

tref build_option(const option_value& v) {
	return std::visit([](const auto& x) -> tref {
		using T = std::decay_t<decltype(x)>;
		if constexpr (std::is_same_v<T, bool>)
			return jt::build_bool(x);
		else if constexpr (std::is_same_v<T, std::size_t>)
			return jt::build_number(static_cast<double>(x));
		else if constexpr (std::is_same_v<T, std::string>)
			return jt::build_string(x);
		else {
			trefs a;
			for (const auto& e : x) a.push_back(jt::build_string(e));
			return jt::build_array(a);
		}
	}, v);
}

std::optional<option_value> option_of(tref v) {
	if (v == nullptr) return std::nullopt;
	const jt& t = jt::get(v);
	if (t.is_bool())
		return option_value(std::in_place_type<bool>, t.get_bool());
	if (t.is_number()) {
		const double d = t.get_number();
		// a double holds every whole number up to 2^53 exactly
		constexpr double exact = 9007199254740992.0;
		constexpr double max = static_cast<double>(
			std::numeric_limits<std::size_t>::max());
		if (!(d >= 0) || d > exact || d > max || std::trunc(d) < d)
			return std::nullopt;
		return option_value(std::in_place_type<std::size_t>,
			static_cast<std::size_t>(d));
	}
	if (t.is_string())
		return option_value(std::in_place_type<std::string>,
			t.get_string());
	if (!t.is_array()) return std::nullopt;
	option_list entries;
	for (const jt& e : t.children_trees()) {
		if (!e.is_string()) return std::nullopt;
		entries.push_back(e.get_string());
	}
	return option_value(std::in_place_type<option_list>,
		std::move(entries));
}

tref state_value(const tgf_repl_evaluator& re) {
	// The client colors a nonterminal name from this list, so the text
	// matches the local printer's character class color.
	trefs cc;
	if (re.has_grammar()) {
		const auto& nts = re.g().get_nts();
		for (size_t i = 0; i != nts.size(); ++i)
			if (re.g().is_cc_fn(i)) cc.push_back(
				jt::build_number(static_cast<double>(i)));
	}
	return jt::build_object({
		jt::build_pair(tp::grammar, re.has_grammar()
			? jt::build_string(re.filename()) : jt::_null()),
		jt::build_pair(tp::start, re.start_symbol().empty()
			? jt::_null() : jt::build_string(re.start_symbol())),
		jt::build_pair(tp::char_classes, jt::build_array(cc)) });
}

// The hello object carries the evaluator state and the pending report of
// the grammar load, which take_report() then clears. The session field is
// present only when the evaluator has a session id. @p extra holds the
// errors of an init line, which go out with the first hello.
static tref hello_object(tgf_repl_evaluator& re,
	const diagnostics::report& extra = diagnostics::report{})
{
	const jt& state = jt::get(state_value(re));
	trefs h{ jt::build_pair(tp::protocol, jt::build_number(1)),
		jt::build_pair(tp::version,
			jt::build_string(tauparser::full_version())) };
	if (!re.session_id.empty()) h.push_back(
		jt::build_pair(tp::session, jt::build_string(re.session_id)));
	h.push_back(jt::build_pair(tp::grammar, state.find(tp::grammar)));
	h.push_back(jt::build_pair(tp::fixed_grammar,
		jt::build_bool(re.has_fixed_grammar())));
	h.push_back(jt::build_pair(tp::start, state.find(tp::start)));
	h.push_back(jt::build_pair(tp::options, re.option_values()));
	diagnostics::report r = re.take_report();
	r.append(extra);
	h.push_back(jt::build_pair(tp::report, jt::build_report(r, true)));
	return jt::build_object(h);
}

static tref hello(tgf_repl_evaluator& re,
	const diagnostics::report& extra = diagnostics::report{})
{
	const tref h = hello_object(re, extra);
	return json_hello_line(h, state_value(re));
}

// A set, add or delete request writes the option through the repository,
// so no value text is parsed as REPL text. The field text holds the value
// as the REPL writes it, the field value holds it as JSON.
static std::pair<tref, diagnostics::report> option_request(
	tgf_repl_evaluator& re, size_t nt, tref q)
{
	auto fail = [](std::string_view msg) {
		diagnostics::report rep;
		rep.error(code::invalid_argument, msg);
		return std::pair{ jt::build_object({}), std::move(rep) };
	};
	const jt& req = jt::get(q);
	auto name = required_string_field(q, tp::option);
	if (!name.has_value())
		return { jt::build_object({}), name.report() };
	const bool add = nt == rp::add_cmd;
	tref data = nullptr;
	if (req.find(tp::text) && req.find(tp::value))
		return fail(parser_strings::messages::invalid_field_type);
	if (req.find(tp::text)) {
		auto t = required_string_field(q, tp::text);
		if (!t.has_value())
			return { jt::build_object({}), t.report() };
		data = nt == rp::set_cmd ? re.set_cmd(name.value(), t.value())
			: re.list_cmd(name.value(), t.value(), add);
		return { data, re.take_report() };
	}
	tref f = req.find(tp::value);
	if (!f) return fail(parser_strings::messages::missing_field);
	auto v = option_of(f);
	if (!v) return fail(parser_strings::messages::invalid_field_type);
	if (nt == rp::set_cmd)
		data = re.set_option(name.value(), std::move(*v));
	else if (const auto* entries = std::get_if<option_list>(&*v))
		data = re.edit_option_list(name.value(), *entries, add);
	else return fail(parser_strings::messages::invalid_field_type);
	return { data, re.take_report() };
}

static std::pair<tref, cmd_status> handle_request(
	tgf_repl_evaluator& re, tref q)
{
	tref id = jt::_null();
	if (tref i = jt::get(q).find(tp::id); i) id = i;
	auto cmd = required_string_field(q, tp::cmd);
	if (!cmd.has_value())
		return { json_error_response(id, state_value(re), cmd.report()),
			cmd_status::error };
	if (cmd.value() == tp::eval) {
		auto src = required_string_field(q, tp::src);
		if (!src.has_value())
			return { json_error_response(id, state_value(re),
				src.report()), cmd_status::error };
		auto er = re.run(src.value());
		cmd_status st = er.status == cmd_status::quit
			? cmd_status::quit : cmd_status::ok;
		return { json_eval_response(id, er, state_value(re)), st };
	}
	if (cmd.value() == tp::hello) {
		const tref h = hello_object(re);
		return { json_hello_response(id, h, state_value(re)),
			cmd_status::ok };
	}
	// The load form with source text carries no path, so it runs the
	// evaluator directly instead of going through the REPL text.
	const size_t nt = tgf_repl_evaluator_base::command_of(cmd.value());
	if (nt == rp::load_cmd && jt::get(q).find(tp::source) != nullptr) {
		auto name = required_string_field(q, tp::name);
		if (!name.has_value())
			return { json_error_response(id, state_value(re),
				name.report()), cmd_status::error };
		auto source = required_string_field(q, tp::source);
		if (!source.has_value())
			return { json_error_response(id, state_value(re),
				source.report()), cmd_status::error };
		auto sources = sources_field(q);
		if (!sources.has_value())
			return { json_error_response(id, state_value(re),
				sources.report()), cmd_status::error };
		auto data = re.load_source_data(name.value(), source.value(),
			std::move(sources).value());
		auto rep = re.take_report();
		cmd_status st = tgf_repl_evaluator_base::report_status(rep);
		return { json_result_response(st, cmd.value(), data,
			state_value(re), rep, id), st };
	}
	// The input and the file go to the evaluator as they are: in REPL text
	// a '#' starts a comment.
	if (nt == rp::parse_cmd || nt == rp::parse_file_cmd
			|| nt == rp::load_cmd) {
		auto arg = required_string_field(q,
			nt == rp::parse_cmd ? tp::input : tp::file);
		if (!arg.has_value())
			return { json_error_response(id, state_value(re),
				arg.report()), cmd_status::error };
		const cmd_result r = re.run(nt, arg.value());
		return { json_result_response(r.status, r.cmd, r.data->get(),
			state_value(re), r.report, id), cmd_status::ok };
	}
	if (nt == rp::set_cmd || nt == rp::add_cmd || nt == rp::del_cmd) {
		auto [data, rep] = option_request(re, nt, q);
		cmd_status st = tgf_repl_evaluator_base::report_status(rep);
		return { json_result_response(st, cmd.value(), data,
			state_value(re), rep, id), st };
	}
	auto src = request_to_src(re, cmd.value(), q);
	if (!src.has_value())
		return { json_error_response(id, state_value(re), src.report()),
			cmd_status::error };
	auto er = re.run(src.value());
	if (er.status == cmd_status::incomplete)
		return { json_status_response(id, cmd_status::incomplete,
			state_value(re), er.report), cmd_status::ok };
	if (er.results.empty())
		return { json_error_response(id, state_value(re), er.report),
			cmd_status::error };
	const cmd_result& r = er.results.front();
	cmd_status st = r.status == cmd_status::quit
		? cmd_status::quit : cmd_status::ok;
	return { json_result_response(r.status, r.cmd, r.data->get(),
		state_value(re), r.report, id), st };
}

// Apply one element of the init option values. A bad value reports an
// error; the rest of the init stays applied.
static void apply_init_option(tgf_repl_evaluator& re,
	const std::string& name, tref val, diagnostics::report& r)
{
	auto v = option_of(val);
	if (!v) {
		r.error(diagnostics::code::invalid_argument,
			parser_strings::messages::invalid_field_type);
		return;
	}
	re.set_option(name, std::move(*v));
	r.append(re.take_report());
}

// Apply the init line of a session child: the grammar, the start symbol,
// the option values and the line limit. A bad part reports an error and
// the child goes on with what it could apply.
static diagnostics::report apply_init(tgf_repl_evaluator& re,
	tref init_ref, size_t& max_line)
{
	diagnostics::report r;
	const jt& init = jt::get(init_ref);
	if (!init.is_object()) {
		r.error(diagnostics::code::invalid_argument,
			parser_strings::messages::invalid_field_type);
		return r;
	}
	// The line limit applies to the lines after the init line, which was
	// already read with the limit the caller passed.
	if (tref m = init.find(tp::max_line); m && !jt::get(m).is_null()) {
		if (!jt::get(m).is_number())
			r.error(diagnostics::code::invalid_argument,
				parser_strings::messages::invalid_field_type);
		else max_line = static_cast<size_t>(jt::get(m).get_number());
	}
	const tref o = init.find(tp::options);
	const bool options_ok = o && jt::get(o).is_object();
	auto apply_options = [&](bool load_rules) {
		if (!options_ok) return;
		for (const jt& kv : jt::get(o).children_trees()) {
			auto spec = idni::options().find(kv.get_string());
			if ((spec && spec->owner == "load") == load_rules)
				apply_init_option(re, kv.get_string(),
					kv.first(), r);
		}
	};
	// the load rules act on the grammar load of the init line
	apply_options(true);
	// The grammar key is null with no grammar and absent for a built-in
	// grammar, which the child already has and keeps.
	if (tref g = init.find(tp::grammar); g && !jt::get(g).is_null()) {
		if (!jt::get(g).is_object()) {
			r.error(diagnostics::code::invalid_argument,
				parser_strings::messages::invalid_field_type);
		} else {
			auto name = required_string_field(g, tp::name);
			auto source = required_string_field(g, tp::source);
			auto sources = sources_field(g);
			if (!name.has_value()) r.append(name.report());
			else if (!source.has_value())
				r.append(source.report());
			else if (!sources.has_value())
				r.append(sources.report());
			else if (re.has_fixed_grammar()) {
				// A built-in grammar is kept, like the normal
				// load of a fixed-grammar evaluator.
				r.warning(parser_strings::messages::
					loading_grammars_unavailable);
			} else {
				re.load_source(name.value(), source.value(),
					std::move(sources).value());
				r.append(re.take_report());
			}
		}
	}
	if (tref s = init.find(tp::start); s && !jt::get(s).is_null()) {
		if (!jt::get(s).is_string()) {
			r.error(diagnostics::code::invalid_argument,
				parser_strings::messages::invalid_field_type);
		} else apply_init_option(re, "start", s, r);
	}
	if (o && !jt::get(o).is_null() && !options_ok)
		r.error(diagnostics::code::invalid_argument,
			parser_strings::messages::invalid_field_type);
	apply_options(false);
	return r;
}

int tgf_json_loop(tgf_repl_evaluator& re, std::istream& in,
	std::ostream& out, size_t max_line, bool init_stdin,
	diagnostics::report extra, const tgf_child_command& child_command)
{
	diagnostics::report init_report = std::move(extra);
	size_t limit = max_line;
	if (init_stdin) {
		bintree<format::json::node>::gc_pause pause;
		std::string init_line;
		bool too_long = false;
		if (json_read_line(in, init_line, limit, too_long)) {
			auto parsed = too_long ? diagnostics::result<tref>{}
				: json_parse_line(init_line);
			tref node = parsed.has_value() && parsed.value()
				? jt::get(parsed.value()).find(tp::init)
				: nullptr;
			if (too_long)
				init_report.error(
					diagnostics::code::out_of_range,
					parser_strings::messages::line_too_long);
			else if (!parsed.has_value())
				init_report.append(parsed.report());
			else if (!node)
				init_report.error(
					diagnostics::code::invalid_argument,
					parser_strings::messages::missing_field);
			else init_report.append(apply_init(re, node, limit));
		} else init_report.error(
			diagnostics::code::invalid_argument,
			parser_strings::messages::missing_field);
	}
	json_line_loop_options o;
	o.max_line = limit;
	o.state = [&re] { return state_value(re); };
	htref hello_line;
	{
		bintree<format::json::node>::gc_pause pause;
		hello_line = jt::geth(hello(re, init_report));
	}
	return json_line_loop(in, out, hello_line,
		[&re, &child_command](tref request) {
			if (child_command)
				if (tref resp = child_command(request); resp)
					return json_line_answer{ resp };
			auto [resp, st] = handle_request(re, request);
			// The child of a server session stays alive after a
			// quit: the parent owns the connection and closes it
			// after this answer.
			return json_line_answer{ resp,
				st == cmd_status::quit && re.session_id.empty() };
		}, o);
}

} // namespace idni
