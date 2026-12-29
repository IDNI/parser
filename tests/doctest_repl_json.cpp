// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/repl_json.h"
#include "testing.h"

#include <cmath>
#include <sstream>
#include <string>
#include <vector>

using namespace idni;

using jt = idni::format::json::tree;

static std::string text(tref t) { return jt::get(t).to_str(); }

static const std::string& empty_report() {
	static const std::string s =
		text(jt::build_report(diagnostics::report{}, true));
	return s;
}

static diagnostics::report one_error() {
	diagnostics::report r;
	r.error(diagnostics::code::invalid_argument, "bad");
	return r;
}

TEST_SUITE("repl json: responses") {
	TEST_CASE("cmd_status_name gives the wire names") {
		CHECK(std::string(cmd_status_name(cmd_status::ok)) == "ok");
		CHECK(std::string(cmd_status_name(cmd_status::error)) == "error");
		CHECK(std::string(cmd_status_name(cmd_status::incomplete))
			== "incomplete");
		CHECK(std::string(cmd_status_name(cmd_status::quit)) == "quit");
	}

	TEST_CASE("json_cmd_value") {
		cmd_result r;
		r.cmd = "parse";
		CHECK(text(json_cmd_value(r)) == "{\"cmd\":\"parse\","
			"\"status\":\"ok\",\"result\":{},\"report\":"
			+ empty_report() + "}");
	}

	TEST_CASE("json_eval_response") {
		eval_result er;
		er.status = cmd_status::error;
		cmd_result r;
		r.cmd = "get";
		r.status = cmd_status::error;
		er.results.push_back(r);
		const tref state = jt::build_object({});
		CHECK(text(json_eval_response(jt::build_integer(1), er, state))
			== "{\"id\":1,\"status\":\"error\",\"results\":["
			"{\"cmd\":\"get\",\"status\":\"error\",\"result\":{},"
			"\"report\":" + empty_report() + "}],\"state\":{},"
			"\"report\":" + empty_report() + "}");
	}

	TEST_CASE("json_result_response with and without id") {
		const tref state = jt::build_object({});
		const std::string tail = "\"cmd\":\"load\",\"status\":\"ok\","
			"\"result\":true,\"state\":{},\"report\":"
			+ empty_report() + "}";
		CHECK(text(json_result_response(cmd_status::ok, "load",
			jt::_true(), state, diagnostics::report{}))
			== "{" + tail);
		CHECK(text(json_result_response(cmd_status::ok, "load",
			jt::_true(), state, diagnostics::report{},
			jt::build_string("a"))) == "{\"id\":\"a\"," + tail);
	}

	TEST_CASE("json_status_response and json_error_response") {
		const tref state = jt::build_object({});
		const auto rep = one_error();
		const std::string report = text(jt::build_report(rep, true));
		CHECK(text(json_status_response(jt::_null(),
			cmd_status::incomplete, state, rep))
			== "{\"id\":null,\"status\":\"incomplete\",\"state\":{},"
			"\"report\":" + report + "}");
		CHECK(text(json_error_response(jt::_null(), state, rep))
			== "{\"id\":null,\"status\":\"error\",\"state\":{},"
			"\"report\":" + report + "}");
	}

	TEST_CASE("json_hello_line and json_hello_response") {
		const tref hello = jt::build_object({
			jt::build_pair(repl_json_keys::protocol,
				jt::build_integer(1)) });
		const tref state = jt::build_object({});
		CHECK(text(json_hello_line(hello, state))
			== "{\"hello\":{\"protocol\":1},\"state\":{}}");
		CHECK(text(json_hello_response(jt::build_integer(7), hello,
			state)) == "{\"id\":7,\"cmd\":\"hello\",\"status\":\"ok\","
			"\"hello\":{\"protocol\":1},\"state\":{}}");
	}
}

// Answers {"id","seen":<request>} and quits on {"cmd":"quit"}. The value
// of each "key" member goes into @p taken.
static json_request_handler echo(std::vector<std::string>& taken) {
	return [&taken](tref q) {
		if (const std::string* k = format::json::string_member(q, "key"))
			taken.push_back(*k);
		tref id = jt::get(q).find("id");
		const std::string* cmd = format::json::string_member(q, "cmd");
		return json_line_answer{ jt::build_object({
			jt::build_pair("id", id ? id : jt::_null()),
			jt::build_pair("seen", q) }),
			cmd && *cmd == "quit" };
	};
}

static htref hello_handle() {
	bintree<format::json::node>::gc_pause pause;
	return jt::geth(jt::build_object({
		jt::build_pair("hello", jt::build_integer(1)) }));
}

// The output lines of json_line_loop over @p input.
static std::vector<std::string> loop_lines(const std::string& input,
	const json_line_loop_options& o, const json_request_handler& handle,
	const htref& hello = hello_handle())
{
	std::istringstream in(input);
	std::ostringstream out;
	CHECK(json_line_loop(in, out, hello, handle, o) == 0);
	std::vector<std::string> lines;
	std::istringstream ls(out.str());
	for (std::string l; std::getline(ls, l); ) lines.push_back(l);
	return lines;
}

static json_line_loop_options with_state() {
	json_line_loop_options o;
	o.state = [] { return jt::build_object({
		jt::build_pair("s", jt::build_integer(7)) }); };
	return o;
}

TEST_SUITE("repl json: line loop") {
	TEST_CASE("the hello comes first and each request gets one answer") {
		std::vector<std::string> taken;
		const auto lines = loop_lines(
			"{\"id\":1}\n{\"id\":2}\n", {}, echo(taken));
		REQUIRE(lines.size() == 3);
		CHECK(lines[0] == "{\"hello\":1}");
		CHECK(lines[1] == "{\"id\":1,\"seen\":{\"id\":1}}");
		CHECK(lines[2] == "{\"id\":2,\"seen\":{\"id\":2}}");
	}

	TEST_CASE("the hello handle keeps the hello alive over a gc") {
		std::vector<std::string> taken;
		const htref hello = hello_handle();
		jt::gc();
		const auto lines = loop_lines("{\"id\":1}\n", {}, echo(taken),
			hello);
		REQUIRE(lines.size() == 2);
		CHECK(lines[0] == "{\"hello\":1}");
	}

	TEST_CASE("a null hello handle writes no hello line") {
		for (const htref& h : { htref(), jt::geth(nullptr) }) {
			std::vector<std::string> taken;
			const auto lines = loop_lines("{\"id\":1}\n", {},
				echo(taken), h);
			REQUIRE(lines.size() == 1);
			CHECK(lines[0] == "{\"id\":1,\"seen\":{\"id\":1}}");
		}
	}

	TEST_CASE("a blank line gives no answer") {
		std::vector<std::string> taken;
		const auto lines = loop_lines("\n  \r\n{\"id\":1}\n", {},
			echo(taken));
		REQUIRE(lines.size() == 2);
		CHECK(lines[1] == "{\"id\":1,\"seen\":{\"id\":1}}");
		CHECK_FALSE(json_answer_line("  ", echo(taken), {}).response);
	}

	TEST_CASE("a line that is no JSON object gives an error with id null") {
		std::vector<std::string> taken;
		const auto lines = loop_lines("5\n[1]\n{ x\n{\"id\":4}\n",
			with_state(), echo(taken));
		REQUIRE(lines.size() == 5);
		for (size_t i = 1; i <= 3; ++i) {
			CAPTURE(lines[i]);
			CHECK(lines[i].starts_with("{\"id\":null,\"status\":\"error\","
				"\"state\":{\"s\":7},"));
		}
		CHECK(lines[1].find("The request is not a JSON object")
			!= std::string::npos);
		CHECK(lines[4] == "{\"id\":4,\"seen\":{\"id\":4}}");
	}

	TEST_CASE("an error line without a state function has state null") {
		const auto a = json_answer_line("5", {}, {});
		REQUIRE(a.response);
		CHECK(text(a.response).starts_with(
			"{\"id\":null,\"status\":\"error\",\"state\":null,"));
		CHECK_FALSE(a.quit);
	}

	TEST_CASE("a quit answer ends the loop") {
		std::vector<std::string> taken;
		const auto lines = loop_lines("{\"id\":1,\"cmd\":\"quit\"}\n"
			"{\"id\":2}\n", {}, echo(taken));
		REQUIRE(lines.size() == 2);
		CHECK(lines[1].starts_with("{\"id\":1,"));
	}

	TEST_CASE("a line over the limit is an error and the loop goes on") {
		std::vector<std::string> taken;
		json_line_loop_options o = with_state();
		o.max_line = 12;
		const auto lines = loop_lines("{\"id\":1,\"x\":\"long\"}\n"
			"{\"id\":2}\n", o, echo(taken));
		REQUIRE(lines.size() == 3);
		CHECK(lines[1].starts_with("{\"id\":null,\"status\":\"error\","
			"\"state\":{\"s\":7},"));
		CHECK(lines[1].find("Line is longer than the limit")
			!= std::string::npos);
		CHECK(lines[2] == "{\"id\":2,\"seen\":{\"id\":2}}");
		const auto a = json_answer_line("{\"id\":1,\"x\":\"long\"}",
			echo(taken), o);
		REQUIRE(a.response);
		CHECK(text(a.response).find("Line is longer than the limit")
			!= std::string::npos);
	}

	TEST_CASE("an empty handler is an error") {
		const auto a = json_answer_line("{\"id\":1}", {}, {});
		REQUIRE(a.response);
		CHECK(text(a.response).find(parser_strings::messages
			::request_no_handler) != std::string::npos);
		CHECK_FALSE(a.quit);
	}

	TEST_CASE("the handler reads each member of the request") {
		std::vector<std::string> taken;
		const auto lines = loop_lines(
			"{\"id\":1,\"key\":\"one\"}\n"
			"{\"id\":2,\"key\":\"other\"}\n", {}, echo(taken));
		REQUIRE(lines.size() == 3);
		CHECK(taken == std::vector<std::string>{ "one", "other" });
	}

	TEST_CASE("many lines keep the parse trees and the nodes few") {
		// each line has a new id and a new string, so new parse tree nodes
		const size_t n = 5000;
		std::string input;
		for (size_t i = 0; i != n; ++i)
			input += "{\"id\":" + std::to_string(i) + ",\"key\":\"k"
				+ std::to_string(i) + "\"}\n";
		std::vector<std::string> taken;
		const auto lines = loop_lines(input, {}, echo(taken));
		CHECK(lines.size() == n + 1);
		CHECK(taken.size() == n);
		CHECK(bintree<pnode_type<char, char32_t>>::node_count() < 16384);
		CHECK(jt::m_size() < 16384);
	}
}

// The wire text of every field of @p r, so two results compare by value.
static std::string fields(const cmd_result& r) {
	return r.cmd + "|" + cmd_status_name(r.status) + "|" + text(r.data->get())
		+ "|" + text(jt::build_report(r.report, true));
}

TEST_SUITE("repl json: answer readers") {
	TEST_CASE("each result of json_eval_response reads back equal") {
		eval_result er;
		er.status = cmd_status::error;
		cmd_result a;
		a.cmd = "parse";
		a.data = jt::geth(jt::build_object({
			jt::build_pair("n", jt::build_integer(1)) }));
		cmd_result b;
		b.cmd = "get";
		b.status = cmd_status::error;
		b.data = jt::geth(jt::build_array({ jt::build_string("x") }));
		b.report = one_error();
		cmd_result c;
		c.cmd = "more";
		c.status = cmd_status::incomplete;
		cmd_result d;
		d.cmd = "quit";
		d.status = cmd_status::quit;
		d.data = jt::geth(jt::_null());
		er.results = { a, b, c, d };
		const auto back = json_eval_results_of(json_eval_response(
			jt::build_integer(1), er, jt::build_object({})));
		REQUIRE(back.size() == er.results.size());
		for (size_t i = 0; i < back.size(); ++i) {
			CAPTURE(i);
			CHECK(fields(back[i]) == fields(er.results[i]));
		}
	}

	TEST_CASE("an eval response with no results gives an empty list") {
		eval_result er;
		CHECK(json_eval_results_of(json_eval_response(
			jt::build_integer(1), er, jt::build_object({}))).empty());
	}

	TEST_CASE("a missing member keeps its default") {
		cmd_result full;
		full.cmd = "get";
		full.status = cmd_status::error;
		full.data = jt::geth(jt::build_string("x"));
		full.report = one_error();
		const cmd_result none;
		for (const char* drop : { "cmd", "status", "result", "report" }) {
			CAPTURE(drop);
			trefs pairs;
			for (const char* key : { "cmd", "status", "result", "report" })
				if (std::string(key) != drop)
					pairs.push_back(jt::build_pair(key, jt::get(
						json_cmd_value(full)).find(key)));
			const cmd_result r = json_cmd_result_of(jt::build_object(pairs));
			const std::string d = drop;
			CHECK(r.cmd == (d == "cmd" ? none.cmd : full.cmd));
			CHECK(r.status == (d == "status" ? none.status : full.status));
			CHECK(text(r.data->get()) == text((d == "result"
				? none.data : full.data)->get()));
			CHECK(text(jt::build_report(r.report, true))
				== text(jt::build_report(d == "report"
					? none.report : full.report, true)));
		}
	}

	TEST_CASE("an unknown status name reads as error") {
		const cmd_result r = json_cmd_result_of(jt::build_object({
			jt::build_pair("status", jt::build_string("done")) }));
		CHECK(r.status == cmd_status::error);
	}

	TEST_CASE("a status that is no string reads as error") {
		for (tref v : { jt::build_integer(5), jt::_null() }) {
			const cmd_result r = json_cmd_result_of(jt::build_object({
				jt::build_pair("status", v) }));
			CHECK(r.status == cmd_status::error);
		}
	}

	TEST_CASE("a response with no results array gives one error result") {
		const auto rs = json_eval_results_of(json_error_response(
			jt::build_integer(2), jt::build_object({}), one_error()));
		REQUIRE(rs.size() == 1);
		CHECK(rs[0].status == cmd_status::error);
		CHECK(text(jt::build_report(rs[0].report, true))
			== text(jt::build_report(one_error(), true)));
		const auto bad = json_eval_results_of(jt::build_object({
			jt::build_pair("results", jt::build_string("x")) }));
		REQUIRE(bad.size() == 1);
		CHECK(bad[0].status == cmd_status::error);
		CHECK(bad[0].report.nodes().empty());
	}
}

TEST_SUITE("repl json: line reader") {
	TEST_CASE("lines, a CR LF end and the end of input") {
		std::istringstream in("a\r\n\nlast");
		std::string line;
		bool too_long = true;
		REQUIRE(json_read_line(in, line, 16, too_long));
		CHECK(line == "a");
		CHECK_FALSE(too_long);
		REQUIRE(json_read_line(in, line, 16, too_long));
		CHECK(line.empty());
		REQUIRE(json_read_line(in, line, 16, too_long));
		CHECK(line == "last");
		CHECK_FALSE(json_read_line(in, line, 16, too_long));
	}

	TEST_CASE("a long line keeps the limit and drops its tail") {
		std::istringstream in("abcdefgh\nok\n");
		std::string line;
		bool too_long = false;
		REQUIRE(json_read_line(in, line, 3, too_long));
		CHECK(too_long);
		CHECK(line == "abc");
		REQUIRE(json_read_line(in, line, 3, too_long));
		CHECK_FALSE(too_long);
		CHECK(line == "ok");
		CHECK_FALSE(json_read_line(in, line, 3, too_long));
	}

	TEST_CASE("a long last line without a newline") {
		std::istringstream in("abcdef");
		std::string line;
		bool too_long = false;
		REQUIRE(json_read_line(in, line, 2, too_long));
		CHECK(too_long);
		CHECK_FALSE(json_read_line(in, line, 2, too_long));
	}

	TEST_CASE("a CR LF line and an LF line give the same result at the limit") {
		std::istringstream in("abcd\r\nabcd\nabcde\r\nabcde\nok\n");
		std::string line;
		bool too_long = true;
		for (int i = 0; i != 2; ++i) {
			REQUIRE(json_read_line(in, line, 4, too_long));
			CHECK_FALSE(too_long);
			CHECK(std::string_view(line) == "abcd");
		}
		for (int i = 0; i != 2; ++i) {
			REQUIRE(json_read_line(in, line, 4, too_long));
			CHECK(too_long);
			CHECK(std::string_view(line) == "abcd");
		}
		REQUIRE(json_read_line(in, line, 4, too_long));
		CHECK_FALSE(too_long);
		CHECK(std::string_view(line) == "ok");
	}

	TEST_CASE("a lone CR is a byte of the line") {
		std::istringstream in("ab\rc\nabc\r\r\nabcd\r\r\nabcd\rx\n");
		std::string line;
		bool too_long = true;
		REQUIRE(json_read_line(in, line, 4, too_long));
		CHECK_FALSE(too_long);
		CHECK(line == "ab\rc");
		REQUIRE(json_read_line(in, line, 4, too_long));
		CHECK_FALSE(too_long);
		CHECK(line == "abc\r");
		for (int i = 0; i != 2; ++i) {
			REQUIRE(json_read_line(in, line, 4, too_long));
			CHECK(too_long);
			CHECK(line == "abcd");
		}
	}

	TEST_CASE("a CR at the limit and the end of input is too long") {
		std::istringstream in("abcd\r");
		std::string line;
		bool too_long = false;
		REQUIRE(json_read_line(in, line, 4, too_long));
		CHECK(too_long);
		CHECK(std::string_view(line) == "abcd");
		CHECK_FALSE(json_read_line(in, line, 4, too_long));
	}
}

TEST_SUITE("repl json: wire_line") {
	TEST_CASE("a line of only whitespace has no value") {
		for (std::string_view s : { "", "\r", "  \t" }) {
			auto r = json_parse_line(s);
			REQUIRE(r.has_value());
			CHECK_FALSE(r.report().has_error());
			CHECK(r.value() == nullptr);
		}
	}

	TEST_CASE("a line of only whitespace has one parse") {
		// The auto disambiguation hides a second parse, so it is off.
		auto& g = json_parser_data::grammar();
		const bool saved = g.opt().auto_disambiguate;
		set_grammar_option(g, "auto-disambiguate", false);
		json_parser::parse_options po{ .start = json_parser::wire_line };
		for (auto path : { parse_tree_path::bintree_path,
				parse_tree_path::forest_path }) {
			po.tree_path = path;
			for (std::string_view s : { " ", "  \t", " \r\n " }) {
				CAPTURE(s);
				json_parser p;
				auto r = p.parse(s.data(), s.size(), po);
				CHECK(r.found);
				CHECK_FALSE(r.is_ambiguous());
			}
		}
		set_grammar_option(g, "auto-disambiguate", saved);
	}

	TEST_CASE("a value with a CR at the end") {
		auto r = json_parse_line("{\"cmd\":\"x\"}\r");
		REQUIRE(r.has_value());
		REQUIRE(r.value() != nullptr);
		CHECK(text(r.value()) == "{\"cmd\":\"x\"}");
	}

	TEST_CASE("a syntax error gives no value") {
		auto r = json_parse_line("{\"cmd\":");
		CHECK_FALSE(r.has_value());
		CHECK(r.report().has_error());
	}

	TEST_CASE("the general start stays strict") {
		CHECK_FALSE(jt::get(std::string_view("")).has_value());
		CHECK_FALSE(jt::get(std::string_view("  ")).has_value());
	}
}

// A request object with a nest of @p levels levels: the object and
// levels - 1 arrays.
static std::string nest(size_t levels) {
	return "{\"id\":1,\"x\":" + std::string(levels - 1, '[')
		+ std::string(levels - 1, ']') + "}";
}

TEST_SUITE("repl json: read options") {
	using diagnostics::code;
	using label = parser_strings::label;

	static format::json::read_options depth_32() {
		format::json::read_options r;
		r.max_depth = 32;
		return r;
	}

	TEST_CASE("the loop refuses a line deeper than its limit") {
		std::vector<std::string> taken;
		json_line_loop_options o = with_state();
		o.read = depth_32();
		const auto lines = loop_lines(nest(33) + "\n" + nest(32) + "\n",
			o, echo(taken));
		REQUIRE(lines.size() == 3);
		CHECK(lines[1].starts_with("{\"id\":null,\"status\":\"error\","
			"\"state\":{\"s\":7},"));
		CHECK(lines[2].starts_with("{\"id\":1,\"seen\":"));
	}

	TEST_CASE("the default loop reads a nest of 33 levels") {
		std::vector<std::string> taken;
		const auto lines = loop_lines(nest(33) + "\n", {}, echo(taken));
		REQUIRE(lines.size() == 2);
		CHECK(lines[1].starts_with("{\"id\":1,\"seen\":"));
	}

	TEST_CASE("json_parse_line keeps the depth limit") {
		auto deep = json_parse_line(nest(33), depth_32());
		CHECK_FALSE(deep.has_value());
		CHECK(deep.report().first_error_code() == code::out_of_range);
		CHECK(deep.report().error_attr(label::depth) == 33);
		CHECK(json_parse_line(nest(32), depth_32()).has_value());
		CHECK(json_parse_line(nest(33)).has_value());
	}

	TEST_CASE("json_parse_line keeps the digit limit") {
		format::json::read_options o;
		o.max_int_digits = 4;
		auto wide = json_parse_line("{\"n\":12345}", o);
		CHECK_FALSE(wide.has_value());
		CHECK(wide.report().first_error_code() == code::out_of_range);
		CHECK(wide.report().error_attr(label::digits) == 5);
		CHECK(json_parse_line("{\"n\":1234}", o).has_value());
	}

	TEST_CASE("json_parse_line reads NaN with nonfinite") {
		format::json::read_options o;
		o.nonfinite = true;
		auto r = json_parse_line("{\"x\":NaN,\"y\":-Infinity}", o);
		REQUIRE(r.has_value());
		const tref x = jt::get(r.value()).find("x");
		REQUIRE(x != nullptr);
		CHECK(std::isnan(jt::get(x).get_number()));
		CHECK_FALSE(json_parse_line("{\"x\":NaN}").has_value());
		CHECK(json_parse_line("  ", o).has_value());
		CHECK(json_parse_line("  ", o).value() == nullptr);
		CHECK_FALSE(json_parse_line("{\"x\":", o).has_value());
	}
}

// The error line of the loop for @p rep, with the state of with_state().
static std::string default_fault_line(const diagnostics::report& rep) {
	return text(json_error_response(jt::_null(), jt::build_object({
		jt::build_pair("s", jt::build_integer(7)) }), rep));
}

static diagnostics::report loop_error(diagnostics::code c, std::string_view m)
{
	diagnostics::report r;
	r.error(c, m);
	return r;
}

static const char* fault_name(json_line_fault f) {
	switch (f) {
	case json_line_fault::no_parse:   return "no_parse";
	case json_line_fault::no_object:  return "no_object";
	case json_line_fault::too_long:   return "too_long";
	case json_line_fault::no_handler: return "no_handler";
	}
	return "?";
}

// Answers {"fault","line","code"} and keeps the report of each call.
static json_line_loop_options with_fault_answer(
	std::vector<diagnostics::report>& reports)
{
	json_line_loop_options o = with_state();
	o.fault_answer = [&reports](json_line_fault f, std::string_view line,
		const diagnostics::report& rep)
	{
		reports.push_back(rep);
		return json_line_answer{ jt::build_object({
			jt::build_pair("fault", jt::build_string(fault_name(f))),
			jt::build_pair("line", jt::build_string(std::string(line))),
			jt::build_pair("code", jt::build_integer(static_cast<int>(
				rep.first_error_code()))) }), false };
	};
	return o;
}

static std::string fault_text(const char* fault, const std::string& line,
	diagnostics::code c)
{
	return "{\"fault\":\"" + std::string(fault) + "\",\"line\":\"" + line
		+ "\",\"code\":" + std::to_string(static_cast<int>(c)) + "}";
}

TEST_SUITE("repl json: fault answer") {
	using diagnostics::code;
	using msg = parser_strings::messages;

	TEST_CASE("with no fault answer a bad line gives the error line") {
		std::vector<std::string> taken;
		json_line_loop_options o = with_state();
		o.max_line = 12;
		const auto lines = loop_lines(
			"{ x\n[1]\n{\"id\":1,\"x\":\"long\"}\n", o, echo(taken));
		REQUIRE(lines.size() == 4);
		CHECK(lines[1] == default_fault_line(
			json_parse_line("{ x").report()));
		CHECK(lines[2] == default_fault_line(loop_error(
			code::invalid_argument, msg::request_not_object)));
		CHECK(lines[3] == default_fault_line(loop_error(
			code::out_of_range, msg::line_too_long)));
		const auto a = json_answer_line("{\"id\":1}", {}, o);
		REQUIRE(a.response);
		CHECK(text(a.response) == default_fault_line(loop_error(
			code::invalid_argument, msg::request_no_handler)));
	}

	TEST_CASE("the fault answer builds the line of each bad line") {
		std::vector<std::string> taken;
		std::vector<diagnostics::report> reports;
		json_line_loop_options o = with_fault_answer(reports);
		o.max_line = 12;
		const auto lines = loop_lines("{ x\n[1]\n"
			"{\"id\":1,\"x\":\"long\"}\n{\"id\":2}\n", o, echo(taken));
		REQUIRE(lines.size() == 5);
		CHECK(lines[1] == fault_text("no_parse", "{ x",
			json_parse_line("{ x").report().first_error_code()));
		CHECK(lines[2] == fault_text("no_object", "[1]",
			code::invalid_argument));
		CHECK(lines[3] == fault_text("too_long",
			"{\\\"id\\\":1,\\\"x\\\":", code::out_of_range));
		CHECK(lines[4] == "{\"id\":2,\"seen\":{\"id\":2}}");
		REQUIRE(reports.size() == 3);
		CHECK(reports[1].first_error_message()
			== msg::request_not_object);
		CHECK(reports[2].first_error_message()
			== msg::line_too_long);
	}

	TEST_CASE("json_answer_line gives the whole line to the fault answer") {
		std::vector<std::string> taken;
		std::vector<diagnostics::report> reports;
		json_line_loop_options o = with_fault_answer(reports);
		o.max_line = 4;
		const auto a = json_answer_line("[1,2]", echo(taken), o);
		REQUIRE(a.response);
		CHECK(text(a.response) == fault_text("too_long", "[1,2]",
			code::out_of_range));
		o.max_line = repl_json_max_line;
		const auto b = json_answer_line("{\"id\":1}", {}, o);
		REQUIRE(b.response);
		CHECK(text(b.response) == fault_text("no_handler",
			"{\\\"id\\\":1}", code::invalid_argument));
		CHECK(reports[1].first_error_message()
			== msg::request_no_handler);
	}

	TEST_CASE("a fault answer with no response writes no line") {
		std::vector<std::string> taken;
		json_line_loop_options o;
		o.max_line = 12;
		size_t calls = 0;
		o.fault_answer = [&calls](json_line_fault, std::string_view,
			const diagnostics::report&) {
			++calls;
			return json_line_answer{};
		};
		const auto lines = loop_lines("{ x\n[1]\n"
			"{\"id\":1,\"x\":\"long\"}\n{\"id\":2}\n", o, echo(taken));
		REQUIRE(lines.size() == 2);
		CHECK(lines[1] == "{\"id\":2,\"seen\":{\"id\":2}}");
		CHECK(calls == 3);
	}

	TEST_CASE("a fault answer with quit ends the loop") {
		std::vector<std::string> taken;
		json_line_loop_options o;
		o.fault_answer = [](json_line_fault, std::string_view,
			const diagnostics::report&) {
			return json_line_answer{ jt::build_object({
				jt::build_pair("bye", jt::_true()) }), true };
		};
		const auto lines = loop_lines("5\n{\"id\":2}\n", o, echo(taken));
		REQUIRE(lines.size() == 2);
		CHECK(lines[1] == "{\"bye\":true}");
	}
}
