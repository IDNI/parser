// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The process state that a file system test counts or changes. Include it
// after doctest.

#ifndef __IDNI__PARSER__TESTS__PROCESS_STATE_H__
#define __IDNI__PARSER__TESTS__PROCESS_STATE_H__

#ifndef __EMSCRIPTEN__

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace {

// The folder for temporary files of the process.
#ifdef _WIN32
struct temp_dir_variable {
	std::optional<std::wstring> old;
	explicit temp_dir_variable(const std::filesystem::path& dir) {
		std::vector<wchar_t> buf(32768);
		const DWORD n = ::GetEnvironmentVariableW(L"TMP", buf.data(),
			static_cast<DWORD>(buf.size()));
		if (n) old.emplace(buf.data(), n);
		REQUIRE(::SetEnvironmentVariableW(L"TMP", dir.c_str()));
	}
	~temp_dir_variable() {
		(void)::SetEnvironmentVariableW(L"TMP", old ? old->c_str() : nullptr);
	}
};
#else
struct temp_dir_variable {
	std::optional<std::string> old;
	explicit temp_dir_variable(const std::filesystem::path& dir) {
		if (const char* value = std::getenv("TMPDIR")) old = value;
		REQUIRE(::setenv("TMPDIR", dir.c_str(), 1) == 0);
	}
	~temp_dir_variable() {
		if (old) (void)::setenv("TMPDIR", old->c_str(), 1);
		else (void)::unsetenv("TMPDIR");
	}
};

// The file size limit of the process, so a longer write fails with EFBIG.
struct file_size_limit {
	struct rlimit old{};
	struct sigaction old_action{};
	explicit file_size_limit(rlim_t limit) {
		REQUIRE(::getrlimit(RLIMIT_FSIZE, &old) == 0);
		struct sigaction ignore{};
		ignore.sa_handler = SIG_IGN;
		REQUIRE(::sigaction(SIGXFSZ, &ignore, &old_action) == 0);
		struct rlimit next = old;
		next.rlim_cur = limit;
		REQUIRE(::setrlimit(RLIMIT_FSIZE, &next) == 0);
	}
	~file_size_limit() {
		(void)::setrlimit(RLIMIT_FSIZE, &old);
		(void)::sigaction(SIGXFSZ, &old_action, nullptr);
	}
};

[[maybe_unused]] std::size_t open_descriptors() {
	std::size_t n = 0;
	for (int fd = 0; fd != 1024; ++fd) n += ::fcntl(fd, F_GETFD) != -1;
	return n;
}
#endif

} // namespace

#endif // __EMSCRIPTEN__

#endif // __IDNI__PARSER__TESTS__PROCESS_STATE_H__
