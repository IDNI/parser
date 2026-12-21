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
that `authenticate` gets. So a login sends a proof, for example an HMAC over a nonce, and never the token itself. The
library has no code for the proof. The program makes it in the client and checks it in `authenticate`. The server
sends no nonce: before the first line it sends only the error line of a refused connection. So the client makes the
nonce. The program must refuse a nonce that it got before, because a session log can hold the proof. The page
[secrets](secrets.md) has the rule.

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
