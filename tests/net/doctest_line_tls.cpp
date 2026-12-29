// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_client.h"
#include "net/line_server.h"
#include "net/line_challenge_test.h"
#include "net/line_transport.h"
#include "net/line_client_test.h"
#include "line_tls_peer.h"
#include "net/line_test_peer.h"
#include "saved_env.h"
#include "parser_strings.h"

#include <openssl/pem.h>
#include <openssl/x509.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#endif

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

using namespace idni;
using line_tls_test::line_tls_peer;
namespace ba = line_tls_test::ba;
namespace beast = line_tls_test::beast;
using line_tls_test::tcp;
using line_tls_test::error_code;

namespace {

// The index of the interface that holds the IPv6 loopback, or 0.
unsigned loopback_v6_index() {
#ifdef _WIN32
	ULONG size = 16 * 1024;
	std::vector<unsigned char> buffer;
	ULONG rc = ERROR_BUFFER_OVERFLOW;
	while (rc == ERROR_BUFFER_OVERFLOW) {
		buffer.resize(size);
		rc = GetAdaptersAddresses(AF_INET6, GAA_FLAG_SKIP_ANYCAST
			| GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
			reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
	}
	if (rc != NO_ERROR) return 0;
	for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
			a != nullptr; a = a->Next)
		if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) return a->Ipv6IfIndex;
	return 0;
#else
	ifaddrs* list = nullptr;
	if (getifaddrs(&list) != 0) return 0;
	unsigned index = 0;
	for (ifaddrs* a = list; a != nullptr && index == 0; a = a->ifa_next)
		if (a->ifa_addr != nullptr && a->ifa_addr->sa_family == AF_INET6
				&& (a->ifa_flags & IFF_LOOPBACK) != 0)
			index = if_nametoindex(a->ifa_name);
	freeifaddrs(list);
	return index;
#endif
}

std::filesystem::path fixture(std::string_view name) {
	return std::filesystem::path(LINE_TLS_FIXTURES) / name;
}

line_limits trusted_limits() {
	line_limits limits;
	limits.timeout_seconds = 2;
	// Windows refuses localhost at ::1 only after about 2 seconds, and then
	// the connect tries 127.0.0.1. The peer accepts for 5 seconds.
	limits.connect_timeout_seconds = 4;
	limits.close_timeout_seconds = 1;
	limits.ca_file = fixture("ca.pem").string();
	return limits;
}

connect_target target(const line_tls_peer& peer, std::string_view host = "localhost") {
	return {.kind = line_transport_kind::websocket, .host = std::string(host),
		.port = peer.port(), .ws_path = "/", .secure = true};
}

void check_failure(const diagnostics::result<std::unique_ptr<line_transport>>& result,
	std::string_view message)
{
	REQUIRE_FALSE(result.has_value());
	const auto& report = result.report();
	REQUIRE(report.nodes().size() == 1);
	CHECK(report.nodes()[0].tag == diagnostics::code::io_error);
	CHECK(report.str(report.nodes()[0].key) == message);
}

// The value label of the one error of @p result.
std::string failure_value(
	const diagnostics::result<std::unique_ptr<line_transport>>& result)
{
	const auto& report = result.report();
	REQUIRE(report.nodes().size() == 1);
	const auto& node = report.nodes()[0];
	REQUIRE(node.attr_cnt == 1);
	const auto& attr = report.attrs()[node.attr_off];
	REQUIRE(attr.key == parser_strings::label::value);
	return std::string(report.str(static_cast<int_t>(attr.value)));
}

// A folder that holds ca.pem under its subject hash, as SSL_CERT_DIR reads it.
struct hashed_ca_dir {
	std::filesystem::path dir;
	hashed_ca_dir() {
		std::FILE* f = std::fopen(fixture("ca.pem").string().c_str(), "r");
		REQUIRE(f != nullptr);
		X509* ca = PEM_read_X509(f, nullptr, nullptr, nullptr);
		std::fclose(f);
		REQUIRE(ca != nullptr);
		const unsigned long hash = X509_subject_name_hash(ca);
		X509_free(ca);
		char name[16];
		std::snprintf(name, sizeof(name), "%08lx.0", hash);
		dir = std::filesystem::temp_directory_path() / ("line_tls_capath_"
			+ std::to_string(std::chrono::steady_clock::now()
				.time_since_epoch().count()));
		REQUIRE(std::filesystem::create_directory(dir));
		std::filesystem::copy_file(fixture("ca.pem"), dir / name);
	}
	~hashed_ca_dir() {
		std::error_code ec;
		std::filesystem::remove_all(dir, ec);
	}
};

using jt = format::json::tree;
using line_client_test::tcp_client;

[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

// Answers each line with the request plus "status":"ok".
struct echo_handler : session_handler {
	explicit echo_handler(std::atomic<int>& c) : closes(c) {}
	std::atomic<int>& closes;
	void on_open(tref first_line, reply_sink& out) override
	{
		out.write(jt::set_member(first_line, "status", jt::build_string("ok")));
	}
	void on_line(tref request, reply_sink& out) override
	{
		out.write(jt::set_member(request, "status", jt::build_string("ok")));
	}
	void on_close() override { ++closes; }
};

bool wait_until(auto ready, std::chrono::milliseconds timeout = std::chrono::seconds(10)) {
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	while (!ready()) {
		if (std::chrono::steady_clock::now() > deadline) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return true;
}

// A line server on its own thread, with the echo handler.
struct tls_server {
	std::thread thread;
	std::atomic<bool> done{ false };
	std::mutex m;
	std::string out;
	std::string report_text;
	std::atomic<int> sessions{ 0 };
	std::atomic<int> secure_sessions{ 0 };
	std::atomic<int> closes{ 0 };

	explicit tls_server(line_server_options o) {
		o.json = true;
		o.make_handler = [this](const line_session& session) {
			++sessions;
			if (session.peer.secure) ++secure_sessions;
			return std::make_unique<echo_handler>(closes);
		};
		o.on_output = [this](std::string_view line) {
			std::lock_guard lock(m);
			out.append(line).push_back('\n');
		};
		thread = std::thread([this, o] {
			auto r = line_server_run(o);
			std::ostringstream os;
			r.report().print(os, term::colors(false));
			report_text = os.str();
			done = true;
		});
	}
	// A stop before the run starts is lost, so it repeats.
	~tls_server() { line_test::join_within(thread, done, line_server_stop); }
	std::string text() {
		std::lock_guard lock(m);
		return out;
	}
	bool has(std::string_view part) {
		return wait_until([&] { return text().find(part) != std::string::npos; });
	}
	// The port of the json listening line.
	uint16_t port() {
		const std::string key = "\"port\":";
		REQUIRE(wait_until([&] { return done || text().find(key) != std::string::npos; }));
		const std::string t = text();
		const auto at = t.find(key);
		REQUIRE(at != std::string::npos);
		return static_cast<uint16_t>(std::stoul(t.substr(at + key.size())));
	}
	// The report of a start that fails.
	std::string start_error() {
		REQUIRE(wait_until([&] { return done.load(); }));
		thread.join();
		return report_text;
	}
};

line_server_options tls_options(std::string_view cert = "server.pem",
	std::string_view key = "server-key.pem")
{
	line_server_options o;
	o.listen = { { .kind = line_transport_kind::tcp, .secure = true } };
	o.tls_cert_file = fixture(cert).string();
	o.tls_key_file = fixture(key).string();
	return o;
}

connect_target secure_tcp(uint16_t port, std::string_view host = "localhost") {
	return { .kind = line_transport_kind::tcp, .host = std::string(host),
		.port = port, .secure = true };
}

// One request and its answer over a secure tcp connection to @p port.
void secure_exchange(uint16_t port) {
	auto result = line_connect(secure_tcp(port), trusted_limits());
	REQUIRE(result.has_value());
	auto& link = *result.value();
	std::string l;
	CHECK(link.send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
	REQUIRE(link.read_line(l) == read_status::ok);
	CHECK(l == "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
	CHECK(link.send_line("{\"id\":2}").has_value());
	REQUIRE(link.read_line(l) == read_status::ok);
	CHECK(l == "{\"id\":2,\"status\":\"ok\"}");
	link.close();
}

tcp::endpoint loopback(uint16_t port) {
	return { ba::ip::address_v4::loopback(), port };
}

void echo_and_close(line_transport& link) {
	CHECK(link.send_line("secure echo").has_value());
	std::string line;
	CHECK(link.read_line(line) == read_status::ok);
	CHECK(line == "secure echo");
	link.close();
}

// A plain TLS client, so a test sees the end of TLS and the end of TCP apart.
struct raw_tls_client {
	ba::io_context io;
	ba::ssl::context ctx{ ba::ssl::context::tls_client };
	beast::ssl_stream<tcp::socket> s{ io, ctx };
	explicit raw_tls_client(uint16_t port) {
		error_code ec;
		s.next_layer().connect(loopback(port), ec);
		REQUIRE_FALSE(ec);
		s.handshake(ba::ssl::stream_base::client, ec);
		REQUIRE_FALSE(ec);
	}
	void send(const std::string& bytes) {
		error_code ec;
		ba::write(s, ba::buffer(bytes), ec);
		CHECK_MESSAGE(!ec, ec.message());
	}
};

// Reads @p from up to its end, for at most @p ms. The result is the error of
// the end: eof over TLS means a close_notify, and eof over TCP an orderly end.
template <typename Stream>
error_code read_end(ba::io_context& io, Stream& from, std::string& got,
	int ms = 5000)
{
	error_code end = ba::error::timed_out;
	bool done = false;
	std::array<char, 4096> buf;
	std::function<void()> next = [&] {
		from.async_read_some(ba::buffer(buf), [&](error_code ec, size_t n) {
			got.append(buf.data(), n);
			if (!ec) return next();
			if (!done) end = ec;
			done = true;
		});
	};
	next();
	io.restart();
	io.run_for(std::chrono::milliseconds(ms));
	if (!done) {
		// the read in flight must end before its handler loses the locals
		done = true;
		error_code ec;
		beast::get_lowest_layer(from).cancel(ec);
		io.restart();
		io.run();
	}
	return end;
}

} // namespace

TEST_SUITE("line transport: tls") {
	TEST_CASE("a trusted WSS connection echoes text and uses TLS 1.3 with host SNI") {
		line_tls_peer peer(fixture("server.pem"), fixture("server-key.pem"));
		REQUIRE_FALSE(peer.error);
		peer.start();
		auto result = line_connect(target(peer), trusted_limits());
		REQUIRE(result.has_value());
		echo_and_close(*result.value());
		peer.wait();
		CHECK_FALSE(peer.error);
		CHECK(peer.sni == "localhost");
		CHECK(peer.version == "TLSv1.3");
	}

	TEST_CASE("the system CA store does not trust the test CA") {
		saved_env file_guard("SSL_CERT_FILE");
		saved_env dir_guard("SSL_CERT_DIR");
		test_unsetenv("SSL_CERT_FILE");
		test_unsetenv("SSL_CERT_DIR");
		line_tls_peer peer(fixture("server.pem"), fixture("server-key.pem"));
		REQUIRE_FALSE(peer.error);
		peer.start();
		auto limits = trusted_limits();
		limits.ca_file.clear();
		auto result = line_connect(target(peer), limits);
		REQUIRE_FALSE(result.has_value());
		const auto& report = result.report();
		REQUIRE(report.nodes().size() == 1);
		const auto message = report.str(report.nodes()[0].key);
		if (message == parser_strings::messages::net_no_trusted_ca) {
			MESSAGE("no system CA store on this machine");
			return;
		}
		CHECK(message == parser_strings::messages::net_tls_untrusted);
		peer.wait();
		CHECK(peer.error);
		CHECK(peer.error != line_tls_test::ba::error::timed_out);
	}

	TEST_CASE("SSL_CERT_DIR with the hashed test CA trusts the server") {
		hashed_ca_dir ca_dir;
		saved_env file_guard("SSL_CERT_FILE");
		saved_env dir_guard("SSL_CERT_DIR");
		test_unsetenv("SSL_CERT_FILE");
		test_setenv("SSL_CERT_DIR", ca_dir.dir.string().c_str());
		line_tls_peer peer(fixture("server.pem"), fixture("server-key.pem"));
		REQUIRE_FALSE(peer.error);
		peer.start();
		auto limits = trusted_limits();
		limits.ca_file.clear();
		auto result = line_connect(target(peer), limits);
		REQUIRE(result.has_value());
		echo_and_close(*result.value());
		peer.wait();
		CHECK_FALSE(peer.error);
	}

	TEST_CASE("a bad CA file fails the connect before the TCP connect") {
		line_tls_peer peer(fixture("server.pem"), fixture("server-key.pem"));
		REQUIRE_FALSE(peer.error);
		auto limits = trusted_limits();
		limits.ca_file = fixture("missing-ca.pem").string();
		auto result = line_connect(target(peer), limits);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.report().first_error_message()
			== parser_strings::messages::cannot_open_file);
	}

	TEST_CASE("a certificate with the host only in its common name fails the host check") {
		line_tls_peer peer(fixture("common-name.pem"), fixture("common-name-key.pem"));
		REQUIRE_FALSE(peer.error);
		peer.start();
		auto result = line_connect(target(peer), trusted_limits());
		check_failure(result, "The server certificate does not match the host");
		peer.wait();
		CHECK(peer.error);
		CHECK(peer.error != line_tls_test::ba::error::timed_out);
	}

	TEST_CASE("a refused upgrade after TLS names the host and port, not the path") {
		line_tls_peer peer(fixture("server.pem"), fixture("server-key.pem"));
		REQUIRE_FALSE(peer.error);
		peer.start("handshake");
		auto t = target(peer);
		t.ws_path = "/api?token=hidden";
		auto result = line_connect(t, trusted_limits());
		check_failure(result, parser_strings::messages::connect_server_failed);
		CHECK(failure_value(result) == "localhost:" + std::to_string(peer.port()));
		peer.wait();
	}

	TEST_CASE("a trusted certificate for another name fails the host check") {
		line_tls_peer peer(fixture("other.pem"), fixture("other-key.pem"));
		REQUIRE_FALSE(peer.error);
		peer.start();
		auto result = line_connect(target(peer), trusted_limits());
		check_failure(result, "The server certificate does not match the host");
		peer.wait();
		CHECK(peer.error);
		CHECK(peer.error != line_tls_test::ba::error::timed_out);
	}

	TEST_CASE("an IP address uses the certificate IP entry and sends no SNI") {
		line_tls_peer peer(fixture("server.pem"), fixture("server-key.pem"));
		REQUIRE_FALSE(peer.error);
		peer.start();
		auto result = line_connect(target(peer, "127.0.0.1"), trusted_limits());
		REQUIRE(result.has_value());
		echo_and_close(*result.value());
		peer.wait();
		CHECK_FALSE(peer.error);
		CHECK(peer.sni.empty());
	}

	TEST_CASE("an IP address rejects a certificate without its IP entry") {
		line_tls_peer peer(fixture("other.pem"), fixture("other-key.pem"));
		REQUIRE_FALSE(peer.error);
		peer.start();
		auto result = line_connect(target(peer, "127.0.0.1"), trusted_limits());
		check_failure(result, "The server certificate does not match the host");
		peer.wait();
		CHECK(peer.error);
		CHECK(peer.error != line_tls_test::ba::error::timed_out);
	}

	TEST_CASE("an IP address that the TLS library cannot read fails before the handshake") {
		// Asio reads the scope id of an IPv6 address, and BoringSSL does not.
		line_tls_peer peer(fixture("server.pem"), fixture("server-key.pem"), true);
		if (peer.error) return; // no IPv6 loopback on this system
		// a real interface index, so only the TLS library refuses the address
		const unsigned scope = loopback_v6_index();
		REQUIRE(scope != 0);
		auto result = line_connect(
			target(peer, "::1%" + std::to_string(scope)), trusted_limits());
		check_failure(result, "The TLS handshake failed");
		// the check comes before the TCP connect, so no connection waits
		const auto accepted = peer.accept_waiting();
		CHECK(accepted);
		CHECK(accepted == line_tls_test::ba::error::would_block);
	}

	TEST_CASE("an IP address that the TLS library cannot read fails before the TCP connect over TLS on tcp") {
		line_tls_peer peer(fixture("server.pem"), fixture("server-key.pem"), true);
		if (peer.error) return; // no IPv6 loopback on this system
		// a real interface index, so only the TLS library refuses the address
		const unsigned scope = loopback_v6_index();
		REQUIRE(scope != 0);
		auto result = line_connect(
			secure_tcp(peer.port(), "::1%" + std::to_string(scope)),
			trusted_limits());
		check_failure(result, "The TLS handshake failed");
		// the check comes before the TCP connect, so no connection waits
		const auto accepted = peer.accept_waiting();
		CHECK(accepted);
		CHECK(accepted == line_tls_test::ba::error::would_block);
	}

	TEST_CASE("an unanswered TLS handshake ends at the connect time limit") {
		line_tls_peer peer(fixture("server.pem"), fixture("server-key.pem"));
		REQUIRE_FALSE(peer.error);
		peer.start("stall");
		auto limits = trusted_limits();
		limits.connect_timeout_seconds = 1;
		const auto start = std::chrono::steady_clock::now();
		auto result = line_connect(target(peer, "127.0.0.1"), limits);
		const auto elapsed = std::chrono::steady_clock::now() - start;
		check_failure(result, "The TLS handshake failed");
		CHECK(elapsed >= std::chrono::milliseconds(800));
		CHECK(elapsed < std::chrono::seconds(4));
		peer.wait();
		CHECK_FALSE(peer.error);
	}

	TEST_CASE("a secure tcp client ends each line with CRLF when set") {
		ba::ssl::context ctx(ba::ssl::context::tls_server);
		ctx.use_certificate_chain_file(fixture("server.pem").string());
		ctx.use_private_key_file(fixture("server-key.pem").string(),
			ba::ssl::context::pem);
		std::string bytes;
		line_test::one_peer<tcp::acceptor> peer(loopback(0));
		peer.start([&](tcp::socket& sock) {
			error_code ec;
			ba::ssl::stream<tcp::socket&> s(sock, ctx);
			s.handshake(ba::ssl::stream_base::server, ec);
			if (ec) return;
			ba::read(s, ba::dynamic_buffer(bytes), ec);
		});
		auto limits = trusted_limits();
		limits.line_end = line_end::crlf;
		auto result = line_connect(
			secure_tcp(peer.acceptor.local_endpoint().port()), limits);
		CHECK(result.has_value());
		if (result.has_value()) {
			CHECK(result.value()->send_line("hello").has_value());
			CHECK(result.value()->send_line("tok").has_value());
			result.value()->close();
		}
		peer.wait();
		CHECK(bytes == "hello\r\ntok\r\n");
	}
}

TEST_SUITE("line server: tls on tcp") {
	TEST_CASE("a TLS session reaches the handler and the peer is secure") {
		tls_server s(tls_options());
		const uint16_t port = s.port();
		CHECK(s.text().find("\"secure\":true") != std::string::npos);
		secure_exchange(port);
		CHECK(wait_until([&] { return s.closes.load() == 1; }));
		CHECK(s.sessions.load() == 1);
		CHECK(s.secure_sessions.load() == 1);
	}

	TEST_CASE("a plain client on the TLS port opens no session") {
		auto o = tls_options();
		o.max_pending = 1;
		o.tls_handshake_timeout_seconds = 2;
		tls_server s(o);
		const uint16_t port = s.port();
		{
			tcp_client c(loopback(port));
			c.send("{\"id\":1,\"cmd\":\"open\"}");
			c.read_to_end(2000);
			CHECK(c.eof_seen);
		}
		CHECK(s.has("tls-handshake-failed"));
		CHECK(s.sessions.load() == 0);
		// the failed handshake gave its max_pending place back
		secure_exchange(port);
		CHECK(s.secure_sessions.load() == 1);
	}

	TEST_CASE("a stalled handshake closes at the timeout") {
		auto o = tls_options();
		o.max_pending = 1;
		o.tls_handshake_timeout_seconds = 1;
		tls_server s(o);
		const uint16_t port = s.port();
		{
			tcp_client c(loopback(port));
			const auto start = std::chrono::steady_clock::now();
			// the stalled handshake holds the one max_pending place
			tcp_client over(loopback(port));
			CHECK(over.at_eof(700));
			CHECK(c.at_eof(4000));
			const auto elapsed = std::chrono::steady_clock::now() - start;
			CHECK(elapsed >= std::chrono::milliseconds(800));
			CHECK(elapsed < std::chrono::seconds(3));
		}
		CHECK(s.has("tls-handshake-timeout"));
		CHECK(s.sessions.load() == 0);
		secure_exchange(port);
	}

	TEST_CASE("a refused login gets its answer over TLS, then the close") {
		auto o = tls_options();
		o.authenticate = [](tref, const peer_info& peer) {
			return !peer.secure;
		};
		tls_server s(o);
		auto result = line_connect(secure_tcp(s.port()), trusted_limits());
		REQUIRE(result.has_value());
		auto& link = *result.value();
		std::string l;
		CHECK(link.send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
		REQUIRE(link.read_line(l) == read_status::ok);
		CHECK(l.find("Login refused") != std::string::npos);
		CHECK(link.read_line(l) == read_status::closed);
		CHECK(s.sessions.load() == 0);
	}

	TEST_CASE("a refused login over TLS drains the input after its close_notify") {
		auto o = tls_options();
		o.authenticate = [](tref, const peer_info& peer) {
			return !peer.secure;
		};
		tls_server s(o);
		raw_tls_client c(s.port());
		// more than one TLS read takes, so input still waits at the close
		std::string lines;
		for (int k = 0; k != 160; ++k)
			lines += "{\"cmd\":\"open\",\"pad\":\"" + std::string(200, 'x')
				+ "\"}\n";
		c.send(lines);
		std::string got;
		error_code ec;
		ba::read_until(c.s, ba::dynamic_buffer(got), '\n', ec);
		CHECK_MESSAGE(!ec, ec.message());
		CHECK(got.find("Login refused") != std::string::npos);
		c.send("{}\n");
		ec = read_end(c.io, c.s, got);
		CHECK_MESSAGE(ec == ba::error::eof, ec.message());
		ec = read_end(c.io, c.s.next_layer(), got);
		CHECK_MESSAGE(ec == ba::error::eof, ec.message());
		CHECK(s.sessions.load() == 0);
	}

	TEST_CASE("a client that offers only TLS 1.1 is refused") {
		tls_server s(tls_options());
		const uint16_t port = s.port();
		ba::io_context io;
		ba::ssl::context ctx(ba::ssl::context::tls_client);
		SSL_CTX* native = ctx.native_handle();
		REQUIRE(SSL_CTX_set_min_proto_version(native, TLS1_1_VERSION) == 1);
		REQUIRE(SSL_CTX_set_max_proto_version(native, TLS1_1_VERSION) == 1);
		ctx.set_verify_mode(ba::ssl::verify_none);
		beast::ssl_stream<tcp::socket> client(io, ctx);
		error_code ec;
		client.next_layer().connect(loopback(port), ec);
		REQUIRE_FALSE(ec);
		client.handshake(ba::ssl::stream_base::client, ec);
		CHECK(ec);
		CHECK(s.has("tls-handshake-failed"));
		CHECK(s.sessions.load() == 0);
	}

	TEST_CASE("a certificate of another name fails the host check") {
		tls_server s(tls_options("other.pem", "other-key.pem"));
		auto result = line_connect(secure_tcp(s.port()), trusted_limits());
		check_failure(result, "The server certificate does not match the host");
		CHECK(s.sessions.load() == 0);
	}

	TEST_CASE("a tgfs host only in the common name fails the host check") {
		// CN=localhost and no subject alternative name
		tls_server s(tls_options("common-name.pem", "common-name-key.pem"));
		auto result = line_connect(secure_tcp(s.port()), trusted_limits());
		check_failure(result, "The server certificate does not match the host");
		CHECK(s.sessions.load() == 0);
	}

	TEST_CASE("a login wait closes a secure connection before its handshake") {
		auto o = tls_options();
		o.logins.max_failures = 1;
		o.authenticate = [](tref, const peer_info&) { return false; };
		tls_server s(o);
		const uint16_t port = s.port();
		{
			auto result = line_connect(secure_tcp(port), trusted_limits());
			REQUIRE(result.has_value());
			auto& link = *result.value();
			std::string l;
			CHECK(link.send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
			REQUIRE(link.read_line(l) == read_status::ok);
			CHECK(l.find("Login refused") != std::string::npos);
		}
		// the one failure starts the login wait of tcp
		auto again = line_connect(secure_tcp(port), trusted_limits());
		CHECK_FALSE(again.has_value());
		CHECK(s.has("login-wait"));
		CHECK(s.text().find("tls-handshake-failed") == std::string::npos);
		CHECK(s.sessions.load() == 0);
	}

	TEST_CASE("the start names a bad certificate or key file") {
		struct bad_files {
			const char* cert;
			const char* key;
			const char* message;
			const char* file;
		};
		for (const auto& b : {
			bad_files{ "missing.pem", "server-key.pem",
				"Cannot open file", "missing.pem" },
			bad_files{ "server.pem", "missing-key.pem",
				"Cannot open file", "missing-key.pem" },
			bad_files{ "README.md", "server-key.pem",
				"The certificate file holds no usable certificate", "README.md" },
			bad_files{ "server.pem", "README.md",
				"The key file holds no usable private key", "README.md" },
			bad_files{ "server.pem", "other-key.pem",
				"The private key does not match the certificate",
				"other-key.pem" } })
		{
			CAPTURE(b.cert);
			CAPTURE(b.key);
			tls_server s(tls_options(b.cert, b.key));
			const std::string report = s.start_error();
			CHECK(report.find(b.message) != std::string::npos);
			CHECK(report.find(b.file) != std::string::npos);
		}
	}

	TEST_CASE("a secure address needs tcp, a certificate and a key") {
		auto o = tls_options();
		o.tls_key_file.clear();
		CHECK(tls_server(o).start_error().find(
			"A secure address needs a certificate file and a key file")
				!= std::string::npos);
		o = tls_options();
		o.listen = { { .kind = line_transport_kind::local_socket,
			.path = "tls.sock", .secure = true } };
		CHECK(tls_server(o).start_error().find(
			"TLS is available on a tcp or websocket address only")
				!= std::string::npos);
	}
}

namespace {

line_server_options wss_options() {
	auto o = tls_options();
	o.listen = { { .kind = line_transport_kind::websocket, .secure = true } };
	return o;
}

connect_target wss(uint16_t port, bool secure = true) {
	return { .kind = line_transport_kind::websocket, .host = "localhost",
		.port = port, .ws_path = "/", .secure = secure };
}

// The upgrade answer of a wss client that sends @p origin.
error_code wss_handshake_with_origin(uint16_t port, const std::string& origin) {
	ba::io_context io;
	ba::ssl::context ctx(ba::ssl::context::tls_client);
	ctx.load_verify_file(fixture("ca.pem").string());
	ctx.set_verify_mode(ba::ssl::verify_peer);
	beast::websocket::stream<beast::ssl_stream<tcp::socket>> ws(io, ctx);
	error_code ec;
	beast::get_lowest_layer(ws).connect(loopback(port), ec);
	if (ec) return ec;
	ws.next_layer().handshake(ba::ssl::stream_base::client, ec);
	if (ec) return ec;
	ws.set_option(beast::websocket::stream_base::decorator(
		[&origin](beast::websocket::request_type& req) {
			req.set(beast::http::field::origin, origin);
		}));
	ws.handshake("localhost", "/", ec);
	return ec;
}

} // namespace

TEST_SUITE("line server: tls on websocket") {
	TEST_CASE("a wss session reaches the handler and the peer is secure") {
		tls_server s(wss_options());
		const uint16_t port = s.port();
		CHECK(s.text().find("\"secure\":true") != std::string::npos);
		auto result = line_connect(wss(port), trusted_limits());
		REQUIRE(result.has_value());
		auto& link = *result.value();
		std::string l;
		CHECK(link.send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
		REQUIRE(link.read_line(l) == read_status::ok);
		CHECK(l == "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
		CHECK(link.send_line("{\"id\":2}").has_value());
		REQUIRE(link.read_line(l) == read_status::ok);
		CHECK(l == "{\"id\":2,\"status\":\"ok\"}");
		// the close frame and the close_notify both get an answer in time
		const auto start = std::chrono::steady_clock::now();
		link.close();
		CHECK(std::chrono::steady_clock::now() - start
			< std::chrono::milliseconds(900));
		CHECK(wait_until([&] { return s.closes.load() == 1; }));
		CHECK(s.secure_sessions.load() == 1);
	}

	TEST_CASE("the server ends a wss session with the close handshake") {
		auto o = wss_options();
		o.authenticate = [](tref, const peer_info& peer) {
			return !peer.secure;
		};
		tls_server s(o);
		auto result = line_connect(wss(s.port()), trusted_limits());
		REQUIRE(result.has_value());
		auto& link = *result.value();
		std::string l;
		CHECK(link.send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
		REQUIRE(link.read_line(l) == read_status::ok);
		CHECK(l.find("Login refused") != std::string::npos);
		const auto start = std::chrono::steady_clock::now();
		CHECK(link.read_line(l) == read_status::closed);
		CHECK(std::chrono::steady_clock::now() - start
			< std::chrono::milliseconds(900));
		CHECK(s.sessions.load() == 0);
	}

	TEST_CASE("a refused origin over wss gets no session") {
		auto o = wss_options();
		o.allowed_origins = { "https://ok.example" };
		tls_server s(o);
		const uint16_t port = s.port();
		CHECK(wss_handshake_with_origin(port, "https://evil.example")
			== beast::websocket::error::upgrade_declined);
		CHECK(s.sessions.load() == 0);
		CHECK_FALSE(wss_handshake_with_origin(port, "https://ok.example"));
	}

	TEST_CASE("an HTTP refusal over TLS sends a close_notify and drains") {
		tls_server s(wss_options());
		raw_tls_client c(s.port());
		c.send("GET /other HTTP/1.1\r\nHost: localhost\r\n\r\n");
		std::string got;
		error_code ec;
		ba::read_until(c.s, ba::dynamic_buffer(got), "\r\n\r\n", ec);
		CHECK_MESSAGE(!ec, ec.message());
		CHECK(got.find(" 404 ") != std::string::npos);
		c.send(std::string(4096, 'x'));
		ec = read_end(c.io, c.s, got);
		CHECK_MESSAGE(ec == ba::error::eof, ec.message());
		ec = read_end(c.io, c.s.next_layer(), got);
		CHECK_MESSAGE(ec == ba::error::eof, ec.message());
		CHECK(s.sessions.load() == 0);
	}

	// The client reads the answer through TLS, so a plain write of the answer
	// to the socket fails the status check.
	TEST_CASE("an HTTP refusal over TLS that the client does not read ends at its time") {
		auto o = wss_options();
		// a full server answers after the TLS handshake
		o.max_sessions = 1;
		o.when_full = full_policy::close_silent;
		// more than the sockets hold, so the write waits for the client
		o.busy_message = std::string(size_t{ 32 } * 1024 * 1024, 'x');
		tls_server s(o);
		const uint16_t port = s.port();
		auto first = line_connect(wss(port), trusted_limits());
		REQUIRE(first.has_value());
		std::string line;
		CHECK(first.value()->send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
		REQUIRE(first.value()->read_line(line) == read_status::ok);
		raw_tls_client refused(port);
		std::this_thread::sleep_for(std::chrono::milliseconds(3000));
		std::string answer;
		const error_code end = read_end(refused.io, refused.s, answer);
		CHECK(answer.find("HTTP/1.1 503 Service Unavailable") == 0);
		CHECK(answer.size() < o.busy_message.size());
		CHECK_MESSAGE(end != ba::error::timed_out, end.message());
	}

	// The frame goes through TLS too, so a plain frame on the socket fails
	// the check of the frame start.
	TEST_CASE("a refused origin over TLS that the client does not read ends at its time") {
		auto o = wss_options();
		o.allowed_origins = { "https://ok.example" };
		// more than the sockets hold, so the write waits for the client
		o.origin_refusal_message = std::string(size_t{ 32 } * 1024 * 1024,
			'x');
		tls_server s(o);
		raw_tls_client refused(s.port());
		refused.send("GET / HTTP/1.1\r\nHost: localhost\r\n"
			"Upgrade: websocket\r\nConnection: Upgrade\r\n"
			"Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
			"Sec-WebSocket-Version: 13\r\n"
			"Origin: https://evil.example\r\n\r\n");
		std::this_thread::sleep_for(std::chrono::milliseconds(3000));
		std::string answer;
		const error_code end = read_end(refused.io, refused.s, answer);
		CHECK(answer.find("HTTP/1.1 101 Switching Protocols") == 0);
		// the header of one unmasked text frame of 32 MiB, then its text
		const std::string frame_start = std::string{ '\x81', '\x7f',
			0, 0, 0, 0, '\x02', 0, 0, 0 } + "xxxx";
		CHECK(answer.find(frame_start) != std::string::npos);
		CHECK(answer.size() < o.origin_refusal_message->size());
		CHECK_MESSAGE(end != ba::error::timed_out, end.message());
		CHECK(s.sessions.load() == 0);
	}

	TEST_CASE("a plain ws client on the wss port opens no session") {
		auto o = wss_options();
		o.max_pending = 1;
		tls_server s(o);
		const uint16_t port = s.port();
		auto limits = trusted_limits();
		CHECK_FALSE(line_connect(wss(port, false), limits).has_value());
		CHECK(s.has("tls-handshake-failed"));
		CHECK(s.sessions.load() == 0);
		// the failed handshake gave its max_pending place back
		auto result = line_connect(wss(port), limits);
		REQUIRE(result.has_value());
		std::string l;
		CHECK(result.value()->send_line("{\"id\":1,\"cmd\":\"open\"}").has_value());
		REQUIRE(result.value()->read_line(l) == read_status::ok);
		CHECK(l == "{\"id\":1,\"cmd\":\"open\",\"status\":\"ok\"}");
	}

	TEST_CASE("a stalled TLS handshake on the wss port closes at the timeout") {
		auto o = wss_options();
		o.tls_handshake_timeout_seconds = 1;
		tls_server s(o);
		tcp_client c(loopback(s.port()));
		const auto start = std::chrono::steady_clock::now();
		CHECK(c.at_eof(4000));
		const auto elapsed = std::chrono::steady_clock::now() - start;
		CHECK(elapsed >= std::chrono::milliseconds(800));
		CHECK(elapsed < std::chrono::seconds(3));
		CHECK(s.has("tls-handshake-timeout"));
		CHECK(s.sessions.load() == 0);
	}

	TEST_CASE("a wss connection over max_pending closes before its handshake") {
		auto o = wss_options();
		o.max_pending = 1;
		o.tls_handshake_timeout_seconds = 2;
		tls_server s(o);
		const uint16_t port = s.port();
		// the stalled handshake holds the one max_pending place
		tcp_client c(loopback(port));
		tcp_client over(loopback(port));
		CHECK(over.at_eof(700));
		CHECK(s.sessions.load() == 0);
	}
}

namespace {

// The made-up proof check, only over TLS.
line_server_options challenge_tls(line_server_options o) {
	o.authenticate_challenge = [](tref first, const peer_info& peer,
		std::string_view nonce)
	{
		const std::string* p = format::json::string_member(first, "proof");
		return peer.secure && p && !p->empty()
			&& *p == line_challenge_test::test_proof(nonce);
	};
	return o;
}

// The open of a client with the made-up answer at @p to.
void check_client_open(const connect_target& to) {
	connect_options opt;
	opt.target = to;
	opt.limits = trusted_limits();
	opt.answer_challenge = line_challenge_test::answer_proof;
	htref hello;
	auto r = line_client_open(opt, "open", hello);
	REQUIRE(r.has_value());
	REQUIRE(hello);
	CHECK(jt::get(hello).to_str().find("\"status\":\"ok\"")
		!= std::string::npos);
	r.value()->close();
}

} // namespace

TEST_SUITE("line server: challenge over tls") {
	TEST_CASE("the challenge comes after the handshake, a right proof opens a session") {
		tls_server s(challenge_tls(tls_options()));
		const uint16_t port = s.port();
		{
			// no byte goes to a client that does not start the handshake
			tcp_client c(loopback(port));
			CHECK(c.read_to_end(1000).empty());
		}
		auto result = line_connect(secure_tcp(port), trusted_limits());
		REQUIRE(result.has_value());
		auto& link = *result.value();
		std::string l;
		REQUIRE(link.read_line(l) == read_status::ok);
		const std::string nonce = line_challenge_test::nonce_of(l);
		REQUIRE_FALSE(nonce.empty());
		CHECK(link.send_line("{\"cmd\":\"open\",\"proof\":\""
			+ line_challenge_test::test_proof(nonce) + "\"}").has_value());
		REQUIRE(link.read_line(l) == read_status::ok);
		CHECK(l.find("\"status\":\"ok\"") != std::string::npos);
		link.close();
		CHECK(wait_until([&] { return s.closes.load() == 1; }));
		CHECK(s.secure_sessions.load() == 1);
	}
	TEST_CASE("a client over TLS: answer_challenge gets the nonce and opens a session") {
		tls_server s(challenge_tls(tls_options()));
		check_client_open(secure_tcp(s.port()));
		CHECK(wait_until([&] { return s.closes.load() == 1; }));
		CHECK(s.secure_sessions.load() == 1);
	}
	TEST_CASE("a client over wss: answer_challenge gets the nonce and opens a session") {
		tls_server s(challenge_tls(wss_options()));
		check_client_open(wss(s.port()));
		CHECK(wait_until([&] { return s.closes.load() == 1; }));
		CHECK(s.secure_sessions.load() == 1);
	}
}
