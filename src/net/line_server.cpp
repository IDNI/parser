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

#include "line_server.h"
#include "line_reader.h"
#include "line_support.h"
#include "line_transport.h"
#include "utility/filesystem.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <atomic>
#include <chrono>
#include <csignal>
#include <deque>
#include <exception>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

// The dep script ships headers only, so Boost.System must stay header-only.
#ifndef BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_ERROR_CODE_HEADER_ONLY
#endif
#ifndef BOOST_SYSTEM_HEADER_ONLY
#define BOOST_SYSTEM_HEADER_ONLY
#endif

#include <boost/asio.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl/ssl_stream.hpp>
#include <boost/beast/websocket.hpp>
#ifdef _WIN32
#include <boost/asio/windows/overlapped_ptr.hpp>
#include <boost/asio/windows/stream_handle.hpp>
#endif

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include "line_server_asio.h"
#include "websocket_message.h"
#ifdef _WIN32
#include "line_server_seam.h"
#endif
#include "parser_strings.h"

namespace idni {

namespace {

namespace ba = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace ssl = ba::ssl;
using ba::ip::tcp;
using boost::system::error_code;
using jt = format::json::tree;
// A gc on another thread frees each JSON node that no pause and no htref
// holds, so the server holds each raw tref inside one of these.
using json_gc_pause = bintree<format::json::node>::gc_pause;
using format::json::string_member;
using ws_stream = beast::websocket::stream<tcp::socket>;
using tls_stream = beast::ssl_stream<tcp::socket>;
using wss_stream = beast::websocket::stream<tls_stream>;

// A close with unread input sends a reset, which on Windows drops the
// unread message at the client. So after a last message the server ends
// its writes and drops input up to a limit.
constexpr auto linger_time = std::chrono::seconds(1);
constexpr size_t linger_bytes = 64 * 1024;
constexpr size_t answer_write_step = 64 * 1024;
// A lingering connection or upgrade counts toward no other limit, so this
// bound keeps a flood of silent refused clients from holding a socket each.
constexpr size_t max_lingering = 64;

#ifdef _WIN32
using conn_socket = std::variant<tcp::socket, ba::windows::stream_handle,
	ws_stream, tls_stream, wss_stream>;
#else
using local = ba::local::stream_protocol;
using conn_socket = std::variant<tcp::socket, local::socket, ws_stream,
	tls_stream, wss_stream>;
#endif

template <typename S>
inline constexpr bool is_ws_v = std::is_same_v<std::decay_t<S>, ws_stream>
	|| std::is_same_v<std::decay_t<S>, wss_stream>;
template <typename S>
inline constexpr bool is_tls_v = std::is_same_v<std::decay_t<S>, tls_stream>;

void close_lowest(conn_socket& socket) {
	std::visit([](auto& s) {
		error_code ec;
		beast::get_lowest_layer(s).close(ec);
	}, socket);
}

// TLS lets the server close after its own close_notify, so the shutdown
// does not wait for the close_notify of the client.
template <typename Done>
void send_close_notify(tls_stream& s, Done done) {
	SSL* native = s.native_handle();
	SSL_set_shutdown(native,
		SSL_get_shutdown(native) | SSL_RECEIVED_SHUTDOWN);
	s.async_shutdown(std::move(done));
}

// The idle timer ticks at this interval.
inline constexpr int tick_ms = 200;

// A login event of the transport @p kind. A connection in the wait time
// has no session yet, so @p session can be empty.
tref login_event(std::string_view event, line_transport_kind kind,
	const std::string& session)
{
	trefs ev = line_log::event_base(event);
	ev.push_back(jt::build_pair("kind", jt::build_string(kind_name(kind))));
	if (!session.empty())
		ev.push_back(jt::build_pair("session", jt::build_string(session)));
	return jt::build_object(ev);
}

// The error answer to a line that reaches no handler.
tref error_response(const diagnostics::report& rep) {
	return jt::build_object({
		jt::build_pair("id", jt::_null()),
		jt::build_pair("status", jt::build_string("error")),
		jt::build_pair("report", jt::build_report(rep, true)) });
}

// The IP address and the port of the peer of @p s.
peer_info tcp_peer(line_transport_kind kind, const tcp::socket& s) {
	peer_info p{ .kind = kind };
	error_code ec;
	const auto ep = s.remote_endpoint(ec);
	if (ec) return p;
	auto a = ep.address();
	if (a.is_v6() && a.to_v6().is_v4_mapped())
		a = ba::ip::make_address_v4(ba::ip::v4_mapped, a.to_v6());
	p.address = a.to_string();
	p.port = ep.port();
	p.loopback = a.is_loopback();
	return p;
}

// The text of a log field, empty when the field is absent.
std::string field_text(tref v, std::string_view key) {
	const std::string* f = string_member(v, key);
	return f ? *f : std::string();
}

struct line_server;
struct server_connection;

struct ws_upgrade_linger {
	virtual ~ws_upgrade_linger() = default;
	virtual void end_linger() = 0;
};

template <typename Stream>
struct ws_upgrade;

// The sink of one session. It lives as long as its connection, so a
// handler may keep it and write later from the io loop.
struct connection_sink : reply_sink {
	explicit connection_sink(server_connection& conn) : c(conn) {}
	server_connection& c;
	size_t holds = 0;
	void write(tref reply) override;
	void write(std::string line) override;
	void close() override;
	void hold() override;
	void release() override;
	void pause_read(bool paused) override;
	void log(tref event) override;
};

// One connection is one session.
struct server_connection : std::enable_shared_from_this<server_connection> {
	server_connection(line_server* s, conn_socket sock, peer_info peer);

	line_server* srv;
	line_session session;
	conn_socket socket;
	std::string line;
	bool dropping = false;
	std::deque<std::string> out;
	size_t out_bytes = 0;
	// Closes a connection that does not drain its output in time.
	ba::steady_timer write_timer;
	bool closed = false;
	bool close_when_drained = false;
	bool read_paused = false;
	// set by the handler through reply_sink::pause_read
	bool handler_paused = false;
	bool reading = false;
	// True while on_open or on_line runs, so a close waits for its return.
	bool in_handler = false;
	std::array<char, 8192> read_buf{};
	// The bytes of a read after a pause of the handler. They go to the
	// handler before the next socket read.
	std::string pending;
	size_t pending_at = 0;
	// An end of the input or a websocket message that came in a pause.
	bool input_end_pending = false;
	bool ws_message_pending = false;
	bool resume_posted = false;
	// True while a read goes to the handler. A resume in that time starts
	// no read, because the read would write into the buffer in use.
	bool in_input = false;
	// websocket: one message
	beast::flat_buffer ws_buf;
	fs::file_ostream log;
	bool log_ok = false;
	connection_sink sink{ *this };
	// The nonce of authenticate_challenge until the first line uses it.
	std::string challenge;
	// true after a last message, while the server drops what still comes
	bool lingering = false;
	size_t drained = 0;

	void start();
	void read_some();
	void on_read(error_code ec, size_t n);
	bool input_ended(const error_code& ec) const;
	bool lines_stopped() const {
		return closed || close_when_drained || read_paused;
	}
	bool input_kept() const {
		return !pending.empty() || input_end_pending || ws_message_pending;
	}
	size_t feed(const char* data, size_t n);
	void end_input();
	void resume_input();
	void on_ws_read(error_code ec);
	void handle_ws_message();
	void handle_line(std::string& l);
	void handle_first_line(std::string& l);
	bool accepts(tref first);
	void handle_text(std::string& l);
	bool start_session();
	diagnostics::result<tref> parse_line(std::string& l);
	bool logs_lines() const;
	void log_request(tref request);
	void handle_too_long();
	void send(std::string text);
	void send_line(tref v);
	/// Log and send one line that is JSON text already.
	void send_text(std::string text);
	/// Answer with the error @p msg and close after the answer.
	void refuse(diagnostics::code c, std::string_view msg,
		std::initializer_list<diagnostics::attr_in> attrs = {});
	void refuse(diagnostics::report rep);
	void write_next();
	void close();
	void start_linger();
	void drain();
	void on_drain(error_code ec, size_t n);
	void end_linger();
	void close_after_flush();
	void finish_graceful_close();
	void arm_write_timer();
	void update_read_state();
	void log_write(tref v);
	void log_store(tref v);
	void log_session_event(std::string_view event);
};

#ifdef _WIN32
// A named pipe server: one ConnectNamedPipe in flight, a new pipe instance
// after each accept. The access list allows only the current user.
struct pipe_listener {
	pipe_listener(line_server* s, std::wstring n, std::string p) : srv(s),
		name(std::move(n)), path(std::move(p)) {}

	line_server* srv;
	std::wstring name;
	/// The pipe name as UTF-8, for an error report.
	std::string path;
	user_only_security security;
	std::vector<unsigned char> own_user =
		process_token_user(::GetCurrentProcess());
	bool first = true;
	std::string_view refusal_message;
	bool refusal_reported = false;
	std::shared_ptr<ba::windows::stream_handle> pending;
	// The pipes that sessions hold. With no pending pipe, an ended session
	// gives its pipe back, so another user cannot make the name.
	std::set<HANDLE> session_pipes;

	bool accept_next();
	void listen_on(std::shared_ptr<ba::windows::stream_handle> pipe);
	void accept_or_retry();
	void retry_after_failure();
	bool reuse(ba::windows::stream_handle& pipe);
};
#endif

template <typename Stream>
struct ws_upgrade : ws_upgrade_linger,
	std::enable_shared_from_this<ws_upgrade<Stream>>
{
	ws_upgrade(line_server* s, Stream so, const listen_address& a);
	~ws_upgrade();
	ws_upgrade(const ws_upgrade&) = delete;
	ws_upgrade& operator=(const ws_upgrade&) = delete;

	line_server* srv;
	Stream sock;
	std::string ws_path;
	peer_info peer;
	ba::steady_timer timer;
	beast::flat_buffer buf;
	http::request<http::empty_body> req;
	http::response<http::string_body> res;
	std::optional<http::response_serializer<http::string_body>> res_writer;
	// over TLS: the records of one step, and the part that the socket took
	std::string sealed;
	size_t sealed_at = 0;
	// the frame header and the rest of the message of a refused origin
	std::string refusal_head;
	std::optional<beast::buffers_suffix<std::array<ba::const_buffer, 2>>>
		refusal_rest;
	std::optional<beast::websocket::stream<Stream>> ws;
	// true while the upgrade counts toward max_pending
	bool counted = true;
	// the origin is refused, and the refusal goes after the upgrade
	bool refused_origin = false;
	// true after an HTTP answer, while the server drops what still comes,
	// and during the refusal of an origin
	bool lingering = false;
	size_t drained = 0;
	std::array<char, 4096> drain_buf{};

	void uncount();
	void start();
	void on_read(error_code ec);
	void answer(http::status status, std::string_view text);
	bool write_answer_step(error_code& ec);
	bool seal_answer_piece(error_code& ec);
	bool write_refusal_step(error_code& ec);
	template <typename SealNext>
	bool write_sealed(tcp::socket& s, error_code& ec, SealNext seal_next);
	void on_answer_written(error_code ec);
	void on_refusal_written(error_code ec);
	void drain_after_close_notify();
	void drain();
	void end_linger() override;
	void upgrade();
	void send_refusal();
};

// The TLS handshake of one secure connection. It counts toward
// max_pending until the session or the websocket upgrade starts.
struct tls_accept : std::enable_shared_from_this<tls_accept> {
	tls_accept(line_server* s, tcp::socket so, const listen_address& a);
	~tls_accept();
	tls_accept(const tls_accept&) = delete;
	tls_accept& operator=(const tls_accept&) = delete;

	line_server* srv;
	listen_address address;
	peer_info peer;
	tls_stream stream;
	ba::steady_timer timer;
	bool counted = true;
	bool timed_out = false;

	void uncount();
	void start();
	void on_handshake(error_code ec);
};

struct tcp_listener {
	std::unique_ptr<tcp::acceptor> acceptor;
	listen_address address;
};

struct line_server {
	explicit line_server(const line_server_options& o);

	bool start();
	void run();
	void stop();
	void close_all();

	bool check_tls();
	bool make_tls_context();
	bool listen_tcp(const listen_address& a);
	bool listen_local(const listen_address& a);
	void accept_tcp(size_t i);
#ifndef _WIN32
	void accept_local(size_t i);
#else
	bool keep_pipe(ba::windows::stream_handle& pipe);
#endif
	void on_accept(conn_socket sock, peer_info peer);
	void retry_accept(std::function<void()> accept);
	size_t pending() const;
	bool full(line_transport_kind k) const;
	void open_session_log(server_connection& c);
	void start_idle_timer();
	void check_idle();

	void log_failure(diagnostics::report detail = {});
	void log_event(tref v, server_connection* c);
	void output(const std::string& line) const;
	void print_event(tref v);
	void print_debug(tref v, const std::string& session);
	void print_start();

	line_server_options opt;
	// one context for every secure address
	std::unique_ptr<ssl::context> tls;
	ba::io_context io;
	// one bound address for each entry of opt.listen, in its order
	std::vector<listen_address> bound;
	// tcp and websocket
	std::vector<tcp_listener> tcp_listeners;
#ifdef _WIN32
	std::vector<std::unique_ptr<pipe_listener>> pipes;
#else
	std::vector<std::unique_ptr<local::acceptor>> local_acceptors;
	std::vector<std::string> socket_files;
#endif
	ba::steady_timer idle_timer;
	ba::signal_set signals;
	std::map<std::string, std::shared_ptr<server_connection>> connections;
	fs::file_ostream server_log;
	bool log_ok = false;
	bool log_failure_reported = false;
	diagnostics::report report;
	bool stopping = false;
	// True while a tick is scheduled, so a new connection only arms it once.
	bool idle_tick_running = false;
	// websocket upgrades and TLS handshakes in flight
	size_t handshakes = 0;
	// The connections after a last message. A stop closes them at once.
	std::set<std::shared_ptr<server_connection>> lingering;
	std::set<std::shared_ptr<ws_upgrade_linger>> lingering_upgrades;
	bool linger_room() const {
		return lingering.size() + lingering_upgrades.size() < max_lingering;
	}

	// The failed logins of one transport kind.
	struct failure_window {
		std::deque<std::chrono::steady_clock::time_point> at;
		std::chrono::steady_clock::time_point wait_until{};
	};
	// by line_transport_kind
	std::array<failure_window, 3> failures;

	void count_failure(line_transport_kind k);
	bool refusing(line_transport_kind k) const;
};

std::mutex running_mutex;
std::atomic<line_server*> running{ nullptr };

server_connection::server_connection(line_server* s, conn_socket sock,
	peer_info peer)
	: srv(s), socket(std::move(sock)), write_timer(s->io)
{
	session.peer = std::move(peer);
	session.last_traffic = std::chrono::steady_clock::now();
}

void server_connection::start() {
	read_some();
}

void server_connection::read_some() {
	if (lines_stopped() || reading || in_input || input_kept()) return;
	reading = true;
	auto self = shared_from_this();
	std::visit([this, self](auto& s) {
		if constexpr (is_ws_v<decltype(s)>)
			async_read_message(s, ws_buf,
				[self](error_code ec) { self->on_ws_read(ec); });
		else s.async_read_some(ba::buffer(read_buf),
			[self](error_code ec, size_t n) { self->on_read(ec, n); });
	}, socket);
}

void server_connection::on_read(error_code ec, size_t n) {
	reading = false;
	// A TLS read in flight at the close ends at the close_notify, so the
	// drain goes on below TLS.
	if (closed && ec && lingering
			&& std::holds_alternative<tls_stream>(socket))
		return drain();
	if (closed) return on_drain(ec, n);
	if (srv->opt.eof_ends_line && input_ended(ec)) {
		// The last line waits for the end of the pause, as a line does.
		if (read_paused && !close_when_drained) {
			input_end_pending = true;
			return;
		}
		end_input();
		return;
	}
	if (ec) { close(); return; }
	const size_t used = feed(read_buf.data(), n);
	if (used != n && !closed && !close_when_drained)
		pending.assign(read_buf.data() + used, n - used);
	// The lines are answered and logged, so no JSON tref is left.
	jt::gc_if_grown();
	read_some();
}

// Gives the lines of @p data to the handler up to a pause. The result is
// the count of the used bytes.
size_t server_connection::feed(const char* data, size_t n) {
	if (lines_stopped()) return 0;
	in_input = true;
	const size_t used = feed_lines(line, dropping, srv->opt.max_line,
		data, n,
		[this](std::string& l) {
			// the split takes the newline, which raw_line_ends gives back
			if (srv->opt.raw_line_ends) l.push_back('\n');
			handle_line(l);
		},
		[this](std::string&) { handle_too_long(); },
		[this] { return lines_stopped(); });
	in_input = false;
	return used;
}

void server_connection::end_input() {
	if (!dropping && !line.empty()) {
		handle_line(line);
		line.clear();
		jt::gc_if_grown();
	}
	close_after_flush();
}

// Runs from the io loop after a pause ends, so the handler never gets a
// line inside its own pause_read call.
void server_connection::resume_input() {
	resume_posted = false;
	if (lines_stopped()) return;
	if (ws_message_pending) {
		ws_message_pending = false;
		handle_ws_message();
		read_some();
		return;
	}
	if (!pending.empty()) {
		// The handler can close the connection, which clears pending.
		std::string data = std::move(pending);
		const size_t at = pending_at;
		pending.clear();
		pending_at = 0;
		const size_t used = feed(data.data() + at, data.size() - at);
		if (at + used != data.size() && !closed && !close_when_drained) {
			pending = std::move(data);
			pending_at = at + used;
		}
		jt::gc_if_grown();
		if (!pending.empty() || lines_stopped()) return;
	}
	if (input_end_pending) {
		input_end_pending = false;
		end_input();
		return;
	}
	read_some();
}

bool server_connection::input_ended(const error_code& ec) const {
	if (ec == ba::error::eof) return true;
#ifdef _WIN32
	// A named pipe client that ends gives broken_pipe, not eof.
	return ec == ba::error::broken_pipe
		&& session.peer.kind == line_transport_kind::local_socket;
#else
	return false;
#endif
}

// One websocket message is one line. Beast refuses a message over
// read_message_max with a close frame, so the read reports an error.
void server_connection::on_ws_read(error_code ec) {
	reading = false;
	if (closed) return;
	if (ec) { close(); return; }
	// A pause that came while the read was in flight holds the message.
	if (read_paused && !close_when_drained) {
		ws_message_pending = true;
		return;
	}
	handle_ws_message();
	read_some();
}

void server_connection::handle_ws_message() {
	const bool text = std::visit([](auto& s) {
		if constexpr (is_ws_v<decltype(s)>) return s.got_text();
		else return true;
	}, socket);
	if (!text && !srv->opt.binary_as_text) {
		ws_buf.consume(ws_buf.size());
		refuse(diagnostics::code::invalid_argument,
			diagnostics::code_name(diagnostics::code::invalid_argument));
		return;
	}
	const auto data = ws_buf.data();
	line.assign(static_cast<const char*>(data.data()), data.size());
	in_input = true;
	handle_line(line);
	in_input = false;
	ws_buf.consume(ws_buf.size());
	line.clear();
	jt::gc_if_grown();
}

void server_connection::handle_line(std::string& l) {
	if (closed || close_when_drained) return;
	if (!srv->opt.raw_line_ends && !l.empty() && l.back() == '\r')
		l.pop_back();
	if (srv->opt.raw_lines) { handle_text(l); return; }
	if (l.empty()) return;
	session.last_traffic = std::chrono::steady_clock::now();
	if (!session.authenticated) { handle_first_line(l); return; }
	json_gc_pause pause;
	auto req = parse_line(l);
	if (!req.has_value()) {
		send_line(error_response(req.report()));
		return;
	}
	log_request(req.value());
	in_handler = true;
	session.handler->on_line(req.value(), sink);
	in_handler = false;
}

// A line that does not parse is logged as it came.
diagnostics::result<tref> server_connection::parse_line(std::string& l) {
	auto req = jt::get(std::string_view(l), srv->opt.read);
	if (!req.has_value() && session.authenticated)
		log_write(line_log::text("in", l));
	return req;
}

void server_connection::handle_text(std::string& l) {
	json_gc_pause pause;
	session.last_traffic = std::chrono::steady_clock::now();
	if (logs_lines()) log_write(line_log::text("in", l));
	in_handler = true;
	session.handler->on_text(l, sink);
	in_handler = false;
}

void server_connection::handle_first_line(std::string& l) {
	json_gc_pause pause;
	auto req = parse_line(l);
	if (!req.has_value()) {
		send_line(error_response(req.report()));
		close_after_flush();
		return;
	}
	const auto& opt = srv->opt;
	const tref first = req.value();
	const bool login = opt.authenticate || opt.authenticate_challenge;
	// A connection opened before the limit was reached must not guess.
	if (login && srv->refusing(session.peer.kind)) {
		srv->log_event(login_event("login-wait", session.peer.kind,
			session.id), nullptr);
		refuse(diagnostics::code::out_of_range,
			parser_strings::messages::net_login_wait);
		return;
	}
	if (login && !accepts(first)) {
		srv->count_failure(session.peer.kind);
		srv->log_event(login_event("login-refused", session.peer.kind,
			session.id), nullptr);
		refuse(diagnostics::code::invalid_argument,
			parser_strings::messages::net_login_refused);
		return;
	}
	if (!start_session()) return;
	log_request(first);
	log_session_event("new");
	in_handler = true;
	session.handler->on_open(first, sink);
	in_handler = false;
}

// The nonce leaves the connection before the check, so it gets one try.
bool server_connection::accepts(tref first) {
	const auto& opt = srv->opt;
	if (opt.authenticate) return opt.authenticate(first, session.peer);
	const std::string nonce = std::exchange(challenge, {});
	return !nonce.empty()
		&& opt.authenticate_challenge(first, session.peer, nonce);
}

// False refuses the connection.
bool server_connection::start_session() {
	session.authenticated = true;
	session.handler = srv->opt.make_handler(session);
	if (!session.handler) {
		session.authenticated = false;
		refuse(diagnostics::code::runtime_error,
			parser_strings::messages::session_start_failed);
		return false;
	}
	srv->open_session_log(*this);
	return true;
}

void server_connection::handle_too_long() {
	if (closed || close_when_drained) return;
	json_gc_pause pause;
	if (session.authenticated) {
		if (srv->opt.handler_logs) {
			// The handler owns the session log, so it gets the event.
			tref ev = line_log::session_event("line-too-long", session.id);
			srv->log_event(ev, nullptr);
			session.handler->on_server_event(ev);
		} else log_session_event("line-too-long");
	}
	bool answered = false;
	if (session.handler) {
		in_handler = true;
		answered = session.handler->on_line_too_long(sink);
		in_handler = false;
	}
	if (!answered) {
		diagnostics::report rep;
		rep.error(diagnostics::code::out_of_range,
			parser_strings::messages::line_too_long);
		send_line(error_response(rep));
	}
	if (srv->opt.when_too_long == oversize_policy::reply_and_close)
		close_after_flush();
}

void server_connection::refuse(diagnostics::code c, std::string_view msg,
	std::initializer_list<diagnostics::attr_in> attrs)
{
	diagnostics::report rep;
	rep.error(c, msg, attrs);
	refuse(std::move(rep));
}

void server_connection::refuse(diagnostics::report rep) {
	json_gc_pause pause;
	send_line(error_response(rep));
	close_after_flush();
}

void server_connection::send(std::string text) {
	if (closed) return;
	out_bytes += text.size();
	out.push_back(std::move(text));
	if (out.size() == 1) {
		arm_write_timer();
		write_next();
	}
	update_read_state();
}

void server_connection::send_line(tref v) {
	send_text(jt::get(v).to_str());
}

void server_connection::send_text(std::string text) {
	json_gc_pause pause;
	session.last_traffic = std::chrono::steady_clock::now();
	if (session.authenticated) log_write(line_log::text("out", text));
	text += srv->opt.reply_line_end.of(session.peer.kind);
	send(std::move(text));
}

void server_connection::write_next() {
	if (closed || out.empty()) return;
	auto self = shared_from_this();
	auto on_written = [self](error_code ec, size_t) {
		if (ec) { self->close(); return; }
		self->out_bytes -= self->out.front().size();
		self->out.pop_front();
		self->finish_graceful_close();
		if (self->closed) return;
		self->update_read_state();
		// The write made progress, so the deadline starts again.
		self->arm_write_timer();
		self->write_next();
	};
	std::visit([this, &on_written](auto& s) {
		if constexpr (is_ws_v<decltype(s)>)
			s.async_write(ba::buffer(out.front()), std::move(on_written));
		else ba::async_write(s, ba::buffer(out.front()),
			std::move(on_written));
	}, socket);
}

void server_connection::close_after_flush() {
	if (closed) return;
	close_when_drained = true;
	finish_graceful_close();
}

void server_connection::finish_graceful_close() {
	if (closed || !close_when_drained || !out.empty() || sink.holds) return;
	// on_close must not run while the handler still runs.
	if (in_handler)
		ba::post(srv->io, [self = shared_from_this()] {
			self->finish_graceful_close();
		});
	else close();
}

// A connection that makes no write progress for the deadline is closed,
// so a stalled client cannot hold a queued answer open forever.
void server_connection::arm_write_timer() {
	if (closed) return;
	// The deadline holds only while output waits, so an idle client stays.
	if (out.empty()) { write_timer.cancel(); return; }
	if (srv->opt.write_timeout_seconds == 0) return;
	write_timer.expires_after(
		std::chrono::seconds(srv->opt.write_timeout_seconds));
	auto self = shared_from_this();
	write_timer.async_wait([self](error_code ec) {
		if (ec) return;
		self->close();
	});
}

// Read from a client only while its output has room.
void server_connection::update_read_state() {
	if (closed || close_when_drained) return;
	if (out_bytes >= srv->opt.max_output_bytes || handler_paused) {
		read_paused = true;
		return;
	}
	if (!read_paused) return;
	read_paused = false;
	if (!input_kept()) { read_some(); return; }
	if (resume_posted) return;
	resume_posted = true;
	ba::post(srv->io, [self = shared_from_this()] { self->resume_input(); });
}

void server_connection::close() {
	if (closed) return;
	closed = true;
	line.clear();
	pending.clear();
	pending_at = 0;
	// Some Boost versions have no cancel(ec), and a timer cancel reports no error.
	write_timer.cancel();
	std::visit([this](auto& s) {
		error_code ec;
		using socket_t = std::decay_t<decltype(s)>;
		if constexpr (is_ws_v<socket_t>) {
			auto& lowest = beast::get_lowest_layer(s);
			// The close frame needs the io loop, which is gone at a stop.
			// Beast takes no close while a write waits, so then the
			// socket closes, which cancels the write.
			if (s.is_open() && !srv->stopping && out.empty()) {
				s.async_close(beast::websocket::close_code::normal,
					[self = shared_from_this()](error_code) {
						close_lowest(self->socket);
					});
				return;
			}
			lowest.close(ec);
		} else if constexpr (is_tls_v<socket_t>) {
			if (close_when_drained && !srv->stopping
					&& srv->linger_room()) {
				// The end of the TCP writes goes after the close_notify, so
				// the client reads the answer whole.
				send_close_notify(s, [self = shared_from_this()](error_code ec) {
					if (!self->lingering) return;
					if (ec) return self->end_linger();
					beast::get_lowest_layer(std::get<tls_stream>(self->socket))
						.shutdown(tcp::socket::shutdown_send, ec);
				});
				lingering = true;
				return;
			}
			beast::get_lowest_layer(s).close(ec);
		} else {
#ifdef _WIN32
			if constexpr (std::is_same_v<socket_t,
					ba::windows::stream_handle>) {
				// A disconnect drops the answer that the client did not read,
				// so the pipe waits for the end of the client first.
				if (close_when_drained && !srv->stopping
						&& srv->linger_room()) {
					lingering = true;
					return;
				}
				if (srv->keep_pipe(s)) return;
			}
#endif
			if constexpr (requires {
					s.shutdown(socket_t::shutdown_both, ec); }) {
				if (close_when_drained && !srv->stopping
						&& srv->linger_room()) {
					s.shutdown(socket_t::shutdown_send, ec);
					if (!ec) { lingering = true; return; }
				}
				s.shutdown(socket_t::shutdown_both, ec);
			}
			s.close(ec);
		}
	}, socket);
	if (session.handler) {
		json_gc_pause pause;
		session.handler->on_close();
		log_session_event("detach");
	}
	log.close();
	// the map can hold the last reference
	auto keep = shared_from_this();
	srv->connections.erase(session.id);
	if (lingering) start_linger();
}

void server_connection::start_linger() {
	auto self = shared_from_this();
	srv->lingering.insert(self);
#ifdef _WIN32
	const auto wait = line_server_linger_wait(linger_time);
#else
	const std::chrono::milliseconds wait = linger_time;
#endif
	write_timer.expires_after(wait);
	write_timer.async_wait([self](error_code ec) {
		if (!ec) self->end_linger();
	});
	// A read in flight goes on as the drain, see on_read. Else the post
	// waits for feed_lines, which can still read from read_buf.
	if (!reading) ba::post(srv->io, [self] {
		if (self->lingering) self->drain();
	});
}

void server_connection::drain() {
	auto self = shared_from_this();
	std::visit([this, self](auto& s) {
		using socket_t = std::decay_t<decltype(s)>;
		// TLS reads end at the own close_notify, so the drain reads below TLS.
		if constexpr (is_tls_v<socket_t>)
			beast::get_lowest_layer(s).async_read_some(ba::buffer(read_buf),
				[self](error_code ec, size_t n) { self->on_drain(ec, n); });
		else if constexpr (!is_ws_v<socket_t>)
			s.async_read_some(ba::buffer(read_buf),
				[self](error_code ec, size_t n) { self->on_read(ec, n); });
	}, socket);
}

void server_connection::on_drain(error_code ec, size_t n) {
	if (!lingering) return;
	drained += n;
	if (ec || drained >= linger_bytes || srv->stopping) return end_linger();
	drain();
}

void server_connection::end_linger() {
	if (!lingering) return;
	lingering = false;
	write_timer.cancel();
	std::visit([&](auto& s) {
		using socket_t = std::decay_t<decltype(s)>;
		if constexpr (!is_ws_v<socket_t>) {
#ifdef _WIN32
			if constexpr (std::is_same_v<socket_t,
					ba::windows::stream_handle>)
				if (srv->keep_pipe(s)) return;
#endif
			error_code ec;
			beast::get_lowest_layer(s).close(ec);
		}
	}, socket);
	srv->lingering.erase(shared_from_this());
}

void connection_sink::write(tref reply) { c.send_line(reply); }

void connection_sink::write(std::string line) {
	c.send_text(std::move(line));
}

void connection_sink::close() { c.close_after_flush(); }

void connection_sink::hold() { ++holds; }

void connection_sink::release() {
	assert(holds != 0);
	if (holds == 0) return;
	--holds;
	c.finish_graceful_close();
}

void connection_sink::pause_read(bool paused) {
	c.handler_paused = paused;
	c.update_read_state();
}

void connection_sink::log(tref event) {
	c.srv->log_event(event, &c);
}

void server_connection::log_session_event(std::string_view event) {
	if (srv->opt.handler_logs) return;
	json_gc_pause pause;
	srv->log_event(line_log::session_event(event, session.id), this);
}

bool server_connection::logs_lines() const {
	return srv->opt.log_lines && !srv->opt.handler_logs;
}

void server_connection::log_request(tref request) {
	if (logs_lines()) log_write(line_log::text("in", jt::get(request).to_str()));
}

void server_connection::log_write(tref v) {
	// The copy runs also with no log folder, so it comes before the check.
	if (!logs_lines()) return;
	if (srv->opt.debug_sessions) srv->print_debug(v, session.id);
	log_store(v);
}

void server_connection::log_store(tref v) {
	if (!log_ok) return;
	if (!line_log::append(log, v)) {
		log_ok = false;
		srv->log_failure();
	}
}

line_server::line_server(const line_server_options& o)
	: opt(o), io(), idle_timer(io), signals(io)
{
	if (opt.max_sessions == 0) opt.max_sessions = 1;
	if (opt.log_dir.empty()) return;
	// A log line holds private request data, so the folder and the logs
	// are readable by the owner only.
	auto dirs = fs::create_private_dirs(fs::to_path(opt.log_dir));
	if (!dirs.has_value()) {
		log_failure(std::move(dirs).report());
		return;
	}
	auto opened = fs::open_private_append(
		fs::to_path(opt.log_dir + "/server.log"));
	if (!opened.has_value()) {
		log_failure(std::move(opened).report());
		return;
	}
	server_log = std::move(opened).value();
	log_ok = true;
}

void line_server::log_failure(diagnostics::report detail) {
	if (log_failure_reported) return;
	log_failure_reported = true;
	if (detail.has_error()) {
		report.append(std::move(detail));
		return;
	}
	report.error(diagnostics::code::io_error,
		parser_strings::messages::log_write_failed);
}

void line_server::log_event(tref v, server_connection* c) {
	if (log_ok && !line_log::append(server_log, v)) {
		log_ok = false;
		log_failure();
	}
	if (c) c->log_store(v);
	print_event(v);
}

// The start of a text line about a session, shared by events and the
// session log copy, so both sort and read alike.
std::string session_prefix(tref v, const std::string& session) {
	return field_text(v, "t") + " session " + session + ' ';
}

void line_server::output(const std::string& line) const {
	if (opt.on_output) opt.on_output(line);
}

void line_server::print_event(tref v) {
	if (opt.json) { output(jt::get(v).to_str()); return; }
	const std::string session = field_text(v, "session");
	std::string l = session.empty() ? field_text(v, "t") + ' '
		: session_prefix(v, session);
	l += field_text(v, "event");
	if (const std::string kind = field_text(v, "kind"); !kind.empty())
		l += ' ' + kind;
	for (std::string_view key : { "exit", "count" })
		if (tref f = jt::get(v).find(key); f && jt::get(f).is_number())
			l += ' ' + std::to_string(static_cast<long long>(
				jt::get(f).get_number()));
	output(l);
}

void line_server::print_debug(tref v, const std::string& session) {
	if (opt.json) {
		output(jt::get(jt::set_member(v, "session",
			jt::build_string(session))).to_str());
		return;
	}
	std::string dir = field_text(v, "dir");
	// "in" pads to the width of "out", so the payloads line up.
	if (dir.size() < 3) dir.resize(3, ' ');
	output(session_prefix(v, session) + dir + ' ' + field_text(v, "line"));
}

void line_server::print_start() {
	if (opt.json) {
		json_gc_pause pause;
		for (const auto& a : bound) {
			trefs m{ jt::build_pair("kind",
				jt::build_string(kind_name(a.kind))) };
			if (a.kind == line_transport_kind::local_socket)
				m.push_back(jt::build_pair("path",
					jt::build_string(a.path)));
			else {
				// The default host stays out, so the default line keeps its form.
				if (a.host != listen_address{}.host)
					m.push_back(jt::build_pair("host",
						jt::build_string(a.host)));
				m.push_back(jt::build_pair("port", jt::build_number(
					static_cast<double>(a.port))));
			}
			if (a.kind == line_transport_kind::websocket)
				m.push_back(jt::build_pair("path",
					jt::build_string(a.ws_path)));
			if (a.secure)
				m.push_back(jt::build_pair("secure", jt::_true()));
			output(jt::get(jt::build_object({
				jt::build_pair("listening", jt::build_object(m)) }))
				.to_str());
		}
		return;
	}
	const std::string t = line_log::timestamp();
	for (const auto& a : bound) {
		const bool v6 = a.host.find(':') != std::string::npos;
		const std::string host_port = (v6 ? '[' + a.host + ']' : a.host)
			+ ':' + std::to_string(a.port);
		if (a.kind == line_transport_kind::local_socket)
			output(t + " listening on " + a.path);
		else if (a.kind == line_transport_kind::websocket)
			output(t + " listening on " + (a.secure ? "wss://" : "ws://")
				+ host_port + a.ws_path + (a.secure ? " with TLS" : ""));
		else output(t + " listening on " + host_port
			+ (a.secure ? " with TLS" : ""));
	}
	output(log_ok ? t + " logs in " + opt.log_dir : t + " logs off");
}

void line_server::open_session_log(server_connection& c) {
	if (opt.log_dir.empty() || opt.handler_logs) return;
	auto opened = line_log::open_session(opt.log_dir, c.session.id);
	c.log_ok = opened.has_value();
	if (c.log_ok) c.log = std::move(opened).value();
	else log_failure(std::move(opened).report());
}

// False with the errors of the secure addresses in the report.
bool line_server::check_tls() {
	bool secure = false;
	for (const auto& a : opt.listen) {
		if (!a.secure) continue;
		secure = true;
		if (a.kind == line_transport_kind::local_socket)
			report.error(diagnostics::code::invalid_argument,
				parser_strings::messages::net_tls_needs_tcp,
				{ { parser_strings::label::path, a.path } });
	}
	if (secure && (opt.tls_cert_file.empty() || opt.tls_key_file.empty()))
		report.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_tls_needs_certificate);
	if (report.has_error()) return false;
	return !secure || make_tls_context();
}

// TLS 1.2 is the oldest version, as for the client.
bool line_server::make_tls_context() {
	using parser_strings::label;
	using msg = parser_strings::messages;
	auto failed = [this](std::string_view m, const std::string& path,
		std::string reason)
	{
		// the queue keeps more errors of the same load
		ERR_clear_error();
		report.error(diagnostics::code::io_error, m,
			{ { label::path, path }, { label::reason, std::move(reason) } });
		return false;
	};
	for (const std::string* f : { &opt.tls_cert_file, &opt.tls_key_file })
		if (!fs::exists(fs::to_path(*f))) {
			report.error(diagnostics::code::io_error, msg::cannot_open_file,
				{ { label::path, *f } });
			return false;
		}
	tls = std::make_unique<ssl::context>(ssl::context::tls_server);
	SSL_CTX* native = tls->native_handle();
	SSL_CTX_set_min_proto_version(native, TLS1_2_VERSION);
	error_code ec;
	tls->use_certificate_chain_file(opt.tls_cert_file, ec);
	if (ec) return failed(msg::net_tls_bad_certificate, opt.tls_cert_file,
		ec.message());
	tls->use_private_key_file(opt.tls_key_file, ssl::context::pem, ec);
	// The TLS library checks the key against the certificate while it loads
	// it, so no later check is needed. A reason code is unique in its library.
	const auto code = static_cast<unsigned int>(ec.value());
	if (ec && ec.category() == ba::error::get_ssl_category()
			&& ERR_GET_LIB(code) == ERR_LIB_X509
			&& ERR_GET_REASON(code) == X509_R_KEY_VALUES_MISMATCH)
		return failed(msg::net_tls_key_mismatch, opt.tls_key_file,
			ec.message());
	if (ec) return failed(msg::net_tls_bad_key, opt.tls_key_file,
		ec.message());
	return true;
}

bool line_server::listen_tcp(const listen_address& a) {
	error_code ec;
	tcp::endpoint ep(ba::ip::make_address(a.host, ec), a.port);
	if (ec) {
		report.error(diagnostics::code::invalid_argument,
			parser_strings::messages::bad_address,
			{ { parser_strings::label::value, a.host } });
		return false;
	}
	auto acc = std::make_unique<tcp::acceptor>(io);
	acc->open(ep.protocol(), ec);
	if (ec) {
		report.error(diagnostics::code::io_error,
			parser_strings::messages::bind_failed);
		return false;
	}
#ifdef _WIN32
	// Without it a second process can bind the same port and take clients.
	using exclusive_address = ba::detail::socket_option::boolean<
		SOL_SOCKET, SO_EXCLUSIVEADDRUSE>;
	acc->set_option(exclusive_address(true), ec);
	if (ec) {
		report.error(diagnostics::code::io_error,
			parser_strings::messages::bind_failed);
		return false;
	}
#else
	// On Windows this option lets a second server take a busy port.
	acc->set_option(ba::socket_base::reuse_address(true), ec);
#endif
	acc->bind(ep, ec);
	if (ec == ba::error::address_in_use) {
		report.error(diagnostics::code::io_error,
			parser_strings::messages::port_in_use,
			{ { parser_strings::label::port, size_t{ a.port } } });
		return false;
	}
	if (ec) {
		report.error(diagnostics::code::io_error,
			parser_strings::messages::bind_failed);
		return false;
	}
	acc->listen(ba::socket_base::max_listen_connections, ec);
	if (ec) {
		report.error(diagnostics::code::io_error,
			parser_strings::messages::listen_failed);
		return false;
	}
	auto lep = acc->local_endpoint(ec);
	if (ec) {
		report.error(diagnostics::code::io_error,
			parser_strings::messages::listen_failed);
		return false;
	}
	listen_address b = a;
	b.port = lep.port();
	bound.push_back(b);
	tcp_listeners.push_back({ std::move(acc), std::move(b) });
	return true;
}

#ifndef _WIN32
bool line_server::listen_local(const listen_address& a) {
	const std::string& path = a.path;
	auto failed = [this, &path](std::string_view msg) {
		report.error(diagnostics::code::io_error, msg,
			{ { parser_strings::label::path, path } });
		return false;
	};
	if (!local_socket_path_fits(path))
		return failed(parser_strings::messages::net_path_too_long);
	std::error_code fec;
	const auto st = std::filesystem::symlink_status(path, fec);
	if (std::filesystem::exists(st)) {
		if (!std::filesystem::is_socket(st))
			return failed(parser_strings::messages::net_bind_failed);
		// A socket file that no process answers is left by a stopped
		// server, so it goes. A live server keeps it.
		local::socket probe(io);
		error_code ec;
		probe.connect(local::endpoint(path), ec);
		if (ec != ba::error::connection_refused)
			return failed(parser_strings::messages::net_bind_failed);
		std::filesystem::remove(path, fec);
	}
	auto acc = std::make_unique<local::acceptor>(io);
	error_code ec;
	acc->open(local::endpoint(path).protocol(), ec);
	if (!ec) acc->bind(local::endpoint(path), ec);
	if (ec) return failed(parser_strings::messages::net_bind_failed);
	socket_files.push_back(path);
	if (::chmod(path.c_str(), S_IRUSR | S_IWUSR) != 0)
		return failed(parser_strings::messages::net_bind_failed);
	acc->listen(ba::socket_base::max_listen_connections, ec);
	if (ec) return failed(parser_strings::messages::net_bind_failed);
	bound.push_back(a);
	local_acceptors.push_back(std::move(acc));
	return true;
}
#else
bool line_server::listen_local(const listen_address& a) {
	const std::string& path = a.path;
	auto failed = [this, &path](std::string_view msg) {
		report.error(diagnostics::code::io_error, msg,
			{ { parser_strings::label::path, path } });
		return false;
	};
	if (!local_socket_path_fits(path))
		return failed(parser_strings::messages::net_path_too_long);
	if (!is_local_pipe_name(path)) {
		report.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_pipe_name_form,
			{ { parser_strings::label::path, path } });
		return false;
	}
	const int size = ::MultiByteToWideChar(CP_UTF8, 0, path.data(),
		static_cast<int>(path.size()), nullptr, 0);
	if (size == 0) return failed(parser_strings::messages::net_bind_failed);
	std::wstring name(static_cast<size_t>(size), L'\0');
	::MultiByteToWideChar(CP_UTF8, 0, path.data(),
		static_cast<int>(path.size()), name.data(), size);
	auto p = std::make_unique<pipe_listener>(this, std::move(name), path);
	if (!p->security.descriptor() || !token_user_sid(p->own_user))
		return failed(parser_strings::messages::net_bind_failed);
	if (!p->accept_next()) {
		if (p->refusal_message.empty())
			return failed(parser_strings::messages::net_bind_failed);
		p->retry_after_failure();
	}
	bound.push_back(a);
	pipes.push_back(std::move(p));
	return true;
}

bool pipe_listener::accept_next() {
	refusal_message = {};
	if (line_server_pipe_create_fails()) return false;
	SECURITY_ATTRIBUTES sa{ sizeof(SECURITY_ATTRIBUTES),
		security.descriptor(), FALSE };
	// The first instance refuses a name that another process holds.
	const DWORD open_mode = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED
		| (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
	HANDLE h = ::CreateNamedPipeW(name.c_str(), open_mode,
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT
			| PIPE_REJECT_REMOTE_CLIENTS,
		PIPE_UNLIMITED_INSTANCES, 65536, 65536, 0, &sa);
	if (h == INVALID_HANDLE_VALUE) return false;
	// A later instance joins a pipe that another user can make in the retry
	// wait. Only our own pipes have our user as owner.
	bool read_failed = false;
	if (!object_owner_is(h, token_user_sid(own_user), &read_failed)) {
		::CloseHandle(h);
		refusal_message = read_failed
			? parser_strings::messages::net_pipe_owner_unknown
			: parser_strings::messages::net_pipe_owner_refused;
		return false;
	}
	refusal_reported = false;
	first = false;
	listen_on(std::make_shared<ba::windows::stream_handle>(srv->io, h));
	return true;
}

void pipe_listener::listen_on(
	std::shared_ptr<ba::windows::stream_handle> pipe)
{
	pending = pipe;
	ba::windows::overlapped_ptr op(srv->io,
		[this, pipe](error_code ec, size_t) {
			if (srv->stopping) return;
			// A failed accept keeps its pipe, so the name stays held. A
			// client that left at once is no fault, and each other error
			// waits, so a repeated error does not spin the io loop.
			if (ec && ::DisconnectNamedPipe(pipe->native_handle())) {
				if (ec.value() == ERROR_NO_DATA) listen_on(pipe);
				else srv->retry_accept([this, pipe] { listen_on(pipe); });
				return;
			}
			if (pending == pipe) pending.reset();
			// Keep the name alive if the accepted session closes immediately.
			accept_or_retry();
			if (ec) return;
			session_pipes.insert(pipe->native_handle());
			srv->on_accept(conn_socket(std::move(*pipe)),
				peer_info{ line_transport_kind::local_socket, {}, {} });
		});
	const BOOL ok = ::ConnectNamedPipe(pipe->native_handle(), op.get());
	const DWORD err = ::GetLastError();
	if (!ok && err != ERROR_IO_PENDING) {
		// a client that connected between the create and the call
		if (err == ERROR_PIPE_CONNECTED) op.complete(error_code(), 0);
		else op.complete(error_code(static_cast<int>(err),
			ba::error::get_system_category()), 0);
	} else op.release();
}

void pipe_listener::accept_or_retry() {
	// A reused pipe listens already, and its accept makes the next pipe.
	if (pending) return;
	if (accept_next()) return;
	retry_after_failure();
}

// The pipe keeps its owner, so it needs no new owner check.
bool pipe_listener::reuse(ba::windows::stream_handle& pipe) {
	if (session_pipes.erase(pipe.native_handle()) == 0 || pending)
		return false;
	error_code ec;
	pipe.cancel(ec);
	if (!::DisconnectNamedPipe(pipe.native_handle())) return false;
	listen_on(std::make_shared<ba::windows::stream_handle>(std::move(pipe)));
	return true;
}

bool line_server::keep_pipe(ba::windows::stream_handle& pipe) {
	if (stopping || !pipe.is_open()) return false;
	for (auto& p : pipes)
		if (p->reuse(pipe)) return true;
	return false;
}

void pipe_listener::retry_after_failure() {
	if (!refusal_message.empty() && !refusal_reported) {
		srv->report.error(diagnostics::code::io_error,
			refusal_message,
			{ { parser_strings::label::path, path } });
		refusal_reported = true;
	}
	srv->retry_accept([this] { accept_or_retry(); });
}
#endif

void line_server::retry_accept(std::function<void()> accept) {
	auto t = std::make_shared<ba::steady_timer>(io,
		std::chrono::milliseconds(opt.accept_retry_ms));
	t->async_wait([this, t, accept = std::move(accept)](error_code ec) {
		if (!ec && !stopping) accept();
	});
}

size_t line_server::pending() const {
	size_t n = handshakes;
	for (const auto& kv : connections)
		if (!kv.second->session.authenticated) ++n;
	return n;
}

// True when a new connection of the kind @p k is over a session limit.
bool line_server::full(line_transport_kind k) const {
	if (connections.size() >= opt.max_sessions) return true;
	const auto limit = opt.max_sessions_by_kind.of(k);
	if (!limit) return false;
	return static_cast<size_t>(std::count_if(connections.begin(),
		connections.end(), [k](const auto& kv) {
			return kv.second->session.peer.kind == k; })) >= *limit;
}

void line_server::accept_tcp(size_t i) {
	tcp_listeners[i].acceptor->async_accept(
		[this, i](error_code ec, tcp::socket s) {
			if (stopping) return;
			if (ec) {
				retry_accept([this, i] { accept_tcp(i); });
				return;
			}
			const listen_address& a = tcp_listeners[i].address;
			if (a.secure) {
				// A client with no handshake cannot read a TLS answer. A
				// handshake costs a private key step, so a login wait
				// closes before it too.
				const bool waits = refusing(a.kind);
				if (waits) {
					json_gc_pause pause;
					log_event(login_event("login-wait", a.kind, ""), nullptr);
				}
				if (waits || pending() >= opt.max_pending) {
					// No answer to drain, so it takes no refusal place.
					error_code e;
					s.close(e);
				} else std::make_shared<tls_accept>(this, std::move(s), a)
					->start();
			} else if (a.kind == line_transport_kind::websocket) {
				std::make_shared<ws_upgrade<tcp::socket>>(this,
					std::move(s), a)->start();
			} else {
				peer_info peer = tcp_peer(line_transport_kind::tcp, s);
				on_accept(conn_socket(std::move(s)), std::move(peer));
			}
			accept_tcp(i);
		});
}

template <typename Stream>
ws_upgrade<Stream>::ws_upgrade(line_server* s, Stream so,
	const listen_address& a)
	: srv(s), sock(std::move(so)), ws_path(a.ws_path),
	peer(tcp_peer(line_transport_kind::websocket,
		beast::get_lowest_layer(sock))), timer(s->io)
{
	peer.secure = std::is_same_v<Stream, tls_stream>;
	++srv->handshakes;
}

template <typename Stream>
ws_upgrade<Stream>::~ws_upgrade() { uncount(); }

template <typename Stream>
void ws_upgrade<Stream>::uncount() {
	if (!counted) return;
	counted = false;
	--srv->handshakes;
}

template <typename Stream>
void ws_upgrade<Stream>::start() {
	// close_silent refuses a full server before the upgrade.
	if (srv->pending() > srv->opt.max_pending
			|| (srv->opt.when_full == full_policy::close_silent
				&& srv->full(line_transport_kind::websocket)))
		return answer(http::status::service_unavailable,
			srv->opt.busy_message);
	auto self = this->shared_from_this();
	timer.expires_after(std::chrono::seconds(
		srv->opt.upgrade_timeout_seconds));
	timer.async_wait([self](error_code ec) {
		if (ec) return;
		error_code e;
		beast::get_lowest_layer(self->sock).close(e);
	});
	http::async_read(sock, buf, req, [self](error_code ec, size_t) {
		self->on_read(ec);
	});
}

template <typename Stream>
void ws_upgrade<Stream>::on_read(error_code ec) {
	if (srv->stopping) return;
	if (ec) {
		timer.cancel();
		error_code e;
		beast::get_lowest_layer(sock).close(e);
		return;
	}
	// A client that is no browser sends no Origin, so it passes.
	if (auto it = req.find(http::field::origin); it != req.end()) {
		peer.origin.assign(it->value().data(), it->value().size());
		const auto& o = srv->opt;
		refused_origin = o.accept_origin ? !o.accept_origin(peer.origin)
			: std::find(o.allowed_origins.begin(), o.allowed_origins.end(),
				peer.origin) == o.allowed_origins.end();
		if (refused_origin && !o.origin_refusal_message)
			return answer(http::status::forbidden,
				parser_strings::messages::net_origin_refused);
	}
	if (std::string_view(req.target().data(), req.target().size())
			!= ws_path)
		return answer(http::status::not_found,
			diagnostics::code_name(diagnostics::code::not_found));
	if (!beast::websocket::is_upgrade(req))
		return answer(http::status::bad_request,
			diagnostics::code_name(diagnostics::code::invalid_argument));
	upgrade();
}

// A pending overlapped send that the close cancels resets the connection on
// Windows, and the client loses the part that it did not read. So the steps
// go to the socket buffer, and the loop waits for room with no send pending.
template <typename Step, typename Done>
void write_without_pending_send(tcp::socket& s, Step step, Done done) {
	for (;;) {
		error_code ec;
		const bool finished = step(ec);
		if (ec == ba::error::would_block || ec == ba::error::try_again) {
			s.async_wait(tcp::socket::wait_write,
				[&s, step, done](error_code w) mutable {
					if (w) return done(w);
					write_without_pending_send(s, std::move(step),
						std::move(done));
				});
			return;
		}
		if (ec || finished) return done(ec);
	}
}

// The header of one final, unmasked text frame, as a server sends it.
std::string text_frame_header(uint64_t size) {
	std::string head{ '\x81' };
	int length_bytes = 0;
	if (size < 126) head += static_cast<char>(size);
	else if (size <= 0xffff) head += '\x7e', length_bytes = 2;
	else head += '\x7f', length_bytes = 8;
	for (int i = length_bytes - 1; i >= 0; --i)
		head += static_cast<char>((size >> (8 * i)) & 0xff);
	return head;
}

template <typename Stream>
void ws_upgrade<Stream>::answer(http::status status, std::string_view text) {
	res.version(req.version());
	res.result(status);
	res.set(http::field::content_type, "text/plain; charset=utf-8");
	res.keep_alive(false);
	res.body() = std::string(text) + "\n";
	res.prepare_payload();
	// A refused client holds no pending slot, so the time limit of the
	// drain also bounds a write that the client does not read.
	uncount();
	auto self = this->shared_from_this();
	timer.expires_after(linger_time);
	timer.async_wait([self](error_code ec) {
		if (ec) return;
		error_code e;
		beast::get_lowest_layer(self->sock).close(e);
	});
	// One write of the whole answer gives it all to the Windows kernel, which
	// then sends it after the close. Small steps let the close cut it.
	res_writer.emplace(res);
	res_writer->limit(answer_write_step);
	error_code e;
	beast::get_lowest_layer(sock).non_blocking(true, e);
	if (e) return on_answer_written(e);
	write_without_pending_send(beast::get_lowest_layer(sock),
		[self](error_code& ec) { return self->write_answer_step(ec); },
		[self](error_code ec) { self->on_answer_written(ec); });
}

// One step of the answer. Gives true when the whole answer is written.
template <typename Stream>
bool ws_upgrade<Stream>::write_answer_step(error_code& ec) {
	if constexpr (is_tls_v<Stream>)
		return write_sealed(beast::get_lowest_layer(sock), ec,
			[this](error_code& e) { return seal_answer_piece(e); });
	else {
		if (res_writer->is_done()) return true;
		http::write_some(sock, *res_writer, ec);
		return false;
	}
}

// Puts @p plain through the TLS engine of @p s and appends its records to
// @p sealed. The SSL object writes to a memory BIO for the call, because the
// sync write of Asio drops the records that a non-blocking socket refuses.
void seal(tls_stream& s, ba::const_buffer plain, std::string& sealed,
	error_code& ec)
{
	if (plain.size() == 0) return;
	SSL* ssl = s.native_handle();
	BIO* engine_bio = SSL_get_wbio(ssl);
	// Records of the engine that still wait would go after the new ones.
	if (BIO_wpending(engine_bio) != 0) {
		ec = boost::system::errc::make_error_code(
			boost::system::errc::protocol_error);
		return;
	}
	BIO* memory = BIO_new(BIO_s_mem());
	if (memory == nullptr) {
		ec = boost::system::errc::make_error_code(
			boost::system::errc::not_enough_memory);
		return;
	}
	BIO_up_ref(engine_bio);
	SSL_set0_wbio(ssl, memory);
	// Asio sets SSL_MODE_ENABLE_PARTIAL_WRITE, so one call can write one
	// record only.
	const auto* data = static_cast<const char*>(plain.data());
	size_t written = 0;
	int n = 1;
	while (written < plain.size() && n > 0) {
		n = SSL_write(ssl, data + written,
			static_cast<int>(plain.size() - written));
		if (n > 0) written += static_cast<size_t>(n);
	}
	if (written == plain.size()) {
		char* records = nullptr;
		const long size = BIO_get_mem_data(memory, &records);
		sealed.append(records, static_cast<size_t>(size));
	} else {
		ERR_clear_error();
		ec = boost::system::errc::make_error_code(
			boost::system::errc::protocol_error);
	}
	// gives the reference of BIO_up_ref back and frees the memory BIO
	SSL_set0_wbio(ssl, engine_bio);
}

// The next piece of the answer, at most answer_write_step bytes, as records.
template <typename Stream>
bool ws_upgrade<Stream>::seal_answer_piece(error_code& ec) {
	auto& w = *res_writer;
	if (w.is_done()) return false;
	w.next(ec, [&](error_code& e, const auto& plain) {
		size_t taken = 0;
		for (auto b : beast::buffers_range_ref(plain)) {
			seal(sock, b, sealed, e);
			if (e) return;
			taken += b.size();
		}
		w.consume(taken);
	});
	return true;
}

// One step over TLS: the socket gets only the records of the TLS engine. A
// new piece is sealed when the socket took all records of the last one.
// @p seal_next gives false when no piece is left.
template <typename Stream>
template <typename SealNext>
bool ws_upgrade<Stream>::write_sealed(tcp::socket& s, error_code& ec,
	SealNext seal_next)
{
	if (sealed_at == sealed.size()) {
		sealed.clear();
		sealed_at = 0;
		const bool more = seal_next(ec);
		if (ec || !more) return !more;
	}
	sealed_at += s.write_some(ba::buffer(sealed) + sealed_at, ec);
	return false;
}

template <typename Stream>
void ws_upgrade<Stream>::on_answer_written(error_code ec) {
	timer.cancel();
	error_code e;
	auto& lowest = beast::get_lowest_layer(sock);
	if (!ec && !srv->stopping && srv->linger_room()) {
		if constexpr (is_tls_v<Stream>)
			return drain_after_close_notify();
		lowest.shutdown(tcp::socket::shutdown_send, e);
		if (!e) {
			lingering = true;
			srv->lingering_upgrades.insert(this->shared_from_this());
			auto self = this->shared_from_this();
			timer.expires_after(linger_time);
			timer.async_wait([self](error_code t) {
				if (!t) self->end_linger();
			});
			return drain();
		}
	}
	lowest.shutdown(tcp::socket::shutdown_both, e);
	lowest.close(e);
}

// The end of the TCP writes goes after the close_notify, so the client
// reads the answer whole. The drain time also bounds the close_notify. The
// close_notify waits for room, so its write is not pending at the close.
template <typename Stream>
void ws_upgrade<Stream>::drain_after_close_notify() {
	if constexpr (is_tls_v<Stream>) {
		auto self = this->shared_from_this();
		lingering = true;
		srv->lingering_upgrades.insert(self);
		timer.expires_after(linger_time);
		timer.async_wait([self](error_code ec) {
			if (!ec) self->end_linger();
		});
		beast::get_lowest_layer(sock).async_wait(tcp::socket::wait_write,
			[self](error_code w) {
				if (!self->lingering) return;
				if (w || self->srv->stopping) return self->end_linger();
				send_close_notify(self->sock, [self](error_code ec) {
					if (!self->lingering) return;
					if (!ec) beast::get_lowest_layer(self->sock).shutdown(
						tcp::socket::shutdown_send, ec);
					if (ec) return self->end_linger();
					self->drain();
				});
			});
	}
}

template <typename Stream>
void ws_upgrade<Stream>::drain() {
	auto self = this->shared_from_this();
	// The bytes below TLS, because TLS reads end at the own close_notify.
	beast::get_lowest_layer(sock).async_read_some(ba::buffer(drain_buf),
		[self](error_code ec, size_t n) {
			if (!self->lingering) return;
			self->drained += n;
			if (ec || self->drained >= linger_bytes || self->srv->stopping)
				return self->end_linger();
			self->drain();
		});
}

template <typename Stream>
void ws_upgrade<Stream>::end_linger() {
	if (!lingering) return;
	lingering = false;
	timer.cancel();
	error_code e;
	if (ws) beast::get_lowest_layer(*ws).close(e);
	else beast::get_lowest_layer(sock).close(e);
	srv->lingering_upgrades.erase(this->shared_from_this());
}

template <typename Stream>
void ws_upgrade<Stream>::upgrade() {
	timer.cancel();
	ws.emplace(std::move(sock));
	// The handshake timeout bounds the accept and the close handshake.
	beast::websocket::stream_base::timeout t{};
	t.handshake_timeout = std::chrono::seconds(
		srv->opt.upgrade_timeout_seconds);
	t.idle_timeout = beast::websocket::stream_base::none();
	t.keep_alive_pings = false;
	ws->set_option(t);
	ws->read_message_max(srv->opt.max_line);
	ws->auto_fragment(false);
	ws->text(true);
	auto self = this->shared_from_this();
	ws->async_accept(req, [self](error_code ec) {
		if (ec || self->srv->stopping) return;
		// After the accept the handshake timeout bounds the close only.
		if (const auto& close = self->srv->opt.close_timeout_seconds) {
			beast::websocket::stream_base::timeout c{};
			c.handshake_timeout = std::chrono::seconds(*close);
			c.idle_timeout = beast::websocket::stream_base::none();
			c.keep_alive_pings = false;
			self->ws->set_option(c);
		}
		if (self->refused_origin) return self->send_refusal();
		// the session counts itself from here on
		self->uncount();
		self->srv->on_accept(conn_socket(std::move(*self->ws)),
			std::move(self->peer));
	});
}

// The refusal holds no pending slot. It takes a place of the lingering
// upgrades, and the time limit of the drain bounds its write and its close.
template <typename Stream>
void ws_upgrade<Stream>::send_refusal() {
	uncount();
	auto self = this->shared_from_this();
	if (!srv->linger_room()) {
		error_code e;
		beast::get_lowest_layer(*ws).close(e);
		return;
	}
	lingering = true;
	srv->lingering_upgrades.insert(self);
	timer.expires_after(linger_time);
	timer.async_wait([self](error_code ec) {
		if (!ec) self->end_linger();
	});
	// The frame goes out with the loop of the HTTP answer, not with
	// ws->async_write, so the close at the time limit resets nothing.
	auto& s = beast::get_lowest_layer(*ws);
	error_code e;
	s.non_blocking(true, e);
	if (e) return end_linger();
	const std::string& text = *srv->opt.origin_refusal_message;
	refusal_head = text_frame_header(text.size());
	refusal_rest.emplace(std::array<ba::const_buffer, 2>{
		ba::buffer(refusal_head), ba::buffer(text) });
	write_without_pending_send(s,
		[self](error_code& ec) { return self->write_refusal_step(ec); },
		[self](error_code ec) { self->on_refusal_written(ec); });
}

// One step of the frame of a refused origin. Over TLS, the frame goes
// through the TLS engine of the websocket, as the answer does.
template <typename Stream>
bool ws_upgrade<Stream>::write_refusal_step(error_code& ec) {
	auto& s = beast::get_lowest_layer(*ws);
	auto& rest = *refusal_rest;
	if constexpr (is_tls_v<Stream>)
		return write_sealed(s, ec, [&](error_code& e) {
			if (beast::buffer_bytes(rest) == 0) return false;
			const auto piece = beast::buffers_prefix(answer_write_step, rest);
			size_t taken = 0;
			for (auto b : beast::buffers_range_ref(piece)) {
				seal(ws->next_layer(), b, sealed, e);
				if (e) return true;
				taken += b.size();
			}
			rest.consume(taken);
			return true;
		});
	else {
		const size_t n = s.write_some(
			beast::buffers_prefix(answer_write_step, rest), ec);
		rest.consume(n);
		return beast::buffer_bytes(rest) == 0;
	}
}

// After a wait for room, the small close frame goes to the socket buffer at
// once, so its write is not pending at the close of the time limit either.
template <typename Stream>
void ws_upgrade<Stream>::on_refusal_written(error_code ec) {
	if (ec || srv->stopping) return end_linger();
	auto self = this->shared_from_this();
	beast::get_lowest_layer(*ws).async_wait(tcp::socket::wait_write,
		[self](error_code w) {
			if (w || self->srv->stopping) return self->end_linger();
			self->ws->async_close(
				beast::websocket::close_code::policy_error,
				[self](error_code) { self->end_linger(); });
		});
}

tls_accept::tls_accept(line_server* s, tcp::socket so,
	const listen_address& a)
	: srv(s), address(a), peer(tcp_peer(a.kind, so)),
	stream(std::move(so), *s->tls), timer(s->io)
{
	peer.secure = true;
	++srv->handshakes;
}

tls_accept::~tls_accept() { uncount(); }

void tls_accept::uncount() {
	if (!counted) return;
	counted = false;
	--srv->handshakes;
}

void tls_accept::start() {
	auto self = shared_from_this();
	if (const size_t limit = srv->opt.tls_handshake_timeout_seconds) {
		timer.expires_after(std::chrono::seconds(limit));
		timer.async_wait([self](error_code ec) {
			if (ec) return;
			self->timed_out = true;
			error_code e;
			beast::get_lowest_layer(self->stream).close(e);
		});
	}
	stream.async_handshake(ssl::stream_base::server,
		[self](error_code ec) { self->on_handshake(ec); });
}

void tls_accept::on_handshake(error_code ec) {
	timer.cancel();
	if (srv->stopping) return;
	if (ec || timed_out) {
		json_gc_pause pause;
		srv->log_event(login_event(timed_out ? "tls-handshake-timeout"
			: "tls-handshake-failed", peer.kind, ""),
			nullptr);
		error_code e;
		beast::get_lowest_layer(stream).close(e);
		return;
	}
	uncount();
	if (peer.kind == line_transport_kind::websocket)
		std::make_shared<ws_upgrade<tls_stream>>(srv, std::move(stream),
			address)->start();
	else srv->on_accept(conn_socket(std::move(stream)), std::move(peer));
}

#ifndef _WIN32
void line_server::accept_local(size_t i) {
	local_acceptors[i]->async_accept(
		[this, i](error_code ec, local::socket s) {
			if (stopping) return;
			if (ec) {
				retry_accept([this, i] { accept_local(i); });
				return;
			}
			auto uid = peer_user(s.native_handle());
			on_accept(conn_socket(std::move(s)), peer_info{
				line_transport_kind::local_socket, uid, {} });
			accept_local(i);
		});
}
#endif

void line_server::count_failure(line_transport_kind k) {
	if (opt.logins.max_failures == 0) return;
	auto& w = failures[static_cast<size_t>(k)];
	const auto now = std::chrono::steady_clock::now();
	w.at.push_back(now);
	while (!w.at.empty() && now - w.at.front() > opt.logins.window)
		w.at.pop_front();
	if (w.at.size() >= opt.logins.max_failures)
		w.wait_until = now + opt.logins.wait;
}

bool line_server::refusing(line_transport_kind k) const {
	return std::chrono::steady_clock::now()
		< failures[static_cast<size_t>(k)].wait_until;
}

void line_server::on_accept(conn_socket sock, peer_info peer) {
	auto c = std::make_shared<server_connection>(this, std::move(sock),
		std::move(peer));
	if (refusing(c->session.peer.kind)) {
		json_gc_pause pause;
		log_event(login_event("login-wait", c->session.peer.kind, ""),
			nullptr);
		c->refuse(diagnostics::code::out_of_range,
			parser_strings::messages::net_login_wait);
		return;
	}
	if (full(c->session.peer.kind) || pending() >= opt.max_pending) {
		if (opt.when_full == full_policy::close_silent) c->close();
		else c->refuse(diagnostics::code::out_of_range, opt.busy_message);
		return;
	}
#ifndef _WIN32
	// The access list of a named pipe checks the user on Windows.
	if (c->session.peer.kind == line_transport_kind::local_socket
			&& opt.require_same_user
			&& c->session.peer.user_id
				!= static_cast<uint64_t>(::geteuid())) {
		c->refuse(diagnostics::code::invalid_argument,
			parser_strings::messages::net_peer_refused);
		return;
	}
#endif
	auto sid = new_session_id(opt.session_random);
	while (sid.has_value() && connections.find(sid.value()) != connections.end())
		sid = new_session_id(opt.session_random);
	if (!sid.has_value()) {
		c->refuse(std::move(sid).report());
		return;
	}
	c->session.id = std::move(sid).value();
	if (opt.authenticate_challenge) {
		auto nonce = random_hex(32, opt.session_random);
		if (!nonce.has_value()) {
			c->refuse(std::move(nonce).report());
			return;
		}
		c->challenge = std::move(nonce).value();
	}
	connections[c->session.id] = c;
	start_idle_timer();
	if (opt.raw_lines) {
		if (!c->start_session()) return;
		c->log_session_event("new");
	}
	if (!c->challenge.empty()) {
		json_gc_pause pause;
		c->send_line(jt::build_object({ jt::build_pair("challenge",
			jt::build_string(c->challenge)) }));
	}
	c->start();
}

bool line_server::start() {
	// A wrong setting must not open a server with no login.
	if (opt.raw_lines && opt.authenticate)
		report.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_raw_lines_authenticate);
	if (opt.raw_lines && opt.authenticate_challenge)
		report.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_raw_lines_challenge);
	if (opt.authenticate && opt.authenticate_challenge)
		report.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_authenticate_challenge_twice);
	if (opt.raw_line_ends && !opt.raw_lines)
		report.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_raw_line_ends_needs_raw_lines);
	if (report.has_error()) return false;
	if (!check_tls()) return false;
	if (opt.listen.empty())
		opt.listen.push_back(listen_address{});
	for (const auto& a : opt.listen) {
		switch (a.kind) {
		case line_transport_kind::tcp:
		case line_transport_kind::websocket:
			if (!listen_tcp(a)) return false;
			break;
		case line_transport_kind::local_socket:
			if (!listen_local(a)) return false;
			break;
		}
	}
	return true;
}

void line_server::run() {
	for (size_t i = 0; i != tcp_listeners.size(); ++i) accept_tcp(i);
#ifndef _WIN32
	for (size_t i = 0; i != local_acceptors.size(); ++i) accept_local(i);
#endif
	if (opt.handle_signals) {
		// One signal that the set takes still stops the server.
		error_code int_ec, term_ec;
		signals.add(SIGINT, int_ec);
		signals.add(SIGTERM, term_ec);
		if (!int_ec || !term_ec)
			signals.async_wait([this](error_code e, int) {
				if (!e) stop();
			});
	}
	io.run();
	close_all();
}

void line_server::stop() {
	stopping = true;
	io.stop();
}

void line_server::close_all() {
	stopping = true;
	std::vector<std::shared_ptr<server_connection>> live;
	for (auto& kv : connections) live.push_back(kv.second);
	for (auto& c : live) c->close();
	std::vector<std::shared_ptr<server_connection>> held(lingering.begin(),
		lingering.end());
	for (auto& c : held) c->end_linger();
	std::vector<std::shared_ptr<ws_upgrade_linger>> held_upgrades(
		lingering_upgrades.begin(), lingering_upgrades.end());
	for (auto& u : held_upgrades) u->end_linger();
	if (opt.on_stop) opt.on_stop();
	error_code ec;
	for (auto& l : tcp_listeners) l.acceptor->close(ec);
#ifdef _WIN32
	for (auto& p : pipes)
		if (p->pending) p->pending->close(ec);
#else
	for (auto& a : local_acceptors) a->close(ec);
	std::error_code fec;
	for (const auto& f : socket_files) std::filesystem::remove(f, fec);
#endif
	// An on_stop event is in the log already, a later one fails no write.
	log_ok = false;
	server_log.close();
}

void line_server::start_idle_timer() {
	if (idle_tick_running) return;
	idle_tick_running = true;
	idle_timer.expires_after(std::chrono::milliseconds(tick_ms));
	idle_timer.async_wait([this](error_code ec) {
		idle_tick_running = false;
		if (ec) return;
		check_idle();
		// No connection means no tick; the next connection arms it again.
		if (!connections.empty()) start_idle_timer();
	});
}

void line_server::check_idle() {
	auto now = std::chrono::steady_clock::now();
	std::vector<std::shared_ptr<server_connection>> idle, silent;
	for (auto& kv : connections) {
		const auto& se = kv.second->session;
		const auto quiet = now - se.last_traffic;
		if (!se.authenticated) {
			if (opt.first_line_timeout_seconds != 0 && quiet
					>= std::chrono::seconds(
						opt.first_line_timeout_seconds))
				silent.push_back(kv.second);
		} else if (const size_t limit = opt.idle_timeout_by_kind
				.of(se.peer.kind).value_or(opt.idle_timeout_seconds);
				limit != 0 && quiet >= std::chrono::seconds(limit))
			idle.push_back(kv.second);
	}
	for (auto& c : silent) {
		json_gc_pause pause;
		log_event(login_event("first-line-timeout",
			c->session.peer.kind, c->session.id), nullptr);
		c->close();
	}
	for (auto& c : idle) {
		c->log_session_event("idle-timeout");
		c->close();
	}
}

diagnostics::result<int> run_server(const line_server_options& opt) {
	diagnostics::result<int> res;
	if (!opt.make_handler) {
		res.error(diagnostics::code::invalid_argument,
			parser_strings::messages::session_start_failed);
		return res;
	}
#ifndef _WIN32
	// A write to a socket whose reader is gone must not kill the server.
	// The program gets its own handler back at the end of the run.
	struct ignore_sigpipe {
		void (*old)(int) = std::signal(SIGPIPE, SIG_IGN);
		~ignore_sigpipe() {
			if (old != SIG_ERR) std::signal(SIGPIPE, old);
		}
	} sigpipe;
#endif
	line_server srv(opt);
	if (!srv.start()) {
		srv.close_all();
		res.report().append(std::move(srv.report));
		return res;
	}
	{
		std::lock_guard lock(running_mutex);
		running = &srv;
	}
	srv.print_start();
	srv.run();
	{
		std::lock_guard lock(running_mutex);
		running = nullptr;
	}
	diagnostics::report rep = std::move(srv.report);
	if (rep.has_error()) {
		res.report().append(std::move(rep));
		return res;
	}
	res.emplace(0);
	res.report().append(std::move(rep));
	return res;
}

} // namespace

diagnostics::result<int> line_server_run(const line_server_options& opt) {
	diagnostics::result<int> res;
	// Asio reports a failed system call of an internal step by a throw.
	try {
		return run_server(opt);
	} catch (...) {
		{
			std::lock_guard lock(running_mutex);
			running = nullptr;
		}
		res.error(diagnostics::code::runtime_error,
			parser_strings::messages::serve_failed);
		return res;
	}
}

boost::asio::io_context& line_server_io() {
	// The caller is a handler, so a server runs.
	return running.load()->io;
}

bool line_server_post(std::function<void()> fn) {
	std::lock_guard lock(running_mutex);
	line_server* s = running.load();
	if (!s) return false;
	ba::post(s->io, [fn = std::move(fn)] {
		json_gc_pause pause;
		fn();
	});
	return true;
}

void line_server_stop() {
	std::lock_guard lock(running_mutex);
	if (line_server* s = running.load())
		ba::post(s->io, [s] { s->stop(); });
}

void line_server_log(tref event) {
	std::lock_guard lock(running_mutex);
	if (line_server* s = running.load()) s->log_event(event, nullptr);
}

void line_server_debug(tref line, const std::string& session) {
	std::lock_guard lock(running_mutex);
	if (line_server* s = running.load()) s->print_debug(line, session);
}

} // namespace idni
