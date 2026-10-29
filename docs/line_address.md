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

## Loopback hosts

```
bool is_loopback_host(std::string_view host);
```

`is_loopback_host()` is true when `host` names this machine:

- `localhost` in any ASCII letter case
- an IPv4 address in `127.0.0.0/8`
- the IPv6 address `::1` in any of its text forms
- an IPv4 address of `127.0.0.0/8` mapped into IPv6

`host` has no brackets and no port. The IRI address parse reads it, so it
uses the shared IRI parser, and only one thread may call it at a time. A zone
id, a name with a trailing dot, a short or octal IPv4 form, trailing text, an
embedded NUL byte and any other name give false. A host over 45 bytes, the
longest IPv6 text, gives false with no parse.

## The TLS rule

```
diagnostics::result<void> require_tls_for_remote(const connect_target& t,
	std::string_view message = parser_strings::messages::net_remote_needs_tls)
	noexcept;
```

`require_tls_for_remote()` passes when a connection to `t` needs no TLS or
has it: a `local_socket` target, a secure target or a loopback host. Else it
gives an error with the code `invalid_argument`, `message` and the host in
`label::value`. `message` is a static text of the caller, for example
`A remote node address needs TLS`. The report keeps a copy.

```
diagnostics::result<void> require_tls_for_remote(std::string_view host,
	bool secure,
	std::string_view message = parser_strings::messages::net_remote_needs_tls)
	noexcept;
```

The host form is the same rule for a tcp or websocket listener on `host`
with the TLS flag `secure`. A server that binds an address of its
configuration calls it before the start. The message
`parser_strings::messages::net_remote_listener_needs_tls` is
`A listener on a remote address needs TLS`.

The checks call `is_loopback_host()`, so the rule of its section about
threads applies. A failed allocation gives the code `out_of_memory`, and
another failure of the check gives the code `internal_error`.
