// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_TMPL_H__
#define __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_TMPL_H__

#include "repl_client_evaluator_base.h"
#include "parser_strings.h"
#include <limits>

namespace idni {

template <typename P, size_t S, typename O, typename E>
template <typename... Args>
repl_client_evaluator_base<P, S, O, E>::repl_client_evaluator_base(
	std::ostream& out, Args&&... args)
	: E(std::forward<Args>(args)...), out_(out) {}

template <typename P, size_t S, typename O, typename E>
repl_client_evaluator_base<P, S, O, E>::~repl_client_evaluator_base() {
	close();
}

template <typename P, size_t S, typename O, typename E>
diagnostics::result<std::unique_ptr<line_transport>>
repl_client_evaluator_base<P, S, O, E>::open_transport(
	const connect_options& client, std::string_view command, htref& first)
{
	return line_client_open(client, command, first);
}

template <typename P, size_t S, typename O, typename E>
auto repl_client_evaluator_base<P, S, O, E>::accept_opening(
	tref response, diagnostics::report& rep) -> opening
{
	using jt = format::json::tree;
	if (response && jt::get(response).is_object()) {
		if (tref hello = jt::get(response).find(repl_json_keys::hello);
				hello && jt::get(hello).is_object()) return opening::accept;
		if (tref r = jt::get(response).find(repl_json_keys::report))
			rep.append(format::json::report_of(r));
	}
	rep.error(diagnostics::code::invalid_argument,
		parser_strings::messages::connect_failed);
	return opening::reject;
}

template <typename P, size_t S, typename O, typename E>
void repl_client_evaluator_base<P, S, O, E>::open_failed(
	diagnostics::report&) {}

template <typename P, size_t S, typename O, typename E>
bool repl_client_evaluator_base<P, S, O, E>::open(
	const connect_options& client, std::string_view command)
{
	using jt = format::json::tree;
	bintree<format::json::node>::gc_pause pause;
	close();
	hello_.reset();
	hello_written_ = false;
	next_id_ = 1;
	state_ = jt::geth(jt::build_object({}));
	read_ = client.read;
	diagnostics::report rep;
	const auto fail = [&] {
		close();
		if (!rep.has_error()) rep.error(diagnostics::code::invalid_argument,
			parser_strings::messages::connect_failed);
		open_failed(rep);
		this->report.append(std::move(rep));
		return false;
	};
	htref first;
	auto opened = open_transport(client, command, first);
	rep.append(std::move(opened.report()));
	if (!opened.has_value()) return fail();
	link_ = std::move(opened).value();
	if (!link_) return fail();
	for (diagnostics::report unreadable; ; ) {
		const opening action = accept_opening(first ? first->get() : nullptr, rep);
		if (action == opening::reject) {
			rep.append(std::move(unreadable));
			return fail();
		}
		unreadable = {};
		if (action == opening::accept) {
			hello_ = first;
			if (first) keep_state(first->get());
			this->report.append(std::move(rep));
			return true;
		}
		std::string line;
		const read_status got = link_->read_line(line);
		if (got != read_status::ok) {
			read_failed(rep, got);
			return fail();
		}
		auto parsed = json_parse_line(line, read_);
		if (parsed.has_value() && parsed.value()) first = jt::geth(parsed.value());
		else {
			first.reset();
			unreadable = std::move(parsed).report();
		}
	}
}

template <typename P, size_t S, typename O, typename E>
void repl_client_evaluator_base<P, S, O, E>::read_failed(
	diagnostics::report& rep, read_status status)
{
	using messages = parser_strings::messages;
	if (status == read_status::timeout)
		rep.error(diagnostics::code::io_error, messages::net_read_timeout);
	else if (status == read_status::too_long)
		rep.error(diagnostics::code::out_of_range, messages::net_line_too_long);
	else if (status == read_status::stopped)
		rep.error(diagnostics::code::stopped, messages::net_read_stopped);
	else rep.error(diagnostics::code::io_error, messages::connection_gone);
}

template <typename P, size_t S, typename O, typename E>
diagnostics::result<void> repl_client_evaluator_base<P, S, O, E>::exchange(
	std::string_view line, std::string& answer)
{
	diagnostics::result<void> result;
	if (!link_) return result.with_error(diagnostics::code::io_error,
		parser_strings::messages::connection_gone);
	auto sent = link_->send_line(line);
	if (!sent.has_value()) {
		for (const auto& node : sent.report().nodes())
			if (node.tag == diagnostics::code::io_error) {
				close();
				break;
			}
		return sent;
	}
	result.report().append(std::move(sent).report());
	const read_status got = link_->read_line(answer);
	if (got != read_status::ok) {
		read_failed(result.report(), got);
		close();
		return result;
	}
	{
		bintree<format::json::node>::gc_pause pause;
		auto parsed = json_parse_line(answer, read_);
		if (parsed.has_value() && parsed.value()
				&& format::json::tree::get(parsed.value()).is_object()) {
			keep_state(parsed.value());
			const std::string* status = format::json::string_member(
				parsed.value(), repl_json_keys::status);
			if (status && *status == cmd_status_name(cmd_status::quit)) close();
		}
	}
	return result.with_value();
}

template <typename P, size_t S, typename O, typename E>
tref repl_client_evaluator_base<P, S, O, E>::server_state() const {
	return state_->get();
}

template <typename P, size_t S, typename O, typename E>
line_transport* repl_client_evaluator_base<P, S, O, E>::transport() {
	return link_.get();
}

template <typename P, size_t S, typename O, typename E>
void repl_client_evaluator_base<P, S, O, E>::close() {
	source_.clear();
	if (!link_) return;
	link_->close();
	link_.reset();
}

template <typename P, size_t S, typename O, typename E>
void repl_client_evaluator_base<P, S, O, E>::keep_state(tref response) {
	using jt = format::json::tree;
	if (tref state = jt::get(response).find(repl_json_keys::state);
			state && jt::get(state).is_object()) state_ = jt::geth(state);
}

template <typename P, size_t S, typename O, typename E>
void repl_client_evaluator_base<P, S, O, E>::on_parsed(typename P::result& parsed) {
	auto input = parsed.get_input();
	source_.assign(input.begin(), input.end());
}

template <typename P, size_t S, typename O, typename E>
int64_t repl_client_evaluator_base<P, S, O, E>::next_request_id() {
	const int64_t id = next_id_;
	next_id_ = id == std::numeric_limits<int64_t>::max() ? 1 : id + 1;
	return id;
}

template <typename P, size_t S, typename O, typename E>
repl_client_line repl_client_evaluator_base<P, S, O, E>::eval_line(std::string_view text) {
	using jt = format::json::tree;
	auto built = jt::get(jt::build_object({
		jt::build_pair(repl_json_keys::id, jt::build_integer(next_request_id())),
		jt::build_pair(repl_json_keys::cmd, jt::build_string(repl_json_keys::eval)),
		jt::build_pair(repl_json_keys::src, jt::build_string(text)) })).to_str();
	return repl_client_line(built.begin(), built.end());
}

template <typename P, size_t S, typename O, typename E>
diagnostics::result<repl_client_request>
repl_client_evaluator_base<P, S, O, E>::request_of(const trv& statement) {
	const auto& [begin, end] = P::tree::get(statement.values().front()).value.second;
	if (begin > end || end > source_.size())
		return diagnostics::error<repl_client_request>(diagnostics::code::out_of_range,
			parser_strings::messages::statement_outside_input);
	return diagnostics::result<repl_client_request>(repl_client_request{ eval_line(
		std::string_view(source_).substr(begin, end - begin)), true });
}

template <typename P, size_t S, typename O, typename E>
diagnostics::result<void> repl_client_evaluator_base<P, S, O, E>::prepare_request(
	repl_client_line&, htref&)
{
	return {};
}

template <typename P, size_t S, typename O, typename E>
void repl_client_evaluator_base<P, S, O, E>::before_results(std::vector<cmd_result>&) {}

template <typename P, size_t S, typename O, typename E>
void repl_client_evaluator_base<P, S, O, E>::after_result(const cmd_result&, bool) {}

template <typename P, size_t S, typename O, typename E>
void repl_client_evaluator_base<P, S, O, E>::bad_answer(diagnostics::report& rep) {
	if (!rep.has_error()) rep.error(diagnostics::code::parse_error,
		parser_strings::messages::answer_without_result);
}

template <typename P, size_t S, typename O, typename E>
eval_result repl_client_evaluator_base<P, S, O, E>::request(
	std::string_view line, bool eval)
{
	using jt = format::json::tree;
	bintree<format::json::node>::gc_pause pause;
	eval_result result;
	const auto fail = [&](diagnostics::report rep, cmd_status status) {
		result.status = status;
		cmd_result failed;
		failed.status = status;
		failed.report = std::move(rep);
		result.results.push_back(std::move(failed));
		return std::move(result);
	};
	repl_client_line prepared(line.begin(), line.end());
	htref id;
	auto ready = prepare_request(prepared, id);
	if (!ready.has_value()) return fail(std::move(ready).report(), cmd_status::error);
	std::string answer;
	auto exchanged = exchange(std::string_view(prepared), answer);
	if (!exchanged.has_value()) return fail(std::move(exchanged).report(),
		link_ ? cmd_status::error : cmd_status::quit);
	auto parsed = json_parse_line(answer, read_);
	if (!parsed.has_value() || !parsed.value() || !jt::get(parsed.value()).is_object()) {
		auto rep = std::move(parsed).report();
		bad_answer(rep);
		return fail(std::move(rep), cmd_status::error);
	}
	const tref response = parsed.value();
	const std::string* status = format::json::string_member(response, repl_json_keys::status);
	if (status) result.status = this->status_of(*status);
	const tref results = jt::get(response).find(repl_json_keys::results);
	if (eval || results) result.results = json_eval_results_of(response);
	else result.results.push_back(json_cmd_result_of(response));
	if (result.results.empty()) {
		cmd_result failed;
		failed.status = cmd_status::error;
		bad_answer(failed.report);
		result.results.push_back(std::move(failed));
	}
	if (results && jt::get(results).is_array())
		if (tref rep = jt::get(response).find(repl_json_keys::report))
			result.report = format::json::report_of(rep);
	result.report.append(std::move(ready).report());
	result.report.append(std::move(exchanged).report());
	if (result.status != cmd_status::quit)
		for (const auto& r : result.results) {
			if (r.status == cmd_status::quit) { result.status = cmd_status::quit; break; }
			if (r.status == cmd_status::error) result.status = cmd_status::error;
		}
	if (result.status == cmd_status::quit) close();
	return result;
}

template <typename P, size_t S, typename O, typename E>
eval_result repl_client_evaluator_base<P, S, O, E>::eval_request(std::string_view text) {
	bintree<format::json::node>::gc_pause pause;
	auto line = eval_line(text);
	return request(std::string_view(line), true);
}

template <typename P, size_t S, typename O, typename E>
cmd_result repl_client_evaluator_base<P, S, O, E>::run_statement(const trv& statement) {
	bintree<format::json::node>::gc_pause pause;
	auto line = request_of(statement);
	if (!line.has_value()) {
		cmd_result failed;
		failed.status = cmd_status::error;
		failed.report = std::move(line).report();
		return failed;
	}
	auto& prepared = line.value();
	eval_result answer = request(std::string_view(prepared.line), prepared.eval);
	answer.report.append(std::move(line).report());
	const bool quit = answer.status == cmd_status::quit;
	before_results(answer.results);
	if (answer.results.empty()) {
		cmd_result failed;
		failed.status = cmd_status::error;
		bad_answer(failed.report);
		answer.results.push_back(std::move(failed));
	}
	for (size_t i = 0; i < answer.results.size(); ++i) {
		auto& result = answer.results[i];
		auto rendered = render_result(result, out_);
		if (!rendered.has_value()) result.status = cmd_status::error;
		result.report.append(std::move(rendered).report());
		const bool last = i + 1 == answer.results.size()
			|| result.status == cmd_status::quit
			|| (this->opt.stop_on_error && result.status == cmd_status::error);
		if (!last) this->print_report(result.report);
		after_result(result, last);
		if (last) {
			result.report.append(std::move(answer.report));
			if (quit) result.status = cmd_status::quit;
			out_.flush();
			return std::move(result);
		}
	}
	return {};
}

template <typename P, size_t S, typename O, typename E>
int repl_client_evaluator_base<P, S, O, E>::run_json(std::istream& in, std::ostream& out) {
	using jt = format::json::tree;
	if (hello_ && !hello_written_) {
		format::json::write_line(hello_->get(), out);
		hello_written_ = true;
	}
	for (repl_client_line line; ; ) {
		bool too_long = false;
		if (!json_read_line(in, line, repl_json_max_line, too_long)) break;
		if (!too_long && line.find_first_not_of(" \t\r") == repl_client_line::npos) continue;
		diagnostics::result<void> sent;
		htref id;
		if (too_long) sent.error(diagnostics::code::out_of_range,
			parser_strings::messages::line_too_long);
		else sent = prepare_request(line, id);
		std::string answer;
		if (sent.has_value()) sent = exchange(std::string_view(line), answer);
		if (!sent.has_value()) {
			if (!link_) return 1;
			{
				bintree<format::json::node>::gc_pause pause;
				format::json::write_line(json_error_response(
					id ? id->get() : jt::_null(),
					server_state(), sent.report()), out);
			}
			jt::gc_if_grown();
			continue;
		}
		{
			bintree<format::json::node>::gc_pause pause;
			auto parsed = json_parse_line(answer, read_);
			if (!parsed.has_value() || !parsed.value() || !jt::get(parsed.value()).is_object()) {
				auto rep = std::move(parsed).report();
				bad_answer(rep);
				format::json::write_line(json_error_response(
					id ? id->get() : jt::_null(), server_state(), rep), out);
			} else out << answer << '\n' << std::flush;
		}
		jt::gc_if_grown();
		if (!link_) return 0;
	}
	return 0;
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_TMPL_H__
