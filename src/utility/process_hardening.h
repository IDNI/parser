// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__PROCESS_HARDENING_H__
#define __IDNI__PARSER__UTILITY__PROCESS_HARDENING_H__

#include "utility/diagnostics.h"

namespace idni {

/// What harden_process() did on this system. A false field means the
/// system refused it or has no such call, so a program can warn.
struct hardening_result {
	/// No core dump of this process: RLIMIT_CORE 0 on POSIX. On Windows,
	/// a crash ends the process before Windows Error Reporting runs, and
	/// a report holds no heap. No setting outside the process changes.
	bool core_dumps_off = false;
	/// Other processes of the same user cannot open the memory. Always
	/// false on macOS, because PT_DENY_ATTACH stops only a debugger attach.
	/// docs/secrets.md gives the steps of each system.
	bool memory_reads_blocked = false;
	/// The system takes MADV_DONTDUMP or an equal call, so secret_bytes
	/// pages stay out of a dump.
	bool dontdump_supported = false;
	/// mlock or VirtualLock works for secret_bytes pages.
	bool page_lock_supported = false;
};

/// Call once at program start, before the first secret. The report holds
/// a warning for each step that failed. On Windows the call also changes
/// the state of the whole program, see docs/secrets.md.
diagnostics::result<hardening_result> harden_process();

} // namespace idni

#include "process_hardening.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__PROCESS_HARDENING_H__
