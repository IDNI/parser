// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Asio includes windows.h, so the Windows defines come first.
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#endif

#include "line_transport.h"
#include "tls_trust.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

// The dep script ships headers only, so Boost.System must stay header-only.
#ifndef BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_ERROR_CODE_HEADER_ONLY
#endif
#ifndef BOOST_SYSTEM_HEADER_ONLY
#define BOOST_SYSTEM_HEADER_ONLY
#endif

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl/ssl_stream.hpp>
#include <boost/beast/websocket.hpp>

#include <openssl/ssl.h>
#include <openssl/x509_vfy.h>

// Other OpenSSL headers compile, but the BoringSSL link then misses symbols.
#ifndef OPENSSL_IS_BORINGSSL
#error "tauparser_net links BoringSSL, but the compiler found other OpenSSL headers"
#endif

#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#include <vector>
#else
#include <charconv>
#include <sys/un.h>
#include <unistd.h>
#endif

#include "line_support.h"
#include "parser_strings.h"

namespace idni {

bool local_socket_path_fits(std::string_view path) {
#ifdef _WIN32
	// the system limit of a pipe name
	return !path.empty() && path.size() <= 256;
#else
	// The endpoint of Asio throws on a path over the limit.
	return !path.empty() && path.size() < sizeof(sockaddr_un{}.sun_path);
#endif
}

bool is_local_pipe_name(std::string_view path) {
	constexpr std::string_view prefix = "\\\\.\\pipe\\";
	if (path.size() <= prefix.size()) return false;
	for (size_t i = 0; i != prefix.size(); ++i) {
		char c = path[i];
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		if (c != prefix[i]) return false;
	}
	// Windows normalizes a \\.\ path and drops the trailing dots of a name,
	// so only a plain name stays the same pipe.
	const std::string_view name = path.substr(prefix.size());
	if (name.back() == '.') return false;
	for (const char c : name)
		if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
				|| (c >= '0' && c <= '9') || c == '.' || c == '_'
				|| c == '-'))
			return false;
	return true;
}

namespace {

namespace ba = boost::asio;
namespace beast = boost::beast;
namespace ssl = boost::asio::ssl;
using ba::ip::tcp;
using boost::system::error_code;

using line_streambuf = ba::streambuf;
using message_buffer = beast::flat_buffer;

void drop_trailing_cr(std::string& line) {
	if (!line.empty() && line.back() == '\r') line.pop_back();
}

// Asio retries a blocking read that a socket timeout ends, so each
// operation runs asynchronously and the run of the context is bounded.
template <typename Finished, typename Cancel>
bool wait_bounded(ba::io_context& io, size_t seconds, Finished finished,
	Cancel cancel)
{
	io.restart();
	// A read that peer_closed leaves running must not hold this wait.
	const auto deadline = std::chrono::steady_clock::now()
		+ std::chrono::seconds(seconds);
	while (!finished())
		if ((seconds == 0 ? io.run_one() : io.run_one_until(deadline)) == 0)
			break;
	if (finished()) return true;
	cancel();
	io.restart();
	io.run();
	return false;
}

template <typename Start, typename Cancel>
error_code run_bounded(ba::io_context& io, size_t seconds, Start start,
	Cancel cancel, size_t& n)
{
	std::optional<error_code> done;
	start([&done, &n](error_code ec, size_t bytes) {
		done = ec;
		n = bytes;
	});
	if (wait_bounded(io, seconds, [&done] { return done.has_value(); },
			cancel))
		return *done;
	return ba::error::timed_out;
}

// A read with no wait keeps each byte in the buffer of the next read.
template <typename Socket>
bool stream_peer_closed(Socket& sock, line_streambuf* buf)
{
	auto& lowest = beast::get_lowest_layer(sock);
	if (!buf || !lowest.is_open()) return true;
	if (buf->size() > 0) return false;
	error_code ec;
	if constexpr (requires { lowest.non_blocking(true, ec); }) {
		const bool was = lowest.non_blocking();
		lowest.non_blocking(true, ec);
		if (ec) return true;
		const size_t n = sock.read_some(buf->prepare(
			std::min(size_t{ 4096 }, buf->max_size())), ec);
		buf->commit(n);
		error_code ignored;
		lowest.non_blocking(was, ignored);
		if (n > 0) return false;
		return ec && ec != ba::error::would_block;
	} else {
#ifdef _WIN32
		DWORD available = 0;
		return !PeekNamedPipe(lowest.native_handle(), nullptr, 0, nullptr,
			&available, nullptr);
#else
		return false;
#endif
	}
}

// True for an IPv4 or IPv6 literal. The address parser strips the
// brackets of an IPv6 host.
bool is_ip_address(const std::string& host) {
	error_code ec;
	ba::ip::make_address(host, ec);
	return !ec;
}

using tls_socket = beast::ssl_stream<tcp::socket>;

// Build @p Stream over its next layer @p Layer. A TLS layer takes the SSL
// context; a plain socket does not.
template <typename Stream, typename Layer = Stream>
Stream make_stream(ba::io_context& io, ssl::context* ssl_ctx) {
	if constexpr (requires { Layer(io, *ssl_ctx); })
		return Stream(io, *ssl_ctx);
	else
		return Stream(io);
}

// TLS 1.2 or later, and the peer checked against the CA file of @p limits.
diagnostics::result<std::unique_ptr<ssl::context>> tls_client_context(
	const line_limits& limits)
{
	diagnostics::result<std::unique_ptr<ssl::context>> res;
	auto ctx = std::make_unique<ssl::context>(ssl::context::tls_client);
	SSL_CTX_set_min_proto_version(ctx->native_handle(), TLS1_2_VERSION);
	ctx->set_verify_mode(ssl::verify_peer);
	if (!res.merge_ok(load_trust_store(*ctx, limits.ca_file))) return res;
	return res.with_value(std::move(ctx));
}

// Sets the host check of TLS on @p ssl. The TLS over TCP path and the
// websocket path of line_connect call it before the TCP connect, so a host
// that the TLS library cannot take fails before any network step.
diagnostics::result<void> set_tls_host(SSL* ssl, const std::string& host) {
	diagnostics::result<void> r;
	if (is_ip_address(host)) {
		// An IP is checked against the IP entries; no SNI for it.
		if (X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl),
				host.c_str()) != 1) {
			r.error(diagnostics::code::io_error,
				parser_strings::messages::net_tls_handshake_failed,
				{ { parser_strings::label::value, host } });
			return r;
		}
	} else {
		if (SSL_set1_host(ssl, host.c_str()) != 1
				|| SSL_set_tlsext_host_name(ssl, host.c_str()) != 1) {
			r.error(diagnostics::code::io_error,
				parser_strings::messages::net_tls_handshake_failed,
				{ { parser_strings::label::value, host } });
			return r;
		}
		// The common name of the subject is no host name.
		SSL_set_hostflags(ssl, X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
	}
	return r.with_value();
}

// The client handshake within @p seconds. set_tls_host has set the host
// check and SNI on @p layer before the connect.
template <typename Cancel>
diagnostics::result<void> tls_client_handshake(ba::io_context& io,
	tls_socket& layer, const std::string& host, size_t seconds,
	Cancel cancel)
{
	diagnostics::result<void> r;
	SSL* ssl = layer.native_handle();
	size_t n = 0;
	const auto ec = run_bounded(io, seconds,
		[&layer](auto done) {
			layer.async_handshake(ssl::stream_base::client,
				[done](error_code e) mutable { done(e, 0); });
		},
		cancel, n);
	if (!ec) return r.with_value();
	const long verify = SSL_get_verify_result(ssl);
	if (verify == X509_V_ERR_HOSTNAME_MISMATCH
			|| verify == X509_V_ERR_IP_ADDRESS_MISMATCH)
		r.error(diagnostics::code::io_error,
			parser_strings::messages::net_tls_host_mismatch,
			{ { parser_strings::label::value, host } });
	// BoringSSL gives X509_V_ERR_INVALID_CALL when the handshake stops
	// before the certificate check.
	else if (verify != X509_V_OK && verify != X509_V_ERR_INVALID_CALL)
		r.error(diagnostics::code::io_error,
			parser_strings::messages::net_tls_untrusted,
			{ { parser_strings::label::value, host } });
	else
		r.error(diagnostics::code::io_error,
			parser_strings::messages::net_tls_handshake_failed,
			{ { parser_strings::label::value, host } });
	return r;
}

// A peer that never answers the close notification cannot hold it.
template <typename Cancel>
void tls_client_shutdown(ba::io_context& io, tls_socket& layer,
	size_t seconds, Cancel cancel)
{
	size_t n = 0;
	run_bounded(io, seconds,
		[&layer](auto done) {
			layer.async_shutdown([done](error_code e) mutable {
				done(e, 0);
			});
		},
		cancel, n);
}

// tcp, tcp over TLS, a Unix domain socket or a Windows named pipe.
template <typename Socket>
struct stream_line_transport final : line_transport {
	ba::io_context io;
	std::unique_ptr<ssl::context> ssl_ctx;
	Socket sock;
	line_limits limits;
	// a streambuf cannot move, so a new limit makes a new one
	std::unique_ptr<line_streambuf> buf;
	// After a read of the close, Asio waits for a new epoll event, and none
	// comes. The close of a stream is final, so the next read needs no wait.
	bool peer_ended = false;

	explicit stream_line_transport(const line_limits& l,
			std::unique_ptr<ssl::context> ctx = nullptr)
		: ssl_ctx(std::move(ctx)), sock(make_stream<Socket>(io, ssl_ctx.get())),
		  limits(l), buf(std::make_unique<line_streambuf>(buffer_max(l))) {}

	// two bytes more for a CR LF end; 0 is no limit
	static size_t buffer_max(const line_limits& l) {
		return l.max_line == 0
			? std::numeric_limits<size_t>::max() : l.max_line + 2;
	}

	void set_limits(const line_limits& l) override {
		limits = l;
		if (!buf) return;
		const size_t n = buf->size();
		// read_line checks a buffered line against the new limit itself
		auto next = std::make_unique<line_streambuf>(
			std::max(buffer_max(l), n));
		ba::buffer_copy(next->prepare(n), buf->data());
		next->commit(n);
		buf = std::move(next);
	}
	~stream_line_transport() override { close(); }

	void cancel() {
		error_code ignored;
		beast::get_lowest_layer(sock).cancel(ignored);
	}

	bool write(const std::array<ba::const_buffer, 2>& parts) {
		if (!beast::get_lowest_layer(sock).is_open()) return false;
		size_t n = 0;
		const auto ec = run_bounded(io, limits.timeout_seconds,
			[this, &parts](auto done) {
				ba::async_write(sock, parts, done);
			},
			[this] { cancel(); }, n);
		if (ec) close();
		return !ec;
	}

	bool write_line(std::string_view line) override {
		const std::string_view end =
			limits.line_end == line_end::crlf ? "\r\n" : "\n";
		return write({ ba::buffer(line.data(), line.size()),
			ba::buffer(end.data(), end.size()) });
	}

	bool peer_closed() override {
		return stream_peer_closed(sock, buf.get());
	}

	read_status read_line(std::string& line) override {
		line.clear();
		if (!beast::get_lowest_layer(sock).is_open() || !buf)
			return read_status::closed;
		if (peer_ended && buf->size() == 0) {
			close();
			return read_status::closed;
		}
		// The tail of a line over the limit is dropped up to its line
		// end, so the next line still reads.
		bool dropping = false;
		for (;;) {
			size_t n = 0;
			const auto ec = run_bounded(io, limits.timeout_seconds,
				[this](auto done) {
					ba::async_read_until(sock, *buf, '\n', done);
				},
				[this] { cancel(); }, n);
			const auto begin = ba::buffers_begin(buf->data());
			// a line read before set_limits can be longer than the limit
			// a CR right before the LF does not count toward the limit
			const bool crlf = !ec && n >= 2
				&& *(begin + static_cast<std::ptrdiff_t>(n - 2)) == '\r';
			if (!ec && limits.max_line != 0 && n - 1 - crlf > limits.max_line)
				dropping = true;
			if (!ec) {
				if (!dropping) line.assign(begin, begin
					+ static_cast<std::ptrdiff_t>(n - 1));
				buf->consume(n);
				if (dropping) return read_status::too_long;
				drop_trailing_cr(line);
				return read_status::ok;
			}
			if (ec == ba::error::not_found) {
				dropping = true;
				buf->consume(buf->size());
				continue;
			}
			// the last line of a closed peer can lack its line end
			if (ec == ba::error::eof && !dropping && buf->size() > 0) {
				peer_ended = true;
				line.assign(begin, begin + static_cast<std::ptrdiff_t>(
					buf->size()));
				buf->consume(buf->size());
				drop_trailing_cr(line);
				if (limits.max_line != 0
						&& line.size() > limits.max_line) {
					line.clear();
					return read_status::too_long;
				}
				return read_status::ok;
			}
			close();
			if (ec == ba::error::timed_out) return read_status::timeout;
			// a peer that closes in the middle of a long line ends it
			return dropping ? read_status::too_long : read_status::closed;
		}
	}

	void close() override {
		auto& lowest = beast::get_lowest_layer(sock);
		if (lowest.is_open()) {
			if constexpr (std::is_same_v<Socket, tls_socket>)
				tls_client_shutdown(io, sock, limits.close_timeout_seconds,
					[this] { cancel(); });
			using lowest_t = std::decay_t<decltype(lowest)>;
			error_code ignored;
			if constexpr (requires { lowest.shutdown(
					lowest_t::shutdown_both, ignored); })
				lowest.shutdown(lowest_t::shutdown_both, ignored);
			lowest.close(ignored);
		}
		buf.reset();
	}
};

// One text message is one line.
template <typename NextLayer>
struct websocket_line_transport final : line_transport {
	ba::io_context io;
	std::unique_ptr<ssl::context> ssl_ctx;
	beast::websocket::stream<NextLayer> ws;
	line_limits limits;
	std::optional<message_buffer> buf;
	// the result of the message read that is done or still running
	std::optional<error_code> read_result;
	bool reading = false;

	explicit websocket_line_transport(const line_limits& l,
			std::unique_ptr<ssl::context> ctx = nullptr)
		: ssl_ctx(std::move(ctx)),
		  ws(make_stream<beast::websocket::stream<NextLayer>, NextLayer>(
			io, ssl_ctx.get())),
		  limits(l) {
		buf.emplace();
		ws.read_message_max(l.max_line);
	}

	void set_limits(const line_limits& l) override {
		limits = l;
		ws.read_message_max(l.max_line);
	}
	~websocket_line_transport() override { close(); }

	void cancel() {
		error_code ignored;
		beast::get_lowest_layer(ws).cancel(ignored);
	}

	diagnostics::result<void> handshake(const std::string& host_name,
			const std::string& host_port, const std::string& path) {
		auto r = handshake_next_layer(ws.next_layer(), host_name);
		if (!r.has_value()) return r;
		size_t n = 0;
		const auto ec = run_bounded(io, limits.connect_timeout_seconds,
			[this, &host_port, &path](auto done) {
				ws.async_handshake(host_port, path,
					[done](error_code e) mutable { done(e, 0); });
			},
			[this] { cancel(); }, n);
		if (ec) {
			// The path can hold a token, so the text names only the host.
			r.error(diagnostics::code::io_error,
				parser_strings::messages::connect_server_failed,
				{ { parser_strings::label::value, host_port } });
			return r;
		}
		ws.text(true);
		return r.with_value();
	}

	bool write(ba::const_buffer message) {
		if (!ws.is_open()) return false;
		size_t n = 0;
		const auto ec = run_bounded(io, limits.timeout_seconds,
			[this, message](auto done) {
				ws.async_write(message, done);
			},
			[this] { cancel(); }, n);
		if (ec) close();
		return !ec;
	}

	bool write_line(std::string_view line) override {
		return write(ba::buffer(line.data(), line.size()));
	}

	void start_read() {
		reading = true;
		ws.async_read(*buf, [this](error_code ec, size_t) {
			reading = false;
			read_result = ec;
		});
	}

	// The read stays running after the call, so read_line takes its message.
	bool peer_closed() override {
		if (!buf || !beast::get_lowest_layer(ws).is_open()) return true;
		if (!read_result && !reading) {
			if (!ws.is_open()) return true;
			start_read();
		}
		io.restart();
		io.poll();
		if (read_result) return static_cast<bool>(*read_result);
		return !ws.is_open();
	}

	read_status read_line(std::string& line) override {
		line.clear();
		if (!read_result) {
			if (!reading) {
				if (!ws.is_open() || !buf) return read_status::closed;
				start_read();
			}
			if (!wait_bounded(io, limits.timeout_seconds,
					[this] { return read_result.has_value(); },
					[this] { cancel(); }))
				read_result = ba::error::timed_out;
		}
		const error_code ec = *std::exchange(read_result, std::nullopt);
		if (ec) {
			close();
			if (ec == ba::error::timed_out) return read_status::timeout;
			if (ec == beast::websocket::error::message_too_big)
				return read_status::too_long;
			// a close frame, an end of file or a lost connection
			return read_status::closed;
		}
		const auto data = buf->data();
		line.assign(static_cast<const char*>(data.data()), data.size());
		buf->consume(buf->size());
		drop_trailing_cr(line);
		return read_status::ok;
	}

	void close() override {
		if (ws.is_open()) {
			size_t n = 0;
			// a peer that never answers the close frame cannot hold it
			run_bounded(io, limits.close_timeout_seconds,
				[this](auto done) {
					ws.async_close(beast::websocket::close_code::normal,
						[done](error_code e) mutable { done(e, 0); });
				},
				[this] { cancel(); }, n);
		}
		auto& sock = beast::get_lowest_layer(ws);
		if (sock.is_open()) {
			error_code ignored;
			sock.close(ignored);
		}
		// a read that peer_closed started ends here with an error
		io.restart();
		io.poll();
		read_result.reset();
		buf.reset();
	}

private:
	// A stream under the WebSocket can add its own handshake. The close of
	// the WebSocket also shuts down that stream.
	diagnostics::result<void> handshake_next_layer(tcp::socket&,
			const std::string&) {
		diagnostics::result<void> r;
		return r.with_value();
	}

	diagnostics::result<void> handshake_next_layer(tls_socket& layer,
			const std::string& host) {
		return tls_client_handshake(io, layer, host,
			limits.connect_timeout_seconds, [this] { cancel(); });
	}
};

using line_result = diagnostics::result<std::unique_ptr<line_transport>>;

// Resolve the host of @p target and connect @p sock to the first of its
// addresses that takes the connection, within @p seconds.
bool tcp_open(ba::io_context& io, tcp::socket& sock,
	const connect_target& target, size_t seconds, line_result& res)
{
	const std::string& host = target.host;
#ifndef AI_IDN
	for (const char c : host)
		if (static_cast<unsigned char>(c) >= 0x80) {
			res.error(diagnostics::code::invalid_argument,
				parser_strings::messages::connect_idn_unsupported,
				{ { parser_strings::label::value, host } });
			return false;
		}
#endif
	tcp::resolver resolver{ io };
#ifdef AI_IDN
	// The resolver turns a non-ASCII host name into its ASCII form.
	auto flags = static_cast<tcp::resolver::flags>(AI_IDN);
#else
	auto flags = tcp::resolver::flags();
#endif
	bool resolved = false;
	size_t n = 0;
	// localhost can give ::1 first while the server binds 127.0.0.1 only,
	// so every address is tried in turn.
	const error_code ec = run_bounded(io, seconds,
		[&](auto done) {
			resolver.async_resolve(host, std::to_string(target.port),
				flags, [&, done](error_code e,
					tcp::resolver::results_type eps) mutable
				{
					if (e) { done(e, 0); return; }
					resolved = true;
					ba::async_connect(sock, eps,
						[done](error_code c, const tcp::endpoint&)
							mutable { done(c, 0); });
				});
		},
		[&] {
			resolver.cancel();
			error_code ignored;
			sock.cancel(ignored);
		}, n);
	if (ec && !resolved) {
		res.error(diagnostics::code::io_error,
			parser_strings::messages::connect_resolve_failed,
			{ { parser_strings::label::value, host } });
		return false;
	}
	if (ec) {
		std::string where = host.find(':') == std::string::npos
			? host : "[" + host + "]";
		res.error(diagnostics::code::io_error,
			parser_strings::messages::connect_server_failed,
			{ { parser_strings::label::value,
				where + ":" + std::to_string(target.port) } });
		return false;
	}
	return true;
}

#ifndef _WIN32
// The user id of connect_target::server_user, the user of this process when
// the text is empty. None when the text is no decimal user id.
std::optional<uint64_t> expected_server_user(std::string_view text) {
	if (text.empty()) return static_cast<uint64_t>(::geteuid());
	uint64_t uid = 0;
	const auto [end, ec] = std::from_chars(text.data(),
		text.data() + text.size(), uid);
	// The top value of uid_t means "no user", so it is no expected user.
	if (ec != std::errc{} || end != text.data() + text.size()
			|| uid > std::numeric_limits<uid_t>::max() - 1)
		return std::nullopt;
	return uid;
}
#endif

#ifdef _WIN32
struct handle_closer {
	void operator()(HANDLE h) const noexcept { ::CloseHandle(h); }
};
using unique_handle = std::unique_ptr<void, handle_closer>;

struct local_freer {
	void operator()(void* p) const noexcept { ::LocalFree(p); }
};
using local_sid = std::unique_ptr<void, local_freer>;

// The SID text of @p sid for an error report, empty when it does not convert.
std::string sid_text(PSID sid) {
	LPSTR text = nullptr;
	if (!::ConvertSidToStringSidA(sid, &text)) return {};
	std::string out(text);
	::LocalFree(text);
	return out;
}

// The TOKEN_USER of the process that serves @p pipe, empty when a read fails.
std::vector<unsigned char> pipe_server_user(HANDLE pipe) {
	ULONG pid = 0;
	if (!::GetNamedPipeServerProcessId(pipe, &pid)) return {};
	const unique_handle process(::OpenProcess(
		PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
	if (!process) return {};
	return process_token_user(process.get());
}
#endif

line_result local_connect(const connect_target& target,
	const line_limits& limits)
{
	const std::string& path = target.path;
	line_result res;
	auto failed = [&res, &path](std::string_view msg) {
		res.error(diagnostics::code::io_error, msg,
			{ { parser_strings::label::value, path } });
		return std::move(res);
	};
	if (!local_socket_path_fits(path))
		return failed(parser_strings::messages::net_path_too_long);
#ifdef _WIN32
	if (!is_local_pipe_name(path)) {
		res.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_pipe_name_form,
			{ { parser_strings::label::value, path } });
		return res;
	}
	std::vector<unsigned char> own;
	local_sid named;
	PSID expected = nullptr;
	if (target.server_user.empty()) {
		own = process_token_user(::GetCurrentProcess());
		expected = token_user_sid(own);
		if (!expected)
			return failed(parser_strings::messages::net_own_user_unknown);
	} else {
		const std::string& text = target.server_user;
		const std::wstring wide(text.begin(), text.end());
		PSID sid = nullptr;
		// c_str() stops at a NUL, so a text with one is no SID text.
		if (text.find('\0') != std::string::npos
				|| !::ConvertStringSidToSidW(wide.c_str(), &sid)) {
			res.error(diagnostics::code::invalid_argument,
				parser_strings::messages::net_bad_server_user,
				{ { parser_strings::label::value, text } });
			return res;
		}
		named.reset(sid);
		expected = sid;
	}
	const int size = MultiByteToWideChar(CP_UTF8, 0, path.data(),
		static_cast<int>(path.size()), nullptr, 0);
	if (size == 0)
		return failed(parser_strings::messages::connect_server_failed);
	std::wstring name(static_cast<size_t>(size), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, path.data(),
		static_cast<int>(path.size()), name.data(), size);
	// Asio waits on a pipe handle only when it is opened overlapped. The
	// identification level keeps the server from acting as the client user.
	const HANDLE opened = CreateFileW(name.c_str(),
		GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
		FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT
			| SECURITY_IDENTIFICATION, nullptr);
	if (opened == INVALID_HANDLE_VALUE)
		return failed(parser_strings::messages::connect_server_failed);
	unique_handle h(opened);
	// A request is private to the user, so no other user's server gets one.
	const auto user = pipe_server_user(h.get());
	PSID actual = token_user_sid(user);
	if (!actual)
		return failed(parser_strings::messages::net_server_user_unknown);
	if (!::EqualSid(actual, expected)) {
		res.error(diagnostics::code::io_error,
			parser_strings::messages::net_server_user_refused,
			{ { parser_strings::label::path, path },
				{ parser_strings::label::expected, sid_text(expected) },
				{ parser_strings::label::actual, sid_text(actual) } });
		return res;
	}
	auto t = std::make_unique<stream_line_transport<
		ba::windows::stream_handle>>(limits);
	error_code ec;
	t->sock.assign(h.get(), ec);
	if (ec) return failed(parser_strings::messages::connect_server_failed);
	h.release();
#else
	const auto expected = expected_server_user(target.server_user);
	if (!expected) {
		res.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_bad_server_user,
			{ { parser_strings::label::value, target.server_user } });
		return res;
	}
	auto t = std::make_unique<stream_line_transport<
		ba::local::stream_protocol::socket>>(limits);
	error_code ec;
	t->sock.connect(ba::local::stream_protocol::endpoint(path), ec);
	if (ec) return failed(parser_strings::messages::connect_server_failed);
	// A request is private to the user, so no other user's server gets one.
	const auto user = peer_user(t->sock.native_handle());
	if (!user || *user != *expected) {
		t->sock.close(ec);
		if (!user)
			return failed(parser_strings::messages::net_server_user_unknown);
		res.error(diagnostics::code::io_error,
			parser_strings::messages::net_server_user_refused,
			{ { parser_strings::label::path, path },
				{ parser_strings::label::expected, *expected },
				{ parser_strings::label::actual, *user } });
		return res;
	}
#endif
	return res.with_value(std::move(t));
}

} // namespace

diagnostics::result<std::unique_ptr<line_transport>> line_connect(
	const connect_target& target, const line_limits& limits)
{
	if (target.secure && target.kind == line_transport_kind::local_socket) {
		line_result res;
		res.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_bad_address);
		return res;
	}
	switch (target.kind) {
	case line_transport_kind::local_socket:
		return local_connect(target, limits);
	case line_transport_kind::tcp: {
		line_result res;
		if (target.secure) {
			auto ctx = res.merge_take(tls_client_context(limits));
			if (!ctx) return res;
			auto t = std::make_unique<stream_line_transport<tls_socket>>(
				limits, std::move(*ctx));
			if (!res.merge_ok(set_tls_host(t->sock.native_handle(),
					target.host)))
				return res;
			if (!tcp_open(t->io, beast::get_lowest_layer(t->sock), target,
					limits.connect_timeout_seconds, res))
				return res;
			if (!res.merge_ok(tls_client_handshake(t->io, t->sock,
					target.host, limits.connect_timeout_seconds,
					[&t] { t->cancel(); })))
				return res;
			return res.with_value(std::move(t));
		}
		auto t = std::make_unique<stream_line_transport<tcp::socket>>(
			limits);
		if (!tcp_open(t->io, t->sock, target,
				limits.connect_timeout_seconds, res))
			return res;
		return res.with_value(std::move(t));
	}
	case line_transport_kind::websocket: {
		line_result res;
		if (target.host.empty()) {
			res.error(diagnostics::code::invalid_argument,
				parser_strings::messages::net_bad_address);
			return res;
		}
		const std::string host = target.host.find(':') == std::string::npos
			? target.host : "[" + target.host + "]";
		const std::string host_port =
			host + ":" + std::to_string(target.port);
		if (target.secure) {
			auto ctx = res.merge_take(tls_client_context(limits));
			if (!ctx) return res;
			auto t = std::make_unique<websocket_line_transport<
				tls_socket>>(limits, std::move(*ctx));
			if (!res.merge_ok(set_tls_host(
					t->ws.next_layer().native_handle(), target.host)))
				return res;
			if (!tcp_open(t->io, beast::get_lowest_layer(t->ws),
					target, limits.connect_timeout_seconds, res))
				return res;
			if (!res.merge_ok(t->handshake(target.host, host_port,
					target.ws_path)))
				return res;
			return res.with_value(std::move(t));
		}
		auto t = std::make_unique<websocket_line_transport<tcp::socket>>(
			limits);
		if (!tcp_open(t->io, beast::get_lowest_layer(t->ws), target,
				limits.connect_timeout_seconds, res))
			return res;
		if (!res.merge_ok(t->handshake(target.host, host_port,
				target.ws_path)))
			return res;
		return res.with_value(std::move(t));
	}
	}
	line_result res;
	res.error(diagnostics::code::invalid_argument,
		parser_strings::messages::net_bad_address);
	return res;
}

} // namespace idni
