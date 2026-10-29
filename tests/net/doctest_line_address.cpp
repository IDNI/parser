// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_address.h"
#include "net/line_transport.h"

#include <cstdint>
#include <sstream>
#include <string>
#include <utility>

using namespace idni;

// The rules of a program "demo" with a default socket.
static connect_address_rules demo_rules(std::string socket = "/run/demo.sock")
{
	return { "demo", std::move(socket), "localhost", 4000 };
}

// The target of a text that must parse.
static connect_target parsed(const std::string& text,
	const connect_address_rules& rules = demo_rules())
{
	auto r = parse_connect_address(text, rules);
	REQUIRE(r.has_value());
	CHECK(r.value().secure == (text.starts_with("wss://")
		|| text.starts_with("demos://")));
	return r.value();
}

// The report text of a failed parse, without colors.
static std::string refused(const std::string& text,
	const connect_address_rules& rules = demo_rules())
{
	auto r = parse_connect_address(text, rules);
	REQUIRE_FALSE(r.has_value());
	std::ostringstream os;
	r.report().print(os, term::colors(false));
	return os.str();
}

static std::string home() {
	auto h = fs::expand_home("~");
	REQUIRE(h.has_value());
	return h.value();
}

TEST_CASE("line limits keep the queue and CA file defaults") {
	const line_limits defaults;
	CHECK(defaults.max_buffered_messages == 64);
	CHECK(defaults.max_buffered_bytes == 16u * 1024 * 1024);
	CHECK(defaults.ca_file.empty());

	const line_limits positional{ 8, 2 };
	CHECK(positional.max_line == 8);
	CHECK(positional.timeout_seconds == 2);
	CHECK(positional.connect_timeout_seconds == 30);
	CHECK(positional.close_timeout_seconds == 5);
	CHECK(positional.max_buffered_messages == 64);
	CHECK(positional.max_buffered_bytes == 16u * 1024 * 1024);
	CHECK(positional.ca_file.empty());
}

TEST_SUITE("line address: local socket") {
	TEST_CASE("an empty text gives the default socket") {
		auto t = parsed("");
		CHECK(t.kind == line_transport_kind::local_socket);
		CHECK(t.path == "/run/demo.sock");
	}
	TEST_CASE("an empty text with no default socket is an error") {
		CHECK(refused("", demo_rules("")).find("Invalid server address")
			!= std::string::npos);
	}
	TEST_CASE("an absolute path") {
		auto t = parsed("/tmp/x.sock");
		CHECK(t.kind == line_transport_kind::local_socket);
		CHECK(t.path == "/tmp/x.sock");
	}
	TEST_CASE("the tilde is the home folder") {
		CHECK_FALSE(home().empty());
		CHECK(home().front() != '~');
		CHECK(parsed("~/x.sock").path == home() + "/x.sock");
		CHECK(parsed("~").path == home());
		CHECK(parsed("demo+unix://~/y.sock").path == home() + "/y.sock");
		CHECK(refused("~bob/x.sock").find("~bob/x.sock")
			!= std::string::npos);
	}
	TEST_CASE("the unix scheme of the program") {
		auto t = parsed("demo+unix:///tmp/s");
		CHECK(t.kind == line_transport_kind::local_socket);
		CHECK(t.path == "/tmp/s");
		refused("demo+unix://");
		refused("other+unix:///tmp/s");
	}
}

#ifdef _WIN32
TEST_SUITE("line address: named pipe") {
	TEST_CASE("a pipe name with two backslashes is a local socket") {
		auto t = parsed("\\\\.\\pipe\\demo");
		CHECK(t.kind == line_transport_kind::local_socket);
		CHECK(t.path == "\\\\.\\pipe\\demo");
	}
}
#endif

TEST_SUITE("line address: tcp") {
	TEST_CASE("the host and port forms") {
		auto ok = [](const std::string& text, const std::string& host,
			uint16_t port)
		{
			auto t = parsed(text);
			CHECK(t.kind == line_transport_kind::tcp);
			CHECK(t.host == host);
			CHECK(t.port == port);
		};
		ok("demo://localhost:4101", "localhost", 4101);
		ok("demo://localhost:4101/", "localhost", 4101);
		ok("demo://localhost", "localhost", 4000);
		ok("localhost:4101", "localhost", 4101);
		ok("example.org", "example.org", 4000);
		ok("127.0.0.1:65535", "127.0.0.1", 65535);
		ok("[::1]:4101", "::1", 4101);
		ok("[::1]", "::1", 4000);
	}
	TEST_CASE("bad forms name the text") {
		for (const char* bad : { "localhost:0", "localhost:65536",
			"localhost:99999", "localhost:", "localhost:4x",
			"demo://localhost/x", "demo://user@localhost",
			"localhost?a", "localhost#a", "::1:4000", "[::1",
			"[]:4000", "[::1]x", "[::g]", "local host", "demo://",
			"demo:///", "ws://", "ws:///x" })
		{
			CHECK(refused(bad).find(bad) != std::string::npos);
		}
	}
	TEST_CASE("the secure tcp form") {
		auto t = parsed("demos://example.org:4101");
		CHECK(t.kind == line_transport_kind::tcp);
		CHECK(t.host == "example.org");
		CHECK(t.port == 4101);
		t = parsed("demos://example.org/");
		CHECK(t.kind == line_transport_kind::tcp);
		CHECK(t.port == 4000);
		t = parsed("demos://[::1]");
		CHECK(t.host == "::1");
		CHECK(t.port == 4000);
		for (const char* bad : { "demos://", "demos://localhost/x",
			"demos://localhost:0", "demoss://localhost", "DEMOS://localhost" })
		{
			CHECK(refused(bad).find(bad) != std::string::npos);
		}
	}
	TEST_CASE("tgfs is the secure form of the scheme tgf") {
		const connect_address_rules rules{ "tgf", "/run/tgf.sock",
			"localhost", 4000 };
		for (const auto& [text, port] : {
			std::pair<const char*, uint16_t>{ "tgfs://localhost:4101", 4101 },
			{ "tgfs://localhost", 4000 } })
		{
			auto r = parse_connect_address(text, rules);
			REQUIRE(r.has_value());
			CHECK(r.value().kind == line_transport_kind::tcp);
			CHECK(r.value().secure);
			CHECK(r.value().host == "localhost");
			CHECK(r.value().port == port);
		}
	}
	TEST_CASE("a scheme of another program is an error") {
		refused("tgf://localhost:4000");
		refused("http://localhost");
		refused("ftp://localhost");
	}
}

TEST_SUITE("line address: websocket") {
	TEST_CASE("a target keeps the default TLS flag") {
		CHECK_FALSE(connect_target{}.secure);
		connect_target t{ line_transport_kind::websocket, "",
			"localhost", 4000, "/" };
		CHECK_FALSE(t.secure);
	}
	TEST_CASE("the ws forms") {
		auto t = parsed("ws://localhost:8080/api/v1");
		CHECK(t.kind == line_transport_kind::websocket);
		CHECK(t.host == "localhost");
		CHECK(t.port == 8080);
		CHECK(t.ws_path == "/api/v1");
		t = parsed("ws://127.0.0.1");
		CHECK(t.kind == line_transport_kind::websocket);
		CHECK(t.port == 4000);
		CHECK(t.ws_path == "/");
		t = parsed("ws://[::1]:9/");
		CHECK(t.host == "::1");
		CHECK(t.port == 9);
		CHECK(t.ws_path == "/");
	}
	TEST_CASE("the wss forms") {
		auto t = parsed("wss://localhost:8080/api/v1");
		CHECK(t.kind == line_transport_kind::websocket);
		CHECK(t.host == "localhost");
		CHECK(t.port == 8080);
		CHECK(t.ws_path == "/api/v1");
		t = parsed("wss://127.0.0.1");
		CHECK(t.kind == line_transport_kind::websocket);
		CHECK(t.host == "127.0.0.1");
		CHECK(t.port == 4000);
		CHECK(t.ws_path == "/");
		t = parsed("wss://[::1]:9/");
		CHECK(t.host == "::1");
		CHECK(t.port == 9);
		CHECK(t.ws_path == "/");
		t = parsed("wss://[2001:db8::1]/api/v1?mode=1");
		CHECK(t.host == "2001:db8::1");
		CHECK(t.port == 4000);
		CHECK(t.ws_path == "/api/v1?mode=1");
	}
	TEST_CASE("bad wss forms") {
		for (const char* bad : { "wss://", "wss:///x",
			"wss://localhost:0/", "wss://localhost:65536/",
			"wss://localhost:/", "wss://localhost/a b",
			"wss://localhost/a#b", "wss://user@localhost/",
			"wss://[::1", "wss://[::1]x", "wss://[::g]",
			"wss://localhost?query", "WSS://localhost" })
		{
			CHECK(refused(bad).find(bad) != std::string::npos);
		}
	}
	TEST_CASE("bad ws forms") {
		refused("ws://localhost:0/");
		refused("ws://localhost/a b");
		refused("ws://localhost/a#b");
		refused("ws://user@localhost/");
	}
}

TEST_SUITE("line address: loopback") {
	TEST_CASE("the loopback hosts") {
		for (const char* host : { "localhost", "LocalHost", "LOCALHOST",
			"127.0.0.1", "127.255.255.254", "::1", "0:0:0:0:0:0:0:1",
			"0::1", "0000::0001", "::ffff:127.0.0.1", "::ffff:7f00:1" })
		{
			CAPTURE(host);
			CHECK(is_loopback_host(host));
		}
	}
	TEST_CASE("the hosts that are no loopback") {
		for (const char* host : { "", "localhost.", "localhost.example",
			"::1%lo", "128.0.0.1", "126.255.255.255", "::2", "::",
			"127.1", "0177.0.0.1", "host", "::ffff:128.0.0.1",
			"127.0.0.1:80", "[::1]" })
		{
			CAPTURE(host);
			CHECK_FALSE(is_loopback_host(host));
		}
	}
	TEST_CASE("a host over the length of an address is no loopback") {
		CHECK_FALSE(is_loopback_host(std::string(200, '1')));
		CHECK_FALSE(is_loopback_host("0000:0000:0000:0000:0000:0000:0000:"
			"0000:0001"));
		CHECK_FALSE(is_loopback_host(std::string(1 << 20, '1')));
	}
	TEST_CASE("the longest IPv6 text is a loopback") {
		const std::string longest = "0000:0000:0000:0000:0000:ffff:"
			"127.255.255.254";
		REQUIRE(longest.size() == 45);
		CHECK(is_loopback_host(longest));
	}
	TEST_CASE("an embedded NUL, trailing text and a zone id are no loopback") {
		CHECK_FALSE(is_loopback_host(std::string_view("127.0.0.1\0x", 11)));
		CHECK_FALSE(is_loopback_host(std::string_view("::1\0x", 5)));
		CHECK_FALSE(is_loopback_host("127.0.0.1 "));
		CHECK_FALSE(is_loopback_host(" ::1"));
		CHECK_FALSE(is_loopback_host("::1%lo"));
		CHECK_FALSE(is_loopback_host("127.0.0.1."));
		CHECK(is_loopback_host(std::string_view("127.0.0.1\0x", 9)));
	}
	TEST_CASE("is_loopback of a connect target") {
		auto loopback = [](const std::string& text) {
			auto r = parse_connect_address(text, { "tgf",
				"/run/tgf.sock", "localhost", 4000 });
			REQUIRE(r.has_value());
			return is_loopback(r.value());
		};
		CHECK(loopback("tgf://127.0.0.1:4000"));
		CHECK(loopback("ws://localhost:8080/"));
		CHECK_FALSE(loopback("tgfs://example.org:4443"));
		CHECK(loopback("/run/other.sock"));
		CHECK(loopback(""));
		CHECK(is_loopback({ .kind = line_transport_kind::local_socket }));
	}
}

namespace {

// True when @p r failed with invalid_argument, @p message and @p host.
bool needs_tls(const diagnostics::result<void>& r, std::string_view message,
	std::string_view host)
{
	if (r.has_value() || r.report().first_error_code()
		!= diagnostics::code::invalid_argument) return false;
	if (r.report().first_error_message() != message) return false;
	std::ostringstream os;
	r.report().print(os);
	return os.str().find("value=" + std::string(host)) != std::string::npos;
}

connect_target tcp_target(std::string host, bool secure) {
	return { .kind = line_transport_kind::tcp, .host = std::move(host),
		.port = 4000, .secure = secure };
}

} // namespace

TEST_SUITE("line address: require_tls_for_remote") {
	const std::string_view standard =
		parser_strings::messages::net_remote_needs_tls;

	TEST_CASE("the text of the default message") {
		CHECK(standard == "A remote address needs TLS");
	}
	TEST_CASE("a local_socket target always passes") {
		CHECK(require_tls_for_remote(connect_target{ .kind =
			line_transport_kind::local_socket, .path = "/run/x.sock",
			.host = "example.org" }).has_value());
	}
	TEST_CASE("a plain loopback target passes") {
		for (const char* host : { "127.0.0.1", "::1", "localhost" }) {
			CAPTURE(host);
			CHECK(require_tls_for_remote(tcp_target(host, false))
				.has_value());
			auto ws = tcp_target(host, false);
			ws.kind = line_transport_kind::websocket;
			CHECK(require_tls_for_remote(ws).has_value());
		}
	}
	TEST_CASE("a plain remote target fails and a secure one passes") {
		for (const char* host : { "example.org", "10.0.0.1", "::2" }) {
			CAPTURE(host);
			CHECK(needs_tls(require_tls_for_remote(tcp_target(host, false)),
				standard, host));
			CHECK(require_tls_for_remote(tcp_target(host, true))
				.has_value());
		}
	}
	TEST_CASE("a target error takes the message of the caller") {
		constexpr std::string_view node = "A remote node address needs TLS.";
		CHECK(needs_tls(require_tls_for_remote(
			tcp_target("example.org", false), node), node, "example.org"));
	}
	TEST_CASE("the host form with secure false and true") {
		for (const char* host : { "127.0.0.1", "::1", "localhost" }) {
			CAPTURE(host);
			CHECK(require_tls_for_remote(host, false).has_value());
			CHECK(require_tls_for_remote(host, true).has_value());
		}
		for (const char* host : { "example.org", "0.0.0.0", "::" }) {
			CAPTURE(host);
			CHECK(needs_tls(require_tls_for_remote(host, false), standard,
				host));
			CHECK(require_tls_for_remote(host, true).has_value());
		}
		constexpr std::string_view listener =
			parser_strings::messages::net_remote_listener_needs_tls;
		CHECK(needs_tls(require_tls_for_remote("0.0.0.0", false, listener),
			listener, "0.0.0.0"));
	}
	TEST_CASE("the checks do not throw") {
		const connect_target t{};
		const std::string_view host = "h";
		static_assert(noexcept(require_tls_for_remote(t)));
		static_assert(noexcept(require_tls_for_remote(host, false)));
	}
}
