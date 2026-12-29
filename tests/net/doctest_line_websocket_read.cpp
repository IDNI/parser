// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_server.h"
#include "net/line_transport.h"
#include "net/line_test_peer.h"

#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl/ssl_stream.hpp>
#include <boost/beast/websocket.hpp>

#include "net/websocket_message.h"

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <pthread.h>
#endif

using namespace idni;
using namespace std::chrono_literals;

namespace ba = boost::asio;
namespace beast = boost::beast;
using ba::ip::tcp;
using boost::system::error_code;
using tcp_peer = line_test::one_peer<tcp::acceptor>;
template <typename Next>
using websocket = beast::websocket::stream<Next>;

// The server runs on a second thread, and both threads make trees.
[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

static constexpr auto time_limit = 20s;
static constexpr size_t small_payload = 16;

static std::filesystem::path fixture(std::string_view name) {
	return std::filesystem::path(LINE_TLS_FIXTURES) / name;
}

// A text whose parts differ, so a lost, double or moved frame shows.
static std::string counted_text(size_t size) {
	std::string text;
	for (size_t i = 0; text.size() < size; ++i)
		text += std::to_string(i) + ' ';
	text.resize(size);
	return text;
}

static void add_frame(std::string& bytes, unsigned char first,
	std::string_view payload, bool masked)
{
	constexpr unsigned char key[] = { 0x11, 0x22, 0x33, 0x44 };
	bytes.push_back(static_cast<char>(first));
	bytes.push_back(static_cast<char>(payload.size() | (masked ? 0x80 : 0)));
	if (!masked) { bytes += payload; return; }
	for (const unsigned char k : key) bytes.push_back(static_cast<char>(k));
	for (size_t i = 0; i != payload.size(); ++i)
		bytes.push_back(static_cast<char>(
			static_cast<unsigned char>(payload[i]) ^ key[i % 4]));
}

// One text message in frames of small_payload bytes. A client masks its
// frames, and a server does not. A message with no end has no final frame.
static std::string small_frames(std::string_view text, bool masked,
	bool ends = true)
{
	std::string bytes;
	for (size_t at = 0; at < text.size(); at += small_payload) {
		const bool last = ends && at + small_payload >= text.size();
		add_frame(bytes, static_cast<unsigned char>(
			(at == 0 ? 0x01 : 0x00) | (last ? 0x80 : 0x00)),
			text.substr(at, small_payload), masked);
	}
	return bytes;
}

// Sends @p bytes. With a pause, the first part ends inside a frame.
template <typename Stream>
static void send_bytes(Stream& s, std::string_view bytes, bool pause) {
	error_code ec;
	size_t first = bytes.size();
	if (pause) first = bytes.size() / 2 | 1;
	ba::write(s, ba::buffer(bytes.substr(0, first)), ec);
	if (!pause || ec) return;
	std::this_thread::sleep_for(200ms);
	ba::write(s, ba::buffer(bytes.substr(first)), ec);
}

template <typename Ws>
static void serve_bytes(Ws& ws, std::string_view bytes, bool pause) {
	error_code ec;
	ws.accept(ec);
	if (ec) return;
	send_bytes(ws.next_layer(), bytes, pause);
	// The connection stays open until the client ends it.
	char c;
	ws.next_layer().read_some(ba::buffer(&c, 1), ec);
}

struct client_read {
	read_status status;
	std::string line;
};

// What the line client reads from a peer that sends @p bytes.
static client_read read_from_peer(const std::string& bytes, bool secure,
	bool pause = false, size_t max_line = 0)
{
	tcp_peer p(tcp::endpoint(ba::ip::make_address("127.0.0.1"), 0));
	p.limit = time_limit;
	p.start([&bytes, secure, pause](tcp::socket& s) {
		error_code ec;
		s.set_option(tcp::no_delay(true), ec);
		if (!secure) {
			websocket<tcp::socket&> ws(s);
			serve_bytes(ws, bytes, pause);
			return;
		}
		ba::ssl::context context(ba::ssl::context::tls_server);
		context.use_certificate_chain_file(fixture("server.pem").string());
		context.use_private_key_file(fixture("server-key.pem").string(),
			ba::ssl::context::pem);
		websocket<beast::ssl_stream<tcp::socket&>> ws(s, context);
		ws.next_layer().handshake(ba::ssl::stream_base::server, ec);
		if (!ec) serve_bytes(ws, bytes, pause);
	});
	line_test::wait_on_exit<tcp_peer> peer_end{ p };
	line_limits limits;
	limits.max_line = max_line;
	limits.timeout_seconds = 10;
	limits.close_timeout_seconds = 1;
	limits.ca_file = fixture("ca.pem").string();
	auto t = line_connect({ .kind = line_transport_kind::websocket,
		.host = "127.0.0.1", .port = p.acceptor.local_endpoint().port(),
		.ws_path = "/", .secure = secure }, limits);
	REQUIRE(t.has_value());
	client_read r{ read_status::closed, {} };
	r.status = t.value()->read_line(r.line);
	t.value()->close();
	return r;
}

// Sends each message back.
struct echo_handler : session_handler {
	void on_line(tref, reply_sink&) override {}
	void on_text(std::string_view line, reply_sink& out) override {
		out.write(std::string(line));
	}
};

// Checks that the messages count up, and answers only the message "end".
struct order_handler : session_handler {
	size_t next = 0;
	bool in_order = true;
	void on_line(tref, reply_sink&) override {}
	void on_text(std::string_view line, reply_sink& out) override {
		if (line == "end")
			out.write(std::to_string(next) + (in_order ? " ok" : " bad"));
		else in_order = in_order && line == std::to_string(next++);
	}
};

// A line server on a thread of the test.
struct server_thread {
	std::promise<uint16_t> listening;
	std::atomic<bool> done{ false };
	uint16_t port = 0;
	std::thread thread;

	template <typename Session>
	server_thread(std::type_identity<Session>, bool secure, size_t max_line) {
		line_server_options o;
		o.listen = { { .kind = line_transport_kind::websocket, .port = 0,
			.ws_path = "/", .secure = secure } };
		if (secure) {
			o.tls_cert_file = fixture("server.pem").string();
			o.tls_key_file = fixture("server-key.pem").string();
		}
		o.json = true;
		o.raw_lines = true;
		o.max_line = max_line;
		o.make_handler = [](const line_session&) {
			return std::make_unique<Session>();
		};
		o.on_output = [this, told = false](std::string_view line) mutable {
			constexpr std::string_view key = "\"port\":";
			const auto at = line.find(key);
			uint16_t found = 0;
			if (told || at == std::string_view::npos) return;
			std::from_chars(line.data() + at + key.size(),
				line.data() + line.size(), found);
			told = true;
			listening.set_value(found);
		};
		thread = std::thread([this, o = std::move(o)] {
			CHECK(line_server_run(o).has_value());
			done = true;
		});
		auto ready = listening.get_future();
		if (ready.wait_for(time_limit) == std::future_status::ready)
			port = ready.get();
	}
	// A stop before the run starts would be lost, so it repeats.
	~server_thread() {
		line_test::join_within(thread, done, line_server_stop);
	}
};

struct server_answer {
	error_code ec;
	std::string text;
	uint16_t close_code = 0;
};

// Runs one operation of a client, and ends it at the time limit.
template <typename Ws, typename Start>
static error_code bounded(ba::io_context& io, Ws& ws, Start start) {
	std::optional<error_code> done;
	start([&done](error_code ec, size_t) { done = ec; });
	io.restart();
	io.run_for(time_limit);
	if (done) return *done;
	error_code ignored;
	beast::get_lowest_layer(ws).close(ignored);
	io.restart();
	io.run();
	return ba::error::timed_out;
}

template <typename Ws>
static server_answer exchange(ba::io_context& io, Ws& ws,
	const std::string& bytes, bool pause)
{
	server_answer r;
	r.ec = bounded(io, ws, [&ws](auto done) {
		ws.async_handshake("127.0.0.1", "/",
			[done](error_code ec) mutable { done(ec, 0); });
	});
	if (r.ec) return r;
	send_bytes(ws.next_layer(), bytes, pause);
	beast::flat_buffer buf;
	r.ec = bounded(io, ws, [&ws, &buf](auto done) {
		ws.async_read(buf, done);
	});
	r.text = beast::buffers_to_string(buf.data());
	r.close_code = ws.reason().code;
	error_code ignored;
	beast::get_lowest_layer(ws).close(ignored);
	return r;
}

// The first message that a line server sends after it gets @p bytes.
template <typename Session = echo_handler>
static server_answer send_to_server(const std::string& bytes, bool secure,
	bool pause = false, size_t max_line = 0)
{
	server_thread s(std::type_identity<Session>{}, secure, max_line);
	REQUIRE(s.port != 0);
	ba::io_context io;
	tcp::socket sock(io);
	sock.connect({ ba::ip::make_address("127.0.0.1"), s.port });
	sock.set_option(tcp::no_delay(true));
	if (!secure) {
		websocket<tcp::socket> ws(std::move(sock));
		return exchange(io, ws, bytes, pause);
	}
	ba::ssl::context context(ba::ssl::context::tls_client);
	websocket<beast::ssl_stream<tcp::socket>> ws(std::move(sock), context);
	server_answer r;
	r.ec = bounded(io, ws, [&ws](auto done) {
		ws.next_layer().async_handshake(ba::ssl::stream_base::client,
			[done](error_code ec) mutable { done(ec, 0); });
	});
	return r.ec ? r : exchange(io, ws, bytes, pause);
}

// Runs @p f on a thread with a stack that a flood of nested calls fills.
static void run_on_small_stack(std::function<void()> f) {
	constexpr size_t stack_bytes = 1024 * 1024;
#ifdef _WIN32
	const auto h = reinterpret_cast<HANDLE>(::_beginthreadex(nullptr,
		static_cast<unsigned>(stack_bytes),
		[](void* p) -> unsigned {
			(*static_cast<std::function<void()>*>(p))();
			return 0;
		}, &f, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr));
	REQUIRE(h != nullptr);
	::WaitForSingleObject(h, INFINITE);
	::CloseHandle(h);
#else
	pthread_attr_t attr;
	REQUIRE(::pthread_attr_init(&attr) == 0);
	REQUIRE(::pthread_attr_setstacksize(&attr, stack_bytes) == 0);
	pthread_t thread;
	const int started = ::pthread_create(&thread, &attr,
		[](void* p) -> void* {
			(*static_cast<std::function<void()>*>(p))();
			return nullptr;
		}, &f);
	::pthread_attr_destroy(&attr);
	REQUIRE(started == 0);
	::pthread_join(thread, nullptr);
#endif
}

TEST_SUITE("line websocket read") {
	TEST_CASE("the client reads many small frames complete and in order") {
		const std::string text = counted_text(200000);
		for (const bool secure : { false, true }) {
			CAPTURE(secure);
			const auto r = read_from_peer(small_frames(text, false), secure);
			CHECK(r.status == read_status::ok);
			CHECK((r.line == text));
		}
	}
	TEST_CASE("the server reads many small frames complete and in order") {
		const std::string text = counted_text(200000);
		for (const bool secure : { false, true }) {
			CAPTURE(secure);
			const auto r = send_to_server(small_frames(text, true), secure);
			CHECK_FALSE(r.ec);
			CHECK((r.text == text));
		}
	}
	TEST_CASE("a pause inside a message keeps the order: client") {
		const std::string text = counted_text(20000);
		for (const bool secure : { false, true }) {
			CAPTURE(secure);
			const auto r = read_from_peer(small_frames(text, false), secure,
				true);
			CHECK(r.status == read_status::ok);
			CHECK((r.line == text));
		}
	}
	TEST_CASE("a pause inside a message keeps the order: server") {
		const std::string text = counted_text(20000);
		for (const bool secure : { false, true }) {
			CAPTURE(secure);
			const auto r = send_to_server(small_frames(text, true), secure,
				true);
			CHECK_FALSE(r.ec);
			CHECK((r.text == text));
		}
	}
	TEST_CASE("the size limit ends a message of small frames: client") {
		constexpr size_t limit = 1000;
		const std::string text = counted_text(limit);
		const auto fits = read_from_peer(small_frames(text, false), false,
			false, limit);
		CHECK(fits.status == read_status::ok);
		CHECK((fits.line == text));
		// no final frame, so only the limit can end the read
		const auto over = read_from_peer(
			small_frames(counted_text(2 * limit), false, false), false,
			false, limit);
		CHECK(over.status == read_status::too_long);
	}
	TEST_CASE("a peer that cuts the connection does not hide the size limit") {
		constexpr size_t limit = 1000;
		// One read takes all frames. With no byte left to read, the close of
		// the client meets the end of the connection.
		const std::string bytes = small_frames(
			counted_text(limit + small_payload), false, false);
		for (const bool secure : { false, true }) {
			CAPTURE(secure);
			const auto r = read_from_peer(bytes, secure, false, limit);
			CHECK(r.status == read_status::too_long);
		}
	}
	TEST_CASE("the size limit ends a message of small frames: server") {
		constexpr size_t limit = 1000;
		const std::string text = counted_text(limit);
		const auto fits = send_to_server(small_frames(text, true), false,
			false, limit);
		CHECK_FALSE(fits.ec);
		CHECK((fits.text == text));
		const auto over = send_to_server(
			small_frames(counted_text(2 * limit), true, false), false,
			false, limit);
		// The server can cut the connection right after its close frame, so
		// the kind of the error is open.
		CHECK(over.ec);
		CHECK(over.close_code == beast::websocket::close_code::too_big);
	}
	TEST_CASE("the server reads many short messages in order") {
		constexpr size_t messages = 50000;
		std::string bytes;
		for (size_t i = 0; i != messages; ++i)
			add_frame(bytes, 0x81, std::to_string(i), true);
		add_frame(bytes, 0x81, "end", true);
		const auto r = send_to_server<order_handler>(bytes, false);
		CHECK_FALSE(r.ec);
		CHECK(r.text == std::to_string(messages) + " ok");
	}
	TEST_CASE("a message of empty frames reads on a small stack") {
		constexpr size_t empty_frames = 1000000;
		std::string bytes;
		bytes.reserve(2 * empty_frames + 8);
		add_frame(bytes, 0x01, "", false);
		for (size_t i = 0; i != empty_frames; ++i)
			add_frame(bytes, 0x00, "", false);
		add_frame(bytes, 0x80, "hi", false);
		client_read r{ read_status::closed, {} };
		run_on_small_stack([&r, &bytes] {
			r = read_from_peer(bytes, false);
		});
		CHECK(r.status == read_status::ok);
		CHECK(r.line == "hi");
	}
	TEST_CASE("one handler run reads many small frames, but not all") {
		constexpr size_t frames = 4096;
		const std::string bytes = small_frames(
			counted_text(frames * small_payload), false);
		tcp_peer p(tcp::endpoint(ba::ip::make_address("127.0.0.1"), 0));
		p.start([&bytes](tcp::socket& s) {
			websocket<tcp::socket&> ws(s);
			serve_bytes(ws, bytes, false);
		});
		line_test::wait_on_exit<tcp_peer> peer_end{ p };
		ba::io_context io;
		websocket<tcp::socket> ws(io);
		ws.next_layer().connect(p.acceptor.local_endpoint());
		ws.handshake("127.0.0.1", "/");
		beast::flat_buffer buf;
		std::optional<error_code> done;
		async_read_message(ws, buf, [&done](error_code ec) { done = ec; });
		// The caller still sets up its state when the call returns.
		CHECK_FALSE(done.has_value());
		size_t runs = 0;
		const auto end = std::chrono::steady_clock::now() + 5s;
		while (!done && io.run_one_until(end) != 0) ++runs;
		CHECK(done == error_code{});
		CHECK(buf.size() == frames * small_payload);
		CHECK(runs < frames / 8);
		CHECK(runs >= frames / 64 - 1);
		error_code ignored;
		ws.next_layer().close(ignored);
		io.restart();
		io.run();
	}
}
