// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <array>
#include <utility>

#include "repl_json.h"
#include "parser_strings.h"

namespace idni {

namespace detail {

inline constexpr std::array<std::pair<cmd_status, const char*>, 4>
	cmd_status_names = { {
		{ cmd_status::ok,         "ok" },
		{ cmd_status::error,      "error" },
		{ cmd_status::incomplete, "incomplete" },
		{ cmd_status::quit,       "quit" },
	} };

/// The status named @p name. An unknown name is cmd_status::error.
inline cmd_status cmd_status_of(std::string_view name) {
	for (const auto& [st, n] : cmd_status_names)
		if (name == n) return st;
	return cmd_status::error;
}

inline tref json_status_value(cmd_status s) {
	return format::json::tree::build_string(cmd_status_name(s));
}

inline tref json_report_value(const diagnostics::report& r) {
	return format::json::tree::build_report(r, true);
}

// An error line of the loop itself, which has no request id.
inline json_line_answer json_error_line(const json_line_loop_options& o,
	json_line_fault fault, std::string_view line,
	const diagnostics::report& rep)
{
	using jt = format::json::tree;
	if (o.fault_answer) return o.fault_answer(fault, line, rep);
	return { json_error_response(jt::_null(),
		o.state ? o.state() : jt::_null(), rep), false };
}

inline json_line_answer json_too_long_line(const json_line_loop_options& o,
	std::string_view line)
{
	diagnostics::report rep;
	rep.error(diagnostics::code::out_of_range,
		parser_strings::messages::line_too_long);
	return json_error_line(o, json_line_fault::too_long, line, rep);
}

} // namespace detail

inline const char* cmd_status_name(cmd_status s) {
	for (const auto& [st, name] : detail::cmd_status_names)
		if (st == s) return name;
	return detail::cmd_status_names[0].second;
}

inline tref json_cmd_value(const cmd_result& r) {
	using jt = format::json::tree;
	using k = repl_json_keys;
	return jt::build_object({
		jt::build_pair(k::cmd, jt::build_string(r.cmd)),
		jt::build_pair(k::status, detail::json_status_value(r.status)),
		jt::build_pair(k::result, r.data->get()),
		jt::build_pair(k::report, detail::json_report_value(r.report)) });
}

inline tref json_eval_response(tref id, const eval_result& er, tref state) {
	using jt = format::json::tree;
	using k = repl_json_keys;
	trefs arr;
	for (const auto& e : er.results) arr.push_back(json_cmd_value(e));
	return jt::build_object({
		jt::build_pair(k::id, id),
		jt::build_pair(k::status, detail::json_status_value(er.status)),
		jt::build_pair(k::results, jt::build_array(arr)),
		jt::build_pair(k::state, state),
		jt::build_pair(k::report, detail::json_report_value(er.report)) });
}

inline tref json_result_response(cmd_status status, const std::string& cmd,
	tref result, tref state, const diagnostics::report& report, tref id)
{
	using jt = format::json::tree;
	using k = repl_json_keys;
	trefs v;
	if (id) v.push_back(jt::build_pair(k::id, id));
	v.push_back(jt::build_pair(k::cmd, jt::build_string(cmd)));
	v.push_back(jt::build_pair(k::status, detail::json_status_value(status)));
	v.push_back(jt::build_pair(k::result, result));
	v.push_back(jt::build_pair(k::state, state));
	v.push_back(jt::build_pair(k::report, detail::json_report_value(report)));
	return jt::build_object(v);
}

inline tref json_status_response(tref id, cmd_status status, tref state,
	const diagnostics::report& report)
{
	using jt = format::json::tree;
	using k = repl_json_keys;
	return jt::build_object({
		jt::build_pair(k::id, id),
		jt::build_pair(k::status, detail::json_status_value(status)),
		jt::build_pair(k::state, state),
		jt::build_pair(k::report, detail::json_report_value(report)) });
}

inline tref json_error_response(tref id, tref state,
	const diagnostics::report& report)
{
	return json_status_response(id, cmd_status::error, state, report);
}

inline tref json_hello_line(tref hello, tref state) {
	using jt = format::json::tree;
	using k = repl_json_keys;
	return jt::build_object({
		jt::build_pair(k::hello, hello),
		jt::build_pair(k::state, state) });
}

inline tref json_hello_response(tref id, tref hello, tref state) {
	using jt = format::json::tree;
	using k = repl_json_keys;
	return jt::build_object({
		jt::build_pair(k::id, id),
		jt::build_pair(k::cmd, jt::build_string(k::hello)),
		jt::build_pair(k::status,
			detail::json_status_value(cmd_status::ok)),
		jt::build_pair(k::hello, hello),
		jt::build_pair(k::state, state) });
}

inline cmd_result json_cmd_result_of(tref value) {
	using jt = format::json::tree;
	using k = repl_json_keys;
	cmd_result r;
	if (value == nullptr) return r;
	if (const std::string* c = format::json::string_member(value, k::cmd))
		r.cmd = *c;
	if (jt::get(value).find(k::status)) {
		const std::string* st = format::json::string_member(value,
			k::status);
		r.status = st ? detail::cmd_status_of(*st) : cmd_status::error;
	}
	if (tref d = jt::get(value).find(k::result); d) r.data = jt::geth(d);
	if (tref rep = jt::get(value).find(k::report); rep)
		r.report = format::json::report_of(rep);
	return r;
}

inline std::vector<cmd_result> json_eval_results_of(tref response) {
	using jt = format::json::tree;
	using k = repl_json_keys;
	std::vector<cmd_result> out;
	tref rs = response ? jt::get(response).find(k::results) : nullptr;
	if (rs == nullptr || !jt::get(rs).is_array()) {
		cmd_result r;
		r.status = cmd_status::error;
		if (tref rep = response ? jt::get(response).find(k::report)
				: nullptr; rep)
			r.report = format::json::report_of(rep);
		out.push_back(std::move(r));
		return out;
	}
	for (tref e : jt::get(rs).children())
		out.push_back(json_cmd_result_of(e));
	return out;
}

inline bool json_read_line(std::istream& in, std::string& line,
	size_t max_line, bool& too_long)
{
	line.clear();
	too_long = false;
	std::streambuf* sb = in.rdbuf();
	if (!sb) return false;
	for (;;) {
		std::streambuf::int_type ci = sb->sbumpc();
		if (ci == std::streambuf::traits_type::eof()) {
			in.setstate(std::ios::eofbit);
			// A CR at the limit with no LF after it is a lone CR,
			// so it is one byte too many.
			if (line.size() > max_line) {
				line.pop_back();
				too_long = true;
			}
			return !line.empty() || too_long;
		}
		char c = static_cast<char>(ci);
		if (c == '\n') {
			if (!line.empty() && line.back() == '\r') line.pop_back();
			return true;
		}
		if (too_long) continue;
		if (!line_byte_fits(line.size(), max_line, c)) {
			// The bytes past the limit are dropped, so a long
			// line never sits whole in memory.
			if (line.size() > max_line) line.pop_back();
			too_long = true;
			continue;
		}
		line.push_back(c);
	}
}

inline diagnostics::result<tref> json_parse_line(std::string_view line,
	const format::json::read_options& o)
{
	format::json::read_options r = o;
	r.start = json_parser::wire_line;
	return format::json::tree::get(line, r);
}

inline json_line_answer json_answer_line(std::string_view line,
	const json_request_handler& handle, const json_line_loop_options& o)
{
	using jt = format::json::tree;
	if (line.size() > o.max_line)
		return detail::json_too_long_line(o, line);
	auto parsed = json_parse_line(line, o.read);
	if (!parsed.has_value())
		return detail::json_error_line(o, json_line_fault::no_parse,
			line, parsed.report());
	const tref request = parsed.value();
	if (!request) return {};
	if (!jt::get(request).is_object()) {
		diagnostics::report rep;
		rep.error(diagnostics::code::invalid_argument,
			parser_strings::messages::request_not_object);
		return detail::json_error_line(o, json_line_fault::no_object,
			line, rep);
	}
	if (!handle) {
		diagnostics::report rep;
		rep.error(diagnostics::code::invalid_argument,
			parser_strings::messages::request_no_handler);
		return detail::json_error_line(o, json_line_fault::no_handler,
			line, rep);
	}
	return handle(request);
}

inline int json_line_loop(std::istream& in, std::ostream& out,
	const htref& hello,
	const json_request_handler& handle, const json_line_loop_options& o)
{
	using node_tree = bintree<format::json::node>;
	{
		node_tree::gc_pause pause;
		if (hello && hello->get())
			format::json::write_line(hello->get(), out);
	}
	for (std::string line; ; ) {
		bool too_long = false;
		if (!json_read_line(in, line, o.max_line, too_long)) break;
		bool quit = false;
		{
			node_tree::gc_pause pause;
			const json_line_answer a = too_long
				? detail::json_too_long_line(o, line)
				: json_answer_line(line, handle, o);
			if (a.response) format::json::write_line(a.response, out);
			quit = a.quit;
		}
		// The answer is written and no tref of it is left.
		format::json::tree::gc_if_grown();
		if (quit) break;
	}
	return 0;
}

} // namespace idni
