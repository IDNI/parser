// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "failing_new.h"
#include "utility/environment.h"
#include "utility/filesystem.h"
#include "utility/temp_file.h"
#include "process_state.h"

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <optional>
#include <thread>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <winioctl.h>
#endif

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#ifndef __EMSCRIPTEN__
#include "serve/tgf_serve_process.h"
#endif

using namespace idni;

namespace {

namespace sfs = std::filesystem;

// about four times the longest known sweep, so a loop fails with its counts
[[maybe_unused]] constexpr std::size_t sweep_bound = 100;

// A fresh folder of the test, removed again when the case ends.
struct temp_folder {
	sfs::path dir;
	explicit temp_folder(const std::string& name) {
		std::error_code ec;
		dir = sfs::current_path(ec) / name;
		sfs::remove_all(dir, ec);
		sfs::create_directory(dir, ec);
	}
	~temp_folder() { std::error_code ec; sfs::remove_all(dir, ec); }
	fs::path file(const std::string& name) const {
		return fs::to_path((dir / name).string());
	}
};

std::string read_text(const fs::path& p) {
	auto r = fs::read(p);
	REQUIRE(r.has_value());
	return r.value();
}

// True when the folder of @p p holds a temp file of fs::replace.
bool temp_left(const fs::path& p) {
	std::error_code ec;
	const sfs::path dir = sfs::path(p).parent_path();
	if (!sfs::is_directory(dir, ec)) return false;
	for (const auto& e : sfs::directory_iterator(dir, ec))
		if (e.path().filename().string().find(".tmp.")
				!= std::string::npos)
			return true;
	return false;
}

// True when the report holds an io_error node.
bool has_io_error(const diagnostics::report& r) {
	for (const auto& n : r.nodes())
		if (n.tag == diagnostics::code::io_error) return true;
	return false;
}

#ifndef _WIN32
// The permission bits of @p p.
mode_t mode_of(const fs::path& p) {
	struct stat st{};
	REQUIRE(::stat(p.c_str(), &st) == 0);
	return st.st_mode & 0777;
}
#endif

#ifdef _WIN32
DWORD make_junction(const fs::path& link, const fs::path& target) {
	if (!::CreateDirectoryW(link.c_str(), nullptr)) return ::GetLastError();
	HANDLE h = ::CreateFileW(link.c_str(), GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
		FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	if (h == INVALID_HANDLE_VALUE) {
		const DWORD error = ::GetLastError();
		::RemoveDirectoryW(link.c_str());
		return error;
	}
	struct mount_point {
		DWORD tag;
		WORD data_length, reserved, substitute_offset, substitute_length;
		WORD print_offset, print_length;
		wchar_t names[1];
	};
	const fs::path substitute = L"\\??\\" + target;
	fs::path names = substitute;
	names.push_back(L'\0');
	names += target;
	names.push_back(L'\0');
	const size_t bytes = offsetof(mount_point, names) + names.size() * sizeof(wchar_t);
	std::vector<std::max_align_t> storage(
		(bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
	auto* data = reinterpret_cast<mount_point*>(storage.data());
	data->tag = IO_REPARSE_TAG_MOUNT_POINT;
	data->data_length = static_cast<WORD>(bytes - 8);
	data->reserved = 0;
	data->substitute_offset = 0;
	data->substitute_length = static_cast<WORD>(substitute.size() * sizeof(wchar_t));
	data->print_offset = static_cast<WORD>((substitute.size() + 1) * sizeof(wchar_t));
	data->print_length = static_cast<WORD>(target.size() * sizeof(wchar_t));
	std::memcpy(data->names, names.data(), names.size() * sizeof(wchar_t));
	DWORD returned = 0;
	const bool ok = ::DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, data,
		static_cast<DWORD>(bytes), nullptr, 0, &returned, nullptr) != 0;
	const DWORD error = ok ? ERROR_SUCCESS : ::GetLastError();
	::CloseHandle(h);
	if (!ok) ::RemoveDirectoryW(link.c_str());
	return error;
}

struct junction_guard {
	fs::path link;
	~junction_guard() { ::RemoveDirectoryW(link.c_str()); }
};
#endif

} // namespace

#ifdef _WIN32
TEST_SUITE("fs below a trusted folder on Windows") {

TEST_CASE("Windows paths work at one and three levels") {
	temp_folder t("doctest_filesystem_windows_good.tmp");
	REQUIRE(sfs::create_directories(t.dir / "a/b"));
	std::string content(70 * 1024, 'x');
	content[7] = '\0';
	for (const fs::path& relative : {fs::path(L"data"), fs::path(L"a\\b\\data")}) {
		auto written = fs::replace_below(t.dir.native(), relative, content);
		INFO("write error code: ", static_cast<int>(written.report().first_error_code()));
		if (!written.has_value()) written.report().print(std::cerr);
		REQUIRE(written.has_value());
		auto read = fs::read_below(t.dir.native(), relative);
		REQUIRE(read.has_value());
		CHECK(read.value() == content);
		REQUIRE(fs::replace_below(t.dir.native(), relative, "second").has_value());
		CHECK(read_text((t.dir / relative).native()) == "second");
		CHECK_FALSE(temp_left((t.dir / relative).native()));
	}
	CHECK(fs::read_below(t.dir.native(), L"a/b/data").has_value());
}

TEST_CASE("Windows folder flush reports its result") {
	temp_folder t("doctest_filesystem_windows_flush.tmp");
	HANDLE h = ::CreateFileW(t.dir.c_str(), FILE_READ_ATTRIBUTES | FILE_TRAVERSE
		| FILE_LIST_DIRECTORY | FILE_WRITE_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
		nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	REQUIRE(h != INVALID_HANDLE_VALUE);
	const bool flushed = ::FlushFileBuffers(h) != 0;
	const DWORD error = flushed ? ERROR_SUCCESS : ::GetLastError();
	::CloseHandle(h);
	MESSAGE("Folder FlushFileBuffers: success=", flushed, ", error=", error);
	CHECK(flushed);
}

TEST_CASE("Windows junctions at each folder level are refused") {
	temp_folder t("doctest_filesystem_windows_junctions.tmp");
	temp_folder outside("doctest_filesystem_windows_junctions_outside.tmp");
	REQUIRE(sfs::create_directory(t.dir / "a"));
	REQUIRE(sfs::create_directory(outside.dir / "b"));
	REQUIRE(fs::write(outside.file("data"), "outside").has_value());
	REQUIRE(fs::write(outside.file("b/data"), "outside").has_value());
	for (const std::string part : {"first", "a/second"}) {
		const fs::path link = t.file(part);
		const DWORD error = make_junction(link, outside.dir.native());
		if (error != ERROR_SUCCESS) {
			MESSAGE("SKIP junction at ", part, ": FSCTL_SET_REPARSE_POINT error=", error);
			continue;
		}
		junction_guard guard{link};
		const fs::path relative = fs::to_path(part == "first" ? "first/b/data" : "a/second/data");
		auto written = fs::replace_below(t.dir.native(), relative, "changed");
		auto read = fs::read_below(t.dir.native(), relative);
		CHECK_FALSE(written.has_value());
		CHECK_FALSE(read.has_value());
		CHECK(written.report().first_error_code() == diagnostics::code::link_refused);
		CHECK(read.report().first_error_code() == diagnostics::code::link_refused);
		CHECK(read_text(outside.file("data")) == "outside");
		CHECK(read_text(outside.file("b/data")) == "outside");
		CHECK_FALSE(temp_left(outside.file("data")));
		CHECK_FALSE(temp_left(outside.file("b/data")));
		MESSAGE("Junction refusal ran at ", part);
	}
}

TEST_CASE("Windows final symbolic links are refused") {
	temp_folder t("doctest_filesystem_windows_symlink.tmp");
	REQUIRE(fs::write(t.file("target"), "outside").has_value());
	if (!::CreateSymbolicLinkW(t.file("link").c_str(), t.file("target").c_str(),
			SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) {
		MESSAGE("SKIP final link: CreateSymbolicLinkW error=", ::GetLastError());
		return;
	}
	auto written = fs::replace_below(t.dir.native(), L"link", "changed");
	auto read = fs::read_below(t.dir.native(), L"link");
	CHECK_FALSE(written.has_value());
	CHECK_FALSE(read.has_value());
	CHECK(written.report().first_error_code() == diagnostics::code::link_refused);
	CHECK(read.report().first_error_code() == diagnostics::code::link_refused);
	CHECK(read_text(t.file("target")) == "outside");
	CHECK_FALSE(temp_left(t.file("link")));
	MESSAGE("Final symbolic link refusal ran");
}

TEST_CASE("Windows relative path rules refuse ambiguous names") {
	temp_folder t("doctest_filesystem_windows_invalid.tmp");
	const std::vector<fs::path> paths = {L"", L"..", L"a\\..\\b", L"\\a", L"C:\\a",
		L"C:a", L"a:stream", L"a.", L"a ", L"a\\\\b", L"a\\", fs::path(L"a\0b", 3),
		L"CON", L"nul", L"Prn", L"aux.txt", L"COM1", L"com9.log", L"LPT1", L"lpt9",
		L"CONIN$", L"conout$.txt", L"NUL .txt", L"a\\nul.txt\\b", L"a<b", L"a>b",
		L"a\"b", L"a|b", L"a?b", L"a*b", fs::path(1, L'\x01'), L"a\x1f" L"b", L"COM0",
		L"lpt0", L"COM\u00B9", L"LPT\u00B3.txt"};
	for (const auto& relative : paths) {
		auto written = fs::replace_below(t.dir.native(), relative, "changed");
		auto read = fs::read_below(t.dir.native(), relative);
		auto created = fs::create_private_dirs_below(t.dir.native(), relative);
		CHECK(written.report().first_error_code() == diagnostics::code::invalid_argument);
		CHECK(read.report().first_error_code() == diagnostics::code::invalid_argument);
		CHECK(created.report().first_error_code() == diagnostics::code::invalid_argument);
		CHECK(sfs::is_empty(t.dir));
	}
	for (const fs::path name : {L"CONFIG", L"COM10", L"LPT10", L"NULL.txt", L"auxiliary"}) {
		REQUIRE(fs::replace_below(t.dir.native(), name, "content").has_value());
		auto read = fs::read_below(t.dir.native(), name);
		REQUIRE(read.has_value());
		CHECK(read.value() == "content");
	}
}

TEST_CASE("no failed allocation of a Windows replace_below leaves a temp file") {
	temp_folder t("doctest_filesystem_windows_new.tmp");
	const fs::path p = t.file("data");
	// An open target with no delete share makes the rename fail.
	for (const bool failing : { false, true }) {
		CAPTURE(failing);
		REQUIRE(fs::write(p, "old").has_value());
		std::size_t last_calls = 0;
		for (std::size_t nth = 1; ; ++nth) {
			CAPTURE(nth);
			if (nth > sweep_bound) FAIL(sweep_stop(failing
				? "Windows replace_below sweep with a failing rename"
				: "Windows replace_below sweep", nth, last_calls));
			HANDLE target = INVALID_HANDLE_VALUE;
			if (failing) {
				target = ::CreateFileW(p.c_str(), GENERIC_READ,
					FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
					OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
				REQUIRE(target != INVALID_HANDLE_VALUE);
			}
			std::size_t calls = 0;
			bool success = false;
			try {
				allocation_scope allocations(nth);
				auto r = fs::replace_below(t.dir.native(), L"data",
					"new content");
				calls = new_calls;
				success = r.has_value();
			} catch (const std::bad_alloc&) {
				calls = nth;
			}
			if (failing) ::CloseHandle(target);
			last_calls = calls;
			REQUIRE_FALSE(temp_left(p));
			CHECK(read_text(p) == (success ? "new content" : "old"));
			if (calls < nth) {
				sweep_line("Windows replace_below sweep end", nth, calls);
				CHECK(nth > 1);
				CHECK(success == !failing);
				break;
			}
		}
	}
}

TEST_CASE("Windows missing folders and nonregular final names are refused") {
	temp_folder t("doctest_filesystem_windows_missing.tmp");
	auto written = fs::replace_below(t.dir.native(), L"missing\\data", "changed");
	auto read = fs::read_below(t.dir.native(), L"missing\\data");
	CHECK(written.report().first_error_code() == diagnostics::code::io_error);
	CHECK(read.report().first_error_code() == diagnostics::code::io_error);
	CHECK(sfs::is_empty(t.dir));
	REQUIRE(sfs::create_directory(t.dir / "folder"));
	CHECK(fs::replace_below(t.dir.native(), L"folder", "changed").report().first_error_code()
		== diagnostics::code::link_refused);
	CHECK(fs::read_below(t.dir.native(), L"folder").report().first_error_code()
		== diagnostics::code::link_refused);
	CHECK(sfs::is_empty(t.dir / "folder"));
	CHECK_FALSE(temp_left(t.file("folder")));
}

TEST_CASE("Windows private folders are created and junctions are refused") {
	temp_folder t("doctest_filesystem_windows_create.tmp");
	temp_folder outside("doctest_filesystem_windows_create_outside.tmp");
	REQUIRE(fs::create_private_dirs_below(t.dir.native(), L"a\\b\\c").has_value());
	REQUIRE(fs::create_private_dirs_below(t.dir.native(), L"a/b/c").has_value());
	CHECK(sfs::is_directory(t.dir / "a/b/c"));
	REQUIRE(fs::replace_below(t.dir.native(), L"a\\b\\c\\data", "content").has_value());
	CHECK(read_text(t.file("a/b/c/data")) == "content");
	const fs::path link = t.file("a/link");
	const DWORD error = make_junction(link, outside.dir.native());
	if (error != ERROR_SUCCESS) {
		MESSAGE("SKIP create junction: FSCTL_SET_REPARSE_POINT error=", error);
		return;
	}
	junction_guard guard{link};
	auto created = fs::create_private_dirs_below(t.dir.native(), L"a\\link\\new");
	CHECK_FALSE(created.has_value());
	CHECK(created.report().first_error_code() == diagnostics::code::link_refused);
	CHECK(sfs::is_empty(outside.dir));
	MESSAGE("Folder creation junction refusal ran");
}

}
#endif

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
TEST_SUITE("fs below a trusted folder") {

TEST_CASE("good paths at one and three levels") {
	temp_folder t("doctest_filesystem_below_good.tmp");
	REQUIRE(sfs::create_directories(t.dir / "a" / "b"));
	for (const std::string relative : {"data", "a/b/data"}) {
		CAPTURE(relative);
		REQUIRE(fs::replace_below(t.dir.native(), relative, "first").has_value());
		auto read = fs::read_below(t.dir.native(), relative);
		REQUIRE(read.has_value());
		CHECK(read.value() == "first");
		CHECK(mode_of(t.file(relative)) == 0600);
		REQUIRE(::chmod(t.file(relative).c_str(), 0644) == 0);
		REQUIRE(fs::replace_below(t.dir.native(), relative, "second").has_value());
		CHECK(read_text(t.file(relative)) == "second");
		CHECK(mode_of(t.file(relative)) == 0600);
		CHECK_FALSE(temp_left(t.file(relative)));
	}
}

TEST_CASE("links at the final name and each folder level are refused") {
	temp_folder t("doctest_filesystem_below_links.tmp");
	REQUIRE(sfs::create_directories(t.dir / "a" / "b"));
	REQUIRE(sfs::create_directories(t.dir / "outside" / "b"));
	REQUIRE(fs::write(t.file("outside/data"), "outside").has_value());
	REQUIRE(fs::write(t.file("outside/b/data"), "outside").has_value());
	REQUIRE(fs::write(t.file("a/b/data"), "inside").has_value());
	REQUIRE(::symlink(t.file("outside/data").c_str(), t.file("final").c_str()) == 0);
	REQUIRE(::symlink(t.file("outside").c_str(), t.file("first").c_str()) == 0);
	REQUIRE(::symlink(t.file("outside").c_str(), t.file("a/second").c_str()) == 0);
	for (const std::string relative : {"final", "first/b/data", "a/second/data"}) {
		CAPTURE(relative);
		auto written = fs::replace_below(t.dir.native(), relative, "changed");
		CHECK_FALSE(written.has_value());
		CHECK(written.report().first_error_code() == diagnostics::code::link_refused);
		auto read = fs::read_below(t.dir.native(), relative);
		CHECK_FALSE(read.has_value());
		CHECK(read.report().first_error_code() == diagnostics::code::link_refused);
		const std::string_view suffix = relative == "first/b/data" ? "/first"
			: relative == "a/second/data" ? "/a/second" : "/final";
		for (const auto* report : {&written.report(), &read.report()}) {
			const auto path = report->error_text_attr(parser_strings::label::path);
			REQUIRE(path.has_value());
			CHECK(path->ends_with(suffix));
		}
		CHECK(read_text(t.file("outside/data")) == "outside");
		CHECK(read_text(t.file("outside/b/data")) == "outside");
		CHECK(read_text(t.file("a/b/data")) == "inside");
		CHECK_FALSE(temp_left(t.file(relative)));
	}
	CHECK(sfs::is_symlink(t.dir / "final"));
	CHECK(sfs::is_symlink(t.dir / "first"));
	CHECK(sfs::is_symlink(t.dir / "a/second"));
}

TEST_CASE("a folder link to outside the start is refused") {
	temp_folder t("doctest_filesystem_below_escape.tmp");
	temp_folder outside("doctest_filesystem_below_outside.tmp");
	REQUIRE(fs::write(outside.file("data"), "outside").has_value());
	REQUIRE(::symlink(outside.dir.c_str(), t.file("link").c_str()) == 0);
	auto written = fs::replace_below(t.dir.native(), "link/data", "changed");
	CHECK_FALSE(written.has_value());
	CHECK(written.report().first_error_code() == diagnostics::code::link_refused);
	auto read = fs::read_below(t.dir.native(), "link/data");
	CHECK_FALSE(read.has_value());
	CHECK(read.report().first_error_code() == diagnostics::code::link_refused);
	CHECK(read_text(outside.file("data")) == "outside");
	CHECK_FALSE(temp_left(outside.file("data")));
}

TEST_CASE("invalid relative paths are refused") {
	temp_folder t("doctest_filesystem_below_invalid.tmp");
	REQUIRE(sfs::create_directory(t.dir / "a"));
	REQUIRE(fs::write(t.file("data"), "unchanged").has_value());
	const std::vector<std::string> paths = {"", ".", "..", "./data", "a/../data",
		"a//data", "a/", "/data", std::string("data\0extra", 10)};
	for (const auto& relative : paths) {
		CAPTURE(relative);
		auto written = fs::replace_below(t.dir.native(), relative, "changed");
		CHECK_FALSE(written.has_value());
		CHECK(written.report().first_error_code() == diagnostics::code::invalid_argument);
		auto read = fs::read_below(t.dir.native(), relative);
		CHECK_FALSE(read.has_value());
		CHECK(read.report().first_error_code() == diagnostics::code::invalid_argument);
		CHECK(read_text(t.file("data")) == "unchanged");
		CHECK_FALSE(temp_left(t.file("data")));
		CHECK_FALSE(temp_left(t.file("a/data")));
	}
}

TEST_CASE("a missing folder gives io_error without creating it") {
	temp_folder t("doctest_filesystem_below_missing.tmp");
	auto written = fs::replace_below(t.dir.native(), "missing/data", "content");
	CHECK_FALSE(written.has_value());
	CHECK(written.report().first_error_code() == diagnostics::code::io_error);
	auto read = fs::read_below(t.dir.native(), "missing/data");
	CHECK_FALSE(read.has_value());
	CHECK(read.report().first_error_code() == diagnostics::code::io_error);
	CHECK(sfs::is_empty(t.dir));
}

TEST_CASE("a final folder or FIFO is refused") {
	temp_folder t("doctest_filesystem_below_special.tmp");
	REQUIRE(sfs::create_directory(t.dir / "folder"));
	REQUIRE(fs::write(t.file("folder/data"), "unchanged").has_value());
	REQUIRE(::mkfifo(t.file("fifo").c_str(), 0600) == 0);
	for (const std::string relative : {"folder", "fifo"}) {
		CAPTURE(relative);
		auto written = fs::replace_below(t.dir.native(), relative, "changed");
		CHECK_FALSE(written.has_value());
		CHECK(written.report().first_error_code() == diagnostics::code::link_refused);
		auto read = fs::read_below(t.dir.native(), relative);
		CHECK_FALSE(read.has_value());
		CHECK(read.report().first_error_code() == diagnostics::code::link_refused);
		CHECK(read_text(t.file("folder/data")) == "unchanged");
		CHECK_FALSE(temp_left(t.file(relative)));
	}
	struct stat st{};
	REQUIRE(::lstat(t.file("fifo").c_str(), &st) == 0);
	CHECK(S_ISFIFO(st.st_mode));
}

TEST_CASE("a failed write gives its error number and leaves no temp file") {
	temp_folder t("doctest_filesystem_below_write.tmp");
	REQUIRE(fs::write(t.file("data"), "old").has_value());
	auto written = [&] {
		file_size_limit limit(3);
		return fs::replace_below(t.dir.native(), "data", "new content");
	}();
	REQUIRE_FALSE(written.has_value());
	CHECK(has_io_error(written.report()));
	CHECK(written.report().error_attr(parser_strings::label::error_number)
		== EFBIG);
	CHECK(read_text(t.file("data")) == "old");
	CHECK_FALSE(temp_left(t.file("data")));
}

TEST_CASE("no failed allocation of replace_below leaves a temp file"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	temp_folder t("doctest_filesystem_below_new.tmp");
	for (const bool failing : { false, true }) {
		CAPTURE(failing);
		REQUIRE(fs::write(t.file("data"), "old").has_value());
		std::size_t last_calls = 0;
		for (std::size_t nth = 1; ; ++nth) {
			CAPTURE(nth);
			if (nth > sweep_bound) FAIL(sweep_stop(failing
				? "replace_below sweep with a file size limit"
				: "replace_below sweep", nth, last_calls));
			std::size_t calls = 0;
			bool success = false;
			{
				std::optional<file_size_limit> limit;
				if (failing) limit.emplace(rlim_t{ 3 });
				try {
					allocation_scope allocations(nth);
					auto r = fs::replace_below(t.dir.native(), "data",
						"new content");
					calls = new_calls;
					success = r.has_value();
				} catch (const std::bad_alloc&) {
					calls = nth;
				}
			}
			last_calls = calls;
			REQUIRE_FALSE(temp_left(t.file("data")));
			CHECK(read_text(t.file("data"))
				== (success ? "new content" : "old"));
			if (calls < nth) {
				sweep_line("replace_below sweep end", nth, calls);
				CHECK(nth > 1);
				CHECK(success == !failing);
				break;
			}
		}
	}
}

TEST_CASE("a link in the trusted start path is followed") {
	temp_folder t("doctest_filesystem_below_start.tmp");
	REQUIRE(sfs::create_directory(t.dir / "real"));
	REQUIRE(::symlink(t.file("real").c_str(), t.file("link").c_str()) == 0);
	REQUIRE(fs::replace_below(t.file("link"), "data", "content").has_value());
	auto read = fs::read_below(t.file("link"), "data");
	REQUIRE(read.has_value());
	CHECK(read.value() == "content");
	CHECK(read_text(t.file("real/data")) == "content");
	CHECK(mode_of(t.file("real/data")) == 0600);
	CHECK_FALSE(temp_left(t.file("real/data")));
}

TEST_CASE("new private folders have mode 0700 regardless of umask") {
	temp_folder t("doctest_filesystem_below_create_modes.tmp");
	REQUIRE(sfs::create_directory(t.dir / "existing"));
	REQUIRE(::chmod(t.file("existing").c_str(), 0751) == 0);
	struct mask_guard {
		mode_t previous = ::umask(0777);
		~mask_guard() { ::umask(previous); }
	};
	{
		mask_guard mask;
		REQUIRE(fs::create_private_dirs_below(t.dir.native(), "existing/a/b").has_value());
	}
	CHECK(mode_of(t.file("existing")) == 0751);
	CHECK(mode_of(t.file("existing/a")) == 0700);
	CHECK(mode_of(t.file("existing/a/b")) == 0700);
	REQUIRE(fs::create_private_dirs_below(t.dir.native(), "existing/a/b").has_value());
	CHECK(mode_of(t.file("existing")) == 0751);
	REQUIRE(fs::replace_below(t.dir.native(), "existing/a/b/data", "content").has_value());
	CHECK(read_text(t.file("existing/a/b/data")) == "content");
}

TEST_CASE("private folder creation refuses links and files in a part") {
	temp_folder t("doctest_filesystem_below_create_refused.tmp");
	temp_folder outside("doctest_filesystem_below_create_outside.tmp");
	REQUIRE(sfs::create_directory(t.dir / "a"));
	REQUIRE(fs::write(outside.file("sentinel"), "outside").has_value());
	REQUIRE(::symlink(outside.dir.c_str(), t.file("link").c_str()) == 0);
	REQUIRE(::symlink(outside.dir.c_str(), t.file("a/link").c_str()) == 0);
	for (const std::string relative : {"link/new", "a/link/new", "link"}) {
		CAPTURE(relative);
		auto r = fs::create_private_dirs_below(t.dir.native(), relative);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::link_refused);
		const auto path = r.report().error_text_attr(parser_strings::label::path);
		REQUIRE(path.has_value());
		CHECK(path->ends_with("/link"));
		CHECK_FALSE(sfs::exists(outside.dir / "new"));
		CHECK(read_text(outside.file("sentinel")) == "outside");
	}
	REQUIRE(fs::write(t.file("file"), "unchanged").has_value());
	for (const std::string relative : {"file", "file/child"}) {
		auto r = fs::create_private_dirs_below(t.dir.native(), relative);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::io_error);
		CHECK(read_text(t.file("file")) == "unchanged");
	}
}

TEST_CASE("private folder creation checks relative paths before creating anything") {
	temp_folder t("doctest_filesystem_below_create_invalid.tmp");
	const std::vector<std::string> paths = {"", "..", "../escape", t.file("absolute"),
		"a/../b", "a//b", "a/", ".", std::string("a\0b", 3)};
	for (const auto& relative : paths) {
		CAPTURE(relative);
		auto r = fs::create_private_dirs_below(t.dir.native(), relative);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::invalid_argument);
		CHECK(r.report().error_text_attr(parser_strings::label::path) == relative);
		CHECK(sfs::is_empty(t.dir));
	}
}

#if defined(__linux__) && defined(O_PATH)
TEST_CASE("an existing last folder needs no read permission for creation") {
	temp_folder t("doctest_filesystem_below_search_only.tmp");
	REQUIRE(sfs::create_directory(t.dir / "last"));
	REQUIRE(::chmod(t.file("last").c_str(), 0311) == 0);
	auto r = fs::create_private_dirs_below(t.dir.native(), "last");
	const mode_t mode = mode_of(t.file("last"));
	REQUIRE(::chmod(t.file("last").c_str(), 0700) == 0);
	CHECK(r.has_value());
	CHECK(mode == 0311);
}
#endif

TEST_CASE("two threads can create the same private folders") {
	temp_folder t("doctest_filesystem_below_create_threads.tmp");
	std::atomic<unsigned> ready{0};
	std::atomic<bool> start{false};
	bool first = false, second = false;
	auto create = [&](bool& success) {
		++ready;
		while (!start.load()) std::this_thread::yield();
		success = fs::create_private_dirs_below(t.dir.native(), "a/b/c").has_value();
	};
	std::thread a(create, std::ref(first)), b(create, std::ref(second));
	while (ready.load() != 2) std::this_thread::yield();
	start = true;
	a.join();
	b.join();
	REQUIRE(first);
	REQUIRE(second);
	for (const std::string relative : {"a", "a/b", "a/b/c"})
		CHECK(mode_of(t.file(relative)) == 0700);
	REQUIRE(fs::replace_below(t.dir.native(), "a/b/c/data", "content").has_value());
	CHECK(read_text(t.file("a/b/c/data")) == "content");
}

}
#endif

TEST_SUITE("fs::replace") {

TEST_CASE("replaces an existing file") {
	temp_folder t("doctest_filesystem_existing.tmp");
	const fs::path p = t.file("data.txt");
	REQUIRE(fs::write(p, "old content").has_value());
	auto r = fs::replace(p, "new content");
	REQUIRE(r.has_value());
	CHECK(read_text(p) == "new content");
	CHECK_FALSE(temp_left(p));
}

TEST_CASE("creates a missing file") {
	temp_folder t("doctest_filesystem_missing.tmp");
	const fs::path p = t.file("data.txt");
	REQUIRE_FALSE(fs::exists(p));
	auto r = fs::replace(p, "first content");
	REQUIRE(r.has_value());
	CHECK(read_text(p) == "first content");
	CHECK_FALSE(temp_left(p));
}

TEST_CASE("a missing folder is an error that names the path") {
	temp_folder t("doctest_filesystem_no_folder.tmp");
	const fs::path p = t.file("absent/data.txt");
	auto r = fs::replace(p, "content");
	CHECK_FALSE(r.has_value());
	std::ostringstream os;
	r.report().print(os);
	CHECK(os.str().find("absent") != std::string::npos);
	// a system error number is no exit code of a process
	CHECK(os.str().find("errno=") != std::string::npos);
	CHECK(os.str().find("exit code=") == std::string::npos);
	CHECK_FALSE(temp_left(p));
}

#ifndef _WIN32
TEST_CASE("a new file gets mode 0600") {
	temp_folder t("doctest_filesystem_new_mode.tmp");
	const fs::path p = t.file("data.txt");
	REQUIRE(fs::replace(p, "content").has_value());
	CHECK(mode_of(p) == 0600);
}

TEST_CASE("a file with mode 0644 gets mode 0600") {
	temp_folder t("doctest_filesystem_old_mode.tmp");
	const fs::path p = t.file("data.txt");
	REQUIRE(fs::write(p, "old content").has_value());
	REQUIRE(::chmod(p.c_str(), 0644) == 0);
	REQUIRE(mode_of(p) == 0644);
	REQUIRE(fs::replace(p, "new content").has_value());
	CHECK(mode_of(p) == 0600);
	CHECK(read_text(p) == "new content");
}
#endif

TEST_CASE("a file with a temp-like name stays") {
	temp_folder t("doctest_filesystem_stale.tmp");
	const fs::path p = t.file("data.txt");
	const fs::path own = p + fs::to_path(".tmp");
	REQUIRE(fs::write(own, "a file of the user").has_value());
	REQUIRE(fs::replace(p, "new").has_value());
	CHECK(read_text(p) == "new");
	CHECK(read_text(own) == "a file of the user");
	CHECK_FALSE(temp_left(p));
}

// Windows refuses the rename while the reader holds the file open.
#if !defined(_WIN32) \
	&& (!defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__))
TEST_CASE("two writers never mix their content") {
	temp_folder t("doctest_filesystem_writers.tmp");
	const fs::path p = t.file("data.txt");
	const std::string a(256 * 1024, 'a'), b(256 * 1024, 'b');
	REQUIRE(fs::replace(p, a).has_value());
	std::atomic<bool> failed{ false }, done{ false };
	auto writer = [&](const std::string& content) {
		for (int i = 0; i != 40; ++i)
			if (!fs::replace(p, content).has_value()) failed = true;
	};
	std::thread reader([&] {
		while (!done) {
			auto r = fs::read(p);
			if (r.has_value() && r.value() != a && r.value() != b)
				failed = true;
		}
	});
	std::thread wa(writer, std::cref(a)), wb(writer, std::cref(b));
	wa.join(), wb.join();
	done = true;
	reader.join();
	CHECK_FALSE(failed.load());
	const std::string last = read_text(p);
	CHECK((last == a || last == b));
	CHECK_FALSE(temp_left(p));
}

TEST_CASE("a folder swap cannot redirect replace_below") {
#ifdef __EMSCRIPTEN__
	MESSAGE("The no-link calls require a native POSIX file system.");
#else
	temp_folder t("doctest_filesystem_below_race.tmp");
	temp_folder outside("doctest_filesystem_below_race_outside.tmp");
	REQUIRE(sfs::create_directories(t.dir / "live/inner"));
	REQUIRE(sfs::create_directory(outside.dir / "inner"));
	REQUIRE(fs::write(outside.file("inner/existing"), "outside").has_value());
	const fs::path live = t.file("live"), parked = t.file("parked");
	std::atomic<bool> ready{false}, proceed{false}, stop{false}, swap_failed{false};
	unsigned swaps = 0;
	std::thread swapper([&] {
		do {
			if (::rename(live.c_str(), parked.c_str()) != 0
					|| ::symlink(outside.dir.c_str(), live.c_str()) != 0) {
				swap_failed = true;
				break;
			}
			ready = true;
			// the first write proves that a planted link redirects nothing
			while (!proceed.load() && !stop.load()) std::this_thread::yield();
			std::this_thread::yield();
			if (::unlink(live.c_str()) != 0 || ::rename(parked.c_str(), live.c_str()) != 0) {
				swap_failed = true;
				break;
			}
			++swaps;
		} while (!stop.load());
		ready = true;
	});
	while (!ready.load()) std::this_thread::yield();
	bool bad_result = false;
	for (unsigned i = 0; i < 2000; ++i) {
		const fs::path relative = i % 2 ? "live/inner/new" : "live/inner/existing";
		auto r = fs::replace_below(t.dir.native(), relative, "inside");
		if (!r.has_value()) {
			const auto code = r.report().first_error_code();
			if (code != diagnostics::code::link_refused && code != diagnostics::code::io_error)
				bad_result = true;
		}
		proceed = true;
	}
	stop = true;
	proceed = true;
	swapper.join();
	CHECK_FALSE(swap_failed.load());
	CHECK(swaps > 0);
	CHECK_FALSE(bad_result);
	CHECK(read_text(outside.file("inner/existing")) == "outside");
	CHECK_FALSE(sfs::exists(outside.dir / "inner/new"));
	size_t entries = 0;
	for ([[maybe_unused]] const auto& entry : sfs::recursive_directory_iterator(outside.dir))
		++entries;
	CHECK(entries == 2);
	CHECK_FALSE(temp_left(t.file("live/inner/existing")));
	CHECK_FALSE(temp_left(outside.file("inner/existing")));
#endif
}
#endif

#ifndef _WIN32
TEST_CASE("a symlink at the path is replaced and its target stays") {
	temp_folder t("doctest_filesystem_replace_link.tmp");
	const fs::path target = t.file("target.txt");
	const fs::path p = t.file("data.txt");
	REQUIRE(fs::write(target, "target content").has_value());
	REQUIRE(::symlink(target.c_str(), p.c_str()) == 0);
	REQUIRE(fs::replace(p, "new").has_value());
	CHECK(read_text(target) == "target content");
	CHECK(read_text(p) == "new");
	std::error_code ec;
	CHECK_FALSE(sfs::is_symlink(sfs::path(p), ec));
}
#endif

TEST_CASE("an empty content gives an empty file") {
	temp_folder t("doctest_filesystem_empty.tmp");
	const fs::path p = t.file("data.txt");
	REQUIRE(fs::write(p, "old content").has_value());
	REQUIRE(fs::replace(p, "").has_value());
	CHECK(fs::exists(p));
	CHECK(read_text(p).empty());
}

TEST_CASE("a content of 3 MiB and 7 bytes comes back the same") {
	temp_folder t("doctest_filesystem_large.tmp");
	const fs::path p = t.file("data.bin");
	std::string content(3u * 1024 * 1024 + 7, '\0');
	for (size_t i = 0; i != content.size(); ++i)
		content[i] = static_cast<char>((i * 131 + 7) % 251);
	REQUIRE(fs::replace(p, content).has_value());
	CHECK(read_text(p) == content);
	CHECK_FALSE(temp_left(p));
}

TEST_CASE("a folder as the target is an io_error and the folder stays") {
	temp_folder t("doctest_filesystem_folder.tmp");
	const sfs::path dir = t.dir / "target";
	std::error_code ec;
	REQUIRE(sfs::create_directory(dir, ec));
	const fs::path p = fs::to_path(dir.string());
	auto r = fs::replace(p, "content");
	CHECK_FALSE(r.has_value());
	CHECK(has_io_error(r.report()));
	CHECK(sfs::is_directory(dir, ec));
	CHECK_FALSE(temp_left(p));
}

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
TEST_CASE("no failed allocation of replace leaves a temp file or a descriptor"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	temp_folder t("doctest_filesystem_replace_new.tmp");
	enum class fault { none, write, rename };
	for (const fault f : { fault::none, fault::write, fault::rename }) {
		CAPTURE(static_cast<int>(f));
		const fs::path p = t.file(f == fault::rename ? "folder" : "data");
		if (f == fault::rename) REQUIRE(sfs::create_directory(p));
		const std::size_t open_before = open_descriptors();
		std::size_t last_calls = 0;
		for (std::size_t nth = 1; ; ++nth) {
			CAPTURE(nth);
			if (nth > sweep_bound)
				FAIL(sweep_stop("replace sweep", nth, last_calls));
			if (f != fault::rename)
				REQUIRE(fs::write(p, "old").has_value());
			std::size_t calls = 0;
			bool success = false;
			{
				std::optional<file_size_limit> limit;
				if (f == fault::write) limit.emplace(rlim_t{ 3 });
				try {
					allocation_scope allocations(nth);
					auto r = fs::replace(p, "new content");
					calls = new_calls;
					success = r.has_value();
				} catch (const std::bad_alloc&) {
					calls = nth;
				}
			}
			last_calls = calls;
			CHECK(open_descriptors() == open_before);
			REQUIRE_FALSE(temp_left(p));
			if (f == fault::rename) CHECK(sfs::is_directory(p));
			else {
				const std::string text = read_text(p);
				// an allocation can fail after the rename
				if (success) CHECK(text == "new content");
				else CHECK((text == "old" || (f == fault::none
					&& text == "new content")));
			}
			if (calls < nth) {
				sweep_line("replace sweep end", nth, calls);
				CHECK(nth > 1);
				CHECK(success == (f == fault::none));
				break;
			}
		}
	}
}
#endif

TEST_CASE("the error of a missing folder is an io_error") {
	temp_folder t("doctest_filesystem_no_folder_code.tmp");
	const fs::path p = t.file("absent/data.txt");
	auto r = fs::replace(p, "content");
	CHECK_FALSE(r.has_value());
	CHECK(has_io_error(r.report()));
}

}

TEST_SUITE("fs::create_private_dirs") {
#ifndef _WIN32
TEST_CASE("each new part of the path gets mode 0700") {
	temp_folder t("doctest_filesystem_private_dirs.tmp");
	const fs::path outer = t.file("a");
	const fs::path inner = t.file("a/b");
	auto r = fs::create_private_dirs(inner);
	REQUIRE(r.has_value());
	CHECK(mode_of(outer) == 0700);
	CHECK(mode_of(inner) == 0700);
}

TEST_CASE("an existing folder keeps its mode") {
	temp_folder t("doctest_filesystem_kept_dir.tmp");
	const fs::path outer = t.file("a");
	REQUIRE(fs::create_private_dirs(outer).has_value());
	REQUIRE(::chmod(outer.c_str(), 0755) == 0);
	const fs::path inner = t.file("a/b");
	REQUIRE(fs::create_private_dirs(inner).has_value());
	CHECK(mode_of(outer) == 0755);
	CHECK(mode_of(inner) == 0700);
}

TEST_CASE("a path with a dot part and a last separator makes each folder") {
	temp_folder t("doctest_filesystem_dot_dirs.tmp");
	REQUIRE(fs::create_private_dirs(t.file("a/./b/")).has_value());
	CHECK(mode_of(t.file("a")) == 0700);
	CHECK(mode_of(t.file("a/b")) == 0700);
}

TEST_CASE("an empty path and the path of a file are errors") {
	temp_folder t("doctest_filesystem_no_dirs.tmp");
	const fs::path plain = t.file("plain");
	REQUIRE(fs::write(plain, "x").has_value());
	for (const fs::path& p : { fs::path{}, plain }) {
		CAPTURE(p);
		auto r = fs::create_private_dirs(p);
		CHECK_FALSE(r.has_value());
		CHECK(has_io_error(r.report()));
	}
	CHECK(read_text(plain) == "x");
}
#endif

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
TEST_CASE("no failed allocation leaves a new folder with another mode"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	temp_folder t("doctest_filesystem_dirs_new_fails.tmp");
	const fs::path outer = t.file("a");
	// the system finds the name too long only after the outer folder exists
	const fs::path good = t.file("a/b");
	const fs::path bad = t.file("a/" + std::string(300, 'b'));
	for (const mode_t mask : { mode_t{ 0022 }, mode_t{ 0777 } })
	for (const bool failing : { false, true }) {
		CAPTURE(mask);
		CAPTURE(failing);
		const std::size_t open_before = open_descriptors();
		std::size_t last_calls = 0;
		for (std::size_t nth = 1; ; ++nth) {
			CAPTURE(nth);
			if (nth > sweep_bound)
				FAIL(sweep_stop("folder sweep", nth, last_calls));
			std::size_t calls = 0;
			bool success = false;
			const mode_t old_mask = ::umask(mask);
			try {
				allocation_scope allocations(nth);
				auto r = fs::create_private_dirs(failing ? bad : good);
				calls = new_calls;
				success = r.has_value();
			} catch (const std::bad_alloc&) {
				calls = nth;
			}
			::umask(old_mask);
			last_calls = calls;
			CHECK(open_descriptors() == open_before);
			if (fs::exists(outer)) REQUIRE(mode_of(outer) == 0700);
			if (fs::exists(good)) REQUIRE(mode_of(good) == 0700);
			if (calls < nth) {
				sweep_line("folder sweep end", nth, calls);
				CHECK(nth > 1);
				CHECK(success == !failing);
				CHECK(fs::exists(outer));
				CHECK(fs::exists(good) == !failing);
			}
			sfs::remove_all(outer);
			if (calls < nth) break;
		}
	}
}
#endif

TEST_CASE("a file in the way is an error that names the path") {
	temp_folder t("doctest_filesystem_dir_blocked.tmp");
	REQUIRE(fs::write(t.file("plain"), "x").has_value());
	const fs::path p = t.file("plain/sub");
	auto r = fs::create_private_dirs(p);
	CHECK_FALSE(r.has_value());
	CHECK(has_io_error(r.report()));
	std::ostringstream os;
	r.report().print(os);
	CHECK(os.str().find("plain") != std::string::npos);
}
}

TEST_SUITE("fs::open_private_append") {
#ifndef _WIN32
TEST_CASE("a new file gets mode 0600") {
	temp_folder t("doctest_filesystem_append_new.tmp");
	const fs::path p = t.file("log.txt");
	auto r = fs::open_private_append(p);
	REQUIRE(r.has_value());
	CHECK(mode_of(p) == 0600);
}

TEST_CASE("a file with mode 0644 gets mode 0600 and keeps its lines") {
	temp_folder t("doctest_filesystem_append_old.tmp");
	const fs::path p = t.file("log.txt");
	REQUIRE(fs::write(p, "first\n").has_value());
	REQUIRE(::chmod(p.c_str(), 0644) == 0);
	{
		auto r = fs::open_private_append(p);
		REQUIRE(r.has_value());
		fs::file_ostream os = std::move(r).value();
		os << "second\n";
	}
	CHECK(mode_of(p) == 0600);
	CHECK(read_text(p) == "first\nsecond\n");
}

TEST_CASE("a symlink at the path is an error and its target stays") {
	temp_folder t("doctest_filesystem_append_link.tmp");
	const fs::path target = t.file("target.txt");
	const fs::path p = t.file("log.txt");
	REQUIRE(fs::write(target, "first\n").has_value());
	REQUIRE(::chmod(target.c_str(), 0644) == 0);
	REQUIRE(::symlink(target.c_str(), p.c_str()) == 0);
	auto r = fs::open_private_append(p);
	CHECK_FALSE(r.has_value());
	CHECK(has_io_error(r.report()));
	CHECK(mode_of(target) == 0644);
	CHECK(read_text(target) == "first\n");
}

TEST_CASE("two streams append to the same file") {
	temp_folder t("doctest_filesystem_append_two.tmp");
	const fs::path p = t.file("log.txt");
	{
		auto first = fs::open_private_append(p);
		auto second = fs::open_private_append(p);
		REQUIRE(first.has_value());
		REQUIRE(second.has_value());
		fs::file_ostream a = std::move(first).value();
		fs::file_ostream b = std::move(second).value();
		a << "one\n" << std::flush;
		b << "two\n" << std::flush;
		a << "three\n" << std::flush;
	}
	CHECK(read_text(p) == "one\ntwo\nthree\n");
}
#endif

TEST_CASE("a missing folder is an error that names the path") {
	temp_folder t("doctest_filesystem_append_missing.tmp");
	const fs::path p = t.file("absent/log.txt");
	auto r = fs::open_private_append(p);
	CHECK_FALSE(r.has_value());
	CHECK(has_io_error(r.report()));
	std::ostringstream os;
	r.report().print(os);
	CHECK(os.str().find("absent") != std::string::npos);
}

TEST_CASE("a child program does not inherit the stream") {
	temp_folder t("doctest_filesystem_append_inherit.tmp");
	const fs::path p = t.file("log.txt");
	auto r = fs::open_private_append(p);
	REQUIRE(r.has_value());
	const fs::file_ostream os = std::move(r).value();
	REQUIRE(os.is_open());
#ifdef _WIN32
	DWORD flags = 0;
	REQUIRE(::GetHandleInformation(os.native_handle(), &flags));
	CHECK((flags & HANDLE_FLAG_INHERIT) == 0);
// Emscripten runs no child program, and its F_GETFD gives 0
#elif !defined(__EMSCRIPTEN__)
	CHECK((::fcntl(os.native_handle(), F_GETFD) & FD_CLOEXEC) != 0);
#endif
}

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
TEST_CASE("no failed allocation of open_private_append leaves a descriptor"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	temp_folder t("doctest_filesystem_append_new_fails.tmp");
	// a folder at the path makes the open fail
	for (const bool failing : { false, true }) {
		CAPTURE(failing);
		const fs::path p = t.file(failing ? "folder" : "log.txt");
		if (failing) REQUIRE(sfs::create_directory(p));
		const std::size_t open_before = open_descriptors();
		std::size_t last_calls = 0;
		for (std::size_t nth = 1; ; ++nth) {
			CAPTURE(nth);
			if (nth > sweep_bound)
				FAIL(sweep_stop("append sweep", nth, last_calls));
			std::size_t calls = 0;
			bool success = false;
			try {
				allocation_scope allocations(nth);
				auto r = fs::open_private_append(p);
				calls = new_calls;
				success = r.has_value();
				if (success) r.value() << "line\n";
			} catch (const std::bad_alloc&) {
				calls = nth;
			}
			last_calls = calls;
			REQUIRE(open_descriptors() == open_before);
			if (calls < nth) {
				sweep_line("append sweep end", nth, calls);
				CHECK(nth > 1);
				CHECK(success == !failing);
				break;
			}
		}
		if (!failing) CHECK(read_text(p) == "line\n");
	}
}
#endif

TEST_CASE("a write error shows in the stream state") {
	temp_folder t("doctest_filesystem_append_error.tmp");
	const fs::path p = t.file("read_only.txt");
	REQUIRE(fs::write(p, "first\n").has_value());
	// a read-only handle refuses each write
	auto opened = fs::open(p, fs::MMAP_READ);
	REQUIRE(opened.has_value());
	fs::file_ostream os(opened.value());
	CHECK(os.good());
	os << "second\n" << std::flush;
	CHECK(os.bad());
	CHECK(read_text(p) == "first\n");
}
}

TEST_SUITE("fs::temp_folder") {
TEST_CASE("two calls make two different empty folders") {
	auto a = fs::temp_folder("doctest_fs");
	auto b = fs::temp_folder("doctest_fs");
	REQUIRE(a.has_value());
	REQUIRE(b.has_value());
	const sfs::path pa(a.value()), pb(b.value());
	CHECK(pa != pb);
	CHECK(sfs::is_directory(pa));
	CHECK(sfs::is_directory(pb));
	CHECK(sfs::is_empty(pa));
	CHECK(pa.filename().string().starts_with("doctest_fs_"));
#ifndef _WIN32
	struct stat st{};
	REQUIRE(::stat(pa.c_str(), &st) == 0);
	CHECK((st.st_mode & 0777) == 0700);
#endif
	std::error_code ec;
	sfs::remove(pa, ec);
	sfs::remove(pb, ec);
}

TEST_CASE("a prefix with a path separator is an invalid_argument") {
	for (const char* p : { "a/b", "a\\b" }) {
		CAPTURE(p);
		auto r = fs::temp_folder(p);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_code()
			== diagnostics::code::invalid_argument);
	}
}

#ifndef __EMSCRIPTEN__
TEST_CASE("no failed allocation leaves a new temporary file or folder"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	temp_folder t("doctest_filesystem_temp_new.tmp");
	const temp_dir_variable variable(t.dir);
	for (const bool folder : { false, true }) {
		CAPTURE(folder);
		std::size_t last_calls = 0;
		for (std::size_t nth = 1; ; ++nth) {
			CAPTURE(nth);
			if (nth > sweep_bound)
				FAIL(sweep_stop("temp name sweep", nth, last_calls));
			std::size_t calls = 0;
			fs::path made;
			try {
				allocation_scope allocations(nth);
				auto r = folder ? fs::temp_folder("sweep")
					: fs::temp_filename("sweep");
				calls = new_calls;
				if (r.has_value()) made = std::move(r).value();
			} catch (const std::bad_alloc&) {
				calls = nth;
			}
			last_calls = calls;
			if (calls < nth) {
				sweep_line("temp name sweep end", nth, calls);
				CHECK(nth > 1);
				CHECK(sfs::path(made).parent_path() == t.dir);
				CHECK(sfs::is_directory(made) == folder);
				CHECK(sfs::remove(made));
				CHECK(sfs::is_empty(t.dir));
				break;
			}
			REQUIRE(sfs::is_empty(t.dir));
		}
	}
}
#endif
}

#ifndef __EMSCRIPTEN__
TEST_SUITE("fs::temp_file") {
TEST_CASE("no failed allocation of temp_file::create leaves a file or a descriptor"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	temp_folder t("doctest_filesystem_temp_file_new.tmp");
	const temp_dir_variable variable(t.dir);
	const std::string content = "text";
	auto sweep = [&](bool failing) {
		CAPTURE(failing);
#ifndef _WIN32
		const std::size_t open_before = open_descriptors();
#endif
		std::size_t last_calls = 0;
		for (std::size_t nth = 1; ; ++nth) {
			CAPTURE(nth);
			if (nth > sweep_bound)
				FAIL(sweep_stop("temp file sweep", nth, last_calls));
			std::size_t calls = 0;
			bool success = false;
			{
#ifndef _WIN32
				// a content over the limit makes the write fail
				std::optional<file_size_limit> limit;
				if (failing) limit.emplace(rlim_t{ 3 });
#endif
				try {
					allocation_scope allocations(nth);
					auto r = fs::temp_file::create("sweep", content);
					calls = new_calls;
					success = r.has_value();
				} catch (const std::bad_alloc&) {
					calls = nth;
				}
			}
			last_calls = calls;
			REQUIRE(sfs::is_empty(t.dir));
			{
				auto again = fs::temp_file::create("sweep", content);
				REQUIRE(again.has_value());
				CHECK(read_text(fs::to_path(again.value().path())) == content);
			}
			REQUIRE(sfs::is_empty(t.dir));
#ifndef _WIN32
			REQUIRE(open_descriptors() == open_before);
#endif
			if (calls < nth) {
				sweep_line("temp file sweep end", nth, calls);
				CHECK(nth > 1);
				CHECK(success == !failing);
				break;
			}
		}
	};
	sweep(false);
#ifndef _WIN32
	sweep(true);
#endif
}

TEST_CASE("a moved temp_file deletes its file one time") {
	temp_folder t("doctest_filesystem_temp_file_move.tmp");
	const temp_dir_variable variable(t.dir);
	auto first = fs::temp_file::create("first", "1");
	auto second = fs::temp_file::create("second", "2");
	REQUIRE(first.has_value());
	REQUIRE(second.has_value());
	const fs::path one = fs::to_path(first.value().path());
	const fs::path two = fs::to_path(second.value().path());
	{
		fs::temp_file owner(std::move(first).value());
		CHECK(fs::to_path(owner.path()) == one);
		owner = std::move(second).value();
		CHECK(fs::to_path(owner.path()) == two);
		CHECK_FALSE(fs::exists(one));
		CHECK(fs::exists(two));
	}
	CHECK(sfs::is_empty(t.dir));
}
}
#endif

TEST_SUITE("fs::canonical") {
TEST_CASE("each name of one file gives one canonical path") {
	temp_folder t("doctest_filesystem_canonical.tmp");
	std::error_code ec;
	REQUIRE(sfs::create_directory(t.dir / "sub", ec));
	REQUIRE(fs::write(t.file("a.tgf"), "start => 'a'.\n").has_value());
	auto direct = fs::canonical(t.file("a.tgf"));
	REQUIRE(direct.has_value());
	CHECK(sfs::path(direct.value()).is_absolute());
	for (const char* name : { "./a.tgf", "sub/../a.tgf", "sub/./../a.tgf" }) {
		CAPTURE(name);
		auto other = fs::canonical(t.file(name));
		REQUIRE(other.has_value());
		CHECK(other.value() == direct.value());
	}
	auto relative = fs::canonical(
		fs::to_path("doctest_filesystem_canonical.tmp/sub/../a.tgf"));
	REQUIRE(relative.has_value());
	CHECK(relative.value() == direct.value());
#ifndef _WIN32
	sfs::create_symlink(t.dir / "a.tgf", t.dir / "link.tgf", ec);
	REQUIRE_FALSE(ec);
	sfs::create_directory_symlink(t.dir / "sub", t.dir / "sublink", ec);
	REQUIRE_FALSE(ec);
	for (const char* name : { "link.tgf", "sublink/../a.tgf" }) {
		CAPTURE(name);
		auto alias = fs::canonical(t.file(name));
		REQUIRE(alias.has_value());
		CHECK(alias.value() == direct.value());
	}
#endif
}

TEST_CASE("a missing file keeps its name with no . or ..") {
	temp_folder t("doctest_filesystem_canonical_missing.tmp");
	auto a = fs::canonical(t.file("missing.tgf"));
	auto b = fs::canonical(t.file("x/../missing.tgf"));
	REQUIRE(a.has_value());
	REQUIRE(b.has_value());
	CHECK(a.value() == b.value());
	CHECK(sfs::path(a.value()).is_absolute());
	CHECK(sfs::path(a.value()).filename() == "missing.tgf");
}

TEST_CASE("beside and lexically_normal read only the text") {
	const fs::path main = fs::to_path("a/b/main.tgf");
	CHECK(fs::beside(main, fs::to_path("../lib.tgf"))
		== (sfs::path("a/b") / "../lib.tgf").native());
	CHECK(fs::lexically_normal(fs::beside(main, fs::to_path("../lib.tgf")))
		== sfs::path("a/lib.tgf").make_preferred().native());
	CHECK(fs::beside(fs::path{}, fs::to_path("x.tgf"))
		== fs::to_path("x.tgf"));
#ifndef _WIN32
	CHECK(fs::beside(main, "/c/x.tgf") == "/c/x.tgf");
#endif
}
}

TEST_SUITE("fs::expand_home") {
TEST_CASE("~ and ~/ take the home folder") {
	auto home = fs::expand_home("~");
	REQUIRE(home.has_value());
	CHECK_FALSE(home.value().empty());
	CHECK(home.value().front() != '~');
	auto sub = fs::expand_home("~/x");
	REQUIRE(sub.has_value());
	CHECK(sub.value() == home.value() + "/x");
}

TEST_CASE("a path without a leading ~ stays as it is") {
	for (const char* p : { "", "/a/b", "a/~/b", "x~" }) {
		CAPTURE(p);
		auto r = fs::expand_home(p);
		REQUIRE(r.has_value());
		CHECK(r.value() == p);
	}
}

TEST_CASE("~<user> is an invalid_argument that names the path") {
	auto r = fs::expand_home("~u/x");
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_code()
		== diagnostics::code::invalid_argument);
	std::ostringstream os;
	r.report().print(os, term::colors(false));
	CHECK(os.str().find("~u/x") != std::string::npos);
}

#ifndef _WIN32
TEST_CASE("an unset or empty HOME is a runtime_error that names it") {
	const char* old = std::getenv("HOME");
	const std::string saved = old ? old : "";
	for (const bool empty : { false, true }) {
		CAPTURE(empty);
		REQUIRE((empty ? ::setenv("HOME", "", 1) : ::unsetenv("HOME")) == 0);
		auto r = fs::expand_home("~");
		if (old) ::setenv("HOME", saved.c_str(), 1);
		else ::unsetenv("HOME");
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code()
			== diagnostics::code::runtime_error);
		std::ostringstream os;
		r.report().print(os, term::colors(false));
		CHECK(os.str().find("HOME") != std::string::npos);
	}
}
#else
TEST_CASE("a USERPROFILE above ASCII gives a UTF-8 path") {
	std::vector<wchar_t> old(32768);
	const DWORD n = ::GetEnvironmentVariableW(L"USERPROFILE", old.data(),
		static_cast<DWORD>(old.size()));
	REQUIRE(::SetEnvironmentVariableW(L"USERPROFILE", L"C:\\Jos\u00e9"));
	auto r = fs::expand_home("~");
	::SetEnvironmentVariableW(L"USERPROFILE", n ? old.data() : nullptr);
	REQUIRE(r.has_value());
	CHECK(r.value() == "C:\\Jos\xc3\xa9");
}
#endif
}

TEST_SUITE("fs::open and fs::create") {
TEST_CASE("an open file closes in a child program") {
	temp_folder t("doctest_filesystem_cloexec.tmp");
	const fs::path p = t.file("data.bin");
	auto created = fs::create(p, fs::MMAP_WRITE);
	REQUIRE(created.has_value());
#ifdef _WIN32
	DWORD flags = 0;
	REQUIRE(::GetHandleInformation(created.value(), &flags));
	CHECK((flags & HANDLE_FLAG_INHERIT) == 0);
// Emscripten runs no child program, and its F_GETFD gives 0
#elif !defined(__EMSCRIPTEN__)
	CHECK((::fcntl(created.value(), F_GETFD) & FD_CLOEXEC) != 0);
#endif
	REQUIRE(fs::close(created.value()).has_value());
	auto opened = fs::open(p, fs::MMAP_READ);
	REQUIRE(opened.has_value());
#ifdef _WIN32
	REQUIRE(::GetHandleInformation(opened.value(), &flags));
	CHECK((flags & HANDLE_FLAG_INHERIT) == 0);
#elif !defined(__EMSCRIPTEN__)
	CHECK((::fcntl(opened.value(), F_GETFD) & FD_CLOEXEC) != 0);
#endif
	REQUIRE(fs::close(opened.value()).has_value());
}
}

TEST_SUITE("fs::read and fs::open_stream") {

TEST_CASE("read gives back each byte that write wrote") {
	temp_folder t("fs_read_bytes");
	const fs::path p = t.file("data.bin");
	// more than one read buffer, with a NUL and a byte 0xFF
	std::string content(3 * (1 << 16) + 5, 'a');
	content[7] = '\0';
	content[(1 << 16) + 1] = '\xFF';
	REQUIRE(fs::write(p, content).has_value());
	CHECK(read_text(p) == content);
}

TEST_CASE("read of an empty file gives an empty text") {
	temp_folder t("fs_read_empty");
	const fs::path p = t.file("empty.txt");
	REQUIRE(fs::write(p, "").has_value());
	CHECK(read_text(p).empty());
}

TEST_CASE("read of a missing file is an io_error") {
	temp_folder t("fs_read_missing");
	auto r = fs::read(t.file("missing.txt"));
	CHECK_FALSE(r.has_value());
	CHECK(has_io_error(r.report()));
}

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
TEST_CASE("no failed allocation of read leaves a descriptor"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	temp_folder t("fs_read_new_fails");
	const std::string content(200000, 'a');
	// a folder opens as a stream, but each read from it fails
	for (const bool failing : { false, true }) {
		CAPTURE(failing);
		const fs::path p = t.file(failing ? "folder" : "data.bin");
		if (failing) REQUIRE(sfs::create_directory(p));
		else REQUIRE(fs::write(p, content).has_value());
		const std::size_t open_before = open_descriptors();
		std::size_t last_calls = 0;
		for (std::size_t nth = 1; ; ++nth) {
			CAPTURE(nth);
			if (nth > sweep_bound)
				FAIL(sweep_stop("read sweep", nth, last_calls));
			std::size_t calls = 0;
			bool success = false;
			try {
				allocation_scope allocations(nth);
				auto r = fs::read(p);
				calls = new_calls;
				success = r.has_value();
			} catch (const std::bad_alloc&) {
				calls = nth;
			}
			last_calls = calls;
			REQUIRE(open_descriptors() == open_before);
			if (calls < nth) {
				sweep_line("read sweep end", nth, calls);
				CHECK(nth > 1);
				CHECK(success == !failing);
				break;
			}
		}
		if (!failing) CHECK(read_text(p) == content);
	}
}
#endif

TEST_CASE("open_stream opens a file in the given mode") {
	temp_folder t("fs_open_stream");
	const fs::path p = t.file("text.txt");
	std::FILE* w = fs::open_stream(p, "wb");
	REQUIRE(w != nullptr);
	CHECK(std::fputs("one line\n", w) >= 0);
	CHECK(std::fclose(w) == 0);
	CHECK(read_text(p) == "one line\n");
	CHECK(fs::open_stream(t.file("no_folder/x.txt"), "rb") == nullptr);
}

} // TEST_SUITE

TEST_SUITE("fs errors name the system error number") {

// The printed report of @p rep, with no colour.
std::string printed(const diagnostics::report& rep) {
	std::ostringstream os;
	rep.print(os);
	return os.str();
}

TEST_CASE("size and unlink of a missing file give errno, not an exit code") {
	temp_folder t("fs_errno_missing");
	const fs::path p = t.file("missing.txt");
	auto sz = fs::size(p);
	REQUIRE_FALSE(sz.has_value());
	CHECK(printed(sz.report()).find("errno=") != std::string::npos);
	CHECK(printed(sz.report()).find("exit code=") == std::string::npos);
	auto rm = fs::unlink(p);
	REQUIRE_FALSE(rm.has_value());
	CHECK(printed(rm.report()).find("errno=") != std::string::npos);
	CHECK(printed(rm.report()).find("exit code=") == std::string::npos);
}

TEST_CASE("read of a missing file and write into a missing folder give ENOENT") {
	using label = idni::parser_strings::label;
	temp_folder t("fs_errno_read_write");
	auto rd = fs::read(t.file("missing.txt"));
	REQUIRE_FALSE(rd.has_value());
	CHECK(rd.report().error_attr(label::error_number) == ENOENT);
	auto wr = fs::write(t.file("no_folder/x.txt"), "x");
	REQUIRE_FALSE(wr.has_value());
	CHECK(wr.report().error_attr(label::error_number) == ENOENT);
}

TEST_CASE("open of a missing file gives errno, not an exit code") {
	temp_folder t("fs_errno_open");
	auto f = fs::open(t.file("missing.bin"), fs::MMAP_READ);
	REQUIRE_FALSE(f.has_value());
	CHECK(printed(f.report()).find("errno=") != std::string::npos);
	CHECK(printed(f.report()).find("exit code=") == std::string::npos);
}

TEST_CASE("is_directory takes a folder, not a file or a missing path") {
	temp_folder t("fs_is_directory");
	REQUIRE(fs::write(t.file("plain"), "x").has_value());
	CHECK(fs::is_directory(fs::to_path(t.dir.string())));
	CHECK_FALSE(fs::is_directory(t.file("plain")));
	CHECK_FALSE(fs::is_directory(t.file("missing")));
}

} // TEST_SUITE

TEST_SUITE("fs::file_lock") {

using diagnostics::code;

#ifdef __EMSCRIPTEN__
TEST_CASE("wasm gives unsupported_operation") {
	temp_folder t("doctest_filesystem_lock_wasm.tmp");
	auto r = fs::file_lock::try_lock(t.file("app.lock"));
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::unsupported_operation);
}
#else

// The child copy of this binary locks the path in this variable.
constexpr const char* lock_child_variable = "IDNI_FS_LOCK_CHILD";

std::string self_executable() {
#if defined(_WIN32)
	std::wstring buf(512, L'\0');
	for (;;) {
		const DWORD n = ::GetModuleFileNameW(nullptr, buf.data(),
			static_cast<DWORD>(buf.size()));
		if (n == 0) return {};
		if (n < buf.size()) return fs::to_utf8(buf.substr(0, n));
		buf.resize(buf.size() * 2);
	}
#elif defined(__APPLE__)
	uint32_t n = 0;
	::_NSGetExecutablePath(nullptr, &n);
	std::string buf(n, '\0');
	if (::_NSGetExecutablePath(buf.data(), &n) != 0) return {};
	return std::string(buf.c_str());
#else
	std::error_code ec;
	return sfs::read_symlink("/proc/self/exe", ec).string();
#endif
}

void set_lock_child_path(const fs::path* p) {
#ifdef _WIN32
	const std::wstring name = fs::to_path(lock_child_variable);
	::SetEnvironmentVariableW(name.c_str(), p ? p->c_str() : nullptr);
#else
	if (p) ::setenv(lock_child_variable, p->c_str(), 1);
	else ::unsetenv(lock_child_variable);
#endif
}

// Runs only in the child of the case below. It holds the lock until a
// line comes on its input.
TEST_CASE("lock child") {
	auto v = env_value(lock_child_variable);
	if (!v.has_value() || !v.value()) return;
	auto r = fs::file_lock::try_lock(fs::to_path(*v.value()));
	std::cout << (r.has_value() ? "lock: held" : "lock: failed")
		<< std::endl;
	std::string line;
	std::getline(std::cin, line);
}

TEST_CASE("a second lock fails with locked until unlock") {
	temp_folder t("doctest_filesystem_lock_twice.tmp");
	const fs::path p = t.file("app.lock");
	auto first = fs::file_lock::try_lock(p);
	REQUIRE(first.has_value());
	fs::file_lock lock = std::move(first).value();
	CHECK(lock.locked());
	auto second = fs::file_lock::try_lock(p);
	REQUIRE_FALSE(second.has_value());
	CHECK(second.report().first_error_code() == code::locked);
	std::ostringstream os;
	second.report().print(os);
	CHECK(os.str().find("app.lock") != std::string::npos);
	CHECK(lock.unlock().has_value());
	CHECK_FALSE(lock.locked());
	CHECK(lock.unlock().has_value());
	CHECK(fs::exists(p));
	auto third = fs::file_lock::try_lock(p);
	CHECK(third.has_value());
}

TEST_CASE("a lock of a child process gives locked until the child exits") {
	temp_folder t("doctest_filesystem_lock_child.tmp");
	const fs::path p = t.file("app.lock");
	const std::string exe = self_executable();
	REQUIRE_FALSE(exe.empty());
	tgf_serve_test::child_process child;
	set_lock_child_path(&p);
	const bool started = child.start(exe,
		{ "--test-case=lock child", "--no-intro", "--no-version" });
	set_lock_child_path(nullptr);
	REQUIRE(started);
	std::string line;
	while (child.read_stdout_line(line, 30000)
			&& line.rfind("lock: ", 0) != 0) {}
	REQUIRE(line == "lock: held");
	auto held = fs::file_lock::try_lock(p);
	REQUIRE_FALSE(held.has_value());
	CHECK(held.report().first_error_code() == code::locked);
	REQUIRE(child.write_stdin("release"));
	// The output ends when the child exits.
	while (child.read_stdout_line(line, 30000)) {}
	child.stop();
	auto after = fs::file_lock::try_lock(p);
	CHECK(after.has_value());
}

TEST_CASE("a symbolic link at the path is an error and its target stays absent") {
	temp_folder t("doctest_filesystem_lock_link.tmp");
	const fs::path target = t.file("target.lock");
	const fs::path p = t.file("app.lock");
#ifdef _WIN32
#ifndef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 0x2
#endif
	if (!::CreateSymbolicLinkW(p.c_str(), target.c_str(),
			SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) {
		MESSAGE("no privilege to create a symbolic link");
		return;
	}
#else
	REQUIRE(::symlink(target.c_str(), p.c_str()) == 0);
#endif
	auto r = fs::file_lock::try_lock(p);
	REQUIRE_FALSE(r.has_value());
	CHECK(has_io_error(r.report()));
	CHECK_FALSE(fs::exists(target));
}

TEST_CASE("a folder at the path is an error and the folder stays") {
	temp_folder t("doctest_filesystem_lock_folder.tmp");
	const fs::path p = t.file("app.lock");
	std::error_code ec;
	REQUIRE(sfs::create_directory(sfs::path(p), ec));
	auto r = fs::file_lock::try_lock(p);
	REQUIRE_FALSE(r.has_value());
	CHECK(has_io_error(r.report()));
	CHECK(sfs::is_directory(sfs::path(p), ec));
}

TEST_CASE("a move keeps the lock and the moved-from lock holds nothing") {
	temp_folder t("doctest_filesystem_lock_move.tmp");
	const fs::path p = t.file("app.lock");
	auto r = fs::file_lock::try_lock(p);
	REQUIRE(r.has_value());
	fs::file_lock a = std::move(r).value();
	fs::file_lock b = std::move(a);
	CHECK_FALSE(a.locked());
	CHECK(b.locked());
	fs::file_lock c;
	c = std::move(b);
	CHECK_FALSE(b.locked());
	CHECK(c.locked());
	CHECK(fs::file_lock::try_lock(p).report().first_error_code()
		== code::locked);
	CHECK(c.unlock().has_value());
	CHECK(fs::file_lock::try_lock(p).has_value());
}

TEST_CASE("a failed allocation of try_lock keeps no lock"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	temp_folder t("doctest_filesystem_lock_new.tmp");
	// longer than the small buffer of a string
	const fs::path p = t.file(std::string(80, 'l') + ".lock");
	std::size_t last_calls = 0;
	for (std::size_t nth = 1; ; ++nth) {
		CAPTURE(nth);
		if (nth > sweep_bound) FAIL(sweep_stop("try_lock sweep", nth, last_calls));
		std::size_t calls = 0;
		try {
			allocation_scope allocations(nth);
			auto r = fs::file_lock::try_lock(p);
			calls = new_calls;
		} catch (const std::bad_alloc&) {
			calls = nth;
		}
		last_calls = calls;
		REQUIRE(fs::file_lock::try_lock(p).has_value());
		if (calls < nth) {
			sweep_line("try_lock sweep end", nth, calls);
			CHECK(nth > 1);
			break;
		}
	}
}

TEST_CASE("the release of a lock allocates nothing"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	temp_folder t("doctest_filesystem_lock_release.tmp");
	const fs::path p = t.file("app.lock");
	const fs::path q = t.file("other.lock");
	std::size_t calls = 0;
	{
		auto r = fs::file_lock::try_lock(p);
		REQUIRE(r.has_value());
		auto s = fs::file_lock::try_lock(q);
		REQUIRE(s.has_value());
		fs::file_lock a = std::move(r).value();
		fs::file_lock b = std::move(s).value();
		allocation_scope allocations(0);
		a = std::move(b);
		calls = new_calls;
	}
	CHECK(calls == 0);
	CHECK(fs::file_lock::try_lock(p).has_value());
	CHECK(fs::file_lock::try_lock(q).has_value());
}

#ifndef _WIN32
// Windows has no FIFO in a folder.
TEST_CASE("a FIFO at the path is an error and the FIFO stays") {
	temp_folder t("doctest_filesystem_lock_fifo.tmp");
	const fs::path p = t.file("app.lock");
	REQUIRE(::mkfifo(p.c_str(), 0600) == 0);
	auto r = fs::file_lock::try_lock(p);
	REQUIRE_FALSE(r.has_value());
	CHECK(has_io_error(r.report()));
	struct stat st{};
	REQUIRE(::lstat(p.c_str(), &st) == 0);
	CHECK(S_ISFIFO(st.st_mode));
}

TEST_CASE("a new lock file gets mode 0600") {
	temp_folder t("doctest_filesystem_lock_mode.tmp");
	const fs::path p = t.file("app.lock");
	auto r = fs::file_lock::try_lock(p);
	REQUIRE(r.has_value());
	CHECK(mode_of(p) == 0600);
}
#endif

#endif // __EMSCRIPTEN__

} // TEST_SUITE
