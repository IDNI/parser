// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__LINE_SUPPORT_H__
#define __IDNI__PARSER__NET__LINE_SUPPORT_H__

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "utility/diagnostics.h"
#include "utility/filesystem.h"
#include "utility/os_random.h"
#include "format/json/json.h"

namespace idni {

/// The log lines, the session id and the session log file of the line
/// server, for a program that keeps the session logs itself.
namespace line_log {

/// UTC ISO 8601 with milliseconds, for example "2026-09-27T10:15:03.123Z".
std::string timestamp();

/// The local start time in a file name, for example "20260927-101503".
std::string start_time();

/// The log entry {"t","dir","line"} of a line in or out.
tref text(const char* dir, const std::string& line);

/// The members {"t","dir":"event","event"} of an event entry. The caller
/// appends its own members and builds the object.
trefs event_base(std::string_view event);

/// The event entry @p event of the session @p session.
tref session_event(std::string_view event, const std::string& session);

/// Append one JSON line and flush it. False when the write fails.
bool append(fs::file_ostream& os, tref entry);

/// Open the log of the session @p session in @p dir, readable by the
/// owner only. The name starts with the start time.
diagnostics::result<fs::file_ostream> open_session(const std::string& dir,
	const std::string& session);

} // namespace line_log

/// @p n random bytes from @p source as 2 * @p n lowercase hex characters.
/// An empty source takes os_random_bytes.
diagnostics::result<std::string> random_hex(size_t n,
	const random_source& source = {});

/// 128 random bits from @p source as 32 lowercase hex characters. An empty
/// source takes os_random_bytes.
diagnostics::result<std::string> new_session_id(
	const random_source& source = {});

#ifndef _WIN32
/// The user id of the peer process of the Unix domain socket @p fd. None
/// when the system gives no peer user.
std::optional<uint64_t> peer_user(int fd);
#endif

#ifdef _WIN32
/// The TOKEN_USER of the token of @p process, a HANDLE with at least
/// PROCESS_QUERY_LIMITED_INFORMATION access. Empty when a read fails.
std::vector<unsigned char> process_token_user(void* process);

/// The PSID in a TOKEN_USER of process_token_user, null when @p user is
/// empty. The SID lives as long as @p user.
void* token_user_sid(const std::vector<unsigned char>& user) noexcept;

/// False on a null user or unreadable owner, with read_failed set true.
bool object_owner_is(void* handle, void* user,
	bool* read_failed = nullptr) noexcept;

/// The security descriptor "O:<user SID>D:(A;;GA;;;<user SID>)": the user
/// of the process is the owner, with full access, and no one else has access.
struct user_only_security {
	user_only_security();
	~user_only_security();
	user_only_security(const user_only_security&) = delete;
	user_only_security& operator=(const user_only_security&) = delete;
	/// A PSECURITY_DESCRIPTOR, null when the build of it failed.
	void* descriptor() const noexcept { return sd; }
private:
	void* sd = nullptr;
};
#endif

} // namespace idni

#endif // __IDNI__PARSER__NET__LINE_SUPPORT_H__
