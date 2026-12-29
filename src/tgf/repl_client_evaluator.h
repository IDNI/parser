// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TGF__REPL_CLIENT_EVALUATOR_H__
#define __IDNI__PARSER__TGF__REPL_CLIENT_EVALUATOR_H__

#include <cstddef>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include "net/line_client.h"
#include "tgf_repl_evaluator_base.h"
#include "utility/diagnostics.h"
#include "utility/repl_client_evaluator_base.h"
#include "format/json/json.h"

namespace idni {

using tgf_client_evaluator_base = repl_client_evaluator_base<tgf_repl_parser,
	tgf_repl_parser::statement, tgf_repl_options, tgf_repl_evaluator_base>;

/// The evaluator of repl<> and repl_ftxui<> for a client of tgf serve. It
/// parses each REPL line, runs each statement in a server session and
/// writes the answer as text, or as JSON lines with the json option.
struct repl_client_evaluator : tgf_client_evaluator_base {
	repl_client_evaluator(std::ostream& out, options o);

	/// Connect to @p client.target and start a new session, or attach to
	/// the session that the member "session" of client.open_fields names.
	/// An attach first prints the buffered answers. On failure the error
	/// is in the report of take_report().
	bool open_session(const connect_options& client);
	/// The id of the session, for the attach-again message.
	const std::string& session_id() const noexcept;
	/// Read the grammar file @p path and load its text into the session.
	/// The answer prints like the answer of `load`.
	cmd_status load_grammar(const std::string& path);
	using tgf_client_evaluator_base::run_json;
	/// Send each line of @p in as one request and write each answer as one
	/// line. Returns at the end of @p in or after a quit answer.
	int run_json(std::istream& in);

protected:
	tref state() const override;
	opening accept_opening(tref response, diagnostics::report& rep) override;
	diagnostics::result<repl_client_request> request_of(
		const trv& statement) override;
	diagnostics::result<void> prepare_request(repl_client_line& line,
		htref& id) override;
	void before_results(std::vector<cmd_result>& results) override;
	diagnostics::result<void> render_result(const cmd_result& result,
		std::ostream& out) override;

private:
	/// Print the results of one answer as text, with their reports.
	void render_results(std::vector<cmd_result>& results,
		const diagnostics::report& envelope);
	/// One structured JSON request for one parsed REPL statement. A bad
	/// escape in a quoted text goes to @p rep.
	static tref command_request(const trv& statement,
		diagnostics::report& rep);

	std::string session_id_;
	/// The command name for an answer that carries no "cmd".
	std::string pending_cmd_;
	bool attach_ = false;
	bool earlier_header_ = false;
	size_t opening_lines_ = 0;
};

} // namespace idni

#endif // __IDNI__PARSER__TGF__REPL_CLIENT_EVALUATOR_H__
