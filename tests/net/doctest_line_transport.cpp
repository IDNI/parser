// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_transport.h"
#include "parser_strings.h"
#include "line_send_check.h"
#include "net/line_client_test.h"
#include "net/line_test_peer.h"

#include <chrono>
#include <filesystem>
#include <future>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#ifndef BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_ERROR_CODE_HEADER_ONLY
#endif
#ifndef BOOST_SYSTEM_HEADER_ONLY
#define BOOST_SYSTEM_HEADER_ONLY
#endif

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>

#include <openssl/bio.h>
#include <openssl/ssl.h>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace idni;

namespace ba = boost::asio;
namespace beast = boost::beast;
using ba::ip::tcp;
using boost::system::error_code;

using line_test::one_peer;

using tcp_peer = one_peer<tcp::acceptor>;

static tcp_peer* make_tcp_peer() {
	return new tcp_peer(tcp::endpoint(ba::ip::make_address("127.0.0.1"), 0));
}

static connect_target tcp_target(uint16_t port) {
	return { .kind = line_transport_kind::tcp, .host = "127.0.0.1",
		.port = port };
}

// The next line that @p sock sends, without its line end.
template <typename Socket>
static std::string peer_read(Socket& sock, ba::streambuf& buf) {
	error_code ec;
	size_t n = ba::read_until(sock, buf, '\n', ec);
	if (ec) return "<error>";
	std::string line(ba::buffers_begin(buf.data()),
		ba::buffers_begin(buf.data()) + static_cast<std::ptrdiff_t>(n - 1));
	buf.consume(n);
	return line;
}

// Every byte that @p sock sends until it closes.
template <typename Socket>
static std::string peer_read_all(Socket& sock) {
	std::string bytes;
	error_code ec;
	ba::read(sock, ba::dynamic_buffer(bytes), ec);
	return bytes;
}

// The bytes of two lines, sent with @p end.
template <typename Peer, typename Target>
static std::string sent_bytes(Peer& p, const Target& target, line_end end) {
	std::string bytes;
	line_test::wait_on_exit<Peer> waiter{ p };
	p.start([&bytes](auto& s) { bytes = peer_read_all(s); });
	line_limits limits;
	limits.line_end = end;
	auto t = line_connect(target, limits);
	REQUIRE(t.has_value());
	CHECK(t.value()->send_line("hello").has_value());
	CHECK(t.value()->send_line("tok").has_value());
	CHECK(p.wait_accepted());
	t.value()->close();
	if (p.thread.joinable()) p.thread.join();
	return bytes;
}

// A CR, an LF or a NUL at the start, in the middle and at the end. Only
// the good line after them reaches @p p.
template <typename Peer, typename Target>
static void check_refused_lines(Peer& p, const Target& target) {
	std::string bytes;
	p.start([&bytes](auto& s) { bytes = peer_read_all(s); });
	auto t = line_connect(target);
	REQUIRE(t.has_value());
	auto& link = *t.value();
	for (const char bad : { '\n', '\r', '\0' }) {
		for (const size_t at : { size_t{ 0 }, size_t{ 2 }, size_t{ 4 } }) {
			CAPTURE(static_cast<int>(bad));
			CAPTURE(at);
			std::string line = "abcd";
			line.insert(at, 1, bad);
			check_line_refused(link.send_line(line), at);
		}
	}
	CHECK(link.send_line("good").has_value());
	CHECK(p.wait_accepted());
	link.close();
	check_connection_lost(link.send_line("late"));
	if (p.thread.joinable()) p.thread.join();
	CHECK(bytes == "good\n");
}

template <typename Socket>
static void peer_write(Socket& sock, std::string_view text) {
	error_code ec;
	ba::write(sock, ba::buffer(text.data(), text.size()), ec);
}

using line_reads = std::vector<std::pair<read_status, std::string>>;

static line_reads read_lines(line_transport& link, size_t count) {
	line_reads reads;
	for (size_t i = 0; i != count; ++i) {
		std::string line;
		const read_status status = link.read_line(line);
		reads.emplace_back(status, line);
	}
	return reads;
}

// The peer runs @p send and reads nothing before the reads end. Its wait is
// longer than the bound of the reads, so only the release wakes a read that
// waits.
template <typename Peer, typename Send>
static line_reads reads_after_send(Peer& p, const connect_target& target,
	const line_limits& limits, Send send, size_t count)
{
	using namespace std::chrono_literals;
	std::promise<void> sent, released;
	auto sent_wait = sent.get_future();
	auto released_wait = released.get_future();
	p.start([&sent, &released_wait, send](auto& s) mutable {
		send(s);
		sent.set_value();
		released_wait.wait_for(8s);
	});
	line_test::wait_on_exit<Peer> peer_end{ p };
	auto t = line_connect(target, limits);
	REQUIRE(t.has_value());
	auto& link = *t.value();
	REQUIRE(sent_wait.wait_for(5s) == std::future_status::ready);
	std::this_thread::sleep_for(20ms);
	// Asio takes the epoll event of the close in the first send and handles
	// it in the second send, so no event is left for a later read.
	CHECK(link.send_line("ping").has_value());
	CHECK(link.send_line("ping").has_value());
	auto reads = std::async(std::launch::async, [&link, count] {
		return read_lines(link, count);
	});
	CHECK_MESSAGE(reads.wait_for(3s) == std::future_status::ready,
		"a read waits after the close of the peer");
	released.set_value();
	return reads.get();
}

// The peer sends @p text and closes its send side.
template <typename Peer>
static line_reads reads_after_close(Peer& p, const connect_target& target,
	std::string_view text, size_t timeout_seconds, size_t count)
{
	return reads_after_send(p, target, { .timeout_seconds = timeout_seconds },
		[text](auto& s) {
			peer_write(s, text);
			error_code ec;
			s.shutdown(ba::socket_base::shutdown_send, ec);
		},
		count);
}

// Both timeouts. With 0, a read that waits never ends.
template <typename Reads>
static void check_reads_after_close(Reads reads, std::string_view text,
	const line_reads& expected)
{
	for (const size_t timeout : { size_t{ 0 }, size_t{ 20 } }) {
		CAPTURE(timeout);
		CHECK(reads(text, timeout, expected.size()) == expected);
	}
}

static constexpr std::string_view last_line = "last";

static line_reads last_line_reads() {
	return { { read_status::ok, "last" }, { read_status::closed, "" } };
}

// The first read takes both lines in one short read.
static constexpr std::string_view two_lines = "first\nlast\n";

static line_reads two_lines_reads() {
	return { { read_status::ok, "first" }, { read_status::ok, "last" },
		{ read_status::closed, "" } };
}

// The same reads as two_lines: the first read takes both lines, and the
// read of the last line reads the close.
static constexpr std::string_view line_and_last_line = "first\nlast";

// The one expected failure of each case is the check of the peer itself.
TEST_SUITE("line transport: test peer time limit") {
	using namespace std::chrono_literals;

	TEST_CASE("a peer with no client ends at its limit and fails the case"
		* doctest::expected_failures(1))
	{
		const auto start = std::chrono::steady_clock::now();
		bool served = false;
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->limit = 200ms;
		p->start([&served](tcp::socket&) { served = true; });
		CHECK(p->wait_accepted());
		p->wait();
		CHECK(std::chrono::steady_clock::now() - start < 5s);
		CHECK(p->expired);
		CHECK_FALSE(served);
	}
	// The client waits in the backlog, so the accept succeeds after the limit.
	TEST_CASE("an accept after the limit does not serve the client"
		* doctest::expected_failures(1))
	{
		const auto start = std::chrono::steady_clock::now();
		bool served = false;
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->limit = 0ms;
		line_client_test::tcp_client client(p->acceptor.local_endpoint());
		p->start([&served](tcp::socket& s) {
			served = true;
			ba::streambuf buf;
			peer_read(s, buf);
		});
		CHECK(p->wait_accepted());
		p->wait();
		CHECK(std::chrono::steady_clock::now() - start < 5s);
		CHECK(p->expired);
		CHECK_FALSE(served);
	}
#ifndef _WIN32
	// Only one descriptor is free at the accept, so the copy for the
	// watchdog fails. No check runs while the descriptors are full.
	TEST_CASE("a peer with no descriptor for its watchdog does not serve"
		* doctest::expected_failures(1))
	{
		const auto start = std::chrono::steady_clock::now();
		bool served = false;
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->limit = 2s;
		line_client_test::tcp_client client(p->acceptor.local_endpoint());
		rlimit old{};
		REQUIRE(::getrlimit(RLIMIT_NOFILE, &old) == 0);
		rlimit low = old;
		if (low.rlim_cur > 256) low.rlim_cur = 256;
		REQUIRE(::setrlimit(RLIMIT_NOFILE, &low) == 0);
		std::vector<int> fillers;
		for (int fd = ::open("/dev/null", O_RDONLY); fd >= 0;
				fd = ::open("/dev/null", O_RDONLY))
			fillers.push_back(fd);
		const bool full = !fillers.empty();
		if (full) {
			::close(fillers.back());
			fillers.pop_back();
			p->start([&served](tcp::socket& s) {
				served = true;
				ba::streambuf buf;
				peer_read(s, buf);
			});
			p->wait();
		}
		for (const int fd : fillers) ::close(fd);
		::setrlimit(RLIMIT_NOFILE, &old);
		// Without the fill both checks fail, so the case fails too.
		CHECK(full);
		CHECK(p->no_cut_fd);
		CHECK(std::chrono::steady_clock::now() - start < 5s);
		CHECK_FALSE(p->expired);
		CHECK_FALSE(served);
	}
#endif
	TEST_CASE("a peer whose client sends nothing ends at its limit and fails"
		* doctest::expected_failures(1))
	{
		const auto start = std::chrono::steady_clock::now();
		std::string got = "none";
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->limit = 200ms;
		p->start([&got](tcp::socket& s) {
			ba::streambuf buf;
			got = peer_read(s, buf);
		});
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()));
		REQUIRE(t.has_value());
		p->wait();
		CHECK(std::chrono::steady_clock::now() - start < 5s);
		CHECK(p->expired);
		CHECK(got == "<error>");
	}
}

// A close can still be on the way, so wait a short time for peer_closed.
static bool sees_peer_closed(line_transport& link) {
	const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (!link.peer_closed()) {
		if (std::chrono::steady_clock::now() > end) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return true;
}

// peer_closed stays false for a short time while a line waits unread.
static bool stays_open(line_transport& link) {
	for (int i = 0; i < 20; ++i) {
		if (link.peer_closed()) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return true;
}

static ba::ssl::context tls_server_context() {
	ba::ssl::context context(ba::ssl::context::tls_server);
	const std::filesystem::path fixtures(LINE_TLS_FIXTURES);
	context.use_certificate_chain_file((fixtures / "server.pem").string());
	context.use_private_key_file((fixtures / "server-key.pem").string(),
		ba::ssl::context::pem);
	// BoringSSL sends its session tickets with the first write, so a sealed
	// payload holds more than one record.
	SSL_CTX_set_num_tickets(context.native_handle(), 0);
	return context;
}

static line_limits tls_client_limits() {
	line_limits limits;
	limits.timeout_seconds = 2;
	limits.close_timeout_seconds = 1;
	limits.ca_file = (std::filesystem::path(LINE_TLS_FIXTURES) / "ca.pem")
		.string();
	return limits;
}

// A TLS server on memory buffers, so the test controls each byte on the wire.
struct tls_memory_peer {
	tcp::socket& sock;
	SSL* ssl;

	tls_memory_peer(ba::ssl::context& context, tcp::socket& s)
		: sock(s), ssl(SSL_new(context.native_handle()))
	{
		SSL_set_bio(ssl, BIO_new(BIO_s_mem()), BIO_new(BIO_s_mem()));
		SSL_set_accept_state(ssl);
	}
	~tls_memory_peer() { SSL_free(ssl); }

	std::string take_sealed() {
		BIO* out = SSL_get_wbio(ssl);
		std::string bytes(BIO_ctrl_pending(out), '\0');
		if (!bytes.empty())
			BIO_read(out, bytes.data(), static_cast<int>(bytes.size()));
		return bytes;
	}
	template <typename Step>
	bool drive(Step step) {
		for (;;) {
			const int r = step();
			peer_write(sock, take_sealed());
			if (r > 0) return true;
			if (SSL_get_error(ssl, r) != SSL_ERROR_WANT_READ) return false;
			char data[4096];
			error_code ec;
			const size_t n = sock.read_some(ba::buffer(data), ec);
			if (ec) return false;
			BIO_write(SSL_get_rbio(ssl), data, static_cast<int>(n));
		}
	}
	bool handshake() { return drive([this] { return SSL_do_handshake(ssl); }); }
	std::string read_line() {
		std::string line;
		char c = 0;
		while (drive([&] { return SSL_read(ssl, &c, 1); }) && c != '\n')
			line.push_back(c);
		return line;
	}
	std::string seal(std::string_view plain) {
		SSL_write(ssl, plain.data(), static_cast<int>(plain.size()));
		return take_sealed();
	}
	void shutdown() {
		SSL_shutdown(ssl);
		peer_write(sock, take_sealed());
	}
};

// The TLS peer sends @p text and its close notification, then closes its
// send side.
static line_reads tls_reads_after_close(std::string_view text,
	size_t timeout_seconds, size_t count)
{
	auto context = tls_server_context();
	std::unique_ptr<tcp_peer> p(make_tcp_peer());
	auto target = tcp_target(p->acceptor.local_endpoint().port());
	target.secure = true;
	auto limits = tls_client_limits();
	limits.timeout_seconds = timeout_seconds;
	return reads_after_send(*p, target, limits,
		[&context, text](tcp::socket& s) {
			tls_memory_peer tls(context, s);
			if (!tls.handshake()) return;
			peer_write(s, tls.seal(text));
			tls.shutdown();
			error_code ec;
			s.shutdown(ba::socket_base::shutdown_send, ec);
		},
		count);
}

// The peer holds the second half of one TLS record until peer_closed returns.
template <typename Read>
static void check_split_tls_record(std::string_view payload, Read read)
{
	using namespace std::chrono_literals;
	auto context = tls_server_context();
	std::promise<void> half_sent, probed;
	auto half = half_sent.get_future();
	auto probe = probed.get_future();
	size_t record_length = 0, record_size = 1;
	std::unique_ptr<tcp_peer> p(make_tcp_peer());
	p->start([&](tcp::socket& s) {
		tls_memory_peer tls(context, s);
		if (!tls.handshake() || tls.read_line() != "go") {
			half_sent.set_value();
			return;
		}
		const std::string record = tls.seal(payload);
		const size_t cut = record.size() / 2;
		record_length = record.size() < 5 ? 0 : 5
			+ (static_cast<size_t>(static_cast<unsigned char>(record[3])) << 8)
			+ static_cast<unsigned char>(record[4]);
		record_size = record.size();
		peer_write(s, std::string_view(record).substr(0, cut));
		half_sent.set_value();
		// a probe that waits for the rest ends after this wait and fails
		probe.wait_for(5s);
		peer_write(s, std::string_view(record).substr(cut));
		tls.shutdown();
	});
	auto target = tcp_target(p->acceptor.local_endpoint().port());
	target.secure = true;
	auto t = line_connect(target, tls_client_limits());
	REQUIRE(t.has_value());
	auto& link = *t.value();
	CHECK(link.send_line("go").has_value());
	REQUIRE(half.wait_for(5s) == std::future_status::ready);
	std::this_thread::sleep_for(50ms);
	const auto start = std::chrono::steady_clock::now();
	CHECK_FALSE(link.peer_closed());
	CHECK(std::chrono::steady_clock::now() - start < 500ms);
	probed.set_value();
	CHECK(read(link) == payload);
	CHECK(sees_peer_closed(link));
	link.close();
	p.reset();
	// the sealed bytes are exactly one record, so the cut splits that record
	CHECK(record_length == record_size);
}

TEST_SUITE("line transport: peer closed") {
	TEST_CASE("TLS keeps a split record for the next read_line") {
		std::string line;
		for (unsigned i = 0; i < 256; ++i)
			if (i != '\n') line.push_back(static_cast<char>(i));
		line.push_back('\n');
		check_split_tls_record(line, [](line_transport& link) {
			std::string got;
			CHECK(link.read_line(got) == read_status::ok);
			return got + '\n';
		});
	}
	TEST_CASE("an open tcp connection gives false") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			ba::streambuf buf;
			peer_read(s, buf);
		});
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()),
			{ .timeout_seconds = 2 });
		REQUIRE(t.has_value());
		CHECK(stays_open(*t.value()));
		t.value()->close();
	}
	TEST_CASE("tcp reports a closed peer before the next send") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			error_code ec;
			s.close(ec);
		});
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()),
			{ .timeout_seconds = 2 });
		REQUIRE(t.has_value());
		p.reset();
		CHECK(sees_peer_closed(*t.value()));
	}
	TEST_CASE("tcp leaves a buffered line readable") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			peer_write(s, "one\ntwo\n");
			error_code ec;
			s.close(ec);
		});
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()),
			{ .timeout_seconds = 2 });
		REQUIRE(t.has_value());
		auto& link = *t.value();
		std::string line;
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "one");
		CHECK_FALSE(link.peer_closed());
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "two");
		CHECK(sees_peer_closed(link));
	}
	TEST_CASE("TLS keeps a line readable and reports a close notification") {
		auto context = tls_server_context();
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([&](tcp::socket& s) {
			ba::ssl::stream<tcp::socket> tls(std::move(s), context);
			error_code ec;
			tls.handshake(ba::ssl::stream_base::server, ec);
			if (ec) return;
			ba::streambuf buf;
			if (peer_read(tls, buf) != "go") return;
			peer_write(tls, "one\n");
			// the client answers the close notification in its close()
			tls.shutdown(ec);
		});
		auto target = tcp_target(p->acceptor.local_endpoint().port());
		target.secure = true;
		auto t = line_connect(target, tls_client_limits());
		REQUIRE(t.has_value());
		auto& link = *t.value();
		CHECK(stays_open(link));
		CHECK(link.send_line("go").has_value());
		CHECK(stays_open(link));
		std::string line;
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "one");
		CHECK(sees_peer_closed(link));
		link.close();
		p.reset();
	}
	TEST_CASE("WebSocket keeps a line readable and reports a close frame") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			beast::websocket::stream<tcp::socket> ws(std::move(s));
			error_code ec;
			ws.accept(ec);
			if (ec) return;
			beast::flat_buffer buf;
			ws.read(buf, ec);
			if (ec) return;
			ws.text(true);
			ws.write(ba::buffer(std::string_view("one")), ec);
			if (ec) return;
			ws.close(beast::websocket::close_code::normal, ec);
		});
		auto t = line_connect({ .kind = line_transport_kind::websocket,
			.host = "127.0.0.1", .port = p->acceptor.local_endpoint().port(),
			.ws_path = "/" }, { .timeout_seconds = 2 });
		REQUIRE(t.has_value());
		auto& link = *t.value();
		CHECK(stays_open(link));
		CHECK(link.send_line("go").has_value());
		CHECK(stays_open(link));
		std::string line;
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "one");
		CHECK(sees_peer_closed(link));
		link.close();
		p.reset();
	}
#ifndef _WIN32
	TEST_CASE("a local socket reports a closed peer before the next send") {
		using local = ba::local::stream_protocol;
		const std::string path =
			line_client_test::socket_path("line_transport_pc");
		std::filesystem::remove(path);
		{
			one_peer<local::acceptor> peer{ local::endpoint(path) };
			peer.start([](local::socket& s) {
				error_code ec;
				s.close(ec);
			});
			auto t = line_connect({ .kind = line_transport_kind::local_socket,
				.path = path }, { .timeout_seconds = 2 });
			REQUIRE(t.has_value());
			CHECK(sees_peer_closed(*t.value()));
		}
		std::filesystem::remove(path);
	}
#endif
}

TEST_SUITE("line transport: secure targets") {
	TEST_CASE("a secure WebSocket fails the TLS handshake on a plain peer") {
		std::string first;
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([&first](tcp::socket& s) {
			error_code ec;
			ba::streambuf buf;
			ba::read(s, buf, ba::transfer_at_least(1), ec);
			if (!ec && buf.size() > 0) {
				first.assign(ba::buffers_begin(buf.data()),
					ba::buffers_begin(buf.data())
						+ static_cast<std::ptrdiff_t>(buf.size()));
			}
		});
		auto r = line_connect({ .kind = line_transport_kind::websocket,
			.host = "127.0.0.1",
			.port = p->acceptor.local_endpoint().port(), .secure = true },
			{ .connect_timeout_seconds = 1, .close_timeout_seconds = 1 });
		REQUIRE_FALSE(r.has_value());
		const auto& rep = r.report();
		REQUIRE(rep.nodes().size() == 1);
		CHECK(rep.nodes()[0].tag == diagnostics::code::io_error);
		CHECK(rep.str(rep.nodes()[0].key)
			== parser_strings::messages::net_tls_handshake_failed);
		p.reset();
		CHECK_FALSE(first.empty());
		// A TLS handshake record, not an HTTP request of a plain upgrade.
		CHECK(static_cast<unsigned char>(first[0]) == 0x16);
	}
	TEST_CASE("a secure WebSocket with no host is invalid") {
		auto r = line_connect({ .kind = line_transport_kind::websocket,
			.secure = true });
		REQUIRE_FALSE(r.has_value());
		const auto& rep = r.report();
		REQUIRE(rep.nodes().size() == 1);
		CHECK(rep.nodes()[0].tag == diagnostics::code::invalid_argument);
		CHECK(rep.str(rep.nodes()[0].key)
			== parser_strings::messages::net_bad_address);
	}
	TEST_CASE("a secure local socket target is invalid") {
		auto r = line_connect({ .kind = line_transport_kind::local_socket,
			.secure = true });
		REQUIRE_FALSE(r.has_value());
		const auto& rep = r.report();
		REQUIRE(rep.nodes().size() == 1);
		CHECK(rep.nodes()[0].tag == diagnostics::code::invalid_argument);
		CHECK(rep.str(rep.nodes()[0].key)
			== parser_strings::messages::net_bad_address);
	}
}

TEST_SUITE("line transport: tcp") {
	TEST_CASE("one line each way and a second line") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		std::string got, second;
		p->start([&got, &second](tcp::socket& s) {
			ba::streambuf buf;
			got = peer_read(s, buf);
			peer_write(s, "world\r\n");
			second = peer_read(s, buf);
		});
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()));
		REQUIRE(t.has_value());
		auto& link = *t.value();
		CHECK(link.send_line("hello").has_value());
		std::string line;
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "world");
		CHECK(link.send_line("s3cret token").has_value());
		link.close();
		p.reset();
		CHECK(got == "hello");
		CHECK(second == "s3cret token");
	}
	TEST_CASE("a line end or a NUL in a line is refused, nothing is sent") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		check_refused_lines(*p,
			tcp_target(p->acceptor.local_endpoint().port()));
	}
	TEST_CASE("the line end: LF by default, CRLF when set") {
		std::unique_ptr<tcp_peer> lf(make_tcp_peer());
		CHECK(sent_bytes(*lf, tcp_target(lf->acceptor.local_endpoint().port()),
			line_end::lf) == "hello\ntok\n");
		std::unique_ptr<tcp_peer> crlf(make_tcp_peer());
		CHECK(sent_bytes(*crlf,
			tcp_target(crlf->acceptor.local_endpoint().port()),
			line_end::crlf) == "hello\r\ntok\r\n");
		CHECK(line_limits{}.line_end == line_end::lf);
	}
	TEST_CASE("a substring view sends only its own bytes") {
		std::string got;
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([&got](tcp::socket& s) {
			ba::streambuf buf;
			got = peer_read(s, buf);
		});
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()));
		REQUIRE(t.has_value());
		const std::string text = "hello world";
		// the view ends before a space, so no NUL follows it
		CHECK(t.value()->send_line(std::string_view(text).substr(0, 5)).has_value());
		t.value()->close();
		p.reset();
		CHECK(got == "hello");
	}
	TEST_CASE("a line over the limit gives too_long, the next line reads") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			peer_write(s, "0123456789abcdef0123\nshort\n12345678\n");
		});
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()),
			{ .max_line = 8 });
		REQUIRE(t.has_value());
		auto& link = *t.value();
		std::string line;
		CHECK(link.read_line(line) == read_status::too_long);
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "short");
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "12345678");
	}
	TEST_CASE("a CR LF line and an LF line give the same result at the limit") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			peer_write(s, "12345678\r\n12345678\n"
				"123456789\r\n123456789\nok\n");
		});
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()),
			{ .max_line = 8 });
		REQUIRE(t.has_value());
		auto& link = *t.value();
		std::string line;
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "12345678");
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "12345678");
		CHECK(link.read_line(line) == read_status::too_long);
		CHECK(link.read_line(line) == read_status::too_long);
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "ok");
	}
	TEST_CASE("a closed peer gives closed") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			error_code ec;
			s.close(ec);
		});
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()));
		REQUIRE(t.has_value());
		p.reset();
		std::string line;
		CHECK(t.value()->read_line(line) == read_status::closed);
		check_connection_lost(t.value()->send_line("late"));
	}
	static line_reads tcp_reads_after_close(std::string_view text,
		size_t timeout_seconds, size_t count)
	{
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		return reads_after_close(*p,
			tcp_target(p->acceptor.local_endpoint().port()), text,
			timeout_seconds, count);
	}
	TEST_CASE("a last line with no line end, then closed") {
		check_reads_after_close(tcp_reads_after_close, last_line,
			last_line_reads());
	}
	TEST_CASE("a read after a short read gives closed") {
		check_reads_after_close(tcp_reads_after_close, two_lines,
			two_lines_reads());
	}
	TEST_CASE("a line and a last line with no line end, then closed") {
		check_reads_after_close(tcp_reads_after_close, line_and_last_line,
			two_lines_reads());
	}
	TEST_CASE("TLS: a last line with no line end, then closed") {
		check_reads_after_close(tls_reads_after_close, last_line,
			last_line_reads());
	}
	TEST_CASE("a read past the timeout gives timeout") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) { peer_read_all(s); });
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()),
			{ .timeout_seconds = 1 });
		REQUIRE(t.has_value());
		const auto start = std::chrono::steady_clock::now();
		std::string line;
		CHECK(t.value()->read_line(line) == read_status::timeout);
		CHECK(std::chrono::steady_clock::now() - start
			< std::chrono::seconds(10));
	}
	TEST_CASE("no server gives an error") {
		uint16_t port = 0;
		{
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			port = p->acceptor.local_endpoint().port();
		}
		auto t = line_connect(tcp_target(port));
		CHECK_FALSE(t.has_value());
	}
}

#ifndef _WIN32
TEST_SUITE("line transport: local socket") {
	using local = ba::local::stream_protocol;

	static std::string socket_path() {
		return line_client_test::socket_path("line_transport");
	}

	TEST_CASE("local_socket_path_fits: the limit of sun_path") {
		const size_t room = sizeof(sockaddr_un{}.sun_path) - 1;
		CHECK_FALSE(local_socket_path_fits(""));
		CHECK(local_socket_path_fits("/tmp/x.sock"));
		CHECK(local_socket_path_fits("/" + std::string(room - 1, 'x')));
		CHECK_FALSE(local_socket_path_fits("/" + std::string(room, 'x')));
	}

	TEST_CASE("one line each way and a second line") {
		const std::string path = socket_path();
		std::filesystem::remove(path);
		std::string got, second;
		{
			one_peer<local::acceptor> p{ local::endpoint(path) };
			p.start([&got, &second](local::socket& s) {
				ba::streambuf buf;
				got = peer_read(s, buf);
				peer_write(s, "world\n");
				second = peer_read(s, buf);
			});
			auto t = line_connect({ .kind = line_transport_kind::local_socket,
				.path = path });
			REQUIRE(t.has_value());
			auto& link = *t.value();
			CHECK(link.send_line("hello").has_value());
			std::string line;
			CHECK(link.read_line(line) == read_status::ok);
			CHECK(line == "world");
			CHECK(link.send_line("pass").has_value());
			link.close();
		}
		std::filesystem::remove(path);
		CHECK(got == "hello");
		CHECK(second == "pass");
	}
	static connect_target local_target(const std::string& path) {
		return { .kind = line_transport_kind::local_socket, .path = path };
	}

	TEST_CASE("a line end or a NUL in a line is refused, nothing is sent") {
		const std::string path = socket_path();
		std::filesystem::remove(path);
		{
			one_peer<local::acceptor> p{ local::endpoint(path) };
			check_refused_lines(p, local_target(path));
		}
		std::filesystem::remove(path);
	}
	TEST_CASE("the line end: CRLF when set") {
		const std::string path = socket_path();
		std::filesystem::remove(path);
		std::string bytes;
		{
			one_peer<local::acceptor> p{ local::endpoint(path) };
			bytes = sent_bytes(p, connect_target{
				.kind = line_transport_kind::local_socket, .path = path },
				line_end::crlf);
		}
		std::filesystem::remove(path);
		CHECK(bytes == "hello\r\ntok\r\n");
	}
	TEST_CASE("a line over the limit gives too_long, the next line reads") {
		const std::string path = socket_path();
		std::filesystem::remove(path);
		{
			one_peer<local::acceptor> p{ local::endpoint(path) };
			p.start([](local::socket& s) {
				peer_write(s, "0123456789abcdef0123\nshort\n");
			});
			auto t = line_connect(local_target(path), { .max_line = 8 });
			REQUIRE(t.has_value());
			std::string line;
			CHECK(t.value()->read_line(line) == read_status::too_long);
			CHECK(t.value()->read_line(line) == read_status::ok);
			CHECK(line == "short");
		}
		std::filesystem::remove(path);
	}
	TEST_CASE("a closed peer gives closed") {
		const std::string path = socket_path();
		std::filesystem::remove(path);
		{
			one_peer<local::acceptor> p{ local::endpoint(path) };
			p.start([](local::socket& s) {
				error_code ec;
				s.close(ec);
			});
			auto t = line_connect(local_target(path));
			REQUIRE(t.has_value());
			std::string line;
			CHECK(t.value()->read_line(line) == read_status::closed);
		}
		std::filesystem::remove(path);
	}
	TEST_CASE("a read past the timeout gives timeout") {
		const std::string path = socket_path();
		std::filesystem::remove(path);
		{
			one_peer<local::acceptor> p{ local::endpoint(path) };
			p.start([](local::socket& s) { peer_read_all(s); });
			auto t = line_connect(local_target(path),
				{ .timeout_seconds = 1 });
			REQUIRE(t.has_value());
			std::string line;
			CHECK(t.value()->read_line(line) == read_status::timeout);
		}
		std::filesystem::remove(path);
	}
	static line_reads local_reads_after_close(std::string_view text,
		size_t timeout_seconds, size_t count)
	{
		const std::string path = socket_path();
		std::filesystem::remove(path);
		line_reads reads;
		{
			one_peer<local::acceptor> p{ local::endpoint(path) };
			reads = reads_after_close(p, local_target(path), text,
				timeout_seconds, count);
		}
		std::filesystem::remove(path);
		return reads;
	}
	TEST_CASE("a last line with no line end, then closed") {
		check_reads_after_close(local_reads_after_close, last_line,
			last_line_reads());
	}
	TEST_CASE("a read after a short read gives closed") {
		check_reads_after_close(local_reads_after_close, two_lines,
			two_lines_reads());
	}
	TEST_CASE("a line and a last line with no line end, then closed") {
		check_reads_after_close(local_reads_after_close, line_and_last_line,
			two_lines_reads());
	}
	TEST_CASE("a path over the system limit names the path") {
		const std::string path = "/tmp/" + std::string(200, 'x');
		auto t = line_connect({ .kind = line_transport_kind::local_socket,
			.path = path });
		REQUIRE_FALSE(t.has_value());
		std::ostringstream os;
		t.report().print(os, term::colors(false));
		CHECK(os.str().find("over the system limit") != std::string::npos);
		CHECK(os.str().find(path) != std::string::npos);
	}
	// Every byte of the next connection on @p listener until it closes. The
	// Asio accept on macOS refuses a connection whose client closed already
	// (EINVAL from SO_NOSIGPIPE), so this accept is a plain accept(2).
	static std::string accept_read_all(int listener) {
		const int fd = ::accept(listener, nullptr, nullptr);
		if (fd < 0) return "<accept error " + std::to_string(errno) + ">";
		std::string bytes;
		char buf[256];
		ssize_t n = 0;
		while ((n = ::read(fd, buf, sizeof buf)) > 0)
			bytes.append(buf, static_cast<size_t>(n));
		::close(fd);
		return bytes;
	}
	static connect_target expecting(const std::string& path,
		std::string user)
	{
		connect_target t = local_target(path);
		t.server_user = std::move(user);
		return t;
	}
	TEST_CASE("a server of the expected user passes") {
		const std::string path = socket_path();
		std::filesystem::remove(path);
		std::string got;
		{
			one_peer<local::acceptor> p{ local::endpoint(path) };
			p.start([&got](local::socket& s) {
				ba::streambuf buf;
				got = peer_read(s, buf);
			});
			auto t = line_connect(expecting(path,
				std::to_string(::geteuid())));
			REQUIRE(t.has_value());
			CHECK(t.value()->send_line("hello").has_value());
			CHECK(p.wait_accepted());
			t.value()->close();
		}
		std::filesystem::remove(path);
		CHECK(got == "hello");
	}
	TEST_CASE("a server of another user is refused, the client sends nothing") {
		const std::string path = socket_path();
		std::filesystem::remove(path);
		const std::string other = std::to_string(
			static_cast<uint64_t>(::geteuid()) + 1);
		std::string bytes = "<none>";
		diagnostics::result<std::unique_ptr<line_transport>> t;
		{
			one_peer<local::acceptor> p{ local::endpoint(path) };
			p.thread = std::thread([&bytes, &p] {
				bytes = accept_read_all(p.acceptor.native_handle());
			});
			t = line_connect(expecting(path, other));
		}
		std::filesystem::remove(path);
		REQUIRE_FALSE(t.has_value());
		INFO(bytes);
		CHECK(bytes.empty());
		std::ostringstream os;
		t.report().print(os, term::colors(false));
		CHECK(os.str().find(parser_strings::messages::net_server_user_refused)
			!= std::string::npos);
		CHECK(os.str().find(path) != std::string::npos);
		CHECK(os.str().find(other) != std::string::npos);
	}
	TEST_CASE("an expected user that is no decimal user id is invalid") {
		for (const char* user : { "root", "-1", "1x", " 1", "4294967295",
				"18446744073709551616" }) {
			auto t = line_connect(expecting(socket_path(), user));
			REQUIRE_FALSE(t.has_value());
			std::ostringstream os;
			t.report().print(os, term::colors(false));
			CHECK(os.str().find(parser_strings::messages::net_bad_server_user)
				!= std::string::npos);
		}
	}
}
#endif

TEST_SUITE("line transport: pipe name") {
	TEST_CASE("is_local_pipe_name: the form \\\\.\\pipe\\<name>") {
		CHECK(is_local_pipe_name("\\\\.\\pipe\\x"));
		CHECK(is_local_pipe_name("\\\\.\\PIPE\\tgf_1"));
		CHECK(is_local_pipe_name("\\\\.\\pipe\\a.b_c-D9"));
		CHECK(is_local_pipe_name("\\\\.\\pipe\\a.b"));
		CHECK_FALSE(is_local_pipe_name(""));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\"));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\a\\b"));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\a/b"));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\x/../../C:/x"));
		CHECK_FALSE(is_local_pipe_name("//./pipe/x"));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\a:b"));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\caf\xc3\xa9"));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\."));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\.."));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\x."));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\x.."));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipe\\..."));
		CHECK_FALSE(is_local_pipe_name(
			std::string_view("\\\\.\\pipe\\a\0b", 12)));
		CHECK_FALSE(is_local_pipe_name("\\\\host\\pipe\\x"));
		CHECK_FALSE(is_local_pipe_name("\\\\.\\pipes\\x"));
		CHECK_FALSE(is_local_pipe_name("C:\\pipe\\x"));
		CHECK_FALSE(is_local_pipe_name("/tmp/x.sock"));
	}
}

#ifdef _WIN32
TEST_SUITE("line transport: named pipe") {
	static std::string pipe_name(const char* tag) {
		return std::string("\\\\.\\pipe\\line_transport_") + tag + "_"
			+ std::to_string(::GetCurrentProcessId());
	}

	// One pipe instance of this process. A client can open it at once.
	struct pipe_server {
		HANDLE h;
		explicit pipe_server(const std::string& name)
			: h(::CreateNamedPipeA(name.c_str(), PIPE_ACCESS_DUPLEX,
				PIPE_TYPE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, nullptr)) {}
		~pipe_server() { if (h != INVALID_HANDLE_VALUE) ::CloseHandle(h); }
		pipe_server(const pipe_server&) = delete;
		pipe_server& operator=(const pipe_server&) = delete;
		// The bytes that wait in the pipe, with no wait for more.
		DWORD waiting() const {
			DWORD avail = 0;
			if (!::PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr))
				return 0;
			return avail;
		}
	};

	static std::string report_text(
		const diagnostics::result<std::unique_ptr<line_transport>>& t)
	{
		std::ostringstream os;
		t.report().print(os, term::colors(false));
		return os.str();
	}

	TEST_CASE("a path that is no pipe name names the form") {
		auto t = line_connect({ .kind = line_transport_kind::local_socket,
			.path = "C:\\temp\\line_transport" });
		REQUIRE_FALSE(t.has_value());
		const std::string text = report_text(t);
		CHECK(text.find(parser_strings::messages::net_pipe_name_form)
			!= std::string::npos);
		CHECK(text.find("C:\\temp\\line_transport") != std::string::npos);
	}
	TEST_CASE("a server of the same user passes") {
		const std::string name = pipe_name("same");
		pipe_server s(name);
		REQUIRE(s.h != INVALID_HANDLE_VALUE);
		auto t = line_connect({ .kind = line_transport_kind::local_socket,
			.path = name });
		REQUIRE(t.has_value());
		CHECK(t.value()->send_line("hello").has_value());
		char buf[16] = {};
		DWORD n = 0;
		CHECK(::ReadFile(s.h, buf, 6, &n, nullptr));
		CHECK(std::string(buf, n) == "hello\n");
		t.value()->close();
	}
	TEST_CASE("a server of another user is refused, the server gets no byte") {
		const std::string name = pipe_name("other");
		pipe_server s(name);
		REQUIRE(s.h != INVALID_HANDLE_VALUE);
		connect_target target{ .kind = line_transport_kind::local_socket,
			.path = name };
		target.server_user = "S-1-5-18";
		auto t = line_connect(target);
		REQUIRE_FALSE(t.has_value());
		CHECK(s.waiting() == 0);
		const std::string text = report_text(t);
		CHECK(text.find(parser_strings::messages::net_server_user_refused)
			!= std::string::npos);
		CHECK(text.find(name) != std::string::npos);
		CHECK(text.find("S-1-5-18") != std::string::npos);
	}
	TEST_CASE("an expected user that is no SID text is invalid") {
		const std::string name = pipe_name("bad");
		for (const std::string& user : { std::string("root"),
				std::string("1000"), std::string("S-1-5-18\0x", 10) }) {
			connect_target target{ .kind = line_transport_kind::local_socket,
				.path = name };
			target.server_user = user;
			auto t = line_connect(target);
			REQUIRE_FALSE(t.has_value());
			CHECK(report_text(t).find(
					parser_strings::messages::net_bad_server_user)
				!= std::string::npos);
		}
	}
}
#endif

TEST_SUITE("line transport: websocket") {
	TEST_CASE("a WebSocket with no host is invalid") {
		auto r = line_connect({ .kind = line_transport_kind::websocket });
		REQUIRE_FALSE(r.has_value());
		const auto& rep = r.report();
		REQUIRE(rep.nodes().size() == 1);
		CHECK(rep.nodes()[0].tag == diagnostics::code::invalid_argument);
		CHECK(rep.str(rep.nodes()[0].key)
			== parser_strings::messages::net_bad_address);
	}
	TEST_CASE("an echo server round trips two lines") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			beast::websocket::stream<tcp::socket> ws(std::move(s));
			error_code ec;
			ws.accept(ec);
			if (ec) return;
			for (;;) {
				beast::flat_buffer buf;
				ws.read(buf, ec);
				if (ec) return;
				ws.text(ws.got_text());
				ws.write(buf.data(), ec);
				if (ec) return;
			}
		});
		auto t = line_connect({ .kind = line_transport_kind::websocket,
			.host = "127.0.0.1", .port = p->acceptor.local_endpoint().port(),
			.ws_path = "/" });
		REQUIRE(t.has_value());
		auto& link = *t.value();
		std::string line;
		CHECK(link.send_line("{\"cmd\":\"ping\"}").has_value());
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "{\"cmd\":\"ping\"}");
		CHECK(link.send_line("tok").has_value());
		CHECK(link.read_line(line) == read_status::ok);
		CHECK(line == "tok");
		link.close();
	}
	TEST_CASE("CRLF adds no line end to a message") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		std::string got, second;
		p->start([&got, &second](tcp::socket& s) {
			beast::websocket::stream<tcp::socket> ws(std::move(s));
			error_code ec;
			ws.accept(ec);
			if (ec) return;
			beast::flat_buffer buf;
			ws.read(buf, ec);
			if (ec) return;
			got = beast::buffers_to_string(buf.data());
			buf.clear();
			ws.read(buf, ec);
			if (!ec) second = beast::buffers_to_string(buf.data());
		});
		line_limits limits;
		limits.line_end = line_end::crlf;
		auto t = line_connect({ .kind = line_transport_kind::websocket,
			.host = "127.0.0.1", .port = p->acceptor.local_endpoint().port(),
			.ws_path = "/" }, limits);
		REQUIRE(t.has_value());
		CHECK(t.value()->send_line("ping").has_value());
		CHECK(t.value()->send_line("tok").has_value());
		p.reset();
		t.value()->close();
		CHECK(got == "ping");
		CHECK(second == "tok");
	}
	TEST_CASE("a substring view is one message of its own bytes") {
		std::string got;
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([&got](tcp::socket& s) {
			beast::websocket::stream<tcp::socket&> ws(s);
			error_code ec;
			ws.accept(ec);
			if (ec) return;
			beast::flat_buffer buf;
			ws.read(buf, ec);
			if (!ec) got = beast::buffers_to_string(buf.data());
		});
		auto t = line_connect({ .kind = line_transport_kind::websocket,
			.host = "127.0.0.1", .port = p->acceptor.local_endpoint().port(),
			.ws_path = "/" });
		REQUIRE(t.has_value());
		const std::string text = "{\"cmd\":\"ping\"} tail";
		CHECK(t.value()->send_line(std::string_view(text).substr(0, 14)).has_value());
		p.reset();
		t.value()->close();
		CHECK(got == "{\"cmd\":\"ping\"}");
	}
	TEST_CASE("a close frame gives closed") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			beast::websocket::stream<tcp::socket&> ws(s);
			error_code ec;
			ws.accept(ec);
			if (!ec) ws.close(beast::websocket::close_code::normal, ec);
		});
		auto t = line_connect({ .kind = line_transport_kind::websocket,
			.host = "127.0.0.1", .port = p->acceptor.local_endpoint().port(),
			.ws_path = "/" });
		REQUIRE(t.has_value());
		std::string line;
		CHECK(t.value()->read_line(line) == read_status::closed);
	}
	TEST_CASE("a read past the timeout gives timeout") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			beast::websocket::stream<tcp::socket&> ws(s);
			error_code ec;
			ws.accept(ec);
			beast::flat_buffer buf;
			while (!ec) ws.read(buf, ec);
		});
		auto t = line_connect({ .kind = line_transport_kind::websocket,
			.host = "127.0.0.1", .port = p->acceptor.local_endpoint().port(),
			.ws_path = "/" }, { .timeout_seconds = 1 });
		REQUIRE(t.has_value());
		std::string line;
		CHECK(t.value()->read_line(line) == read_status::timeout);
	}
	TEST_CASE("a message over the limit gives too_long") {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([](tcp::socket& s) {
			beast::websocket::stream<tcp::socket&> ws(s);
			error_code ec;
			ws.accept(ec);
			if (ec) return;
			ws.text(true);
			ws.write(ba::buffer(std::string("0123456789abcdef")), ec);
			// read on, so the close of the client gets its answer
			beast::flat_buffer buf;
			while (!ec) ws.read(buf, ec);
		});
		auto t = line_connect({ .kind = line_transport_kind::websocket,
			.host = "127.0.0.1", .port = p->acceptor.local_endpoint().port(),
			.ws_path = "/" }, { .max_line = 8 });
		REQUIRE(t.has_value());
		std::string line;
		CHECK(t.value()->read_line(line) == read_status::too_long);
	}
}
