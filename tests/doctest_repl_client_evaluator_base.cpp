// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <deque>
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

	test_client(std::ostream& out, std::shared_ptr<peer_state> p)
		: base(out, repl_base_options{ .colors = false }, repl_history_policy{}),
		  peer(std::move(p)) {}

	bool reject = false;
	bool replay = false;
	size_t failed = 0;
	std::string command;
	htref hello() const { return this->hello_; }

protected:
	dg::result<std::unique_ptr<line_transport>> open_transport(
		const connect_options& client, std::string_view cmd, htref& first) override
	{
		command = cmd;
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
	opening accept_opening(tref response, dg::report& rep) override {
		if (reject) {
			rep.error(dg::code::invalid_argument, "custom hello refused");
			return opening::reject;
		}
		if (replay && jt::get(response).find("buffered")) return opening::replay;
		return base::accept_opening(response, rep);
	}
	void open_failed(dg::report& rep) override {
		++failed;
		rep.info("opening failed");
	}
	cmd_result run_statement(const trv&) override { return {}; }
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
	for (const auto status : { read_status::closed, read_status::timeout, read_status::too_long }) {
		std::ostringstream out;
		auto peer = std::make_shared<peer_state>();
		test_client client(out, peer);
		REQUIRE(client.open(connect_options{}));
		peer->read = status;
		std::string answer;
		auto result = client.exchange("request", answer);
		CHECK_FALSE(result.has_value());
		CHECK(result.report().first_error_code() == (status == read_status::too_long
			? dg::code::out_of_range : dg::code::io_error));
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
