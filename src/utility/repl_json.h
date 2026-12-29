// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REPL_JSON_H__
#define __IDNI__PARSER__UTILITY__REPL_JSON_H__

#include <cstddef>
#include <functional>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include "utility/diagnostics.h"
#include "utility/line_break.h"
#include "utility/repl_result.h"
#include "format/json/json.h"

namespace idni {

/// The fields of the JSON wire of a REPL: a request, an answer and the
/// requests that are not REPL commands.
struct repl_json_keys {
	static constexpr const char* id = "id";
	static constexpr const char* cmd = "cmd";
	static constexpr const char* status = "status";
	static constexpr const char* result = "result";
	static constexpr const char* results = "results";
	static constexpr const char* state = "state";
	static constexpr const char* report = "report";
	static constexpr const char* src = "src";
	static constexpr const char* eval = "eval";
	static constexpr const char* hello = "hello";
	static constexpr const char* protocol = "protocol";
	static constexpr const char* version = "version";
};

/// The longest request line of the JSON wire.
inline constexpr size_t repl_json_max_line = 16u * 1024 * 1024;

/// Wire name of @p s: "ok", "error", "incomplete" or "quit".
const char* cmd_status_name(cmd_status s);

/// {"cmd","status","result","report"} of one statement.
tref json_cmd_value(const cmd_result& r);

/// {"id","status","results":[...],"state","report"} of one eval request.
tref json_eval_response(tref id, const eval_result& er, tref state);

/// {"cmd","status","result","state","report"}, after "id" when @p id is
/// not nullptr.
tref json_result_response(cmd_status status, const std::string& cmd,
	tref result, tref state, const diagnostics::report& report,
	tref id = nullptr);

/// {"id","status","state","report"} of a request that runs no command.
tref json_status_response(tref id, cmd_status status, tref state,
	const diagnostics::report& report);

/// json_status_response with cmd_status::error.
tref json_error_response(tref id, tref state,
	const diagnostics::report& report);

/// {"hello":@p hello,"state":@p state}, the first line of a session.
tref json_hello_line(tref hello, tref state);

/// {"id","cmd":"hello","status":"ok","hello","state"}, the answer to a
/// hello request.
tref json_hello_response(tref id, tref hello, tref state);

/// The cmd_result of one {"cmd","status","result","report"} object. A
/// missing member keeps its default. A "status" that is no string is
/// cmd_status::error.
cmd_result json_cmd_result_of(tref value);

/// The results of an eval response. A response with no "results" array
/// gives one error result with its "report".
std::vector<cmd_result> json_eval_results_of(tref response);

/// Read one line of at most @p max_line bytes into @p line. The bytes
/// past the limit are dropped up to the next newline and set
/// @p too_long. One CR right before the newline does not count toward
/// the limit and is not part of the line, but a lone CR is a byte of
/// the line. The read returns false only at the end of @p in
/// with no line.
bool json_read_line(std::istream& in, std::string& line,
	size_t max_line, bool& too_long);

/// Parse one wire line with the start symbol wire_line and the limits and
/// read rules of @p o. A line of only whitespace gives nullptr, a line with
/// a value gives its tree.
diagnostics::result<tref> json_parse_line(std::string_view line,
	const format::json::read_options& o = {});

/// The answer of one request and true when it ends the session.
struct json_line_answer {
	tref response = nullptr;
	bool quit = false;
};

/// Answers one request, a JSON object.
using json_request_handler = std::function<json_line_answer(tref request)>;

/// The kind of a bad request line that the loop answers itself.
enum class json_line_fault {
	no_parse,   ///< The line is no JSON value or breaks a read limit.
	no_object,  ///< The line is a JSON value but no object.
	too_long,   ///< The line is longer than the line limit.
	no_handler, ///< The line is an object, but no request handler is set.
};

/// Answers one bad request line. @p report holds the error of the loop.
using json_fault_handler = std::function<json_line_answer(
	json_line_fault fault, std::string_view line,
	const diagnostics::report& report)>;

struct json_line_loop_options {
	size_t max_line = repl_json_max_line;
	/// The read of each line, for example its depth limit. A line that
	/// breaks a limit gives an error line with "id" null.
	format::json::read_options read{};
	/// The "state" of an error line that the loop writes itself.
	std::function<tref()> state{};
	/// The answer of a bad line, in place of the error line with "id"
	/// null. A null response writes no line. A too_long line of
	/// json_line_loop holds only its first max_line bytes.
	json_fault_handler fault_answer{};
};

/// The answer of one request line. A blank line gives no response. A bad line
/// (no JSON object, or over the line limit) gives the answer of o.fault_answer,
/// else an error line with "id" null. Else @p handle answers the parsed line.
json_line_answer json_answer_line(std::string_view line,
	const json_request_handler& handle, const json_line_loop_options& o);

/// Writes @p hello, then one answer line for each request line, up to the
/// end of @p in or a quit answer. A null @p hello writes no hello line.
/// Gives 0.
int json_line_loop(std::istream& in, std::ostream& out, const htref& hello,
	const json_request_handler& handle, const json_line_loop_options& o);

} // namespace idni

#include "repl_json.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__REPL_JSON_H__
