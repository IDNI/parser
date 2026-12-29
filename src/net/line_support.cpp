// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#endif

#include "line_support.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include "utility/filesystem.h"
#include "utility/hex.h"
#include "utility/os_random.h"

namespace idni {

using jt = format::json::tree;

namespace line_log {

std::string timestamp() {
	using namespace std::chrono;
	auto now = system_clock::now();
	auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
	std::time_t secs = system_clock::to_time_t(now);
#ifdef _MSC_VER
	// the MSVC CRT marks gmtime unsafe and asks for gmtime_s
	std::tm tm_buf{};
	std::tm* tmv = gmtime_s(&tm_buf, &secs) == 0 ? &tm_buf : nullptr;
#else
	std::tm* tmv = std::gmtime(&secs);
#endif
	char buf[32] = {};
	if (tmv) std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S", tmv);
	char msbuf[8] = {};
	std::snprintf(msbuf, sizeof msbuf, ".%03dZ",
		static_cast<int>(ms.count()));
	return std::string(buf) + msbuf;
}

std::string start_time() {
	std::time_t now = std::time(nullptr);
#ifdef _MSC_VER
	// the MSVC CRT marks localtime unsafe and asks for localtime_s
	std::tm tm_buf{};
	std::tm* tmv = localtime_s(&tm_buf, &now) == 0 ? &tm_buf : nullptr;
#else
	std::tm* tmv = std::localtime(&now);
#endif
	char buf[32] = {};
	if (tmv) std::strftime(buf, sizeof buf, "%Y%m%d-%H%M%S", tmv);
	return buf;
}

tref text(const char* dir, const std::string& line) {
	return jt::build_object({
		jt::build_pair("t", jt::build_string(timestamp())),
		jt::build_pair("dir", jt::build_string(dir)),
		jt::build_pair("line", jt::build_string(line)) });
}

trefs event_base(std::string_view event) {
	return { jt::build_pair("t", jt::build_string(timestamp())),
		jt::build_pair("dir", jt::build_string("event")),
		jt::build_pair("event", jt::build_string(event)) };
}

tref session_event(std::string_view event, const std::string& session) {
	trefs ev = event_base(event);
	ev.push_back(jt::build_pair("session", jt::build_string(session)));
	return jt::build_object(ev);
}

bool append(fs::file_ostream& os, tref entry) {
	if (!os.is_open()) return false;
	os << jt::get(entry) << '\n';
	os.flush();
	return os.good();
}

diagnostics::result<fs::file_ostream> open_session(const std::string& dir,
	const std::string& session)
{
	return fs::open_private_append(fs::to_path(dir + "/" + start_time()
		+ "-" + session + ".log"));
}

} // namespace line_log

diagnostics::result<std::string> random_hex(size_t n,
	const random_source& source)
{
	diagnostics::result<std::string> res;
	std::vector<std::byte> bytes(n);
	auto random = source ? source(bytes) : os_random_bytes(bytes);
	if (!random.has_value()) {
		res.report().append(std::move(random).report());
		return res;
	}
	std::string out;
	out.reserve(2 * n);
	append_hex(out, bytes);
	res.emplace(std::move(out));
	return res;
}

diagnostics::result<std::string> new_session_id(const random_source& source)
{
	return random_hex(16, source);
}

#ifndef _WIN32
std::optional<uint64_t> peer_user(int fd) {
#if defined(__linux__)
	ucred cred{};
	socklen_t len = sizeof cred;
	// (uid_t)-1 is the uid of a socket with no peer credentials.
	if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0
			|| cred.uid == static_cast<uid_t>(-1))
		return std::nullopt;
	return static_cast<uint64_t>(cred.uid);
#else
	uid_t uid = 0;
	gid_t gid = 0;
	if (::getpeereid(fd, &uid, &gid) != 0
			|| uid == static_cast<uid_t>(-1))
		return std::nullopt;
	return static_cast<uint64_t>(uid);
#endif
}
#endif

#ifdef _WIN32
std::vector<unsigned char> process_token_user(void* process) {
	HANDLE token = nullptr;
	if (!::OpenProcessToken(process, TOKEN_QUERY, &token)) return {};
	DWORD len = 0;
	::GetTokenInformation(token, TokenUser, nullptr, 0, &len);
	std::vector<unsigned char> buf(len);
	const bool ok = len != 0 && ::GetTokenInformation(token, TokenUser,
		buf.data(), len, &len);
	::CloseHandle(token);
	if (!ok) return {};
	return buf;
}

void* token_user_sid(const std::vector<unsigned char>& user) noexcept {
	if (user.size() < sizeof(TOKEN_USER)) return nullptr;
	return reinterpret_cast<const TOKEN_USER*>(user.data())->User.Sid;
}

bool object_owner_is(void* handle, void* user, bool* read_failed) noexcept {
	if (read_failed) *read_failed = true;
	if (!user) return false;
	PSID owner = nullptr;
	PSECURITY_DESCRIPTOR sd = nullptr;
	if (::GetSecurityInfo(handle, SE_KERNEL_OBJECT,
			OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr,
			&sd) != ERROR_SUCCESS)
		return false;
	const bool same = owner && ::EqualSid(owner, user);
	if (read_failed) *read_failed = !owner;
	::LocalFree(sd);
	return same;
}

user_only_security::user_only_security() {
	const auto user = process_token_user(::GetCurrentProcess());
	if (user.empty()) return;
	LPWSTR sid = nullptr;
	if (!::ConvertSidToStringSidW(token_user_sid(user), &sid))
		return;
	// Without an owner the object takes the default owner of the token, a
	// group for an administrator, so the user is the owner by name.
	const std::wstring user_sid(sid);
	std::wstring sddl = L"O:" + user_sid + L"D:(A;;GA;;;" + user_sid + L")";
	::LocalFree(sid);
	PSECURITY_DESCRIPTOR d = nullptr;
	if (::ConvertStringSecurityDescriptorToSecurityDescriptorW(
			sddl.c_str(), SDDL_REVISION_1, &d, nullptr))
		sd = d;
}

user_only_security::~user_only_security() {
	if (sd) ::LocalFree(sd);
}
#endif

} // namespace idni
