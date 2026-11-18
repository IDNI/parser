// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/line_support.h"

#include <filesystem>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#endif

using namespace idni;
using jt = format::json::tree;

static bool lower_hex(std::string_view s) {
	for (const char c : s)
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
			return false;
	return true;
}

static bool digits(std::string_view s) {
	for (const char c : s) if (c < '0' || c > '9') return false;
	return !s.empty();
}

static std::string member_text(tref v, std::string_view key) {
	const std::string* f = format::json::string_member(v, key);
	return f ? *f : std::string();
}

TEST_SUITE("line support: ids and times") {
	TEST_CASE("a session id is 32 lowercase hex characters") {
		const auto a = new_session_id();
		const auto b = new_session_id();
		REQUIRE(a.has_value());
		REQUIRE(b.has_value());
		CHECK(a->size() == 32);
		CHECK(lower_hex(*a));
		CHECK(*a != *b);
	}
	TEST_CASE("the timestamp is UTC ISO 8601 with milliseconds") {
		const std::string t = line_log::timestamp();
		REQUIRE(t.size() == 24);
		CHECK(digits(t.substr(0, 4)));
		CHECK(t[4] == '-');
		CHECK(t[10] == 'T');
		CHECK(t[19] == '.');
		CHECK(digits(t.substr(20, 3)));
		CHECK(t[23] == 'Z');
	}
	TEST_CASE("the start time fits a file name") {
		const std::string t = line_log::start_time();
		REQUIRE(t.size() == 15);
		CHECK(digits(t.substr(0, 8)));
		CHECK(t[8] == '-');
		CHECK(digits(t.substr(9)));
	}
}

TEST_SUITE("line support: log entries") {
	TEST_CASE("a text entry holds the time, the direction and the line") {
		tref v = line_log::text("in", "{\"cmd\":\"a\"}");
		CHECK(member_text(v, "dir") == "in");
		CHECK(member_text(v, "line") == "{\"cmd\":\"a\"}");
		CHECK(member_text(v, "t").size() == 24);
	}
	TEST_CASE("a session event names the event and the session") {
		tref v = line_log::session_event("new", "abc");
		CHECK(member_text(v, "dir") == "event");
		CHECK(member_text(v, "event") == "new");
		CHECK(member_text(v, "session") == "abc");
	}
	TEST_CASE("open_session and append write one JSON line") {
		auto dir = fs::temp_folder("line_support_");
		REQUIRE(dir.has_value());
		const std::filesystem::path folder(dir.value());
		const std::string folder_text = folder.string();
		auto log = line_log::open_session(folder_text, "abc");
		REQUIRE(log.has_value());
		auto os = std::move(log).value();
		CHECK(line_log::append(os,
			line_log::session_event("new", "abc")));
		os.close();
		size_t files = 0;
		for (const auto& e : std::filesystem::directory_iterator(folder)) {
			++files;
			const std::string name = e.path().filename().string();
			CHECK(name.size() == 15 + 1 + 3 + 4);
			CHECK(name.substr(15) == "-abc.log");
			auto text = fs::read(fs::to_path(e.path().string()));
			REQUIRE(text.has_value());
			CHECK(text.value().find("\"event\":\"new\"")
				!= std::string::npos);
			CHECK(text.value().back() == '\n');
#ifndef _WIN32
			CHECK((static_cast<unsigned>(std::filesystem::status(e.path())
				.permissions()) & 0777u) == 0600u);
#endif
		}
		CHECK(files == 1);
		std::filesystem::remove_all(folder);
	}
	TEST_CASE("append to a closed stream is false") {
		fs::file_ostream os;
		CHECK_FALSE(line_log::append(os,
			line_log::session_event("new", "abc")));
	}
}

#ifdef _WIN32
TEST_SUITE("line support: user_only_security") {
	TEST_CASE("a tgf_ session pipe has the own user as owner and the only entry") {
		const user_only_security security;
		REQUIRE(security.descriptor());
		const auto nonce = new_session_id();
		REQUIRE(nonce.has_value());
		const std::string name = "\\\\.\\pipe\\tgf_" + *nonce + "_in";
		SECURITY_ATTRIBUTES sa{};
		sa.nLength = sizeof sa;
		sa.lpSecurityDescriptor = security.descriptor();
		sa.bInheritHandle = FALSE;
		const HANDLE pipe = ::CreateNamedPipeA(name.c_str(),
			PIPE_ACCESS_OUTBOUND | FILE_FLAG_OVERLAPPED
				| FILE_FLAG_FIRST_PIPE_INSTANCE,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT
				| PIPE_REJECT_REMOTE_CLIENTS,
			1, 65536, 65536, 0, &sa);
		REQUIRE(pipe != INVALID_HANDLE_VALUE);
		const auto own = process_token_user(::GetCurrentProcess());
		const PSID user = token_user_sid(own);
		REQUIRE(user);
		PSID owner = nullptr;
		PACL dacl = nullptr;
		PSECURITY_DESCRIPTOR sd = nullptr;
		const DWORD rc = ::GetSecurityInfo(pipe, SE_KERNEL_OBJECT,
			OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
			&owner, nullptr, &dacl, nullptr, &sd);
		::CloseHandle(pipe);
		REQUIRE(rc == ERROR_SUCCESS);
		CHECK(owner);
		CHECK((owner && ::EqualSid(owner, user)));
		REQUIRE(dacl);
		REQUIRE(dacl->AceCount == 1);
		void* ace = nullptr;
		REQUIRE(::GetAce(dacl, 0, &ace));
		REQUIRE(static_cast<ACE_HEADER*>(ace)->AceType
			== ACCESS_ALLOWED_ACE_TYPE);
		auto* allow = static_cast<ACCESS_ALLOWED_ACE*>(ace);
		CHECK(::EqualSid(&allow->SidStart, user));
		// Windows maps the generic right at the create, wine keeps it.
		CHECK((allow->Mask == GENERIC_ALL
			|| allow->Mask == FILE_ALL_ACCESS));
		::LocalFree(sd);
	}
}
#endif
