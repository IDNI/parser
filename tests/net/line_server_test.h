// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__NET__LINE_SERVER_TEST_H__
#define __IDNI__PARSER__TESTS__NET__LINE_SERVER_TEST_H__

// The helpers of the line server tests. Include it after doctest.

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>

#include "net/line_server.h"
#include "net/line_transport.h"
#include "net/line_client_test.h"
#include "net/line_test_peer.h"

namespace line_server_test {

using namespace idni;
using jt = format::json::tree;
namespace ba = boost::asio;
using ba::ip::tcp;
using line_client_test::tcp_client;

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

inline line_server_options tcp_options() {
	line_server_options o;
	o.listen = { { line_transport_kind::tcp, "", 0 } };
	o.json = true;
	return o;
}

inline tcp::endpoint loopback(uint16_t port) {
	return { ba::ip::make_address("127.0.0.1"), port };
}

inline bool wait_for(const std::atomic<int>& v, int want) {
	auto deadline = std::chrono::steady_clock::now()
		+ std::chrono::seconds(10);
	while (v.load() != want) {
		if (std::chrono::steady_clock::now() > deadline) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return true;
}

inline bool has(const std::string& line, std::string_view part) {
	return line.find(part) != std::string::npos;
}

inline line_server_options ws_options(std::string ws_path = "/ws") {
	line_server_options o;
	o.listen = { { .kind = line_transport_kind::websocket, .port = 0,
		.ws_path = std::move(ws_path) } };
	o.json = true;
	return o;
}

inline std::unique_ptr<line_transport> ws_connect(uint16_t port,
	size_t max_line = 0)
{
	auto t = line_connect({ .kind = line_transport_kind::websocket,
		.host = "127.0.0.1", .port = port, .ws_path = "/ws" },
		{ .max_line = max_line, .timeout_seconds = 10 });
	REQUIRE(t.has_value());
	return std::move(t.value());
}

// The port of the listener of the kind @p kind, among @p listeners.
inline uint16_t listening_port(server_thread& s, std::string_view kind,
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

// A raw upgrade request, so the test sees the HTTP answer of a refusal.
inline std::string upgrade_request(std::string_view target,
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

// One masked text frame of up to 125 bytes. The mask key 0 leaves the
// payload as it is.
inline std::string text_frame(const std::string& payload) {
	REQUIRE(payload.size() <= 125);
	return std::string{ '\x81', char(0x80 | payload.size()),
		0, 0, 0, 0 } + payload;
}

inline std::string binary_frame(const std::string& payload) {
	REQUIRE(payload.size() <= 125);
	return std::string{ '\x82', char(0x80 | payload.size()),
		0, 0, 0, 0 } + payload;
}

// The rest of an HTTP answer, up to the close of the server.
inline std::string read_to_close(tcp_client& c) {
	const auto deadline = std::chrono::steady_clock::now()
		+ std::chrono::seconds(10);
	while (c.read_until(deadline)) {}
	return c.in_buf;
}

} // namespace line_server_test

#endif // __IDNI__PARSER__TESTS__NET__LINE_SERVER_TEST_H__
