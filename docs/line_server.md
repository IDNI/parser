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
- The start refuses `raw_lines` with `authenticate`.

## Refusals

A refused client gets its answer, and then the server ends the connection. A refusal is the busy message, a refused login, a login wait, a first line that does not parse, a long line under `oversize_policy::reply_and_close`, an HTTP answer to a WebSocket upgrade, or the message of a refused origin.

- A tcp or local socket client gets the end of the output after the answer. The server then drops the input of the client for up to 1 second and 64 KiB, and closes. So the close sends no reset that can drop the answer.
- After its answer, a refused client holds no session place and no place of `max_pending`. A refused upgrade holds no place of `max_pending` also during the write of its answer.
- At most 64 refused connections and upgrades end in this way at a time. Above that bound, the server closes a new refused connection at once.
- The write of an HTTP answer and the message and close of a refused origin also end after 1 second at most, also when the client reads nothing.
- A WebSocket session ends with its close handshake.
