// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__LINE_TRANSPORT_H__
#define __IDNI__PARSER__NET__LINE_TRANSPORT_H__

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

#include "net/line_address.h"
#include "parser_strings.h"
#include "utility/diagnostics.h"
#include "utility/line_break.h"

namespace idni {

/// Why read_line gave no line.
enum class read_status { ok, closed, timeout, too_long };

/// The bytes that end each line that a client sends.
enum class line_end { lf, crlf };

/// Limits of a line connection.
struct line_limits {
	/// Longest line or WebSocket message that read_line takes. 0 is no limit.
	size_t max_line = 16u * 1024 * 1024;
	/// Read and write timeout. 0 waits without end.
	size_t timeout_seconds = 0;
	/// The time of the name lookup and the connect. The TLS handshake and
	/// the WebSocket handshake each get this time again, so a secure
	/// connect can take three times this value. 0 waits without end.
	size_t connect_timeout_seconds = 30;
	/// The time that a WebSocket close waits for the close frame of the
	/// peer, and that a TLS close waits for the close_notify of the peer.
	size_t close_timeout_seconds = 5;
	/// Maximum message count in the receive queue. 0 is no limit.
	/// Only the browser WebSocket transport keeps this queue. Overflow
	/// clears it, gives too_long once and closes the connection.
	size_t max_buffered_messages = 64;
	/// Maximum payload bytes in the receive queue. 0 is no limit.
	/// Only the browser WebSocket transport keeps this queue. Overflow
	/// clears it, gives too_long once and closes the connection.
	size_t max_buffered_bytes = 16u * 1024 * 1024;
	/// PEM file of trusted CA certificates for a secure tcp or WebSocket
	/// target. Empty uses SSL_CERT_FILE or SSL_CERT_DIR, else the system CA
	/// store. Plain transports and the browser ignore it.
	std::string ca_file{};
	/// tcp and local_socket only: a WebSocket message has no line end.
	/// read_line takes both line ends whatever this value is.
	idni::line_end line_end = idni::line_end::lf;
};

/// One line connection on any transport. A line is UTF-8 text. On a
/// socket or TCP the transport adds the line end. On WebSocket a line is
/// one text message.
/// peer_closed() reads with no wait and keeps each byte for the next read.
/// Unread bytes give false. A close that is still on the way gives false.
struct line_transport {
	virtual ~line_transport() = default;
	/// Send @p line, which holds no line end. A CR, an LF or a NUL gives
	/// invalid_argument with its offset and sends nothing. A connection
	/// that is gone gives io_error.
	diagnostics::result<void> send_line(std::string_view line) {
		diagnostics::result<void> r;
		if (!check_line(r, line)) return r;
		if (!write_line(line)) return lost(std::move(r));
		return std::move(r).with_value();
	}
	/// Read one line without its line end. A trailing carriage return is dropped.
	/// ok gives a line. Each other value names the one cause.
	virtual read_status read_line(std::string& line) = 0;
	/// True when a read with no wait shows that the peer ended the connection.
	virtual bool peer_closed() = 0;
	virtual void close() = 0;
	/// Take new limits for the next reads and writes. A buffered part of
	/// the next line stays. Receive queue limits also apply to messages
	/// that wait in the queue.
	virtual void set_limits(const line_limits& limits) = 0;

protected:
	/// Send a checked @p line and its line end. False when the connection
	/// is gone.
	virtual bool write_line(std::string_view line) = 0;

private:
	static bool check_line(diagnostics::result<void>& r,
		std::string_view line)
	{
		const auto at = line_break_offset(line);
		if (!at) return true;
		r.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_line_has_line_end,
			{ { parser_strings::label::offset, *at } });
		return false;
	}
	static diagnostics::result<void> lost(diagnostics::result<void>&& r) {
		r.error(diagnostics::code::io_error,
			parser_strings::messages::net_connection_lost);
		return std::move(r);
	}
};

/// True when @p path is not empty and fits the address of a local socket:
/// the sun_path of a Unix socket, or the limit of a Windows pipe name.
bool local_socket_path_fits(std::string_view path);

/// True when @p path has the form `\\.\pipe\<name>` of a local Windows
/// pipe. "pipe" can have any ASCII letter case. The name is not empty, holds
/// only the ASCII characters A-Z a-z 0-9 . _ - and does not end in a dot.
bool is_local_pipe_name(std::string_view path);

/// Open a connection to @p target. For tcp and websocket it tries each
/// address of the host. A transport clears its read buffer at close.
diagnostics::result<std::unique_ptr<line_transport>> line_connect(
	const connect_target& target, const line_limits& limits = {});

} // namespace idni

#endif // __IDNI__PARSER__NET__LINE_TRANSPORT_H__
