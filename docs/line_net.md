[back to index](../README.md#classes-and-structs)

# line net: the local transports and the user checks

```
#include "net/line_address.h"
#include "net/line_transport.h"
#include "net/line_server.h"
namespace idni;
```

The library `tauparser_net` has three transports: `local_socket`, `tcp` and `websocket`. This page is about
`local_socket`. On Unix it is a Unix domain socket. On Windows it is a named pipe. It is the default transport,
because each side can check the user of the other side.

## The rule

A local client sends its requests only to a server of the expected user. A request and its answer are private to the
user, so a server of another user must not get them. The server accepts only a client of its own user. No option
turns off the check of the client side.

No request carries a secret. The JSON parser reads each line of a server without `raw_lines`, also the first line
that `authenticate` gets. So a login sends a proof, for example an HMAC over a nonce, and never the token itself.
`hmac_sha256` of `net/hmac.h` makes the proof in the client and in the server, and `constant_time_equal` of
`utility/secret_bytes.h` compares the two. The section [The login proof](#the-login-proof) has an example.

A server with `authenticate_challenge` makes the nonce. It sends `{"challenge":"<64 hex digits>"}` as its first line.
The nonce is the text of these 64 hex characters. A client with `connect_options::answer_challenge` reads this line
first. The function gets the nonce and gives the proof fields, and the client sends them in its first line.

- The nonce is valid for one try on its own connection. A refused proof closes the connection and counts in the login
  limits. So a proof that a false server keeps is of no use on the real server later.
- A client with `answer_challenge` sends no proof when the first line is no challenge, or when no line comes before
  `connect_timeout_seconds`. The open then fails with a clear error.
- A client with no `answer_challenge` that gets a challenge line fails with a clear error and takes it as no hello.
  Its first line holds no answer to the challenge. When `authenticate_challenge` refuses that line, the refusal
  counts in the login limits.
- A live relay stays possible: a false server can pass the challenge of the real server to the client at the same time,
  and pass the proof back. The challenge does not stop it. So a server that is not on the loopback needs TLS, and the
  client checks the certificate.
- The program compares a proof in constant time.

A server with `authenticate` sends no nonce: before the first line it sends only the error line of a refused
connection. So the client makes the nonce. The program must then refuse a nonce that it got before, because a session
log can hold the proof. The page [secrets](secrets.md) has the rule.

## The login proof

```
#include "net/hmac.h"

diagnostics::result<secret_bytes> hmac_sha256(
	std::span<const std::byte> key, std::span<const std::byte> message);
```

The result holds the 32 bytes of the HMAC-SHA256. A failure gives an error and no bytes: `secret_out_of_memory` with
the code `out_of_memory`, or `net_hmac_failed` with the code `internal_error`.

The message is the nonce text, so the 64 hex characters of the challenge line. The program selects the field name
and the text form of the proof. In this example both sides hold the same key in the `secret_bytes` value `key`:

```
// The client, in answer_challenge. The field "proof" gets the hex text.
auto proof = hmac_sha256(key.bytes(), std::as_bytes(std::span(nonce)));
if (!proof.has_value()) ... // give the error, and send no proof
std::string hex;
append_hex(hex, proof->bytes());

// The server, in authenticate_challenge. sent_hex is the field "proof".
auto expected = hmac_sha256(key.bytes(), std::as_bytes(std::span(nonce)));
if (!expected.has_value()) ... // refuse the login
secret_bytes expected_hex;
secret_bytes_sink out{ expected_hex };
append_hex(out, expected->bytes());
const bool accepted = !out.failed && constant_time_equal(
	expected_hex.bytes(), std::as_bytes(std::span(sent_hex)));
```

`append_hex` is in `utility/hex.h`. It writes lowercase digits, so both sides use lowercase hex.

The browser build of `tauparser_net` links no BoringSSL, so it has no `hmac_sha256`. A program for the browser needs
its own code for the proof.

## The expected user

```
struct connect_target {
	...
	std::string server_user{};
};
```

`server_user` names the user that the server process must run as. An empty text is the user of the client process.
This is the default. A program sets another user only for a server that runs as a service user.

| Platform | Text of `server_user` | Empty text |
|---|---|---|
| Unix | a decimal user id, for example `1000` | the effective user id of the client (`geteuid`) |
| Windows | a SID text, for example `S-1-5-18` | the user SID of the token of the client process |

On Unix the text is only decimal digits. A value above the range of `uid_t`, and the value `(uid_t)-1`, are
invalid, because `(uid_t)-1` means "no user".

## The client check

`line_connect()` checks the server user before it sends a byte.

- Unix: after the connect, the client reads the user of the peer with `SO_PEERCRED` on Linux and with `getpeereid`
  on the other systems. It compares that user with the expected user.
- Windows: the client opens the pipe with `SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION`, so the server cannot
  act as the client user. Then it reads the process id of the server with `GetNamedPipeServerProcessId`, the token
  of that process, and the user SID of the token. It compares that SID with the expected SID with `EqualSid`.

When the check fails, the client closes the connection and gives an error.

Limit of Windows: `GetNamedPipeServerProcessId` gives the process id of the process that made the pipe instance.
That process can give the handle to another process and exit, and a new process can then get the same id.

## The server check

- Unix: `line_server_options::require_same_user` is `true` by default. The server reads the peer user of each
  connection and refuses a client of another user with `net_peer_refused`. The server compares with its effective
  user id. The socket file gets the mode `0600`.
- Windows: each pipe instance has the security descriptor `O:<user SID>D:(A;;GA;;;<user SID>)`. The user of the
  server process is the owner and has full access. No other user has access. The first instance has
  `FILE_FLAG_FIRST_PIPE_INSTANCE`, so a failed first create prevents the server from starting. Each instance
  checks its owner, so the listener refuses a pipe of another user before use. After an owner refusal, the listener
  reports one error per episode and retries after `accept_retry_ms`. A successful owner check ends the episode.
  Open sessions continue. Before the session takes an accepted handle, the listener creates the next pending
  instance to keep the pipe name. A failed create keeps the retry path. Each instance has `PIPE_REJECT_REMOTE_CLIENTS`.
  The listener keeps the pipe name while it runs. When a session ends and the listener has no pending instance, the
  listener disconnects the pipe of that session and uses it as the next pending instance. A failed accept keeps its
  pipe. After a client that left at once, the pipe listens again at once. After another error, it listens again after
  `accept_retry_ms`. One rare case gives the name free: an accept fails, its disconnect fails, and the next create
  fails. Then no instance holds the name until the retry after `accept_retry_ms`. A stop closes all pipes.
  A disconnect drops the reply that the client did not read yet. So after a last answer, for example a busy
  refusal, the server keeps the pipe until the client closes its end. It waits at most 1 second and drops at most
  64 KiB of input. Then it disconnects the pipe. A stop closes the pipe at once, and the client can still read the
  answer. The server keeps at most 64 connections of all transports in this wait. When 64 connections wait, a
  refusal reuses its pipe at once, and the client can lose the answer.

The descriptor names the owner. Without an owner, the pipe gets the default owner of the token. For an
administrator this is the group `BUILTIN\Administrators`, not the user.

## The pipe name rule

On Windows, `listen_local()` of the server and `line_connect()` of the client accept only a name of the form
`\\.\pipe\<name>`. The word `pipe` can have any ASCII letter case. The name:

- is not empty,
- holds only the ASCII characters `A-Z`, `a-z`, `0-9`, `.`, `_` and `-`,
- does not end in a dot.

Windows changes a `\\.\` path before it opens it. It changes `/` to `\`, it resolves `..`, and it removes the
trailing dots of a name. So a name with other characters can open another pipe or a path outside of the pipes.
`is_local_pipe_name()` in `net/line_transport.h` gives the rule.

## The end of a stream

After Asio reads the close of the peer, the next read waits for a new epoll event, and no event comes. The close of
a stream is final. So after `read_line()` reads the close, the next read gives `closed` with no read of the
connection.

- A last line with no line end gives `ok` and that line after the close of the peer. The next read gives `closed`.
- After the close of the peer, each read gives the next line in the buffer. When no line is left, it gives `closed`.
- These rules apply with each `timeout_seconds`, also with 0.

## The time limits

`line_limits` has three time limits, in seconds.

- `connect_timeout_seconds` limits the name lookup with the connect of a tcp and a WebSocket target. The lookup
  and all addresses of the host share this one time. At the limit, `line_connect()` closes the socket, tries no
  next address and gives its error. The system cannot cancel a name lookup, so a slow lookup ends later on a
  thread of its own, and its result is dropped.
- At most `line_lookup_cap` (4) name lookups of the process run at the same time, because a lookup that hangs
  keeps its thread until the system gives up. A connect that finds the cap full waits for a free place within its
  own `connect_timeout_seconds`. At the limit, it gives the error of a late lookup. With 0, the connect waits for a
  place with no end. A connect to a host whose lookup already runs takes the result of that lookup with its own
  port and needs no place. This is also true for another port of the same host. When the system gives no thread
  for a lookup, `line_connect()` gives the error of a failed lookup and throws nothing. A host that the system
  reads as an IP address needs no lookup thread and takes no place, so it connects also when the cap is full. The
  system reads it with `AI_NUMERICHOST`, so the address is the same as the lookup gives. Examples are `127.0.0.1`,
  `::1` and `fe80::1%1`.
- `connect_timeout_seconds` also limits the connect to a local socket on Unix. On Linux, this connect waits while
  the accept queue of the server is full. At the limit, `line_connect()` gives its error. A signal does not end
  the wait. With 0, the connect waits with no end. macOS refuses the connect at once when the queue is full, and
  Windows refuses the open at once when each pipe instance is in use.
- The TLS handshake and the WebSocket handshake each get the time of `connect_timeout_seconds` again.
  `line_client_open()` also uses it for the send of its request and for the read of the hello, each with the full
  time. `timeout_seconds` applies only after the hello.
- `timeout_seconds` limits each read and each write. With 0, they wait with no end.
- `close_timeout_seconds` limits the wait for the close message of the peer.
- A native transport adds each limit to the time of `std::chrono::steady_clock`. A limit past the latest time of
  that clock, for example `SIZE_MAX`, waits with no end, as 0 does. The clock holds about 292 years. The browser
  transport computes its deadline in a JavaScript number, so each limit there gives a deadline.

`peer_closed()` uses none of these limits. It takes only the bytes that are already there. A WebSocket peer that
sends without a pause always has bytes there, so the native transport ends the check after `line_stop_tick`
(50 ms) and gives `false`. The next `read_line()` continues the same message, so no byte is lost.

A TLS peer can send records with no application data without a pause, for example session tickets. BoringSSL
reads such records until it has application data. So the TLS transport also ends the check after
`line_stop_tick` and gives `false`. BoringSSL keeps each record that it read, and the next `read_line()` reads on.

## The stop of a read

`line_limits::stop` is a `std::function<bool()>`. It lets a caller end a `read_line()` that waits, for example
when the user stops an evaluation.

- With an empty function, `read_line()` waits as before, with no tick.
- With a function, the wait wakes each `line_stop_tick` (50 ms) and asks the function once. The first ask comes
  one tick after the start, so a line that is already on the way still reads. 50 ms ends a stop before a person
  sees a delay, and an idle read wakes only 20 times a second.
- True ends the read with `read_status::stopped` and closes the connection at once. The close sends no TLS
  `close_notify` and no WebSocket close frame, and waits for none. The answer of the stopped request can still
  come, so the connection cannot serve a next request. The next read gives `closed`, and a send gives
  `io_error`.
- A throw of the function closes the connection the same way. Then the exception leaves `read_line()`.
- The function applies only to `read_line()`. A connect, a send and a close do not ask it.
- `timeout_seconds` still applies. The first of the two ends the read.
- One `read_line()` keeps one deadline and one tick over all its waits. A stream read drops a line over
  `max_line` in many waits, one for each full buffer. A peer that fills the buffer faster than one tick still
  gets the ask, and the read still ends at its `timeout_seconds`.
- A stop and a timeout of a native transport close the socket first. So a peer that sends fast cannot hold the
  end of the read. A timeout sends no `close_notify` and no close frame, as a stop.
- The next tick starts after the function returns. A slow function delays the stop and the timeout, but the read
  still takes a line that comes.
- `read_status::stopped` is its own value, so the caller tells a stop apart from a timeout or a lost connection.
  `line_client_open()` and the REPL client give the error `code::stopped` with the message `net_read_stopped`.
- The browser WebSocket transport asks the function in the same tick: its JavaScript wait returns to C++ at each
  tick. A stop releases the socket at once and does not wait for its close event.

Set or change the function with `set_limits()`. The transport keeps a copy, and it asks the copy on the thread
that calls `read_line()`.

Each `read_line()` makes its own copy of the function when it starts, and asks only that copy. So the function
can call `set_limits()` on the same transport during the wait:

- The read that runs keeps the function that it started with. The new function applies from the next read.
- The stream transports make the read buffer for a new `max_line` after the wait, because the wait still uses the
  old buffer. The new `max_line` already applies to the line of the read that runs.
- A function that keeps state in its captures gets a fresh copy of that state in each read. Keep shared state
  behind a pointer.
- The function must not call `read_line()`, a send or `close()` of the same transport.

## The errors

| Message constant | Code | When |
|---|---|---|
| `net_server_user_refused` | `io_error` | The server runs as another user than the expected user. The report has the path, the expected user and the actual user. |
| `net_server_user_unknown` | `io_error` | The client cannot read the user of the server. On Windows, a server of a service user can refuse the read of its token. |
| `net_bad_server_user` | `invalid_argument` | `server_user` is no decimal user id on Unix, or no SID text on Windows. |
| `net_own_user_unknown` | `io_error` | Windows: the client cannot read the user of its own process. |
| `net_pipe_name_form` | `invalid_argument` | Windows: the path does not follow the pipe name rule. |
| `net_pipe_owner_refused` | `io_error` | Windows: a new pipe instance has another owner than the server user. The listener reports one error per episode and retries after `accept_retry_ms`. Open sessions continue. |
| `net_pipe_owner_unknown` | `io_error` | Windows: the server cannot read the owner of a new pipe instance. The listener reports one error per episode and retries after `accept_retry_ms`. Open sessions continue. |
| `net_peer_refused` | `invalid_argument` | Unix: the server refuses a client of another user. |

The constants are in `parser_strings::messages` of `parser_strings.h`.

## Tests

`tests/net/doctest_line_transport.cpp` tests the client check on Unix and on Windows, and the pipe name rule on
each platform. `tests/net/doctest_line_server.cpp` tests the pipe name rule of `listen_local()`.
`tests/net/doctest_line_support.cpp` reads the owner and the access list of a pipe with `user_only_security`. The
Windows tests run in the Windows test jobs of the CI and in the MinGW cross build under wine.
