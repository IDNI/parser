[back to index](../README.md#classes-and-structs)

# line server

```
#include "net/line_server.h"
namespace idni;
```

## Raw lines

With `line_server_options::raw_lines`, the server gives each line to `session_handler::on_text` as text, with no JSON parse.

- Raw lines have no login line. So a tcp or websocket host other than the loopback makes a server open to the network. The caller chooses this.
- `authenticate`, the login limits and `first_line_timeout_seconds` do not apply, and `on_open` does not run.
- An empty line also reaches the handler.
- The start refuses `raw_lines` with `authenticate` or with `authenticate_challenge`.

## Challenge

With `line_server_options::authenticate_challenge`, the server sends the line `{"challenge":"<64 hex digits>"}` first. The client answers with its first line. `authenticate_challenge` gets that line, the peer and the nonce. The nonce is the text of the 64 hex characters of the challenge line, not the 32 bytes. So a proof covers that text.

- The nonce is 32 random bytes from `session_random`, or from `os_random_bytes` when it is empty. A failed fill refuses the connection with one error line that holds the report of the source.
- On a secure address, the challenge comes after the TLS handshake. On a WebSocket address, it is the first message after the upgrade.
- Each connection has its own nonce. The nonce is valid for one try on its connection. A refused proof closes the connection.
- A connection with no accepted proof counts in `max_pending` and has the first line timeout. It makes no handler.
- A refused proof counts in the login limits, as a refusal of `authenticate` does. In a login wait, a new connection gets no challenge.
- The start refuses `authenticate_challenge` with `authenticate` or with `raw_lines`.
- The program compares a proof in constant time, for example with `constant_time_equal` or `CRYPTO_memcmp`, so the time of a refusal tells nothing about the right proof. The section [The login proof](line_net.md#the-login-proof) has an example.

## Refusals

A refused client gets its answer, and then the server ends the connection. A refusal is the busy message, a refused login, a login wait, a first line that does not parse, a long line under `oversize_policy::reply_and_close`, an HTTP answer to a WebSocket upgrade, or the message of a refused origin.

- A tcp or local socket client gets the end of the output after the answer. The server then drops the input of the client for up to 1 second and 64 KiB, and closes. So the close sends no reset that can drop the answer.
- After its answer, a refused client holds no session place and no place of `max_pending`. A refused upgrade holds no place of `max_pending` also during the write of its answer.
- At most 64 refused connections and upgrades end in this way at a time. Above that bound, the server closes a new refused connection at once.
- The write of an HTTP answer and the message and close of a refused origin also end after 1 second at most, also when the client reads nothing.
- A WebSocket session ends with its close handshake.

With `raw_line_ends` on a `local_socket` or `tcp` address, `on_text` gets each line with its `"\r\n"` or `"\n"`.

- The last bytes at the end of the input with `eof_ends_line` have no end.
- A websocket message comes as it came.
- `max_line` counts the line with no `"\n"`.
- The start refuses `raw_line_ends` without `raw_lines`.

## TLS

- `max_pending` also counts the TLS handshakes in flight. Over the limit, the server refuses a new connection with `busy_message`. A secure connection over the limit, tcp or websocket, closes at once before its handshake, with no answer and no drain.
- In a login wait, a secure connection also closes at once before its handshake, with no answer and no drain. The server logs `login-wait`. So a client in a login wait cannot make the server do a private key step.
- After its last answer, a secure tcp connection sends the `close_notify`. Then the server ends its TCP output and drops the input below TLS, as in the section Refusals. The 1 second of the drain also bounds the write of the `close_notify`. Examples are a refusal, the close of a handler and the end of the input with `eof_ends_line`.
- An HTTP answer to a secure WebSocket upgrade also sends the `close_notify`, then ends the TCP output and drains in the same way.
- Other closes send no `close_notify`: the write timeout, the first line timeout, the idle close, a read error, a stop, and a close above the 64 places of the drain.
- A secure WebSocket session and a refused origin over TLS end with the close handshake. Then Beast sends the `close_notify`, within the time of the close handshake. A close while output waits, or at a stop, sends no `close_notify`.
- `tls_handshake_timeout_seconds` bounds only the TLS handshake, not the close.
- On a secure address, `first_line_timeout_seconds` and `upgrade_timeout_seconds` start after the TLS handshake.

## Session ids

- Each session id is 128 random bits from `session_random`, or from `os_random_bytes` when it is empty. The nonce of a challenge comes from the same source.
- A failed fill refuses the connection with one error line that holds the report of the source. With `os_random_bytes`, the code is `entropy_unavailable`.

## Replies of a worker

A handler that answers from a worker thread calls `reply_sink::hold()` on the io loop before the work starts. It posts the reply and the matching `release()` back with `line_server_post`.

- `close()` ends the connection after the queued lines are written and each hold is released.
- A lost connection, a timeout or a server stop ends the connection at once, also with holds. Then `on_close` runs.
- The sink is gone after `on_close` returns. The handler drops its sink pointer in `on_close`, and a posted reply or release after that does nothing.
- Each `release()` needs a matching `hold()`. Release each hold after the reply, after a failed computation and after a failed thread start.
- With `idle_timeout_seconds` 0, a held session with no output stays open until its release.
