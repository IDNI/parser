// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "line_client.h"

#include <string>
#include <string_view>
#include <utility>

#include "parser_strings.h"

namespace idni {

namespace {

namespace json = format::json;
using messages = parser_strings::messages;

// One line of @p link as JSON. @p timeout is the message of a read that
// ends at the time limit.
diagnostics::result<htref> read_json_line(line_transport& link,
	const json::read_options& read, std::string_view timeout)
{
	diagnostics::result<htref> r;
	std::string line;
	const read_status got = link.read_line(line);
	if (got == read_status::timeout)
		return r.with_error(diagnostics::code::io_error, timeout);
	if (got == read_status::too_long)
		return r.with_error(diagnostics::code::out_of_range,
			messages::net_line_too_long);
	if (got == read_status::stopped)
		return r.with_error(diagnostics::code::stopped,
			messages::net_read_stopped);
	if (got != read_status::ok)
		return r.with_error(diagnostics::code::io_error,
			messages::net_connection_lost);
	auto parsed = json::tree::get(std::string_view(line), read);
	if (!parsed.has_value()) {
		r.merge(std::move(parsed));
		return r;
	}
	return r.with_value(json::tree::geth(parsed.value()));
}

// The members of the object @p v as JSON text with no braces.
std::string members(tref v) {
	const std::string text = json::tree::get(v).to_str();
	return text.size() > 2 ? text.substr(1, text.size() - 2) : std::string();
}

// The nonce of the challenge line @p v: its only member "challenge" with
// 64 lowercase hex digits. Empty when @p v is no challenge line.
std::string challenge_nonce(tref v) {
	const std::string* n = json::string_member(v, "challenge");
	if (!n || n->size() != 64
			|| n->find_first_not_of("0123456789abcdef") != std::string::npos
			|| members(v) != "\"challenge\":\"" + *n + "\"")
		return {};
	return *n;
}

// The proof fields of the answer to the challenge of @p link.
diagnostics::result<htref> answer(line_transport& link,
	const connect_options& opt)
{
	diagnostics::result<htref> r;
	auto line = read_json_line(link, opt.read,
		messages::net_challenge_missing);
	if (!line.has_value()) return line;
	const std::string nonce = challenge_nonce(line.value()->get());
	if (nonce.empty())
		return r.with_error(diagnostics::code::invalid_argument,
			messages::net_challenge_expected);
	auto fields = opt.answer_challenge(nonce);
	if (!fields.has_value()) return fields;
	if (!fields.value() || !fields.value()->get()
			|| !json::tree::get(fields.value()).is_object())
		return r.with_error(diagnostics::code::invalid_argument,
			messages::net_challenge_answer_not_object);
	return fields;
}

} // namespace

diagnostics::result<std::unique_ptr<line_transport>> line_client_open(
	const connect_options& opt, std::string_view cmd, htref& hello)
{
	line_limits first = opt.limits;
	first.timeout_seconds = opt.limits.connect_timeout_seconds;
	auto connected = line_connect(opt.target, first);
	if (!connected.has_value()) return connected;
	diagnostics::result<std::unique_ptr<line_transport>> r;
	std::unique_ptr<line_transport> link = std::move(connected.value());
	r.merge(std::move(connected));

	htref proof;
	if (opt.answer_challenge) {
		auto fields = answer(*link, opt);
		if (!fields.has_value()) {
			link->close();
			r.merge(std::move(fields));
			return r;
		}
		proof = fields.value();
	}
	std::string line = "{\"cmd\":"
		+ json::tree::get(json::tree::build_string(cmd)).to_str();
	for (const htref& part : { opt.open_fields, proof }) {
		if (!part || !part->get()) continue;
		const std::string text = members(part->get());
		if (!text.empty()) line += ',' + text;
	}
	line += '}';
	if (!r.merge_ok(link->send_line(line))) {
		link->close();
		return r;
	}

	auto answer_line = read_json_line(*link, opt.read,
		messages::net_read_timeout);
	if (!answer_line.has_value()) {
		link->close();
		r.merge(std::move(answer_line));
		return r;
	}
	// A client with no answer must not take the challenge as its hello.
	if (!challenge_nonce(answer_line.value()->get()).empty()) {
		link->close();
		return r.with_error(diagnostics::code::invalid_argument,
			messages::net_challenge_unexpected);
	}
	hello = answer_line.value();
	link->set_limits(opt.limits);
	return r.with_value(std::move(link));
}

} // namespace idni
