// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_transport.h"
#include "parser_strings.h"
#include "line_send_check.h"
#include "net/line_client_test.h"
#include "net/line_test_peer.h"

// A sanitizer brings its own pthread_create, so a test that replaces it
// needs a build with no sanitizer.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#	define TEST_SANITIZER_BUILD
#elif defined(__has_feature)
#	if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) \
		|| __has_feature(memory_sanitizer)
#		define TEST_SANITIZER_BUILD
#	endif
#endif

// Only AddressSanitizer has the leak check. ThreadSanitizer and qemu have a
// thread of their own, so a count of the threads is never 1 there.
#if defined(__SANITIZE_ADDRESS__)
#	define TEST_LEAK_CHECK
#elif defined(__has_feature)
#	if __has_feature(address_sanitizer)
#		define TEST_LEAK_CHECK
#	endif
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __GLIBC__
#include <dlfcn.h>
#include <netdb.h>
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

#include <openssl/aead.h>
#include <openssl/bio.h>
#include <openssl/hkdf.h>
#include <openssl/nid.h>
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

// Two time limits past the latest time of the clock, and a limit a few
// seconds before that time.
static std::vector<size_t> limits_at_clock_end() {
	using clock = std::chrono::steady_clock;
	using std::chrono::duration_cast, std::chrono::seconds;
	const auto left = duration_cast<seconds>(
		clock::time_point::max() - clock::now()).count();
	return { std::numeric_limits<size_t>::max(),
		static_cast<size_t>(
			duration_cast<seconds>(clock::duration::max()).count()),
		static_cast<size_t>(left - 5) };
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
	// Reads until the client ends. True when it sent a close_notify, which
	// gets its answer.
	bool answer_close() {
		char data[256];
		while (drive([&] {
			return SSL_read(ssl, data, static_cast<int>(sizeof data));
		})) {}
		if (!(SSL_get_shutdown(ssl) & SSL_RECEIVED_SHUTDOWN)) return false;
		shutdown();
		return true;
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
		CHECK(link.peer_closed());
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

#ifdef __GLIBC__
// The name lookup of the hosts that end in ".test". The getaddrinfo of this
// program replaces the one of the system library, also for Asio.
namespace lookup_double {

static std::mutex m;
static std::condition_variable cv;
static std::chrono::milliseconds delay{ 0 };
// the time of the names that start with "hang"
static std::chrono::milliseconds hang{ 0 };
static bool released = false;
static size_t running = 0;
static size_t peak = 0;
static size_t threads = 0;
static std::vector<std::string> asked;

// Counts a lookup thread until its end. line_connect gives the place of a
// lookup free only after getaddrinfo returns, so the end of the lookup in
// this double is too early.
struct thread_count {
	thread_count() {
		const std::lock_guard lock(m);
		++threads;
	}
	~thread_count() {
		const std::lock_guard lock(m);
		--threads;
		cv.notify_all();
	}
	thread_count(const thread_count&) = delete;
	thread_count& operator=(const thread_count&) = delete;
};

using lookup_fn = int (*)(const char*, const char*, const addrinfo*,
	addrinfo**);

static int real(const char* host, const char* port, const addrinfo* hints,
	addrinfo** res)
{
	static const auto next = reinterpret_cast<lookup_fn>(
		::dlsym(RTLD_NEXT, "getaddrinfo"));
	return next(host, port, hints, res);
}

// "two.test" has two addresses. Each other name is not found. A name that
// starts with "sleep" waits 3 s and uses no shared state, so a process can
// end during that lookup.
static int answer(const char* host, const char* port, const addrinfo* hints,
	addrinfo** res)
{
	if (std::string_view(host).starts_with("sleep")) {
		std::this_thread::sleep_for(std::chrono::seconds(3));
		return EAI_NONAME;
	}
	static thread_local const thread_count counted;
	{
		std::unique_lock lock(m);
		++running;
		peak = std::max(peak, running);
		asked.emplace_back(host);
		cv.wait_for(lock, std::string_view(host).starts_with("hang")
			? hang : delay, [] { return released; });
	}
	int rc = EAI_NONAME;
	if (std::string_view(host) == "two.test") {
		rc = real("127.0.0.2", port, hints, res);
		if (rc == 0) {
			addrinfo* last = *res;
			while (last->ai_next) last = last->ai_next;
			rc = real("127.0.0.1", port, hints, &last->ai_next);
		}
	}
	const std::lock_guard lock(m);
	--running;
	cv.notify_all();
	return rc;
}

// The lookups that run now.
static size_t running_now() {
	const std::lock_guard lock(m);
	return running;
}

// The most lookups that ran at the same time since the start of the case.
static size_t peak_now() {
	const std::lock_guard lock(m);
	return peak;
}

// The count of the lookups of @p host since the start of the case.
static size_t asked_for(std::string_view host) {
	const std::lock_guard lock(m);
	return static_cast<size_t>(std::ranges::count(asked, host));
}

// Sets the time of each lookup, and of each "hang" name to @p h. The end
// waits for the lookup threads, so no later connect joins an old lookup.
struct slow {
	explicit slow(std::chrono::milliseconds d)
		: slow(d, d) {}
	slow(std::chrono::milliseconds d, std::chrono::milliseconds h) {
		const std::lock_guard lock(m);
		delay = d;
		hang = h;
		released = false;
		peak = 0;
		asked.clear();
	}
	~slow() {
		std::unique_lock lock(m);
		released = true;
		cv.notify_all();
		CHECK(cv.wait_for(lock, std::chrono::seconds(10),
			[] { return threads == 0; }));
		delay = std::chrono::milliseconds(0);
		hang = std::chrono::milliseconds(0);
	}
};

} // namespace lookup_double

extern "C" int getaddrinfo(const char* host, const char* port,
	const addrinfo* hints, addrinfo** res)
{
	// A read of an IP address asks no name service, as in the system library.
	const bool numeric = hints && (hints->ai_flags & AI_NUMERICHOST);
	if (host && !numeric && std::string_view(host).ends_with(".test"))
		return lookup_double::answer(host, port, hints, res);
	return lookup_double::real(host, port, hints, res);
}

#ifndef TEST_SANITIZER_BUILD
// A failed start of a thread. The pthread_create of this program replaces
// the one of the system library, also for std::thread. A sanitizer needs its
// own one, so its build has no such case.
namespace thread_start_double {

// True makes each thread start of this thread fail as at the task limit.
static thread_local bool refuse = false;

struct refused {
	refused() { refuse = true; }
	~refused() { refuse = false; }
	refused(const refused&) = delete;
	refused& operator=(const refused&) = delete;
};

} // namespace thread_start_double

extern "C" int pthread_create(pthread_t* thread, const pthread_attr_t* attr,
	void* (*start)(void*), void* arg) noexcept
{
	if (thread_start_double::refuse) return EAGAIN;
	using start_fn = int (*)(pthread_t*, const pthread_attr_t*,
		void* (*)(void*), void*);
	static const auto next = reinterpret_cast<start_fn>(
		::dlsym(RTLD_NEXT, "pthread_create"));
	return next(thread, attr, start, arg);
}
#endif

// Listeners on one port of 127.0.0.1 and 127.0.0.2 with a full accept
// queue, so a connect gets no answer. They close after 4 s at most. That
// time bounds a connect that misses its end.
struct full_listeners {
	ba::io_context io;
	std::vector<tcp::acceptor> listeners;
	std::vector<tcp::socket> fill;
	std::promise<void> ended;
	std::thread closer;
	uint16_t port = 0;

	full_listeners() {
		for (const char* address : { "127.0.0.1", "127.0.0.2" }) {
			tcp::acceptor a(io);
			const tcp::endpoint ep(ba::ip::make_address(address), port);
			a.open(ep.protocol());
			a.bind(ep);
			a.listen(0);
			port = a.local_endpoint().port();
			listeners.push_back(std::move(a));
			// more connects than the queue takes
			for (int i = 0; i != 4; ++i) {
				tcp::socket s(io);
				s.open(ep.protocol());
				s.native_non_blocking(true);
				// The connect of Asio waits also on such a socket.
				const auto to = listeners.back().local_endpoint();
				::connect(s.native_handle(), to.data(),
					static_cast<socklen_t>(to.size()));
				fill.push_back(std::move(s));
			}
		}
		closer = std::thread([this] {
			ended.get_future().wait_for(std::chrono::seconds(4));
			listeners.clear();
		});
	}
	full_listeners(const full_listeners&) = delete;
	full_listeners& operator=(const full_listeners&) = delete;
	~full_listeners() {
		ended.set_value();
		closer.join();
	}
};

TEST_SUITE("line transport: connect time limit") {
	using namespace std::chrono_literals;
	using clock = std::chrono::steady_clock;

	// Connects to @p host and checks the error and the time.
	static void check_connect_ends(const std::string& host, uint16_t port,
		size_t seconds, std::string_view message, clock::duration from,
		clock::duration to)
	{
		for (const auto kind : { line_transport_kind::tcp,
				line_transport_kind::websocket }) {
			CAPTURE(static_cast<int>(kind));
			const auto t0 = clock::now();
			auto t = line_connect({ .kind = kind, .host = host,
				.port = port, .ws_path = "/" },
				{ .connect_timeout_seconds = seconds });
			const auto took = clock::now() - t0;
			REQUIRE_FALSE(t.has_value());
			const auto& rep = t.report();
			REQUIRE(rep.nodes().size() == 1);
			CHECK(rep.str(rep.nodes()[0].key) == message);
			CHECK(took >= from);
			CHECK(took < to);
		}
	}

	TEST_CASE("one address that gives no answer") {
		full_listeners full;
		check_connect_ends("127.0.0.1", full.port, 1,
			parser_strings::messages::connect_server_failed, 900ms, 2500ms);
	}
	TEST_CASE("each of two addresses gives no answer") {
		const lookup_double::slow lookup(0ms);
		full_listeners full;
		check_connect_ends("two.test", full.port, 1,
			parser_strings::messages::connect_server_failed, 900ms, 2500ms);
	}
	TEST_CASE("a lookup slower than the limit") {
		const lookup_double::slow lookup(4s);
		check_connect_ends("two.test", 1, 1,
			parser_strings::messages::connect_resolve_failed, 900ms, 2500ms);
	}
	TEST_CASE("a lookup just before the limit leaves no new time") {
		const lookup_double::slow lookup(1800ms);
		full_listeners full;
		const auto t0 = clock::now();
		auto t = line_connect({ .kind = line_transport_kind::tcp,
			.host = "two.test", .port = full.port },
			{ .connect_timeout_seconds = 2 });
		const auto took = clock::now() - t0;
		CHECK_FALSE(t.has_value());
		CHECK(took >= 1900ms);
		CHECK(took < 3300ms);
	}
	TEST_CASE("an unknown name") {
		check_connect_ends("none.test", 1, 5,
			parser_strings::messages::connect_resolve_failed, 0ms, 2500ms);
	}
	TEST_CASE("a slow lookup, then the second address takes the connection") {
		// 0 and a limit past the end of the clock wait with no limit
		auto limits = limits_at_clock_end();
		limits.insert(limits.end(), { size_t{ 0 }, size_t{ 10 } });
		for (const size_t seconds : limits) {
			CAPTURE(seconds);
			const lookup_double::slow lookup(200ms);
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			p->start([](tcp::socket& s) { peer_write(s, "hi\n"); });
			auto t = line_connect({ .kind = line_transport_kind::tcp,
				.host = "two.test",
				.port = p->acceptor.local_endpoint().port() },
				{ .connect_timeout_seconds = seconds });
			REQUIRE(t.has_value());
			std::string line;
			CHECK(t.value()->read_line(line) == read_status::ok);
			CHECK(line == "hi");
		}
	}
}

TEST_SUITE("line transport: lookup cap") {
	using namespace std::chrono_literals;
	using clock = std::chrono::steady_clock;
	using line_result = diagnostics::result<std::unique_ptr<line_transport>>;

	static connect_target tcp_host(const std::string& host, uint16_t port) {
		return { .kind = line_transport_kind::tcp, .host = host,
			.port = port };
	}

	// The message of the one error of @p t.
	static std::string error_of(const line_result& t) {
		const auto& rep = t.report();
		REQUIRE(rep.nodes().size() == 1);
		return std::string(rep.str(rep.nodes()[0].key));
	}

	// Starts @p n connects at once to "hang0.test", "hang1.test" and so on,
	// with a limit of 1 s. Each ends at its limit, and its lookup still runs.
	static void hang_lookups(size_t n) {
		std::vector<std::future<std::string>> ends;
		for (size_t i = 0; i != n; ++i)
			ends.push_back(std::async(std::launch::async, [i] {
				auto t = line_connect(tcp_host(
					"hang" + std::to_string(i) + ".test", 1),
					{ .connect_timeout_seconds = 1 });
				return t.has_value() ? std::string() : error_of(t);
			}));
		for (auto& e : ends)
			CHECK(e.get() == parser_strings::messages::connect_resolve_failed);
		CHECK(lookup_double::running_now() == n);
	}

	// A listener on @p address that takes connects with no accept.
	struct listener {
		explicit listener(const char* address = "127.0.0.1")
			: a(io, tcp::endpoint(ba::ip::make_address(address), 0)) {}
		ba::io_context io;
		tcp::acceptor a;
		uint16_t port() const { return a.local_endpoint().port(); }
	};

	TEST_CASE("a full cap ends a connect at its own limit") {
		const lookup_double::slow lookup(0ms, 4s);
		hang_lookups(line_lookup_cap);
		const auto t0 = clock::now();
		auto t = line_connect(tcp_host("two.test", 1),
			{ .connect_timeout_seconds = 1 });
		const auto took = clock::now() - t0;
		REQUIRE_FALSE(t.has_value());
		CHECK(error_of(t) == parser_strings::messages::connect_resolve_failed);
		CHECK(took >= 900ms);
		CHECK(took < 2500ms);
		CHECK(lookup_double::asked_for("two.test") == 0);
		CHECK(lookup_double::peak_now() == line_lookup_cap);
	}
	TEST_CASE("an IP address connects with the cap full") {
		const lookup_double::slow lookup(0ms, 4s);
		hang_lookups(line_lookup_cap);
		listener v4;
		std::vector<std::pair<std::string, uint16_t>> hosts{
			{ "127.0.0.1", v4.port() },
			// the system reads this short form as 127.0.0.1, as its lookup does
			{ "127.1", v4.port() } };
		std::optional<listener> v6;
		try {
			v6.emplace("::1");
		} catch (const boost::system::system_error&) {
			MESSAGE("no IPv6 loopback: the IPv6 hosts are left out");
		}
		if (v6) hosts.insert(hosts.end(),
			{ { "::1", v6->port() }, { "::1%1", v6->port() } });
		for (const auto& [host, port] : hosts) {
			CAPTURE(host);
			const auto t0 = clock::now();
			auto t = line_connect(tcp_host(host, port),
				{ .connect_timeout_seconds = 2 });
			CHECK(t.has_value());
			CHECK(clock::now() - t0 < 500ms);
		}
		CHECK(lookup_double::peak_now() == line_lookup_cap);
	}
	TEST_CASE("a host that is no IP address waits for a place") {
		// The lookups hang past the end of the case, so no host below gets
		// a place and asks the name service of the system.
		const lookup_double::slow lookup(0ms, 10s);
		hang_lookups(line_lookup_cap);
		listener l;
		// A name, no address, and an address with a zone that the system
		// does not know.
		for (const std::string host : { "localhost", "999.0.0.1",
				"::1%nosuch" }) {
			CAPTURE(host);
			const auto t0 = clock::now();
			auto t = line_connect(tcp_host(host, l.port()),
				{ .connect_timeout_seconds = 1 });
			const auto took = clock::now() - t0;
			REQUIRE_FALSE(t.has_value());
			CHECK(error_of(t)
				== parser_strings::messages::connect_resolve_failed);
			CHECK(took >= 900ms);
			CHECK(took < 2500ms);
		}
		CHECK(lookup_double::peak_now() == line_lookup_cap);
	}
	TEST_CASE("the cap minus one leaves a place") {
		const lookup_double::slow lookup(0ms, 4s);
		hang_lookups(line_lookup_cap - 1);
		listener l;
		const auto t0 = clock::now();
		auto t = line_connect(tcp_host("two.test", l.port()),
			{ .connect_timeout_seconds = 2 });
		CHECK(t.has_value());
		CHECK(clock::now() - t0 < 1500ms);
		CHECK(lookup_double::peak_now() == line_lookup_cap);
	}
	TEST_CASE("two connects to the same host and port share one lookup") {
		const lookup_double::slow lookup(500ms, 4s);
		// the shared lookup needs no place
		hang_lookups(line_lookup_cap - 1);
		listener l;
		const auto connect = [&l] {
			return line_connect(tcp_host("two.test", l.port()),
				{ .connect_timeout_seconds = 3 }).has_value();
		};
		auto first = std::async(std::launch::async, connect);
		auto second = std::async(std::launch::async, connect);
		CHECK(first.get());
		CHECK(second.get());
		CHECK(lookup_double::asked_for("two.test") == 1);
	}
	// A peer on its own port that sends @p name, so a reader knows the port
	// of its connect.
	static std::unique_ptr<tcp_peer> named_peer(const std::string& name) {
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->start([name](tcp::socket& s) { peer_write(s, name + "\n"); });
		return p;
	}

	// The line that a connect to "two.test" on the port of @p p reads. The
	// read has a limit, as a connect to a wrong port gets no line.
	static std::string line_from(const tcp_peer& p, size_t seconds) {
		auto t = line_connect(tcp_host("two.test",
			p.acceptor.local_endpoint().port()),
			{ .timeout_seconds = 2, .connect_timeout_seconds = seconds });
		if (!t.has_value()) return "no connect";
		std::string line;
		if (t.value()->read_line(line) != read_status::ok) return "no line";
		return line;
	}

	TEST_CASE("two ports of one host share one lookup, each its own port") {
		const lookup_double::slow lookup(500ms);
		const auto a = named_peer("a");
		const auto b = named_peer("b");
		auto from_a = std::async(std::launch::async,
			[&a] { return line_from(*a, 3); });
		auto from_b = std::async(std::launch::async,
			[&b] { return line_from(*b, 3); });
		CHECK(from_a.get() == "a");
		CHECK(from_b.get() == "b");
		CHECK(lookup_double::asked_for("two.test") == 1);
	}
	TEST_CASE("one host on a new port takes no new place in a full cap") {
		const lookup_double::slow lookup(1500ms, 4s);
		hang_lookups(line_lookup_cap - 1);
		const auto a = named_peer("a");
		const auto b = named_peer("b");
		auto from_a = std::async(std::launch::async,
			[&a] { return line_from(*a, 3); });
		// the lookup of "two.test" takes the last place
		const auto full_by = clock::now() + 1s;
		while (lookup_double::running_now() != line_lookup_cap
				&& clock::now() < full_by)
			std::this_thread::sleep_for(5ms);
		REQUIRE(lookup_double::running_now() == line_lookup_cap);
		const auto t0 = clock::now();
		CHECK(line_from(*b, 3) == "b");
		// A place of its own comes only at the end of the shared lookup,
		// and a lookup of its own then takes 1.5 s more.
		CHECK(clock::now() - t0 < 2000ms);
		CHECK(from_a.get() == "a");
		CHECK(lookup_double::asked_for("two.test") == 1);
		CHECK(lookup_double::peak_now() == line_lookup_cap);
	}
	TEST_CASE("a failed lookup gives its error to each port") {
		const lookup_double::slow lookup(500ms);
		const auto connect = [](uint16_t port) {
			auto t = line_connect(tcp_host("none.test", port),
				{ .connect_timeout_seconds = 3 });
			return t.has_value() ? std::string() : error_of(t);
		};
		auto first = std::async(std::launch::async, connect, 1);
		auto second = std::async(std::launch::async, connect, 2);
		CHECK(first.get() == parser_strings::messages::connect_resolve_failed);
		CHECK(second.get() == parser_strings::messages::connect_resolve_failed);
		CHECK(lookup_double::asked_for("none.test") == 1);
	}
	TEST_CASE("with limit 0 a connect waits for a place with no end") {
		// The hung lookups end at 2.5 s, so the connect gets a place then.
		const lookup_double::slow lookup(0ms, 2500ms);
		hang_lookups(line_lookup_cap);
		const auto a = named_peer("a");
		auto from_a = std::async(std::launch::async,
			[&a] { return line_from(*a, 0); });
		CHECK(from_a.wait_for(1s) == std::future_status::timeout);
		REQUIRE(from_a.wait_for(5s) == std::future_status::ready);
		CHECK(from_a.get() == "a");
		CHECK(lookup_double::asked_for("two.test") == 1);
		CHECK(lookup_double::peak_now() == line_lookup_cap);
	}
	TEST_CASE("two connects to other hosts make two lookups") {
		const lookup_double::slow lookup(500ms);
		listener l;
		auto found = std::async(std::launch::async, [&l] {
			return line_connect(tcp_host("two.test", l.port()),
				{ .connect_timeout_seconds = 3 }).has_value();
		});
		auto unknown = std::async(std::launch::async, [&l] {
			auto t = line_connect(tcp_host("none.test", l.port()),
				{ .connect_timeout_seconds = 3 });
			return t.has_value() ? std::string() : error_of(t);
		});
		CHECK(found.get());
		CHECK(unknown.get() == parser_strings::messages::connect_resolve_failed);
		CHECK(lookup_double::asked_for("two.test") == 1);
		CHECK(lookup_double::asked_for("none.test") == 1);
	}
#if defined(__linux__) && defined(TEST_LEAK_CHECK)
	// A thread of an earlier case can still end. A child of fork gets its
	// memory but not the thread, and the leak check then reports the memory.
	static void wait_for_one_thread() {
		const auto threads = [] {
			using entries = std::filesystem::directory_iterator;
			return std::distance(entries("/proc/self/task"), entries());
		};
		const auto end = clock::now() + 5s;
		while (threads() != 1 && clock::now() < end)
			std::this_thread::sleep_for(10ms);
		CHECK(threads() == 1);
	}
#endif

	TEST_CASE("the process ends while a lookup runs") {
#if defined(__linux__) && defined(TEST_LEAK_CHECK)
		wait_for_one_thread();
#endif
		std::cout.flush();
		std::fflush(nullptr);
		const auto t0 = clock::now();
		const pid_t child = ::fork();
		REQUIRE(child >= 0);
		if (child == 0) {
			// The lookup of "sleep.test" takes 3 s, so the exit comes first.
			auto t = line_connect(tcp_host("sleep.test", 1),
				{ .connect_timeout_seconds = 1 });
			std::exit(t.has_value() ? 1 : 0);
		}
		int status = 0;
		pid_t ended = 0;
		while ((ended = ::waitpid(child, &status, WNOHANG)) == 0
				&& clock::now() - t0 < 10s)
			std::this_thread::sleep_for(20ms);
		if (ended == 0) {
			::kill(child, SIGKILL);
			::waitpid(child, &status, 0);
		}
		CHECK(ended == child);
		CHECK(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 0);
		CHECK(clock::now() - t0 < 2500ms);
	}
#ifndef TEST_SANITIZER_BUILD
	TEST_CASE("a failed thread start gives the error of a failed lookup") {
		const lookup_double::slow lookup(0ms);
		listener l;
		std::optional<line_result> t;
		{
			const thread_start_double::refused no_thread;
			CHECK_NOTHROW(t.emplace(line_connect(tcp_host("two.test",
				l.port()), { .connect_timeout_seconds = 2 })));
		}
		REQUIRE(t);
		REQUIRE_FALSE(t->has_value());
		CHECK(error_of(*t) == parser_strings::messages::connect_resolve_failed);
		CHECK(lookup_double::asked_for("two.test") == 0);
		// the failed start keeps no place
		CHECK(line_connect(tcp_host("two.test", l.port()),
			{ .connect_timeout_seconds = 2 }).has_value());
	}
#endif
}
#endif

#ifdef __linux__
// A listener on a local socket with a full accept queue, so the next connect
// waits. It closes after 4 s at most. That time bounds a connect that misses
// its end.
struct full_local_listener {
	using local = ba::local::stream_protocol;

	ba::io_context io;
	local::acceptor listener{ io };
	local::socket first{ io };
	std::promise<void> ended;
	std::thread closer;
	const std::string path;

	// With @p free_after, the listener then takes both clients and sends
	// "hi" to the second one.
	explicit full_local_listener(
		std::optional<std::chrono::milliseconds> free_after = std::nullopt)
		: path(line_client_test::socket_path("line_transport_full"))
	{
		std::filesystem::remove(path);
		const local::endpoint ep(path);
		listener.open(ep.protocol());
		listener.bind(ep);
		listener.listen(0);
		// a queue of 0 still holds one client
		first.connect(ep);
		closer = std::thread([this, free_after] {
			auto wait = ended.get_future();
			local::socket second(io);
			if (free_after) {
				std::this_thread::sleep_for(*free_after);
				error_code ec;
				local::socket taken(io);
				listener.accept(taken, ec);
				listener.non_blocking(true, ec);
				const auto end = std::chrono::steady_clock::now()
					+ std::chrono::seconds(2);
				do {
					std::this_thread::sleep_for(std::chrono::milliseconds(5));
					listener.accept(second, ec);
				} while (ec && std::chrono::steady_clock::now() < end);
				if (!ec) peer_write(second, "hi\n");
			}
			wait.wait_for(std::chrono::seconds(4));
			error_code ignored;
			listener.close(ignored);
		});
	}
	full_local_listener(const full_local_listener&) = delete;
	full_local_listener& operator=(const full_local_listener&) = delete;
	~full_local_listener() {
		ended.set_value();
		closer.join();
		std::filesystem::remove(path);
	}
	connect_target target() const {
		return { .kind = line_transport_kind::local_socket, .path = path };
	}
};

// Sends SIGUSR1 to the thread of the test each 100 ms, for 3 s at most. The
// handler has no SA_RESTART, so each signal ends a system call that waits.
struct signal_storm {
	struct sigaction old{};
	std::atomic<bool> done{ false };
	std::atomic<size_t> sent{ 0 };
	std::thread sender;

	signal_storm() {
		struct sigaction act{};
		act.sa_handler = [](int) {};
		sigemptyset(&act.sa_mask);
		REQUIRE(::sigaction(SIGUSR1, &act, &old) == 0);
		sender = std::thread([this, to = ::pthread_self()] {
			for (int i = 0; i != 30 && !done; ++i) {
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
				if (!done && ::pthread_kill(to, SIGUSR1) == 0) ++sent;
			}
		});
	}
	signal_storm(const signal_storm&) = delete;
	signal_storm& operator=(const signal_storm&) = delete;
	~signal_storm() {
		done = true;
		sender.join();
		::sigaction(SIGUSR1, &old, nullptr);
	}
};

TEST_SUITE("line transport: local connect time limit") {
	using namespace std::chrono_literals;
	using clock = std::chrono::steady_clock;

	static void check_local_connect_ends(const connect_target& target) {
		const auto t0 = clock::now();
		auto t = line_connect(target, { .connect_timeout_seconds = 1 });
		const auto took = clock::now() - t0;
		REQUIRE_FALSE(t.has_value());
		const auto& rep = t.report();
		REQUIRE(rep.nodes().size() == 1);
		CHECK(rep.str(rep.nodes()[0].key)
			== parser_strings::messages::connect_server_failed);
		CHECK(took >= 900ms);
		CHECK(took < 2500ms);
	}

	TEST_CASE("a full accept queue") {
		full_local_listener full;
		check_local_connect_ends(full.target());
	}
	TEST_CASE("a full accept queue and signals") {
		full_local_listener full;
		signal_storm signals;
		check_local_connect_ends(full.target());
		CHECK(signals.sent >= 5);
	}
	TEST_CASE("an accept queue that gets room takes the connection") {
		// 0 and a limit past the end of the clock wait with no limit
		auto limits = limits_at_clock_end();
		limits.insert(limits.end(), { size_t{ 0 }, size_t{ 10 } });
		for (const size_t seconds : limits) {
			CAPTURE(seconds);
			full_local_listener full{ 300ms };
			const auto t0 = clock::now();
			auto t = line_connect(full.target(), { .timeout_seconds = 2,
				.connect_timeout_seconds = seconds });
			REQUIRE(t.has_value());
			CHECK(clock::now() - t0 >= 250ms);
			std::string line;
			CHECK(t.value()->read_line(line) == read_status::ok);
			CHECK(line == "hi");
		}
	}
}
#endif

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

// What the peer does after its handshake.
enum class peer_act { silent, line, close };

struct stop_read_result {
	read_status status = read_status::ok;
	std::string line;
	std::chrono::steady_clock::duration took{};
	size_t asks = 0;
	// after a stop: the next read and the next send
	read_status next = read_status::ok;
	bool sent_after = true;
	// the peer got a close_notify or a WebSocket close frame
	bool peer_got_close = false;
};

using stop_ms = std::optional<std::chrono::milliseconds>;
static constexpr auto stop_never = std::chrono::milliseconds::max();

// The time limit of one read in a stop test. The stop function turns true at
// the limit, so a wait that spins fails the case with a message.
struct stop_bound {
	std::chrono::steady_clock::time_point end =
		std::chrono::steady_clock::now() + std::chrono::seconds(4);
	std::shared_ptr<std::atomic<bool>> hit =
		std::make_shared<std::atomic<bool>>(false);

	bool reached() const {
		if (std::chrono::steady_clock::now() < end) return false;
		*hit = true;
		return true;
	}
	void check() const {
		CHECK_MESSAGE(!*hit, "the read did not end in its time limit");
	}
};

// One read whose stop function turns true @p stop_after after its start, or
// none for nullopt. @p serve calls acted after its act and gives true for a
// close message of the client. The peer ends after 8 s at most.
template <typename Peer, typename Serve>
static stop_read_result stop_read(Peer& p, const connect_target& target,
	line_limits limits, stop_ms stop_after, peer_act act, Serve serve)
{
	using namespace std::chrono_literals;
	using clock = std::chrono::steady_clock;
	std::promise<void> acted, released;
	auto acted_wait = acted.get_future();
	auto released_wait = released.get_future();
	bool got_close = false;
	p.start([&acted, &released_wait, &got_close, serve, act](auto& s)
		mutable
	{
		// a WebSocket close waits for the answer of the client
		if (act == peer_act::close) acted.set_value();
		got_close = serve(s, act, [&acted, act] {
			if (act != peer_act::close) acted.set_value();
		});
		released_wait.wait_for(8s);
	});
	line_test::wait_on_exit<Peer> peer_end{ p };
	std::unique_ptr<line_transport> held;
	struct release_on_exit {
		std::promise<void>& released;
		bool done = false;
		void now() {
			if (std::exchange(done, true)) return;
			released.set_value();
		}
		~release_on_exit() { now(); }
	} release{ released };
	// the peer answers each close, so this limit only bounds a fault
	limits.close_timeout_seconds = 1;
	auto t = line_connect(target, limits);
	REQUIRE(t.has_value());
	held = std::move(t.value());
	auto& link = *held;
	REQUIRE(acted_wait.wait_for(5s) == std::future_status::ready);
	std::this_thread::sleep_for(20ms);
	auto asks = std::make_shared<std::atomic<size_t>>(0);
	const auto t0 = clock::now();
	const stop_bound bound;
	if (stop_after) {
		const auto from = *stop_after == stop_never
			? clock::time_point::max() : t0 + *stop_after;
		limits.stop = [asks, from, bound] {
			++*asks;
			return clock::now() >= from || bound.reached();
		};
	}
	link.set_limits(limits);
	stop_read_result r;
	r.line = "old";
	r.status = link.read_line(r.line);
	r.took = clock::now() - t0;
	r.asks = *asks;
	bound.check();
	if (r.status == read_status::stopped) {
		std::string next;
		r.next = link.read_line(next);
		r.sent_after = link.send_line("late").has_value();
	}
	release.now();
	held.reset();
	p.wait();
	r.peer_got_close = got_close;
	return r;
}

// A stream has no close message.
template <typename Socket, typename Acted>
static bool stream_serve(Socket& s, peer_act act, Acted acted) {
	if (act == peer_act::line) peer_write(s, "hi\n");
	if (act == peer_act::close) {
		error_code ec;
		// the watchdog of the peer holds a copy of the descriptor, so only
		// a shutdown ends the connection
		s.shutdown(Socket::shutdown_both, ec);
		s.close(ec);
	}
	acted();
	return false;
}

// @p read runs stop_read on one transport with a peer_act, a read timeout
// and a stop_ms. @p notifies: a normal close sends a close message.
template <typename Read>
static void check_stop_cases(bool notifies, Read read) {
	using namespace std::chrono_literals;
	{
		INFO("a stop ends a read with no timeout and closes at once");
		const auto r = read(peer_act::silent, 0, stop_ms{ 200ms });
		CHECK(r.status == read_status::stopped);
		CHECK(r.line.empty());
		CHECK(r.took >= 200ms);
		CHECK(r.took < 1500ms);
		CHECK(r.asks >= 1);
		CHECK(r.next == read_status::closed);
		CHECK_FALSE(r.sent_after);
		CHECK_FALSE(r.peer_got_close);
	}
	{
		INFO("a line that is on the way reads before the first ask");
		const auto r = read(peer_act::line, 0, stop_ms{ 0ms });
		CHECK(r.status == read_status::ok);
		CHECK(r.line == "hi");
	}
	{
		INFO("a stop that stays false keeps ok, timeout and closed");
		auto r = read(peer_act::line, 0, stop_ms{ stop_never });
		CHECK(r.status == read_status::ok);
		CHECK(r.line == "hi");
		// the close at the end of the row is a normal close
		CHECK(r.peer_got_close == notifies);
		r = read(peer_act::silent, 1, stop_ms{ stop_never });
		CHECK(r.status == read_status::timeout);
		CHECK(r.took >= 900ms);
		CHECK(r.took < 3s);
		CHECK(r.asks >= 5);
		r = read(peer_act::close, 0, stop_ms{ stop_never });
		CHECK(r.status == read_status::closed);
		CHECK(r.took < 1s);
	}
	{
		INFO("no stop function keeps timeout and closed");
		auto r = read(peer_act::silent, 1, std::nullopt);
		CHECK(r.status == read_status::timeout);
		CHECK(r.took >= 900ms);
		CHECK(r.took < 3s);
		r = read(peer_act::close, 0, std::nullopt);
		CHECK(r.status == read_status::closed);
		CHECK(r.took < 1s);
	}
}

// The steps of a peer that sends one line fast and stops in its middle.
struct fast_line {
	std::atomic<bool> go{ false }, pause{ false }, released{ false };

	static bool wait_for(const std::atomic<bool>& on,
		std::chrono::seconds limit = std::chrono::seconds(4))
	{
		const auto end = std::chrono::steady_clock::now() + limit;
		while (!on) {
			if (std::chrono::steady_clock::now() >= end) return false;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return true;
	}
	// Calls @p send, which gives false for a lost client, from go to pause.
	// Then the connection stays open and silent for 4 s at most. That time
	// bounds a read that misses its end.
	template <typename Send>
	void run(Send send) {
		if (!wait_for(go)) return;
		const auto end = std::chrono::steady_clock::now()
			+ std::chrono::seconds(4);
		while (!pause && std::chrono::steady_clock::now() < end)
			if (!send()) return;
		wait_for(released);
	}
};

// A read that ends while the peer sends fast. The next step of the read is
// then often complete at the end. @p serve runs fast_line::run.
template <typename Peer, typename Serve>
static void check_fast_line(Peer& p, const connect_target& target,
	line_limits limits, bool by_timeout, Serve serve)
{
	using namespace std::chrono_literals;
	using clock = std::chrono::steady_clock;
	INFO(std::string(by_timeout ? "the timeout ends the read"
		: "a stop ends the read"));
	auto line = std::make_shared<fast_line>();
	p.start([line, serve](auto& s) mutable { serve(s, *line); });
	line_test::wait_on_exit<Peer> peer_end{ p };
	struct release_on_exit {
		fast_line& line;
		~release_on_exit() { line.go = line.pause = line.released = true; }
	} release{ *line };
	limits.max_line = 0;
	limits.timeout_seconds = by_timeout ? 1 : 0;
	limits.close_timeout_seconds = 1;
	auto t = line_connect(target, limits);
	REQUIRE(t.has_value());
	const auto t0 = clock::now();
	// Each wait of the function fills the socket, so the read has data.
	limits.stop = [line, by_timeout, t0] {
		if (by_timeout && clock::now() < t0 + 850ms) return false;
		if (!line->go.exchange(true)) return false;
		std::this_thread::sleep_until(by_timeout ? t0 + 1100ms
			: clock::now() + 20ms);
		line->pause = true;
		return !by_timeout;
	};
	t.value()->set_limits(limits);
	std::string text;
	const read_status status = t.value()->read_line(text);
	const auto took = clock::now() - t0;
	CHECK(line->pause);
	CHECK(status == (by_timeout ? read_status::timeout
		: read_status::stopped));
	CHECK(text.empty());
	CHECK(took < 2500ms);
	CHECK(t.value()->read_line(text) == read_status::closed);
}

// A chunk of a line with no line end.
static const std::string& fast_chunk() {
	static const std::string chunk(256 * 1024, 'x');
	return chunk;
}

template <typename Socket>
static bool fast_send(Socket& s, std::string_view bytes) {
	error_code ec;
	ba::write(s, ba::buffer(bytes.data(), bytes.size()), ec);
	return !ec;
}

// After a flood, the client reads the bytes that wait in the socket buffers.
// A slow machine reads small frames with a payload for seconds.
static constexpr size_t flood_rest_seconds = 30;

// The time limit of the peer starts before the connect. So it also holds the
// connect, the flood of 4 s and the peer_closed calls before the read.
static constexpr std::chrono::seconds flood_peer_limit{
	flood_rest_seconds + 15 };

// A fixed send buffer bounds the frames that wait at the pause on the side
// of the peer.
static constexpr int flood_send_buffer = 64 * 1024;

// A short gap in the flood also ends a poll that has no time bound. One pair
// of calls can miss that fault, so the check takes several pairs. The pause
// before each pair lets the peer fill the socket again.
static void check_flooded_peer_closed(line_transport& t) {
	using namespace std::chrono_literals;
	using clock = std::chrono::steady_clock;
	for (int pair = 0; pair < 4; ++pair) {
		std::this_thread::sleep_for(50ms);
		const auto t0 = clock::now();
		CHECK_FALSE(t.peer_closed());
		CHECK_FALSE(t.peer_closed());
		CHECK(clock::now() - t0 < 1s);
	}
}

// Seals TLS 1.3 records with the keys of a server, so the peer sends records
// that BoringSSL itself does not make. After the first record, the SSL of the
// server cannot write.
struct tls13_record_sealer {
	bssl::ScopedEVP_AEAD_CTX ctx;
	std::array<uint8_t, 12> iv{};
	uint64_t seq = 0;
	size_t overhead = 0;
	bool ready = false;

	explicit tls13_record_sealer(SSL* ssl) {
		bssl::Span<const uint8_t> read, write;
		const SSL_CIPHER* cipher = SSL_get_current_cipher(ssl);
		if (SSL_version(ssl) != TLS1_3_VERSION || !cipher
				|| !bssl::SSL_get_traffic_secrets(ssl, &read, &write))
			return;
		const EVP_AEAD* aead = nullptr;
		switch (SSL_CIPHER_get_cipher_nid(cipher)) {
		case NID_aes_128_gcm: aead = EVP_aead_aes_128_gcm(); break;
		case NID_aes_256_gcm: aead = EVP_aead_aes_256_gcm(); break;
		case NID_chacha20_poly1305:
			aead = EVP_aead_chacha20_poly1305();
			break;
		default: return;
		}
		const EVP_MD* md = SSL_CIPHER_get_handshake_digest(cipher);
		std::vector<uint8_t> key(EVP_AEAD_key_length(aead));
		if (!expand_label(md, write, "key", key.data(), key.size())
				|| !expand_label(md, write, "iv", iv.data(), iv.size()))
			return;
		overhead = EVP_AEAD_max_overhead(aead);
		seq = SSL_get_write_sequence(ssl);
		ready = EVP_AEAD_CTX_init(ctx.get(), aead, key.data(), key.size(),
			EVP_AEAD_DEFAULT_TAG_LENGTH, nullptr) == 1;
	}

	// HKDF-Expand-Label of RFC 8446, section 7.1, with an empty context.
	static bool expand_label(const EVP_MD* md,
		bssl::Span<const uint8_t> secret, std::string_view label,
		uint8_t* out, size_t size)
	{
		std::string info{ static_cast<char>(size >> 8),
			static_cast<char>(size & 0xff),
			static_cast<char>(6 + label.size()) };
		info.append("tls13 ").append(label).push_back('\0');
		return HKDF_expand(out, size, md, secret.data(), secret.size(),
			reinterpret_cast<const uint8_t*>(info.data()), info.size()) == 1;
	}

	// One record of @p type that holds @p body, at most 16 KiB.
	std::string seal(uint8_t type, std::string_view body) {
		std::string inner(body);
		inner.push_back(static_cast<char>(type));
		const size_t size = inner.size() + overhead;
		std::string record{ '\x17', '\x03', '\x03',
			static_cast<char>(size >> 8), static_cast<char>(size & 0xff) };
		record.resize(5 + size);
		auto* bytes = reinterpret_cast<uint8_t*>(record.data());
		std::array<uint8_t, 12> nonce = iv;
		for (size_t i = 0; i < 8; ++i)
			nonce[11 - i] ^= static_cast<uint8_t>(seq >> (8 * i));
		++seq;
		size_t sealed = 0;
		if (EVP_AEAD_CTX_seal(ctx.get(), bytes + 5, &sealed, size,
				nonce.data(), nonce.size(),
				reinterpret_cast<const uint8_t*>(inner.data()), inner.size(),
				bytes, 5) != 1 || sealed != size)
			return {};
		return record;
	}
};

// NewSessionTicket messages of TLS 1.3 for 16 KB at most: the type, the
// length, a lifetime of one hour, the age add, no nonce, a ticket of one
// byte and no extensions. A client takes each, with no limit.
static const std::string& session_tickets() {
	static const std::string tickets = [] {
		using namespace std::string_view_literals;
		constexpr auto ticket = "\x04\x00\x00\x0e" "\x00\x00\x0e\x10"
			"\x00\x00\x00\x00" "\x00" "\x00\x01" "t" "\x00\x00"sv;
		std::string all;
		while (all.size() + ticket.size() <= 16000) all += ticket;
		return all;
	}();
	return tickets;
}

TEST_SUITE("line transport: stop") {
	TEST_CASE("a fast long line holds no end of a read: tcp") {
		for (const bool by_timeout : { false, true }) {
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			check_fast_line(*p,
				tcp_target(p->acceptor.local_endpoint().port()), {},
				by_timeout, [](tcp::socket& s, fast_line& line) {
					line.run([&s] { return fast_send(s, fast_chunk()); });
				});
		}
	}
	TEST_CASE("a fast long line holds no end of a read: TLS") {
		auto context = std::make_shared<ba::ssl::context>(tls_server_context());
		for (const bool by_timeout : { false, true }) {
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			auto target = tcp_target(p->acceptor.local_endpoint().port());
			target.secure = true;
			check_fast_line(*p, target, tls_client_limits(), by_timeout,
				[context](tcp::socket& s, fast_line& line) {
					tls_memory_peer tls(*context, s);
					if (!tls.handshake()) return;
					line.run([&s, &tls] {
						return fast_send(s, tls.seal(fast_chunk()));
					});
				});
		}
	}
#ifndef _WIN32
	TEST_CASE("a fast long line holds no end of a read: local socket") {
		using local = ba::local::stream_protocol;
		const std::string path =
			line_client_test::socket_path("line_transport_fast");
		for (const bool by_timeout : { false, true }) {
			std::filesystem::remove(path);
			one_peer<local::acceptor> p{ local::endpoint(path) };
			check_fast_line(p, { .kind = line_transport_kind::local_socket,
				.path = path }, {}, by_timeout,
				[](local::socket& s, fast_line& line) {
					line.run([&s] { return fast_send(s, fast_chunk()); });
				});
		}
		std::filesystem::remove(path);
	}
#endif
	TEST_CASE("a fast long line holds no end of a read: WebSocket") {
		for (const bool by_timeout : { false, true }) {
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			check_fast_line(*p, { .kind = line_transport_kind::websocket,
				.host = "127.0.0.1",
				.port = p->acceptor.local_endpoint().port(), .ws_path = "/" },
				{}, by_timeout, [](tcp::socket& s, fast_line& line) {
					beast::websocket::stream<tcp::socket&> ws(s);
					error_code ec;
					ws.accept(ec);
					if (ec) return;
					ws.text(true);
					// one message in many frames, with no last frame
					line.run([&ws] {
						error_code lost;
						ws.write_some(false, ba::buffer(fast_chunk()), lost);
						return !lost;
					});
				});
		}
	}
	TEST_CASE("a fast peer holds no peer_closed: WebSocket") {
		using namespace std::chrono_literals;
		using clock = std::chrono::steady_clock;
		using namespace std::string_view_literals;
		struct flood_row {
			std::string_view name, first, frame, last;
			bool has_payload;
		};
		// The frames of a server have no mask: the type, the length, the
		// payload. max_line limits only the payload, so it ends no row.
		// With a long payload, the reader is fast and can empty the socket.
		const std::string payload = std::string("\x00\x10"sv)
			+ std::string(0x10, 'x');
		for (const flood_row& row : {
			flood_row{ "one endless message", "\x01\x01x"sv, payload,
				"\x80\x02hi"sv, true },
			flood_row{ "empty frames of one message", "\x01\x00"sv,
				"\x00\x00"sv, "\x80\x02hi"sv, false },
			flood_row{ "pong frames", ""sv, "\x8a\x00"sv, "\x81\x02hi"sv,
				false } })
		{
			INFO(std::string(row.name));
			const size_t block_size = row.has_payload ? flood_send_buffer
				: 256 * 1024;
			std::string block;
			while (block.size() + row.frame.size() <= block_size)
				block += row.frame;
			auto line = std::make_shared<fast_line>();
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			p->limit = flood_peer_limit;
			p->start([line, row, &block](tcp::socket& s) {
				beast::websocket::stream<tcp::socket&> ws(s);
				error_code ec;
				ws.accept(ec);
				if (!ec && row.has_payload)
					s.set_option(ba::socket_base::send_buffer_size(
						flood_send_buffer), ec);
				if (ec || !fast_send(s, row.first)) return;
				const auto end = clock::now() + 4s;
				line->go = true;
				while (!line->pause && clock::now() < end)
					if (!fast_send(s, block)) return;
				if (fast_send(s, row.last))
					fast_line::wait_for(line->released,
						std::chrono::seconds(flood_rest_seconds));
			});
			line_test::wait_on_exit<tcp_peer> peer_end{ *p };
			struct release_on_exit {
				fast_line& line;
				~release_on_exit() { line.pause = line.released = true; }
			} release{ *line };
			line_limits limits{ .max_line = 0, .timeout_seconds = 3,
				.close_timeout_seconds = 1 };
			auto t = line_connect({ .kind = line_transport_kind::websocket,
				.host = "127.0.0.1",
				.port = p->acceptor.local_endpoint().port(), .ws_path = "/" },
				limits);
			REQUIRE(t.has_value());
			REQUIRE(fast_line::wait_for(line->go));
			check_flooded_peer_closed(*t.value());
			line->pause = true;
			limits.timeout_seconds = flood_rest_seconds;
			t.value()->set_limits(limits);
			std::string text;
			CHECK(t.value()->read_line(text) == read_status::ok);
			CHECK(text.ends_with("hi"));
			CHECK((text.size() > 2) == row.has_payload);
			CHECK(text.find_first_not_of('x') == text.size() - 2);
			// the peer answers no close frame, so it ends before the close
			line->released = true;
		}
	}
	TEST_CASE("a fast peer holds no peer_closed: TLS") {
		using namespace std::chrono_literals;
		using clock = std::chrono::steady_clock;
		auto context = std::make_shared<ba::ssl::context>(tls_server_context());
		auto line = std::make_shared<fast_line>();
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		p->limit = flood_peer_limit;
		p->start([context, line](tcp::socket& s) {
			tls_memory_peer tls(*context, s);
			if (!tls.handshake()) return;
			tls13_record_sealer sealer(tls.ssl);
			if (!sealer.ready) return;
			const auto end = clock::now() + 4s;
			line->go = true;
			while (!line->pause && clock::now() < end) {
				std::string block;
				for (int i = 0; i < 16; ++i) {
					const std::string record =
						sealer.seal(SSL3_RT_HANDSHAKE, session_tickets());
					if (record.empty()) return;
					block += record;
				}
				if (!fast_send(s, block)) return;
			}
			if (fast_send(s, sealer.seal(SSL3_RT_APPLICATION_DATA, "hi\n")))
				fast_line::wait_for(line->released,
					std::chrono::seconds(flood_rest_seconds));
		});
		line_test::wait_on_exit<tcp_peer> peer_end{ *p };
		struct release_on_exit {
			fast_line& line;
			~release_on_exit() { line.pause = line.released = true; }
		} release{ *line };
		auto target = tcp_target(p->acceptor.local_endpoint().port());
		target.secure = true;
		auto limits = tls_client_limits();
		limits.timeout_seconds = 3;
		auto t = line_connect(target, limits);
		REQUIRE(t.has_value());
		REQUIRE_MESSAGE(fast_line::wait_for(line->go),
			"the peer sealed no TLS 1.3 record");
		check_flooded_peer_closed(*t.value());
		line->pause = true;
		limits.timeout_seconds = flood_rest_seconds;
		t.value()->set_limits(limits);
		std::string text;
		CHECK(t.value()->read_line(text) == read_status::ok);
		CHECK(text == "hi");
		// the peer answers no close_notify, so it ends before the close
		line->released = true;
	}
	TEST_CASE("a stop function slower than one tick does not starve the read") {
		using namespace std::chrono_literals;
		using clock = std::chrono::steady_clock;
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		auto steps = std::make_shared<fast_line>();
		p->start([steps](tcp::socket& s) {
			if (!fast_line::wait_for(steps->go)) return;
			peer_write(s, "hi\n");
			fast_line::wait_for(steps->released);
		});
		line_test::wait_on_exit<tcp_peer> peer_end{ *p };
		struct release_on_exit {
			fast_line& steps;
			~release_on_exit() { steps.go = steps.released = true; }
		} release{ *steps };
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()));
		REQUIRE(t.has_value());
		const stop_bound bound;
		line_limits limits;
		limits.stop = [steps, bound] {
			std::this_thread::sleep_for(80ms);
			steps->go = true;
			return bound.reached();
		};
		t.value()->set_limits(limits);
		std::string line;
		const auto t0 = clock::now();
		CHECK(t.value()->read_line(line) == read_status::ok);
		CHECK(line == "hi");
		CHECK(clock::now() - t0 < 1500ms);
		bound.check();
	}
	TEST_CASE("tcp") {
		check_stop_cases(false, [](peer_act act, size_t timeout,
			stop_ms stop)
		{
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			return stop_read(*p, tcp_target(p->acceptor.local_endpoint().port()),
				{ .timeout_seconds = timeout }, stop, act,
				[](tcp::socket& s, peer_act a, auto acted) {
					return stream_serve(s, a, acted);
				});
		});
	}
	TEST_CASE("TLS sends no close_notify after a stop") {
		auto context = std::make_shared<ba::ssl::context>(tls_server_context());
		check_stop_cases(true, [&context](peer_act act, size_t timeout,
			stop_ms stop)
		{
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			auto target = tcp_target(p->acceptor.local_endpoint().port());
			target.secure = true;
			auto limits = tls_client_limits();
			limits.timeout_seconds = timeout;
			return stop_read(*p, target, limits, stop, act,
				[context](tcp::socket& s, peer_act a, auto acted) {
					tls_memory_peer tls(*context, s);
					if (!tls.handshake()) {
						acted();
						return false;
					}
					if (a == peer_act::line) peer_write(s, tls.seal("hi\n"));
					if (a == peer_act::close) {
						tls.shutdown();
						error_code ec;
						s.shutdown(ba::socket_base::shutdown_send, ec);
						return false;
					}
					acted();
					return tls.answer_close();
				});
		});
	}
#ifndef _WIN32
	TEST_CASE("local socket") {
		using local = ba::local::stream_protocol;
		check_stop_cases(false, [](peer_act act, size_t timeout,
			stop_ms stop)
		{
			const std::string path =
				line_client_test::socket_path("line_transport_stop");
			std::filesystem::remove(path);
			stop_read_result r;
			{
				one_peer<local::acceptor> p{ local::endpoint(path) };
				r = stop_read(p, { .kind = line_transport_kind::local_socket,
					.path = path }, { .timeout_seconds = timeout }, stop, act,
					[](local::socket& s, peer_act a, auto acted) {
						return stream_serve(s, a, acted);
					});
			}
			std::filesystem::remove(path);
			return r;
		});
	}
#endif
	TEST_CASE("WebSocket sends no close frame after a stop") {
		check_stop_cases(true, [](peer_act act, size_t timeout,
			stop_ms stop)
		{
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			return stop_read(*p, { .kind = line_transport_kind::websocket,
				.host = "127.0.0.1",
				.port = p->acceptor.local_endpoint().port(), .ws_path = "/" },
				{ .timeout_seconds = timeout }, stop, act,
				[](tcp::socket& s, peer_act a, auto acted) {
					beast::websocket::stream<tcp::socket&> ws(s);
					error_code ec;
					ws.accept(ec);
					if (ec) {
						acted();
						return false;
					}
					if (a == peer_act::line) {
						ws.text(true);
						ws.write(ba::buffer(std::string_view("hi")), ec);
					}
					if (a == peer_act::close) {
						ws.close(beast::websocket::close_code::normal, ec);
						return false;
					}
					acted();
					// a read answers a close frame of the client
					beast::flat_buffer buf;
					while (!ec) ws.read(buf, ec);
					return ec == beast::websocket::error::closed;
				});
		});
	}
	TEST_CASE("a throw of the stop function closes and leaves read_line") {
		using namespace std::chrono_literals;
		std::unique_ptr<tcp_peer> p(make_tcp_peer());
		std::promise<void> released;
		auto released_wait = released.get_future();
		p->start([&released_wait](tcp::socket&) {
			released_wait.wait_for(8s);
		});
		line_test::wait_on_exit<tcp_peer> peer_end{ *p };
		auto t = line_connect(tcp_target(p->acceptor.local_endpoint().port()));
		REQUIRE(t.has_value());
		auto& link = *t.value();
		const auto from = std::chrono::steady_clock::now() + 100ms;
		line_limits limits;
		limits.stop = [from]() -> bool {
			if (std::chrono::steady_clock::now() >= from)
				throw std::runtime_error("stop failed");
			return false;
		};
		link.set_limits(limits);
		std::string line;
		CHECK_THROWS_AS(link.read_line(line), std::runtime_error);
		CHECK(link.read_line(line) == read_status::closed);
		check_connection_lost(link.send_line("late"));
		released.set_value();
	}
	TEST_CASE("a stop function that calls set_limits keeps its read") {
		using namespace std::chrono_literals;
		using clock = std::chrono::steady_clock;
		// The peer sends after the first ask, so the new limits come
		// while the read waits. The long line comes later, so the next
		// read waits and asks.
		auto context = std::make_shared<ba::ssl::context>(tls_server_context());
		auto check = [&context](peer_act act, bool tls) {
			INFO((act == peer_act::line ? "a line comes" : "a stop comes"));
			INFO((tls ? "TLS" : "tcp"));
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			std::promise<void> asked, released;
			auto asked_wait = asked.get_future();
			auto released_wait = released.get_future();
			p->start([&asked_wait, &released_wait, act, tls, context](
				tcp::socket& s)
			{
				std::optional<tls_memory_peer> secure;
				if (tls) {
					secure.emplace(*context, s);
					if (!secure->handshake()) return;
				}
				auto send = [&](std::string_view text) {
					peer_write(s, secure ? secure->seal(text)
						: std::string(text));
				};
				if (asked_wait.wait_for(5s) != std::future_status::ready)
					return;
				if (act == peer_act::line) {
					send("hi\n");
					std::this_thread::sleep_for(200ms);
					send("too long\n");
				}
				// the client closes before it releases the peer
				if (secure) secure->answer_close();
				else released_wait.wait_for(8s);
			});
			line_test::wait_on_exit<tcp_peer> peer_end{ *p };
			struct release_on_exit {
				std::promise<void>& released;
				~release_on_exit() { released.set_value(); }
			} release{ released };
			auto target = tcp_target(p->acceptor.local_endpoint().port());
			target.secure = tls;
			line_limits limits = tls ? tls_client_limits() : line_limits{};
			// the peer answers the close, so this limit only bounds a fault
			limits.close_timeout_seconds = 1;
			auto t = line_connect(target, limits);
			REQUIRE(t.has_value());
			auto& link = *t.value();
			auto first = std::make_shared<std::atomic<size_t>>(0);
			auto second = std::make_shared<std::atomic<size_t>>(0);
			const stop_bound bound;
			line_limits next = limits;
			next.max_line = 4;
			next.stop = [second, bound] {
				++*second;
				return bound.reached();
			};
			const auto from = clock::now() + 200ms;
			limits.stop = [&link, &asked, next, first, from, act, bound] {
				if (++*first == 1) {
					link.set_limits(next);
					asked.set_value();
				}
				return (act != peer_act::line && clock::now() >= from)
					|| bound.reached();
			};
			link.set_limits(limits);
			std::string line;
			if (act == peer_act::line) {
				CHECK(link.read_line(line) == read_status::ok);
				CHECK(line == "hi");
				const size_t asks = *first;
				// the next read asks the new function and the new limit
				CHECK(link.read_line(line) == read_status::too_long);
				CHECK(*first == asks);
				CHECK(*second >= 1);
			} else {
				CHECK(link.read_line(line) == read_status::stopped);
				CHECK(*first >= 2);
				CHECK(*second == 0);
			}
			bound.check();
		};
		for (const bool tls : { false, true }) {
			check(peer_act::line, tls);
			check(peer_act::silent, tls);
		}
	}
	TEST_CASE("a peer that fills the buffer fast holds no stop and no timeout") {
		using namespace std::chrono_literals;
		using clock = std::chrono::steady_clock;
		constexpr size_t max_line = 64;
		// One read: the peer sends a line with no end, one full buffer at a
		// time, for 4 s at most. That time bounds a read that misses its end.
		auto read = [](line_limits limits) {
			std::unique_ptr<tcp_peer> p(make_tcp_peer());
			p->start([](tcp::socket& s) {
				const std::string chunk(max_line + 2, 'x');
				const auto end = clock::now() + 4s;
				error_code ec;
				while (!ec && clock::now() < end)
					ba::write(s, ba::buffer(chunk), ec);
			});
			line_test::wait_on_exit<tcp_peer> peer_end{ *p };
			limits.max_line = max_line;
			auto t = line_connect(
				tcp_target(p->acceptor.local_endpoint().port()), limits);
			REQUIRE(t.has_value());
			std::string line;
			const auto t0 = clock::now();
			const read_status status = t.value()->read_line(line);
			return std::pair{ status, clock::now() - t0 };
		};
		{
			INFO("a stop after 200 ms ends the read");
			const stop_bound bound;
			auto asks = std::make_shared<std::atomic<size_t>>(0);
			const auto from = clock::now() + 200ms;
			line_limits limits;
			limits.stop = [asks, from, bound] {
				++*asks;
				return clock::now() >= from || bound.reached();
			};
			const auto [status, took] = read(limits);
			CHECK(status == read_status::stopped);
			CHECK(*asks >= 1);
			CHECK(took < 1500ms);
			bound.check();
		}
		{
			INFO("the read ends at its timeout");
			const auto [status, took] = read({ .timeout_seconds = 1 });
			CHECK(status == read_status::timeout);
			CHECK(took >= 900ms);
			CHECK(took < 3s);
		}
	}
}

TEST_SUITE("line transport: time limits at the end of the clock") {
	TEST_CASE("a connect and a TLS handshake take the connection") {
		auto context = std::make_shared<ba::ssl::context>(tls_server_context());
		for (const size_t seconds : limits_at_clock_end()) {
			for (const bool secure : { false, true }) {
				CAPTURE(seconds);
				CAPTURE(secure);
				std::unique_ptr<tcp_peer> p(make_tcp_peer());
				p->start([context, secure](tcp::socket& s) {
					if (!secure) {
						peer_write(s, "hi\n");
						peer_read_all(s);
						return;
					}
					tls_memory_peer tls(*context, s);
					if (!tls.handshake()) return;
					peer_write(s, tls.seal("hi\n"));
					tls.answer_close();
				});
				auto target = tcp_target(p->acceptor.local_endpoint().port());
				target.secure = secure;
				auto limits = tls_client_limits();
				limits.connect_timeout_seconds = seconds;
				auto t = line_connect(target, limits);
				REQUIRE(t.has_value());
				std::string line;
				CHECK(t.value()->read_line(line) == read_status::ok);
				CHECK(line == "hi");
				t.value()->close();
			}
		}
	}
	TEST_CASE("a read waits for a late line") {
		using namespace std::chrono_literals;
		using clock = std::chrono::steady_clock;
		for (const size_t seconds : limits_at_clock_end()) {
			// The stop function bounds the read from outside, and its tick
			// takes another wait.
			for (const bool with_stop : { false, true }) {
				CAPTURE(seconds);
				CAPTURE(with_stop);
				std::unique_ptr<tcp_peer> p(make_tcp_peer());
				p->start([](tcp::socket& s) {
					std::this_thread::sleep_for(300ms);
					peer_write(s, "late\n");
					peer_read_all(s);
				});
				line_limits limits{ .timeout_seconds = seconds };
				const stop_bound bound;
				if (with_stop) limits.stop = [bound] { return bound.reached(); };
				auto t = line_connect(
					tcp_target(p->acceptor.local_endpoint().port()), limits);
				REQUIRE(t.has_value());
				const auto t0 = clock::now();
				std::string line;
				CHECK(t.value()->read_line(line) == read_status::ok);
				CHECK(line == "late");
				CHECK(clock::now() - t0 >= 200ms);
				bound.check();
				t.value()->close();
			}
		}
	}
}
