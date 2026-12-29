// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The limits and the challenge of the line server. They run in a target of
// their own, so each server test target stays far under its time rule.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_client.h"
#include "net/line_server.h"
#include "net/line_server_asio.h"
#include "net/line_transport.h"
#include "net/line_client_test.h"
#include "net/line_test_peer.h"
#include "net/line_server_test.h"
#include "net/line_challenge_test.h"
#include "parser_strings.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace idni;
using jt = format::json::tree;
using line_client_test::tcp_client;
namespace ba = boost::asio;
using ba::ip::tcp;
using namespace line_server_test;
using namespace line_challenge_test;

// The server runs on a second thread, and both threads make trees.
[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

// Answers each line with a JSON string of @p size bytes and counts the lines.
struct big_reply_handler : session_handler {
	big_reply_handler(std::atomic<int>& l, size_t size)
		: lines(l), reply("\"" + std::string(size, 'x') + "\"") {}
	std::atomic<int>& lines;
	std::string reply;
	void on_line(tref, reply_sink& out) override {
		++lines;
		out.write(reply);
	}
};

// Asks for the close in on_line and records whether on_close ran inside.
struct closing_handler : session_handler {
	explicit closing_handler(std::atomic<int>& r) : result(r) {}
	std::atomic<int>& result;
	bool inside = false;
	void on_line(tref, reply_sink& out) override {
		inside = true;
		out.close();
		inside = false;
	}
	void on_close() override { result = inside ? 1 : 2; }
};

// Answers each line from a thread of its own through line_server_post.
struct posting_handler : session_handler {
	std::shared_ptr<std::atomic<reply_sink*>> sink
		= std::make_shared<std::atomic<reply_sink*>>(nullptr);
	std::vector<std::thread> workers;
	void on_open(tref, reply_sink& out) override {
		*sink = &out;
	}
	void on_line(tref, reply_sink&) override {
		workers.emplace_back([s = sink] {
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			line_server_post([s] {
				if (reply_sink* o = s->load()) o->write(
					jt::build_object({ jt::build_pair("posted",
						jt::build_string("yes")) }));
			});
		});
	}
	void on_close() override { *sink = nullptr; }
	~posting_handler() override {
		for (auto& w : workers) w.join();
	}
};

// The worker reads its reply as JSON inside a gc pause, keeps it with an
// htref, runs a gc and posts the handle. The request goes to it as text.
struct reading_worker_handler : session_handler {
	std::shared_ptr<std::atomic<reply_sink*>> sink
		= std::make_shared<std::atomic<reply_sink*>>(nullptr);
	std::vector<std::thread> workers;
	void on_open(tref, reply_sink& out) override {
		*sink = &out;
	}
	void on_line(tref request, reply_sink&) override {
		const std::string* cmd = format::json::string_member(request, "cmd");
		const std::string text = "{\"done\":\"" + (cmd ? *cmd : std::string())
			+ "\",\"list\":[1,2,{\"x\":\"y\"}]}";
		workers.emplace_back([s = sink, text] {
			htref reply;
			{
				bintree<format::json::node>::gc_pause pause;
				auto r = jt::get(std::string_view(text));
				if (r.has_value()) reply = jt::geth(r.value());
			}
			jt::gc();
			line_server_post([s, reply] {
				reply_sink* o = s->load();
				if (!o) return;
				if (reply) o->write(reply->get());
				else o->write(std::string("{\"read\":\"failed\"}"));
			});
		});
	}
	void on_close() override { *sink = nullptr; }
	~reading_worker_handler() override {
		for (auto& w : workers) w.join();
	}
};

// Records the events that the server gives with handler_logs.
struct event_handler : session_handler {
	explicit event_handler(std::atomic<int>& e) : events(e) {}
	std::atomic<int>& events;
	void on_server_event(tref ev) override {
		const std::string* name = format::json::string_member(ev, "event");
		if (name && *name == "line-too-long") ++events;
	}
};

TEST_SUITE("line server: limits") {
	TEST_CASE("a connection with no first line is closed after the timeout") {
		auto o = tcp_options();
		o.first_line_timeout_seconds = 1;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		CHECK(c.at_eof(5000));
		CHECK(has(s.out.text(), "\"event\":\"first-line-timeout\""));
	}
	TEST_CASE("max_pending: a silent connection takes the place") {
		auto o = tcp_options();
		o.max_pending = 1;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		tcp_client first(loopback(port));
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		tcp_client second(loopback(port));
		CHECK(has(second.read_line(), "the server takes no more sessions"));
		CHECK(second.at_eof(5000));
		first.send("{\"cmd\":\"open\"}");
		CHECK(has(first.read_line(), "\"status\":\"ok\""));
		tcp_client third(loopback(port));
		third.send("{\"cmd\":\"open\"}");
		CHECK(has(third.read_line(), "\"status\":\"ok\""));
	}
	TEST_CASE("max_pending counts a websocket upgrade in flight") {
		auto o = ws_options();
		o.max_pending = 1;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		tcp_client first(loopback(port));
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		tcp_client second(loopback(port));
		second.send_raw(upgrade_request("/ws", ""));
		CHECK(second.read_line() == "HTTP/1.1 503 Service Unavailable");
	}
	TEST_CASE("idle_timeout_seconds ends a quiet session") {
		auto o = tcp_options();
		o.idle_timeout_seconds = 1;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		CHECK(c.at_eof(5000));
		CHECK(has(s.out.text(), "\"event\":\"idle-timeout\""));
	}
	TEST_CASE("idle_timeout_by_kind: a quiet websocket ends, tcp has none") {
		auto o = tcp_options();
		o.listen.push_back({ .kind = line_transport_kind::websocket,
			.port = 0, .ws_path = "/ws" });
		o.idle_timeout_seconds = 1;
		o.idle_timeout_by_kind.tcp = 0;
		o.idle_timeout_by_kind.websocket = 2;
		server_thread s(o);
		tcp_client c(loopback(listening_port(s, "tcp")));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		auto w = ws_connect(listening_port(s, "websocket"));
		std::string l;
		CHECK(w->send_line("{\"cmd\":\"open\"}").has_value());
		REQUIRE(w->read_line(l) == read_status::ok);
		const auto start = std::chrono::steady_clock::now();
		CHECK(w->read_line(l) == read_status::closed);
		const auto quiet = std::chrono::steady_clock::now() - start;
		CHECK(quiet >= std::chrono::milliseconds(1500));
		CHECK(quiet < std::chrono::seconds(8));
		// past the one second of idle_timeout_seconds, tcp stays open
		c.send("{\"id\":2}");
		CHECK(has(c.read_line(), "\"id\":2"));
	}
	TEST_CASE("close_timeout_seconds bounds the close handshake") {
		for (const bool close_time : { true, false }) {
			CAPTURE(close_time);
			auto o = ws_options();
			o.idle_timeout_seconds = 1;
			o.upgrade_timeout_seconds = close_time ? 30 : 4;
			if (close_time) o.close_timeout_seconds = 1;
			server_thread s(o);
			tcp_client c(loopback(s.tcp_port()));
			c.send_raw(upgrade_request("/ws", ""));
			CHECK(c.read_line() == "HTTP/1.1 101 Switching Protocols");
			c.send_raw(text_frame("{\"cmd\":\"open\"}"));
			// The client never answers the close frame of the idle end.
			const auto start = std::chrono::steady_clock::now();
			const std::string rest = read_to_close(c);
			const auto took = std::chrono::steady_clock::now() - start;
			CHECK(c.eof_seen);
			CHECK(rest.find('\x88') != std::string::npos);
			if (close_time) CHECK(took < std::chrono::seconds(4));
			else CHECK(took >= std::chrono::seconds(4));
		}
	}
	TEST_CASE("a client that does not read stops the read of its lines") {
		std::atomic<int> lines{ 0 };
		auto o = tcp_options();
		o.max_output_bytes = 64 * 1024;
		o.write_timeout_seconds = 0;
		o.make_handler = [&lines](const line_session&) {
			return std::make_unique<big_reply_handler>(lines,
				256 * 1024);
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		// The lines span many reads, and the pause holds between two reads.
		std::string many;
		const std::string pad(1000, 'p');
		for (int i = 0; i != 100; ++i)
			many += "{\"cmd\":\"x\",\"pad\":\"" + pad + "\"}\n";
		c.send_raw(many);
		std::this_thread::sleep_for(std::chrono::milliseconds(500));
		CHECK(lines.load() < 100);
		auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(30);
		size_t got = 0;
		while (got != 100 && std::chrono::steady_clock::now() < deadline)
			if (!c.read_line(1000).empty()) ++got;
		CHECK(got == 100);
		CHECK(lines.load() == 100);
	}
	TEST_CASE("a close asked in on_line runs on_close after on_line") {
		std::atomic<int> result{ 0 };
		auto o = tcp_options();
		o.make_handler = [&result](const line_session&) {
			return std::make_unique<closing_handler>(result);
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		c.send("{\"cmd\":\"bye\"}");
		CHECK(c.at_eof(5000));
		CHECK(wait_for(result, 2));
	}
	TEST_CASE("line_server_post answers from another thread") {
		auto o = tcp_options();
		o.make_handler = [](const line_session&) {
			return std::make_unique<posting_handler>();
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		c.send("{\"cmd\":\"work\"}");
		CHECK(c.read_line() == "{\"posted\":\"yes\"}");
	}
	TEST_CASE("a worker reads its reply in a pause and posts the htref") {
		auto o = tcp_options();
		o.make_handler = [](const line_session&) {
			return std::make_unique<reading_worker_handler>();
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		c.send("{\"cmd\":\"work\"}");
		CHECK(c.read_line()
			== "{\"done\":\"work\",\"list\":[1,2,{\"x\":\"y\"}]}");
	}
	TEST_CASE("line_server_post with no running server is false") {
		CHECK_FALSE(line_server_post([] {}));
	}
	TEST_CASE("handler_logs: a long line reaches the handler as an event") {
		std::atomic<int> events{ 0 };
		auto o = tcp_options();
		o.handler_logs = true;
		o.max_line = 16;
		o.make_handler = [&events](const line_session&) {
			return std::make_unique<event_handler>(events);
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		c.send(std::string(64, 'x'));
		CHECK(has(c.read_line(), "\"status\":\"error\""));
		CHECK(wait_for(events, 1));
		CHECK(has(s.out.text(), "\"event\":\"line-too-long\""));
	}
	TEST_CASE("a binary websocket message gets the error and the close") {
		server_thread s(ws_options());
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/ws", ""));
		CHECK(c.read_line() == "HTTP/1.1 101 Switching Protocols");
		c.send_raw(text_frame("{\"cmd\":\"open\"}"));
		c.send_raw(binary_frame("{\"cmd\":\"x\"}"));
		const std::string rest = read_to_close(c);
		CHECK(has(rest, "\"status\":\"error\""));
		// the close frame of the server
		CHECK(rest.find('\x88') != std::string::npos);
	}
#ifndef _WIN32
	TEST_CASE("the run gives the SIGPIPE handler of the program back") {
		auto mine = +[](int) {};
		auto before = std::signal(SIGPIPE, mine);
		{
			server_thread s(tcp_options());
			s.tcp_port();
		}
		CHECK(std::signal(SIGPIPE, before) == mine);
	}
#endif
}

static line_server_options challenge_options(line_server_options o) {
	o.logins = { .max_failures = 5, .window = std::chrono::seconds(60),
		.wait = std::chrono::seconds(1) };
	o.authenticate_challenge = [](tref first, const peer_info&,
		std::string_view nonce)
	{
		const std::string* p = format::json::string_member(first, "proof");
		return p && !p->empty() && *p == test_proof(nonce);
	};
	return o;
}

template <typename Client>
static std::string read_nonce(Client& c) {
	const std::string l = c.read_line();
	const std::string n = nonce_of(l);
	CHECK_MESSAGE(!n.empty(), "no challenge line: " << l);
	return n;
}

// The first line with @p proof, and the answer of the server.
template <typename Client>
static std::string prove(Client& c, std::string_view proof) {
	c.send("{\"cmd\":\"open\",\"proof\":\"" + std::string(proof) + "\"}");
	return c.read_line();
}

// A random source that fills an id and fails each challenge.
static diagnostics::result<void> no_challenge_bytes(std::span<std::byte> out)
{
	if (out.size() != 32) return os_random_bytes(out);
	diagnostics::result<void> r;
	return r.with_error(diagnostics::code::entropy_unavailable,
		parser_strings::messages::entropy_unavailable);
}

// The report of a start that must fail. A server that starts anyway stops
// after 5 seconds, so a missing check fails the test and does not hang it.
static std::string start_error(line_server_options o) {
	server_thread s(std::move(o));
	const auto deadline = std::chrono::steady_clock::now()
		+ std::chrono::seconds(5);
	while (!s.done && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	CHECK(s.done.load());
	s.stop();
	CHECK_FALSE(s.value.has_value());
	return s.report_text;
}

TEST_SUITE("line server: challenge") {
	TEST_CASE("tcp: a right proof of the nonce opens the session") {
		auto o = challenge_options(tcp_options());
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		tcp_client c(loopback(port));
		const std::string nonce = read_nonce(c);
		const std::string l = prove(c, test_proof(nonce));
		CHECK(has(l, "\"status\":\"ok\""));
		CHECK(has(l, test_proof(nonce)));
		c.send("{\"cmd\":\"a\"}");
		CHECK(has(c.read_line(), "\"cmd\":\"a\",\"status\":\"ok\""));
		tcp_client d(loopback(port));
		CHECK(read_nonce(d) != nonce);
	}
#ifndef _WIN32
	TEST_CASE("local socket: a right proof of the nonce opens the session") {
		const std::string path =
			line_client_test::socket_path("line_server_challenge");
		std::filesystem::remove(path);
		auto o = challenge_options(tcp_options());
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		line_client_test::local_client c{
			ba::local::stream_protocol::endpoint(path) };
		const std::string nonce = read_nonce(c);
		CHECK(has(prove(c, test_proof(nonce)), "\"status\":\"ok\""));
		line_client_test::local_client d{
			ba::local::stream_protocol::endpoint(path) };
		REQUIRE_FALSE(read_nonce(d).empty());
		CHECK(has(prove(d, test_proof(nonce)), "Login refused"));
		CHECK(d.at_eof(5000));
	}
#endif
	TEST_CASE("websocket: the challenge is the first message after the upgrade") {
		server_thread s(challenge_options(ws_options()));
		auto t = ws_connect(s.tcp_port());
		std::string l;
		REQUIRE(t->read_line(l) == read_status::ok);
		const std::string nonce = nonce_of(l);
		REQUIRE_FALSE(nonce.empty());
		CHECK(t->send_line("{\"cmd\":\"open\",\"proof\":\""
			+ test_proof(nonce) + "\"}").has_value());
		REQUIRE(t->read_line(l) == read_status::ok);
		CHECK(has(l, "\"status\":\"ok\""));
	}
	TEST_CASE("a proof for the nonce of another connection is refused") {
		server_thread s(challenge_options(tcp_options()));
		const uint16_t port = s.tcp_port();
		tcp_client a(loopback(port));
		tcp_client b(loopback(port));
		const std::string nonce_a = read_nonce(a);
		REQUIRE_FALSE(read_nonce(b).empty());
		const std::string l = prove(b, test_proof(nonce_a));
		CHECK(has(l, "\"status\":\"error\""));
		CHECK(has(l, "Login refused"));
		CHECK(b.at_eof(5000));
		CHECK(has(prove(a, test_proof(nonce_a)), "\"status\":\"ok\""));
		CHECK(has(s.out.text(), "\"event\":\"login-refused\""));
	}
	TEST_CASE("a proof sent again on a new connection is refused") {
		server_thread s(challenge_options(tcp_options()));
		const uint16_t port = s.tcp_port();
		std::string proof;
		{
			tcp_client c(loopback(port));
			proof = test_proof(read_nonce(c));
			CHECK(has(prove(c, proof), "\"status\":\"ok\""));
		}
		tcp_client again(loopback(port));
		REQUIRE_FALSE(read_nonce(again).empty());
		CHECK(has(prove(again, proof), "Login refused"));
		CHECK(again.at_eof(5000));
	}
	TEST_CASE("a client with no proof ends at the first line timeout") {
		std::atomic<int> handlers{ 0 };
		auto o = challenge_options(tcp_options());
		o.first_line_timeout_seconds = 1;
		o.make_handler = [&handlers](const line_session&) {
			++handlers;
			return std::unique_ptr<session_handler>{};
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		REQUIRE_FALSE(read_nonce(c).empty());
		CHECK(c.at_eof(5000));
		CHECK(has(s.out.text(), "\"event\":\"first-line-timeout\""));
		CHECK(handlers.load() == 0);
	}
	TEST_CASE("max_pending counts a connection with no accepted proof") {
		auto o = challenge_options(tcp_options());
		o.max_pending = 1;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		tcp_client first(loopback(port));
		const std::string nonce = read_nonce(first);
		tcp_client second(loopback(port));
		CHECK(has(second.read_line(), "the server takes no more sessions"));
		CHECK(second.at_eof(5000));
		CHECK(has(prove(first, test_proof(nonce)), "\"status\":\"ok\""));
		tcp_client third(loopback(port));
		CHECK_FALSE(read_nonce(third).empty());
	}
	TEST_CASE("five refused proofs start the login wait") {
		server_thread s(challenge_options(tcp_options()));
		const uint16_t port = s.tcp_port();
		tcp_client early(loopback(port));
		const std::string early_nonce = read_nonce(early);
		for (int i = 0; i != 5; ++i) {
			tcp_client c(loopback(port));
			REQUIRE_FALSE(read_nonce(c).empty());
			CHECK(has(prove(c, test_proof("wrong")), "Login refused"));
			CHECK(c.at_eof(5000));
		}
		{
			tcp_client c(loopback(port));
			const std::string l = c.read_line();
			CHECK(nonce_of(l).empty());
			CHECK(has(l, "Too many failed logins"));
			CHECK(c.at_eof(5000));
		}
		// A connection opened before the limit cannot guess after it.
		const std::string l = prove(early, test_proof(early_nonce));
		CHECK(has(l, "Too many failed logins"));
		CHECK(early.at_eof(5000));
		std::this_thread::sleep_for(std::chrono::milliseconds(1200));
		tcp_client c(loopback(port));
		CHECK(has(prove(c, test_proof(read_nonce(c))), "\"status\":\"ok\""));
		CHECK(has(s.out.text(), "\"event\":\"login-wait\""));
	}
	TEST_CASE("a failed random source refuses the connection") {
		auto o = challenge_options(tcp_options());
		o.session_random = no_challenge_bytes;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		const std::string l = c.read_line();
		CHECK(nonce_of(l).empty());
		CHECK(has(l, "\"status\":\"error\""));
		CHECK(has(l, parser_strings::messages::entropy_unavailable));
		CHECK(c.at_eof(5000));
	}
	TEST_CASE("the start refuses authenticate_challenge with authenticate") {
		auto o = challenge_options(tcp_options());
		o.authenticate = [](tref, const peer_info&) { return true; };
		CHECK(has(start_error(o),
			"authenticate and authenticate_challenge do not go together"));
	}
	TEST_CASE("the start refuses authenticate_challenge with raw_lines") {
		auto o = challenge_options(tcp_options());
		o.raw_lines = true;
		CHECK(has(start_error(o),
			"raw_lines and authenticate_challenge do not go together"));
	}
	TEST_CASE("no authenticate_challenge: no challenge line, as before") {
		server_thread s(tcp_options());
		tcp_client c(loopback(s.tcp_port()));
		CHECK(c.read_line(300).empty());
		c.send("{\"cmd\":\"open\"}");
		CHECK(c.read_line() == "{\"cmd\":\"open\",\"status\":\"ok\"}");
	}
}

static std::string report_text(const diagnostics::report& rep) {
	std::ostringstream os;
	rep.print(os, term::colors(false));
	return os.str();
}

// A client of the server at @p target with the made-up answer.
static connect_options challenge_client(connect_target target) {
	connect_options opt;
	opt.target = std::move(target);
	opt.limits.connect_timeout_seconds = 10;
	opt.answer_challenge = answer_proof;
	return opt;
}

// The open of @p opt gives the echo of the right proof as its hello.
static void check_open(const connect_options& opt) {
	htref hello;
	auto r = line_client_open(opt, "open", hello);
	REQUIRE_MESSAGE(r.has_value(), report_text(r.report()));
	REQUIRE(hello);
	const std::string text = jt::get(hello).to_str();
	CHECK(has(text, "\"status\":\"ok\""));
	CHECK(has(text, "\"proof\":\""));
	r.value()->close();
}

TEST_SUITE("line client: challenge with a server") {
	TEST_CASE("tcp: answer_challenge gets the nonce and its proof opens a session") {
		server_thread s(challenge_options(tcp_options()));
		check_open(challenge_client({ .kind = line_transport_kind::tcp,
			.host = "127.0.0.1", .port = s.tcp_port() }));
		CHECK(wait_for(s.closes, 1));
		CHECK_FALSE(has(s.out.text(), "login-refused"));
	}
#ifndef _WIN32
	TEST_CASE("local socket: answer_challenge gets the nonce and its proof opens a session") {
		const std::string path =
			line_client_test::socket_path("line_client_challenge");
		std::filesystem::remove(path);
		auto o = challenge_options(tcp_options());
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		check_open(challenge_client({
			.kind = line_transport_kind::local_socket, .path = path }));
	}
#endif
	TEST_CASE("websocket: answer_challenge gets the nonce and its proof opens a session") {
		server_thread s(challenge_options(ws_options()));
		check_open(challenge_client({ .kind = line_transport_kind::websocket,
			.host = "127.0.0.1", .port = s.tcp_port(), .ws_path = "/ws" }));
	}
	TEST_CASE("a client with no answer and a server with a challenge: an error") {
		server_thread s(challenge_options(tcp_options()));
		connect_options opt;
		opt.target = { .kind = line_transport_kind::tcp,
			.host = "127.0.0.1", .port = s.tcp_port() };
		htref hello;
		auto r = line_client_open(opt, "open", hello);
		CHECK_FALSE(r.has_value());
		CHECK(has(report_text(r.report()),
			parser_strings::messages::net_challenge_unexpected));
		CHECK_FALSE(hello);
	}
	TEST_CASE("a client with an answer and a server with no challenge: an error") {
		std::atomic<int> handlers{ 0 };
		auto o = tcp_options();
		o.make_handler = [&handlers](const line_session&) {
			++handlers;
			return std::unique_ptr<session_handler>{};
		};
		server_thread s(o);
		auto opt = challenge_client({ .kind = line_transport_kind::tcp,
			.host = "127.0.0.1", .port = s.tcp_port() });
		opt.limits.connect_timeout_seconds = 1;
		htref hello;
		auto r = line_client_open(opt, "open", hello);
		CHECK_FALSE(r.has_value());
		CHECK(has(report_text(r.report()),
			parser_strings::messages::net_challenge_missing));
		CHECK_FALSE(hello);
		CHECK(handlers.load() == 0);
	}
}
