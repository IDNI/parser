// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__LINE_ADDRESS_H__
#define __IDNI__PARSER__NET__LINE_ADDRESS_H__

#include <cstdint>
#include <string>
#include <string_view>

#include "parser_strings.h"
#include "utility/diagnostics.h"

namespace idni {

/// The three transports of the line server and client.
enum class line_transport_kind {
	/// A Unix domain socket, or a named pipe on Windows. The default,
	/// because the server can check the peer user.
	local_socket,
	/// TCP, by default on 127.0.0.1. Only the proof in the first line
	/// checks a client, see line_server_options::authenticate.
	tcp,
	/// WebSocket, by default on 127.0.0.1, for a browser. One request in
	/// each text message.
	websocket,
};

/// The name of @p k: "local_socket", "tcp" or "websocket".
std::string_view kind_name(line_transport_kind k);

/// One address that the server listens on.
struct listen_address {
	line_transport_kind kind = line_transport_kind::local_socket;
	/// local_socket: the socket file path, created with mode 0600. On
	/// Windows the pipe name, for example `\\.\pipe\<name>`. A path over
	/// the system limit (about 104 to 108 bytes) is an error that names it.
	std::string path{};
	/// tcp and websocket. 0 lets the system pick a port.
	uint16_t port = 0;
	/// websocket: the HTTP path of the upgrade request, for example "/".
	std::string ws_path = "/";
	/// tcp and websocket: the IPv4 or IPv6 address to bind, with no
	/// brackets. An address other than the loopback opens the server to
	/// the network, so the caller chooses it.
	std::string host = "127.0.0.1";
	/// tcp and websocket: serve Transport Layer Security (TLS) with the
	/// certificate of line_server_options. A secure local_socket address is
	/// a start error.
	bool secure = false;
};

/// The address of a server, for a client.
struct connect_target {
	line_transport_kind kind = line_transport_kind::local_socket;
	/// local_socket: the socket path or the pipe name.
	std::string path{};
	/// tcp and websocket: host name or IP address, without brackets.
	std::string host{};
	uint16_t port = 0;
	/// websocket: the HTTP path.
	std::string ws_path = "/";
	/// tcp and websocket: require Transport Layer Security (TLS).
	/// A plain connection cannot meet this requirement.
	bool secure = false;
	/// local_socket: the user that the server process must run as. Empty is
	/// the user of this process. The text is a decimal user id on Unix and
	/// a SID text on Windows. No value of this field turns the check off.
	std::string server_user{};
};

/// The address rules of one program.
struct connect_address_rules {
	/// Scheme without "://", for example "tgf".
	std::string_view scheme;
	/// The socket path with no "~" left, for a target with no address.
	std::string default_socket_path;
	std::string_view default_host;
	uint16_t default_port;
};

/// Parse a connect argument. docs/line_address.md gives the forms. An empty
/// text gives the default socket. Other forms are an error.
diagnostics::result<connect_target> parse_connect_address(
	std::string_view text, const connect_address_rules& rules);

/// True when @p host, with no brackets and no port, names this machine. It
/// uses the shared IRI parser, so only one thread may call it at a time.
/// docs/line_address.md gives the names.
bool is_loopback_host(std::string_view host);

/// True when a connection to @p t stays on this machine: always for a
/// local_socket target, and is_loopback_host of the host for tcp and
/// websocket.
bool is_loopback(const connect_target& t);

/// Passes when a connection to @p t needs no TLS or has it, else an error
/// with code::invalid_argument and @p message. Only one thread may call it
/// at a time. docs/line_address.md gives the rule and the other errors.
diagnostics::result<void> require_tls_for_remote(const connect_target& t,
	std::string_view message = parser_strings::messages::net_remote_needs_tls)
	noexcept;

/// The rule of require_tls_for_remote for a tcp or websocket listener on
/// @p host: it passes when @p secure is true or @p host is a loopback host.
/// The caller does not call it for a local_socket listener.
diagnostics::result<void> require_tls_for_remote(std::string_view host,
	bool secure,
	std::string_view message = parser_strings::messages::net_remote_needs_tls)
	noexcept;

} // namespace idni

#include "line_address.tmpl.h"

#endif // __IDNI__PARSER__NET__LINE_ADDRESS_H__
