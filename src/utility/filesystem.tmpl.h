// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__FILESYSTEM_TMPL_H__
#define __IDNI__PARSER__UTILITY__FILESYSTEM_TMPL_H__

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <memory>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winternl.h>
#include <io.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#ifndef __EMSCRIPTEN__
#include <sys/file.h>
#endif
#endif

#include "filesystem.h"
#include "characters.h"
#include "environment.h"
#include "../parser_strings.h"

namespace idni::fs {

#ifdef _WIN32
inline path to_path(const std::string& utf8) { return idni::utf8_to_wide(utf8); }
inline std::string to_utf8(const path& p) { return idni::wide_to_utf8(p); }
#else
inline path to_path(const std::string& utf8) { return utf8; }
inline std::string to_utf8(const path& p) { return p; }
#endif

#ifdef _WIN32
inline bool exists(const path& p) {
	return ::GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}
inline bool is_directory(const path& p) {
	const DWORD a = ::GetFileAttributesW(p.c_str());
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
#else
inline bool exists(const path& p) {
	struct stat s;
	return ::stat(p.c_str(), &s) == 0;
}
inline bool is_directory(const path& p) {
	struct stat s;
	return ::stat(p.c_str(), &s) == 0 && S_ISDIR(s.st_mode);
}
#endif

#ifdef _WIN32
inline result<size_t> size(const path& p) {
	using label = idni::parser_strings::label;
	result<size_t> r;
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!::GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &data))
		return r.with_error(diagnostics::code::io_error,
			"failed to get file size",
			{{label::path, to_utf8(p)},
				{label::error_number, static_cast<int_t>(::GetLastError())}});
	LARGE_INTEGER sz;
	sz.HighPart = static_cast<LONG>(data.nFileSizeHigh);
	sz.LowPart = data.nFileSizeLow;
	return r.with_value(static_cast<size_t>(sz.QuadPart));
}
#else
inline result<size_t> size(const path& p) {
	using label = idni::parser_strings::label;
	result<size_t> r;
	struct stat s;
	if (::stat(p.c_str(), &s) != 0)
		return r.with_error(diagnostics::code::io_error,
			"failed to get file size",
			{{label::path, p},
				{label::error_number, static_cast<int_t>(errno)}});
	return r.with_value(static_cast<size_t>(s.st_size));
}
#endif

namespace detail {

// These primitives return zero or the system error without allocating.
inline int unlink_error(const path& p) noexcept {
#ifdef _WIN32
	return ::DeleteFileW(p.c_str()) ? 0 : static_cast<int>(::GetLastError());
#else
	return ::unlink(p.c_str()) == 0 ? 0 : errno;
#endif
}

inline int close_error(file_handle f) noexcept {
#ifdef _WIN32
	return ::CloseHandle(f) ? 0 : static_cast<int>(::GetLastError());
#else
	return ::close(f) == 0 ? 0 : errno;
#endif
}

inline int sync_error(file_handle f, const mapping& m) noexcept {
#ifdef _WIN32
	// FlushFileBuffers needs write access, and a read map changes no data.
	if (!::FlushViewOfFile(m.data, m.size)
			|| (!m.read_only && !::FlushFileBuffers(f)))
		return static_cast<int>(::GetLastError());
	return 0;
#else
	(void)f;
	return ::msync(m.data, m.size, MS_SYNC) == 0 ? 0 : errno;
#endif
}

inline int unmap_error(mapping& m) noexcept {
#ifdef _WIN32
	if (!::UnmapViewOfFile(m.data)) return static_cast<int>(::GetLastError());
	(void)close_error(m.mh);
	m = mapping{};
	return 0;
#else
	if (::munmap(m.data, m.size) != 0) return errno;
	m = mapping{};
	return 0;
#endif
}

} // namespace detail

inline result<bool> unlink(const path& p) {
	using label = idni::parser_strings::label;
	result<bool> r;
	if (const int error = detail::unlink_error(p))
		return r.with_error(diagnostics::code::io_error,
			"failed to delete file",
			{{label::path, to_utf8(p)},
				{label::error_number, static_cast<int_t>(error)}});
	return r.with_value(true);
}

inline result<bool> close(file_handle f) {
	using label = idni::parser_strings::label;
	result<bool> r;
	if (const int error = detail::close_error(f))
		return r.with_error(diagnostics::code::io_error,
			"failed to close file",
			{{label::error_number, static_cast<int_t>(error)}});
	return r.with_value(true);
}

inline result<bool> sync(file_handle f, const mapping& m) {
	using label = idni::parser_strings::label;
	result<bool> r;
	if (const int error = detail::sync_error(f, m))
		return r.with_error(diagnostics::code::io_error,
			"failed to sync mapped memory",
			{{label::error_number, static_cast<int_t>(error)}});
	return r.with_value(true);
}

inline result<bool> unmap(mapping& m) {
	using label = idni::parser_strings::label;
	result<bool> r;
	if (const int error = detail::unmap_error(m))
		return r.with_error(diagnostics::code::io_error,
			"failed to unmap file",
			{{label::error_number, static_cast<int_t>(error)}});
	return r.with_value(true);
}

inline FILE* open_stream(const path& p, const char* mode) {
#ifdef _WIN32
	const std::wstring m(mode, mode + std::strlen(mode));
#ifdef _MSC_VER
	FILE* f = nullptr;
	// the callers read errno, and _wfopen_s gives its error as the result
	if (const errno_t e = ::_wfopen_s(&f, p.c_str(), m.c_str())) errno = e;
	return f;
#else
	return ::_wfopen(p.c_str(), m.c_str());
#endif
#else
	return std::fopen(p.c_str(), mode);
#endif
}

inline result<std::string> read(const path& p) {
	using label = idni::parser_strings::label;
	result<std::string> r;
	std::unique_ptr<FILE, int (*)(FILE*)> f(open_stream(p, "rb"), &std::fclose);
	if (!f) {
		const int open_errno = errno;
		return r.with_error(diagnostics::code::io_error,
			idni::parser_strings::messages::cannot_open_file,
			{{label::path, to_utf8(p)},
				{label::error_number, static_cast<int_t>(open_errno)}});
	}
	std::string text;
	// a wasm stack holds 64 KB by default, so the buffer goes on the heap
	std::vector<char> buf(1 << 16);
	// fread need not set errno, so a zero means no number
	errno = 0;
	for (size_t n; (n = std::fread(buf.data(), 1, buf.size(), f.get())) != 0; )
		text.append(buf.data(), n);
	const bool failed = std::ferror(f.get()) != 0;
	const int read_errno = errno;
	f.reset();
	if (failed && read_errno != 0) {
		return r.with_error(diagnostics::code::io_error,
			"failed to read the file",
			{{label::path, to_utf8(p)},
				{label::error_number, static_cast<int_t>(read_errno)}});
	}
	if (failed) {
		return r.with_error(diagnostics::code::io_error,
			"failed to read the file", {{label::path, to_utf8(p)}});
	}
	return r.with_value(std::move(text));
}

inline result<bool> write(const path& p, std::string_view content) {
	using label = idni::parser_strings::label;
	result<bool> r;
	FILE* f = open_stream(p, "wb");
	if (!f) {
		const int open_errno = errno;
		return r.with_error(diagnostics::code::io_error,
			"failed to open the file for writing",
			{{label::path, to_utf8(p)},
				{label::error_number, static_cast<int_t>(open_errno)}});
	}
	size_t written = std::fwrite(content.data(), 1, content.size(), f);
	bool short_write = written != content.size();
#ifdef _WIN32
	// fclose only hands the bytes to the system cache, not to the disk.
	const bool synced = !short_write && std::fflush(f) == 0
		&& ::FlushFileBuffers(reinterpret_cast<HANDLE>(
			::_get_osfhandle(::_fileno(f))));
	const DWORD sync_error = synced ? 0 : ::GetLastError();
#endif
	bool flush_failed = std::fclose(f) != 0;
	int flush_errno = errno;
	if (short_write) {
		return r.with_error(diagnostics::code::io_error,
			"failed to write the file",
			{{label::path, to_utf8(p)}});
	}
#ifdef _WIN32
	if (!synced) {
		return r.with_error(diagnostics::code::io_error,
			"failed to write the file to the disk",
			{{label::path, to_utf8(p)},
				{label::error_number, static_cast<int_t>(sync_error)}});
	}
#endif
	if (flush_failed) {
		return r.with_error(diagnostics::code::io_error,
			"failed to flush the file",
			{{label::path, to_utf8(p)},
				{label::error_number, static_cast<int_t>(flush_errno)}});
	}
	return r.with_value(true);
}

// One definition for every translation unit, so no unnamed namespace.
namespace detail {

// The error of a private folder or file: the path and the system error.
inline void private_path_error(diagnostics::report& rep,
	std::string_view msg, const path& p, int err,
	diagnostics::code code = diagnostics::code::io_error)
{
	using label = idni::parser_strings::label;
	rep.error(code, msg,
		{ { label::path, to_utf8(p) },
		  { label::error_number, static_cast<int_t>(err) } });
}

// The error of a private file when the system gives no error number.
inline void private_path_error(diagnostics::report& rep,
	std::string_view msg, const path& p,
	diagnostics::code code = diagnostics::code::io_error)
{
	using label = idni::parser_strings::label;
	rep.error(code, msg,
		{ { label::path, to_utf8(p) } });
}

// The temp file of fs::replace is <path><temp_infix><unique part>.
inline constexpr std::string_view temp_infix = ".tmp.";

class unique_handle {
public:
	explicit unique_handle(file_handle f = invalid_file_handle) : f_(f) {}
	~unique_handle() { reset(); }
	unique_handle(const unique_handle&) = delete;
	unique_handle& operator=(const unique_handle&) = delete;
	unique_handle(unique_handle&& other) noexcept : f_(other.release()) {}
	unique_handle& operator=(unique_handle&& other) noexcept {
		if (this != &other) { reset(); f_ = other.release(); }
		return *this;
	}
	file_handle get() const { return f_; }
	file_handle release() { return std::exchange(f_, invalid_file_handle); }
	int reset() {
		return f_ == invalid_file_handle ? 0 : close_error(release());
	}
private:
	file_handle f_;
};

// Deletes a temp file below an open folder, with no allocation, until keep().
// Windows deletes it by its own handle, so the handle outlives the guard.
class temp_guard {
public:
#ifdef _WIN32
	explicit temp_guard(HANDLE file) : file_(file) {}
#else
	temp_guard(int folder, const path& name) : folder_(folder), name_(name) {}
#endif
	~temp_guard() { (void)remove(); }
	temp_guard(const temp_guard&) = delete;
	temp_guard& operator=(const temp_guard&) = delete;
	void keep() { armed_ = false; }
	// Zero or the system error.
	int remove() noexcept {
		if (!std::exchange(armed_, false)) return 0;
#ifdef _WIN32
		FILE_DISPOSITION_INFO disposition{TRUE};
		return ::SetFileInformationByHandle(file_, FileDispositionInfo,
			&disposition, sizeof(disposition))
			? 0 : static_cast<int>(::GetLastError());
#else
		return ::unlinkat(folder_, name_.c_str(), 0) == 0 ? 0 : errno;
#endif
	}
private:
#ifdef _WIN32
	HANDLE file_;
#else
	int folder_;
	const path& name_;
#endif
	bool armed_ = true;
};

inline path unique_suffix() {
	static std::atomic<unsigned> counter{0};
#ifdef _WIN32
	wchar_t unique[40];
	::swprintf(unique, 40, L"%lx.%x.%llx", ::GetCurrentProcessId(),
		counter.fetch_add(1),
		static_cast<unsigned long long>(::GetTickCount64()));
	return unique;
#else
	return std::to_string(::getpid()) + "."
		+ std::to_string(counter.fetch_add(1)) + "."
		+ std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
#endif
}

#ifdef _WIN32
// The Win32 path calls cannot open such a name, or they open a device.
inline bool windows_reserved_name(const path& part) {
	for (const wchar_t c : part)
		if ((c >= 1 && c <= 31) || (c != 0 && std::wcschr(L"<>\"|?*", c)))
			return true;
	path base = part.substr(0, part.find(L'.'));
	while (!base.empty() && base.back() == L' ') base.pop_back();
	for (auto& c : base) if (c >= L'a' && c <= L'z') c = static_cast<wchar_t>(c - L'a' + L'A');
	if (base == L"CON" || base == L"NUL" || base == L"PRN" || base == L"AUX"
			|| base == L"CONIN$" || base == L"CONOUT$") return true;
	if (base.size() != 4 || (base.compare(0, 3, L"COM") != 0 && base.compare(0, 3, L"LPT") != 0))
		return false;
	const wchar_t digit = base[3];
	return (digit >= L'0' && digit <= L'9') || digit == L'\u00B9' || digit == L'\u00B2'
		|| digit == L'\u00B3';
}
#endif

inline bool relative_parts(const path& relative, std::vector<path>& parts,
	diagnostics::report& rep)
{
	auto invalid = [&] {
		private_path_error(rep, "invalid relative path", relative,
			diagnostics::code::invalid_argument);
		return false;
	};
	if (relative.empty() || relative.find(path::value_type{}) != path::npos)
		return invalid();
#ifdef _WIN32
	const path separators = L"/\\";
#else
	const path separators = "/";
#endif
	for (size_t pos = 0; ; ) {
		const size_t end = relative.find_first_of(separators, pos);
		path part = relative.substr(pos, end == path::npos ? end : end - pos);
		if (part.empty() || part == to_path(".") || part == to_path(".."))
			return invalid();
#ifdef _WIN32
		if (part.find(L':') != path::npos || part.back() == L'.'
				|| part.back() == L' ' || windows_reserved_name(part))
			return invalid();
#endif
		parts.push_back(std::move(part));
		if (end == path::npos) return true;
		pos = end + 1;
	}
}

#ifndef _WIN32
// The whole of @p text, also after a short write or a signal.
inline bool write_all(int fd, std::string_view text) {
	while (!text.empty()) {
		const ssize_t n = ::write(fd, text.data(), text.size());
		if (n < 0 && errno == EINTR) continue;
		if (n <= 0) return false;
		text.remove_prefix(static_cast<size_t>(n));
	}
	return true;
}

inline bool sync_fd(int fd) {
#ifdef F_FULLFSYNC
	// fsync on macOS leaves the bytes in the disk cache. A file system
	// without F_FULLFSYNC falls back to fsync.
	if (::fcntl(fd, F_FULLFSYNC) == 0) return true;
#endif
	int rc;
	do rc = ::fsync(fd); while (rc != 0 && errno == EINTR);
	return rc == 0;
}

// A new temp file with a unique name next to @p p, mode 0600 from its
// open. O_EXCL never opens an existing file or follows a symlink, so
// another writer or a planted link cannot take it.
inline bool write_private_temp(const path& p, std::string_view text,
	path& temp)
{
	// mkstemp fills in the name in place, so nothing allocates after the open
	temp = p;
	temp.append(temp_infix).append("XXXXXX");
	unique_handle file(::mkstemp(temp.data()));
	if (file.get() < 0) { temp.clear(); return false; }
	::fcntl(file.get(), F_SETFD, FD_CLOEXEC);
	const bool ok = write_all(file.get(), text) && sync_fd(file.get());
	const int saved = errno;
	const int close_failure = file.reset();
	errno = ok ? close_failure : saved;
	return ok && close_failure == 0;
}

// A rename is durable only after the folder entry reaches the disk.
inline bool sync_folder(const path& dir) {
	const int fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd < 0) return false;
	const bool ok = sync_fd(fd);
	const int saved = errno;
	const bool closed = ::close(fd) == 0;
	if (!ok) errno = saved;
	return closed && ok;
}
#else
inline bool write_flushed_handle(HANDLE h, std::string_view text) {
	while (!text.empty()) {
		const DWORD chunk = static_cast<DWORD>(
			std::min<size_t>(text.size(), 1u << 30));
		DWORD n = 0;
		if (!::WriteFile(h, text.data(), chunk, &n, nullptr)) return false;
		if (n == 0) { ::SetLastError(ERROR_WRITE_FAULT); return false; }
		text.remove_prefix(n);
	}
	return ::FlushFileBuffers(h) != 0;
}

// A new temp file with a unique name next to @p p, with the whole of
// @p text flushed to the disk before the handle closes. CREATE_NEW never
// opens a file of another writer.
inline bool write_flushed_temp(const path& p, std::string_view text,
	path& temp)
{
	HANDLE h = INVALID_HANDLE_VALUE;
	for (int attempt = 0; attempt != 100; ++attempt) {
		temp = p + path(temp_infix.begin(), temp_infix.end()) + unique_suffix();
		h = ::CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr,
			CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (h != INVALID_HANDLE_VALUE
				|| ::GetLastError() != ERROR_FILE_EXISTS)
			break;
	}
	if (h == INVALID_HANDLE_VALUE) { temp.clear(); return false; }
	const bool ok = write_flushed_handle(h, text);
	const DWORD saved = ::GetLastError();
	const bool closed = ::CloseHandle(h) != 0;
	if (!ok) ::SetLastError(saved);
	return closed && ok;
}
#endif

} // namespace detail

#ifdef _WIN32
namespace detail {

// Only the driver kit header ntifs.h declares these names, not the Windows SDK.
struct rename_information {
	BOOLEAN ReplaceIfExists;
	HANDLE RootDirectory;
	ULONG FileNameLength;
	WCHAR FileName[1];
};
static_assert(offsetof(rename_information, FileName) == 2 * sizeof(void*) + sizeof(ULONG));
using set_information_file = NTSTATUS (NTAPI*)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, ULONG);
constexpr ULONG file_rename_information = 10;

struct native_file_api {
	decltype(&::NtCreateFile) create = nullptr;
	set_information_file set_information = nullptr;
	decltype(&::RtlNtStatusToDosError) error = nullptr;
	native_file_api() {
		const HMODULE module = ::GetModuleHandleW(L"ntdll.dll");
		if (!module) return;
		load(module, "NtCreateFile", create);
		load(module, "NtSetInformationFile", set_information);
		load(module, "RtlNtStatusToDosError", error);
	}
private:
	template <typename F>
	static void load(HMODULE module, const char* name, F& f) {
		const auto proc = ::GetProcAddress(module, name);
		static_assert(sizeof(f) == sizeof(proc));
		std::memcpy(&f, &proc, sizeof(f));
	}
};

inline const native_file_api& native_files() {
	static const native_file_api api;
	return api;
}

inline unique_handle open_relative(HANDLE parent, const path& name,
	ACCESS_MASK access, ULONG disposition, ULONG options)
{
	const auto& api = native_files();
	if (!api.create || !api.error) {
		::SetLastError(ERROR_PROC_NOT_FOUND);
		return unique_handle{};
	}
	if (name.size() > 32766) {
		::SetLastError(ERROR_FILENAME_EXCED_RANGE);
		return unique_handle{};
	}
	UNICODE_STRING text{};
	text.Length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
	text.MaximumLength = static_cast<USHORT>(text.Length + sizeof(wchar_t));
	text.Buffer = const_cast<PWSTR>(name.c_str());
	OBJECT_ATTRIBUTES attributes{};
	InitializeObjectAttributes(&attributes, &text, OBJ_CASE_INSENSITIVE, parent, nullptr);
	IO_STATUS_BLOCK io{};
	HANDLE file = invalid_file_handle;
	const NTSTATUS status = api.create(&file, access | SYNCHRONIZE,
		&attributes, &io, nullptr, FILE_ATTRIBUTE_NORMAL,
		FILE_SHARE_READ | FILE_SHARE_WRITE, disposition,
		options | FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT,
		nullptr, 0);
	if (status < 0) {
		::SetLastError(api.error(status));
		return unique_handle{};
	}
	return unique_handle(file);
}

inline bool check_below_handle(HANDLE file, const path& full, bool directory,
	diagnostics::report& rep)
{
	FILE_ATTRIBUTE_TAG_INFO info{};
	if (!::GetFileInformationByHandleEx(file, FileAttributeTagInfo, &info, sizeof(info))) {
		private_path_error(rep, "failed to examine relative path", full,
			static_cast<int>(::GetLastError()));
		return false;
	}
	if (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
		private_path_error(rep, "reparse point is refused", full,
			diagnostics::code::link_refused);
		return false;
	}
	if (directory) {
		if (info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) return true;
		private_path_error(rep, "path is not a folder", full, ERROR_DIRECTORY);
		return false;
	}
	if ((info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			|| ::GetFileType(file) != FILE_TYPE_DISK) {
		private_path_error(rep, "path is not a regular file", full,
			diagnostics::code::link_refused);
		return false;
	}
	return true;
}

inline void relative_open_error(HANDLE parent, const path& name,
	const path& full, DWORD error, diagnostics::report& rep)
{
	auto probe = open_relative(parent, name, FILE_READ_ATTRIBUTES, FILE_OPEN, 0);
	FILE_ATTRIBUTE_TAG_INFO info{};
	const bool reparse = probe.get() != invalid_file_handle
		&& ::GetFileInformationByHandleEx(probe.get(), FileAttributeTagInfo, &info, sizeof(info))
		&& (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
	private_path_error(rep, "failed to open relative path", full,
		static_cast<int>(error), reparse ? diagnostics::code::link_refused
			: diagnostics::code::io_error);
}

inline unique_handle walk_below(const path& start, const std::vector<path>& parts,
	path& full, diagnostics::report& rep, bool create = false, bool write = false)
{
	const size_t count = parts.size() - (create ? 0 : 1);
	const ACCESS_MASK base = FILE_READ_ATTRIBUTES | FILE_TRAVERSE;
	auto access = [&](bool final) -> ACCESS_MASK {
		return base | (create ? FILE_ADD_SUBDIRECTORY : 0)
			| (write && final ? FILE_WRITE_DATA | FILE_LIST_DIRECTORY : 0);
	};
	full = start;
	unique_handle folder(::CreateFileW(start.c_str(), access(count == 0),
		FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
		FILE_FLAG_BACKUP_SEMANTICS, nullptr));
	if (folder.get() == invalid_file_handle) {
		private_path_error(rep, "failed to open start folder", full,
			static_cast<int>(::GetLastError()));
		return folder;
	}
	BY_HANDLE_FILE_INFORMATION start_info{};
	if (!::GetFileInformationByHandle(folder.get(), &start_info)) {
		private_path_error(rep, "failed to examine start folder", full,
			static_cast<int>(::GetLastError()));
		return unique_handle{};
	}
	if (!(start_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
		private_path_error(rep, "start path is not a folder", full, ERROR_DIRECTORY);
		return unique_handle{};
	}
	for (size_t i = 0; i < count; ++i) {
		full += L"\\" + parts[i];
		auto next = open_relative(folder.get(), parts[i], access(i + 1 == count),
			create ? FILE_OPEN_IF : FILE_OPEN, FILE_DIRECTORY_FILE);
		if (next.get() == invalid_file_handle) {
			const DWORD error = ::GetLastError();
			relative_open_error(folder.get(), parts[i], full, error, rep);
			return next;
		}
		if (!check_below_handle(next.get(), full, true, rep)) return unique_handle{};
		folder = std::move(next);
	}
	if (!create) full += L"\\" + parts.back();
	return folder;
}

// The ntdll call keeps the name relative to @p folder. The Win32 rename
// call of Wine makes it a full path, which a root folder handle refuses.
inline bool rename_relative(HANDLE file, HANDLE folder, const path& name) {
	const auto& api = native_files();
	if (!api.set_information || !api.error) {
		::SetLastError(ERROR_PROC_NOT_FOUND);
		return false;
	}
	const size_t bytes = offsetof(rename_information, FileName)
		+ (name.size() + 1) * sizeof(wchar_t);
	std::vector<std::max_align_t> buffer(
		(bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
	auto* info = reinterpret_cast<rename_information*>(buffer.data());
	info->ReplaceIfExists = TRUE;
	info->RootDirectory = folder;
	info->FileNameLength = static_cast<ULONG>(name.size() * sizeof(wchar_t));
	std::memcpy(info->FileName, name.c_str(), (name.size() + 1) * sizeof(wchar_t));
	IO_STATUS_BLOCK io{};
	const NTSTATUS status = api.set_information(file, &io, info,
		static_cast<ULONG>(bytes), file_rename_information);
	if (status < 0) {
		::SetLastError(api.error(status));
		return false;
	}
	return true;
}

} // namespace detail
#endif

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
namespace detail {

inline void below_open_error(diagnostics::report& rep, int parent,
	const path& name, const path& full, int error)
{
	struct stat st{};
	const bool refused = ::fstatat(parent, name.c_str(), &st,
		AT_SYMLINK_NOFOLLOW) == 0 && !S_ISREG(st.st_mode);
	private_path_error(rep, "failed to open path below start", full, error,
		refused ? diagnostics::code::link_refused : diagnostics::code::io_error);
}

inline unique_handle walk_below(const path& start,
	const std::vector<path>& parts, path& full, diagnostics::report& rep,
	bool create = false)
{
	full = start;
	unique_handle folder(::open(start.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
	if (folder.get() < 0) {
		private_path_error(rep, "failed to open start folder", full, errno);
		return folder;
	}
	const size_t count = parts.size() - (create ? 0 : 1);
	for (size_t i = 0; i < count; ++i) {
		full += "/" + parts[i];
		if (create) {
			const bool made = ::mkdirat(folder.get(), parts[i].c_str(), 0700) == 0;
			if (!made && errno != EEXIST) {
				private_path_error(rep, "failed to create relative folder", full, errno);
				return unique_handle{};
			}
			if (made) {
				struct stat st{};
				if (::fstatat(folder.get(), parts[i].c_str(), &st,
						AT_SYMLINK_NOFOLLOW) != 0) {
					private_path_error(rep, "failed to examine new folder", full, errno);
					return unique_handle{};
				}
				if (!S_ISDIR(st.st_mode)) {
					private_path_error(rep, "new folder is not a directory", full, ENOTDIR,
						S_ISLNK(st.st_mode) ? diagnostics::code::link_refused
							: diagnostics::code::io_error);
					return unique_handle{};
				}
				// With a restrictive umask, the open fails before the repair.
				if ((st.st_mode & 07777) != 0700 && ::fchmodat(folder.get(),
						parts[i].c_str(), 0700, AT_SYMLINK_NOFOLLOW) != 0) {
					private_path_error(rep, "failed to set new folder mode", full, errno);
					return unique_handle{};
				}
			}
		}
		int access = O_RDONLY;
#ifdef O_PATH
		if (create || i + 1 < count) access = O_PATH;
#endif
		unique_handle next(::openat(folder.get(), parts[i].c_str(),
			access | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
		if (next.get() < 0) {
			const int error = errno;
			struct stat st{};
			const bool link = (error == ELOOP || error == ENOTDIR || error == EMLINK)
				&& ::fstatat(folder.get(), parts[i].c_str(), &st,
					AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(st.st_mode);
			private_path_error(rep, "failed to open relative folder", full, error,
				link ? diagnostics::code::link_refused : diagnostics::code::io_error);
			return next;
		}
		folder = std::move(next);
	}
	if (!create) full += "/" + parts.back();
	return folder;
}

} // namespace detail
#endif

inline result<bool> create_private_dirs_below(const path& start, const path& relative) {
	result<bool> r;
	std::vector<path> parts;
	if (!detail::relative_parts(relative, parts, r.report())) return r;
#ifdef __EMSCRIPTEN__
	detail::private_path_error(r.report(), "operation is unsupported", start,
		diagnostics::code::unsupported_operation);
	return r;
#else
	path full;
	auto folder = detail::walk_below(start, parts, full, r.report(), true);
	if (folder.get() == invalid_file_handle) return r;
	return r.with_value(true);
#endif
}

inline result<bool> replace_below(const path& start, const path& relative,
	[[maybe_unused]] std::string_view content)
{
	result<bool> r;
	std::vector<path> parts;
	if (!detail::relative_parts(relative, parts, r.report())) return r;
#ifdef __EMSCRIPTEN__
	detail::private_path_error(r.report(), "operation is unsupported", start,
		diagnostics::code::unsupported_operation);
	return r;
#elif defined(_WIN32)
	path full;
	auto folder = detail::walk_below(start, parts, full, r.report(), false, true);
	if (folder.get() == invalid_file_handle) return r;
	const path& name = parts.back();
	{
		auto target = detail::open_relative(folder.get(), name, FILE_READ_ATTRIBUTES, FILE_OPEN, 0);
		if (target.get() == invalid_file_handle) {
			const DWORD error = ::GetLastError();
			if (error != ERROR_FILE_NOT_FOUND) {
				detail::relative_open_error(folder.get(), name, full, error, r.report());
				return r;
			}
		} else if (!detail::check_below_handle(target.get(), full, false, r.report())) return r;
	}
	detail::unique_handle file;
	for (unsigned attempt = 0; attempt < 100; ++attempt) {
		const path temp = name + path(detail::temp_infix.begin(), detail::temp_infix.end())
			+ detail::unique_suffix();
		file = detail::open_relative(folder.get(), temp,
			GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES, FILE_CREATE, FILE_NON_DIRECTORY_FILE);
		const DWORD error = ::GetLastError();
		if (file.get() != invalid_file_handle
				|| (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS)) break;
	}
	if (file.get() == invalid_file_handle) {
		detail::private_path_error(r.report(), "failed to create temp file", full,
			static_cast<int>(::GetLastError()));
		return r;
	}
	detail::temp_guard guard(file.get());
	auto fail = [&](std::string_view message, DWORD error) {
		const int remove_error = guard.remove();
		detail::private_path_error(r.report(), message, full, static_cast<int>(error));
		if (remove_error) detail::private_path_error(r.report(),
			"failed to delete temp file", full, remove_error);
		return std::move(r);
	};
	if (!detail::write_flushed_handle(file.get(), content))
		return fail("failed to write temp file to disk", ::GetLastError());
	if (!detail::rename_relative(file.get(), folder.get(), name))
		return fail("failed to replace file", ::GetLastError());
	guard.keep();
	if (const int error = file.reset()) {
		detail::private_path_error(r.report(), "failed to close replaced file", full, error);
		return r;
	}
	if (!::FlushFileBuffers(folder.get())) {
		detail::private_path_error(r.report(), "failed to sync target folder", full,
			static_cast<int>(::GetLastError()));
		return r;
	}
	return r.with_value(true);
#else
	path full;
	auto folder = detail::walk_below(start, parts, full, r.report());
	if (folder.get() < 0) return r;
	const path& name = parts.back();
	struct stat st{};
	if (::fstatat(folder.get(), name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0) {
		if (!S_ISREG(st.st_mode)) {
			detail::private_path_error(r.report(), "path is not a regular file", full,
				diagnostics::code::link_refused);
			return r;
		}
	} else if (errno != ENOENT) {
		detail::private_path_error(r.report(), "failed to examine target", full, errno);
		return r;
	}
	path temp;
	detail::unique_handle file;
	for (unsigned attempt = 0; attempt < 100; ++attempt) {
		temp = name + path(detail::temp_infix) + detail::unique_suffix();
		file = detail::unique_handle(::openat(folder.get(), temp.c_str(),
			O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
		if (file.get() >= 0 || errno != EEXIST) break;
	}
	if (file.get() < 0) {
		detail::private_path_error(r.report(), "failed to create temp file", full, errno);
		return r;
	}
	detail::temp_guard guard(folder.get(), temp);
	auto fail = [&](std::string_view message, int error) {
		const int remove_error = guard.remove();
		detail::private_path_error(r.report(), message, full, error);
		if (remove_error) detail::private_path_error(r.report(),
			"failed to delete temp file", full, remove_error);
		return std::move(r);
	};
	if (!detail::write_all(file.get(), content) || !detail::sync_fd(file.get()))
		return fail("failed to write temp file to disk", errno);
	if (const int error = file.reset())
		return fail("failed to close temp file", error);
	if (::renameat(folder.get(), temp.c_str(), folder.get(), name.c_str()) != 0)
		return fail("failed to replace file", errno);
	guard.keep();
	if (!detail::sync_fd(folder.get())) {
		detail::private_path_error(r.report(), "failed to sync target folder", full, errno);
		return r;
	}
	return r.with_value(true);
#endif
}

inline result<std::string> read_below(const path& start, const path& relative) {
	result<std::string> r;
	std::vector<path> parts;
	if (!detail::relative_parts(relative, parts, r.report())) return r;
#ifdef __EMSCRIPTEN__
	detail::private_path_error(r.report(), "operation is unsupported", start,
		diagnostics::code::unsupported_operation);
	return r;
#elif defined(_WIN32)
	path full;
	auto folder = detail::walk_below(start, parts, full, r.report());
	if (folder.get() == invalid_file_handle) return r;
	auto file = detail::open_relative(folder.get(), parts.back(), GENERIC_READ, FILE_OPEN, 0);
	if (file.get() == invalid_file_handle) {
		const DWORD error = ::GetLastError();
		detail::relative_open_error(folder.get(), parts.back(), full, error, r.report());
		return r;
	}
	if (!detail::check_below_handle(file.get(), full, false, r.report())) return r;
	std::vector<char> buffer(1 << 16);
	std::string content;
	for (;;) {
		DWORD n = 0;
		if (!::ReadFile(file.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &n, nullptr)) {
			const DWORD error = ::GetLastError();
			if (error == ERROR_HANDLE_EOF) break;
			detail::private_path_error(r.report(), "failed to read file", full, static_cast<int>(error));
			return r;
		}
		if (n == 0) break;
		content.append(buffer.data(), n);
	}
	if (const int error = file.reset()) {
		detail::private_path_error(r.report(), "failed to close file", full, error);
		return r;
	}
	return r.with_value(std::move(content));
#else
	path full;
	auto folder = detail::walk_below(start, parts, full, r.report());
	if (folder.get() < 0) return r;
	detail::unique_handle file(::openat(folder.get(), parts.back().c_str(),
		O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY));
	if (file.get() < 0) {
		detail::below_open_error(r.report(), folder.get(), parts.back(), full, errno);
		return r;
	}
	struct stat st{};
	if (::fstat(file.get(), &st) != 0) {
		detail::private_path_error(r.report(), "failed to examine file", full, errno);
		return r;
	}
	if (!S_ISREG(st.st_mode)) {
		detail::private_path_error(r.report(), "path is not a regular file", full,
			diagnostics::code::link_refused);
		return r;
	}
	std::vector<char> buffer(1 << 16);
	std::string content;
	for (;;) {
		const ssize_t n = ::read(file.get(), buffer.data(), buffer.size());
		if (n < 0 && errno == EINTR) continue;
		if (n < 0) {
			detail::private_path_error(r.report(), "failed to read file", full, errno);
			return r;
		}
		if (n == 0) break;
		content.append(buffer.data(), static_cast<size_t>(n));
	}
	if (const int error = file.reset()) {
		detail::private_path_error(r.report(), "failed to close file", full, error);
		return r;
	}
	return r.with_value(std::move(content));
#endif
}

inline result<bool> replace(const path& p, std::string_view content) {
	using label = idni::parser_strings::label;
	result<bool> r;
	path temp;
#ifdef _WIN32
	if (!detail::write_flushed_temp(p, content, temp)) {
		const DWORD err = ::GetLastError();
		if (!temp.empty() && exists(temp)) r.merge(unlink(temp));
		return r.with_error(diagnostics::code::io_error,
			"failed to write the temp file to the disk",
			{{label::path, to_utf8(temp.empty() ? p : temp)},
				{label::error_number, static_cast<int_t>(err)}});
	}
	if (!::MoveFileExW(temp.c_str(), p.c_str(),
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		const DWORD err = ::GetLastError();
		if (exists(temp)) r.merge(unlink(temp));
		return r.with_error(diagnostics::code::io_error,
			"failed to replace the file",
			{{label::path, to_utf8(p)},
				{label::error_number, static_cast<int_t>(err)}});
	}
#else
	const bool written = detail::write_private_temp(p, content, temp);
	const int write_error = errno;
	detail::temp_guard guard(AT_FDCWD, temp);
	auto fail = [&](std::string_view message, const path& at, int error) {
		// the file goes away before the report allocates
		const int remove_error = guard.remove();
		if (remove_error && remove_error != ENOENT)
			detail::private_path_error(r.report(),
				"failed to delete file", temp, remove_error);
		detail::private_path_error(r.report(), message, at, error);
		return std::move(r);
	};
	if (!written)
		return fail("failed to write the temp file to the disk",
			temp.empty() ? p : temp, write_error);
	std::error_code ec;
	std::filesystem::rename(std::filesystem::path(temp),
		std::filesystem::path(p), ec);
	if (ec) return fail("failed to replace the file", p, ec.value());
	guard.keep();
	// The new content is in place. Only the durability of the rename failed.
	std::string dir = std::filesystem::path(p).parent_path().string();
	if (dir.empty()) dir = ".";
	if (!detail::sync_folder(dir))
		return r.with_error(diagnostics::code::io_error,
			"failed to write the folder of the file to the disk",
			{{label::path, dir},
				{label::error_number, static_cast<int_t>(errno)}});
#endif
	return r.with_value(true);
}

inline result<path> temp_dir() {
	result<path> r;
	std::error_code ec;
	auto d = std::filesystem::temp_directory_path(ec);
#ifdef _WIN32
	auto is_dir = [](const path& p) {
		DWORD attr = ::GetFileAttributesW(p.c_str());
		return attr != INVALID_FILE_ATTRIBUTES
			&& (attr & FILE_ATTRIBUTE_DIRECTORY);
	};
	if (!ec && !d.empty() && is_dir(d.native()))
		return r.with_value(d.native());

	using label = idni::parser_strings::label;
	wchar_t dir[MAX_PATH];
	DWORD dr = ::GetTempPathW(MAX_PATH, dir);
	if (dr > MAX_PATH)
		return r.with_error(diagnostics::code::io_error,
			"the temporary directory path is too long",
			{{label::size, static_cast<size_t>(dr)},
				{label::limit, static_cast<size_t>(MAX_PATH)}});
	if (dr > 0 && is_dir(path(dir)))
		return r.with_value(path(dir));

	// Git bash scripts that name a tempfile shell var TMP/TEMP export that
	// path into Win32 children; GetTempPathW prefers TMP and then points at
	// a file. Fall back to LOCALAPPDATA\Temp when the result is not a dir.
	wchar_t la[MAX_PATH];
	DWORD n = ::GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH);
	if (!n || n >= MAX_PATH)
		return r.with_error(diagnostics::code::io_error,
			"failed to determine the temporary directory path");
	path fallback(la);
	fallback += L"\\Temp";
	if (!is_dir(fallback))
		return r.with_error(diagnostics::code::io_error,
			"failed to determine the temporary directory path");
	return r.with_value(fallback);
#else
	if (!ec && !d.empty()) return r.with_value(d.native());
	return r.with_value(path("/tmp"));
#endif
}

#ifdef _WIN32
inline result<path> temp_filename(const std::string& prefix) {
	using label = idni::parser_strings::label;
	result<path> r;
	if (!idni::is_valid_utf8(prefix, &r.report())) return r;

	path w = to_path(prefix);

	// GetTempFileNameW reads only the first three UTF-16 units of the
	// prefix; cut on a unit boundary, not in the middle of a surrogate
	// pair.
	size_t cut = w.size();
	bool truncated = false;
	if (cut > 3) {
		truncated = true;
		cut = (w[2] >= 0xD800 && w[2] <= 0xDBFF) ? 2 : 3;
	}
	if (truncated)
		r.warning("the temporary file prefix was cut to three characters",
			{{label::value, prefix}});
	path wprefix = w.substr(0, cut);

	auto dir = r.merge_take(temp_dir());
	if (!dir) return r;

	// the call fills in the name in place, so nothing allocates after it
	path name(MAX_PATH, L'\0');
	if (!::GetTempFileNameW(dir->c_str(), wprefix.c_str(), 0, name.data()))
		return r.with_error(diagnostics::code::io_error,
			"failed to reserve a temporary file name");
	name.resize(std::wcslen(name.c_str()));
	return r.with_value(std::move(name));
}
#else
inline result<path> temp_filename(const std::string& prefix) {
	using label = idni::parser_strings::label;
	result<path> r;
	if (!idni::is_valid_utf8(prefix, &r.report())) return r;
	if (prefix.find('/') != std::string::npos ||
		prefix.find('\0') != std::string::npos)
		return r.with_error(diagnostics::code::invalid_argument,
			"the temporary file prefix must not contain a path separator",
			{{label::value, prefix}});

	auto dir = r.merge_take(temp_dir());
	if (!dir) return r;

	const path tmpl = *dir + "/" + prefix + "_XXXXXX";
	// mkstemp fills in the name in place, so nothing allocates after it
	path name = tmpl;
	const int fd = ::mkstemp(name.data());
	if (fd < 0) {
		return r.with_error(diagnostics::code::io_error,
			"failed to create a temporary file",
			{{label::path, tmpl}});
	}
	::close(fd);
	return r.with_value(std::move(name));
}
#endif

namespace detail {
inline bool is_folder_prefix(const std::string& prefix) {
	return prefix.find_first_of(std::string_view("/\\:\0", 4))
		== std::string::npos;
}
} // namespace detail

#ifdef _WIN32
inline result<path> temp_folder(const std::string& prefix) {
	using label = idni::parser_strings::label;
	result<path> r;
	if (!idni::is_valid_utf8(prefix, &r.report())) return r;
	if (!detail::is_folder_prefix(prefix))
		return r.with_error(diagnostics::code::invalid_argument,
			"the temporary folder prefix must not contain a path separator",
			{{label::value, prefix}});

	auto dir = r.merge_take(temp_dir());
	if (!dir) return r;
	path base = *dir;
	if (!base.empty() && base.back() != L'\\') base += L'\\';
	base += to_path(prefix);

	// CreateDirectoryW fails on a taken name, so a retry with the next
	// number never takes a folder of another program
	static std::atomic<uint64_t> counter{ 0 };
	const uint64_t seed = (static_cast<uint64_t>(::GetCurrentProcessId()) << 32)
		^ ::GetTickCount64();
	constexpr size_t tries = 1000;
	path p;
	for (size_t i = 0; i < tries; ++i) {
		p = base + L"_" + std::to_wstring(
			seed + counter.fetch_add(1, std::memory_order_relaxed));
		if (::CreateDirectoryW(p.c_str(), nullptr))
			return r.with_value(std::move(p));
		const DWORD e = ::GetLastError();
		if (e != ERROR_ALREADY_EXISTS)
			return r.with_error(diagnostics::code::io_error,
				"failed to create a temporary folder",
				{{label::path, to_utf8(p)},
					{label::error_number, static_cast<int_t>(e)}});
	}
	return r.with_error(diagnostics::code::io_error,
		"each tried temporary folder name is taken",
		{{label::path, to_utf8(p)}, {label::limit, tries}});
}
#else
inline result<path> temp_folder(const std::string& prefix) {
	using label = idni::parser_strings::label;
	result<path> r;
	if (!idni::is_valid_utf8(prefix, &r.report())) return r;
	if (!detail::is_folder_prefix(prefix))
		return r.with_error(diagnostics::code::invalid_argument,
			"the temporary folder prefix must not contain a path separator",
			{{label::value, prefix}});

	auto dir = r.merge_take(temp_dir());
	if (!dir) return r;

	const path tmpl = *dir + "/" + prefix + "_XXXXXX";
	// mkdtemp fills in the name in place, so nothing allocates after it
	path name = tmpl;
	if (::mkdtemp(name.data()) == nullptr)
		return r.with_error(diagnostics::code::io_error,
			"failed to create a temporary folder",
			{{label::path, tmpl},
				{label::error_number, static_cast<int_t>(errno)}});
	return r.with_value(std::move(name));
}
#endif

#ifdef _WIN32
inline result<file_handle> open(const path& p, mmap_mode m) {
	using label = idni::parser_strings::label;
	result<file_handle> r;
	// A read of a missing file must fail instead of creating an empty file.
	// Sharing delete lets another handle remove a file this one holds open.
	file_handle f = ::CreateFileW(p.c_str(),
		m == MMAP_READ ? GENERIC_READ : GENERIC_READ | GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		0, m == MMAP_READ ? OPEN_EXISTING : OPEN_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, 0);
	if (f == invalid_file_handle)
		return r.with_error(diagnostics::code::io_error,
			"failed to open file",
			{{label::path, to_utf8(p)},
				{label::error_number, static_cast<int_t>(::GetLastError())}});
	return r.with_value(f);
}
inline result<file_handle> create(const path& p, mmap_mode m) {
	// Only a write mode creates a missing file, so a read mode maps to it.
	return open(p, m == MMAP_READ ? MMAP_WRITE : m);
}

inline result<size_t> size(file_handle f) {
	using label = idni::parser_strings::label;
	result<size_t> r;
	LARGE_INTEGER sz;
	if (!::GetFileSizeEx(f, &sz))
		return r.with_error(diagnostics::code::io_error,
			"failed to get file size",
			{{label::error_number, static_cast<int_t>(::GetLastError())}});
	return r.with_value(static_cast<size_t>(sz.QuadPart));
}
inline result<bool> resize(file_handle f, size_t n) {
	using label = idni::parser_strings::label;
	result<bool> r;
	LARGE_INTEGER pos; pos.QuadPart = static_cast<LONGLONG>(n);
	if (!::SetFilePointerEx(f, pos, nullptr, FILE_BEGIN) ||
		!::SetEndOfFile(f))
		return r.with_error(diagnostics::code::io_error,
			"failed to resize file",
			{{label::error_number, static_cast<int_t>(::GetLastError())}});
	return r.with_value(true);
}
inline result<size_t> write(file_handle f, std::string_view content) {
	using label = idni::parser_strings::label;
	result<size_t> r;
	DWORD written = 0;
	if (!::WriteFile(f, content.data(),
		static_cast<DWORD>(content.size()), &written, nullptr))
		return r.with_error(diagnostics::code::io_error,
			"failed to write to file",
			{{label::error_number, static_cast<int_t>(::GetLastError())}});
	return r.with_value(static_cast<size_t>(written));
}
inline result<mapping> map(file_handle f, size_t n, mmap_mode m) {
	using label = idni::parser_strings::label;
	result<mapping> r;
	// the size is two DWORDs, so a file over 4 GB keeps its high bits
	const std::uint64_t size = n;
	HANDLE mh = ::CreateFileMappingW(f, 0, m == MMAP_READ ?
		PAGE_READONLY : PAGE_READWRITE, static_cast<DWORD>(size >> 32),
		static_cast<DWORD>(size & 0xFFFFFFFFu), 0);
	if (mh == nullptr) // CreateFileMappingW fails with NULL, not INVALID_HANDLE_VALUE
		return r.with_error(diagnostics::code::io_error,
			"failed to create file mapping",
			{{label::error_number, static_cast<int_t>(::GetLastError())}});
	void* data = ::MapViewOfFile(mh, m == MMAP_READ ? FILE_MAP_READ
		: FILE_MAP_WRITE, 0, 0, n);
	if (data == nullptr) {
		auto ec = static_cast<int_t>(::GetLastError());
		::CloseHandle(mh);
		return r.with_error(diagnostics::code::io_error,
			"failed to map file", {{label::error_number, ec}});
	}
	mapping map_;
	map_.data = data;
	map_.size = n;
	map_.mh = mh;
	map_.read_only = m == MMAP_READ;
	return r.with_value(map_);
}

#else
inline result<file_handle> open(const path& p, mmap_mode m) {
	using label = idni::parser_strings::label;
	result<file_handle> r;
	int fd = ::open(p.c_str(),
		(m == MMAP_READ ? O_RDONLY : O_RDWR) | O_CLOEXEC, 0600);
	if (fd == -1)
		return r.with_error(diagnostics::code::io_error,
			"failed to open file",
			{{label::path, p}, {label::error_number, static_cast<int_t>(errno)}});
	return r.with_value(fd);
}
inline result<file_handle> create(const path& p, mmap_mode m) {
	// Creating a file always opens it for reading and writing; m
	// only matters on Windows.
	(void)m;
	using label = idni::parser_strings::label;
	result<file_handle> r;
	int fd = ::open(p.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
	if (fd == -1)
		return r.with_error(diagnostics::code::io_error,
			"failed to create file",
			{{label::path, p}, {label::error_number, static_cast<int_t>(errno)}});
	return r.with_value(fd);
}

inline result<size_t> size(file_handle f) {
	using label = idni::parser_strings::label;
	result<size_t> r;
	struct stat s;
	if (::fstat(f, &s) != 0)
		return r.with_error(diagnostics::code::io_error,
			"failed to get file size",
			{{label::error_number, static_cast<int_t>(errno)}});
	return r.with_value(static_cast<size_t>(s.st_size));
}
inline result<bool> resize(file_handle f, size_t n) {
	using label = idni::parser_strings::label;
	result<bool> r;
	if (::ftruncate(f, static_cast<off_t>(n)) == -1)
		return r.with_error(diagnostics::code::io_error,
			"failed to resize file",
			{{label::error_number, static_cast<int_t>(errno)}});
	return r.with_value(true);
}
inline result<size_t> write(file_handle f, std::string_view content) {
	using label = idni::parser_strings::label;
	result<size_t> r;
	ssize_t written = ::write(f, content.data(), content.size());
	if (written == -1)
		return r.with_error(diagnostics::code::io_error,
			"failed to write to file",
			{{label::error_number, static_cast<int_t>(errno)}});
	return r.with_value(static_cast<size_t>(written));
}
inline result<mapping> map(file_handle f, size_t n, mmap_mode m) {
	using label = idni::parser_strings::label;
	result<mapping> r;
	void* data = ::mmap(0, n, m == MMAP_READ ? PROT_READ :
		PROT_READ|PROT_WRITE, MAP_SHARED, f, 0);
	if (data == MAP_FAILED)
		return r.with_error(diagnostics::code::io_error,
			"failed to map file",
			{{label::error_number, static_cast<int_t>(errno)}});
	mapping map_;
	map_.data = data;
	map_.size = n;
	return r.with_value(map_);
}

#endif

inline result<bool> create_private_dirs(const path& p) {
	result<bool> r;
	std::error_code ec;
	const std::filesystem::path root(p);
#ifdef _WIN32
	// Windows keeps the ACL that a new folder inherits, no mode is set.
	std::filesystem::create_directories(root, ec);
	int error = ec.value();
#else
	std::vector<std::filesystem::path> missing;
	for (auto d = root; !d.empty() && !std::filesystem::exists(d, ec)
			&& !ec; d = d.parent_path())
		missing.push_back(d);
	int error = ec.value();
	for (auto d = missing.rbegin(); !error && d != missing.rend(); ++d) {
		if (::mkdir(d->c_str(), 0700) != 0) {
			error = errno;
			// another caller can make it first, and "a/." exists with "a"
			if (is_directory(d->native())) error = 0;
		} else if (::chmod(d->c_str(), 0700) != 0) {
			// a umask can take rights of the owner away
			detail::private_path_error(r.report(),
				"failed to set the folder mode", d->native(), errno);
			return r;
		}
	}
	if (!error && !is_directory(p)) error = ENOTDIR;
#endif
	if (error) {
		detail::private_path_error(r.report(),
			"failed to create the folder", p, error);
		return r;
	}
	return r.with_value(true);
}

inline result<path> canonical(const path& p) {
	using label = idni::parser_strings::label;
	result<path> r;
	std::error_code ec;
	// a path with no existing part stays relative in weakly_canonical
	auto a = std::filesystem::absolute(std::filesystem::path(p), ec);
	std::filesystem::path c;
	if (!ec) c = std::filesystem::weakly_canonical(a, ec);
	if (ec) return r.with_error(diagnostics::code::io_error,
		idni::parser_strings::messages::cannot_resolve_path,
		{{label::path, to_utf8(p)},
			{label::error_number, static_cast<int_t>(ec.value())}});
	return r.with_value(c.native());
}

inline path lexically_normal(const path& p) {
	return std::filesystem::path(p).lexically_normal().native();
}

inline path beside(const path& file, const path& name) {
	const std::filesystem::path n(name);
	if (file.empty() || n.is_absolute()) return name;
	return (std::filesystem::path(file).parent_path() / n).native();
}

inline result<std::string> expand_home(std::string_view p) {
	using label = idni::parser_strings::label;
	result<std::string> r;
	if (p.empty() || p.front() != '~') return r.with_value(std::string(p));
	if (p.size() > 1 && p[1] != '/' && p[1] != '\\')
		return r.with_error(diagnostics::code::invalid_argument,
			idni::parser_strings::messages::home_of_user_unsupported,
			{{label::path, std::string(p)}});
#ifdef _WIN32
	constexpr const char* home_var = "USERPROFILE";
#else
	constexpr const char* home_var = "HOME";
#endif
	auto home = r.merge_take(env_value(home_var));
	if (!home) return r;
	if (!*home || (**home).empty())
		return r.with_error(diagnostics::code::runtime_error,
			idni::parser_strings::messages::option_env_read_failed,
			{{label::name, std::string(home_var)}});
	return r.with_value(**home + std::string(p.substr(1)));
}

inline file_outbuf::file_outbuf(file_handle f) : f_(f) {
	setp(buf_.data(), buf_.data() + buf_.size());
}

inline file_outbuf::~file_outbuf() { close(); }

inline bool file_outbuf::is_open() const { return f_ != invalid_file_handle; }

inline file_handle file_outbuf::native_handle() const { return f_; }

inline bool file_outbuf::close() {
	if (!is_open()) return true;
	bool ok = flush_buffer();
#ifdef _WIN32
	ok = ::CloseHandle(f_) && ok;
#else
	ok = ::close(f_) == 0 && ok;
#endif
	f_ = invalid_file_handle;
	return ok;
}

inline bool file_outbuf::write_all(const char* s, size_t n) {
	if (!is_open()) return false;
	while (n != 0) {
#ifdef _WIN32
		const DWORD chunk = static_cast<DWORD>(
			std::min<size_t>(n, size_t{ 1 } << 30));
		DWORD written = 0;
		if (!::WriteFile(f_, s, chunk, &written, nullptr) || written == 0)
			return false;
#else
		const ssize_t written = ::write(f_, s, n);
		if (written < 0 && errno == EINTR) continue;
		if (written <= 0) return false;
#endif
		s += written;
		n -= static_cast<size_t>(written);
	}
	return true;
}

// The buffer empties also on a failed write, so a later write does not
// repeat the lost bytes.
inline bool file_outbuf::flush_buffer() {
	const bool ok = write_all(pbase(),
		static_cast<size_t>(pptr() - pbase()));
	setp(buf_.data(), buf_.data() + buf_.size());
	return ok;
}

inline file_outbuf::int_type file_outbuf::overflow(int_type ch) {
	if (!flush_buffer()) return traits_type::eof();
	if (traits_type::eq_int_type(ch, traits_type::eof()))
		return traits_type::not_eof(ch);
	*pptr() = traits_type::to_char_type(ch);
	pbump(1);
	return ch;
}

inline int file_outbuf::sync() { return flush_buffer() ? 0 : -1; }

inline file_ostream::file_ostream() : std::ostream(nullptr) {}

inline file_ostream::file_ostream(file_handle f)
	: std::ostream(nullptr), buf_(std::make_unique<file_outbuf>(f))
{
	rdbuf(buf_.get());
}

// basic_ios moves the state and leaves rdbuf, so each stream gets the
// buffer that it owns, and the moved-from stream gets badbit.
inline file_ostream::file_ostream(file_ostream&& o) noexcept
	: std::ostream(std::move(o)), buf_(std::move(o.buf_))
{
	set_rdbuf(buf_.get());
	o.rdbuf(nullptr);
}

inline file_ostream& file_ostream::operator=(file_ostream&& o) noexcept {
	if (this == &o) return *this;
	std::ostream::swap(o);
	buf_.swap(o.buf_);
	set_rdbuf(buf_.get());
	o.set_rdbuf(o.buf_.get());
	return *this;
}

inline bool file_ostream::is_open() const { return buf_ && buf_->is_open(); }

inline file_handle file_ostream::native_handle() const {
	return buf_ ? buf_->native_handle() : invalid_file_handle;
}

inline void file_ostream::close() {
	if (buf_ && !buf_->close()) setstate(std::ios::badbit);
}

inline result<file_ostream> open_private_append(const path& p) {
	result<file_ostream> r;
#ifdef _WIN32
	// Windows keeps the ACL that a new file inherits, no mode is set. No
	// security attributes, so a child program does not inherit the handle.
	detail::unique_handle file(::CreateFileW(p.c_str(), FILE_APPEND_DATA,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
		OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
	if (file.get() == invalid_file_handle) {
		detail::private_path_error(r.report(),
			"failed to open the file for append", p,
			static_cast<int>(::GetLastError()));
		return r;
	}
#else
	// O_NOFOLLOW refuses a symlink, so the mode and the lines go to the
	// file at the path itself.
	detail::unique_handle file(::open(p.c_str(),
		O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC,
		S_IRUSR | S_IWUSR));
	if (file.get() < 0) {
		detail::private_path_error(r.report(),
			"failed to open the file for append", p, errno);
		return r;
	}
	if (::fchmod(file.get(), S_IRUSR | S_IWUSR) != 0) {
		detail::private_path_error(r.report(),
			"failed to set the file mode", p, errno);
		return r;
	}
#endif
	// only the buffer of the stream allocates, before the stream owns the file
	file_ostream os(file.get());
	(void)file.release();
	return r.with_value(std::move(os));
}

inline file_lock::file_lock(file_handle f, path p)
	: f_(f), p_(std::move(p)) {}

inline file_lock::~file_lock() { (void)release(); }

inline file_lock::file_lock(file_lock&& o) noexcept
	: f_(o.f_), p_(std::move(o.p_))
{
	o.f_ = invalid_file_handle;
}

inline file_lock& file_lock::operator=(file_lock&& o) noexcept {
	if (this == &o) return *this;
	(void)release();
	f_ = o.f_;
	p_ = std::move(o.p_);
	o.f_ = invalid_file_handle;
	return *this;
}

inline bool file_lock::locked() const { return f_ != invalid_file_handle; }

namespace detail {

inline void lock_held_error(diagnostics::report& rep, const path& p) {
	using label = idni::parser_strings::label;
	rep.error(diagnostics::code::locked,
		"another open file holds the lock", { { label::path, to_utf8(p) } });
}

} // namespace detail

#if defined(__EMSCRIPTEN__)
// Emscripten has one process and a flock that always succeeds, so a lock
// there would not lock.
inline result<file_lock> file_lock::try_lock(const path& p) {
	using label = idni::parser_strings::label;
	result<file_lock> r;
	return r.with_error(diagnostics::code::unsupported_operation,
		"WebAssembly has no file lock", { { label::path, to_utf8(p) } });
}
#elif defined(_WIN32)
inline result<file_lock> file_lock::try_lock(const path& p) {
	result<file_lock> r;
	// FILE_FLAG_OPEN_REPARSE_POINT opens a link itself, so its target is
	// never created or locked. No security attributes, so a child program
	// does not inherit the handle.
	detail::unique_handle h(::CreateFileW(p.c_str(),
		GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
		nullptr, OPEN_ALWAYS,
		FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
	if (h.get() == invalid_file_handle) {
		detail::private_path_error(r.report(),
			"failed to open the lock file", p,
			static_cast<int>(::GetLastError()));
		return r;
	}
	BY_HANDLE_FILE_INFORMATION info{};
	if (!::GetFileInformationByHandle(h.get(), &info)) {
		const DWORD err = ::GetLastError();
		detail::private_path_error(r.report(),
			"failed to read the lock file information", p,
			static_cast<int>(err));
		return r;
	}
	if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
		detail::private_path_error(r.report(),
			"the lock path is a symbolic link or a junction", p);
		return r;
	}
	if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
		detail::private_path_error(r.report(),
			"the lock path is not a regular file", p);
		return r;
	}
	// no allocation stands between the lock and its owner
	path lock_path = p;
	OVERLAPPED ov{};
	if (!::LockFileEx(h.get(),
			LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
			0, MAXDWORD, MAXDWORD, &ov)) {
		const DWORD err = ::GetLastError();
		if (err == ERROR_LOCK_VIOLATION) detail::lock_held_error(r.report(), p);
		else detail::private_path_error(r.report(),
			"failed to lock the file", p, static_cast<int>(err));
		return r;
	}
	return r.with_value(file_lock(h.release(), std::move(lock_path)));
}
#else
inline result<file_lock> file_lock::try_lock(const path& p) {
	result<file_lock> r;
	detail::unique_handle fd(::open(p.c_str(),
		O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, S_IRUSR | S_IWUSR));
	if (fd.get() < 0) {
		const int err = errno;
		detail::private_path_error(r.report(), err == ELOOP
				? "the lock path is a symbolic link"
				: "failed to open the lock file", p, err);
		return r;
	}
	struct stat st{};
	if (::fstat(fd.get(), &st) != 0) {
		const int err = errno;
		detail::private_path_error(r.report(),
			"failed to read the lock file status", p, err);
		return r;
	}
	if (!S_ISREG(st.st_mode)) {
		detail::private_path_error(r.report(),
			"the lock path is not a regular file", p);
		return r;
	}
	// no allocation stands between the lock and its owner
	path lock_path = p;
	if (::flock(fd.get(), LOCK_EX | LOCK_NB) != 0) {
		const int err = errno;
		if (err == EWOULDBLOCK) detail::lock_held_error(r.report(), p);
		else detail::private_path_error(r.report(),
			"failed to lock the file", p, err);
		return r;
	}
	return r.with_value(file_lock(fd.release(), std::move(lock_path)));
}
#endif

inline int file_lock::release() noexcept {
	const file_handle f = std::exchange(f_, invalid_file_handle);
	if (f == invalid_file_handle) return 0;
#ifdef _WIN32
	// Windows releases the lock of a closed handle only after some delay.
	OVERLAPPED ov{};
	const int unlock_err = ::UnlockFileEx(f, 0, MAXDWORD, MAXDWORD, &ov)
		? 0 : static_cast<int>(::GetLastError());
	const int close_err = detail::close_error(f);
	return unlock_err ? unlock_err : close_err;
#else
	return detail::close_error(f);
#endif
}

inline result<void> file_lock::unlock() {
	result<void> r;
	if (const int err = release()) {
		detail::private_path_error(r.report(),
			"failed to release the lock", p_, err);
		return r;
	}
	return r.with_value();
}

} // namespace idni::fs

#endif // __IDNI__PARSER__UTILITY__FILESYSTEM_TMPL_H__
