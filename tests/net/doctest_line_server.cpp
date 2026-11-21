// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_reader.h"
#include "net/line_server.h"
#include "net/line_server_asio.h"
#include "net/line_transport.h"
#include "net/line_client_test.h"
#include "net/line_test_peer.h"
#include "parser_strings.h"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <iostream>
#include <latch>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace idni;
using jt = format::json::tree;
using line_client_test::tcp_client;
namespace ba = boost::asio;
using ba::ip::tcp;

// The server runs on a second thread, and both threads make trees.
[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

// A stream buffer that the server thread writes and the test reads.
// xsputn of stringbuf calls overflow, so the mutex is recursive.
struct locked_buf : std::stringbuf {
	std::recursive_mutex m;
	std::string text() {
		std::lock_guard lock(m);
		return str();
	}
protected:
	int_type overflow(int_type c) override {
		std::lock_guard lock(m);
		return std::stringbuf::overflow(c);
	}
	std::streamsize xsputn(const char* s, std::streamsize n) override {
		std::lock_guard lock(m);
		return std::stringbuf::xsputn(s, n);
	}
};

// Answers each line with the request plus "status":"ok".
struct echo_handler : session_handler {
	explicit echo_handler(std::atomic<int>& c) : closes(c) {}
	std::atomic<int>& closes;
	void on_open(tref first_line, reply_sink& out) override {
		out.write(jt::set_member(first_line, "status",
			jt::build_string("ok")));
	}
	void on_line(tref request, reply_sink& out) override {
		out.write(jt::set_member(request, "status",
			jt::build_string("ok")));
	}
	void on_close() override { ++closes; }
};

// Keeps the sink of on_open and answers each line 50 ms later, from a
// timer on the io loop of the server.
struct deferred_handler : session_handler {
	explicit deferred_handler(std::atomic<int>& c) : closes(c) {}
	std::atomic<int>& closes;
	reply_sink* sink = nullptr;
	ba::steady_timer timer{ line_server_io() };
	void on_open(tref first_line, reply_sink& out) override {
		sink = &out;
		out.write(jt::set_member(first_line, "status",
			jt::build_string("ok")));
	}
	void on_line(tref, reply_sink&) override {
		timer.expires_after(std::chrono::milliseconds(50));
		timer.async_wait([this](boost::system::error_code ec) {
			if (ec) return;
			sink->write(jt::build_object({ jt::build_pair("deferred",
				jt::build_string("yes")) }));
		});
	}
	void on_close() override {
		timer.cancel();
		sink = nullptr;
		++closes;
	}
};

// A server on a thread of the test, with its output lines captured.
struct server_thread {
	locked_buf out;
	std::thread thread;
	std::atomic<bool> done{ false };
	std::optional<int> value;
	std::string report_text;
	std::atomic<int> closes{ 0 };

	explicit server_thread(line_server_options o) {
		if (!o.make_handler)
			o.make_handler = [this](const line_session&) {
				return std::make_unique<echo_handler>(closes);
			};
		o.on_output = [this, output = std::move(o.on_output)](
			std::string_view line) {
			std::lock_guard lock(out.m);
			out.sputn(line.data(), static_cast<std::streamsize>(
				line.size()));
			out.sputc('\n');
			if (output) output(line);
		};
		thread = std::thread([this, o] {
			auto r = line_server_run(o);
			if (r.has_value()) value = r.value();
			std::ostringstream os;
			r.report().print(os, term::colors(false));
			report_text = os.str();
			done = true;
		});
	}
	~server_thread() { stop(); }

	// The output lines once @p n "listening" lines are there.
	std::vector<std::string> wait_listening(size_t n,
			std::chrono::milliseconds timeout = std::chrono::seconds(10)) {
		auto deadline = std::chrono::steady_clock::now() + timeout;
		for (;;) {
			std::vector<std::string> lines, hits;
			std::istringstream is(out.text());
			for (std::string l; std::getline(is, l); ) {
				lines.push_back(l);
				if (l.find("listening") != std::string::npos)
					hits.push_back(l);
			}
			if (hits.size() >= n || done
					|| std::chrono::steady_clock::now() > deadline)
				return lines;
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
	}

	// The port of the first tcp address, from the json listening line.
	uint16_t tcp_port() {
		for (const auto& l : wait_listening(1)) {
			auto v = jt::get(std::string_view(l));
			if (!v.has_value()) continue;
			tref li = jt::get(v.value()).find("listening");
			if (!li) continue;
			tref p = jt::get(li).find("port");
			if (p) return static_cast<uint16_t>(jt::get(p).get_number());
		}
		FAIL("no listening port");
		return 0;
	}

	// A stop before the run starts would be lost, so it repeats.
	void stop() { line_test::join_within(thread, done, line_server_stop); }
};

static line_server_options tcp_options() {
	line_server_options o;
	o.listen = { { line_transport_kind::tcp, "", 0 } };
	o.json = true;
	return o;
}

// The port of the listener of the kind @p kind, among @p listeners.
static uint16_t listening_port(server_thread& s, std::string_view kind,
	size_t listeners = 2)
{
	for (const auto& l : s.wait_listening(listeners)) {
		auto v = jt::get(std::string_view(l));
		if (!v.has_value()) continue;
		tref li = jt::get(v.value()).find("listening");
		const std::string* k = li ? format::json::string_member(li, "kind")
			: nullptr;
		if (!k || *k != kind) continue;
		if (tref p = jt::get(li).find("port"))
			return static_cast<uint16_t>(jt::get(p).get_number());
	}
	FAIL("no listening port of the kind " << kind);
	return 0;
}

static tcp::endpoint loopback(uint16_t port) {
	return { ba::ip::make_address("127.0.0.1"), port };
}

// Answers each raw line with its bytes, with "\r" and "\n" as text.
struct line_end_handler : session_handler {
	void on_text(std::string_view line, reply_sink& out) override {
		std::string shown = "got:";
		for (char c : line)
			shown += c == '\r' ? "\\r" : c == '\n' ? "\\n"
				: std::string(1, c);
		out.write(shown);
	}
};

static line_server_options line_end_options(line_server_options o,
	bool keep_ends)
{
	o.raw_lines = true;
	o.raw_line_ends = keep_ends;
	o.make_handler = [](const line_session&) {
		return std::make_unique<line_end_handler>();
	};
	return o;
}

// The answer of the server at @p target to the line "hi" sent with @p end.
static std::string answer_with(const connect_target& target, line_end end) {
	line_limits limits;
	limits.timeout_seconds = 10;
	limits.line_end = end;
	auto t = line_connect(target, limits);
	REQUIRE(t.has_value());
	std::string l;
	CHECK(t.value()->send_line("hi").has_value());
	REQUIRE(t.value()->read_line(l) == read_status::ok);
	t.value()->close();
	return l;
}

static bool wait_for(const std::atomic<int>& v, int want) {
	auto deadline = std::chrono::steady_clock::now()
		+ std::chrono::seconds(10);
	while (v.load() != want) {
		if (std::chrono::steady_clock::now() > deadline) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return true;
}

static bool has(const std::string& line, std::string_view part) {
	return line.find(part) != std::string::npos;
}

// A fresh folder name under the temp folder. The folder does not exist.
static std::filesystem::path unique_temp_dir(const std::string& prefix) {
	auto dir = std::filesystem::temp_directory_path() / (prefix
		+ std::to_string(std::chrono::steady_clock::now()
			.time_since_epoch().count()));
	std::filesystem::remove_all(dir);
	return dir;
}

#ifndef _WIN32
// The permission bits of @p p.
static unsigned mode_of(const std::filesystem::path& p) {
	return static_cast<unsigned>(std::filesystem::status(p).permissions())
		& 0777u;
}
#endif

TEST_SUITE("line reader") {
	TEST_CASE("feed_lines gives each line and drops a line over the limit") {
		std::string line;
		bool dropping = false;
		std::vector<std::string> got;
		const char* data = "ab\ncdefgh\nij\nk";
		feed_lines(line, dropping, 4, data, std::strlen(data),
			[&](std::string& l) { got.push_back(l); },
			[&](std::string& l) { got.push_back("<" + l + ">"); });
		CHECK(got == std::vector<std::string>{ "ab", "<cdef>", "ij" });
		CHECK(line == "k");
	}

	TEST_CASE("a CR LF line and an LF line give the same result at the "
		"limit") {
		std::string line;
		bool dropping = false;
		std::vector<std::string> got;
		const char* data = "abcd\r\nabcd\nabcde\r\nabcde\nabcd\rx\n";
		feed_lines(line, dropping, 4, data, std::strlen(data),
			[&](std::string& l) { got.push_back(l); },
			[&](std::string& l) { got.push_back("<" + l + ">"); });
		CHECK(got == std::vector<std::string>{ "abcd\r", "abcd",
			"<abcd>", "<abcd>", "<abcd>" });
	}
}

TEST_SUITE("line server: tcp") {
	TEST_CASE("an echo session: the open answer and two lines") {
		server_thread s(tcp_options());
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"id\":1,\"cmd\":\"open\"}");
		CHECK(c.read_line() == "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
		c.send("{\"id\":2,\"cmd\":\"a\"}");
		c.send("{\"id\":3,\"cmd\":\"b\"}");
		CHECK(c.read_line() == "{\"id\":2,\"cmd\":\"a\",\"status\":\"ok\"}");
		CHECK(c.read_line() == "{\"id\":3,\"cmd\":\"b\",\"status\":\"ok\"}");
	}
	TEST_CASE("authenticate refuses: one error line, then the close") {
		auto o = tcp_options();
		o.authenticate = [](tref, const peer_info&) {
			return false;
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\",\"token\":\"x\"}");
		const std::string l = c.read_line();
		CHECK(has(l, "\"status\":\"error\""));
		CHECK(has(l, "Login refused"));
		CHECK(c.at_eof(5000));
		CHECK(s.closes.load() == 0);
	}
	TEST_CASE("a failed session id source: one error line, then the close") {
		auto o = tcp_options();
		o.session_random = [](std::span<std::byte>) {
			diagnostics::result<void> r;
			return r.with_error(diagnostics::code::entropy_unavailable,
				parser_strings::messages::entropy_unavailable);
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		const std::string l = c.read_line();
		CHECK(has(l, "\"status\":\"error\""));
		CHECK(has(l, parser_strings::messages::entropy_unavailable));
		CHECK(c.at_eof(5000));
	}
	TEST_CASE("authenticate accepts: the handler gets on_open") {
		auto o = tcp_options();
		std::atomic<bool> seen{ false };
		o.authenticate = [&seen](tref first, const peer_info& peer)
		{
			seen = peer.kind == line_transport_kind::tcp
				&& jt::get(first).find("token");
			return true;
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\",\"token\":\"x\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		CHECK(seen.load());
	}
	TEST_CASE("max_sessions 1: the second connection gets the busy answer") {
		auto o = tcp_options();
		o.max_sessions = 1;
		server_thread s(o);
		tcp_client c1(loopback(s.tcp_port()));
		c1.send("{\"cmd\":\"open\"}");
		CHECK(has(c1.read_line(), "\"status\":\"ok\""));
		tcp_client c2(loopback(s.tcp_port()));
		const std::string l = c2.read_line();
		CHECK(has(l, "\"status\":\"error\""));
		CHECK(has(l, o.busy_message));
		CHECK(c2.at_eof(5000));
		CHECK_FALSE(c1.at_eof(200));
	}
	TEST_CASE("a line over max_line: the error, the next line works") {
		auto o = tcp_options();
		o.max_line = 32;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		c.send("{\"cmd\":\"" + std::string(100, 'x') + "\"}");
		CHECK(has(c.read_line(), "Line is longer than the limit"));
		c.send("{\"id\":2}");
		CHECK(c.read_line() == "{\"id\":2,\"status\":\"ok\"}");
	}
	TEST_CASE("a line that is no JSON: the error, the connection stays") {
		server_thread s(tcp_options());
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		c.send("no json");
		CHECK(has(c.read_line(), "\"status\":\"error\""));
		c.send("{\"id\":3}");
		CHECK(c.read_line() == "{\"id\":3,\"status\":\"ok\"}");
	}
	TEST_CASE("read.max_depth: a deeper request gets an error, the session stays") {
		auto o = tcp_options();
		o.read.max_depth = 2;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\",\"a\":[]}");
		CHECK(c.read_line()
			== "{\"cmd\":\"open\",\"a\":[],\"status\":\"ok\"}");
		c.send("{\"id\":2,\"a\":[[1]]}");
		const std::string l = c.read_line();
		CHECK(has(l, "\"status\":\"error\""));
		CHECK(has(l, "depth"));
		c.send("{\"id\":3,\"a\":[1]}");
		CHECK(c.read_line() == "{\"id\":3,\"a\":[1],\"status\":\"ok\"}");
		CHECK(s.closes.load() == 0);
	}
	TEST_CASE("read.max_depth: a deeper first line gets an error and the close") {
		auto o = tcp_options();
		o.read.max_depth = 2;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\",\"a\":[[1]]}");
		const std::string l = c.read_line();
		CHECK(has(l, "\"status\":\"error\""));
		CHECK(has(l, "depth"));
		CHECK(c.at_eof(5000));
		CHECK(s.closes.load() == 0);
	}
	TEST_CASE("on_close runs once when the client closes") {
		server_thread s(tcp_options());
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		c.close();
		CHECK(wait_for(s.closes, 1));
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		s.stop();
		CHECK(s.closes.load() == 1);
	}
	TEST_CASE("a stop with one open connection: on_close, the value 0") {
		server_thread s(tcp_options());
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		s.stop();
		CHECK(s.closes.load() == 1);
		REQUIRE(s.value.has_value());
		CHECK(*s.value == 0);
		CHECK(c.at_eof(5000));
	}
	TEST_CASE("on_stop runs once at the stop, after on_close") {
		std::atomic<int> stops{ 0 };
		std::atomic<int> closes_at_stop{ -1 };
		auto o = tcp_options();
		std::atomic<int>* closes = nullptr;
		o.on_stop = [&] {
			closes_at_stop = closes->load();
			++stops;
		};
		server_thread s(o);
		closes = &s.closes;
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		CHECK(stops.load() == 0);
		s.stop();
		CHECK(stops.load() == 1);
		CHECK(closes_at_stop.load() == 1);
	}
	TEST_CASE("the listening line as text") {
		auto o = tcp_options();
		o.json = false;
		server_thread s(o);
		const auto lines = s.wait_listening(1);
		REQUIRE(lines.size() >= 2);
		CHECK(has(lines[0], " listening on 127.0.0.1:"));
		CHECK(has(lines[1], " logs off"));
	}
	TEST_CASE("a handler keeps the sink and answers from a timer") {
		auto o = tcp_options();
		std::atomic<int> closes{ 0 };
		o.make_handler = [&closes](const line_session&) {
			return std::make_unique<deferred_handler>(closes);
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		c.send("{\"id\":2}");
		CHECK(c.read_line() == "{\"deferred\":\"yes\"}");
		c.close();
		CHECK(wait_for(closes, 1));
	}
	TEST_CASE("a text reply goes out as it is and into the log") {
		struct text_handler : session_handler {
			void on_line(tref, reply_sink& out) override {
				// not compact, so a parse and a print would change it
				out.write(std::string("{\"a\" : 1}"));
			}
		};
		auto o = tcp_options();
		o.debug_sessions = true;
		o.make_handler = [](const line_session&) {
			return std::make_unique<text_handler>();
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		c.send("{\"id\":2}");
		CHECK(c.read_line() == "{\"a\" : 1}");
		c.close();
		s.stop();
		CHECK(has(s.out.text(), "\"dir\":\"out\""));
		CHECK(has(s.out.text(), "{\\\"a\\\" : 1}"));
	}
	TEST_CASE("handler_logs: no session event, no session log") {
		const auto dir = std::filesystem::temp_directory_path()
			/ ("line_server_logs_" + std::to_string(
				std::chrono::steady_clock::now()
					.time_since_epoch().count()));
		std::filesystem::remove_all(dir);
		auto o = tcp_options();
		o.json = false;
		o.log_dir = dir.string();
		o.debug_sessions = true;
		o.handler_logs = true;
		server_thread s(o);
		const auto lines = s.wait_listening(1);
		REQUIRE_FALSE(lines.empty());
		uint16_t port = 0;
		const auto at = lines[0].rfind(':');
		REQUIRE(at != std::string::npos);
		port = static_cast<uint16_t>(std::stoi(lines[0].substr(at + 1)));
		{
			tcp_client c(loopback(port));
			c.send("{\"cmd\":\"open\"}");
			CHECK(has(c.read_line(), "\"status\":\"ok\""));
			c.send("{\"id\":2}");
			CHECK(c.read_line() == "{\"id\":2,\"status\":\"ok\"}");
		}
		CHECK(wait_for(s.closes, 1));
		s.stop();
		std::istringstream is(s.out.text());
		size_t listening = 0;
		for (std::string l; std::getline(is, l); ) {
			if (has(l, " listening on ")) ++listening;
			CHECK_FALSE(has(l, " session "));
		}
		CHECK(listening == 1);
		std::vector<std::string> files;
		for (const auto& e : std::filesystem::directory_iterator(dir))
			files.push_back(e.path().filename().string());
		CHECK(files == std::vector<std::string>{ "server.log" });
		std::filesystem::remove_all(dir);
	}
	TEST_CASE("a line that does not parse is logged raw") {
		const auto dir = std::filesystem::temp_directory_path()
			/ ("line_server_raw_" + std::to_string(
				std::chrono::steady_clock::now()
					.time_since_epoch().count()));
		std::filesystem::remove_all(dir);
		auto o = tcp_options();
		o.log_dir = dir.string();
		server_thread s(o);
		{
			tcp_client c(loopback(s.tcp_port()));
			c.send("{\"cmd\":\"hi\"}");
			CHECK(has(c.read_line(), "\"status\":\"ok\""));
			c.send("{\"x\":");
			CHECK(has(c.read_line(), "Unexpected end of file at 1:6 (6)"));
		}
		CHECK(wait_for(s.closes, 1));
		s.stop();
		std::string session_log;
		for (const auto& e : std::filesystem::directory_iterator(dir))
			if (e.path().filename() != "server.log") {
				std::ifstream is(e.path());
				session_log.assign(std::istreambuf_iterator<char>(is), {});
			}
		CHECK(has(session_log, R"("line":"{\"x\":")"));
		CHECK_FALSE(has(session_log, "unparsed"));
		std::filesystem::remove_all(dir);
	}
	TEST_CASE("line_server_log with no running server prints and writes nothing") {
		std::ostringstream sink;
		auto old = std::cout.rdbuf(sink.rdbuf());
		line_server_log(jt::build_object({ jt::build_pair(
			"event", jt::build_string("lost")) }));
		std::cout.rdbuf(old);
		CHECK(sink.str().empty());
	}
	TEST_CASE("no make_handler is an error") {
		line_server_options o = tcp_options();
		std::ostringstream sink;
		auto old = std::cout.rdbuf(sink.rdbuf());
		auto r = line_server_run(o);
		std::cout.rdbuf(old);
		CHECK_FALSE(r.has_value());
	}
	TEST_CASE("a held port: the error has the port and names no option") {
		ba::io_context io;
		tcp::acceptor held(io, loopback(0));
		const uint16_t port = held.local_endpoint().port();
		line_server_options o = tcp_options();
		o.listen = { { line_transport_kind::tcp, "", port } };
		o.make_handler = [](const line_session&) {
			return std::unique_ptr<session_handler>{};
		};
		std::ostringstream sink;
		auto old = std::cout.rdbuf(sink.rdbuf());
		auto r = line_server_run(o);
		std::cout.rdbuf(old);
		REQUIRE_FALSE(r.has_value());
		const auto& rep = r.report();
		bool found = false;
		for (size_t i = 0; i < rep.nodes().size(); ++i) {
			const auto& n = rep.nodes()[i];
			for (uint8_t k = 0; k < n.attr_cnt; ++k) {
				const auto& a = rep.attrs()[n.attr_off + k];
				if (a.key != parser_strings::label::port) continue;
				found = true;
				CHECK(a.value == port);
				CHECK(n.tag == diagnostics::code::io_error);
				const std::string msg = rep.format_message(i);
				CHECK(has(msg, "Port is in use"));
				CHECK_FALSE(has(msg, "-p"));
			}
		}
		CHECK(found);
	}
	TEST_CASE("line_server_log: the event goes into server.log beside the server events") {
		struct logging_handler : session_handler {
			void on_line(tref, reply_sink& out) override {
				line_server_log(jt::build_object({ jt::build_pair(
					"event", jt::build_string("handler-event")) }));
				out.write(std::string("{\"status\":\"ok\"}"));
			}
		};
		const auto dir = unique_temp_dir("line_server_log_call_");
		auto o = tcp_options();
		o.log_dir = dir.string();
		o.make_handler = [](const line_session&) {
			return std::make_unique<logging_handler>();
		};
		server_thread s(o);
		{
			tcp_client c(loopback(s.tcp_port()));
			c.send("{\"cmd\":\"open\"}");
			c.send("{\"id\":1}");
			CHECK(c.read_line() == "{\"status\":\"ok\"}");
		}
		s.stop();
		// Windows deletes no file that a stream holds open.
		std::string log;
		{
			std::ifstream is(dir / "server.log");
			log.assign(std::istreambuf_iterator<char>(is), {});
		}
		CHECK(has(log, "\"event\":\"new\""));
		CHECK(has(log, "\"event\":\"handler-event\""));
		CHECK(has(s.out.text(), "handler-event"));
		std::filesystem::remove_all(dir);
	}
#ifndef _WIN32
	TEST_CASE("logs: a new folder gets 0700, each log gets 0600") {
		const auto dir = unique_temp_dir("line_server_modes_");
		const auto sub = dir / "logs";
		auto o = tcp_options();
		o.log_dir = sub.string();
		server_thread s(o);
		{
			tcp_client c(loopback(s.tcp_port()));
			c.send("{\"cmd\":\"open\"}");
			CHECK(has(c.read_line(), "\"status\":\"ok\""));
		}
		CHECK(wait_for(s.closes, 1));
		s.stop();
		CHECK(mode_of(dir) == 0700);
		CHECK(mode_of(sub) == 0700);
		size_t logs = 0;
		for (const auto& e : std::filesystem::directory_iterator(sub)) {
			++logs;
			CHECK(mode_of(e.path()) == 0600);
		}
		CHECK(logs == 2);
		std::filesystem::remove_all(dir);
	}
	TEST_CASE("logs: a server.log with 0644 gets 0600, the folder keeps its mode") {
		const auto dir = unique_temp_dir("line_server_narrow_");
		std::filesystem::create_directories(dir);
		std::filesystem::permissions(dir, std::filesystem::perms(0755),
			std::filesystem::perm_options::replace);
		const auto log = dir / "server.log";
		std::ofstream(log) << "{}\n";
		std::filesystem::permissions(log, std::filesystem::perms(0644),
			std::filesystem::perm_options::replace);
		auto o = tcp_options();
		o.log_dir = dir.string();
		server_thread s(o);
		REQUIRE(s.wait_listening(1).size() >= 1);
		s.stop();
		CHECK(mode_of(log) == 0600);
		CHECK(mode_of(dir) == 0755);
		std::filesystem::remove_all(dir);
	}
#endif
}

static line_server_options ws_options(std::string ws_path = "/ws") {
	line_server_options o;
	o.listen = { { .kind = line_transport_kind::websocket, .port = 0,
		.ws_path = std::move(ws_path) } };
	o.json = true;
	return o;
}

static std::unique_ptr<line_transport> ws_connect(uint16_t port,
	size_t max_line = 0)
{
	auto t = line_connect({ .kind = line_transport_kind::websocket,
		.host = "127.0.0.1", .port = port, .ws_path = "/ws" },
		{ .max_line = max_line, .timeout_seconds = 10 });
	REQUIRE(t.has_value());
	return std::move(t.value());
}

// A raw upgrade request, so the test sees the HTTP answer of a refusal.
static std::string upgrade_request(std::string_view target,
	std::string_view origin)
{
	std::string r = "GET " + std::string(target) + " HTTP/1.1\r\n"
		"Host: 127.0.0.1\r\n"
		"Upgrade: websocket\r\n"
		"Connection: Upgrade\r\n"
		"Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
		"Sec-WebSocket-Version: 13\r\n";
	if (!origin.empty()) r += "Origin: " + std::string(origin) + "\r\n";
	return r + "\r\n";
}

// The rest of an HTTP answer, up to the close of the server.
// One masked text frame of up to 125 bytes. The mask key 0 leaves the
// payload as it is.
static std::string text_frame(const std::string& payload) {
	REQUIRE(payload.size() <= 125);
	return std::string{ '\x81', char(0x80 | payload.size()),
		0, 0, 0, 0 } + payload;
}

// Answers each line with the request and a large "pad" member.
struct large_reply_handler : session_handler {
	explicit large_reply_handler(std::atomic<int>& c) : closes(c) {}
	std::atomic<int>& closes;
	void on_line(tref request, reply_sink& out) override {
		out.write(jt::set_member(request, "pad",
			jt::build_string(std::string(64 * 1024, 'x'))));
	}
	void on_close() override { ++closes; }
};

static std::string read_to_close(tcp_client& c) {
	const auto deadline = std::chrono::steady_clock::now()
		+ std::chrono::seconds(10);
	while (c.read_until(deadline)) {}
	return c.in_buf;
}

static std::atomic<int> program_sigterms{ 0 };
static void count_sigterm(int) { ++program_sigterms; }

// Sets the counting SIGTERM handler, and puts the old handler back.
struct sigterm_guard {
	using handler_t = void (*)(int);
	handler_t old;
	sigterm_guard() : old(std::signal(SIGTERM, count_sigterm)) {
		program_sigterms = 0;
	}
	~sigterm_guard() { std::signal(SIGTERM, old); }
};

// A reply to the open line shows that the io loop runs, so run() has
// already set up its signals.
static void check_echo(uint16_t port) {
	tcp_client c(loopback(port));
	c.send("{\"cmd\":\"open\"}");
	CHECK(has(c.read_line(), "\"status\":\"ok\""));
}

TEST_SUITE("line server: signals") {
	TEST_CASE("handle_signals false: SIGTERM reaches the program, the server runs") {
		sigterm_guard g;
		auto o = tcp_options();
		o.handle_signals = false;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		check_echo(port);
		std::raise(SIGTERM);
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
		CHECK(program_sigterms.load() == 1);
		CHECK_FALSE(s.done.load());
		check_echo(port);
		s.stop();
	}
	TEST_CASE("the default: SIGTERM stops the server") {
		sigterm_guard g;
		server_thread s(tcp_options());
		check_echo(s.tcp_port());
		std::raise(SIGTERM);
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(10);
		while (!s.done && std::chrono::steady_clock::now() < deadline)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		CHECK(s.done.load());
		s.stop();
		REQUIRE(s.value.has_value());
		CHECK(*s.value == 0);
	}
}

TEST_SUITE("line server: websocket") {
	TEST_CASE("an echo session: the listening line, the open answer and two lines") {
		server_thread s(ws_options());
		const uint16_t port = s.tcp_port();
		const auto lines = s.wait_listening(1);
		REQUIRE_FALSE(lines.empty());
		CHECK(lines[0] == "{\"listening\":{\"kind\":\"websocket\",\"port\":"
			+ std::to_string(port) + ",\"path\":\"/ws\"}}");
		auto t = ws_connect(port);
		std::string l;
		CHECK(t->send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
		REQUIRE(t->read_line(l) == read_status::ok);
		CHECK(l == "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
		CHECK(t->send_line("{\"id\":2,\"cmd\":\"a\"}").has_value());
		CHECK(t->send_line("{\"id\":3,\"cmd\":\"b\"}").has_value());
		REQUIRE(t->read_line(l) == read_status::ok);
		CHECK(l == "{\"id\":2,\"cmd\":\"a\",\"status\":\"ok\"}");
		REQUIRE(t->read_line(l) == read_status::ok);
		CHECK(l == "{\"id\":3,\"cmd\":\"b\",\"status\":\"ok\"}");
		t->close();
		CHECK(wait_for(s.closes, 1));
	}
	TEST_CASE("the listening line as text") {
		auto o = ws_options();
		o.json = false;
		server_thread s(o);
		const auto lines = s.wait_listening(1);
		REQUIRE_FALSE(lines.empty());
		CHECK(has(lines[0], " listening on ws://127.0.0.1:"));
		CHECK(has(lines[0], "/ws"));
	}
	TEST_CASE("an allowed origin passes, the handler sees it") {
		auto o = ws_options();
		o.allowed_origins = { "http://good.example" };
		std::atomic<bool> seen{ false };
		o.authenticate = [&seen](tref, const peer_info& peer) {
			seen = peer.kind == line_transport_kind::websocket
				&& peer.origin == "http://good.example";
			return true;
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/ws", "http://good.example"));
		CHECK(c.read_line() == "HTTP/1.1 101 Switching Protocols");
		c.send_raw(text_frame("{\"cmd\":\"open\"}"));
		auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(10);
		while (!seen && std::chrono::steady_clock::now() < deadline)
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		CHECK(seen.load());
	}
	TEST_CASE("an origin that is not allowed gets 403 and the close") {
		auto o = ws_options();
		o.allowed_origins = { "http://good.example" };
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/ws", "http://evil.example"));
		CHECK(c.read_line() == "HTTP/1.1 403 Forbidden");
		CHECK(has(read_to_close(c), "The WebSocket origin is not allowed"));
		CHECK(c.eof_seen);
	}
	TEST_CASE("accept_origin decides the origin in place of the list") {
		auto o = ws_options();
		o.allowed_origins = { "http://listed.example" };
		std::vector<std::string> asked;
		std::mutex m;
		// localhost with any port, as a node accepts the page of a wallet
		o.accept_origin = [&](std::string_view origin) {
			std::lock_guard g(m);
			asked.emplace_back(origin);
			return origin.starts_with("http://localhost:");
		};
		server_thread s(o);
		for (const char* port : { "8000", "51234" }) {
			tcp_client c(loopback(s.tcp_port()));
			c.send_raw(upgrade_request("/ws",
				std::string("http://localhost:") + port));
			CHECK(c.read_line() == "HTTP/1.1 101 Switching Protocols");
		}
		for (const char* origin : { "http://listed.example",
				"http://evil.example" })
		{
			tcp_client c(loopback(s.tcp_port()));
			c.send_raw(upgrade_request("/ws", origin));
			CHECK(c.read_line() == "HTTP/1.1 403 Forbidden");
		}
		tcp_client none(loopback(s.tcp_port()));
		none.send_raw(upgrade_request("/ws", ""));
		CHECK(none.read_line() == "HTTP/1.1 101 Switching Protocols");
		std::lock_guard g(m);
		CHECK(asked == std::vector<std::string>{ "http://localhost:8000",
			"http://localhost:51234", "http://listed.example",
			"http://evil.example" });
	}
	TEST_CASE("origin_refusal_message: the upgrade, one message, the close") {
		auto o = ws_options();
		o.allowed_origins = { "http://good.example" };
		o.origin_refusal_message = "error disallowed_origin";
		std::atomic<int> sessions{ 0 };
		o.make_handler = [&sessions](const line_session&) {
			++sessions;
			return std::make_unique<session_handler>();
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/ws", "http://evil.example"));
		CHECK(c.read_line() == "HTTP/1.1 101 Switching Protocols");
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(10);
		while (c.in_buf.find('\x88') == std::string::npos
			&& c.read_until(deadline)) {}
		// a browser answers the close frame with its own
		c.send_raw(std::string{ '\x88', '\x80', 0, 0, 0, 0 });
		const std::string rest = read_to_close(c);
		const std::string text = "error disallowed_origin";
		// the header of one unmasked text frame, then the text
		CHECK(has(rest, std::string{ '\x81', char(text.size()) } + text));
		const size_t close_at = rest.find('\x88');
		REQUIRE(close_at != std::string::npos);
		CHECK(close_at > rest.find(text));
		CHECK(c.eof_seen);
		tcp_client good(loopback(s.tcp_port()));
		good.send_raw(upgrade_request("/ws", "http://good.example"));
		CHECK(good.read_line() == "HTTP/1.1 101 Switching Protocols");
		good.send_raw(text_frame("{\"cmd\":\"open\"}"));
		CHECK(wait_for(sessions, 1));
		CHECK(sessions.load() == 1);
	}
	TEST_CASE("origin_refusal_message: a message of 300 bytes has a 16 bit length") {
		auto o = ws_options();
		o.origin_refusal_message = std::string(300, 'y');
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/ws", "http://evil.example"));
		CHECK(c.read_line() == "HTTP/1.1 101 Switching Protocols");
		const std::string rest = read_to_close(c);
		CHECK(has(rest, std::string{ '\x81', '\x7e', '\x01', '\x2c' }
			+ *o.origin_refusal_message));
		CHECK(has(rest, std::string{ '\x88', '\x02', '\x03', '\xf0' }));
	}
	TEST_CASE("an empty allowed_origins refuses every browser origin") {
		server_thread s(ws_options());
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/ws", "http://127.0.0.1"));
		CHECK(c.read_line() == "HTTP/1.1 403 Forbidden");
	}
	TEST_CASE("a target that is not ws_path gets 404") {
		server_thread s(ws_options());
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/other", ""));
		CHECK(c.read_line() == "HTTP/1.1 404 Not Found");
		read_to_close(c);
		CHECK(c.eof_seen);
	}
	TEST_CASE("a client that never reads: the write timer closes it") {
		auto o = ws_options();
		o.write_timeout_seconds = 1;
		std::atomic<int> closes{ 0 };
		o.make_handler = [&closes](const line_session&) {
			return std::make_unique<large_reply_handler>(closes);
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/ws", ""));
		CHECK(c.read_line() == "HTTP/1.1 101 Switching Protocols");
		c.send_raw(text_frame("{\"cmd\":\"open\"}"));
		// 256 answers of 64 KiB fill the socket buffers and the output
		// queue, so the writes stall.
		std::string frames;
		for (int i = 0; i != 256; ++i)
			frames += text_frame("{\"id\":" + std::to_string(i) + "}");
		c.send_raw(frames);
		CHECK(wait_for(closes, 1));
	}
	TEST_CASE("a message over max_line closes the connection") {
		auto o = ws_options();
		o.max_line = 32;
		server_thread s(o);
		auto t = ws_connect(s.tcp_port());
		std::string l;
		CHECK(t->send_line("{\"cmd\":\"open\"}").has_value());
		REQUIRE(t->read_line(l) == read_status::ok);
		CHECK(has(l, "\"status\":\"ok\""));
		// the server can close before the send ends, so only the read counts
		(void)t->send_line("{\"cmd\":\"" + std::string(100, 'x') + "\"}");
		CHECK(t->read_line(l) == read_status::closed);
		CHECK(wait_for(s.closes, 1));
	}
}

#ifndef _WIN32
TEST_SUITE("line server: local socket") {
	using line_client_test::local_client;
	using local = ba::local::stream_protocol;

	static std::string socket_path(const char* tag) {
		return line_client_test::socket_path(
			std::string("line_server_") + tag);
	}

	TEST_CASE("raw_line_ends: the handler sees the line end") {
		const std::string path = socket_path("ends");
		std::filesystem::remove(path);
		auto o = line_end_options(line_server_options{}, true);
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		const connect_target target{
			.kind = line_transport_kind::local_socket, .path = path };
		CHECK(answer_with(target, line_end::crlf) == "got:hi\\r\\n");
		CHECK(answer_with(target, line_end::lf) == "got:hi\\n");
		s.stop();
		std::filesystem::remove(path);
	}

	TEST_CASE("an echo session, the mode 0600 and the listening lines") {
		const std::string path = socket_path("echo");
		std::filesystem::remove(path);
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, path, 0 },
			{ line_transport_kind::tcp, "", 0 } };
		o.json = true;
		server_thread s(o);
		const auto lines = s.wait_listening(2);
		REQUIRE(lines.size() >= 2);
		CHECK(lines[0] == "{\"listening\":{\"kind\":\"local_socket\","
			"\"path\":\"" + path + "\"}}");
		CHECK(has(lines[1], "{\"listening\":{\"kind\":\"tcp\",\"port\":"));
		struct stat st{};
		REQUIRE(::stat(path.c_str(), &st) == 0);
		CHECK((st.st_mode & 0777) == 0600);
		{
			local_client c{ local::endpoint(path) };
			c.send("{\"id\":1,\"cmd\":\"open\"}");
			CHECK(c.read_line()
				== "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
			c.send("{\"id\":2}");
			CHECK(c.read_line() == "{\"id\":2,\"status\":\"ok\"}");
		}
		s.stop();
		CHECK_FALSE(std::filesystem::exists(path));
	}
	TEST_CASE("the listening line of a socket as text") {
		const std::string path = socket_path("text");
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		server_thread s(o);
		const auto lines = s.wait_listening(1);
		REQUIRE_FALSE(lines.empty());
		CHECK(has(lines[0], " listening on " + path));
	}
	TEST_CASE("a stale socket file goes, a live server keeps its file") {
		const std::string path = socket_path("stale");
		std::filesystem::remove(path);
		{
			// a bound socket that nobody accepts on leaves the file
			ba::io_context io;
			local::acceptor a(io, local::endpoint(path));
		}
		REQUIRE(std::filesystem::exists(path));
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		o.json = true;
		server_thread s(o);
		REQUIRE(s.wait_listening(1).size() >= 1);
		line_server_options o2 = o;
		o2.make_handler = [](const line_session&) {
			return std::unique_ptr<session_handler>{};
		};
		std::ostringstream sink;
		auto old = std::cout.rdbuf(sink.rdbuf());
		auto r = line_server_run(o2);
		std::cout.rdbuf(old);
		CHECK_FALSE(r.has_value());
	}
	TEST_CASE("a path over the system limit names the path") {
		const std::string path = "/tmp/" + std::string(200, 'x');
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		o.make_handler = [](const line_session&) {
			return std::unique_ptr<session_handler>{};
		};
		std::ostringstream sink;
		auto old = std::cout.rdbuf(sink.rdbuf());
		auto r = line_server_run(o);
		std::cout.rdbuf(old);
		REQUIRE_FALSE(r.has_value());
		std::ostringstream os;
		r.report().print(os, term::colors(false));
		CHECK(has(os.str(), "over the system limit"));
		CHECK(has(os.str(), path));
	}
}
#endif

#ifdef _WIN32
// Only the test build of the net library defines these fault points.
namespace idni {
void line_server_test_fail_pipe_creates(size_t n);
void line_server_test_linger_ms(size_t ms);
}

TEST_SUITE("line server: named pipe") {
	// A long linger gives a late read no timing race. The client close
	// ends the linger at once, so the test does not get slower.
	struct pipe_linger {
		explicit pipe_linger(size_t ms) { set(ms); }
		~pipe_linger() { set(0); }
		pipe_linger(const pipe_linger&) = delete;
		pipe_linger& operator=(const pipe_linger&) = delete;
		void set(size_t ms) { line_server_test_linger_ms(ms); }
	};
	static constexpr size_t long_linger_ms = 60000;
	// The fault count is one count for the process. A stop can come before
	// the server uses it, so the count must not reach the next test.
	struct pipe_faults {
		pipe_faults() = default;
		~pipe_faults() { line_server_test_fail_pipe_creates(0); }
		pipe_faults(const pipe_faults&) = delete;
		pipe_faults& operator=(const pipe_faults&) = delete;
	};

	static std::string pipe_name(const char* tag) {
		return std::string("\\\\.\\pipe\\line_server_") + tag + "_"
			+ std::to_string(::GetCurrentProcessId());
	}

	// The ntdll of wine exports wine_get_version, the one of Windows does not.
	static bool under_wine() {
		const HMODULE ntdll = ::GetModuleHandleA("ntdll.dll");
		return ntdll && ::GetProcAddress(ntdll, "wine_get_version");
	}

	TEST_CASE("raw_line_ends: the handler sees the line end") {
		const std::string name = pipe_name("ends");
		auto o = line_end_options(line_server_options{}, true);
		o.listen = { { line_transport_kind::local_socket, name, 0 } };
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		const connect_target target{
			.kind = line_transport_kind::local_socket, .path = name };
		CHECK(answer_with(target, line_end::crlf) == "got:hi\\r\\n");
		CHECK(answer_with(target, line_end::lf) == "got:hi\\n");
	}

	TEST_CASE("a listen path that is no pipe name names the form") {
		const std::string path = "C:\\temp\\line_server_" + std::to_string(
			::GetCurrentProcessId());
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		o.make_handler = [](const line_session&) {
			return std::unique_ptr<session_handler>{};
		};
		std::ostringstream sink;
		auto old = std::cout.rdbuf(sink.rdbuf());
		auto r = line_server_run(o);
		std::cout.rdbuf(old);
		REQUIRE_FALSE(r.has_value());
		std::ostringstream os;
		r.report().print(os, term::colors(false));
		CHECK(has(os.str(), parser_strings::messages::net_pipe_name_form));
		CHECK(has(os.str(), path));
	}

	TEST_CASE("an echo session, then a second client on the same pipe") {
		const std::string name = pipe_name("echo");
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, name, 0 } };
		o.json = true;
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		for (int i = 0; i != 2; ++i) {
			auto t = line_connect({ .kind = line_transport_kind::local_socket,
				.path = name }, { .timeout_seconds = 10 });
			REQUIRE(t.has_value());
			auto& link = *t.value();
			std::string l;
			CHECK(link.send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
			REQUIRE(link.read_line(l) == read_status::ok);
			CHECK(l == "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
			link.close();
		}
		CHECK(wait_for(s.closes, 2));
	}

	// wine ignores FILE_FLAG_FIRST_PIPE_INSTANCE
	TEST_CASE("a pipe name that another process holds is refused"
		* doctest::skip(under_wine())) {
		const std::string name = pipe_name("held");
		HANDLE held = ::CreateNamedPipeA(name.c_str(),
			PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT,
			PIPE_UNLIMITED_INSTANCES, 512, 512, 0, nullptr);
		REQUIRE(held != INVALID_HANDLE_VALUE);
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, name, 0 } };
		o.make_handler = [](const line_session&) {
			return std::unique_ptr<session_handler>{};
		};
		server_thread s(o);
		const auto lines = s.wait_listening(1,
			std::chrono::milliseconds(250));
		const bool started = std::any_of(lines.begin(), lines.end(),
			[](const std::string& line) {
				return line.find("listening") != std::string::npos;
			});
		s.stop();
		::CloseHandle(held);
		CHECK_FALSE(started);
		CHECK_FALSE(s.value.has_value());
		CHECK(has(s.report_text, name));
	}

	// The pipe has the default owner of the token: a group under wine and for
	// an administrator. Wine lets the server add an instance to it, Windows
	// refuses the first instance, so only wine reaches the owner check.
	TEST_CASE("an instance of a pipe of another owner is refused") {
		const std::string name = pipe_name("owner");
		// No owner in the descriptor, and an access list for everyone.
		PSECURITY_DESCRIPTOR open_sd = nullptr;
		REQUIRE(::ConvertStringSecurityDescriptorToSecurityDescriptorA(
			"D:(A;;GA;;;WD)", SDDL_REVISION_1, &open_sd, nullptr));
		SECURITY_ATTRIBUTES sa{ sizeof sa, open_sd, FALSE };
		HANDLE other = ::CreateNamedPipeA(name.c_str(),
			PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT
				| PIPE_REJECT_REMOTE_CLIENTS,
			PIPE_UNLIMITED_INSTANCES, 65536, 65536, 0, &sa);
		::LocalFree(open_sd);
		REQUIRE(other != INVALID_HANDLE_VALUE);
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, name, 0 } };
		o.make_handler = [](const line_session&) {
			return std::unique_ptr<session_handler>{};
		};
		server_thread s(o);
		const auto lines = s.wait_listening(1,
			std::chrono::milliseconds(250));
		const bool started = std::any_of(lines.begin(), lines.end(),
			[](const std::string& line) {
				return line.find("listening") != std::string::npos;
			});
		s.stop();
		::CloseHandle(other);
		CHECK(started == under_wine());
		CHECK_FALSE(s.value.has_value());
		CHECK(has(s.report_text, name));
		if (under_wine())
			CHECK(has(s.report_text,
				parser_strings::messages::net_pipe_owner_refused));
	}

	// Wine reaches the owner check because it ignores the first-instance flag.
	TEST_CASE("a refused pipe instance recovers after the foreign pipe closes"
		* doctest::skip(!under_wine())) {
		const std::string name = pipe_name("recover");
		PSECURITY_DESCRIPTOR open_sd = nullptr;
		REQUIRE(::ConvertStringSecurityDescriptorToSecurityDescriptorA(
			"D:(A;;GA;;;WD)", SDDL_REVISION_1, &open_sd, nullptr));
		SECURITY_ATTRIBUTES sa{ sizeof sa, open_sd, FALSE };
		const HANDLE raw = ::CreateNamedPipeA(name.c_str(),
			PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT
				| PIPE_REJECT_REMOTE_CLIENTS,
			PIPE_UNLIMITED_INSTANCES, 65536, 65536, 0, &sa);
		::LocalFree(open_sd);
		REQUIRE(raw != INVALID_HANDLE_VALUE);
		std::unique_ptr<void, decltype(&::CloseHandle)> other(raw,
			&::CloseHandle);
		std::promise<void> listening;
		auto ready = listening.get_future();
		using connection_result = decltype(line_connect(connect_target{}));
		std::promise<connection_result> connected;
		auto connection = connected.get_future();
		const connect_target target{
			.kind = line_transport_kind::local_socket, .path = name };
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, name, 0 } };
		o.accept_retry_ms = 1;
		o.json = true;
		o.on_output = [&listening](std::string_view line) {
			if (line.find("listening") != std::string_view::npos)
				listening.set_value();
		};
		server_thread s(o);
		REQUIRE(ready.wait_for(std::chrono::seconds(10))
			== std::future_status::ready);
		other.reset();
		// Queued attempts let the server process its retry without a test
		// sleep.
		const auto try_connect = [&connected, &target](auto self) -> void {
			auto t = line_connect(target, { .timeout_seconds = 10 });
			if (t.has_value()) connected.set_value(std::move(t));
			else if (!line_server_post([self] { self(self); }))
				connected.set_value(std::move(t));
		};
		REQUIRE(line_server_post([try_connect] { try_connect(try_connect); }));
		REQUIRE(connection.wait_for(std::chrono::seconds(10))
			== std::future_status::ready);
		auto t = connection.get();
		REQUIRE(t.has_value());
		auto& link = *t.value();
		CHECK(link.send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
		std::string line;
		REQUIRE(link.read_line(line) == read_status::ok);
		CHECK(line == "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
		link.close();
		s.stop();
		const std::string message(parser_strings::messages::net_pipe_owner_refused);
		const auto error = s.report_text.find(message);
		REQUIRE(error != std::string::npos);
		CHECK(s.report_text.find(message, error + message.size())
			== std::string::npos);
	}

	TEST_CASE("the listener keeps its pipe name when a create fails") {
		const std::string name = pipe_name("keeps");
		pipe_faults faults;
		const connect_target target{
			.kind = line_transport_kind::local_socket, .path = name };
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, name, 0 } };
		// No retry may make a new pipe while the test runs.
		o.accept_retry_ms = 600000;
		o.json = true;
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		const auto echo = [](line_transport& link) {
			std::string l;
			CHECK(link.send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
			REQUIRE(link.read_line(l) == read_status::ok);
			CHECK(l == "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
		};
		line_server_test_fail_pipe_creates(1);
		{
			auto t = line_connect(target, { .timeout_seconds = 10 });
			REQUIRE(t.has_value());
			echo(*t.value());
			t.value()->close();
		}
		REQUIRE(wait_for(s.closes, 1));
		// Both flags fail on a held name: Windows refuses a first instance,
		// and wine refuses another access mode than the one of the server.
		PSECURITY_DESCRIPTOR open_sd = nullptr;
		REQUIRE(::ConvertStringSecurityDescriptorToSecurityDescriptorA(
			"D:(A;;GA;;;WD)", SDDL_REVISION_1, &open_sd, nullptr));
		SECURITY_ATTRIBUTES sa{ sizeof sa, open_sd, FALSE };
		const HANDLE foreign = ::CreateNamedPipeA(name.c_str(),
			PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
			PIPE_UNLIMITED_INSTANCES, 512, 512, 0, &sa);
		::LocalFree(open_sd);
		CHECK(foreign == INVALID_HANDLE_VALUE);
		if (foreign != INVALID_HANDLE_VALUE) ::CloseHandle(foreign);
		auto t = line_connect(target, { .timeout_seconds = 10 });
		REQUIRE(t.has_value());
		echo(*t.value());
		t.value()->close();
		CHECK(wait_for(s.closes, 2));
	}

	TEST_CASE("a refused pipe keeps the pipe name after its close") {
		const std::string name = pipe_name("lingers");
		pipe_faults faults;
		pipe_linger linger(long_linger_ms);
		const connect_target target{
			.kind = line_transport_kind::local_socket, .path = name };
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, name, 0 } };
		o.accept_retry_ms = 600000;
		o.max_sessions = 1;
		o.json = true;
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		auto held = line_connect(target, { .timeout_seconds = 10 });
		REQUIRE(held.has_value());
		std::string l;
		CHECK(held.value()->send_line("{\"id\":1,\"cmd\":\"open\"}")
			.has_value());
		REQUIRE(held.value()->read_line(l) == read_status::ok);
		// The create after each busy accept fails, so only the pipe of the
		// busy refusal can listen again after its close.
		const auto connect_busy = [&] {
			line_server_test_fail_pipe_creates(1);
			return line_connect(target, { .timeout_seconds = 10 });
		};
		const auto listens = [&] {
			return ::WaitNamedPipeA(name.c_str(), 10000) != FALSE;
		};
		const auto busy_once = [&] {
			auto busy = connect_busy();
			REQUIRE(busy.has_value());
			// A late read still gets the answer, because the refused pipe
			// waits for its client.
			CHECK_FALSE(::WaitNamedPipeA(name.c_str(), 200));
			REQUIRE(busy.value()->read_line(l) == read_status::ok);
			CHECK(has(l, o.busy_message));
			busy.value()->close();
			// The held session keeps its pipe, so the next connect needs
			// the reused pipe of the refusal.
			REQUIRE(listens());
		};
		busy_once();
		busy_once();
		{
			auto gone = connect_busy();
			REQUIRE(gone.has_value());
			gone.value()->close();
		}
		REQUIRE(listens());
		linger.set(1000);
		auto silent = connect_busy();
		REQUIRE(silent.has_value());
		// A client that never closes holds the pipe only for the linger time.
		REQUIRE(listens());
		silent.value()->close();
		linger.set(long_linger_ms);
		busy_once();
		held.value()->close();
		CHECK(wait_for(s.closes, 1));
	}

	TEST_CASE("a stop closes a refused pipe and keeps its answer") {
		const std::string name = pipe_name("stops");
		pipe_faults faults;
		pipe_linger linger(long_linger_ms);
		const connect_target target{
			.kind = line_transport_kind::local_socket, .path = name };
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, name, 0 } };
		o.accept_retry_ms = 600000;
		o.max_sessions = 1;
		o.json = true;
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		auto held = line_connect(target, { .timeout_seconds = 10 });
		REQUIRE(held.has_value());
		std::string l;
		CHECK(held.value()->send_line("{\"id\":1,\"cmd\":\"open\"}")
			.has_value());
		REQUIRE(held.value()->read_line(l) == read_status::ok);
		line_server_test_fail_pipe_creates(1);
		auto busy = line_connect(target, { .timeout_seconds = 10 });
		REQUIRE(busy.has_value());
		CHECK_FALSE(::WaitNamedPipeA(name.c_str(), 200));
		s.stop();
		CHECK(s.done);
		REQUIRE(busy.value()->read_line(l) == read_status::ok);
		CHECK(has(l, o.busy_message));
		busy.value()->close();
		held.value()->close();
	}
}
#endif

// The token check of a program.
static void token_login(line_server_options& o, const std::string& token) {
	o.authenticate = [&token](tref first, const peer_info&) {
		const std::string* t = format::json::string_member(first, "token");
		return t && *t == token;
	};
}

static line_server_options login_options(const std::string& token) {
	auto o = tcp_options();
	o.logins = { .max_failures = 3, .window = std::chrono::seconds(1),
		.wait = std::chrono::seconds(1) };
	token_login(o, token);
	return o;
}

// A first line with @p token, and the answer of the server.
template <typename Client>
static std::string login(Client& c, std::string_view token) {
	c.send("{\"cmd\":\"open\",\"token\":\"" + std::string(token) + "\"}");
	return c.read_line();
}

static void fail_logins(uint16_t port, int count) {
	for (int i = 0; i != count; ++i) {
		tcp_client c(loopback(port));
		CHECK(has(login(c, "wrong"), "Login refused"));
		CHECK(c.at_eof(5000));
	}
}

TEST_SUITE("line server: login limits") {
	TEST_CASE("three failures: the next connection waits, then a login passes") {
		const std::string token = "s3cret";
		server_thread s(login_options(token));
		const uint16_t port = s.tcp_port();
		fail_logins(port, 3);
		{
			tcp_client c(loopback(port));
			const std::string l = c.read_line();
			CHECK(has(l, "\"status\":\"error\""));
			CHECK(has(l, "Too many failed logins"));
			CHECK(c.at_eof(5000));
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(1200));
		tcp_client c(loopback(port));
		CHECK(has(login(c, "s3cret"), "\"status\":\"ok\""));
		const std::string out = s.out.text();
		CHECK(has(out, "\"event\":\"login-refused\""));
		CHECK(has(out, "\"event\":\"login-wait\""));
		CHECK(has(out, "\"kind\":\"tcp\""));
	}
	TEST_CASE("connections opened before the limit cannot guess after it") {
		const std::string token = "s3cret";
		server_thread s(login_options(token));
		const uint16_t port = s.tcp_port();
		std::vector<std::unique_ptr<tcp_client>> open;
		for (size_t i = 0; i != 4; ++i)
			open.push_back(std::make_unique<tcp_client>(loopback(port)));
		for (size_t i = 0; i != 3; ++i)
			CHECK(has(login(*open[i], "wrong"), "Login refused"));
		const std::string l = login(*open[3], "s3cret");
		CHECK(has(l, "\"status\":\"error\""));
		CHECK(has(l, "Too many failed logins"));
		CHECK(open[3]->at_eof(5000));
	}
	TEST_CASE("max_failures 0 never refuses") {
		const std::string token = "s3cret";
		auto o = login_options(token);
		o.logins.max_failures = 0;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		fail_logins(port, 5);
		tcp_client c(loopback(port));
		CHECK(has(login(c, "s3cret"), "\"status\":\"ok\""));
	}
	TEST_CASE("the events as text name the kind") {
		const std::string token = "s3cret";
		auto o = login_options(token);
		o.json = false;
		server_thread s(o);
		const auto lines = s.wait_listening(1);
		REQUIRE_FALSE(lines.empty());
		const auto at = lines[0].rfind(':');
		REQUIRE(at != std::string::npos);
		const auto port = static_cast<uint16_t>(
			std::stoi(lines[0].substr(at + 1)));
		fail_logins(port, 3);
		{
			tcp_client c(loopback(port));
			CHECK(has(c.read_line(), "Too many failed logins"));
		}
		const std::string out = s.out.text();
		CHECK(has(out, " login-refused tcp\n"));
		CHECK(has(out, " login-wait tcp\n"));
	}
#ifndef _WIN32
	TEST_CASE("the tcp counter does not block the local socket") {
		const std::string token = "s3cret";
		const std::string path =
			line_client_test::socket_path("line_server_login");
		std::filesystem::remove(path);
		auto o = login_options(token);
		o.listen = { { line_transport_kind::local_socket, path, 0 },
			{ line_transport_kind::tcp, "", 0 } };
		server_thread s(o);
		REQUIRE(s.wait_listening(2).size() >= 2);
		const uint16_t port = s.tcp_port();
		fail_logins(port, 3);
		{
			tcp_client c(loopback(port));
			CHECK(has(c.read_line(), "Too many failed logins"));
		}
		line_client_test::local_client c{
			ba::local::stream_protocol::endpoint(path) };
		CHECK(has(login(c, "s3cret"), "\"status\":\"ok\""));
	}
#endif
}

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

static std::string binary_frame(const std::string& payload) {
	REQUIRE(payload.size() <= 125);
	return std::string{ '\x82', char(0x80 | payload.size()),
		0, 0, 0, 0 } + payload;
}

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

// Answers each raw line with "got:" and the line, and counts on_line.
struct text_handler : session_handler {
	explicit text_handler(std::atomic<int>& j) : json_lines(j) {}
	std::atomic<int>& json_lines;
	void on_line(tref, reply_sink&) override { ++json_lines; }
	void on_text(std::string_view line, reply_sink& out) override {
		out.write("got:" + std::string(line));
	}
	bool on_line_too_long(reply_sink& out) override {
		out.write("too long");
		return true;
	}
};

static line_server_options raw_options(line_server_options o,
	std::atomic<int>& json_lines)
{
	o.raw_lines = true;
	o.make_handler = [&json_lines](const line_session&) {
		return std::make_unique<text_handler>(json_lines);
	};
	return o;
}

TEST_SUITE("line server: raw lines") {
	TEST_CASE("raw_lines: no login line, each line reaches on_text as text") {
		std::atomic<int> json_lines{ 0 };
		server_thread s(raw_options(tcp_options(), json_lines));
		tcp_client c(loopback(s.tcp_port()));
		c.send("hello version=1");
		CHECK(c.read_line() == "got:hello version=1");
		c.send_raw("{\"id\":1}\r\n\nno json\n");
		CHECK(c.read_line() == "got:{\"id\":1}");
		CHECK(c.read_line() == "got:");
		CHECK(c.read_line() == "got:no json");
		CHECK(json_lines.load() == 0);
	}
	TEST_CASE("raw_lines: no first line timeout") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(tcp_options(), json_lines);
		o.first_line_timeout_seconds = 1;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		CHECK_FALSE(c.at_eof(1500));
		c.send("late");
		CHECK(c.read_line() == "got:late");
	}
	TEST_CASE("binary_as_text: a binary message reaches on_text as it came") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(ws_options(), json_lines);
		o.binary_as_text = true;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/ws", ""));
		CHECK(c.read_line() == "HTTP/1.1 101 Switching Protocols");
		c.send_raw(binary_frame("b\xffn"));
		c.send_raw(text_frame("t"));
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(10);
		while (!has(c.in_buf, "got:t") && c.read_until(deadline)) {}
		CHECK(has(c.in_buf, "got:b\xffn"));
		CHECK(has(c.in_buf, "got:t"));
		CHECK_FALSE(c.eof_seen);
		CHECK(json_lines.load() == 0);
	}
	TEST_CASE("raw_lines over websocket: one message is one line") {
		std::atomic<int> json_lines{ 0 };
		server_thread s(raw_options(ws_options(), json_lines));
		auto t = ws_connect(s.tcp_port());
		std::string l;
		CHECK(t->send_line("getmempool").has_value());
		REQUIRE(t->read_line(l) == read_status::ok);
		CHECK(l == "got:getmempool");
	}
	TEST_CASE("raw_lines with authenticate: the start fails") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(tcp_options(), json_lines);
		o.authenticate = [](tref, const peer_info&) {
			return true;
		};
		auto r = line_server_run(o);
		REQUIRE_FALSE(r.has_value());
		std::ostringstream os;
		r.report().print(os, term::colors(false));
		CHECK(has(os.str(), "raw_lines and authenticate"));
	}
	TEST_CASE("raw_line_ends over tcp: the handler sees the line end") {
		server_thread keep(line_end_options(tcp_options(), true));
		const connect_target target{ .kind = line_transport_kind::tcp,
			.host = "127.0.0.1", .port = keep.tcp_port() };
		CHECK(answer_with(target, line_end::crlf) == "got:hi\\r\\n");
		CHECK(answer_with(target, line_end::lf) == "got:hi\\n");
		keep.stop();
		server_thread drop(line_end_options(tcp_options(), false));
		const connect_target plain{ .kind = line_transport_kind::tcp,
			.host = "127.0.0.1", .port = drop.tcp_port() };
		CHECK(answer_with(plain, line_end::crlf) == "got:hi");
		CHECK(answer_with(plain, line_end::lf) == "got:hi");
	}
	TEST_CASE("raw_line_ends without raw_lines: the start fails") {
		auto o = tcp_options();
		o.raw_line_ends = true;
		o.make_handler = [](const line_session&) {
			return std::make_unique<line_end_handler>();
		};
		auto r = line_server_run(o);
		REQUIRE_FALSE(r.has_value());
		std::ostringstream os;
		r.report().print(os, term::colors(false));
		CHECK(has(os.str(), "raw_line_ends needs raw_lines"));
	}
	TEST_CASE("raw_lines logs each line as text") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(tcp_options(), json_lines);
		o.debug_sessions = true;
		server_thread s(o);
		{
			tcp_client c(loopback(s.tcp_port()));
			c.send("getmempool");
			CHECK(c.read_line() == "got:getmempool");
		}
		s.stop();
		const std::string out = s.out.text();
		CHECK(has(out, "\"event\":\"new\""));
		CHECK(has(out, R"("dir":"in","line":"getmempool")"));
	}
}

TEST_SUITE("line server: listen host") {
	TEST_CASE("the default host: 127.0.0.1, no host in the listening line") {
		CHECK(listen_address{}.host == "127.0.0.1");
		server_thread s(tcp_options());
		const uint16_t port = s.tcp_port();
		const auto lines = s.wait_listening(1);
		REQUIRE_FALSE(lines.empty());
		CHECK(lines[0] == "{\"listening\":{\"kind\":\"tcp\",\"port\":"
			+ std::to_string(port) + "}}");
		tcp_client c(loopback(port));
		c.send("{\"id\":1}");
		CHECK(c.read_line() == "{\"id\":1,\"status\":\"ok\"}");
	}
	TEST_CASE("an IPv6 host: the server binds it and names it") {
		auto o = tcp_options();
		o.listen[0].host = "::1";
		server_thread s(o);
		const auto lines = s.wait_listening(1);
		if (s.done) {
			MESSAGE("no IPv6 loopback: " << s.report_text);
			return;
		}
		REQUIRE_FALSE(lines.empty());
		CHECK(has(lines[0], "\"host\":\"::1\""));
		tcp_client c({ ba::ip::make_address("::1"), s.tcp_port() });
		c.send("{\"id\":1}");
		CHECK(c.read_line() == "{\"id\":1,\"status\":\"ok\"}");
	}
	TEST_CASE("an IPv6 host as text has brackets") {
		auto o = tcp_options();
		o.json = false;
		o.listen[0].host = "::1";
		server_thread s(o);
		const auto lines = s.wait_listening(1);
		if (s.done) return;
		REQUIRE_FALSE(lines.empty());
		CHECK(has(lines[0], " listening on [::1]:"));
	}
	TEST_CASE("a host that is no IP address is an error that names it") {
		auto o = tcp_options();
		o.listen[0].host = "no.such.host";
		o.make_handler = [](const line_session&) {
			return std::unique_ptr<session_handler>{};
		};
		auto r = line_server_run(o);
		REQUIRE_FALSE(r.has_value());
		std::ostringstream os;
		r.report().print(os, term::colors(false));
		CHECK(has(os.str(), "Invalid listen address"));
		CHECK(has(os.str(), "no.such.host"));
	}
}

TEST_SUITE("line server: reply line end") {
	TEST_CASE("the default: a tcp reply ends with one newline") {
		CHECK(reply_line_ends{}.local_socket == "\n");
		CHECK(reply_line_ends{}.tcp == "\n");
		CHECK(reply_line_ends{}.websocket.empty());
		server_thread s(tcp_options());
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"id\":1}");
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(10);
		while (c.in_buf.find('\n') == std::string::npos
			&& c.read_until(deadline)) {}
		CHECK(c.in_buf == "{\"id\":1,\"status\":\"ok\"}\n");
	}
	TEST_CASE("a tcp line end of CR LF ends a raw reply") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(tcp_options(), json_lines);
		o.reply_line_end.tcp = "\r\n";
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("a");
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(10);
		while (c.in_buf.find('\n') == std::string::npos
			&& c.read_until(deadline)) {}
		CHECK(c.in_buf == "got:a\r\n");
	}
	TEST_CASE("a tcp line end of CR LF also ends a server error") {
		auto o = tcp_options();
		o.reply_line_end.tcp = "\r\n";
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("no json");
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(10);
		while (c.in_buf.find('\n') == std::string::npos
			&& c.read_until(deadline)) {}
		CHECK(has(c.in_buf, "\"status\":\"error\""));
		CHECK(c.in_buf.ends_with("}\r\n"));
	}
	TEST_CASE("a websocket line end goes into each message") {
		auto o = ws_options();
		o.reply_line_end.websocket = "\n";
		server_thread s(o);
		auto t = ws_connect(s.tcp_port());
		std::string l;
		CHECK(t->send_line("{\"id\":1}").has_value());
		REQUIRE(t->read_line(l) == read_status::ok);
		CHECK(l == "{\"id\":1,\"status\":\"ok\"}\n");
	}
}

TEST_SUITE("line server: policies") {
	TEST_CASE("the defaults: keep_open and busy_message") {
		const line_server_options o;
		CHECK(o.when_too_long == oversize_policy::keep_open);
		CHECK(o.when_full == full_policy::busy_message);
	}
	TEST_CASE("keep_open: the handler answers a long line, the next works") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(tcp_options(), json_lines);
		o.max_line = 8;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send(std::string(20, 'x'));
		CHECK(c.read_line() == "too long");
		c.send("short");
		CHECK(c.read_line() == "got:short");
	}
	TEST_CASE("reply_and_close: one answer of the handler, then the close") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(tcp_options(), json_lines);
		o.max_line = 8;
		o.when_too_long = oversize_policy::reply_and_close;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(std::string(20, 'x') + "\nshort\n");
		CHECK(c.read_line() == "too long");
		CHECK(c.at_eof(5000));
	}
	TEST_CASE("reply_and_close: the server error with no handler answer") {
		auto o = tcp_options();
		o.max_line = 32;
		o.when_too_long = oversize_policy::reply_and_close;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		c.send("{\"cmd\":\"" + std::string(100, 'x') + "\"}");
		CHECK(has(c.read_line(), "Line is longer than the limit"));
		CHECK(c.at_eof(5000));
		CHECK(wait_for(s.closes, 1));
	}
	TEST_CASE("reply_and_close before the first line: the error, the close") {
		auto o = tcp_options();
		o.max_line = 8;
		o.when_too_long = oversize_policy::reply_and_close;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send(std::string(20, 'x'));
		CHECK(has(c.read_line(), "Line is longer than the limit"));
		CHECK(c.at_eof(5000));
	}
	TEST_CASE("busy_message: a websocket at max_sessions gets the busy line") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(ws_options(), json_lines);
		o.max_sessions = 1;
		server_thread s(o);
		auto t1 = ws_connect(s.tcp_port());
		std::string l;
		CHECK(t1->send_line("a").has_value());
		REQUIRE(t1->read_line(l) == read_status::ok);
		CHECK(l == "got:a");
		auto t2 = ws_connect(s.tcp_port());
		REQUIRE(t2->read_line(l) == read_status::ok);
		CHECK(has(l, o.busy_message));
		CHECK(t2->read_line(l) == read_status::closed);
	}
	TEST_CASE("close_silent: a websocket at max_sessions gets 503, no upgrade") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(ws_options(), json_lines);
		o.max_sessions = 1;
		o.when_full = full_policy::close_silent;
		server_thread s(o);
		auto t1 = ws_connect(s.tcp_port());
		std::string l;
		CHECK(t1->send_line("a").has_value());
		REQUIRE(t1->read_line(l) == read_status::ok);
		CHECK(l == "got:a");
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw(upgrade_request("/ws", ""));
		CHECK(c.read_line() == "HTTP/1.1 503 Service Unavailable");
		CHECK(has(read_to_close(c), o.busy_message));
		CHECK(t1->send_line("b").has_value());
		REQUIRE(t1->read_line(l) == read_status::ok);
		CHECK(l == "got:b");
	}
	TEST_CASE("max_sessions_by_kind: a full kind refuses, another kind passes") {
		for (const full_policy policy : { full_policy::close_silent,
				full_policy::busy_message })
		{
			CAPTURE(static_cast<int>(policy));
			std::atomic<int> json_lines{ 0 };
			auto o = raw_options(tcp_options(), json_lines);
			o.listen.push_back({ .kind = line_transport_kind::websocket,
				.port = 0, .ws_path = "/ws" });
			o.when_full = policy;
			o.max_sessions_by_kind.websocket = 1;
			server_thread s(o);
			const uint16_t tcp_port = listening_port(s, "tcp");
			const uint16_t ws_port = listening_port(s, "websocket");
			auto w1 = ws_connect(ws_port);
			std::string l;
			CHECK(w1->send_line("a").has_value());
			REQUIRE(w1->read_line(l) == read_status::ok);
			CHECK(l == "got:a");
			if (policy == full_policy::close_silent) {
				tcp_client c(loopback(ws_port));
				c.send_raw(upgrade_request("/ws", ""));
				CHECK(c.read_line() == "HTTP/1.1 503 Service Unavailable");
			} else {
				auto w2 = ws_connect(ws_port);
				REQUIRE(w2->read_line(l) == read_status::ok);
				CHECK(has(l, o.busy_message));
				CHECK(w2->read_line(l) == read_status::closed);
			}
			tcp_client t1(loopback(tcp_port)), t2(loopback(tcp_port));
			t1.send("b");
			CHECK(t1.read_line() == "got:b");
			t2.send("c");
			CHECK(t2.read_line() == "got:c");
		}
	}
	TEST_CASE("close_silent: the second connection closes with no answer") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(tcp_options(), json_lines);
		o.max_sessions = 1;
		o.when_full = full_policy::close_silent;
		server_thread s(o);
		tcp_client c1(loopback(s.tcp_port()));
		c1.send("a");
		CHECK(c1.read_line() == "got:a");
		tcp_client c2(loopback(s.tcp_port()));
		CHECK(c2.at_eof(5000));
		CHECK(c2.in_buf.empty());
		c1.send("b");
		CHECK(c1.read_line() == "got:b");
	}
}

// Answers each raw line with the peer address and port of its session.
struct peer_handler : session_handler {
	explicit peer_handler(peer_info p) : peer(std::move(p)) {}
	peer_info peer;
	void on_text(std::string_view, reply_sink& out) override {
		out.write(peer.address + " " + std::to_string(peer.port)
			+ (peer.loopback ? " loopback" : ""));
	}
};

static line_server_options peer_options(line_server_options o) {
	o.raw_lines = true;
	o.make_handler = [](const line_session& se) {
		return std::make_unique<peer_handler>(se.peer);
	};
	return o;
}

TEST_SUITE("line server: peer address") {
	TEST_CASE("the default peer_info has no address") {
		const peer_info p;
		CHECK(p.address.empty());
		CHECK(p.port == 0);
		CHECK_FALSE(p.loopback);
	}
	TEST_CASE("a tcp peer: its address and port") {
		server_thread s(peer_options(tcp_options()));
		tcp_client c(loopback(s.tcp_port()));
		const uint16_t port = c.sock.local_endpoint().port();
		c.send("who");
		CHECK(c.read_line()
			== "127.0.0.1 " + std::to_string(port) + " loopback");
	}
	TEST_CASE("an IPv4 peer of an IPv6 listener shows in the IPv4 form") {
		auto o = peer_options(tcp_options());
		o.listen[0].host = "::ffff:127.0.0.1";
		server_thread s(o);
		s.wait_listening(1);
		if (s.done) {
			MESSAGE("no IPv4 mapped bind: " << s.report_text);
			return;
		}
		tcp_client c(loopback(s.tcp_port()));
		c.send("who");
		CHECK(c.read_line().starts_with("127.0.0.1 "));
	}
	TEST_CASE("an IPv6 peer: ::1") {
		auto o = peer_options(tcp_options());
		o.listen[0].host = "::1";
		server_thread s(o);
		s.wait_listening(1);
		if (s.done) return;
		tcp_client c({ ba::ip::make_address("::1"), s.tcp_port() });
		c.send("who");
		CHECK(has(c.read_line(), "::1 "));
	}
	TEST_CASE("a websocket peer: its address") {
		server_thread s(peer_options(ws_options()));
		auto t = ws_connect(s.tcp_port());
		std::string l;
		CHECK(t->send_line("who").has_value());
		REQUIRE(t->read_line(l) == read_status::ok);
		CHECK(has(l, "127.0.0.1 "));
	}
}

// The client sends @p bytes and ends its output.
static void send_and_end(tcp_client& c, const std::string& bytes) {
	c.send_raw(bytes);
	boost::system::error_code ec;
	c.sock.shutdown(tcp::socket::shutdown_send, ec);
	REQUIRE_FALSE(ec);
}

struct held_reply_state {
	std::atomic<reply_sink*> sink{ nullptr };
	std::atomic<int> acquired{ 0 }, closed{ 0 }, skipped{ 0 };
	std::promise<void> first, second;
};

struct held_reply_handler : session_handler {
	held_reply_handler(std::shared_ptr<held_reply_state> s, int m)
		: state(std::move(s)), mode(m) {}
	std::shared_ptr<held_reply_state> state;
	int mode;
	std::thread worker;
	void on_text(std::string_view, reply_sink& out) override {
		state->sink = &out;
		if (mode == 4) out.close();
		out.hold();
		if (mode == 0 || mode == 4) out.hold();
		state->acquired = 1;
		if (mode == 1) return;
		try {
			if (mode == 3) throw std::runtime_error("thread start failed");
			worker = std::thread([s = state, mode = mode] {
				auto post_reply = [s](bool failed, std::string text) {
					line_server_post([s, failed, text = std::move(text)] {
						auto* sink = s->sink.load();
						if (!sink) { ++s->skipped; return; }
						try {
							if (!failed) sink->write(text);
						} catch (...) { sink->release(); throw; }
						sink->release();
					});
				};
				if (s->first.get_future().wait_for(std::chrono::seconds(5))
						!= std::future_status::ready) return;
				try {
					if (mode == 2) throw std::runtime_error("computation failed");
					post_reply(false, "first");
				} catch (...) { post_reply(true, {}); return; }
				if (s->second.get_future().wait_for(std::chrono::seconds(5))
						== std::future_status::ready) post_reply(false, "second");
			});
		} catch (...) { out.release(); }
	}
	void on_close() override { state->sink = nullptr; ++state->closed; }
	~held_reply_handler() override { if (worker.joinable()) worker.join(); }
};

static line_server_options held_options(std::shared_ptr<held_reply_state> state,
		int mode = 0) {
	auto o = tcp_options();
	o.raw_lines = true;
	o.eof_ends_line = true;
	o.idle_timeout_seconds = 0;
	o.make_handler = [state, mode](const line_session&) {
		return std::make_unique<held_reply_handler>(state, mode);
	};
	return o;
}

struct held_close_state {
	std::atomic<reply_sink*> sink{ nullptr };
	std::atomic<int> requests{ 0 }, acquired{ 0 }, closed{ 0 }, resumed{ 0 };
};

struct held_close_handler : session_handler {
	held_close_handler(std::shared_ptr<held_close_state> s, bool timeout)
		: state(std::move(s)), eof_timeout(timeout) {}
	std::shared_ptr<held_close_state> state;
	bool eof_timeout;
	void on_text(std::string_view, reply_sink& out) override {
		++state->requests;
		state->sink = &out;
		out.hold();
		if (eof_timeout) out.write(std::string(16 * 1024 * 1024, 'x'));
		else {
			out.pause_read(true);
			out.write(std::string(256 * 1024, 'x'));
			out.close();
		}
		state->acquired = 1;
	}
	void on_close() override { state->sink = nullptr; ++state->closed; }
};

TEST_SUITE("line server: the end of the input") {
	TEST_CASE("reply holds: the write timeout closes a held EOF session") {
		auto state = std::make_shared<held_close_state>();
		auto o = tcp_options();
		o.raw_lines = true;
		o.eof_ends_line = true;
		o.idle_timeout_seconds = 0;
		o.write_timeout_seconds = 1;
		o.make_handler = [state](const line_session&) {
			return std::make_unique<held_close_handler>(state, true);
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.sock.set_option(ba::socket_base::receive_buffer_size(4096));
		// Only EOF delivers this tail, so its held reply precedes the
		// graceful close.
		send_and_end(c, "a");
		CHECK(wait_for(state->acquired, 1));
		CHECK(wait_for(state->closed, 1));
		CHECK(state->requests.load() == 1);
		CHECK(state->sink.load() == nullptr);
	}
	TEST_CASE("reply holds: a resume after a close request reads no more input") {
		for (bool extra_line : {false, true}) {
			auto state = std::make_shared<held_close_state>();
			auto o = tcp_options();
			o.raw_lines = true;
			o.idle_timeout_seconds = 0;
			o.max_output_bytes = 1;
			o.make_handler = [state](const line_session&) {
				return std::make_unique<held_close_handler>(state, false);
			};
			server_thread s(o);
			tcp_client c(loopback(s.tcp_port()));
			c.send("first");
			CHECK(wait_for(state->acquired, 1));
			send_and_end(c, extra_line ? "second\n" : "");
			CHECK(line_server_post([state] {
				if (auto* sink = state->sink.load()) sink->pause_read(false);
				state->resumed = 1;
			}));
			CHECK(wait_for(state->resumed, 1));
			CHECK(c.read_line() == std::string(256 * 1024, 'x'));
			// EOF alone makes an unwanted read force close despite the hold.
			CHECK_FALSE(c.at_eof(100));
			CHECK(state->requests.load() == 1);
			CHECK(state->closed.load() == 0);
			CHECK(line_server_post([state] {
				if (auto* sink = state->sink.load()) sink->release();
			}));
			CHECK(read_to_close(c).empty());
			CHECK(c.eof_seen);
			CHECK(wait_for(state->closed, 1));
			CHECK(state->requests.load() == 1);
		}
	}

	TEST_CASE("reply holds: a worker answers after EOF with two releases") {
		for (int mode : {0, 4}) {
			auto state = std::make_shared<held_reply_state>();
			server_thread s(held_options(state, mode));
			tcp_client c(loopback(s.tcp_port()));
			send_and_end(c, "a\n");
			CHECK(wait_for(state->acquired, 1));
			CHECK_FALSE(c.at_eof(100));
			CHECK(c.in_buf.empty());
			state->first.set_value();
			CHECK(c.read_line() == "first");
			CHECK_FALSE(c.at_eof(100));
			state->second.set_value();
			CHECK(read_to_close(c) == "second\n");
			CHECK(c.eof_seen);
			CHECK(wait_for(state->closed, 1));
		}
	}
	TEST_CASE("reply holds: server stop forces an unreleased hold closed") {
		auto state = std::make_shared<held_reply_state>();
		server_thread s(held_options(state, 1));
		tcp_client c(loopback(s.tcp_port()));
		send_and_end(c, "a\n");
		CHECK(wait_for(state->acquired, 1));
		CHECK_FALSE(c.at_eof(100));
		s.stop();
		CHECK(state->closed.load() == 1);
		CHECK(c.at_eof());
		CHECK_FALSE(line_server_post([state] {
			if (auto* sink = state->sink.load()) sink->release();
		}));
	}
	TEST_CASE("reply holds: failed computation and thread start release") {
		for (int mode : {2, 3}) {
			auto state = std::make_shared<held_reply_state>();
			server_thread s(held_options(state, mode));
			tcp_client c(loopback(s.tcp_port()));
			send_and_end(c, "a\n");
			CHECK(wait_for(state->acquired, 1));
			state->first.set_value();
			CHECK(read_to_close(c).empty());
			CHECK(c.eof_seen);
			CHECK(wait_for(state->closed, 1));
		}
	}
	TEST_CASE("reply holds: idle timeout forces close and a late release skips") {
		auto state = std::make_shared<held_reply_state>();
		auto o = held_options(state, 1);
		o.idle_timeout_seconds = 1;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		send_and_end(c, "a\n");
		CHECK(wait_for(state->acquired, 1));
		CHECK(c.at_eof(5000));
		CHECK(wait_for(state->closed, 1));
		CHECK(line_server_post([state] {
			if (auto* sink = state->sink.load()) sink->release();
			else ++state->skipped;
		}));
		CHECK(wait_for(state->skipped, 1));
	}

	TEST_CASE("the default drops the rest with no newline") {
		CHECK_FALSE(line_server_options{}.eof_ends_line);
		std::atomic<int> json_lines{ 0 };
		server_thread s(raw_options(tcp_options(), json_lines));
		tcp_client c(loopback(s.tcp_port()));
		send_and_end(c, "a\nrest");
		CHECK(read_to_close(c) == "got:a\n");
		CHECK(c.eof_seen);
	}
	TEST_CASE("eof_ends_line: the rest is one more line, then the close") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(tcp_options(), json_lines);
		o.eof_ends_line = true;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		send_and_end(c, "a\nrest");
		CHECK(read_to_close(c) == "got:a\ngot:rest\n");
		CHECK(c.eof_seen);
	}
	TEST_CASE("eof_ends_line: the answers of the last full line still go out") {
		std::atomic<int> json_lines{ 0 };
		auto o = raw_options(tcp_options(), json_lines);
		o.eof_ends_line = true;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		send_and_end(c, "a\n");
		CHECK(read_to_close(c) == "got:a\n");
		CHECK(c.eof_seen);
	}
	TEST_CASE("eof_ends_line in the JSON mode: the rest is parsed") {
		auto o = tcp_options();
		o.eof_ends_line = true;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		send_and_end(c, "{\"id\":1}");
		CHECK(read_to_close(c) == "{\"id\":1,\"status\":\"ok\"}\n");
		CHECK(wait_for(s.closes, 1));
	}
}

#ifdef _WIN32
// Records each raw line, for a client that ends before it reads.
struct record_handler : session_handler {
	explicit record_handler(std::shared_ptr<std::atomic<int>> r)
		: rests(std::move(r)) {}
	std::shared_ptr<std::atomic<int>> rests;
	void on_text(std::string_view line, reply_sink&) override {
		if (line == "rest") ++*rests;
	}
};

TEST_SUITE("line server: the end of the input on a named pipe") {
	TEST_CASE("eof_ends_line: the rest of a pipe client that ends is a line") {
		const std::string name = std::string("\\\\.\\pipe\\line_server_eof_")
			+ std::to_string(::GetCurrentProcessId());
		auto rests = std::make_shared<std::atomic<int>>(0);
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, name, 0 } };
		o.json = true;
		o.raw_lines = true;
		o.eof_ends_line = true;
		o.make_handler = [rests](const line_session&) {
			return std::make_unique<record_handler>(rests);
		};
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		HANDLE h = ::CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE,
			0, nullptr, OPEN_EXISTING, 0, nullptr);
		REQUIRE(h != INVALID_HANDLE_VALUE);
		DWORD written = 0;
		CHECK(::WriteFile(h, "rest", 4, &written, nullptr));
		::CloseHandle(h);
		CHECK(wait_for(*rests, 1));
	}
}
#endif

TEST_SUITE("line server: loopback peer") {
	TEST_CASE("127.0.0.1 is a loopback peer") {
		server_thread s(peer_options(tcp_options()));
		tcp_client c(loopback(s.tcp_port()));
		c.send("who");
		CHECK(c.read_line().ends_with(" loopback"));
	}
	TEST_CASE("::1 is a loopback peer") {
		auto o = peer_options(tcp_options());
		o.listen[0].host = "::1";
		server_thread s(o);
		s.wait_listening(1);
		if (s.done) return;
		tcp_client c({ ba::ip::make_address("::1"), s.tcp_port() });
		c.send("who");
		const std::string l = c.read_line();
		CHECK(l.starts_with("::1 "));
		CHECK(l.ends_with(" loopback"));
	}
	TEST_CASE("an IPv4 loopback mapped into IPv6 is a loopback peer") {
		auto o = peer_options(tcp_options());
		o.listen[0].host = "::ffff:127.0.0.1";
		server_thread s(o);
		s.wait_listening(1);
		if (s.done) return;
		tcp_client c(loopback(s.tcp_port()));
		c.send("who");
		const std::string l = c.read_line();
		CHECK(l.starts_with("127.0.0.1 "));
		CHECK(l.ends_with(" loopback"));
	}
#ifdef __linux__
	TEST_CASE("an address of 127.0.0.0/8 other than 127.0.0.1 is a loopback peer") {
		auto o = peer_options(tcp_options());
		o.listen[0].host = "127.0.0.2";
		server_thread s(o);
		s.wait_listening(1);
		REQUIRE_FALSE(s.done.load());
		tcp_client c({ ba::ip::make_address("127.0.0.2"), s.tcp_port() });
		c.send("who");
		const std::string l = c.read_line();
		CHECK(l.ends_with(" loopback"));
	}
#endif
	TEST_CASE("a local socket peer is no loopback address") {
#ifndef _WIN32
		const std::string path =
			line_client_test::socket_path("line_server_lo");
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		o.json = true;
		server_thread s(peer_options(o));
		REQUIRE_FALSE(s.wait_listening(1).empty());
		line_client_test::local_client c{
			ba::local::stream_protocol::endpoint(path) };
		c.send("who");
		CHECK(c.read_line() == " 0");
#endif
	}
}

TEST_SUITE("line server: start and stop") {
	TEST_CASE("the JSON listening line names the bound port, a stop gives 0") {
		server_thread s(tcp_options());
		const uint16_t port = s.tcp_port();
		REQUIRE(port != 0);
		const auto lines = s.wait_listening(1);
		REQUIRE_FALSE(lines.empty());
		CHECK(lines[0] == "{\"listening\":{\"kind\":\"tcp\",\"port\":"
			+ std::to_string(port) + "}}");
		tcp_client c(loopback(port));
		s.stop();
		REQUIRE(s.value.has_value());
		CHECK(*s.value == 0);
	}
	TEST_CASE("the text listening line names the address and the port") {
		auto o = tcp_options();
		o.json = false;
		server_thread s(o);
		const auto lines = s.wait_listening(1);
		REQUIRE_FALSE(lines.empty());
		CHECK(has(lines[0], " listening on 127.0.0.1:"));
	}
}

TEST_SUITE("line server: max_sessions 0") {
	TEST_CASE("max_sessions 0 takes one session") {
		auto o = tcp_options();
		o.max_sessions = 0;
		server_thread s(o);
		tcp_client c1(loopback(s.tcp_port()));
		c1.send("{\"cmd\":\"open\"}");
		CHECK(has(c1.read_line(), "\"status\":\"ok\""));
		tcp_client c2(loopback(s.tcp_port()));
		CHECK(has(c2.read_line(), o.busy_message));
	}
}

TEST_SUITE("line server: write timeout") {
	TEST_CASE("a tcp client that never reads: the write timer closes it") {
		auto o = tcp_options();
		o.write_timeout_seconds = 1;
		std::atomic<int> closes{ 0 };
		o.make_handler = [&closes](const line_session&) {
			return std::make_unique<large_reply_handler>(closes);
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		// 256 answers of 64 KiB fill the socket buffers, so the writes stall.
		std::string lines;
		for (int i = 0; i != 256; ++i)
			lines += "{\"id\":" + std::to_string(i) + "}\n";
		c.send_raw(lines);
		CHECK(wait_for(closes, 1));
	}
}

TEST_SUITE("line server: idle timeout") {
	TEST_CASE("a quiet tcp session ends after idle_timeout_seconds") {
		auto o = tcp_options();
		o.idle_timeout_seconds = 1;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		CHECK(c.at_eof(5000));
		CHECK(wait_for(s.closes, 1));
	}
	TEST_CASE("idle_timeout_seconds 0 keeps a quiet session") {
		auto o = tcp_options();
		o.idle_timeout_seconds = 0;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
		CHECK_FALSE(c.at_eof(1500));
	}
}

TEST_SUITE("line server: logs") {
	TEST_CASE("log_lines false: no in or out line, the events stay") {
		const auto dir = unique_temp_dir("line_server_no_lines_");
		auto o = tcp_options();
		o.log_dir = dir.string();
		o.log_lines = false;
		o.debug_sessions = true;
		server_thread s(o);
		{
			tcp_client c(loopback(s.tcp_port()));
			c.send("{\"cmd\":\"open\"}");
			CHECK(has(c.read_line(), "\"status\":\"ok\""));
		}
		CHECK(wait_for(s.closes, 1));
		s.stop();
		std::string session_log;
		for (const auto& e : std::filesystem::directory_iterator(dir))
			if (e.path().filename() != "server.log") {
				std::ifstream is(e.path());
				session_log.assign(std::istreambuf_iterator<char>(is), {});
			}
		CHECK(has(session_log, "\"event\":\"new\""));
		CHECK_FALSE(has(session_log, "\"dir\":\"in\""));
		CHECK_FALSE(has(session_log, "\"dir\":\"out\""));
		CHECK_FALSE(has(s.out.text(), "\"dir\":\"in\""));
		std::filesystem::remove_all(dir);
	}
	TEST_CASE("line_server_debug gives a line to on_output") {
		struct debug_handler : session_handler {
			std::string id;
			explicit debug_handler(std::string i) : id(std::move(i)) {}
			void on_line(tref, reply_sink& out) override {
				line_server_debug(jt::build_object({
					jt::build_pair("t", jt::build_string("T")),
					jt::build_pair("dir", jt::build_string("in")),
					jt::build_pair("line", jt::build_string("hello")) }),
					id);
				out.write(jt::build_object({ jt::build_pair("status",
					jt::build_string("ok")) }));
			}
		};
		auto o = tcp_options();
		o.json = false;
		o.make_handler = [](const line_session& se) {
			return std::make_unique<debug_handler>(se.id);
		};
		server_thread s(o);
		const auto lines = s.wait_listening(1);
		REQUIRE_FALSE(lines.empty());
		const auto at = lines[0].rfind(':');
		REQUIRE(at != std::string::npos);
		const auto port = static_cast<uint16_t>(
			std::stoi(lines[0].substr(at + 1)));
		tcp_client c(loopback(port));
		c.send("{\"cmd\":\"open\"}");
		c.send("{\"id\":1}");
		CHECK(c.read_line() == "{\"status\":\"ok\"}");
		s.stop();
		CHECK(has(s.out.text(), "T session "));
		CHECK(has(s.out.text(), " in  hello"));
	}
}

TEST_SUITE("line server: line_server_log") {
	TEST_CASE("an event of the handler goes into server.log and to on_output") {
		struct logging_handler : session_handler {
			void on_line(tref, reply_sink& out) override {
				line_server_log(jt::build_object({ jt::build_pair(
					"event", jt::build_string("handler-event")) }));
				out.write(jt::build_object({ jt::build_pair("status",
					jt::build_string("ok")) }));
			}
		};
		const auto dir = unique_temp_dir("line_server_log_tref_");
		auto o = tcp_options();
		o.log_dir = dir.string();
		o.make_handler = [](const line_session&) {
			return std::make_unique<logging_handler>();
		};
		server_thread s(o);
		{
			tcp_client c(loopback(s.tcp_port()));
			c.send("{\"cmd\":\"open\"}");
			c.send("{\"id\":1}");
			CHECK(c.read_line() == "{\"status\":\"ok\"}");
		}
		s.stop();
		// Windows deletes no file that a stream holds open.
		std::string log;
		{
			std::ifstream is(dir / "server.log");
			log.assign(std::istreambuf_iterator<char>(is), {});
		}
		CHECK(has(log, "\"event\":\"new\""));
		CHECK(has(log, "\"event\":\"handler-event\""));
		CHECK(has(s.out.text(), "handler-event"));
		std::filesystem::remove_all(dir);
	}
}

#ifndef _WIN32
TEST_SUITE("line server: require_same_user") {
	TEST_CASE("require_same_user false: a peer of the same user passes") {
		const std::string path =
			line_client_test::socket_path("line_server_any_user");
		std::filesystem::remove(path);
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		o.require_same_user = false;
		o.json = true;
		server_thread s(o);
		REQUIRE_FALSE(s.wait_listening(1).empty());
		line_client_test::local_client c{
			ba::local::stream_protocol::endpoint(path) };
		c.send("{\"id\":1,\"cmd\":\"open\"}");
		CHECK(c.read_line()
			== "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
	}
}
#endif

// Pauses the read in on_open. The test starts it again through the sink.
struct pausing_handler : session_handler {
	pausing_handler(std::atomic<int>& l,
		std::shared_ptr<std::atomic<reply_sink*>> s)
		: lines(l), sink(std::move(s)) {}
	std::atomic<int>& lines;
	std::shared_ptr<std::atomic<reply_sink*>> sink;
	void on_open(tref, reply_sink& out) override {
		out.pause_read(true);
		*sink = &out;
	}
	void on_line(tref, reply_sink&) override { ++lines; }
	void on_close() override { *sink = nullptr; }
};

TEST_SUITE("line server: pause_read") {
	TEST_CASE("pause_read true stops the read, false starts it again") {
		std::atomic<int> lines{ 0 };
		auto sink = std::make_shared<std::atomic<reply_sink*>>(nullptr);
		auto o = tcp_options();
		o.make_handler = [&lines, sink](const line_session&) {
			return std::make_unique<pausing_handler>(lines, sink);
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		// The pause holds between two reads, so the lines come after it.
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(10);
		while (!sink->load() && std::chrono::steady_clock::now() < deadline)
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		REQUIRE(sink->load());
		c.send("{\"id\":1}");
		c.send("{\"id\":2}");
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		CHECK(lines.load() == 0);
		CHECK(line_server_post([sink] {
			if (reply_sink* out = sink->load()) out->pause_read(false);
		}));
		CHECK(wait_for(lines, 2));
	}
}

// True when a new client gets a session before @p ms pass.
static bool served_within(uint16_t port, int ms) {
	const auto deadline = std::chrono::steady_clock::now()
		+ std::chrono::milliseconds(ms);
	while (std::chrono::steady_clock::now() < deadline) {
		tcp_client c(loopback(port));
		c.send("{\"cmd\":\"open\"}");
		if (has(c.read_line(), "\"status\":\"ok\"")) return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return false;
}

// True when a byte that is sent again and again fails before @p ms pass.
static bool write_fails_within(tcp_client& c, int ms) {
	const auto deadline = std::chrono::steady_clock::now()
		+ std::chrono::milliseconds(ms);
	boost::system::error_code ec;
	while (!ec && std::chrono::steady_clock::now() < deadline) {
		c.sock.write_some(ba::buffer("z", 1), ec);
		if (ec == ba::error::would_block || ec == ba::error::try_again)
			ec = {};
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return bool(ec);
}

static line_server_options tcp_and_ws_options() {
	auto o = tcp_options();
	o.listen.push_back({ .kind = line_transport_kind::websocket,
		.port = 0, .ws_path = "/ws" });
	return o;
}

// A session that the server closes after a long line, and a client that
// keeps its end open, so the socket lingers.
static line_server_options one_session_options() {
	auto o = tcp_options();
	o.max_sessions = 1;
	o.max_line = 16;
	o.when_too_long = oversize_policy::reply_and_close;
	return o;
}

static void close_after_long_line(tcp_client& c) {
	c.send("{\"cmd\":\"open\"}");
	REQUIRE(has(c.read_line(), "\"status\":\"ok\""));
	c.send(std::string(40, 'x'));
	CHECK(has(c.read_line(), "\"error\""));
	CHECK(c.at_eof(5000));
}

// Holds the io loop of the server in on_line until the test opens it, so
// the bytes of a later client are in the server socket before its refusal.
struct held_loop {
	std::promise<void> promise;
	std::shared_future<void> opened = promise.get_future().share();
	std::atomic<int> entered{ 0 };
	bool open_called = false;
	void open() {
		if (open_called) return;
		open_called = true;
		promise.set_value();
	}
};

struct holding_handler : session_handler {
	explicit holding_handler(std::shared_ptr<held_loop> h)
		: held(std::move(h)) {}
	std::shared_ptr<held_loop> held;
	void on_open(tref first_line, reply_sink& out) override {
		out.write(jt::set_member(first_line, "status",
			jt::build_string("ok")));
	}
	void on_line(tref, reply_sink&) override {
		++held->entered;
		held->opened.wait();
	}
};

// Opens the loop at the end of a case also after a failed REQUIRE, so the
// server can stop.
struct loop_opener {
	std::shared_ptr<held_loop> held;
	~loop_opener() { held->open(); }
};

#ifdef __linux__
// One byte to a peer that can be gone already. True when the write fails,
// because a reset that came before it takes the socket error with it.
static bool poke(tcp_client& c) {
	boost::system::error_code ec;
	c.sock.write_some(ba::buffer("x", 1), ec);
	return ec && ec != ba::error::would_block && ec != ba::error::try_again;
}

// The refused client sends while the loop is held, then the refusal comes.
static void check_end_after_refusal(uint16_t port, held_loop& held,
	const std::string& request, std::string_view message)
{
	tcp_client c(loopback(port));
	c.send_raw(request);
	held.open();
	REQUIRE(c.wait_peer_closed());
	const std::string answer = c.read_to_end();
	CHECK(has(answer, message));
	CHECK_MESSAGE(c.ended_cleanly(), c.last_error_text());
	const int err = c.reset_error();
	const std::string text = "socket error " + std::to_string(err) + ": "
		+ std::strerror(err);
	CHECK_MESSAGE(err == 0, text);
}
#endif

// Each client sends before it reads, as a real client does. A close with
// unread input sends a reset, which can take the message from the client.
TEST_SUITE("line server: the close after a last message") {
#ifdef __linux__
	TEST_CASE("the busy message comes with an end, not a reset") {
		auto held = std::make_shared<held_loop>();
		auto o = tcp_options();
		o.max_sessions = 1;
		o.make_handler = [held](const line_session&) {
			return std::make_unique<holding_handler>(held);
		};
		server_thread s(o);
		loop_opener opener{ held };
		tcp_client first(loopback(s.tcp_port()));
		first.send("{\"cmd\":\"open\"}");
		REQUIRE(has(first.read_line(), "\"status\":\"ok\""));
		first.send("{\"hold\":1}");
		REQUIRE(wait_for(held->entered, 1));
		check_end_after_refusal(s.tcp_port(), *held,
			"{\"cmd\":\"open\"}\n", o.busy_message);
	}
	TEST_CASE("the 503 of a websocket upgrade comes with an end, not a reset") {
		auto held = std::make_shared<held_loop>();
		auto o = ws_options();
		o.max_sessions = 1;
		o.when_full = full_policy::close_silent;
		o.make_handler = [held](const line_session&) {
			return std::make_unique<holding_handler>(held);
		};
		server_thread s(o);
		loop_opener opener{ held };
		auto t1 = ws_connect(s.tcp_port());
		std::string l;
		CHECK(t1->send_line("{\"cmd\":\"open\"}").has_value());
		REQUIRE(t1->read_line(l) == read_status::ok);
		CHECK(t1->send_line("{\"hold\":1}").has_value());
		REQUIRE(wait_for(held->entered, 1));
		check_end_after_refusal(s.tcp_port(), *held,
			upgrade_request("/ws", ""), "HTTP/1.1 503 Service Unavailable");
	}
	TEST_CASE("a local socket: the busy message comes with an end, not a reset") {
		const std::string path =
			line_client_test::socket_path("line_server_linger");
		std::filesystem::remove(path);
		auto held = std::make_shared<held_loop>();
		line_server_options o;
		o.listen = { { line_transport_kind::local_socket, path, 0 } };
		o.json = true;
		o.max_sessions = 1;
		o.make_handler = [held](const line_session&) {
			return std::make_unique<holding_handler>(held);
		};
		server_thread s(o);
		loop_opener opener{ held };
		REQUIRE_FALSE(s.wait_listening(1).empty());
		using endpoint = ba::local::stream_protocol::endpoint;
		line_client_test::local_client first{ endpoint(path) };
		first.send("{\"cmd\":\"open\"}");
		REQUIRE(has(first.read_line(), "\"status\":\"ok\""));
		first.send("{\"hold\":1}");
		REQUIRE(wait_for(held->entered, 1));
		line_client_test::local_client c{ endpoint(path) };
		c.send("{\"cmd\":\"open\"}");
		held->open();
		REQUIRE(c.wait_peer_closed());
		CHECK(has(c.read_to_end(), o.busy_message));
		CHECK_MESSAGE(c.ended_cleanly(), c.last_error_text());
		CHECK(c.reset_error() == 0);
	}
	// A refusal of each kind in turn, so both kinds fill the 64 places and
	// the last 8 refusals are 4 connections and 4 upgrades.
	TEST_CASE("at most 64 refused clients of both kinds linger") {
		auto o = tcp_and_ws_options();
		o.max_sessions = 1;
		server_thread s(o);
		const uint16_t port = listening_port(s, "tcp");
		const uint16_t ws = listening_port(s, "websocket");
		tcp_client a(loopback(port));
		a.send("{\"cmd\":\"open\"}");
		REQUIRE(has(a.read_line(), "\"status\":\"ok\""));
		auto refuse = [&](bool upgrade) {
			auto c = std::make_unique<tcp_client>(
				loopback(upgrade ? ws : port));
			c->send_raw(upgrade ? upgrade_request("/wrong", "")
				: "{\"cmd\":\"open\"}\n");
			REQUIRE(c->wait_peer_closed());
			CHECK(has(c->read_to_end(), upgrade
				? "HTTP/1.1 404 Not Found" : o.busy_message));
			return c;
		};
		constexpr size_t lingering = 64, refused = 72;
		for (int round = 1; round <= 2; ++round) {
			CAPTURE(round);
			std::vector<std::unique_ptr<tcp_client>> clients;
			const auto start = std::chrono::steady_clock::now();
			for (size_t i = 0; i < refused; ++i)
				clients.push_back(refuse(i % 2 == 1));
			a.send("{\"id\":1}");
			CHECK(has(a.read_line(), "\"status\":\"ok\""));
			// A closed socket answers a byte with a reset, a lingering one
			// drops it.
			std::vector<bool> reset(refused, false);
			size_t resets = 0;
			for (size_t i = 0; i < refused; ++i)
				if (poke(*clients[i])) reset[i] = true, ++resets;
			const auto deadline = std::chrono::steady_clock::now()
				+ std::chrono::seconds(5);
			do {
				for (size_t i = 0; i < refused; ++i)
					if (!reset[i] && clients[i]->reset_error(0) != 0)
						reset[i] = true, ++resets;
			} while (resets < refused - lingering
				&& std::chrono::steady_clock::now() < deadline);
			// A slow run passes the time limit of the first clients, so
			// more than 8 clients can end.
			if (std::chrono::steady_clock::now() - start
					< std::chrono::milliseconds(900)) {
				CHECK(std::count(reset.begin(), reset.begin() + lingering,
					true) == 0);
				CHECK(resets == refused - lingering);
			} else CHECK(resets >= refused - lingering);
			// After the time limit each place is free for the next round.
			size_t ended = 0;
			for (auto& c : clients)
				if (write_fails_within(*c, 5000)) ++ended;
			REQUIRE(ended == refused);
		}
	}
	TEST_CASE("the refusal of a full kind comes with an end, not a reset") {
		auto held = std::make_shared<held_loop>();
		auto o = tcp_options();
		o.max_sessions_by_kind.tcp = 1;
		o.make_handler = [held](const line_session&) {
			return std::make_unique<holding_handler>(held);
		};
		server_thread s(o);
		loop_opener opener{ held };
		tcp_client first(loopback(s.tcp_port()));
		first.send("{\"cmd\":\"open\"}");
		REQUIRE(has(first.read_line(), "\"status\":\"ok\""));
		first.send("{\"hold\":1}");
		REQUIRE(wait_for(held->entered, 1));
		check_end_after_refusal(s.tcp_port(), *held,
			"{\"cmd\":\"open\"}\n", o.busy_message);
	}
#endif
	TEST_CASE("a second client is served while a refused one keeps its end open") {
		auto o = tcp_options();
		o.max_sessions = 1;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		{
			tcp_client first(loopback(port));
			first.send("{\"cmd\":\"open\"}");
			REQUIRE(has(first.read_line(), "\"status\":\"ok\""));
			tcp_client refused(loopback(port));
			refused.send("{\"cmd\":\"open\"}");
			CHECK_MESSAGE(has(refused.read_line(), o.busy_message),
				refused.last_error_text());
			first.close();
			REQUIRE(wait_for(s.closes, 1));
			tcp_client next(loopback(port));
			next.send("{\"cmd\":\"open\"}");
			CHECK(has(next.read_line(), "\"status\":\"ok\""));
		}
	}
	TEST_CASE("a session after its last message frees its place at once") {
		server_thread s(one_session_options());
		const uint16_t port = s.tcp_port();
		tcp_client a(loopback(port));
		close_after_long_line(a);
		tcp_client b(loopback(port));
		b.send("{\"cmd\":\"open\"}");
		CHECK(has(b.read_line(), "\"status\":\"ok\""));
	}
	TEST_CASE("a refused upgrade takes no place of max_pending") {
		auto o = ws_options();
		o.max_pending = 1;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		tcp_client a(loopback(port));
		a.send_raw(upgrade_request("/wrong", ""));
		CHECK(has(a.read_to_end(), "HTTP/1.1 404 Not Found"));
		tcp_client b(loopback(port));
		b.send_raw(upgrade_request("/wrong", ""));
		CHECK(b.read_line() == "HTTP/1.1 404 Not Found");
	}
	TEST_CASE("refused upgrades at the default limits stop no tcp session") {
		server_thread s(tcp_and_ws_options());
		const uint16_t ws = listening_port(s, "websocket");
		std::vector<std::unique_ptr<tcp_client>> refused;
		for (int i = 0; i < 16; ++i) {
			refused.push_back(std::make_unique<tcp_client>(loopback(ws)));
			refused.back()->send_raw(upgrade_request("/wrong", ""));
			CHECK(has(refused.back()->read_to_end(),
				"HTTP/1.1 404 Not Found"));
		}
		tcp_client c(loopback(listening_port(s, "tcp")));
		c.send("{\"cmd\":\"open\"}");
		CHECK(has(c.read_line(), "\"status\":\"ok\""));
	}
	// The bytes stay far below the byte limit, so only the time ends it.
	TEST_CASE("a client after the last message ends at the time limit") {
		server_thread s(one_session_options());
		tcp_client a(loopback(s.tcp_port()));
		close_after_long_line(a);
		CHECK(write_fails_within(a, 5000));
	}
	TEST_CASE("a client that sends without end ends at the byte limit") {
		server_thread s(one_session_options());
		const uint16_t port = s.tcp_port();
		tcp_client a(loopback(port));
		close_after_long_line(a);
		const std::string chunk(4096, 'y');
		const auto start = std::chrono::steady_clock::now();
		boost::system::error_code ec;
		while (!ec && std::chrono::steady_clock::now() - start
				< std::chrono::seconds(5)) {
			a.sock.write_some(ba::buffer(chunk), ec);
			if (ec == ba::error::would_block || ec == ba::error::try_again)
				ec = {};
		}
		CHECK(ec);
		// The time limit is one second, so an end before it is the byte limit.
		CHECK(std::chrono::steady_clock::now() - start
			< std::chrono::milliseconds(900));
		CHECK(served_within(port, 5000));
	}
	TEST_CASE("the stop ends a session after its last message at once") {
		auto s = std::make_unique<server_thread>(one_session_options());
		tcp_client a(loopback(s->tcp_port()));
		close_after_long_line(a);
		const auto start = std::chrono::steady_clock::now();
		s->stop();
		CHECK(std::chrono::steady_clock::now() - start
			< std::chrono::milliseconds(900));
		s.reset();
		// The server holds no end any more, so its reset fails a write.
		CHECK(write_fails_within(a, 5000));
	}
}

// Sends @p prefix and more lines than one read takes, so input stays
// unread at the refusal. The client then gets @p answer and an end, and no
// reset that can drop the answer unread.
static void check_drained_refusal(uint16_t port, std::string_view answer,
	std::string_view prefix = "")
{
	tcp_client refused(loopback(port));
	std::string lines(prefix);
	for (int k = 0; k != 64; ++k)
		lines += "{\"cmd\":\"open\",\"pad\":\"" + std::string(200, 'x')
			+ "\"}\n";
	refused.send_raw(lines);
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(has(refused.read_line(), answer));
	boost::system::error_code ec;
	const std::string late = "{}\n";
	refused.sock.write_some(ba::buffer(late), ec);
	CHECK_MESSAGE(!ec, ec.message());
	const auto until = std::chrono::steady_clock::now()
		+ std::chrono::milliseconds(5000);
	for (char tmp[512];;) {
		refused.sock.read_some(ba::buffer(tmp), ec);
		if (ec != ba::error::would_block && ec != ba::error::try_again)
			break;
		if (std::chrono::steady_clock::now() >= until) break;
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	CHECK_MESSAGE(ec == ba::error::eof, ec.message());
}

// Each refusal ends through the drain after a last message, and the refused
// client holds no session place and no place of max_pending.
TEST_SUITE("line server: refusals") {
	TEST_CASE("a draining refusal leaves a slot for the next client") {
		for (int limit = 0; limit != 3; ++limit) {
			CAPTURE(limit);
			auto o = tcp_options();
			o.max_sessions = limit == 0 ? 1 : 100;
			if (limit == 1) o.max_sessions_by_kind.tcp = 1;
			o.max_pending = limit == 2 ? 1 : 100;
			o.authenticate = [](tref first, const peer_info&) {
				return jt::get(first).find("allow") != nullptr;
			};
			server_thread s(o);
			const uint16_t port = s.tcp_port();
			tcp_client refused(loopback(port));
			refused.send("{\"cmd\":\"open\"}");
			REQUIRE(has(refused.read_line(), "Login refused"));
			tcp_client next(loopback(port));
			next.send("{\"cmd\":\"open\",\"allow\":true}");
			CHECK(has(next.read_line(), "\"status\":\"ok\""));
		}
	}
	TEST_CASE("a refused upgrade leaves session and pending slots free") {
		auto o = ws_options();
		o.max_sessions = 1;
		o.max_sessions_by_kind.websocket = 1;
		o.max_pending = 1;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		tcp_client refused(loopback(port));
		refused.send_raw(upgrade_request("/wrong", ""));
		REQUIRE(refused.read_line() == "HTTP/1.1 404 Not Found");
		auto next = ws_connect(port);
		CHECK(next->send_line("{\"cmd\":\"open\"}").has_value());
		std::string line;
		REQUIRE(next->read_line(line) == read_status::ok);
		CHECK(has(line, "\"status\":\"ok\""));
	}
	TEST_CASE("a refused client can send at once or stay silent") {
		auto o = tcp_options();
		o.max_pending = 1;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		tcp_client first(loopback(port));
		tcp_client sent(loopback(port));
		sent.send("{\"cmd\":\"open\"}");
		CHECK(has(sent.read_line(), o.busy_message));
		CHECK(sent.at_eof(5000));
		tcp_client silent(loopback(port));
		CHECK(has(silent.read_line(), o.busy_message));
		CHECK(silent.at_eof(5000));
	}
	TEST_CASE("a refused client that writes first gets the refusal and an end") {
		auto o = tcp_options();
		o.authenticate = [](tref, const peer_info&) { return false; };
		server_thread s(o);
		check_drained_refusal(s.tcp_port(), "Login refused");
	}
	TEST_CASE("a login wait gets its refusal and an end") {
		static const std::string token = "s3cret";
		server_thread s(login_options(token));
		const uint16_t port = s.tcp_port();
		fail_logins(port, 3);
		check_drained_refusal(port, "Too many failed logins");
	}
	// The two other refusals of a client that still sends.
	TEST_CASE("a first line that does not parse gets its error and an end") {
		server_thread s(tcp_options());
		check_drained_refusal(s.tcp_port(), "\"status\":\"error\"", "{\n");
	}
	TEST_CASE("reply_and_close gets the error of a long line and an end") {
		auto o = tcp_options();
		o.max_line = 100;
		o.when_too_long = oversize_policy::reply_and_close;
		server_thread s(o);
		check_drained_refusal(s.tcp_port(),
			parser_strings::messages::line_too_long);
	}
	// Above the 64 places a new refusal closes at once, so no client keeps
	// the places of all others.
	TEST_CASE("a refusal over the 64 places closes at once") {
		auto o = tcp_options();
		o.max_pending = 100;
		// 65 failed logins must not start a login wait
		o.logins.max_failures = 0;
		o.authenticate = [](tref first, const peer_info&) {
			return jt::get(first).find("allow") != nullptr;
		};
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		constexpr size_t places = 64;
		std::vector<std::unique_ptr<tcp_client>> refused;
		const auto start = std::chrono::steady_clock::now();
		for (size_t k = 0; k != places + 1; ++k) {
			refused.push_back(std::make_unique<tcp_client>(loopback(port)));
			refused.back()->send("{\"cmd\":\"open\"}");
			REQUIRE(has(refused.back()->read_line(), "Login refused"));
		}
		// A slow run passes the time limit of the first refusals, so their
		// places are free for the last one.
		if (std::chrono::steady_clock::now() - start
				< std::chrono::milliseconds(500)) {
			CHECK(write_fails_within(*refused.back(), 200));
			CHECK_FALSE(write_fails_within(*refused.front(), 100));
		}
		tcp_client next(loopback(port));
		next.send("{\"cmd\":\"open\",\"allow\":true}");
		CHECK(has(next.read_line(), "\"status\":\"ok\""));
	}
	// The time limit of the drain bounds a client that sends few bytes.
	TEST_CASE("a drain ends at its time when the client sends with no end") {
		auto o = tcp_options();
		o.authenticate = [](tref, const peer_info&) { return false; };
		server_thread s(o);
		tcp_client refused(loopback(s.tcp_port()));
		refused.send("{\"cmd\":\"open\"}");
		REQUIRE(has(refused.read_line(), "Login refused"));
		const auto start = std::chrono::steady_clock::now();
		CHECK(write_fails_within(refused, 5000));
		CHECK(std::chrono::steady_clock::now() - start
			>= std::chrono::milliseconds(500));
	}
	TEST_CASE("a drained refusal leaves no slot taken") {
		auto o = tcp_options();
		o.max_sessions = 1;
		o.max_pending = 1;
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		{
			tcp_client first(loopback(port));
			first.send("{\"cmd\":\"open\"}");
			REQUIRE(has(first.read_line(), "\"status\":\"ok\""));
			tcp_client refused(loopback(port));
			REQUIRE(has(refused.read_line(), o.busy_message));
			REQUIRE(refused.at_eof(5000));
			first.close();
		}
		REQUIRE(wait_for(s.closes, 1));
		tcp_client next(loopback(port));
		next.send("{\"cmd\":\"open\"}");
		CHECK(has(next.read_line(), "\"status\":\"ok\""));
	}
	// The client sends nothing, so the close of the server sends no reset
	// that drops the part of the answer that came.
	TEST_CASE("an HTTP refusal that the client does not read ends at its time") {
		auto o = ws_options();
		o.max_pending = 1;
		// more than the sockets hold, so the write waits for the client
		o.busy_message = std::string(size_t{ 32 } * 1024 * 1024, 'x');
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		tcp_client first(loopback(port));
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		tcp_client refused(loopback(port));
		std::this_thread::sleep_for(std::chrono::milliseconds(3000));
		const std::string answer = read_to_close(refused);
		CHECK(has(answer, "HTTP/1.1 503 Service Unavailable"));
		CHECK(answer.size() < o.busy_message.size());
		CHECK(refused.eof_seen);
	}
	// The refusal of an origin gives back its pending slot, and the time
	// limit ends a client that reads nothing.
	TEST_CASE("a refused origin holds no pending slot and ends at its time") {
		auto o = ws_options();
		o.max_pending = 1;
		// more than the sockets hold, so the write waits for the client
		o.origin_refusal_message = std::string(size_t{ 32 } * 1024 * 1024,
			'x');
		server_thread s(o);
		const uint16_t port = s.tcp_port();
		tcp_client refused(loopback(port));
		refused.send_raw(upgrade_request("/ws", "http://evil.example"));
		REQUIRE(refused.read_line() == "HTTP/1.1 101 Switching Protocols");
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		auto next = ws_connect(port);
		CHECK(next->send_line("{\"cmd\":\"open\"}").has_value());
		std::string line;
		REQUIRE(next->read_line(line) == read_status::ok);
		CHECK(has(line, "\"status\":\"ok\""));
		std::this_thread::sleep_for(std::chrono::milliseconds(2000));
		const std::string answer = read_to_close(refused);
		CHECK(answer.size() < o.origin_refusal_message->size());
		// the header of one unmasked text frame of 32 MiB, then its text
		const std::string frame_start = std::string{ '\x81', '\x7f',
			0, 0, 0, 0, '\x02', 0, 0, 0 } + "xxxx";
		CHECK(has(answer, frame_start));
	}
}

// Holds the request while a gc runs on another thread. The reply is the
// request text when the store kept every node, else {"freed":true}.
struct gc_during_line_handler : session_handler {
	void on_open(tref first_line, reply_sink& out) override {
		out.write(jt::set_member(first_line, "status",
			jt::build_string("ok")));
	}
	void on_line(tref request, reply_sink& out) override {
		const size_t before = jt::m_size();
		std::latch gc_done(1);
		std::thread gc_thread([&gc_done] {
			jt::gc();
			gc_done.count_down();
		});
		gc_done.wait();
		gc_thread.join();
		if (jt::m_size() != before) {
			out.write(std::string("{\"freed\":true}"));
			return;
		}
		out.write(jt::get(request).to_str());
	}
};

TEST_SUITE("line server: gc pause") {
	TEST_CASE("a gc on another thread keeps the request of a running handler") {
		auto o = tcp_options();
		o.make_handler = [](const line_session&) {
			return std::make_unique<gc_during_line_handler>();
		};
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send("{\"cmd\":\"open\"}");
		CHECK(c.read_line() == "{\"cmd\":\"open\",\"status\":\"ok\"}");
		c.send("{\"id\":2,\"cmd\":\"held\",\"list\":[1,2,3]}");
		CHECK(c.read_line() == "{\"id\":2,\"cmd\":\"held\",\"list\":[1,2,3]}");
	}
	TEST_CASE("a posted closure runs inside a gc pause") {
		server_thread s(tcp_options());
		s.tcp_port();
		std::atomic<int> depth{ -1 };
		REQUIRE(line_server_post([&depth] {
			depth = bintree<format::json::node>::gc_pause_depth.load();
		}));
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(10);
		while (depth.load() < 0 && std::chrono::steady_clock::now() < deadline)
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		CHECK(depth.load() > 0);
	}
}

struct pause_state {
	std::mutex m;
	std::vector<std::string> lines;
	// The handler pauses the read after each of these lines.
	std::vector<std::string> pause_after;
	// After this line, the handler waits, then pauses and resumes at once.
	std::string toggle_after;
	// With a limit, the handler pauses at this count of open lines, and a
	// post on the io loop answers them all and resumes the read.
	size_t limit = 0;
	size_t open = 0;
	std::atomic<size_t> worst{ 0 };
	std::atomic<bool> inside{ false }, reentered{ false };
	std::atomic<reply_sink*> sink{ nullptr };
	std::atomic<int> count{ 0 }, closed{ 0 };
	std::vector<std::string> got() {
		std::lock_guard lock(m);
		return lines;
	}
};

struct pause_handler : session_handler {
	explicit pause_handler(std::shared_ptr<pause_state> s)
		: state(std::move(s)) {}
	std::shared_ptr<pause_state> state;
	void record(std::string line, reply_sink& out) {
		if (state->inside.exchange(true)) state->reentered = true;
		state->sink = &out;
		bool pause;
		const bool toggle = !state->toggle_after.empty()
			&& line == state->toggle_after;
		{
			std::lock_guard lock(state->m);
			pause = std::find(state->pause_after.begin(),
				state->pause_after.end(), line)
				!= state->pause_after.end();
			state->lines.push_back(std::move(line));
		}
		++state->count;
		if (pause) out.pause_read(true);
		if (toggle) {
			// The next bytes of the client reach the socket in this wait.
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
			out.pause_read(true);
			out.pause_read(false);
		}
		if (state->limit != 0) {
			++state->open;
			state->worst = std::max(state->worst.load(), state->open);
			if (state->open >= state->limit) {
				out.pause_read(true);
				ba::post(line_server_io(), [s = state] {
					s->open = 0;
					if (reply_sink* o = s->sink.load()) o->pause_read(false);
				});
			}
		}
		state->inside = false;
	}
	void on_text(std::string_view line, reply_sink& out) override {
		record(std::string(line), out);
	}
	bool on_line_too_long(reply_sink& out) override {
		record("<too long>", out);
		return true;
	}
	void on_close() override { state->sink = nullptr; ++state->closed; }
};

static line_server_options pause_options(line_server_options o,
	std::shared_ptr<pause_state> state)
{
	o.raw_lines = true;
	o.idle_timeout_seconds = 0;
	o.make_handler = [state](const line_session&) {
		return std::make_unique<pause_handler>(state);
	};
	return o;
}

// Runs @p fn on the io loop of the server and waits for its end.
static void on_io(std::function<void()> fn) {
	auto done = std::make_shared<std::promise<void>>();
	auto ended = done->get_future();
	REQUIRE(line_server_post([fn, done] {
		fn();
		done->set_value();
	}));
	REQUIRE(ended.wait_for(std::chrono::seconds(10))
		== std::future_status::ready);
}

static void set_pause(std::shared_ptr<pause_state> state, bool paused) {
	on_io([state, paused] {
		if (reply_sink* o = state->sink.load()) o->pause_read(paused);
	});
}

// True when @p v still has the value @p want after a short wait, so no
// line came during the pause.
static bool stays(const std::atomic<int>& v, int want) {
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	return v.load() == want;
}

using lines_t = std::vector<std::string>;

TEST_SUITE("line server: a pause inside one read") {
	TEST_CASE("the rest of the read waits, the resume gives it in order") {
		auto state = std::make_shared<pause_state>();
		state->pause_after = { "carry\n", "l3\n" };
		auto o = pause_options(tcp_options(), state);
		o.raw_line_ends = true;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw("car");
		// The server reads the start of the first line in a read of its own.
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		c.send_raw("ry\nl1\nl2\nl3\nl4\nl5\n");
		CHECK(wait_for(state->count, 1));
		CHECK(stays(state->count, 1));
		// No socket read starts while kept lines wait.
		c.send_raw("l6\n");
		CHECK(stays(state->count, 1));
		set_pause(state, false);
		CHECK(wait_for(state->count, 4));
		CHECK(stays(state->count, 4));
		set_pause(state, false);
		CHECK(wait_for(state->count, 7));
		CHECK(state->got() == lines_t{ "carry\n", "l1\n", "l2\n", "l3\n",
			"l4\n", "l5\n", "l6\n" });
		CHECK_FALSE(state->reentered.load());
	}
	TEST_CASE("many short lines in one read: a limit of 2 holds") {
		auto state = std::make_shared<pause_state>();
		state->limit = 2;
		server_thread s(pause_options(tcp_options(), state));
		tcp_client c(loopback(s.tcp_port()));
		std::string many;
		for (int i = 0; i != 4000; ++i) many += "x\n";
		c.send_raw(many);
		CHECK(wait_for(state->count, 4000));
		CHECK(state->worst.load() <= 2);
		CHECK_FALSE(state->reentered.load());
	}
	TEST_CASE("a pause between two reads holds the next read") {
		auto state = std::make_shared<pause_state>();
		auto o = pause_options(tcp_options(), state);
		o.eof_ends_line = true;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw("a\n");
		CHECK(wait_for(state->count, 1));
		// The pause comes from the io loop while the next read waits.
		set_pause(state, true);
		send_and_end(c, "b\nrest");
		CHECK(stays(state->count, 1));
		set_pause(state, false);
		CHECK(wait_for(state->count, 3));
		CHECK(state->got() == lines_t{ "a", "b", "rest" });
		CHECK(read_to_close(c).empty());
		CHECK(c.eof_seen);
		CHECK(wait_for(state->closed, 1));
	}
	TEST_CASE("a pause and a resume inside one line start no read") {
		auto state = std::make_shared<pause_state>();
		state->toggle_after = "t";
		server_thread s(pause_options(tcp_options(), state));
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw("t\nxy\n");
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		c.send_raw("ab\n");
		CHECK(wait_for(state->count, 3));
		CHECK(stays(state->count, 3));
		CHECK(state->got() == lines_t{ "t", "xy", "ab" });
	}
	TEST_CASE("a close in a pause drops the kept lines") {
		auto state = std::make_shared<pause_state>();
		state->pause_after = { "a" };
		server_thread s(pause_options(tcp_options(), state));
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw("a\nb\nc\n");
		CHECK(wait_for(state->count, 1));
		CHECK(stays(state->count, 1));
		on_io([state] {
			if (reply_sink* o = state->sink.load()) o->close();
		});
		CHECK(c.at_eof(5000));
		CHECK(wait_for(state->closed, 1));
		CHECK(state->got() == lines_t{ "a" });
	}
	TEST_CASE("eof_ends_line: the end of the input in a pause comes last") {
		auto state = std::make_shared<pause_state>();
		state->pause_after = { "a" };
		auto o = pause_options(tcp_options(), state);
		o.eof_ends_line = true;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		send_and_end(c, "a\nb\nrest");
		CHECK(wait_for(state->count, 1));
		CHECK(stays(state->count, 1));
		CHECK_FALSE(c.at_eof(100));
		set_pause(state, false);
		CHECK(wait_for(state->count, 3));
		CHECK(state->got() == lines_t{ "a", "b", "rest" });
		CHECK(c.at_eof(5000));
		CHECK(wait_for(state->closed, 1));
	}
	TEST_CASE("eof_ends_line: an end of the input in a pause waits") {
		auto state = std::make_shared<pause_state>();
		auto o = pause_options(tcp_options(), state);
		o.eof_ends_line = true;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw("a\nrest");
		CHECK(wait_for(state->count, 1));
		// The server holds "rest", and its next read gets only the end.
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		set_pause(state, true);
		send_and_end(c, "");
		CHECK(stays(state->count, 1));
		CHECK_FALSE(c.at_eof(100));
		set_pause(state, false);
		CHECK(wait_for(state->count, 2));
		CHECK(state->got() == lines_t{ "a", "rest" });
		CHECK(c.at_eof(5000));
		CHECK(wait_for(state->closed, 1));
	}
	TEST_CASE("a pause before the posted resume runs holds the kept lines") {
		auto state = std::make_shared<pause_state>();
		state->pause_after = { "a" };
		server_thread s(pause_options(tcp_options(), state));
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw("a\nb\nc\n");
		CHECK(wait_for(state->count, 1));
		on_io([state] {
			reply_sink* o = state->sink.load();
			if (!o) return;
			o->pause_read(false);
			o->pause_read(true);
		});
		CHECK(stays(state->count, 1));
		on_io([state] {
			reply_sink* o = state->sink.load();
			if (!o) return;
			o->pause_read(false);
			o->pause_read(true);
			o->pause_read(false);
		});
		CHECK(wait_for(state->count, 3));
		CHECK(state->got() == lines_t{ "a", "b", "c" });
	}
	TEST_CASE("a too long line in the kept bytes gets its answer in order") {
		auto state = std::make_shared<pause_state>();
		state->pause_after = { "a", "<too long>" };
		auto o = pause_options(tcp_options(), state);
		o.max_line = 8;
		server_thread s(o);
		tcp_client c(loopback(s.tcp_port()));
		c.send_raw("a\n" + std::string(20, 'z') + "\nb\n");
		CHECK(wait_for(state->count, 1));
		CHECK(stays(state->count, 1));
		set_pause(state, false);
		// A pause in the answer to the too long line holds the next line.
		CHECK(wait_for(state->count, 2));
		CHECK(stays(state->count, 2));
		set_pause(state, false);
		CHECK(wait_for(state->count, 3));
		CHECK(state->got() == lines_t{ "a", "<too long>", "b" });
	}
	TEST_CASE("websocket: a pause holds the next message") {
		auto state = std::make_shared<pause_state>();
		state->pause_after = { "a" };
		server_thread s(pause_options(ws_options(), state));
		auto t = ws_connect(s.tcp_port());
		CHECK(t->send_line("a").has_value());
		CHECK(t->send_line("b").has_value());
		CHECK(wait_for(state->count, 1));
		CHECK(stays(state->count, 1));
		set_pause(state, false);
		CHECK(wait_for(state->count, 2));
		// The pause comes from the io loop while the next read waits.
		set_pause(state, true);
		CHECK(t->send_line("c").has_value());
		CHECK(stays(state->count, 2));
		set_pause(state, false);
		CHECK(wait_for(state->count, 3));
		CHECK(state->got() == lines_t{ "a", "b", "c" });
	}
}
