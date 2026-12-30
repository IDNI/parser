# Secrets

`secret_bytes` (src/utility/secret_bytes.h) holds the bytes of one secret:
a private key, a password or a token.

## What the type does

- It has no copy, no stream output and no JSON conversion. So a secret
  cannot go into a log, a report or a reply by accident.
- It wipes its bytes before it frees them.
- `zeroed` and `copy_of` report a failed allocation with
  `code::out_of_memory`. `try_push_back` then gives false and keeps the
  bytes as they were.
- It keeps its bytes in own pages. On POSIX it locks the pages with
  `mlock`. On Linux it also marks them with `MADV_DONTDUMP` and
  `MADV_WIPEONFORK`. On Windows it locks them with `VirtualLock`.
- `no_dump()` is true only on Linux. On the other systems it is always
  false.
- `constant_time_equal` compares two secrets. The time depends only on the
  sizes.

## What it stops

These guards cover the copy in `secret_bytes` only:

- a read of freed memory that held the secret,
- the secret in a log, a report or a reply,
- the copy in a core dump, when `no_dump()` is true,
- the copy in swap, when `locked()` is true,
- the copy in a forked child, when `wiped_on_fork()` is true (Linux 4.14
  and later). The child then reads zero bytes with the old size. A child
  must not use a secret of its parent, because in the child secrets of one
  size compare as equal. A lock does not go to a forked child, so
  `locked()` has no meaning there. A child makes a new `secret_bytes`.

## What it does not stop

- root.
- a debugger or a memory read by another process of the same user, when
  the program does not call `harden_process()` or when
  `memory_reads_blocked` is false. On macOS it is always false.
- hibernation. The system writes the locked pages to disk too.
- each copy of the secret outside `secret_bytes`: the text that the caller
  gives to `copy_of`, the input buffers, the network buffers and the
  buffers of the kernel. These copies are not locked and not marked. Only
  the code that owns a copy can wipe it.
- WebAssembly. The memory is one linear buffer, so no page is locked and
  no page is kept out of a dump.

## Locked memory

Each secret locks at least one page. A limit of 64 KiB (`RLIMIT_MEMLOCK`
on some Linux systems) gives `locked()` false after about 16 secrets. On
Windows the limit is the working set of the process.

## The process

`harden_process()` (src/utility/process_hardening.h) tries to turn core
dumps off and to block memory reads by other processes of the same user
(`PR_SET_DUMPABLE` 0 on Linux, the access list on Windows). Each step can
fail. A field of the result is then false, and the report holds a warning.
On Linux, a debugger that is attached before the call, and a descriptor of
`/proc/PID/mem` that is open before it, keep their access.
On macOS the call stops only a debugger attach. Each other POSIX system
gets only `RLIMIT_CORE` 0. WebAssembly gets no guard. The library gives
the call, and a consumer calls it one time at its start and prints its
warnings. The program `tgf` does not call `harden_process()`.

On Windows, a crash ends the process before Windows Error Reporting
runs. A fail-fast crash skips this step, but a report holds no heap. No
setting outside the process changes. The access list of the process denies
these rights to each user:

| Right | What it gives |
|---|---|
| `PROCESS_VM_READ` | a read of the memory |
| `PROCESS_VM_WRITE`, `PROCESS_VM_OPERATION` | a change of the memory |
| `PROCESS_CREATE_THREAD` | code that runs in the process |
| `PROCESS_CREATE_PROCESS` | a child of this process, also a clone of its memory |
| `PROCESS_DUP_HANDLE` | a handle of the process with more rights |
| `PROCESS_SUSPEND_RESUME` | a debugger attach |
| `PROCESS_SET_INFORMATION` | a change of the process, for example of its error mode |
| `WRITE_DAC`, `WRITE_OWNER` | a change of the access list |

The names and the documented uses come from the Microsoft page "Process
Security and Access Rights". That page does not name the clone and the
debugger attach. The owner gets no implicit right to change the list.
`memory_reads_blocked` true means that this access list is set. These ways
stay open:

- The threads have their own access lists, and the call does not change
  them. A process of the same user can open a thread and change its
  context, so it can run code in the process.
- A handle that is open before the call keeps its rights.
- A process with the debug privilege on gets each right of the table,
  also a process of the same user. A process with the take ownership
  privilege on gets `WRITE_OWNER`. An administrator holds both privileges.

The end of the process, the query rights, the quota right and a wait for
the process stay allowed. The call also replaces the unhandled
exception filter of the whole program and adds two flags to its error
mode. A filter that the program sets later takes the place of this one.

On macOS, `PT_DENY_ATTACH` stops a debugger attach, not each read, so
`memory_reads_blocked` is always false and the program warns. A process
that already runs under a debugger skips `PT_DENY_ATTACH`, because the
call ends it. The report then warns.

## Reading a secret

`read_secret()` (src/utility/secret_prompt.h) reads one line from the
terminal with the echo off, past the stdio buffer. A stdin that is no
terminal is read through the stdio buffer, and that buffer is not wiped.
The line buffer of the terminal driver in the kernel is not wiped either.

A stdin that is no terminal reads one line, and the order with earlier
reads stays. Give a secret through a terminal where the memory matters.
LF ends the line. A CR right before the LF or before the end of the input
is dropped too. Each other byte is part of the secret. The end of the input
ends the line, also in the middle of it. With no byte before it the value is
empty. A POSIX terminal that goes away, before the read or during it, gives
an error. The end of the input after a hangup is such an error, not an end
of the line. A closed stdin gives an error too. A signal in the middle of a
piped line does not end the read. The prompt goes to stderr after the echo
is off, then one line end after the input. An error before that writes no
prompt. A Windows console gives the secret as UTF-8. A NUL that comes right
after half of a surrogate pair is lost there.

On Windows, a pipe is read in binary mode, and the old mode of stdin comes
back after the read. A text mode read of the program before it can fill
the stdio buffer with the next lines. Such a read drops a CR before an LF
and ends at byte 0x1A, also in these lines. So a program that reads a
secret after other lines sets stdin to binary mode at its start.

Bytes typed before the prompt are part of the secret, and the screen can
show them. A line of a terminal ends at an LF. A terminal with ICRNL off
gives no LF for Enter, so there the read does not end at Enter. The same
holds for a Windows console with `ENABLE_LINE_INPUT` off. A POSIX terminal
with ICANON off is read with VMIN 1 and VTIME 0 for the time of the read.

On a POSIX terminal, SIGINT, SIGTERM, SIGHUP or SIGQUIT during the read
gives the echo back and the error `answer_cancelled`. This is also true for
a signal that the program ignores. SIGPIPE and SIGALRM do the same only
when they have the default action. Else the action of the program runs, and
the read goes on. Each other signal that ends the process leaves the echo
off. A program with an own handler that ends the process puts the echo back
itself, when the read does not catch that signal. After the read,
the process gets each caught signal, also one that another thread took. So
a default action ends the process. When the reading thread blocks a signal,
another thread can get it after the read returns. A child that a `fork`
makes during the read keeps these handlers, so it must set its own before
it calls `read_secret()`. A read of a pipe sets no signal handler. On
Windows, Ctrl+C gives the echo back,
then the console control handlers of the program run. When the process
goes on, the read gives `answer_cancelled`. When a handler cannot be set,
the read fails before the echo goes off. The signal state is global, so
call `read_secret()` from one thread at a time.

A read of a terminal that gives no line drops the typed bytes that nobody
read. This covers a signal, an error, the end of the input and a line over
the limit. When these bytes can stay, the report holds the warning
`secret_rest_stays`. A key that comes after this drop reaches the next
read. When the echo can stay off, the report holds the warning
`secret_echo_stays`. A process that is not in the foreground at the end of
the read drops no byte and changes no mode, so both warnings cover it. A
read that never took the terminal gives none of them.

On POSIX, the read opens the terminal of stdin a second time, so it never
blocks behind a signal. When the open fails, or when stdin is the master
side of a pty, it reads stdin. Then a signal between two steps of the read
can wait for the next key. A child of a
`fork` during the read keeps this descriptor until an `exec`.

On a POSIX terminal, the read waits until descriptor 2 takes output, for
example after Ctrl+S. Then it writes the prompt to `std::cerr`, which can
have another buffer. A caught signal ends this wait. A read that a signal
cancels wipes its part of the secret. Then the program gets its signals,
before the line end after the input. A write of the read changes no state of
`std::cerr`. When `std::cerr` failed before, the read writes nothing.

WebAssembly cannot turn the echo off, so the screen can show the secret.
The report then holds the warning `secret_echo_on`. A pipe looks like a
terminal there, so it gives the warning too. A read there drops no typed
bytes and gives no warning about them.

On a POSIX terminal, Ctrl+Z is a byte of the line and stops nothing. A
SIGTSTP from another process with the default action acts as SIGSTOP, when
the process group is not orphaned. During the stop, the terminal keeps the
echo off, and the typed bytes of an open line go to the next reader.
After a continue, the read takes the echo off, drops what was typed before
that, and shows the prompt again. A line that came with the echo on during
the read is dropped too. Between the continue and the echo change, a key
still shows on the screen, but it is no part of the secret.

A background process does not change the mode of the terminal. It stops
with SIGTTOU, as each background mode change does, until it is in the
foreground. When SIGTTOU has no default action or cannot stop the process,
the read gives `answer_cancelled`. The read blocks SIGTTIN, so a read from
the background does not stop with SIGTTIN. A background read then follows
the same rule.

A line longer than the maximum length gives the error `secret_too_long`
with the limit in `label::limit`. The rest of that line is read and
dropped, so it does not reach the next read. So a pipe with no line end
cannot fill the locked memory.

When the system gives no page for the secret, the read wipes the bytes and
gives the error `out_of_memory`. The rest of that line is dropped too.

A terminal can cut a long line. So `read_secret()` also refuses each line
that has the size of the system limit or more:

| System | Limit | Source |
|---|---|---|
| Linux | 4095 bytes | termios(3) |
| Other POSIX systems | `MAX_CANON` of the terminal, else 255 bytes | `fpathconf()` |
| Windows console | 254 UTF-16 units | the line buffer of 256 units in the console host |

The largest secret of a terminal is one byte or unit below the limit. The
terminal edits the line before the read. A line that goes over the limit
and then gets shorter by a backspace can lose bytes with no error. On BSD
and macOS, lines that nobody read yet count for the limit too. So a line
that the user typed before can make a shorter secret lose bytes.

The REPL fronts ask for a secret with `ask_secret()`. Both fronts refuse a
secret longer than `secret_max_size` bytes. When the system gives no page
for the secret, both wipe the bytes, drop the later keys of the question
and give `out_of_memory`. In pipe mode, the line rules of
`read_secret()` apply in both fronts: no byte is a control key, and the
rest of a long line is dropped.

On a terminal, the key that ends a question drops all keys behind it in both
fronts, also the next lines of a paste. This drop ends when no key comes for
0.1 s. So a key typed in that time is lost, and a line of a paste that comes
after a longer pause is a statement. An input with no pause keeps the
question open until a signal. In the FTXUI front, a very fast input can hold
that signal back.

On a terminal, the legacy front reads the keys in raw mode. Ctrl-C or
Ctrl-D gives `answer_cancelled`. The LF of a CR LF that ended the line before
the question is no part of the secret. A terminal that turns the CR into an
LF before the REPL reads it gives two line ends, for example for keys typed
before the start of the REPL. The question then gets an empty secret. An
escape sequence is no part of the secret, and a lone Escape does nothing.
Each other control byte is a byte of the secret, also Ctrl+Z. On
POSIX, the rules of `read_secret()` for signals, a stop and a continue
apply, and also its rules for the prompt, the line end and the warning
`secret_rest_stays`. The report can hold that warning with a value too.
During the question, Ctrl-C is a key, so it does not end a wait for the
output. When the end of another `repl` gave the terminal back, the front
reads the line with `read_secret()`. On Windows, the keys are UTF-8 with
each code page of the console, also a character of Alt and the number pad.
Half of a surrogate pair gives U+FFFD. The front wipes the bytes that it
reads.
A pipe read of the FTXUI front on Windows uses binary mode, so byte 0x1A
does not end the input.

On a terminal, the FTXUI front reads a secret in a dialog. Escape, Ctrl-C
or Ctrl-D gives `answer_cancelled`. The dialog keeps only the keys of
characters, so Ctrl+Z and the other control keys are no part of the
secret. Each key comes as a `std::string` of an FTXUI event. This library
wipes its own copies of these strings in the dialog. It also wipes the
keys that it keeps during an evaluation, when a question or the end of the
REPL drops them. FTXUI does not wipe its copies. A signal that FTXUI does
not catch, for example SIGQUIT, and a SIGTSTP reach the handler of the
program before the dialog wipes its part of the secret.

The keys typed before the dialog opens go to no statement, not to the
input line and not to the history. The same holds for the keys that the end
of the dialog drops. A key that comes before the dialog, and that nobody
read yet, is part of the secret. A key that comes after the close goes to
the input line. When the keys behind the Enter can stay, the report holds
the warning
`secret_rest_stays`, also with a value. A process that is not in the
foreground drops no key, so the warning covers it. The screen can
show the keys typed during a stop, so a stop and a continue close the
dialog with `answer_cancelled` before the key that ends the question.
In the 0.1 s behind that key, a stop and a continue keep the answer, and the
dialog drops the keys of that stop. The dialog catches SIGCONT for this, so a
SIGCONT handler of the program does not run while the dialog is open.
When a shell sets the echo on during a
stop, FTXUI hides the keys again only after that check, so a key of the
first 15 ms after the continue can show. FTXUI sets the old mode for a
short time between two screens, so a key typed while a dialog opens or
closes can show.

## Random bytes

```
#include "utility/os_random.h"
```

- `os_random_bytes(out)` fills `out` from the entropy source of the
  system: `BCryptGenRandom` on Windows, `getrandom` on Linux and
  `/dev/urandom` on the other systems. No weaker source takes over.
- A failed fill or a short read gives the code `entropy_unavailable`, with
  the size in `label::size` and the system error in `label::error_number`.
  On Windows, that number is the `NTSTATUS` of `BCryptGenRandom`.
- `random_source` is a function that fills a whole span or gives an error.
  `os_random_bytes` is the source of production code. A test gives a
  source that fails, to reach the error path of its caller.
- `random_secret(n)` and `random_secret(n, source)` give a new
  `secret_bytes` of `n` random bytes, filled in place. An empty source
  gives `invalid_argument`. A failed allocation gives `out_of_memory`. A
  failed fill drops the secret and keeps the report of the source.

## Hex output

```
#include "utility/hex.h"
```

- `append_hex(out, bytes)` appends two lowercase hex digits for each byte.
  `out` is a container with `push_back(char)`, for example `std::string`
  or `secret_bytes_sink`. So the hex text of a secret needs no
  `std::string`. A failed allocation sets `failed` of the sink.
- `append_hex(out, v, width, upper)` appends the lowest `width` hex digits
  of `v`, the high digit first. A width above 16 gives leading zeros.
- `hex_digits` and `hex_digits_upper` are the two digit tables.

## A login proof

A line server never gets a token. A program sends a proof over a nonce, for
example an HMAC with its key. [line net](line_net.md) gives the protocol.

- With `authenticate_challenge` on the server and `answer_challenge` on the
  client, the server makes the nonce. A nonce is valid for one try on its
  own connection.
- The nonce is the text of the 64 hex characters of the challenge line.
  The proof covers that text, not the 32 random bytes.
- The key of the proof stays in `secret_bytes` in the program. The library
  holds no key. `hmac_sha256` of `net/hmac.h` makes the proof.
- Compare a proof in constant time, for example with
  `constant_time_equal` or `CRYPTO_memcmp`. A compare with `==` can show
  the length of the right prefix in its time.
- A live relay of a proof stays possible through a false server. So a
  server that is not on the loopback needs TLS.

## The duty of a consumer

- Call `harden_process()` one time at the start, and print its warnings.
- Wipe the own copy of the text with `idni::wipe` after `copy_of`.
- Read `locked()` and `no_dump()`, and warn when one of them is false. A
  program that forks also reads `wiped_on_fork()`.
- Never give a secret to the parser. Read the raw bytes into
  `secret_bytes` outside the parser, and give the parser only a name, a
  path or a value that is no secret. The parse option `quote_input` false
  keeps the input out of a syntax error, but it makes no parse of a secret
  safe.
