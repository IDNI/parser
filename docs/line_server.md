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
