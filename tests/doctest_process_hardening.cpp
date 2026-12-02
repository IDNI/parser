// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/process_hardening.h"

#include <cstddef>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <vector>
#else
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif
#endif

using namespace idni;

namespace {

size_t warning_count(const diagnostics::report& rep) {
	size_t n = 0;
	for (const auto& node : rep.nodes())
		if (diagnostics::is_warning(node.tag)) ++n;
	return n;
}

size_t false_fields(const hardening_result& h) {
	return static_cast<size_t>(!h.core_dumps_off + !h.memory_reads_blocked
		+ !h.dontdump_supported + !h.page_lock_supported);
}

#if !defined(__EMSCRIPTEN__)
bool core_dumps_and_reads_off() {
	auto r = harden_process();
	if (!r.has_value() || !r.value().core_dumps_off) return false;
#ifdef _WIN32
	if (!r.value().memory_reads_blocked) return false;
	// Without the debug privilege, the access list refuses this process too.
	const DWORD pid = ::GetCurrentProcessId();
	for (DWORD right : { DWORD{ PROCESS_VM_READ }, DWORD{ PROCESS_VM_WRITE },
			DWORD{ PROCESS_VM_OPERATION }, DWORD{ PROCESS_CREATE_THREAD },
			DWORD{ PROCESS_CREATE_PROCESS }, DWORD{ PROCESS_DUP_HANDLE },
			DWORD{ PROCESS_SUSPEND_RESUME },
			DWORD{ PROCESS_SET_INFORMATION }, DWORD{ WRITE_OWNER },
			DWORD{ WRITE_DAC } }) {
		HANDLE h = ::OpenProcess(right, FALSE, pid);
		if (h != nullptr) { ::CloseHandle(h); return false; }
	}
#else
	rlimit core{};
	if (::getrlimit(RLIMIT_CORE, &core) != 0
			|| core.rlim_cur != 0 || core.rlim_max != 0)
		return false;
#if defined(__linux__)
	if (!r.value().memory_reads_blocked) return false;
	if (::prctl(PR_GET_DUMPABLE, 0, 0, 0, 0) != 0) return false;
#endif
#endif
	return true;
}

bool one_warning_per_false_field() {
	auto r = harden_process();
	if (!r.has_value()) return false;
	const size_t more = warning_count(r.report()) - false_fields(r.value());
#ifdef __APPLE__
	// A traced process gets a warning for PT_DENY_ATTACH, with no field.
	return more <= 1;
#else
	return more == 0;
#endif
}

#ifdef _WIN32
// The child copy of this binary runs the case "child" with the name of
// its check in this variable.
constexpr const wchar_t* child_check_variable = L"IDNI_HARDENING_CHILD";

// The call changes the whole process, so a child makes it and the test
// binary itself keeps its rights. The child exits with 0 when @p check holds.
int exit_code_of_child(const wchar_t* check) {
	std::vector<wchar_t> exe(MAX_PATH);
	for (;;) {
		const DWORD n = ::GetModuleFileNameW(nullptr, exe.data(),
			static_cast<DWORD>(exe.size()));
		if (n == 0) return -1;
		if (n < exe.size()) break;
		exe.resize(exe.size() * 2);
	}
	std::wstring cmd = L"\"" + std::wstring(exe.data())
		+ L"\" --test-case=child --no-intro --no-version";
	if (!::SetEnvironmentVariableW(child_check_variable, check)) return -1;
	STARTUPINFOW si{};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi{};
	const BOOL started = ::CreateProcessW(nullptr, cmd.data(), nullptr,
		nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
	::SetEnvironmentVariableW(child_check_variable, nullptr);
	if (!started) return -1;
	::WaitForSingleObject(pi.hProcess, INFINITE);
	DWORD code = 1;
	const BOOL got = ::GetExitCodeProcess(pi.hProcess, &code);
	::CloseHandle(pi.hThread);
	::CloseHandle(pi.hProcess);
	return got ? static_cast<int>(code) : -1;
}
#else
// The call changes the whole process, so a child makes it and the test
// binary itself stays dumpable. The child exits with 0 when @p check holds.
template <typename F>
int exit_code_of_child(F check) {
	const pid_t pid = ::fork();
	if (pid == 0) ::_exit(check() ? 0 : 1);
	if (pid < 0) return -1;
	int status = 0;
	if (::waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return -1;
	return WEXITSTATUS(status);
}
#endif

#ifdef _WIN32
#define HARDENING_WIDE(text) L ## text
#define HARDENING_CHILD(name) exit_code_of_child(HARDENING_WIDE(#name))
#else
#define HARDENING_CHILD(name) exit_code_of_child(name)
#endif
#endif

} // namespace

TEST_SUITE("harden_process") {

#ifdef __EMSCRIPTEN__
TEST_CASE("wasm locks no pages and blocks no memory reads") {
	auto r = harden_process();
	REQUIRE(r.has_value());
	CHECK_FALSE(r.value().core_dumps_off);
	CHECK_FALSE(r.value().memory_reads_blocked);
	CHECK_FALSE(r.value().page_lock_supported);
	CHECK_FALSE(r.value().dontdump_supported);
}
#else
TEST_CASE("core dumps and memory reads are off") {
	CHECK(HARDENING_CHILD(core_dumps_and_reads_off) == 0);
}
#endif

TEST_CASE("one warning for each false field") {
#ifdef __EMSCRIPTEN__
	auto r = harden_process();
	REQUIRE(r.has_value());
	CHECK(warning_count(r.report()) == false_fields(r.value()));
#else
	CHECK(HARDENING_CHILD(one_warning_per_false_field) == 0);
#endif
}

#ifdef _WIN32
// Runs only in the child that exit_code_of_child starts.
TEST_CASE("child") {
	wchar_t check[64] = {};
	if (!::GetEnvironmentVariableW(child_check_variable, check, 64)) return;
	const std::wstring name = check;
	bool ok = false;
	if (name == L"core_dumps_and_reads_off") ok = core_dumps_and_reads_off();
	else if (name == L"one_warning_per_false_field")
		ok = one_warning_per_false_field();
	::ExitProcess(ok ? 0 : 1);
}
#endif

}
