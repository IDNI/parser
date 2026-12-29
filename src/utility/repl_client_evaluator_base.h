// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_H__
#define __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_H__

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net/line_client.h"
#include "net/line_transport.h"
#include "utility/repl_evaluator_base.h"

namespace idni {

/// The storage of one request line and of the parsed source.
using repl_client_line = std::string;

/// One line for the server, with the kind of answer that it expects.
struct repl_client_request {
	repl_client_line line;
	bool eval = true;
};

template <typename P, size_t S, typename O = repl_base_options,
	typename E = repl_evaluator_base<P, S, O>>
struct repl_client_evaluator_base : E {
	static_assert(std::derived_from<E, repl_evaluator_base<P, S, O>>);
	using trv = typename E::trv;
	enum class opening { accept, replay, reject };

	template <typename... Args>
	explicit repl_client_evaluator_base(std::ostream& out, Args&&... args);
	~repl_client_evaluator_base() override;

	bool open(const connect_options& client, std::string_view command = "new");
	int run_json(std::istream& in, std::ostream& out);

protected:
	virtual diagnostics::result<std::unique_ptr<line_transport>> open_transport(
		const connect_options& client, std::string_view command, htref& first);
	/// @p response is nullptr for an opening line that is no JSON.
	virtual opening accept_opening(tref response, diagnostics::report& rep);
	virtual void open_failed(diagnostics::report& rep);
	virtual diagnostics::result<repl_client_request> request_of(const trv& statement);
	/// Sets @p id to the id of the request when the hook reads it.
	virtual diagnostics::result<void> prepare_request(repl_client_line& line,
		htref& id);
	virtual void before_results(std::vector<cmd_result>& results);
	virtual diagnostics::result<void> render_result(
		const cmd_result& result, std::ostream& out) = 0;
	virtual void after_result(const cmd_result& result, bool last);
	void on_parsed(typename P::result& parsed) override;
	cmd_result run_statement(const trv& statement) override;

	diagnostics::result<void> exchange(std::string_view line, std::string& answer);
	eval_result request(std::string_view line, bool eval);
	eval_result eval_request(std::string_view text);
	int64_t next_request_id();
	tref server_state() const;
	line_transport* transport();
	void close();
	void keep_state(tref response);

	std::ostream& out_;
	htref hello_;
	format::json::read_options read_{};
	bool hello_written_ = false;

private:
	repl_client_line eval_line(std::string_view text);
	static void bad_answer(diagnostics::report& rep);
	static void read_failed(diagnostics::report& rep, read_status status);
	repl_client_line source_;
	int64_t next_id_ = 1;
	std::unique_ptr<line_transport> link_;
	htref state_ = format::json::tree::geth(
		format::json::tree::build_object({}));
};

} // namespace idni

#include "repl_client_evaluator_base.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_H__
