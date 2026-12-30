[back to index](../README.md#classes-and-structs)

# filesystem

```
namespace idni::fs;
```

`idni::fs` is a thin portable layer over the platform file API. It hides the difference between the POSIX calls and the Windows calls behind one set of functions. Every call that can fail returns a `diagnostics::result<T>`, aliased in this namespace as `fs::result<T>`. An error of a call that takes a path names the path in `label::path`. Most errors of a system call give the system error number in `label::error_number`.

The module lives in `src/utility/filesystem.h` (the portable API), `src/utility/temp_file.h` (the RAII temporary file), and `src/utility/memory_map.h` (the mapped-file object). Each header carries its `.tmpl.h` twin with the platform-specific definitions.


## fs::path

```
#ifdef _WIN32
using path = std::wstring;
#else
using path = std::string;
#endif
```

`fs::path` holds the encoding the platform file API takes. On Windows this is UTF-16. On every other platform this is raw bytes.

A caller that holds a UTF-8 string converts it to `fs::path` with `to_path`, and converts a `fs::path` back to UTF-8 with `to_utf8`.

```
path to_path(const std::string& utf8);
std::string to_utf8(const path& p);
```

A caller must not pass a UTF-8 string straight to a Windows file call. Windows reads that string as UTF-16 code units, not as UTF-8 bytes, and the resulting path is wrong.


## path operations

These functions take a `fs::path` and open no persistent handle.

```
bool exists(const path& p);
result<size_t> size(const path& p);
result<bool> unlink(const path& p);
result<bool> write(const path& p, std::string_view content);
result<bool> replace(const path& p, std::string_view content);
result<path> temp_dir();
result<path> temp_filename(const std::string& prefix);
result<std::string> expand_home(std::string_view p);
result<path> canonical(const path& p);
path lexically_normal(const path& p);
path beside(const path& file, const path& name);
```

`exists` answers a plain `bool`, not a `result<bool>`. A missing file is not an error, so the caller needs no error branch to ask the question.

`size` reads the size of a file, in bytes. `unlink` deletes a file. `write` creates or overwrites a file with the given content.

`replace` writes the content to a new temporary file, syncs it, and renames it over the file. A reader sees the old file or the new file. On Emscripten with threads, a worker in `replace` waits for the event loop of the main thread. A main thread that blocks while it waits for that worker never ends, for example in a join.

`temp_dir` finds the directory for temporary files. It asks `std::filesystem` first. On Windows it then falls back to a native temporary-path lookup, which can still fail. On POSIX it falls back to `/tmp` and never fails.

`temp_filename` reserves a fresh, uniquely named temporary file and creates it. It does not only choose a name: once the call returns a value, the file exists on disk and is empty. It validates the prefix as UTF-8 first. On Windows, it keeps only the first three UTF-16 units of the prefix, and records a warning when it must cut the prefix. On POSIX, it rejects a prefix that holds a path separator or a NUL.

`expand_home` replaces a leading `~` or `~/` of a UTF-8 path by the home folder: `HOME`, or `USERPROFILE` on Windows. A path without a leading `~` stays as it is. `~<user>` is an error with `code::invalid_argument` and the path in `label::path`. An unset or empty home variable is an error with `code::runtime_error` and the name of the variable in `label::name`.

`canonical` gives the one name of a local file: an absolute path with no `.` part, no `..` part and no symbolic link.
Two paths of one file give the same name. The part of the path that does not exist keeps its text, with its `.` and `..` parts resolved.
A failure is an error with `code::io_error`.

`lexically_normal` resolves the `.` and `..` parts by the text only. `beside` gives the path of a name from the folder of a file.
An absolute name stays as it is. These two functions read no file.


## replace

```cpp
result<bool> replace(const path& p, std::string_view content);
```

`replace` writes a unique temp file in the target folder, syncs it, and replaces the target with one rename. A reader sees either the old content or the new content. On POSIX, the new file has mode 0600. The call syncs the folder after the rename. A failure before the rename deletes the temp file, also when an allocation fails.

The call follows links in parent folders. It replaces a symbolic link at the final name and leaves that link's target unchanged. Use `replace_below` to refuse links below a trusted folder.

## replace_below and read_below

```cpp
result<bool> replace_below(const path& start, const path& relative,
    std::string_view content);
result<std::string> read_below(const path& start, const path& relative);
```

These calls take a trusted start folder and a relative file path. `replace_below` writes `content` and returns `true` on success. `read_below` returns the file's bytes on success. Neither call follows a symbolic link in a relative folder or at the final name. The final name must be a regular file, but `replace_below` also permits a missing final file.

The caller trusts `start` and its path. The call follows links in that path and opens the start folder for each call. Every relative folder must already exist. Neither call creates folders.

The relative path must be nonempty and must not be absolute. On POSIX, `/` separates its parts. Each part must be nonempty and must differ from `.` and `..`. A trailing `/`, doubled `/`, or NUL byte is invalid. For example, `a/b/data` is valid, but `a//data`, `a/../data`, and `/data` are invalid.

| Failure | Code |
| --- | --- |
| Empty or absolute relative path, empty part, `.`, `..`, or NUL | `code::invalid_argument` |
| Symbolic link in a relative folder or at the final name | `code::link_refused` |
| Final name is not a regular file, for example a folder or FIFO | `code::link_refused` |
| Missing folder, file in a relative folder part, or failed system call | `code::io_error` |
| Emscripten, after the relative path check passes | `code::unsupported_operation` |

For a walk refusal, `label::path` holds the start and the relative parts through the refused part. For example, a link at `first` in `first/b/data` gives a path that ends with `/first`. Invalid relative paths give the relative path in `label::path`. Emscripten gives the start path. Other file errors name the target path. A failed system call also gives its error number in `label::error_number`.

`replace_below` creates a unique temp file in the final folder. On POSIX, it has mode 0600 less the bits of the umask, also when the old file had wider permissions. The temp name is longer than the file name, so a file name near the name limit of the file system gives `code::io_error`. On POSIX, both calls open the last folder for reading, because the sync needs it, so this folder needs read permission. The call writes and syncs the temp file. POSIX closes it before the rename. Windows keeps it open for the rename by handle. The call then syncs the folder. The write and rename use the open folder handle. A failure before a successful rename deletes the temp file. A cleanup failure also enters the error report.

A failed folder sync after the rename returns `code::io_error` after the target content changes. An error therefore does not always mean that the old content remains. A link placed at the final name after the initial check never changes its target. The rename replaces the link, or fails when the link is a folder link on Windows.

`read_below` opens the final file without a link, then checks that the open file is regular. A FIFO cannot block the open, and a terminal device cannot become the controlling terminal. Both calls keep open folder handles during the relative walk, so a renamed folder does not redirect a later step through its replacement.


## create_private_dirs_below

```cpp
result<bool> create_private_dirs_below(const path& start, const path& relative);
```

`create_private_dirs_below` creates every missing folder of `relative` below the trusted `start` folder. It returns `true` on success, also when all folders already exist. It uses the same relative path rules and folder walk as `replace_below` and `read_below`. Links in the trusted start path are followed. A link in any relative part is refused.

On POSIX, each new folder has mode 0700, independent of the process umask. An existing folder keeps its mode. The call repairs a new folder's mode before it opens that folder, because a restrictive umask can remove all access permissions. The mode repair does not follow a symbolic link. Two callers can create the same folders. If one caller creates a part first, the other opens and checks it.

| Failure | Code |
| --- | --- |
| Bad relative path | `code::invalid_argument` |
| Symbolic link in a relative part | `code::link_refused` |
| File in a relative part or failed system call | `code::io_error` |
| Emscripten, after the relative path check passes | `code::unsupported_operation` |

`label::path` holds the start plus the relative parts through the failed part. Invalid input gives the relative path instead, and Emscripten gives the start path. A failed system call also gives `label::error_number`. A failure can leave folders that the call already created. The call does not undo those folders.

### Windows path and handle rules

The three calls are available on POSIX and Windows. On Windows, both `/` and `\` separate relative parts. A root name such as `C:` or a leading separator is invalid. A colon in any part is invalid, so a path cannot name an alternate data stream. A part that ends with a dot or space is also invalid. A device name is invalid without regard to case, also with an extension: `CON`, `NUL`, `PRN`, `AUX`, `COM0` to `COM9`, `LPT0` to `LPT9`, `COM` and `LPT` with the superscript digits `¹`, `²`, and `³`, `CONIN$`, and `CONOUT$`. The characters `<`, `>`, `"`, `|`, `?`, `*`, and the control characters 1 to 31 are invalid. Each invalid part gives `code::invalid_argument`.

Windows refuses every reparse point in a relative part or at the final file name, including cloud file tags. It returns `code::link_refused`. A link in the trusted start path is still followed. The walk opens each part relative to the parent folder handle and does not share delete access. The write creates, renames, and deletes its temp file through handles. It flushes the temp file before rename and the final folder after rename. A failed folder flush returns `code::io_error` after the content changes.

Mode 0600 for files and mode 0700 for new folders apply to POSIX. On Windows, new folders and the temp file inherit the access rules of the parent folder. Emscripten still returns `code::unsupported_operation` after the relative path check passes.


## the handle and mapping operations

```
using file_handle = HANDLE;   // Windows
using file_handle = int;      // everywhere else

inline const file_handle invalid_file_handle = ...;

enum mmap_mode { MMAP_NONE, MMAP_READ, MMAP_WRITE };

struct mapping {
    void*  data;
    size_t size;
};

result<file_handle> open(const path& p, mmap_mode m);
result<file_handle> create(const path& p, mmap_mode m);
result<bool>         close(file_handle f);
result<size_t>       size(file_handle f);
result<bool>         resize(file_handle f, size_t n);
result<size_t>       write(file_handle f, std::string_view content);
result<mapping>      map(file_handle f, size_t n, mmap_mode m);
result<bool>         sync(file_handle f, const mapping& r);
result<bool>         unmap(mapping& r);
```

A `file_handle` is a raw handle, not an owning type. The caller that opens or creates one closes it with `close`. `invalid_file_handle` is the value that never names an open file.

`open` opens an existing file on POSIX. On Windows, `open` with `MMAP_READ` opens an existing file, and `open` with another mode also creates a missing file. `create` creates a file, or opens it if it already exists. It always opens the file for reading and writing. On Windows, `create` is `open` with `MMAP_WRITE` when the mode is `MMAP_READ`.

`size`, `resize`, and `write` act on an already open handle. `write` on a handle never checks for a short write. The caller compares the returned count against the size of `content` itself, unlike `write(const path&, ...)`, which does check.

`map` maps an open file into memory and returns a `mapping`. The file named by `f` must stay open for the life of the mapping. `sync` flushes a mapped region to disk. It needs `f` because Windows also flushes the file handle, not only the mapped view. A map with `MMAP_READ` changes no data, so Windows flushes only its view. A read handle has no write access for the flush. `unmap` undoes a mapping and resets its fields to their default state on success.


## temp_file

`fs::temp_file` is an RAII temporary file.

`temp_file::create` reserves the file with `temp_filename`, then writes the given content into it. The object takes ownership of the file as soon as the file exists, before the write runs. A failing write therefore still leaves the destructor free to delete the file. An exception from `create`, for example `std::bad_alloc`, leaves no file behind. The destructor makes no allocation.

`path()` returns the path of the file in UTF-8, not in the native path encoding.

The destructor deletes the file it owns. A moved-from `temp_file` owns nothing, so its destructor deletes nothing.


## file_lock

`fs::file_lock` is an exclusive lock on a file. Use it to make sure that only one writer uses a resource, for example a data folder.

```
class file_lock {
public:
    static result<file_lock> try_lock(const path& p);
    result<void> unlock();
    bool locked() const;
};
```

`try_lock` opens or creates the file at `p` and takes an exclusive lock. It does not wait. A new file gets mode 0600 less the bits of the umask on POSIX. A child program does not inherit the handle.

| Failure | Code |
|---|---|
| Another open file holds the lock. | `code::locked` |
| The platform is WebAssembly. | `code::unsupported_operation` |
| A symbolic link, a junction, a folder or another file that is not regular is at `p`. | `code::io_error` |
| A system call fails. | `code::io_error`, with the system error number in `label::error_number` |

Each error names the path in `label::path`. A caller tests `report().first_error_code() == code::locked` to tell a held lock from an I/O error.

`unlock` closes the open file of the object. This releases the lock now when no other descriptor has the same open file. A lock that holds nothing does nothing. The destructor also releases the lock, but it drops a close error. Call `unlock` to see that error.

The object can move and cannot copy. A moved-from lock holds nothing.

On POSIX, the lock is a `flock` on a file that `open` opens with `O_NOFOLLOW`. On Windows, the lock is a `LockFileEx` over the whole file, on a handle that `CreateFileW` opens with `FILE_FLAG_OPEN_REPARSE_POINT`.

The lock binds to the open file, not to the process. A second `try_lock` of the same path fails also in the same process. The operating system releases the lock when the last descriptor of the open file closes, also after a crash. On POSIX, a forked child shares the open file. It keeps the lock until it closes its copy, exits, or starts another program, also after an `unlock` in the parent.

The lock file stays after the release. A removal of the file races with a new lock of the same path: a second process can lock the old file while a third process makes a new file. Thus the lock never deletes the file.

Limits:

- Only the last part of the path is checked for a symbolic link. A symbolic link in a parent folder is followed.
- To refuse a link in each folder below a trusted folder, use `replace_below`, `read_below`, and `create_private_dirs_below`.
- No lock on a network file system is promised.
- WebAssembly has one process and no real lock, so `try_lock` always fails there.


## memory_map

`fs::memory_map` opens a file and maps it into memory as two separate steps. It moves through three states.

| State | Meaning | Reached by |
|---|---|---|
| `CLOSED` | No file is open. | Default construction, or a successful `close`. |
| `UNMAPPED` | The file is open, not mapped. | A successful `open`. |
| `MAPPED` | The file is open and mapped. | A successful `map`. |

`open` needs the `CLOSED` state. `map` needs the `UNMAPPED` state. `unlink` needs the `CLOSED` state. `unmap` needs the `MAPPED` state. An `open`, a `map` or an `unlink` outside its state is an error with `code::invalid_state`. An `unmap` outside its state is a redundant call. `close` unmaps first when the object is `MAPPED`, then closes the handle, and moves to `CLOSED`. An error of the sync or of the unmap ends `close` early, and the handle stays open. After a failed unmap, the state stays `MAPPED`.

`data()` answers null unless the state is `MAPPED`.

The constructor takes a size. Zero, its default, means autodetect the size from the file once it is open. An empty filename means a temporary file, which `close` deletes.

Each operation returns a `result<bool>`. The object also keeps a `report` of its own, reached through `has_error()` and `report()`, so a caller can inspect a past failure later. A redundant `unmap` records a warning and answers `false`, not an error. A redundant `close` answers `false` and adds nothing to the report. The destructor makes no allocation and no report. A failing `open` leaves no open handle and no temporary file behind. An exception from `open` or from the constructor, for example `std::bad_alloc`, leaves none too. After such an `open` of a temporary file, `file_name` is empty again, and the next `open` makes a new temporary file.


## an ordinary path

Open a file, map it, read it, then close it.

```cpp
using namespace idni::fs;

memory_map mm(to_path("input.txt"), 0, MMAP_READ, false, false);

if (!mm.open().has_value()) { /* mm.report() holds the reason */ }
if (!mm.map().has_value())  { /* mm.report() holds the reason */ }

const char* data = static_cast<const char*>(mm.data());
// read mm.size() bytes starting at data

mm.close();
```
