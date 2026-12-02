// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__PROCESS_HARDENING_TMPL_H__
#define __IDNI__PARSER__UTILITY__PROCESS_HARDENING_TMPL_H__

#include "process_hardening.h"
#include "../parser_strings.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <werapi.h>
#if defined(_MSC_VER)
#pragma comment(lib, "advapi32.lib")
#endif
#else
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/prctl.h>
#elif defined(__APPLE__)
#include <sys/types.h>
#include <sys/ptrace.h>
#include <sys/sysctl.h>
#endif
#endif

namespace idni {

// One definition for every translation unit, so no unnamed namespace.
namespace hardening_detail {

#ifdef _WIN32
// The rights that read, clone, debug or change a process or its access
// list. SYNCHRONIZE, the query rights and the end of the process stay.
// SUSPEND_RESUME lets a debugger attach, SET_INFORMATION the error mode.
inline constexpr DWORD denied_process_rights = PROCESS_VM_READ
	| PROCESS_VM_WRITE | PROCESS_VM_OPERATION | PROCESS_CREATE_THREAD
	| PROCESS_CREATE_PROCESS | PROCESS_DUP_HANDLE | PROCESS_SUSPEND_RESUME
	| PROCESS_SET_INFORMATION | WRITE_DAC | WRITE_OWNER;

inline bool deny_memory_access_on_process() {
	PACL old_dacl = nullptr;
	PSECURITY_DESCRIPTOR sd = nullptr;
	if (::GetSecurityInfo(::GetCurrentProcess(), SE_KERNEL_OBJECT,
			DACL_SECURITY_INFORMATION, nullptr, nullptr, &old_dacl,
			nullptr, &sd) != ERROR_SUCCESS)
		return false;
	SID_IDENTIFIER_AUTHORITY world = SECURITY_WORLD_SID_AUTHORITY;
	SID_IDENTIFIER_AUTHORITY creator = SECURITY_CREATOR_SID_AUTHORITY;
	PSID everyone = nullptr, owner_rights = nullptr;
	bool ok = ::AllocateAndInitializeSid(&world, 1, SECURITY_WORLD_RID,
			0, 0, 0, 0, 0, 0, 0, &everyone)
		&& ::AllocateAndInitializeSid(&creator, 1,
			SECURITY_CREATOR_OWNER_RIGHTS_RID,
			0, 0, 0, 0, 0, 0, 0, &owner_rights);
	PACL new_dacl = nullptr;
	if (ok) {
		EXPLICIT_ACCESSW entries[2]{};
		entries[0].grfAccessPermissions = denied_process_rights;
		entries[0].grfAccessMode = DENY_ACCESS;
		entries[0].grfInheritance = NO_INHERITANCE;
		entries[0].Trustee.TrusteeForm = TRUSTEE_IS_SID;
		entries[0].Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
		entries[0].Trustee.ptstrName = static_cast<LPWSTR>(everyone);
		// An OWNER RIGHTS entry takes away the implicit WRITE_DAC of the
		// owner, so a process of the same user cannot undo the deny entry.
		entries[1].grfAccessPermissions = READ_CONTROL;
		entries[1].grfAccessMode = SET_ACCESS;
		entries[1].grfInheritance = NO_INHERITANCE;
		entries[1].Trustee.TrusteeForm = TRUSTEE_IS_SID;
		entries[1].Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
		entries[1].Trustee.ptstrName = static_cast<LPWSTR>(owner_rights);
		ok = ::SetEntriesInAclW(2, entries, old_dacl, &new_dacl)
			== ERROR_SUCCESS;
	}
	if (ok) ok = ::SetSecurityInfo(::GetCurrentProcess(), SE_KERNEL_OBJECT,
		DACL_SECURITY_INFORMATION, nullptr, nullptr, new_dacl, nullptr)
		== ERROR_SUCCESS;
	if (new_dacl) ::LocalFree(new_dacl);
	if (owner_rights) ::FreeSid(owner_rights);
	if (everyone) ::FreeSid(everyone);
	::LocalFree(sd);
	return ok;
}

// Windows Error Reporting runs only after the last exception filter, so
// a crash ends here with no dump.
inline LONG WINAPI end_without_report(EXCEPTION_POINTERS* e) {
	::TerminateProcess(::GetCurrentProcess(),
		e && e->ExceptionRecord ? e->ExceptionRecord->ExceptionCode : 1);
	return EXCEPTION_EXECUTE_HANDLER;
}

// A fail-fast crash skips the exception filter, so its report holds no heap.
inline bool turn_off_error_reports() {
	constexpr UINT no_boxes = SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX;
	// Both calls give the old value and no error, so a second call checks.
	::SetErrorMode(::GetErrorMode() | no_boxes);
	::SetUnhandledExceptionFilter(end_without_report);
	const bool set = (::GetErrorMode() & no_boxes) == no_boxes
		&& ::SetUnhandledExceptionFilter(end_without_report)
			== end_without_report;
	return ::WerSetFlags(WER_FAULT_REPORTING_FLAG_NOHEAP) == S_OK && set;
}
#endif

#if defined(__APPLE__)
// PT_DENY_ATTACH ends a process that a debugger traces already.
inline bool traced() {
	int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, ::getpid() };
	kinfo_proc info{};
	size_t size = sizeof(info);
	if (::sysctl(mib, 4, &info, &size, nullptr, 0) != 0) return true;
	return (info.kp_proc.p_flag & P_TRACED) != 0;
}
#endif

// One page of its own tells whether secret_bytes pages can be locked and
// kept out of a dump.
inline void probe_secret_pages(hardening_result& h) {
#ifdef _WIN32
	SYSTEM_INFO info;
	::GetSystemInfo(&info);
	void* p = ::VirtualAlloc(nullptr, info.dwPageSize,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!p) return;
	h.page_lock_supported = ::VirtualLock(p, info.dwPageSize) != 0;
	if (h.page_lock_supported) ::VirtualUnlock(p, info.dwPageSize);
	::VirtualFree(p, 0, MEM_RELEASE);
#else
	const long size = ::sysconf(_SC_PAGESIZE);
	const size_t page = size > 0 ? static_cast<size_t>(size) : 4096;
	void* p = ::mmap(nullptr, page, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) return;
#ifndef __EMSCRIPTEN__
	// wasm memory is one linear buffer, with no pages to lock or advise.
#ifdef MADV_DONTDUMP
	h.dontdump_supported = ::madvise(p, page, MADV_DONTDUMP) == 0;
#endif
	h.page_lock_supported = ::mlock(p, page) == 0;
	if (h.page_lock_supported) ::munlock(p, page);
#endif
	::munmap(p, page);
#endif
}

} // namespace hardening_detail

inline diagnostics::result<hardening_result> harden_process() {
	using messages = idni::parser_strings::messages;
	namespace d = hardening_detail;
	diagnostics::result<hardening_result> r;
	hardening_result h;
#ifdef _WIN32
	h.core_dumps_off = d::turn_off_error_reports();
	h.memory_reads_blocked = d::deny_memory_access_on_process();
#else
#ifndef __EMSCRIPTEN__
	// wasm has no core dump, so a limit that it takes is no guard.
	const rlimit no_core{ 0, 0 };
	h.core_dumps_off = ::setrlimit(RLIMIT_CORE, &no_core) == 0;
#endif
#if defined(__linux__)
	h.memory_reads_blocked = ::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) == 0;
	// A pipe in core_pattern ignores RLIMIT_CORE; only dumpable 0 stops it.
	h.core_dumps_off = h.core_dumps_off && h.memory_reads_blocked;
#elif defined(__APPLE__)
	// Stops a debugger attach only, so memory reads stay open.
	if (d::traced() || ::ptrace(PT_DENY_ATTACH, 0, nullptr, 0) != 0)
		r.warning(messages::debugger_attach_stays_open);
#endif
#endif
	d::probe_secret_pages(h);
	if (!h.core_dumps_off) r.warning(messages::core_dumps_stay_on);
	if (!h.memory_reads_blocked) r.warning(messages::memory_reads_stay_open);
	if (!h.dontdump_supported) r.warning(messages::dontdump_unsupported);
	if (!h.page_lock_supported) r.warning(messages::page_lock_unsupported);
	return r.with_value(h);
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__PROCESS_HARDENING_TMPL_H__
