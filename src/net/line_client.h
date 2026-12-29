// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__LINE_CLIENT_H__
#define __IDNI__PARSER__NET__LINE_CLIENT_H__

#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "net/line_address.h"
#include "net/line_transport.h"
#include "format/json/json.h"

namespace idni {

/// The settings of one client run.
struct connect_options {
	connect_target target{};
	/// Plain fields of the first line, after "cmd". For example an
	/// "attach" and its "session" id.
	htref open_fields = format::json::tree::geth(
		format::json::tree::build_object({}));
	/// Set, the client reads the challenge line of the server first. This
	/// function gets the nonce as the 64 hex characters of that line, and
	/// gives the object of proof fields that follow open_fields.
	std::function<diagnostics::result<htref>(std::string_view nonce)>
		answer_challenge{};
	/// The limits of each answer. The first answer also keeps max_line,
	/// and it waits for limits.connect_timeout_seconds.
	line_limits limits{};
	/// The limits and the rules of the read of the first answer, for
	/// example max_depth. A later answer goes to the caller as text.
	format::json::read_options read{};
	/// Read JSON requests on stdin and write each reply as one line.
	bool json = false;
	bool colors = true;
	/// The plain terminal REPL, not FTXUI.
	bool legacy_repl = false;
};

/// Connect to opt.target and send the first line: "cmd" is @p cmd, then
/// the members of opt.open_fields and of the answer to the challenge. The
/// value is the open transport, with opt.limits.
/// The first answer of the server goes into @p hello.
diagnostics::result<std::unique_ptr<line_transport>> line_client_open(
	const connect_options& opt, std::string_view cmd, htref& hello);

} // namespace idni

#endif // __IDNI__PARSER__NET__LINE_CLIENT_H__
