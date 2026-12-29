// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__LINE_TLS_PEER_H__
#define __IDNI__PARSER__TESTS__LINE_TLS_PEER_H__

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#ifndef BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_ERROR_CODE_HEADER_ONLY
#endif
#ifndef BOOST_SYSTEM_HEADER_ONLY
#define BOOST_SYSTEM_HEADER_ONLY
#endif
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

namespace line_tls_test {

namespace ba = boost::asio;
namespace beast = boost::beast;
using ba::ip::tcp;
using boost::system::error_code;

class line_tls_peer {
	ba::io_context io;
	ba::ssl::context context{ba::ssl::context::tls_server};
	tcp::acceptor acceptor{io};
	std::optional<beast::websocket::stream<beast::ssl_stream<tcp::socket>>> ws;
	std::thread thread;
	uint16_t port_ = 0;
	// Each step has its own limit, and the whole serve has this one, so a
	// client that keeps the echo going cannot keep the thread alive.
	std::chrono::steady_clock::time_point deadline;

	template <typename Start>
	error_code bounded(Start start) {
		std::optional<error_code> done;
		start([&done](error_code ec, size_t) { done = ec; });
		io.restart();
		io.run_until((std::min)(
			std::chrono::steady_clock::now() + std::chrono::seconds(5),
			deadline));
		if (done) return *done;
		error_code ignored;
		acceptor.cancel(ignored);
		beast::get_lowest_layer(*ws).cancel(ignored);
		io.restart();
		io.run();
		return ba::error::timed_out;
	}

	void serve(std::string_view mode) {
		error = bounded([this](auto done) {
			acceptor.async_accept(beast::get_lowest_layer(*ws),
				[done](error_code ec) { done(ec, 0); });
		});
		if (error) return;
		if (mode == "stall") {
			// Keep TCP open without a TLS reply until the client closes.
			std::array<char, 65536> input{};
			error = bounded([this, &input](auto done) {
				ba::async_read(beast::get_lowest_layer(*ws), ba::buffer(input), done);
			});
			// a close of the client during its read is a reset on Windows
			if (error == ba::error::eof
					|| error == ba::error::connection_reset) error.clear();
			return;
		}
		error = bounded([this](auto done) {
			ws->next_layer().async_handshake(ba::ssl::stream_base::server,
				[done](error_code ec) { done(ec, 0); });
		});
		const auto* name = SSL_get_servername(ws->next_layer().native_handle(),
			TLSEXT_NAMETYPE_host_name);
		sni = name ? name : "";
		version = SSL_get_version(ws->next_layer().native_handle());
		if (error) return;
		if (mode == "handshake") {
			error = bounded([this](auto done) {
				ws->next_layer().async_shutdown(
					[done](error_code ec) { done(ec, 0); });
			});
			return;
		}
		error = bounded([this](auto done) {
			ws->async_accept([done](error_code ec) { done(ec, 0); });
		});
		if (error) return;
		for (;;) {
			beast::flat_buffer buffer;
			error = bounded([this, &buffer](auto done) { ws->async_read(buffer, done); });
			if (error == beast::websocket::error::closed) {
				error.clear();
				return;
			}
			if (error) return;
			if (!ws->got_text()) {
				error = ba::error::invalid_argument;
				return;
			}
			ws->text(true);
			error = bounded([this, &buffer](auto done) {
				ws->async_write(buffer.data(), done);
			});
			if (error) return;
		}
	}

public:
	error_code error;
	std::string sni;
	std::string version;

	line_tls_peer(const std::filesystem::path& certificate,
		const std::filesystem::path& key, bool ipv6 = false)
	{
		if (SSL_CTX_set_min_proto_version(context.native_handle(), TLS1_2_VERSION) != 1) {
			error = ba::error::operation_not_supported;
			return;
		}
		context.use_certificate_chain_file(certificate.string(), error);
		if (error) return;
		context.use_private_key_file(key.string(), ba::ssl::context::pem, error);
		if (error) return;
		ws.emplace(io, context);
		acceptor.open(ipv6 ? tcp::v6() : tcp::v4(), error);
		if (error) return;
		const ba::ip::address loopback = ipv6
			? ba::ip::address(ba::ip::address_v6::loopback())
			: ba::ip::address(ba::ip::address_v4::loopback());
		acceptor.bind({loopback, 0}, error);
		if (error) return;
		acceptor.listen(ba::socket_base::max_listen_connections, error);
		if (error) return;
		const auto endpoint = acceptor.local_endpoint(error);
		if (!error) port_ = endpoint.port();
	}

	~line_tls_peer() { wait(); }
	uint16_t port() const { return port_; }
	void start(std::string_view mode = "echo") {
		deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		thread = std::thread([this, mode] { serve(mode); });
	}
	void wait() { if (thread.joinable()) thread.join(); }
	/// Accepts a connection that waits now, with no wait for a new one.
	/// Gives would_block when nobody connected.
	error_code accept_waiting() {
		error_code ec;
		acceptor.non_blocking(true, ec);
		if (!ec) acceptor.accept(beast::get_lowest_layer(*ws), ec);
		return ec;
	}
};

} // namespace line_tls_test

#endif // __IDNI__PARSER__TESTS__LINE_TLS_PEER_H__
