// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__FILESYSTEM_H__
#define __IDNI__PARSER__UTILITY__FILESYSTEM_H__

#include <array>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <ostream>
#include <streambuf>
#include <string>
#include <string_view>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "diagnostics.h"

/** @brief A thin portable layer over the platform file API. */
namespace idni::fs {

/**
 * @brief The encoding the platform file API takes.
 * On Windows this is UTF-16. Everywhere else it is raw bytes. A
 * caller holding a UTF-8 string converts it with @ref to_path.
 */
#ifdef _WIN32
using path = std::wstring;
#else
using path = std::string;
#endif

/**
 * @brief The result type this namespace returns.
 * @tparam T the value type a successful call holds.
 * This alias exists so a caller needs no diagnostics spelling.
 */
template <typename T>
using result = diagnostics::result<T>;

/**
 * @brief Converts a UTF-8 string to the platform path encoding.
 * @param utf8 the string to convert.
 * @return the same text as a path. POSIX keeps it as is, and
 * Windows widens it to UTF-16.
 * @see to_utf8
 */
path to_path(const std::string& utf8);

/**
 * @brief Converts a path in the platform encoding to UTF-8.
 * @param p the path to convert.
 * @return the same text as a UTF-8 string. POSIX keeps it as is,
 * and Windows narrows it from UTF-16.
 * @see to_path
 */
std::string to_utf8(const path& p);

/**
 * @brief Checks whether a path names an existing file.
 * @param p the path to check.
 * @return true when the file exists, and false otherwise. A missing
 * file is not an error, so this returns a plain bool instead of a
 * result<T>.
 */
bool exists(const path& p);

/// True when @p p names an existing folder, false for a file or no path.
bool is_directory(const path& p);

/**
 * @brief Reads the size of a file.
 * @param p the path to the file.
 * @return on success, the size in bytes. On failure, an error with
 * code::io_error, the path in label::path, and the OS error code in
 * label::error_number.
 */
result<size_t> size(const path& p);

/**
 * @brief Deletes a file.
 * @param p the path to the file.
 * @return on success, true. On failure, an error with code::io_error,
 * the path in label::path, and the OS error code in label::error_number.
 */
result<bool> unlink(const path& p);

/// Writes @p content to a file, creating or overwriting it. A failure is
/// code::io_error with label::path. An open error also gives the system
/// error number in label::error_number.
result<bool> write(const path& p, std::string_view content);

/**
 * @brief Replaces a file with new content, so a reader sees the old or
 * the new file and never a part of one.
 * A new temp file with a unique name in the same folder gets mode 0600
 * on POSIX, the content and an fsync (F_FULLFSYNC on macOS). A rename
 * replaces @p p, then a sync of the folder makes the rename durable. On
 * Windows the temp file is flushed and one MoveFileExW call replaces the
 * target. Two writers of one path never share a temp file.
 * @note The new file has mode 0600 on POSIX, also when the old file had
 * a wider mode. A symlink at @p p is replaced by the file, and the
 * target of the link stays as it is.
 * @note On Windows, the call fails while another handle holds @p p open
 * without FILE_SHARE_DELETE.
 * @param p the path to the file.
 * @param content the bytes to write.
 * @return on success, true. On failure, an error with code::io_error
 * and the failing path in label::path.
 */
result<bool> replace(const path& p, std::string_view content);

/// Replaces a file below a trusted folder, with no link in @p relative.
/// docs/filesystem.md gives the refusals: code::invalid_argument,
/// code::link_refused and code::io_error.
result<bool> replace_below(const path& start, const path& relative,
	std::string_view content);

/// Reads a regular file below a trusted folder, with no link in
/// @p relative. The refusals are those of replace_below().
result<std::string> read_below(const path& start, const path& relative);

/// Creates private folders below a trusted folder, with no link in
/// @p relative. The refusals are those of replace_below(), and
/// docs/filesystem.md gives the modes.
result<bool> create_private_dirs_below(const path& start, const path& relative);

/**
 * @brief Creates every missing folder of a path.
 * A folder that this call creates gets mode 0700 on POSIX. A folder
 * that exists keeps its mode.
 * @param p the folder path.
 * @return on success, true. On failure, an error with code::io_error,
 * the failing path in label::path and the system error number in
 * label::error_number.
 */
result<bool> create_private_dirs(const path& p);

/// The absolute path of a local file with no ".", no ".." and no link, so
/// two paths of one file give one name. A missing tail keeps its text. An
/// error has code::io_error, label::path and label::error_number.
result<path> canonical(const path& p);

/// @p p with its "." and ".." parts resolved by the text only.
path lexically_normal(const path& p);

/// @p name in the folder of @p file, or @p name when it is absolute or when
/// @p file is empty. This call reads no file.
path beside(const path& file, const path& name);

/// Replaces a leading "~" or "~/" of the UTF-8 path @p p by the home
/// folder: HOME, or USERPROFILE on Windows. docs/filesystem.md gives the
/// errors.
result<std::string> expand_home(std::string_view p);

class file_ostream;

/**
 * @brief Opens a file for append, readable by its owner only.
 * The call opens the file once, and the stream writes through that open
 * file. A child program does not inherit it: the fd has O_CLOEXEC on
 * POSIX, and the handle is not inheritable on Windows.
 * A new file gets mode 0600 on POSIX, and an existing file with a wider
 * mode gets 0600 too. On POSIX, a symlink at @p p is an error. The
 * stream is binary, so a line ends with LF on every system.
 * @param p the path to the file.
 * @return on success, the open stream. On failure, an error with
 * code::io_error, the failing path in label::path and the system error
 * number in label::error_number.
 */
result<file_ostream> open_private_append(const path& p);

/// The bytes of a whole file. A failure is code::io_error with label::path.
/// An open error, and a read error when the system sets one, also gives
/// the system error number in label::error_number.
result<std::string> read(const path& p);

/// Opens a C stream with the fopen mode @p mode, for example "rb" or "wb".
/// The stream is null when the file does not open. On null, errno holds
/// the system error number.
FILE* open_stream(const path& p, const char* mode);

/**
 * @brief Finds the directory for temporary files.
 * @return on success, the directory path. On failure, an error with
 * code::io_error.
 * Asks std::filesystem first. On Windows, it then falls back to a
 * native temporary-path lookup, which can still fail. On POSIX, it
 * falls back to "/tmp" and never fails.
 * @see temp_filename
 */
result<path> temp_dir();

/**
 * @brief Reserves a fresh, uniquely named temporary file.
 * @param prefix a UTF-8 name to seed the file name.
 * @return on success, the native path of the file this call just
 * created. On failure, an error. A malformed or unsafe prefix gets
 * code::invalid_argument, with the prefix in label::value. A failing
 * OS call gets code::io_error, with the attempted path in
 * label::path where one exists.
 * @post The file exists on disk and is empty, once this call
 * returns a value.
 * @note This call creates the file. It does not only choose a name.
 * @note On Windows, it keeps only the first three UTF-16 units of
 * the prefix, and records a warning when it must cut the prefix.
 * @note On POSIX, it rejects a prefix that holds a path separator
 * or a NUL.
 * @see temp_dir
 */
result<path> temp_filename(const std::string& prefix);

/**
 * @brief Creates a new, uniquely named folder in the temporary directory.
 * @param prefix a UTF-8 name to seed the folder name.
 * @return on success, the native path of the folder this call just
 * created. On failure, an error. A malformed prefix, or one that holds a
 * '/', a '\\', a ':' or a NUL on any platform, gets code::invalid_argument,
 * with the prefix in label::value. A failing OS call gets code::io_error,
 * with the attempted path in label::path.
 * @post The folder exists and is empty, once this call returns a value.
 * On POSIX, it has mode 0700.
 * @note On Windows, it stops after 1000 tries of a taken name, with
 * code::io_error, the last path in label::path and 1000 in label::limit.
 * @note The caller removes the folder.
 * @see temp_dir
 */
result<path> temp_folder(const std::string& prefix);

/**
 * @brief A native file handle.
 * This is a raw handle, not an owning type. A caller that opens one
 * closes it, through @ref close.
 */
#ifdef _WIN32
using file_handle = HANDLE;
#else
using file_handle = int;
#endif

/// The value that never names an open file: INVALID_HANDLE_VALUE on
/// Windows, -1 elsewhere.
inline const file_handle invalid_file_handle =
#ifdef _WIN32
	INVALID_HANDLE_VALUE;
#else
	-1;
#endif

/**
 * @brief A write-only stream buffer over one open file.
 * It owns the handle and closes it in its destructor, after it writes
 * the buffered bytes. A failed write makes overflow and sync fail, so
 * the stream of the buffer gets badbit.
 */
class file_outbuf : public std::streambuf {
public:
	explicit file_outbuf(file_handle f);
	~file_outbuf() override;
	file_outbuf(const file_outbuf&) = delete;
	file_outbuf& operator=(const file_outbuf&) = delete;
	bool is_open() const;
	file_handle native_handle() const;
	/// Writes the buffered bytes and closes the file. False when a write
	/// or the close fails.
	bool close();
protected:
	int_type overflow(int_type ch) override;
	int sync() override;
private:
	bool write_all(const char* s, size_t n);
	bool flush_buffer();
	file_handle f_;
	std::array<char, 4096> buf_{};
};

/**
 * @brief An output stream that owns one open file through a
 * @ref file_outbuf. A default stream has no file and bad state.
 */
class file_ostream : public std::ostream {
public:
	file_ostream();
	explicit file_ostream(file_handle f);
	file_ostream(file_ostream&& o) noexcept;
	file_ostream& operator=(file_ostream&& o) noexcept;
	bool is_open() const;
	/// The handle of the file, or invalid_file_handle.
	file_handle native_handle() const;
	/// Writes the buffered bytes and closes the file. A failure sets
	/// badbit.
	void close();
private:
	std::unique_ptr<file_outbuf> buf_;
};

/// An exclusive lock on a file, so only one writer uses a resource. It binds
/// to the open file, not to the process, and the file stays after the
/// release. docs/filesystem.md gives the rules and the limits.
class file_lock {
public:
	file_lock() = default;
	~file_lock();
	file_lock(const file_lock&) = delete;
	file_lock& operator=(const file_lock&) = delete;
	file_lock(file_lock&& o) noexcept;
	file_lock& operator=(file_lock&& o) noexcept;

	/// Opens or creates @p p and takes an exclusive lock with no wait. A
	/// lock that another open file holds is code::locked.
	/// docs/filesystem.md gives the other errors.
	static result<file_lock> try_lock(const path& p);

	/// Releases the lock now when no other descriptor has the same open file,
	/// also when the close fails. A lock that holds nothing does nothing. A
	/// failure is code::io_error with label::path and label::error_number.
	result<void> unlock();

	/// True while the object holds the lock.
	bool locked() const;

private:
	file_lock(file_handle f, path p);
	// Zero or the system error, with no allocation, so the destructor and
	// the move can call it.
	int release() noexcept;
	file_handle f_ = invalid_file_handle;
	path p_;
};

/**
 * @brief The access mode for a mapped file.
 * The enumerators sit directly in idni::fs, not behind mmap_mode::,
 * because this is a plain enum.
 * MMAP_NONE opens no file and maps nothing. A memory_map_allocator
 * in this mode falls back to plain std::allocator.
 * MMAP_READ opens and maps the file read-only.
 * MMAP_WRITE opens and maps the file for reading and writing, and
 * creates the file first when it does not exist.
 */
enum mmap_mode { MMAP_NONE, MMAP_READ, MMAP_WRITE };

/**
 * @brief One mapped region, with the handle the platform needs to
 * unmap it.
 * @warning A default-constructed mapping names no memory. Only pass
 * a mapping that @ref map returned.
 */
struct mapping {
	void* data = nullptr;   ///< The mapped memory, or null when unmapped.
	size_t size = 0;        ///< The mapped size, in bytes.
#ifdef _WIN32
	HANDLE mh = nullptr;    ///< The mapping object CreateFileMappingW returns.
	bool read_only = false; ///< map made it with MMAP_READ.
#endif
};

/**
 * @brief Opens an existing file.
 * @param p the path to the file.
 * @param m the access mode. MMAP_READ opens it read-only, and any
 * other mode opens it for reading and writing.
 * @return on success, an open file_handle. On failure, an error
 * with code::io_error, the path in label::path, and the OS error
 * code in label::error_number.
 * @post The caller closes the returned handle, through @ref close.
 */
result<file_handle> open(const path& p, mmap_mode m);

/**
 * @brief Creates a file, or opens it if it already exists.
 * @param p the path to the file.
 * @param m the access mode. Ignored on POSIX, where creating a file
 * always opens it for reading and writing.
 * @return on success, an open file_handle. On failure, an error
 * with code::io_error, the path in label::path, and the OS error
 * code in label::error_number.
 * @post The caller closes the returned handle, through @ref close.
 * @note On Windows, this opens the file with write access, because only
 * a write-open creates a missing file.
 */
result<file_handle> create(const path& p, mmap_mode m);

/**
 * @brief Closes a file handle.
 * @param f the handle to close.
 * @return on success, true. On failure, an error with
 * code::io_error and the OS error code in label::error_number.
 * @post @p f no longer names an open file.
 */
result<bool> close(file_handle f);

/**
 * @brief Reads the size of an open file.
 * @param f the open file.
 * @return on success, the size in bytes. On failure, an error with
 * code::io_error and the OS error code in label::error_number. Unlike
 * size(const path&), this overload has no path to report.
 */
result<size_t> size(file_handle f);

/**
 * @brief Grows or shrinks an open file to an exact size.
 * @param f the open file.
 * @param n the new size, in bytes.
 * @return on success, true. On failure, an error with
 * code::io_error and the OS error code in label::error_number.
 * @post The file is exactly @p n bytes long.
 */
result<bool> resize(file_handle f, size_t n);

/**
 * @brief Writes to an open file at its current position.
 * @param f the open file.
 * @param content the bytes to write.
 * @return on success, the number of bytes written, which can be
 * less than content.size(). On failure, an error with
 * code::io_error and the OS error code in label::error_number.
 * @warning Unlike write(const path&, ...), this overload never
 * checks for a short write. A caller compares the returned count
 * against content.size() itself.
 */
result<size_t> write(file_handle f, std::string_view content);

/**
 * @brief Maps an open file into memory.
 * @param f the open file.
 * @param n the number of bytes to map.
 * @param m the access mode. MMAP_READ maps it read-only, and any
 * other mode maps it for reading and writing.
 * @return on success, the mapping. On failure, an error with
 * code::io_error and the OS error code in label::error_number.
 * @pre @p f stays open for the life of the mapping. @ref sync
 * reads it back on Windows.
 * @post A caller undoes this with @ref unmap.
 */
result<mapping> map(file_handle f, size_t n, mmap_mode m);

/**
 * @brief Flushes a mapped region to disk.
 * @param f the file that map used to produce @p r. Windows flushes
 * the file handle as well as the mapped view, so sync needs it. A
 * POSIX msync needs only the mapping.
 * @param r the mapping to flush.
 * @return on success, true. On failure, an error with
 * code::io_error and the OS error code in label::error_number.
 */
result<bool> sync(file_handle f, const mapping& r);

/**
 * @brief Unmaps a mapped region.
 * @param r the mapping to undo.
 * @return on success, true. On failure, an error with
 * code::io_error and the OS error code in label::error_number.
 * @post On success, r no longer names any memory: its fields reset
 * to their default state.
 */
result<bool> unmap(mapping& r);

} // namespace idni::fs

#include "filesystem.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__FILESYSTEM_H__
