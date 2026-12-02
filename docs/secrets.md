# Secrets

`secret_bytes` (src/utility/secret_bytes.h) holds the bytes of one secret:
a private key, a password or a token.

## What the type does

- It has no copy, no stream output and no JSON conversion. So a secret
  cannot go into a log, a report or a reply by accident.
- It wipes its bytes before it frees them.
- `zeroed` and `copy_of` report a failed allocation with
  `code::out_of_memory`. The text constructor and `push_back` cannot
  report it, so they end the process with `std::abort()`.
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

- root, and a debugger or a memory read by another process of the same
  user.
- hibernation. The system writes the locked pages to disk too.
- each copy of the secret outside `secret_bytes`: the text that the caller
  gives to the constructor, the input buffers, the network buffers and the
  buffers of the kernel. These copies are not locked and not marked. Only
  the code that owns a copy can wipe it.
- WebAssembly. The memory is one linear buffer, so no page is locked and
  no page is kept out of a dump.

## Locked memory

Each secret locks at least one page. A limit of 64 KiB (`RLIMIT_MEMLOCK`
on some Linux systems) gives `locked()` false after about 16 secrets. On
Windows the limit is the working set of the process.

## The duty of a consumer

- Wipe the own copy of the text with `idni::wipe` after the constructor or
  `copy_of`.
- Read `locked()` and `no_dump()`, and warn when one of them is false. A
  program that forks also reads `wiped_on_fork()`.
