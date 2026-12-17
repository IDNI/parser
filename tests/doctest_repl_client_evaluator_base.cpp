// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <deque>
#include <initializer_list>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "tgf/tgf_repl_parser.generated.h"
#include "utility/repl_client_evaluator_base.h"
#include "utility/repl_client_evaluator_base.tmpl.h"

using namespace idni;
using jt = format::json::tree;
namespace dg = diagnostics;

namespace {

struct peer_state {
	std::deque<std::string> answers{ R"({"hello":{},"state":{"node":"one"}})" };
	std::vector<std::string> sent;
	read_status read = read_status::ok;
	bool write = true;
	size_t reads = 0;
	size_t closes = 0;
	size_t destroyed = 0;
};

struct fake_transport : line_transport {
	explicit fake_transport(std::shared_ptr<peer_state> p) : peer(std::move(p)) {}
	~fake_transport() override { ++peer->destroyed; }
	read_status read_line(std::string& line) override {
		++peer->reads;
		if (peer->read != read_status::ok) return peer->read;
		if (peer->answers.empty()) return read_status::closed;
		line = std::move(peer->answers.front());
		peer->answers.pop_front();
		return read_status::ok;
	}
	bool peer_closed() override { return false; }
	void close() override { ++peer->closes; }
	void set_limits(const line_limits&) override {}
protected:
	bool write_line(std::string_view line) override {
		if (!peer->write) return false;
		peer->sent.emplace_back(line);
		return true;
	}
private:
	std::shared_ptr<peer_state> peer;
};

dg::result<std::unique_ptr<line_transport>> open_fake(
	std::shared_ptr<peer_state> peer, const connect_options& client, htref& first)
{
	std::unique_ptr<line_transport> link = std::make_unique<fake_transport>(peer);
	std::string line;
	if (link->read_line(line) != read_status::ok) {
		link->close();
		return dg::error<std::unique_ptr<line_transport>>(
			dg::code::io_error, "first read failed");
	}
	auto parsed = json_parse_line(line, client.read);
	if (!parsed.has_value() || !parsed.value()) {
		link->close();
		return dg::error<std::unique_ptr<line_transport>>(
			dg::code::parse_error, "invalid first response");
	}
	first = jt::geth(parsed.value());
	return dg::result<std::unique_ptr<line_transport>>(std::move(link));
}

using evaluator = repl_evaluator_base<tgf_repl_parser, tgf_repl_parser::statement>;
template <typename E = evaluator>
struct test_client : repl_client_evaluator_base<tgf_repl_parser,
	tgf_repl_parser::statement, repl_base_options, E>
{
	using base = repl_client_evaluator_base<tgf_repl_parser,
		tgf_repl_parser::statement, repl_base_options, E>;
	using typename base::trv;
	using typename base::opening;
	using base::exchange;
	using base::server_state;
	using base::transport;
	using base::request;
	using base::eval_request;

	test_client(std::ostream& out, std::shared_ptr<peer_state> p,
		repl_base_options options = { .colors = false })
		: base(out, options, repl_history_policy{}),
		  peer(std::move(p)) {}

	bool reject = false;
	bool replay = false;
	size_t failed = 0;
	std::string command;
	bool refuse_once = false;
	bool prepare_error = false;
	bool structured = false;
	bool add_field = false;
	bool drop_first = false;
	bool drop_all = false;
	bool print_events = false;
	std::string render_failure;
	std::vector<std::string> rendered;
	std::vector<std::string> after;
	std::string pending_tail;
	std::vector<std::string> prepared;
	htref hello() const { return this->hello_; }

protected:
	dg::result<std::unique_ptr<line_transport>> open_transport(
		const connect_options& client, std::string_view cmd, htref& first) override
	{
		command = cmd;
		return open_fake(peer, client, first);
	}
	opening accept_opening(tref response, dg::report& rep) override {
		if (reject) {
			rep.error(dg::code::invalid_argument, "custom hello refused");
			return opening::reject;
		}
		if (replay && response && jt::get(response).find("buffered"))
			return opening::replay;
		return base::accept_opening(response, rep);
	}
	void open_failed(dg::report& rep) override {
		++failed;
		rep.info("opening failed");
	}
	dg::result<repl_client_request> request_of(const trv& statement) override {
		if (structured) return dg::result<repl_client_request>(
			repl_client_request{ repl_client_line(R"({"cmd":"version"})"), false });
		return base::request_of(statement);
	}
	dg::result<void> prepare_request(repl_client_line& line, htref&) override {
		prepared.emplace_back(line);
		if (prepare_error) return dg::error<void>(dg::code::invalid_argument, "request refused");
		if (add_field && !line.empty() && line.back() == '}')
			line.insert(line.size() - 1, R"(,"note":"s")");
		if (refuse_once) {
			line.push_back('\r');
			refuse_once = false;
		}
		return {};
	}
	void before_results(std::vector<cmd_result>& results) override {
		if (drop_all) results.clear();
		else if (drop_first && !results.empty()) results.erase(results.begin());
	}
	dg::result<void> render_result(const cmd_result& result, std::ostream& out) override {
		rendered.push_back(result.cmd);
		if (print_events) out << "render:" << result.cmd << '\n';
		if (result.cmd == render_failure && !render_failure.empty())
			return dg::error<void>(dg::code::invalid_argument, "render refused");
		return {};
	}
	void after_result(const cmd_result& result, bool last) override {
		after.push_back(result.cmd + (last ? ":last" : ":earlier"));
		if (!print_events) return;
		if (last) pending_tail = "tail:" + result.cmd;
		else this->out_ << "tail:" << result.cmd << '\n';
	}
	void end_answer() override {
		if (!pending_tail.empty()) this->out_ << pending_tail << '\n';
		pending_tail.clear();
	}
	std::string prompt_text() const override { return "test> "; }
private:
	std::shared_ptr<peer_state> peer;
};

struct custom_evaluator : evaluator {
	using evaluator::evaluator;
	virtual tref state() const = 0;
};

struct custom_test_client : test_client<custom_evaluator> {
	using test_client<custom_evaluator>::test_client;
	tref state() const override { return server_state(); }
};

// The example client of docs/repl_client_evaluator.md.
using example_client_base = repl_client_evaluator_base<tgf_repl_parser,
	tgf_repl_parser::statement>;

struct example_client : example_client_base {
	using example_client_base::example_client_base;

protected:
	dg::result<void> render_result(const cmd_result& result,
		std::ostream& out) override
	{
		out << result.cmd << ' ' << jt::get(result.data->get()).to_str() << '\n';
		return {};
	}
	std::string prompt_text() const override {
		const std::string* node = format::json::string_member(
			server_state(), "node");
		return (node ? *node : std::string("-")) + "> ";
	}
};

// The example client with a fake server in place of line_client_open().
struct fake_example_client : example_client {
	fake_example_client(std::ostream& out, std::shared_ptr<peer_state> p)
		: example_client(out, repl_base_options{ .colors = false },
			repl_history_policy{}), peer(std::move(p)) {}
	using example_client::prompt_text;

protected:
	dg::result<std::unique_ptr<line_transport>> open_transport(
		const connect_options& client, std::string_view, htref& first) override
	{
		return open_fake(peer, client, first);
	}

private:
	std::shared_ptr<peer_state> peer;
};

struct stream_capture {
	std::ostringstream output;
	std::streambuf* cout_buffer = std::cout.rdbuf(output.rdbuf());
	std::streambuf* cerr_buffer = std::cerr.rdbuf(output.rdbuf());
	~stream_capture() {
		std::cout.rdbuf(cout_buffer);
		std::cerr.rdbuf(cerr_buffer);
	}
};

std::string eval_answer(std::initializer_list<const char*> commands) {
	eval_result result;
	for (const auto* command : commands) {
		cmd_result r;
		r.cmd = command;
		result.results.push_back(std::move(r));
	}
	return jt::get(json_eval_response(jt::build_integer(1), result,
		jt::build_object({}))).to_str();
}

std::vector<htref> json_lines(const std::string& text) {
	std::istringstream in(text);
	std::vector<htref> result;
	for (std::string line; std::getline(in, line); ) {
		auto parsed = json_parse_line(line);
		REQUIRE(parsed.has_value());
		REQUIRE(parsed.value());
		result.push_back(jt::geth(parsed.value()));
	}
	return result;
}

} // namespace

TEST_CASE("client open keeps hello and state with a custom evaluator base") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	custom_test_client client(out, peer);
	static_assert(std::derived_from<decltype(client), custom_evaluator>);
	CHECK(client.open(connect_options{}, "attach"));
	CHECK(client.command == "attach");
	CHECK(client.transport() != nullptr);
	REQUIRE(client.hello());
	CHECK(jt::get(client.hello()->get()).find("hello") != nullptr);
	REQUIRE(format::json::string_member(client.state(), "node"));
	CHECK(*format::json::string_member(client.state(), "node") == "one");
	CHECK_FALSE(client.take_report().has_error());
	CHECK(peer->closes == 0);
}

TEST_CASE("example client renders an eval result and prompts with the new state") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	fake_example_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	CHECK(client.prompt_text() == "one> ");
	eval_result answer;
	cmd_result version;
	version.cmd = "version";
	version.data = jt::geth(jt::build_object({
		jt::build_pair("v", jt::build_integer(1)) }));
	answer.results.push_back(std::move(version));
	peer->answers.push_back(jt::get(json_eval_response(jt::build_integer(1),
		answer, jt::build_object({
			jt::build_pair("node", jt::build_string("two")) }))).to_str());
	auto result = client.eval("version");
	REQUIRE(result.has_value());
	CHECK(result.value() == 0);
	CHECK(peer->sent == std::vector<std::string>{
		R"({"id":1,"cmd":"eval","src":"version"})" });
	CHECK(out.str() == "version {\"v\":1}\n");
	CHECK(client.prompt_text() == "two> ");
}

TEST_CASE("client rejects missing or invalid hello and closes the link") {
	for (const std::string response : { "{}", "null", "[]", R"({"hello":false})" }) {
		CAPTURE(response);
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		peer->answers = { response };
		test_client client(out, peer);
		CHECK_FALSE(client.open(connect_options{}));
		CHECK(client.take_report().has_error());
		CHECK(client.transport() == nullptr);
		CHECK_FALSE(client.hello());
		CHECK(client.failed == 1);
		CHECK(peer->closes == 1);
		CHECK(peer->destroyed == 1);
	}
}

TEST_CASE("client retains the report of a refused token") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	dg::report token;
	token.error(dg::code::invalid_argument, "token refused");
	peer->answers = { jt::get(json_error_response(jt::_null(), jt::_null(), token)).to_str() };
	test_client client(out, peer);
	CHECK_FALSE(client.open(connect_options{}));
	auto rep = client.take_report();
	CHECK(rep.first_error_message() == "token refused");
	CHECK(client.transport() == nullptr);
	CHECK(peer->closes == 1);
	CHECK(peer->destroyed == 1);
}

TEST_CASE("client custom hello rejection closes the link") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	client.reject = true;
	CHECK_FALSE(client.open(connect_options{}));
	CHECK(client.take_report().first_error_message() == "custom hello refused");
	CHECK(peer->closes == 1);
	CHECK(peer->destroyed == 1);
	CHECK(client.transport() == nullptr);
}

TEST_CASE("client first read failure reaches the error hook") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	peer->read = read_status::closed;
	test_client client(out, peer);
	CHECK_FALSE(client.open(connect_options{}));
	CHECK(client.failed == 1);
	CHECK(client.take_report().first_error_message() == "first read failed");
	CHECK(client.transport() == nullptr);
	CHECK(peer->closes == 1);
	CHECK(peer->destroyed == 1);
}

TEST_CASE("client opening replay reaches hello or closes on failure") {
	for (const std::string next : { R"({"hello":{},"state":{"node":"two"}})", "", "bad json" }) {
		CAPTURE(next);
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		peer->answers = { R"({"buffered":true})" };
		if (!next.empty()) peer->answers.push_back(next);
		test_client client(out, peer);
		client.replay = true;
		const bool good = next.starts_with('{');
		CHECK(client.open(connect_options{}) == good);
		CHECK(client.take_report().has_error() == !good);
		CHECK(peer->reads == 2);
		CHECK(peer->closes == (good ? 0 : 1));
		CHECK((client.transport() != nullptr) == good);
		if (good) {
			REQUIRE(format::json::string_member(client.server_state(), "node"));
			CHECK(*format::json::string_member(client.server_state(), "node") == "two");
		}
	}
}

TEST_CASE("client refused send keeps the same link for the next request") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	auto* link = client.transport();
	std::string answer = "unchanged";
	auto refused = client.exchange("bad\rline", answer);
	CHECK_FALSE(refused.has_value());
	CHECK(refused.report().first_error_code() == dg::code::invalid_argument);
	CHECK(answer == "unchanged");
	CHECK(peer->sent.empty());
	CHECK(peer->reads == 1);
	CHECK(peer->closes == 0);
	CHECK(client.transport() == link);
	peer->answers.push_back(R"({"status":"ok","state":{"node":"two"}})");
	CHECK(client.exchange("good", answer).has_value());
	CHECK(peer->sent == std::vector<std::string>{ "good" });
	CHECK(peer->reads == 2);
	CHECK(*format::json::string_member(client.server_state(), "node") == "two");
	CHECK(client.transport() == link);
}

TEST_CASE("client lost send closes and resets the link") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	peer->write = false;
	std::string answer;
	auto result = client.exchange("request", answer);
	CHECK_FALSE(result.has_value());
	CHECK(result.report().first_error_code() == dg::code::io_error);
	CHECK(peer->reads == 1);
	CHECK(peer->closes == 1);
	CHECK(peer->destroyed == 1);
	CHECK(client.transport() == nullptr);
	CHECK_FALSE(client.exchange("again", answer).has_value());
	CHECK(peer->closes == 1);
}

TEST_CASE("client failed read closes and retains the specific error") {
	for (const auto status : { read_status::closed, read_status::timeout, read_status::too_long,
			read_status::stopped }) {
		CAPTURE(static_cast<int>(status));
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		peer->read = status;
		std::string answer;
		auto result = client.exchange("request", answer);
		CHECK_FALSE(result.has_value());
		CHECK(result.report().first_error_code() == (status == read_status::too_long
			? dg::code::out_of_range : status == read_status::stopped
			? dg::code::stopped : dg::code::io_error));
		CHECK(peer->closes == 1);
		CHECK(peer->destroyed == 1);
		CHECK(client.transport() == nullptr);
	}
}

TEST_CASE("client quit response closes the link and keeps its answer") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	const std::string quit = R"({"status":"quit","state":{"node":"last"}})";
	peer->answers.push_back(quit);
	std::string answer;
	CHECK(client.exchange("quit", answer).has_value());
	CHECK(answer == quit);
	CHECK(peer->closes == 1);
	CHECK(peer->destroyed == 1);
	CHECK(client.transport() == nullptr);
	CHECK(*format::json::string_member(client.server_state(), "node") == "last");
}

TEST_CASE("client destruction and reopen release the transport") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	{
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		peer->answers.push_back(R"({"hello":{}})");
		REQUIRE(client.open(connect_options{}));
		CHECK(peer->closes == 1);
		CHECK(peer->destroyed == 1);
		CHECK(jt::get(client.server_state()).get_children().empty());
	}
	CHECK(peer->closes == 2);
	CHECK(peer->destroyed == 2);
}

TEST_CASE("client state starts empty and failed reopen clears hello") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	CHECK(jt::get(client.server_state()).is_object());
	CHECK(jt::get(client.server_state()).get_children().empty());
	CHECK_FALSE(client.hello());
	REQUIRE(client.open(connect_options{}));
	REQUIRE(client.hello());
	peer->answers.push_back("{}");
	CHECK_FALSE(client.open(connect_options{}));
	CHECK_FALSE(client.hello());
	CHECK(client.transport() == nullptr);
	CHECK(jt::get(client.server_state()).get_children().empty());
	CHECK(peer->closes == 2);
}

TEST_CASE("client builds one eval request per statement with integer ids and exact source") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	peer->answers.push_back(eval_answer({ "version" }));
	peer->answers.push_back(eval_answer({ "license" }));
	peer->answers.push_back(eval_answer({ "version" }));
	auto result = client.eval("version . license . version");
	REQUIRE(result.has_value());
	CHECK(result.value() == 0);
	REQUIRE(peer->sent.size() == 3);
	for (size_t i = 0; i < peer->sent.size(); ++i) {
		auto parsed = json_parse_line(peer->sent[i]);
		REQUIRE(parsed.has_value());
		const tref request = parsed.value();
		CHECK(jt::get(jt::get(request).find("id")).get_integer() == static_cast<int64_t>(i + 1));
		CHECK(*format::json::string_member(request, "cmd") == "eval");
		CHECK(*format::json::string_member(request, "src") == (i == 1 ? "license" : "version"));
	}
	CHECK(client.rendered == std::vector<std::string>{ "version", "license", "version" });
}

TEST_CASE("client eval helper and replaceable request builder share the response path") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	peer->answers.push_back(eval_answer({ "helper" }));
	auto direct = client.eval_request("version");
	REQUIRE(direct.results.size() == 1);
	CHECK(direct.results.front().cmd == "helper");
	client.structured = true;
	peer->answers.push_back(R"({"cmd":"version","status":"ok","result":{"v":1}})");
	auto result = client.eval("version");
	CHECK(result.has_value());
	CHECK(peer->sent.back() == R"({"cmd":"version"})");
	CHECK(client.rendered == std::vector<std::string>{ "version" });
}

TEST_CASE("client prepared field keeps the result path of the request kind") {
	for (const bool structured : { false, true }) {
		CAPTURE(structured);
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		client.add_field = true;
		client.structured = structured;
		peer->answers.push_back(structured
			? R"({"cmd":"version","status":"ok","result":{"v":1}})"
			: eval_answer({ "helper" }));
		auto result = client.eval("version");
		CHECK(result.has_value());
		REQUIRE(peer->sent.size() == 1);
		auto sent = json_parse_line(peer->sent.front());
		REQUIRE(sent.has_value());
		REQUIRE(format::json::string_member(sent.value(), "note"));
		CHECK(*format::json::string_member(sent.value(), "note") == "s");
		CHECK(*format::json::string_member(sent.value(), "cmd")
			== (structured ? "version" : "eval"));
		CHECK(client.rendered == std::vector<std::string>{
			structured ? "version" : "helper" });
	}
}

TEST_CASE("client REPL refused send permits the next statement") {
	stream_capture capture;
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	client.refuse_once = true;
	peer->answers.push_back(eval_answer({ "license" }));
	auto result = client.eval("version . license");
	REQUIRE(result.has_value());
	CHECK(result.value() == 0);
	CHECK(peer->sent.size() == 1);
	CHECK(peer->reads == 2);
	CHECK(peer->closes == 0);
	CHECK(client.transport() != nullptr);
	CHECK(client.rendered.back() == "license");
	CHECK_FALSE(capture.output.str().empty());
}

TEST_CASE("client REPL lost link gives quit and no later statement runs") {
	for (const bool send_fails : { true, false }) {
		stream_capture capture;
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		peer->write = !send_fails;
		auto result = client.eval("version . license");
		REQUIRE(result.has_value());
		CHECK(result.value() == 1);
		CHECK(peer->sent.size() == (send_fails ? 0 : 1));
		CHECK(peer->closes == 1);
		CHECK(client.transport() == nullptr);
	}
}

TEST_CASE("client renders two results and filters before rendering") {
	for (const bool filter : { false, true }) {
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		client.drop_first = filter;
		peer->answers.push_back(eval_answer({ "first", "second" }));
		CHECK(client.eval("version").has_value());
		CHECK(client.rendered == (filter ? std::vector<std::string>{ "second" }
			: std::vector<std::string>{ "first", "second" }));
		CHECK(client.after.back() == "second:last");
		if (!filter) CHECK(client.after.front() == "first:earlier");
	}
}

TEST_CASE("client stop_on_error stops result display and later statements") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer, { .colors = false, .stop_on_error = true });
	REQUIRE(client.open(connect_options{}));
	peer->answers.push_back(R"({"status":"error","results":[{"cmd":"first","status":"error"},{"cmd":"second","status":"ok"}]})");
	auto result = client.eval("version . license");
	CHECK_FALSE(result.has_value());
	CHECK(result.report().has_error());
	CHECK(client.rendered == std::vector<std::string>{ "first" });
	CHECK(client.after == std::vector<std::string>{ "first:last" });
	CHECK(peer->sent.size() == 1);
	CHECK(peer->closes == 0);
}

TEST_CASE("client renderer error becomes a failed result") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer, { .colors = false, .stop_on_error = true });
	REQUIRE(client.open(connect_options{}));
	client.render_failure = "first";
	peer->answers.push_back(eval_answer({ "first", "second" }));
	auto result = client.eval("version");
	CHECK_FALSE(result.has_value());
	CHECK(result.report().first_error_message() == "render refused");
	CHECK(client.rendered == std::vector<std::string>{ "first" });
}

TEST_CASE("client invalid answers and empty results give an error") {
	for (const std::string answer : { "invalid", "", "[]", "null", "{}", R"({"status":"ok","results":[]})" }) {
		CAPTURE(answer);
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		peer->answers.push_back(answer);
		auto result = client.eval_request("version");
		REQUIRE(result.results.size() == 1);
		CHECK(result.results.front().status == cmd_status::error);
		CHECK(result.status == cmd_status::error);
		CHECK(client.transport() != nullptr);
	}
}

TEST_CASE("client top-level quit wins after result filtering") {
	for (const bool empty : { false, true }) {
		stream_capture capture;
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		client.drop_all = empty;
		client.drop_first = !empty;
		peer->answers.push_back(R"({"status":"quit","results":[{"cmd":"quit","status":"quit"},{"cmd":"last","status":"ok"}]})");
		auto result = client.eval("version . license");
		REQUIRE(result.has_value());
		CHECK(result.value() == 1);
		CHECK(peer->sent.size() == 1);
		CHECK(peer->closes == 1);
		CHECK(client.transport() == nullptr);
	}
}

TEST_CASE("client empty result filter gives an error without a quit") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer, { .colors = false, .stop_on_error = true });
	REQUIRE(client.open(connect_options{}));
	client.drop_all = true;
	peer->answers.push_back(eval_answer({ "first" }));
	auto result = client.eval("version");
	CHECK_FALSE(result.has_value());
	CHECK(result.report().first_error_code() == dg::code::parse_error);
	CHECK(peer->closes == 0);
}

TEST_CASE("client reports precede result tails and envelope reports print once") {
	stream_capture capture;
	auto peer = std::make_shared<peer_state>();
	test_client client(std::cout, peer);
	REQUIRE(client.open(connect_options{}));
	client.print_events = true;
	eval_result er;
	for (const auto* name : { "first", "second" }) {
		cmd_result r;
		r.cmd = name;
		r.report.info(std::string(name) + " report");
		er.results.push_back(std::move(r));
	}
	er.report.info("envelope report");
	peer->answers.push_back(jt::get(json_eval_response(jt::build_integer(1), er,
		jt::build_object({}))).to_str());
	CHECK(client.eval("version").has_value());
	const auto text = capture.output.str();
	CHECK(text.find("render:first") < text.find("first report"));
	CHECK(text.find("first report") < text.find("tail:first"));
	CHECK(text.find("tail:first") < text.find("render:second"));
	CHECK(text.find("second report") < text.find("tail:second"));
	const auto envelope = text.find("envelope report");
	CHECK(envelope != std::string::npos);
	CHECK(text.find("envelope report", envelope + 1) == std::string::npos);
}

TEST_CASE("client JSON refuses one line and continues with one id-null error") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	peer->answers.push_back(R"({"id":2,"status":"ok","state":{"node":"two"}})");
	std::istringstream in("bad\rline\n{\"id\":2}\n");
	CHECK(client.run_json(in, out) == 0);
	const auto lines = json_lines(out.str());
	REQUIRE(lines.size() == 3);
	CHECK(jt::get(lines[0]->get()).find("hello") != nullptr);
	CHECK(jt::get(jt::get(lines[1]->get()).find("id")).is_null());
	CHECK(*format::json::string_member(lines[1]->get(), "status") == "error");
	CHECK(jt::get(jt::get(lines[2]->get()).find("id")).get_integer() == 2);
	CHECK(peer->sent == std::vector<std::string>{ R"({"id":2})" });
	CHECK(peer->reads == 2);
	CHECK(peer->closes == 0);
	CHECK(*format::json::string_member(client.server_state(), "node") == "two");
}

TEST_CASE("client JSON removes CRLF and skips blank input with hello once") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	peer->answers.push_back(R"({"id":1,"status":"ok"})");
	std::istringstream in("\n \t\r\n{\"id\":1}\r\n");
	CHECK(client.run_json(in, out) == 0);
	CHECK(peer->sent == std::vector<std::string>{ R"({"id":1})" });
	std::istringstream eof;
	CHECK(client.run_json(eof, out) == 0);
	const auto lines = json_lines(out.str());
	CHECK(lines.size() == 2);
	CHECK(peer->closes == 0);
}

TEST_CASE("client JSON keeps a lone CR before a CRLF end") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	std::istringstream in("abc\r\r\n");
	CHECK(client.run_json(in, out) == 0);
	CHECK(client.prepared == std::vector<std::string>{ "abc\r" });
}

TEST_CASE("client JSON oversized line gives one local error then continues") {
	std::ostringstream out;
	auto peer = std::make_shared<peer_state>();
	test_client client(out, peer);
	REQUIRE(client.open(connect_options{}));
	peer->answers.push_back(R"({"status":"ok"})");
	std::istringstream in(std::string(repl_json_max_line + 1, 'x') + "\n{}\n");
	CHECK(client.run_json(in, out) == 0);
	const auto lines = json_lines(out.str());
	REQUIRE(lines.size() == 3);
	CHECK(*format::json::string_member(lines[1]->get(), "status") == "error");
	CHECK(jt::get(jt::get(lines[1]->get()).find("id")).is_null());
	CHECK(peer->sent == std::vector<std::string>{ "{}" });
	CHECK(peer->reads == 2);
	CHECK(peer->closes == 0);
}

TEST_CASE("client JSON lost link returns one and quit sends no later request") {
	for (const std::string mode : { "send", "read", "quit" }) {
		CAPTURE(mode);
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		peer->write = mode != "send";
		if (mode == "quit") peer->answers.push_back(R"({"status":"quit"})");
		std::istringstream in("{}\n{\"id\":2}\n");
		CHECK(client.run_json(in, out) == (mode == "quit" ? 0 : 1));
		CHECK(peer->sent.size() == (mode == "send" ? 0 : 1));
		CHECK(peer->closes == 1);
		CHECK(client.transport() == nullptr);
		CHECK(json_lines(out.str()).size() == (mode == "quit" ? 2 : 1));
	}
}

TEST_CASE("client JSON prepare errors and malformed answers give local errors") {
	for (const bool prepare_fails : { false, true }) {
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		client.prepare_error = prepare_fails;
		peer->answers.push_back("malformed");
		std::istringstream in("{}\n");
		CHECK(client.run_json(in, out) == 0);
		const auto lines = json_lines(out.str());
		REQUIRE(lines.size() == 2);
		CHECK(*format::json::string_member(lines[1]->get(), "status") == "error");
		CHECK(peer->sent.size() == (prepare_fails ? 0 : 1));
		CHECK(peer->closes == 0);
	}
}
