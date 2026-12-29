// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_transport.h"
#include "net/line_client.h"
#include "parser_strings.h"
#include "line_send_check.h"
#include "utility/term_colors.h"

#include <emscripten.h>

#include <array>
#include <limits>
#include <sstream>
#include <string>
#include <utility>

using namespace idni;

namespace {

EM_JS(int, test_clean, (), {
	const api = Module['tau_line_websockets'];
	const test = Module['line_ws_test'];
	return (!api || api.handles.size === 0) &&
		test.sockets.every(socket => Object.values(socket.listeners).every(set => set.size === 0)) &&
		test.states.every(s => !s.active && s.queue.length === 0 && s.current === null &&
			s.waiters.size === 0 && s.timer_ids.size === 0);
});

EM_JS(void, test_mode, (int mode), {
	const test = Module['line_ws_test'];
	test.mode = mode;
	test.sockets = [];
	test.states = [];
	test.buffers = [];
	test.late = [];
	test.ticks = 0;
	test.sent = null;
	test.grew = false;
});

EM_JS(void, test_receive, (const char* data, size_t size, int binary), {
	const test = Module['line_ws_test'];
	const bytes = HEAPU8.slice(data >>> 0, (data >>> 0) + (size >>> 0));
	if (binary) test.received = bytes;
	test.sockets.at(-1).emit('message', {data: binary ? bytes.buffer :
		new TextDecoder('utf-8', {ignoreBOM: true}).decode(bytes)});
});

EM_JS(void, test_receive_blob, (), {
	Module['line_ws_test'].sockets.at(-1).emit('message', {data: {size: 1}});
});

EM_JS(void, test_capture, (), {
	const test = Module['line_ws_test'];
	const api = Module['tau_line_websockets'];
	for (const s of api.handles.values()) {
		if (!test.states.includes(s)) test.states.push(s);
		for (const bytes of s.queue) test.buffers.push(bytes);
		if (s.current) test.buffers.push(s.current);
	}
	for (const socket of test.sockets)
		for (const [name, listeners] of Object.entries(socket.listeners))
			for (const listener of listeners) test.late.push({name, listener});
});

EM_JS(void, test_late, (), {
	for (const item of Module['line_ws_test'].late)
		item.listener(item.name === 'message' ? {data: 'late'} : {});
});

EM_JS(int, test_no_timers, (), {
	const api = Module['tau_line_websockets'];
	return Array.from(api.handles.values()).every(s => s.waiters.size === 0 && s.timer_ids.size === 0);
});

EM_JS(int, test_url, (const char* expected), {
	return Module['line_ws_test'].sockets.at(-1).url === UTF8ToString(expected);
});

EM_JS(int, test_value, (int field), {
	const test = Module['line_ws_test'];
	const socket = test.sockets.at(-1);
	switch (field) {
	case 0: return socket.binaryType === 'arraybuffer';
	case 1: return socket.close_calls;
	case 2: return socket.close_code;
	case 3: return test.sockets.length;
	case 4: return test.ticks;
	case 5: return test.grew;
	}
	return -1;
});

EM_JS(int, test_sent, (const char* data, size_t size), {
	const text = new TextDecoder('utf-8', {ignoreBOM: true}).decode(
		HEAPU8.subarray(data >>> 0, (data >>> 0) + (size >>> 0)));
	return Module['line_ws_test'].sent === text;
});

EM_JS(void, test_event, (int error), {
	const socket = Module['line_ws_test'].sockets.at(-1);
	socket.readyState = 3;
	socket.emit(error ? 'error' : 'close');
});

EM_JS(void, test_schedule, (int kind), {
	const test = Module['line_ws_test'];
	const socket = test.sockets.at(-1);
	setTimeout(() => {
		test.ticks++;
		if (kind === 2) {
			wasmMemory.grow(1);
			updateMemoryViews();
			test.grew = true;
		}
	}, 0);
	setTimeout(() => {
		if (kind === 1) { socket.readyState = 3; socket.emit('error'); }
		else if (kind === 3) {
			const api = Module['tau_line_websockets'];
			api.release(Array.from(api.handles.values()).at(-1));
		} else socket.emit('message', {data: 'delayed'});
	}, 20);
});

void reset(int mode = 0) {
	REQUIRE(test_clean());
	test_mode(mode);
}

connect_target websocket_target(bool secure = false) {
	return { .kind = line_transport_kind::websocket, .host = "node.example",
		.port = 65433, .ws_path = "/rpc", .secure = secure };
}

std::unique_ptr<line_transport> connected(const line_limits& limits = {}) {
	auto r = line_connect(websocket_target(), limits);
	REQUIRE(r.has_value());
	return std::move(r.value());
}

void receive(std::string_view data, bool binary = false) {
	test_receive(data.data(), data.size(), binary ? 1 : 0);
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

void check_not_built(line_transport_kind kind) {
	connect_target t;
	t.kind = kind;
	t.path = "no.sock";
	t.host = "127.0.0.1";
	t.port = 1;
	auto r = line_connect(t);
	CHECK_FALSE(r.has_value());
	const auto& rep = r.report();
	REQUIRE(rep.has_error());
	bool found = false;
	for (const auto& n : rep.nodes()) {
		if (n.tag != diagnostics::code::unsupported_operation) continue;
		CHECK(rep.str(n.key) == parser_strings::messages::net_transport_not_built);
		found = true;
	}
	CHECK(found);
	std::ostringstream os;
	rep.print(os, term::colors(false));
	CHECK(os.str().find(kind_name(kind)) != std::string::npos);
}

} // namespace

TEST_SUITE("browser transport: refused targets") {
	TEST_CASE("local_socket is not in this build") {
		check_not_built(line_transport_kind::local_socket);
	}
	TEST_CASE("tcp is not in this build") {
		check_not_built(line_transport_kind::tcp);
	}
	TEST_CASE("secure TCP and local socket targets are invalid") {
		for (auto kind : { line_transport_kind::tcp, line_transport_kind::local_socket }) {
			auto r = line_connect({ .kind = kind, .secure = true });
			REQUIRE_FALSE(r.has_value());
			const auto& rep = r.report();
			REQUIRE(rep.nodes().size() == 1);
			CHECK(rep.nodes()[0].tag == diagnostics::code::invalid_argument);
			CHECK(rep.str(rep.nodes()[0].key) == parser_strings::messages::net_bad_address);
		}
	}
	TEST_CASE("WebSocket targets with no host are invalid") {
		for (bool secure : { false, true }) {
			auto r = line_connect({ .kind = line_transport_kind::websocket,
				.secure = secure });
			REQUIRE_FALSE(r.has_value());
			const auto& rep = r.report();
			REQUIRE(rep.nodes().size() == 1);
			CHECK(rep.nodes()[0].tag == diagnostics::code::invalid_argument);
			CHECK(rep.str(rep.nodes()[0].key) == parser_strings::messages::net_bad_address);
		}
	}
}

TEST_SUITE("browser transport: controlled WebSocket") {
	TEST_CASE("WS and WSS URLs preserve the host port and path") {
		for (bool secure : { false, true }) {
			reset();
			auto r = line_connect(websocket_target(secure));
			REQUIRE(r.has_value());
			CHECK(test_url(secure ? "wss://node.example:65433/rpc" : "ws://node.example:65433/rpc"));
			CHECK(test_value(0) == 1);
		}
		reset();
		auto target = websocket_target(true);
		target.host = "::1";
		auto r = line_connect(target);
		REQUIRE(r.has_value());
		CHECK(test_url("wss://[::1]:65433/rpc"));
	}
	TEST_CASE("constructor refusal upgrade refusal close and open deadline are I/O errors") {
		for (int mode : { 1, 2, 3, 4 }) {
			reset(mode);
			auto r = line_connect(websocket_target(), { .connect_timeout_seconds = 1 });
			REQUIRE_FALSE(r.has_value());
			const auto& rep = r.report();
			REQUIRE(rep.nodes().size() == 1);
			CHECK(rep.nodes()[0].tag == diagnostics::code::io_error);
			CHECK(rep.str(rep.nodes()[0].key) == parser_strings::messages::connect_server_failed);
			CHECK(test_clean());
		}
	}
	TEST_CASE("failed opens label the host and port without a path") {
		for (const auto host : { "node.example", "127.0.0.1", "::1" }) {
			reset(1);
			auto target = websocket_target(true);
			target.host = host;
			auto r = line_connect(target);
			REQUIRE_FALSE(r.has_value());
			const auto& rep = r.report();
			REQUIRE(rep.nodes().size() == 1);
			const auto& node = rep.nodes()[0];
			CHECK(node.tag == diagnostics::code::io_error);
			CHECK(rep.str(node.key) == parser_strings::messages::connect_server_failed);
			REQUIRE(node.attr_cnt == 1);
			REQUIRE(node.attr_off == 0);
			REQUIRE(rep.attrs().size() == 1);
			const auto& attr = rep.attrs()[0];
			CHECK(attr.key == parser_strings::label::value);
			const std::string expected = std::string_view(host) == "::1"
				? "[::1]:65433" : std::string(host) + ":65433";
			CHECK(rep.str(static_cast<int_t>(attr.value)) == expected);
			CHECK(test_clean());
		}
	}
	TEST_CASE("a line end or a NUL is refused and sends no message") {
		reset();
		auto t = connected();
		const std::array<char, 4> bytes{ 'a', '\0', 'b', 'x' };
		check_line_refused(t->send_line(std::string_view(bytes.data(), 3)), 1);
		check_line_refused(t->send_line("a\nb"), 1);
		check_line_refused(t->send_line("a\r\r"), 1);
		CHECK(EM_ASM_INT({ return Module['line_ws_test'].sent === null; }));
		CHECK(t->send_line("open").has_value());
		CHECK(test_sent("open", 4));
		read_ok(*t, "open");
	}
	TEST_CASE("text views preserve byte counts UTF-8 and message boundaries") {
		reset();
		auto t = connected();
		const std::array<char, 4> bytes{ 'a', 'b', 'c', 'x' };
		const std::string_view span(bytes.data(), 3);
		CHECK(t->send_line(span).has_value());
		CHECK(test_sent(span.data(), span.size()));
		read_ok(*t, span);
		for (const auto text : { "", "\xc3\xa9\xf0\x9f\x98\x80", "\xef\xbb\xbftext" }) {
			const std::string_view view(text);
			CHECK(t->send_line(view).has_value());
			CHECK(test_sent(view.data(), view.size()));
			read_ok(*t, view);
		}
		CHECK(test_no_timers());
	}
	TEST_CASE("invalid UTF-8 fails plain sends without a message") {
		for (const auto invalid : { "\xff", "\xc3", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80" }) {
			reset();
			auto t = connected();
			check_connection_lost(t->send_line(invalid));
			CHECK(EM_ASM_INT({ return Module['line_ws_test'].sent === null; }));
			CHECK(test_value(1) == 1);
			read_failed(*t, read_status::closed);
			CHECK(test_no_timers());
		}
	}
	TEST_CASE("binary bytes empty messages and consumed buffers") {
		reset();
		auto t = connected();
		const std::string_view binary("\xff\0x\r", 4);
		receive(binary, true);
		test_capture();
		read_ok(*t, binary.substr(0, 3));
		receive("", true);
		read_ok(*t, "");
	}
	TEST_CASE("a message that is no text and no ArrayBuffer closes the connection") {
		reset();
		auto t = connected();
		test_receive_blob();
		read_failed(*t, read_status::closed);
		check_connection_lost(t->send_line("x"));
	}
	TEST_CASE("queued replies survive an immediate peer close") {
		reset(5);
		auto t = connected();
		test_capture();
		read_ok(*t, "first");
		read_ok(*t, "second");
		read_failed(*t, read_status::closed);
	}
	TEST_CASE("UTF-8 limits count bytes and overflow closes once") {
		reset();
		auto t = connected({ .max_line = 2 });
		receive("\xc3\xa9");
		read_ok(*t, "\xc3\xa9");
		receive("x");
		test_capture();
		receive("\xc3\xa9\xc3\xa9");
		read_failed(*t, read_status::too_long);
		read_failed(*t, read_status::closed);
		check_connection_lost(t->send_line("x"));
	}
	TEST_CASE("binary message limits accept exact size and reject oversize") {
		reset();
		auto t = connected({ .max_line = 3 });
		receive("abc", true);
		read_ok(*t, "abc");
		receive("abcd", true);
		read_failed(*t, read_status::too_long);
		read_failed(*t, read_status::closed);
	}
	TEST_CASE("message count includes empty messages") {
		reset();
		auto t = connected();
		for (int i = 0; i < 64; ++i) receive("");
		test_capture();
		receive("");
		read_failed(*t, read_status::too_long);
		read_failed(*t, read_status::closed);
	}
	TEST_CASE("payload byte limits include all queued messages") {
		reset();
		line_limits limits;
		limits.max_buffered_bytes = 4;
		auto t = connected(limits);
		receive("ab");
		receive("cd");
		test_capture();
		receive("e");
		read_failed(*t, read_status::too_long);
		read_failed(*t, read_status::closed);
	}
	TEST_CASE("zero limits allow long messages and many empty messages") {
		reset();
		line_limits limits;
		limits.max_line = limits.max_buffered_messages = limits.max_buffered_bytes = 0;
		auto t = connected(limits);
		const std::string text(128, 'x');
		receive(text);
		for (int i = 0; i < 80; ++i) receive("");
		read_ok(*t, text);
		for (int i = 0; i < 80; ++i) read_ok(*t, "");
	}
	TEST_CASE("unsigned size limits keep their full wasm32 range") {
		reset();
		line_limits limits;
		limits.max_line = limits.max_buffered_messages = limits.max_buffered_bytes =
			std::numeric_limits<size_t>::max();
		auto t = connected(limits);
		receive("abc");
		read_ok(*t, "abc");
	}
	TEST_CASE("new limits check each queued line count and byte total") {
		for (int field : { 0, 1, 2 }) {
			reset();
			auto t = connected();
			receive("ab");
			receive("cd");
			test_capture();
			line_limits limits;
			if (field == 0) limits.max_line = 1;
			if (field == 1) limits.max_buffered_messages = 1;
			if (field == 2) limits.max_buffered_bytes = 3;
			t->set_limits(limits);
			read_failed(*t, read_status::too_long);
			read_failed(*t, read_status::closed);
		}
	}
	TEST_CASE("exact queue limits retain buffered replies") {
		reset();
		auto t = connected();
		receive("ab");
		receive("cd");
		line_limits limits;
		limits.max_line = 2;
		limits.max_buffered_messages = 2;
		limits.max_buffered_bytes = 4;
		t->set_limits(limits);
		read_ok(*t, "ab");
		read_ok(*t, "cd");
	}
	TEST_CASE("read waits yield to a timer and memory growth") {
		for (int kind : { 0, 2 }) {
			reset();
			auto t = connected();
			test_schedule(kind);
			read_ok(*t, "delayed");
			CHECK(test_value(4) == 1);
			CHECK(test_value(5) == (kind == 2 ? 1 : 0));
			CHECK(test_no_timers());
		}
	}
	TEST_CASE("read deadline empties the output and closes") {
		reset();
		auto t = connected({ .timeout_seconds = 1 });
		read_failed(*t, read_status::timeout);
		read_failed(*t, read_status::closed);
		CHECK(test_no_timers());
	}
	TEST_CASE("read errors and clean closes empty the output") {
		for (int error : { 0, 1 }) {
			reset();
			auto t = connected();
			test_event(error);
			read_failed(*t, read_status::closed);
		}
		reset();
		auto t = connected();
		test_schedule(1);
		read_failed(*t, read_status::closed);
		CHECK(test_no_timers());
	}
	TEST_CASE("a send backlog drains while timers run") {
		reset(7);
		auto t = connected();
		CHECK(t->send_line("x").has_value());
		CHECK(test_value(4) == 1);
		CHECK(test_no_timers());
	}
	TEST_CASE("send exceptions and write deadlines clear queued buffers") {
		for (int mode : { 6, 8 }) {
			reset(mode);
			auto t = connected();
			receive("queued");
			test_capture();
			t->set_limits({ .timeout_seconds = 1 });
			check_connection_lost(t->send_line("x"));
			read_failed(*t, read_status::closed);
			CHECK(test_no_timers());
		}
	}
	TEST_CASE("close clears buffers listeners timers and handles and is idempotent") {
		reset();
		auto t = connected();
		receive("queued");
		test_capture();
		t->close();
		t->close();
		CHECK(test_value(1) == 1);
		CHECK(test_value(2) == 1000);
		CHECK(test_clean());
		read_failed(*t, read_status::closed);
		check_connection_lost(t->send_line("x"));
		test_late();
		CHECK(test_clean());
	}
	TEST_CASE("close without a peer answer uses its deadline") {
		reset(9);
		auto t = connected({ .close_timeout_seconds = 1 });
		receive("queued");
		test_capture();
		t->close();
		CHECK(test_value(1) == 1);
		CHECK(test_clean());
		test_late();
		CHECK(test_clean());
	}
	TEST_CASE("destructor release does not wait for a close answer") {
		reset(9);
		auto t = connected();
		receive("queued");
		test_capture();
		const double start = emscripten_get_now();
		t.reset();
		CHECK(emscripten_get_now() - start < 500);
		CHECK(test_clean());
		test_late();
		CHECK(test_clean());
	}
	TEST_CASE("peer_closed is false on an open connection") {
		reset();
		auto t = connected();
		CHECK_FALSE(t->peer_closed());
		CHECK(t->send_line("open").has_value());
		CHECK_FALSE(t->peer_closed());
		read_ok(*t, "open");
		CHECK_FALSE(t->peer_closed());
	}
	TEST_CASE("peer_closed sees a close with an empty queue") {
		reset();
		auto t = connected();
		test_event(0);
		CHECK(t->peer_closed());
		read_failed(*t, read_status::closed);
	}
	TEST_CASE("peer_closed keeps an unread message before a close") {
		reset();
		auto t = connected();
		const std::string_view binary("\xff\0x", 3);
		receive(binary, true);
		test_event(0);
		CHECK_FALSE(t->peer_closed());
		read_ok(*t, binary);
		CHECK(t->peer_closed());
		read_failed(*t, read_status::closed);
	}
	TEST_CASE("peer_closed is true after a local close") {
		reset();
		auto t = connected();
		receive("queued");
		t->close();
		CHECK(t->peer_closed());
		CHECK(test_clean());
	}
	TEST_CASE("release resolves a pending read and ignores late events") {
		reset();
		auto t = connected();
		test_capture();
		test_schedule(3);
		read_failed(*t, read_status::closed);
		CHECK(test_clean());
		test_late();
		CHECK(test_clean());
	}
}

TEST_SUITE("browser transport: line client") {
	TEST_CASE("an answer that is no JSON gives an error and no hello") {
		reset(5);
		connect_options opt;
		opt.target = websocket_target();
		htref hello;
		auto r = line_client_open(opt, "new", hello);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().has_error());
		CHECK_FALSE(hello);
		CHECK(test_clean());
	}
	TEST_CASE("answer_challenge gets the nonce and its proof opens a session") {
		reset(10);
		connect_options opt;
		opt.target = websocket_target();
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
		auto r = line_client_open(opt, "new", hello);
		REQUIRE(r.has_value());
		REQUIRE(hello);
		CHECK(seen == std::string(64, 'c'));
		CHECK(format::json::tree::get(hello).to_str() == "{\"status\":\"ok\"}");
		r.value()->close();
		CHECK(test_clean());
	}
	TEST_CASE("no answer_challenge and a challenge: an error and no hello") {
		reset(10);
		connect_options opt;
		opt.target = websocket_target();
		htref hello;
		auto r = line_client_open(opt, "new", hello);
		CHECK_FALSE(r.has_value());
		std::ostringstream os;
		r.report().print(os, term::colors(false));
		CHECK(os.str().find(parser_strings::messages::net_challenge_unexpected)
			!= std::string::npos);
		CHECK_FALSE(hello);
		CHECK(test_clean());
	}
}
