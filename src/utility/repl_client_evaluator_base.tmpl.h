// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_TMPL_H__
#define __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_TMPL_H__

#include "repl_client_evaluator_base.h"
#include "parser_strings.h"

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
	for (;;) {
		const opening action = accept_opening(first ? first->get() : nullptr, rep);
		if (action == opening::reject) return fail();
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
		if (!parsed.has_value() || !parsed.value()) {
			rep.append(std::move(parsed).report());
			return fail();
		}
		first = jt::geth(parsed.value());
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

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_TMPL_H__
