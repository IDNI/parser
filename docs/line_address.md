[back to index](../README.md#classes-and-structs)

# line address

```
#include "net/line_address.h"
namespace idni;
```

## The connect argument

```
diagnostics::result<connect_target> parse_connect_address(
	std::string_view text, const connect_address_rules& rules);
```

`parse_connect_address()` reads the connect argument of a client.
`rules.scheme` is the scheme of the program with no `://`, for example `tgf`.
The text has one of these forms:

- `<scheme>+unix://<path>`, or a path that starts with `/` or `~`
- on Windows, a pipe name that starts with two backslashes
- `<scheme>://<host>[:<port>][/]`, `<host>[:<port>]` or `[<ipv6>][:<port>]`
- `<scheme>s://<host>[:<port>][/]` for tcp over TLS
- `ws://<host>[:<port>][/<path>]`
- `wss://<host>[:<port>][/<path>]`

An empty text gives the default socket. Other forms are an error.
