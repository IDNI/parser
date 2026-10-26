// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__LINE_TRANSPORT_H__
#define __IDNI__PARSER__NET__LINE_TRANSPORT_H__

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

#include "net/line_address.h"
#include "utility/diagnostics.h"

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
/// socket or TCP it ends with one '\n'. On WebSocket it is one text
/// message.
struct line_transport {
	virtual ~line_transport() = default;
	/// Send @p line. False when the connection is gone.
	virtual bool send_line(std::string_view line) = 0;
	/// Read one line without its line end. A trailing carriage return is dropped.
	/// ok gives a line. Each other value names the one cause.
	virtual read_status read_line(std::string& line) = 0;
	virtual void close() = 0;
	/// Take new limits for the next reads and writes. A buffered part of
	/// the next line stays. Receive queue limits also apply to messages
	/// that wait in the queue.
	virtual void set_limits(const line_limits& limits) = 0;
};

/// Open a connection to @p target. For tcp and websocket it tries each
/// address of the host. A transport clears its read buffer at close.
diagnostics::result<std::unique_ptr<line_transport>> line_connect(
	const connect_target& target, const line_limits& limits = {});

} // namespace idni

#endif // __IDNI__PARSER__NET__LINE_TRANSPORT_H__
