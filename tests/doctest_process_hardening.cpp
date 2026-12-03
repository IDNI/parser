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
#include <iterator>
#include <sstream>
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
#ifdef _WIN32
struct named_right { DWORD right; const char* name; };
constexpr named_right denied_rights[] = {
	{ PROCESS_VM_READ, "PROCESS_VM_READ" },
	{ PROCESS_VM_WRITE, "PROCESS_VM_WRITE" },
	{ PROCESS_VM_OPERATION, "PROCESS_VM_OPERATION" },
	{ PROCESS_CREATE_THREAD, "PROCESS_CREATE_THREAD" },
	{ PROCESS_CREATE_PROCESS, "PROCESS_CREATE_PROCESS" },
	{ PROCESS_DUP_HANDLE, "PROCESS_DUP_HANDLE" },
	{ PROCESS_SUSPEND_RESUME, "PROCESS_SUSPEND_RESUME" },
	{ PROCESS_SET_INFORMATION, "PROCESS_SET_INFORMATION" },
	{ WRITE_OWNER, "WRITE_OWNER" },
	{ WRITE_DAC, "WRITE_DAC" } };

// The exit code of the child has one bit for each failed check, so the
// parent can name each check that fails on a machine it cannot see.
constexpr int no_value_bit = 1, core_dumps_on_bit = 2, reads_open_bit = 4,
	first_right_bit = 8,
	privileges_on_bit = first_right_bit << std::size(denied_rights);

// The enabled privileges of this process, or false when the token is unread.
bool enabled_privileges(std::vector<LUID>& out) {
	HANDLE token = nullptr;
	if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token))
		return false;
	DWORD size = 0;
	::GetTokenInformation(token, TokenPrivileges, nullptr, 0, &size);
	std::vector<BYTE> buf(size);
	const bool ok = size != 0 && ::GetTokenInformation(token,
		TokenPrivileges, buf.data(), size, &size);
	::CloseHandle(token);
	if (!ok) return false;
	const auto* p = reinterpret_cast<const TOKEN_PRIVILEGES*>(buf.data());
	for (DWORD i = 0; i < p->PrivilegeCount; ++i)
		if (p->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED)
			out.push_back(p->Privileges[i].Luid);
	return true;
}

// The child gets a copy of this token, so these names are the state there.
std::string enabled_privilege_names() {
	std::vector<LUID> on;
	if (!enabled_privileges(on)) return " unknown";
	std::string names;
	for (LUID l : on) {
		wchar_t name[64];
		DWORD n = 64;
		names += ' ';
		if (!::LookupPrivilegeNameW(nullptr, &l, name, &n)) names += '?';
		else for (DWORD i = 0; i < n; ++i) names += static_cast<char>(name[i]);
	}
	return names.empty() ? " none" : names;
}

bool disable_all_privileges() {
	HANDLE token = nullptr;
	if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES,
			&token))
		return false;
	const bool adjusted = ::AdjustTokenPrivileges(token, TRUE, nullptr, 0,
		nullptr, nullptr);
	const DWORD error = ::GetLastError();
	::CloseHandle(token);
	std::vector<LUID> on;
	return adjusted && error == ERROR_SUCCESS && enabled_privileges(on)
		&& on.empty();
}

int failed_check_bits() {
	auto r = harden_process();
	if (!r.has_value()) return no_value_bit;
	int bits = 0;
	if (!r.value().core_dumps_off) bits |= core_dumps_on_bit;
	if (!r.value().memory_reads_blocked) bits |= reads_open_bit;
	// An enabled privilege can skip the access list, for example the debug
	// privilege. The call before runs with the token of the program.
	if (!disable_all_privileges()) bits |= privileges_on_bit;
	const DWORD pid = ::GetCurrentProcessId();
	for (size_t i = 0; i < std::size(denied_rights); ++i) {
		HANDLE h = ::OpenProcess(denied_rights[i].right, FALSE, pid);
		if (h != nullptr) {
			::CloseHandle(h);
			bits |= first_right_bit << i;
		}
	}
	return bits;
}

std::string failed_checks_text(int code) {
	std::ostringstream s;
	s << "enabled privileges of the parent:" << enabled_privilege_names()
		<< ", exit code of the child " << code;
	if (code < 0 || code >= (privileges_on_bit << 1))
		return s.str() + ", the child ran no check";
	if (code & no_value_bit) return s.str() + ", no hardening result";
	s << ", the child turned all privileges off before the rights: "
		<< ((code & privileges_on_bit) ? "no" : "yes");
	s << ", core_dumps_off " << ((code & core_dumps_on_bit) ? "no" : "yes")
		<< ", memory_reads_blocked "
		<< ((code & reads_open_bit) ? "no" : "yes") << ", rights that open:";
	bool any = false;
	for (size_t i = 0; i < std::size(denied_rights); ++i)
		if (code & (first_right_bit << i))
			s << ' ' << denied_rights[i].name, any = true;
	if (!any) s << " none";
	return s.str();
}
#else
bool core_dumps_and_reads_off() {
	auto r = harden_process();
	if (!r.has_value() || !r.value().core_dumps_off) return false;
	rlimit core{};
	if (::getrlimit(RLIMIT_CORE, &core) != 0
			|| core.rlim_cur != 0 || core.rlim_max != 0)
		return false;
#if defined(__linux__)
	if (!r.value().memory_reads_blocked) return false;
	if (::prctl(PR_GET_DUMPABLE, 0, 0, 0, 0) != 0) return false;
#endif
	return true;
}
#endif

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
#ifdef _WIN32
	const int code = exit_code_of_child(L"core_dumps_and_reads_off");
	CHECK_MESSAGE(code == 0, failed_checks_text(code));
#else
	CHECK(HARDENING_CHILD(core_dumps_and_reads_off) == 0);
#endif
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
	if (name == L"core_dumps_and_reads_off")
		::ExitProcess(static_cast<UINT>(failed_check_bits()));
	bool ok = false;
	if (name == L"one_warning_per_false_field")
		ok = one_warning_per_false_field();
	::ExitProcess(ok ? 0 : 1);
}
#endif

}
