// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_transport.h"
#include "line_tls_peer.h"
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

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using namespace idni;
using line_tls_test::line_tls_peer;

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

void echo_and_close(line_transport& link) {
	CHECK(link.send_line("secure echo"));
	std::string line;
	CHECK(link.read_line(line) == read_status::ok);
	CHECK(line == "secure echo");
	link.close();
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
		peer.start();
		auto result = line_connect(
			target(peer, "::1%" + std::to_string(scope)), trusted_limits());
		check_failure(result, "The TLS handshake failed");
		peer.wait();
		CHECK(peer.error);
		// the check comes before the TCP connect, so the peer accepts nothing
		CHECK(peer.error == line_tls_test::ba::error::timed_out);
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
}
