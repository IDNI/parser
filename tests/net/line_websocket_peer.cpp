// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifndef BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_ERROR_CODE_HEADER_ONLY
#endif
#ifndef BOOST_SYSTEM_HEADER_ONLY
#define BOOST_SYSTEM_HEADER_ONLY
#endif
#include <boost/asio.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>

namespace ba = boost::asio;
namespace beast = boost::beast;
using ba::ip::tcp;
using boost::system::error_code;
using websocket_stream = beast::websocket::stream<tcp::socket>;
using namespace std::chrono_literals;

namespace {

// The watchdog also bounds synchronous accept, read and handshake calls.
struct peer_deadline {
	std::mutex mutex;
	std::condition_variable cv;
	bool done = false;
	std::thread thread;

	peer_deadline() : thread([this] {
		std::unique_lock lock(mutex);
		if (!cv.wait_for(lock, 15s, [this] { return done; })) {
			std::cerr << "peer deadline expired\n";
			std::_Exit(124);
		}
	}) {}
	~peer_deadline() {
		{
			std::lock_guard lock(mutex);
			done = true;
		}
		cv.notify_one();
		thread.join();
	}
};

int fail(std::string_view message) {
	std::cerr << message << '\n';
	return 1;
}

int wait_close(websocket_stream& ws) {
	beast::flat_buffer buffer;
	error_code ec;
	ws.read(buffer, ec);
	if (ec == beast::websocket::error::closed) return 0;
	return fail("expected a WebSocket close frame");
}

bool send(websocket_stream& ws, std::string_view message, bool text = true) {
	error_code ec;
	ws.text(text);
	ws.write(ba::buffer(message.data(), message.size()), ec);
	return !ec;
}

int serve(websocket_stream& ws, std::string_view mode) {
	error_code ec;
	if (mode == "echo") {
		for (;;) {
			beast::flat_buffer buffer;
			ws.read(buffer, ec);
			if (ec == beast::websocket::error::closed) return 0;
			if (ec) return fail("WebSocket read failed");
			if (!ws.got_text()) return fail("expected a text request");
			ws.text(true);
			ws.write(buffer.data(), ec);
			if (ec) return fail("WebSocket write failed");
		}
	}
	if (mode == "challenge") {
		// The made-up proof of the client is "p:" and the nonce.
		const std::string nonce(64, 'b');
		if (!send(ws, "{\"challenge\":\"" + nonce + "\"}"))
			return fail("challenge failed");
		beast::flat_buffer buffer;
		ws.read(buffer, ec);
		if (ec || !ws.got_text()) return fail("expected a proof line");
		const bool right = beast::buffers_to_string(buffer.data())
			== "{\"cmd\":\"open\",\"proof\":\"p:" + nonce + "\"}";
		if (!send(ws, right ? "{\"status\":\"ok\"}" : "{\"status\":\"error\"}"))
			return fail("proof answer failed");
		return wait_close(ws);
	}
	if (mode == "close-no-answer") {
		std::this_thread::sleep_for(2s);
		return 0;
	}
	if (mode == "timeout" || mode == "stop" || mode == "stop-timeout")
		return wait_close(ws);
	if (mode == "delayed") std::this_thread::sleep_for(200ms);
	if (mode == "early" || mode == "queued-limits") {
		if (!send(ws, "ab") || !send(ws, "cd"))
			return fail("queued reply failed");
	} else if (mode == "binary") {
		if (!send(ws, std::string_view("\xff\0x\r", 4), false))
			return fail("binary reply failed");
	} else {
		const std::string_view reply = mode == "exact" || mode == "utf8-limit"
			? "\xc3\xa9\xc3\xa9" : mode == "oversize" ? "abcde"
			: mode == "delayed" ? "delayed" : "reply";
		if (!send(ws, reply)) return fail("reply failed");
	}
	if (mode == "immediate-close") {
		ws.close(beast::websocket::close_code::normal, ec);
		return ec ? fail("WebSocket close failed") : 0;
	}
	return wait_close(ws);
}

int refuse_secure(tcp::socket& socket, tcp::acceptor& acceptor) {
	std::array<unsigned char, 4> prefix{};
	error_code ec;
	ba::read(socket, ba::buffer(prefix), ec);
	if (ec || prefix[0] != 0x16 || prefix[1] != 0x03)
		return fail("expected TLS bytes, not a plain WebSocket upgrade");
	socket.close(ec);
	if (ec) return fail("TLS refusal failed");
	acceptor.non_blocking(true, ec);
	if (ec) return fail("nonblocking accept failed");
	const auto end = std::chrono::steady_clock::now() + 500ms;
	while (std::chrono::steady_clock::now() < end) {
		tcp::socket extra(socket.get_executor());
		acceptor.accept(extra, ec);
		if (ec != ba::error::would_block && ec != ba::error::try_again)
			return fail("unexpected reconnect to the plain peer");
		std::this_thread::sleep_for(5ms);
	}
	return 0;
}

int refuse_upgrade(tcp::socket& socket) {
	beast::flat_buffer buffer;
	beast::http::request<beast::http::string_body> request;
	error_code ec;
	beast::http::read(socket, buffer, request, ec);
	if (ec || !beast::websocket::is_upgrade(request))
		return fail("expected a WebSocket upgrade request");
	beast::http::response<beast::http::string_body> response{
		beast::http::status::forbidden, 11};
	response.body() = "upgrade refused";
	response.prepare_payload();
	beast::http::write(socket, response, ec);
	return ec ? fail("upgrade refusal failed") : 0;
}

} // namespace

int main(int argc, char** argv) {
	const std::array<std::string_view, 18> modes{
		"echo", "binary", "early", "immediate-close", "queued-limits",
		"exact", "oversize", "utf8-limit", "timeout", "refused",
		"upgrade-refusal", "close-no-answer", "delayed", "wss-refusal", "canned",
		"stop", "stop-timeout", "challenge"};
	if (argc < 2) return fail("usage: line_websocket_peer mode [reply-file]");
	const std::string_view mode(argv[1]);
	if (std::find(modes.begin(), modes.end(), mode) == modes.end()
		|| argc != (mode == "canned" ? 3 : 2))
		return fail("invalid peer arguments");
	peer_deadline deadline;
	std::vector<std::string> replies;
	if (mode == "canned") {
		std::ifstream input(argv[2], std::ios::binary);
		std::string line;
		while (std::getline(input, line)) replies.push_back(line);
		if (!input.eof() || replies.empty()) return fail("cannot read reply lines");
	}
	ba::io_context io;
	error_code ec;
	tcp::acceptor acceptor(io);
	acceptor.open(tcp::v4(), ec);
	if (ec) return fail("acceptor open failed");
	acceptor.bind({ba::ip::address_v4::loopback(), 0}, ec);
	if (ec) return fail("loopback bind failed");
	acceptor.listen(ba::socket_base::max_listen_connections, ec);
	if (ec) return fail("listen failed");
	const auto endpoint = acceptor.local_endpoint(ec);
	if (ec) return fail("local endpoint failed");
	if (mode == "refused") {
		acceptor.close(ec);
		if (ec) return fail("listener close failed");
	}
	std::cout << endpoint.port() << std::endl;
	if (mode == "refused") return 0;
	const size_t connections = mode == "canned" ? replies.size() : 1;
	for (size_t i = 0; i < connections; ++i) {
		tcp::socket socket(io);
		acceptor.accept(socket, ec);
		if (ec) return fail("accept failed");
		if (mode == "wss-refusal") return refuse_secure(socket, acceptor);
		if (mode == "upgrade-refusal") return refuse_upgrade(socket);
		websocket_stream ws(std::move(socket));
		ws.accept(ec);
		if (ec) return fail("WebSocket accept failed");
		if (mode != "canned") return serve(ws, mode);
		beast::flat_buffer request;
		ws.read(request, ec);
		if (ec || !ws.got_text()) return fail("expected a canned text request");
		if (!send(ws, replies[i])) return fail("canned reply failed");
		if (const int result = wait_close(ws)) return result;
	}
	return 0;
}
