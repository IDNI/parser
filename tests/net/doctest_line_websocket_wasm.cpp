// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT
#include "quiet_doctest.h"
#include "net/line_client.h"
#include "net/line_transport.h"
#include "parser_strings.h"
#include "line_send_check.h"

#include <emscripten.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

using namespace idni;

namespace {

uint16_t peer_port = 0;

EM_ASYNC_JS(int, wait_queued, (size_t count), {
	const deadline = performance.now() + 2000;
	while (performance.now() < deadline) {
		const api = Module['tau_line_websockets'];
		if (api && Array.from(api.handles.values()).some(s => s.queue.length >= count)) return 1;
		await new Promise(resolve => setTimeout(resolve, 5));
	}
	return 0;
});

EM_JS(void, start_tick, (), {
	Module['line_ws_tick'] = false;
	setTimeout(() => { Module['line_ws_tick'] = true; }, 1);
});

EM_JS(int, tick_ran, (), { return Module['line_ws_tick'] === true; });

line_limits limits() {
	return { .timeout_seconds = 2, .connect_timeout_seconds = 2,
		.close_timeout_seconds = 1 };
}

connect_target target(bool secure = false) {
	return { .kind = line_transport_kind::websocket, .host = "127.0.0.1",
		.port = peer_port, .ws_path = "/rpc", .secure = secure };
}

std::unique_ptr<line_transport> connected(const line_limits& current = limits()) {
	auto result = line_connect(target(), current);
	REQUIRE(result.has_value());
	return std::move(result.value());
}

void read_ok(line_transport& transport, std::string_view expected) {
	std::string line = "discard";
	CHECK(transport.read_line(line) == read_status::ok);
	CHECK(bool(line == expected));
}

void read_failed(line_transport& transport, read_status expected) {
	std::string line = "discard";
	CHECK(transport.read_line(line) == expected);
	CHECK(line.empty());
}

void check_connect_failure(bool secure = false) {
	auto result = line_connect(target(secure), limits());
	REQUIRE_FALSE(result.has_value());
	const auto& report = result.report();
	REQUIRE(report.nodes().size() == 1);
	CHECK(report.nodes()[0].tag == diagnostics::code::io_error);
	CHECK(report.str(report.nodes()[0].key) == parser_strings::messages::connect_server_failed);
}

} // namespace

TEST_CASE("echo") {
	auto transport = connected();
	CHECK(transport->send_line(std::string_view{}).has_value());
	read_ok(*transport, "");
	for (const std::string_view text : { "text", "\xc3\xa9\xf0\x9f\x98\x80" }) {
		CHECK(transport->send_line(text).has_value());
		read_ok(*transport, text);
	}
	// The WebSocket standard removes a leading BOM of a received text message.
	CHECK(transport->send_line("\xef\xbb\xbftext").has_value());
	read_ok(*transport, "text");
	const std::array<char, 4> bytes{ 'a', '\0', 'b', 'x' };
	check_line_refused(transport->send_line(
		std::string_view(bytes.data(), 3)), 1);
	check_line_refused(transport->send_line("a\nb"), 1);
	check_line_refused(transport->send_line("a\r\r"), 1);
	CHECK(transport->send_line("after").has_value());
	read_ok(*transport, "after");
	transport->close();
	transport->close();
}

TEST_CASE("binary") {
	auto transport = connected();
	read_ok(*transport, std::string_view("\xff\0x", 3));
	transport->close();
}

TEST_CASE("early") {
	auto transport = connected();
	REQUIRE(wait_queued(2));
	read_ok(*transport, "ab");
	read_ok(*transport, "cd");
	transport->close();
}

TEST_CASE("immediate-close") {
	auto transport = connected();
	REQUIRE(wait_queued(1));
	read_ok(*transport, "reply");
	read_failed(*transport, read_status::closed);
	transport->close();
}

TEST_CASE("queued-limits") {
	auto transport = connected();
	REQUIRE(wait_queued(2));
	auto current = limits();
	current.max_line = 1;
	transport->set_limits(current);
	read_failed(*transport, read_status::too_long);
	read_failed(*transport, read_status::closed);
	transport->close();
}

TEST_CASE("exact") {
	auto current = limits();
	current.max_line = 4;
	auto transport = connected(current);
	read_ok(*transport, "\xc3\xa9\xc3\xa9");
	transport->close();
}

TEST_CASE("oversize") {
	auto current = limits();
	current.max_line = 4;
	auto transport = connected(current);
	read_failed(*transport, read_status::too_long);
	read_failed(*transport, read_status::closed);
	transport->close();
}

TEST_CASE("utf8-limit") {
	auto current = limits();
	current.max_line = 3;
	auto transport = connected(current);
	read_failed(*transport, read_status::too_long);
	read_failed(*transport, read_status::closed);
	transport->close();
}

TEST_CASE("timeout") {
	auto current = limits();
	current.timeout_seconds = 1;
	auto transport = connected(current);
	const double start = emscripten_get_now();
	read_failed(*transport, read_status::timeout);
	CHECK(emscripten_get_now() - start >= 900);
	CHECK(emscripten_get_now() - start < 5000);
	read_failed(*transport, read_status::closed);
	transport->close();
}

TEST_CASE("stop") {
	auto current = limits();
	// a read that misses the stop ends at this timeout
	current.timeout_seconds = 3;
	const double start = emscripten_get_now();
	current.stop = [start] { return emscripten_get_now() - start >= 200; };
	auto transport = connected(current);
	read_failed(*transport, read_status::stopped);
	CHECK(emscripten_get_now() - start >= 200);
	CHECK(emscripten_get_now() - start < 1500);
	read_failed(*transport, read_status::closed);
	check_connection_lost(transport->send_line("late"));
	transport->close();
}

TEST_CASE("stop-timeout") {
	auto current = limits();
	current.timeout_seconds = 1;
	const double start = emscripten_get_now();
	auto asks = std::make_shared<int>(0);
	// the stop after 4 s is the own bound of a read that misses its timeout
	current.stop = [start, asks] {
		++*asks;
		return emscripten_get_now() - start >= 4000;
	};
	auto transport = connected(current);
	read_failed(*transport, read_status::timeout);
	CHECK(*asks >= 1);
	CHECK(emscripten_get_now() - start >= 900);
	CHECK(emscripten_get_now() - start < 3000);
	read_failed(*transport, read_status::closed);
	transport->close();
}

TEST_CASE("refused") { check_connect_failure(); }
TEST_CASE("upgrade-refusal") { check_connect_failure(); }
TEST_CASE("wss-refusal") { check_connect_failure(true); }

TEST_CASE("close-no-answer") {
	auto transport = connected();
	const double start = emscripten_get_now();
	transport->close();
	CHECK(emscripten_get_now() - start >= 900);
	CHECK(emscripten_get_now() - start < 5000);
	transport->close();
	read_failed(*transport, read_status::closed);
}

TEST_CASE("delayed") {
	auto transport = connected();
	start_tick();
	read_ok(*transport, "delayed");
	CHECK(tick_ran());
	transport->close();
}

TEST_CASE("canned") {
	for (const std::string_view expected : { "hello version=1", "{\"ok\":true}" }) {
		auto transport = connected();
		CHECK(transport->send_line("request").has_value());
		read_ok(*transport, expected);
		transport->close();
	}
}

TEST_CASE("challenge") {
	connect_options opt;
	opt.target = target();
	opt.limits = limits();
	std::string seen;
	opt.answer_challenge = [&seen](std::string_view nonce)
		-> diagnostics::result<htref>
	{
		namespace json = format::json;
		seen = std::string(nonce);
		diagnostics::result<htref> r;
		return r.with_value(json::tree::geth(json::tree::build_object({
			json::tree::build_pair("proof",
				json::tree::build_string("p:" + seen)) })));
	};
	htref hello;
	auto r = line_client_open(opt, "open", hello);
	REQUIRE(r.has_value());
	REQUIRE(hello);
	CHECK(seen == std::string(64, 'b'));
	CHECK(format::json::tree::get(hello).to_str() == "{\"status\":\"ok\"}");
	r.value()->close();
}

int main(int argc, char** argv) {
	if (argc != 3) {
		std::cerr << "usage: doctest_line_websocket_wasm port mode\n";
		return 2;
	}
	const std::string_view text(argv[1]);
	unsigned int port = 0;
	const auto parsed = std::from_chars(text.data(), text.data() + text.size(), port);
	if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()
		|| port == 0 || port > 65535) {
		std::cerr << "invalid peer port\n";
		return 2;
	}
	const std::array<std::string_view, 18> modes{
		"echo", "binary", "early", "immediate-close", "queued-limits",
		"exact", "oversize", "utf8-limit", "timeout", "refused",
		"upgrade-refusal", "close-no-answer", "delayed", "wss-refusal", "canned",
		"stop", "stop-timeout", "challenge"};
	if (std::find(modes.begin(), modes.end(), argv[2]) == modes.end()) {
		std::cerr << "invalid peer mode\n";
		return 2;
	}
	peer_port = static_cast<uint16_t>(port);
	doctest::Context context;
	context.addFilter("test-case", argv[2]);
	return context.run();
}
