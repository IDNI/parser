// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "repl_client_evaluator.h"

#include <string>
#include <utility>

#include "format/tgf/tgf_sources.h"
#include "parser_strings.h"
#include "utility/filesystem.h"

namespace idni {

using jt = format::json::tree;
using format::json::string_member;
using rp = tgf_repl_parser;
using tp = tgf_protocol;

// The long name of the command nonterminal @p nt as a JSON string.
static tref command_value(size_t nt) {
	return jt::build_string(tgf_repl_evaluator_base::name_of(nt));
}

// load and parse file carry the file text, not a path: the server never
// reads a path a client gives. A load also carries its used files. False
// with the read error in @p rep.
static bool inline_file(tref& req, diagnostics::report& rep) {
	const std::string* name = string_member(req, tp::cmd);
	const size_t nt = name ? tgf_repl_evaluator_base::command_of(*name) : 0;
	if (nt != rp::load_cmd && nt != rp::parse_file_cmd) return true;
	const std::string* path = string_member(req, tp::file);
	if (!path) return true;
	const bool load = nt == rp::load_cmd;
	tgf_sources<char>::source_bundle texts;
	if (load) {
		// not tgf<char>, whose object holds the grammar loader
		auto collected = tgf_sources<char>::collect_file(*path);
		if (!collected.has_value()) {
			rep.append(collected.report());
			return false;
		}
		texts = std::move(collected).value();
	} else {
		auto text = fs::read(fs::to_path(*path));
		if (!text.has_value()) {
			rep.append(text.report());
			return false;
		}
		texts.main = std::move(text).value();
	}
	trefs r2;
	if (tref id = jt::get(req).find(tp::id); id)
		r2.push_back(jt::build_pair(tp::id, id));
	if (load) {
		r2.push_back(jt::build_pair(tp::cmd,
			command_value(rp::load_cmd)));
		r2.push_back(jt::build_pair(tp::name, jt::build_string(*path)));
		r2.push_back(jt::build_pair(tp::source,
			jt::build_string(texts.main)));
		if (!texts.used.empty()) {
			trefs files;
			for (const auto& [used, text] : texts.used)
				files.push_back(jt::build_pair(used,
					jt::build_string(text)));
			r2.push_back(jt::build_pair(tp::sources,
				jt::build_object(files)));
		}
	} else {
		r2.push_back(jt::build_pair(tp::cmd,
			command_value(rp::parse_cmd)));
		r2.push_back(jt::build_pair(tp::input,
			jt::build_string(texts.main)));
	}
	req = jt::build_object(r2);
	return true;
}

repl_client_evaluator::repl_client_evaluator(std::ostream& o, options op)
	: tgf_client_evaluator_base(o, op)
{
}

const std::string& repl_client_evaluator::session_id() const noexcept {
	return session_id_;
}

tref repl_client_evaluator::state() const {
	return server_state();
}

bool repl_client_evaluator::open_session(const connect_options& client)
{
	attach_ = jt::get(client.open_fields).find(tp::session);
	earlier_header_ = false;
	opening_lines_ = 0;
	session_id_.clear();
	return open(client, attach_ ? tp::attach : tp::new_session);
}

// A fresh session answers with one hello line. An attach answers with the
// lines the session buffered first, so render those and read on to the
// hello. An attach skips a buffered line that is no JSON.
auto repl_client_evaluator::accept_opening(tref resp, diagnostics::report& rep)
	-> opening
{
	const bool earlier = opening_lines_++ != 0;
	if (!resp) return attach_ && earlier ? opening::replay
		: tgf_client_evaluator_base::accept_opening(resp, rep);
	if (opt.json) format::json::write_line(resp, out_);
	const jt& r = jt::get(resp);
	if (!r.is_object()) return attach_ ? opening::replay
		: tgf_client_evaluator_base::accept_opening(resp, rep);
	if (tref hello = r.find(tp::hello); hello && jt::get(hello).is_object()) {
		if (const std::string* s = string_member(hello, tp::session); s)
			session_id_ = *s;
		hello_written_ = opt.json;
		return opening::accept;
	}
	if (!attach_) return tgf_client_evaluator_base::accept_opening(resp, rep);
	// The attach error carries no state and no cmd.
	const std::string* st = string_member(resp, tp::status);
	if (st && *st == status_name(cmd_status::error)
			&& !r.find(tp::state) && !r.find(tp::cmd)) {
		if (tref report = r.find(tp::report); report && !opt.json)
			print_report(format::json::report_of(report));
		rep.error(diagnostics::code::invalid_argument,
			parser_strings::messages::connect_failed);
		return opening::reject;
	}
	keep_state(resp);
	if (opt.json) return opening::replay;
	if (!earlier_header_) {
		out_ << "earlier answers:\n";
		earlier_header_ = true;
	}
	std::vector<cmd_result> results;
	diagnostics::report envelope;
	if (tref rs = r.find(tp::results); rs && jt::get(rs).is_array()) {
		results = json_eval_results_of(resp);
		if (tref e = r.find(tp::report); e)
			envelope = format::json::report_of(e);
	} else results.push_back(json_cmd_result_of(resp));
	render_results(results, envelope);
	return opening::replay;
}

void repl_client_evaluator::render_results(std::vector<cmd_result>& results,
	const diagnostics::report& envelope)
{
	for (const auto& r : results) {
		render_text(r, out_);
		print_report(r.report);
	}
	print_report(envelope);
	out_.flush();
}

diagnostics::result<void> repl_client_evaluator::render_result(
	const cmd_result& result, std::ostream& out)
{
	render_text(result, out);
	return {};
}

void repl_client_evaluator::before_results(std::vector<cmd_result>& results) {
	for (auto& r : results) if (r.cmd.empty()) r.cmd = pending_cmd_;
}

diagnostics::result<void> repl_client_evaluator::prepare_request(
	repl_client_line& line, htref& id)
{
	bintree<format::json::node>::gc_pause pause;
	diagnostics::result<void> res;
	auto parsed = json_parse_line(std::string_view(line), read_);
	// The session answers a line that is no JSON with its own error.
	if (!parsed.has_value() || !parsed.value()
			|| !jt::get(parsed.value()).is_object()) return res;
	tref req = parsed.value();
	if (tref i = jt::get(req).find(tp::id); i) id = jt::geth(i);
	if (!inline_file(req, res.report())) return res;
	if (req == parsed.value()) return res;
	line = jt::get(req).to_str();
	return res;
}

cmd_status repl_client_evaluator::load_grammar(const std::string& path) {
	bintree<format::json::node>::gc_pause pause;
	pending_cmd_ = name_of(rp::load_cmd);
	const std::string req = jt::get(jt::build_object({
		jt::build_pair(tp::cmd, command_value(rp::load_cmd)),
		jt::build_pair(tp::file, jt::build_string(path)) })).to_str();
	if (!opt.json) {
		eval_result answer = request(req, false);
		before_results(answer.results);
		render_results(answer.results, answer.report);
		return answer.status;
	}
	repl_client_line line(req);
	htref id;
	auto ready = prepare_request(line, id);
	if (!ready.has_value()) {
		format::json::write_line(error_response(jt::_null(), ready.report()),
			out_);
		return cmd_status::error;
	}
	std::string answer;
	auto sent = exchange(std::string_view(line), answer);
	if (!sent.has_value()) {
		report.append(std::move(sent).report());
		return cmd_status::error;
	}
	out_ << answer << '\n' << std::flush;
	auto parsed = json_parse_line(answer, read_);
	const std::string* st = parsed.has_value() && parsed.value()
		? string_member(parsed.value(), tp::status) : nullptr;
	return st ? status_of(*st) : cmd_status::error;
}

int repl_client_evaluator::run_json(std::istream& in) {
	return run_json(in, out_);
}

diagnostics::result<repl_client_request> repl_client_evaluator::request_of(
	const trv& statement)
{
	bintree<format::json::node>::gc_pause pause;
	pending_cmd_ = name_of(statement | trv::nonterminal);
	diagnostics::report rep;
	tref req = command_request(statement, rep);
	// a text that does not decode is never sent
	if (rep.has_error()) {
		diagnostics::result<repl_client_request> failed;
		failed.report().append(std::move(rep));
		return failed;
	}
	return diagnostics::result<repl_client_request>(repl_client_request{
		repl_client_line(jt::get(req).to_str()), false });
}

tref repl_client_evaluator::command_request(const trv& n,
	diagnostics::report& rep)
{
	const auto nt = n | trv::nonterminal;
	trefs req{ jt::build_pair(tp::cmd, command_value(nt)) };
	auto add = [&req](const char* key, std::string_view text) {
		req.push_back(jt::build_pair(key, jt::build_string(text)));
	};
	switch (nt) {
	case rp::parse_cmd: {
		auto i = n | rp::parse_input;
		std::string input;
		if (auto seq = i | rp::parse_input_char_seq; seq.has_value())
			input = seq | trv::terminals;
		else if (auto qs = i | rp::quoted_string; qs.has_value())
			input = unquote(qs | trv::terminals, rep);
		add(tp::input, input);
		break;
	}
	case rp::parse_file_cmd:
	case rp::load_cmd: {
		auto fn = n | rp::filename;
		add(tp::file, unquote(fn | trv::terminals, rep));
		break;
	}
	case rp::start_cmd:
	case rp::igrammar_cmd:
	case rp::unreachable_cmd: {
		auto sym = n | rp::symbol;
		if (sym.has_value())
			add(tp::symbol, sym | trv::terminals);
		break;
	}
	case rp::help_cmd: {
		auto h = n | rp::help_arg;
		if (h.has_value())
			add(tp::command, name_of(
				h | trv::only_child | trv::nonterminal));
		break;
	}
	case rp::get_cmd:
		if (auto name = option_name(n); !name.empty())
			add(tp::option, name);
		break;
	// The client knows no option kind, so the server reads the text.
	case rp::set_cmd:
	case rp::add_cmd:
	case rp::del_cmd:
		add(tp::option, option_name(n));
		add(tp::text, option_text(n));
		break;
	case rp::toggle_cmd:
	case rp::enable_cmd:
	case rp::disable_cmd:
		add(tp::option, option_name(n));
		break;
	default:
		// grammar, reload, version, license, quit and clear carry no
		// field beyond cmd.
		break;
	}
	return jt::build_object(req);
}

} // namespace idni
