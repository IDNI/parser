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
On Linux, a debugger that is attached before the call keeps its access.
On macOS the call stops only a debugger attach. Each other POSIX system
gets only `RLIMIT_CORE` 0. WebAssembly gets no guard. The library gives
the call, and a consumer calls it one time at its start and prints its
warnings. The program `tgf` does not call `harden_process()`.

On Windows, a crash ends the process before Windows Error Reporting
runs. A fail-fast crash skips this step, but a report holds no heap. No
setting outside the process changes. The access list of the process denies
the read, write, thread, handle and access list rights, and the owner gets
no implicit right to change the list. An administrator with the debug
privilege can still read the memory. The call also replaces the unhandled
exception filter of the whole program and adds two flags to its error
mode. A filter that the program sets later takes the place of this one.

On macOS, `PT_DENY_ATTACH` stops a debugger attach, not each read, so
`memory_reads_blocked` is always false and the program warns. A process
that already runs under a debugger skips `PT_DENY_ATTACH`, because the
call ends it.

## Reading a secret

`read_secret()` (src/utility/secret_prompt.h) reads one line from the
terminal with the echo off, past the stdio buffer. A stdin that is no
terminal is read through the stdio buffer, and that buffer is not wiped.
The line buffer of the terminal driver in the kernel is not wiped either.

A stdin that is no terminal reads one line, and the order with earlier
reads stays. Give a secret through a terminal where the memory matters.
LF ends the line. A CR right before the LF or before the end of the input
is dropped too. Each other byte is part of the secret. The value is empty
at the end of the input. The prompt goes to stderr, then one line end
after the input. A Windows console gives the secret as UTF-8.

On a POSIX terminal, SIGINT, SIGTERM, SIGHUP or SIGQUIT during the read
gives the echo back and the error `answer_cancelled`. This is also true
for a signal that the program ignores. Then the signal acts as the
program set it, so a default action ends the process. A read of a pipe
sets no signal handler. On Windows, Ctrl+C gives the echo back, then the
console control handlers of the program run. When the process goes on,
the read gives `answer_cancelled`. When a handler cannot be set, the read
fails before the echo goes off. The signal state is global, so call
`read_secret()` from one thread at a time.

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
and then gets shorter by a backspace can lose bytes with no error.

## The duty of a consumer

- Call `harden_process()` one time at the start, and print its warnings.
- Wipe the own copy of the text with `idni::wipe` after `copy_of`.
- Read `locked()` and `no_dump()`, and warn when one of them is false. A
  program that forks also reads `wiped_on_fork()`.
