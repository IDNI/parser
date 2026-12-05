// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/diagnostics.h"
#include "utility/repl.h"
#include "utility/repl_history.h"
#include "utility/repl_run.h"
#include "secret_pages_test.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <thread>
#else
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <thread>
#include <unistd.h>
#endif

using namespace idni;

namespace {

std::string cleaned(std::string p) { std::filesystem::remove(p); return p; }

// Each case gets its own history file so persisted entries from one case
// never leak into another; the file is removed on both entry and exit.
struct tmp_history : repl_history {
	std::string path;
	explicit tmp_history(std::string p)
		: repl_history(repl_history_policy{ cleaned(p) }),
		  path(std::move(p)) {}
	~tmp_history() { std::filesystem::remove(path); }
};

// An evaluator whose command ends with a period; any other text asks the
// REPL for more lines. "none." gives no value and no error.
struct recording_evaluator {
	repl<recording_evaluator>* r = nullptr;
	std::vector<std::string> seen;
	diagnostics::result<int> eval(const std::string& s) {
		seen.push_back(s);
		diagnostics::result<int> res;
		if (s != "none.") res = s.find('.') == std::string::npos ? 2 : 0;
		return res;
	}
};

#ifdef _WIN32
// the MSVC CRT marks _open unsafe and asks for _sopen_s
int open_read(const char* p) {
	int fd = -1;
	return ::_sopen_s(&fd, p, _O_RDONLY | _O_BINARY, _SH_DENYNO, 0) == 0
		? fd : -1;
}
int dup_fd(int fd) { return ::_dup(fd); }
int dup2_fd(int from, int to) { return ::_dup2(from, to); }
int close_fd(int fd) { return ::_close(fd); }
std::string stdin_handle() {
	std::ostringstream s;
	s << "stdin handle " << reinterpret_cast<void*>(::_get_osfhandle(0));
	return s.str();
}
#else
int open_read(const char* p) { return ::open(p, O_RDONLY); }
int dup_fd(int fd) { return ::dup(fd); }
int dup2_fd(int from, int to) { return ::dup2(from, to); }
int close_fd(int fd) { return ::close(fd); }
std::string stdin_handle() { return "stdin fd 0"; }
#endif

// Runs the plain REPL with @p input as its stdin, which is a file, so the
// REPL takes its pipe path.
std::vector<std::string> run_repl_on(const std::string& input,
	const std::string& history)
{
	const std::string in_path = cleaned("doctest_repl_history_input.tmp");
	std::ofstream(in_path, std::ios::binary) << input;
	const int saved = dup_fd(0);
	const int in = open_read(in_path.c_str());
	REQUIRE(saved >= 0);
	REQUIRE(in >= 0);
	REQUIRE(dup2_fd(in, 0) == 0);
	close_fd(in);
	recording_evaluator ev;
	{
		repl<recording_evaluator> r(ev, "> ", { history });
		r.echo = false;
		r.run();
	}
	dup2_fd(saved, 0);
	close_fd(saved);
	std::filesystem::remove(in_path);
	return ev.seen;
}

// An evaluator that asks a yes or no question for the command "ask.".
struct asking_evaluator {
	repl<asking_evaluator>* r = nullptr;
	std::vector<std::optional<bool>> answers;
	diagnostics::result<int> eval(const std::string& s) {
		if (s == "ask.") {
			auto a = r->ask_yes_no("Sure? ");
			answers.push_back(a.has_value()
				? std::optional<bool>(a.value()) : std::nullopt);
			if (!a.has_value()) CHECK(a.report().has_error());
		}
		diagnostics::result<int> res;
		res = 0;
		return res;
	}
};

struct ask_run {
	std::vector<std::optional<bool>> answers;
	std::string err;
	std::string stored;
};

// Runs the plain REPL with @p input as its stdin file and the error stream
// captured, so a test sees each prompt of the question.
ask_run run_ask_on(const std::string& input, const std::string& history) {
	const std::string in_path = cleaned("doctest_repl_ask_input.tmp");
	std::ofstream(in_path, std::ios::binary) << input;
	const int saved = dup_fd(0);
	const int in = open_read(in_path.c_str());
	REQUIRE(saved >= 0);
	REQUIRE(in >= 0);
	REQUIRE(dup2_fd(in, 0) == 0);
	close_fd(in);
	asking_evaluator ev;
	std::ostringstream err;
	auto old = std::cerr.rdbuf(err.rdbuf());
	{
		repl<asking_evaluator> r(ev, "> ", { history });
		r.echo = false;
		r.run();
	}
	std::cerr.rdbuf(old);
	dup2_fd(saved, 0);
	close_fd(saved);
	std::filesystem::remove(in_path);
	ask_run out{ ev.answers, err.str(), {} };
	std::ifstream f(history, std::ios::binary);
	out.stored.assign(std::istreambuf_iterator<char>(f),
		std::istreambuf_iterator<char>());
	f.close();
	std::filesystem::remove(history);
	return out;
}

// An evaluator that asks for a secret for the command "secret.", for two
// for "two." and for a yes before the secret for "yes secret.". The first
// question gets no block of refused_pages pages.
struct secret_evaluator {
	repl<secret_evaluator>* r = nullptr;
	std::vector<std::optional<std::string>> secrets;
	std::vector<std::string> errors;
	std::vector<std::string> seen;
	std::string stored;
	size_t refused_pages = 0;
	diagnostics::result<int> eval(const std::string& s) {
		seen.push_back(s);
		if (s == "yes secret.") CHECK(r->ask_yes_no("Sure? ").has_value());
		const size_t asks = s == "two." ? 2
			: s == "secret." || s == "yes secret." ? 1 : 0;
		for (size_t i = 0; i != asks; ++i) {
#ifdef SECRET_PAGES_CAN_FAIL
			const no_secret_pages none(secrets.empty() ? refused_pages : 0);
#endif
			auto a = r->ask_secret("Token: ");
			secrets.push_back(a.has_value()
				? std::optional<std::string>(std::string(
					a.value().view()))
				: std::nullopt);
			std::ostringstream os;
			a.report().print(os);
			errors.push_back(os.str());
		}
		diagnostics::result<int> res;
		res = 0;
		return res;
	}
};

// Runs the plain REPL with @p input as its stdin file.
secret_evaluator run_secret_on(const std::string& input,
	size_t refused_pages = 0)
{
	const std::string in_path = cleaned("doctest_repl_secret_input.tmp");
	const std::string history = cleaned("doctest_repl_secret_history.tmp");
	std::ofstream(in_path, std::ios::binary) << input;
	const int saved = dup_fd(0);
	const int in = open_read(in_path.c_str());
	REQUIRE(saved >= 0);
	REQUIRE(in >= 0);
	REQUIRE(dup2_fd(in, 0) == 0);
	close_fd(in);
	secret_evaluator ev;
	ev.refused_pages = refused_pages;
	std::ostringstream err;
	auto old = std::cerr.rdbuf(err.rdbuf());
	{
		repl<secret_evaluator> r(ev, "> ", { history });
		r.echo = false;
		r.run();
	}
	std::cerr.rdbuf(old);
	dup2_fd(saved, 0);
	close_fd(saved);
	std::filesystem::remove(in_path);
	std::ifstream f(history, std::ios::binary);
	ev.stored.assign(std::istreambuf_iterator<char>(f),
		std::istreambuf_iterator<char>());
	f.close();
	std::filesystem::remove(history);
	return ev;
}

// An evaluator whose command "loop." runs up to 20 steps and asks for a
// stop between two steps. The first loop raises SIGINT at its third step.
struct looping_evaluator {
	repl<looping_evaluator>* r = nullptr;
	bool raise_once = true;
	std::vector<int> steps;
	std::vector<bool> stop_at_start;
	diagnostics::result<int> eval(const std::string& s) {
		if (s == "loop.") {
			stop_at_start.push_back(r->stop_requested());
			int step = 0;
			while (step < 20 && !r->stop_requested()) {
				if (++step == 3 && raise_once)
					raise_once = false, std::raise(SIGINT);
			}
			steps.push_back(step);
		}
		diagnostics::result<int> res;
		res = 0;
		return res;
	}
};

size_t count_of(const std::string& text, const std::string& part) {
	size_t n = 0;
	for (size_t p = text.find(part); p != std::string::npos;
			p = text.find(part, p + 1)) ++n;
	return n;
}

#ifdef _WIN32
INPUT_RECORD key_event(bool down, WORD vk, wchar_t w, DWORD state, WORD count)
{
	INPUT_RECORD r{};
	r.EventType = KEY_EVENT;
	r.Event.KeyEvent.bKeyDown = down;
	r.Event.KeyEvent.wRepeatCount = count;
	r.Event.KeyEvent.wVirtualKeyCode = vk;
	r.Event.KeyEvent.uChar.UnicodeChar = w;
	r.Event.KeyEvent.dwControlKeyState = state;
	return r;
}

// Makes the console the stdin of the test, with a new console when the
// process has none.
struct console_keys {
	console_keys() : own(::AllocConsole() != 0), saved(dup_fd(0)) {
		const HANDLE h = ::CreateFileW(L"CONIN$",
			GENERIC_READ | GENERIC_WRITE,
			FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
			0, nullptr);
		DWORD mode = 0;
		if (h == INVALID_HANDLE_VALUE) return;
		const int fd = ::_open_osfhandle(reinterpret_cast<intptr_t>(h), 0);
		ok = ::GetConsoleMode(h, &mode) && dup2_fd(fd, 0) == 0
			&& term::is_tty(stdin);
		close_fd(fd);
		if (ok) term::hIn = reinterpret_cast<HANDLE>(::_get_osfhandle(0));
	}
	~console_keys() {
		term::hIn = old_in;
		if (saved >= 0) dup2_fd(saved, 0), close_fd(saved);
		if (own) ::FreeConsole();
	}
	console_keys(const console_keys&) = delete;
	console_keys& operator=(const console_keys&) = delete;
	diagnostics::result<secret_bytes> ask(std::vector<INPUT_RECORD> keys) {
		keys.push_back(key_event(true, VK_RETURN, L'\r', 0, 1));
		DWORD written = 0;
		::FlushConsoleInputBuffer(term::hIn);
		::WriteConsoleInputW(term::hIn, keys.data(),
			static_cast<DWORD>(keys.size()), &written);
		secret_evaluator ev;
		repl<secret_evaluator> r(ev, "> ", {});
		return r.ask_secret("Token: ");
	}
	bool ok = false;
private:
	bool own;
	int saved;
	HANDLE old_in = term::hIn;
};
#endif

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
// A child in its own session with a pseudo terminal as its stdin and its
// stderr. The test writes the keys into the master side.
struct pty_child {
	int master = -1;
	pid_t pid = -1;
	~pty_child() {
		if (pid > 0) { ::kill(pid, SIGKILL); ::waitpid(pid, nullptr, 0); }
		if (master >= 0) ::close(master);
	}
};

void start_on_pty(pty_child& c, const auto& body) {
	c.master = ::posix_openpt(O_RDWR | O_NOCTTY);
	REQUIRE(c.master >= 0);
	REQUIRE(::grantpt(c.master) == 0);
	REQUIRE(::unlockpt(c.master) == 0);
	const std::string slave = ::ptsname(c.master);
	c.pid = ::fork();
	REQUIRE(c.pid >= 0);
	if (c.pid != 0) return;
	::setsid();
	const int s = ::open(slave.c_str(), O_RDWR);
	if (s < 0) ::_exit(90);
#ifdef TIOCSCTTY
	::ioctl(s, TIOCSCTTY, 0);
#endif
	::dup2(s, STDIN_FILENO);
	::dup2(s, STDERR_FILENO);
	::close(c.master);
	// doctest can handle it
	std::signal(SIGTERM, SIG_DFL);
	// a hang of the child ends with the alarm
	::alarm(20);
	::_exit(body());
}

bool has_mode(int fd, tcflag_t flags) {
	termios t{};
	return ::tcgetattr(fd, &t) == 0 && (t.c_lflag & flags) == flags;
}

// The master side reads the mode of the slave side.
bool wait_for_mode(int master, tcflag_t flags, bool on) {
	for (int i = 0; i != 500; ++i) {
		if (has_mode(master, flags) == on) return true;
		::usleep(10000);
	}
	return false;
}

// The wait status of the child, or -1 when it runs past 5 seconds.
int wait_for(pty_child& c) {
	for (int i = 0; i != 500; ++i) {
		int status = 0;
		if (::waitpid(c.pid, &status, WNOHANG) == c.pid) {
			c.pid = -1;
			return status;
		}
		::usleep(10000);
	}
	return -1;
}

bool wait_for_text(int master, std::string_view text) {
	std::string out;
	for (int i = 0; i != 50; ++i) {
		if (out.find(text) != std::string::npos) return true;
		pollfd p{ master, POLLIN, 0 };
		char buf[256];
		if (::poll(&p, 1, 100) <= 0) continue;
		const ssize_t n = ::read(master, buf, sizeof(buf));
		if (n <= 0) return false;
		out.append(buf, static_cast<size_t>(n));
	}
	return false;
}

#ifdef __linux__
// The typed part with each byte one higher. No process of the test holds
// the part itself in one piece.
constexpr std::string_view hidden_part = "R[KXW";
volatile char hidden_step = 1;
char part_byte(size_t i) {
	return static_cast<char>(hidden_part[i] - hidden_step);
}

// 1 when a writable area of this process holds the part, 0 when none does,
// -1 on an error.
int memory_holds_part() {
	static char chunk[1 << 16];
	FILE* maps = std::fopen("/proc/self/maps", "r");
	const int mem = ::open("/proc/self/mem", O_RDONLY | O_CLOEXEC);
	int found = maps && mem >= 0 ? 0 : -1;
	char line[512];
	while (found == 0 && std::fgets(line, sizeof(line), maps)) {
		unsigned long from = 0, to = 0;
		char mode[8];
		if (std::sscanf(line, "%lx-%lx %7s", &from, &to, mode) != 3
				|| mode[1] != 'w' || to - from > 1UL << 28)
			continue; // the larger areas are the shadow of a sanitizer
		// The chunks overlap, so none cuts the part.
		for (; from < to && found == 0;
				from += sizeof(chunk) - hidden_part.size()) {
			const ssize_t n = ::pread(mem, chunk,
				std::min<size_t>(to - from, sizeof(chunk)),
				static_cast<off_t>(from));
			for (ssize_t i = 0; i + ssize_t(hidden_part.size()) <= n; ++i) {
				size_t k = 0;
				while (k != hidden_part.size()
					&& chunk[static_cast<size_t>(i) + k] == part_byte(k))
					++k;
				if (k == hidden_part.size()) found = 1;
			}
		}
	}
	wipe(reinterpret_cast<std::byte*>(chunk), sizeof(chunk));
	if (maps) std::fclose(maps);
	if (mem >= 0) ::close(mem);
	return found;
}

volatile std::sig_atomic_t part_in_handler = -2;
#endif

int read_hunter2() {
	secret_evaluator ev;
	repl<secret_evaluator> r(ev, "> ", {});
	const auto a = r.ask_secret("Token: ");
	return a.has_value() && a.value().view() == "hunter2" ? 0 : 1;
}
#endif

} // namespace

TEST_SUITE("repl: ask_yes_no") {

	TEST_CASE("a line that is no answer asks again, YES is true") {
		auto run = run_ask_on("ask.\nmaybe\n  YES \n",
			cleaned("doctest_repl_ask_yes.tmp"));
		REQUIRE(run.answers.size() == 1);
		REQUIRE(run.answers[0].has_value());
		CHECK(*run.answers[0]);
		CHECK(count_of(run.err, "Sure? ") == 2);
		CHECK(run.stored.find("ask.") != std::string::npos);
		CHECK(run.stored.find("maybe") == std::string::npos);
		CHECK(run.stored.find("YES") == std::string::npos);
	}

	TEST_CASE("n is false, a CR LF line end is one line end") {
		auto run = run_ask_on("ask.\r\nn\r\n",
			cleaned("doctest_repl_ask_no.tmp"));
		REQUIRE(run.answers.size() == 1);
		REQUIRE(run.answers[0].has_value());
		CHECK_FALSE(*run.answers[0]);
		CHECK(count_of(run.err, "Sure? ") == 1);
		CHECK(run.stored.find("\nn\n") == std::string::npos);
	}

	TEST_CASE("the end of the input gives no answer and an error") {
		auto run = run_ask_on("ask.\n",
			cleaned("doctest_repl_ask_end.tmp"));
		REQUIRE(run.answers.size() == 1);
		CHECK_FALSE(run.answers[0].has_value());
	}
}

TEST_SUITE("term::in") {

	TEST_CASE("a second redirect of stdin is read, with no byte of the first") {
		const std::string first = cleaned("doctest_term_in_first.tmp");
		const std::string second = cleaned("doctest_term_in_second.tmp");
		std::ofstream(first, std::ios::binary) << "ab";
		std::ofstream(second, std::ios::binary) << "x";
		const int saved = dup_fd(0);
		REQUIRE(saved >= 0);
		char c = 0;
		for (const auto& [path, want] : { std::pair{ first, 'a' },
				std::pair{ second, 'x' } }) {
			const int in = open_read(path.c_str());
			REQUIRE(in >= 0);
			REQUIRE(dup2_fd(in, 0) == 0);
			close_fd(in);
			CHECK_MESSAGE(term::in(c) == 1, stdin_handle());
			CHECK_MESSAGE(c == want, stdin_handle());
		}
		CHECK_MESSAGE(term::in(c) == 0, stdin_handle());
		dup2_fd(saved, 0);
		close_fd(saved);
		std::filesystem::remove(first);
		std::filesystem::remove(second);
	}
}

TEST_SUITE("repl: stop_requested") {

	TEST_CASE("a SIGINT stops the loop of one command only") {
		const std::string in_path = cleaned("doctest_repl_stop_input.tmp");
		std::ofstream(in_path, std::ios::binary) << "loop.\nloop.\n";
		const int saved = dup_fd(0);
		const int in = open_read(in_path.c_str());
		REQUIRE(saved >= 0);
		REQUIRE(in >= 0);
		REQUIRE(dup2_fd(in, 0) == 0);
		close_fd(in);
		auto marker = [](int) {};
		using handler_t = void (*)(int);
		const handler_t before = std::signal(SIGINT, +marker);
		looping_evaluator ev;
		{
			repl<looping_evaluator> r(ev, "> ", { "" });
			r.echo = false;
			r.run();
			CHECK_FALSE(r.stop_requested());
		}
		const handler_t after = std::signal(SIGINT, before);
		dup2_fd(saved, 0);
		close_fd(saved);
		std::filesystem::remove(in_path);
		CHECK(after == +marker);
		CHECK(ev.steps == std::vector<int>{ 3, 20 });
		CHECK(ev.stop_at_start == std::vector<bool>{ false, false });
	}
}

TEST_SUITE("parse_yes_no") {

	TEST_CASE("y, yes, n and no in any case, with spaces around") {
		CHECK(parse_yes_no("y") == true);
		CHECK(parse_yes_no(" Yes\t") == true);
		CHECK(parse_yes_no("N") == false);
		CHECK(parse_yes_no("nO ") == false);
		CHECK_FALSE(parse_yes_no("").has_value());
		CHECK_FALSE(parse_yes_no("ye s").has_value());
		CHECK_FALSE(parse_yes_no("yess").has_value());
	}
}

TEST_SUITE("repl: a leading byte order mark") {

	TEST_CASE("a first command over two lines reaches eval without the mark") {
		const std::string history = cleaned("doctest_repl_history_bom.tmp");
		auto seen = run_repl_on("\xEF\xBB\xBF" "a =\nb.\n", history);
		REQUIRE(seen.size() == 2);
		// the REPL gives the whole buffer again, the first line included
		CHECK(seen[0] == "a =");
		CHECK(seen[1] == "a =\nb.");
		std::ifstream f(history, std::ios::binary);
		const std::string stored((std::istreambuf_iterator<char>(f)),
			std::istreambuf_iterator<char>());
		CHECK(stored.find("\xEF\xBB\xBF") == std::string::npos);
		f.close();
		std::filesystem::remove(history);
	}

	TEST_CASE("a result with no value and no error stops a pipe") {
		const std::string history = cleaned("doctest_repl_history_none.tmp");
		auto seen = run_repl_on("none.\nnext.\n", history);
		CHECK(seen == std::vector<std::string>{ "none." });
		std::filesystem::remove(history);
#ifdef _WIN32
		// the rest of a stopped pipe must not reach the next case
		term::input_buffer.clear();
#endif
	}
}

TEST_SUITE("repl_history: prev/next draft stash") {

	TEST_CASE("Up then store: draft is not a real entry") {
		tmp_history h("doctest_repl_history_1.tmp");
		h.store("cmd1");
		h.store("cmd2");
		auto t = h.prev("d");
		REQUIRE(t.has_value());
		CHECK(*t == "cmd2");
		h.store("cmd3");
		CHECK(h.size() == 3);
	}

	TEST_CASE("Up then Down restores the draft") {
		tmp_history h("doctest_repl_history_2.tmp");
		h.store("cmd1");
		h.store("cmd2");
		auto up = h.prev("d");
		REQUIRE(up.has_value());
		CHECK(*up == "cmd2");
		auto down = h.next();
		REQUIRE(down.has_value());
		CHECK(*down == "d");
		CHECK(h.size() == 2);
	}

	TEST_CASE("Up twice then Down twice restores the draft") {
		tmp_history h("doctest_repl_history_3.tmp");
		h.store("cmd1");
		h.store("cmd2");
		auto up1 = h.prev("d");
		REQUIRE(up1.has_value());
		CHECK(*up1 == "cmd2");
		auto up2 = h.prev(*up1);
		REQUIRE(up2.has_value());
		CHECK(*up2 == "cmd1");
		auto down1 = h.next();
		REQUIRE(down1.has_value());
		CHECK(*down1 == "cmd2");
		auto down2 = h.next();
		REQUIRE(down2.has_value());
		CHECK(*down2 == "d");
		CHECK(h.size() == 2);
	}
}

TEST_SUITE("repl_history: policy") {

	bool not_key_import(std::string_view line) {
		return !line.starts_with("key import");
	}

	std::string file_text(const std::string& path) {
		std::ifstream f(path, std::ios::binary);
		return { std::istreambuf_iterator<char>(f),
			std::istreambuf_iterator<char>() };
	}

	TEST_CASE("keep drops a line from the memory and from the file") {
		const std::string path = cleaned("doctest_repl_history_keep.tmp");
		{
			repl_history h(repl_history_policy{ path, not_key_import });
			h.store("cmd1");
			h.store("key import secret");
			CHECK(h.size() == 1);
			h.store("cmd2");
			CHECK(h.size() == 2);
			auto up1 = h.prev("");
			REQUIRE(up1.has_value());
			CHECK(*up1 == "cmd2");
			auto up2 = h.prev(*up1);
			REQUIRE(up2.has_value());
			CHECK(*up2 == "cmd1");
			CHECK_FALSE(h.prev(*up2).has_value());
		}
		const std::string stored = file_text(path);
		CHECK(stored == "cmd1\ncmd2\n");
		CHECK(stored.find("key import") == std::string::npos);
		repl_history again(repl_history_policy{ path, not_key_import });
		CHECK(again.size() == 2);
		std::filesystem::remove(path);
	}

#ifndef _WIN32
	TEST_CASE("a store into a new history file makes it with mode 0600") {
		namespace sfs = std::filesystem;
		const std::string path = cleaned("doctest_repl_history_mode_new.tmp");
		{
			repl_history h(repl_history_policy{ path });
			h.store("cmd1");
		}
		CHECK(file_text(path) == "cmd1\n");
		CHECK((sfs::status(path).permissions() & sfs::perms::all)
			== (sfs::perms::owner_read | sfs::perms::owner_write));
		sfs::remove(path);
	}

	TEST_CASE("a store into an existing history file gives it mode 0600") {
		namespace sfs = std::filesystem;
		const std::string path = cleaned("doctest_repl_history_mode_old.tmp");
		{ std::ofstream f(path); f << "cmd0\n"; }
		const auto mode_0644 = sfs::perms::owner_read | sfs::perms::owner_write
			| sfs::perms::group_read | sfs::perms::others_read;
		sfs::permissions(path, mode_0644);
		{
			repl_history h(repl_history_policy{ path });
			h.store("cmd1");
		}
		CHECK(file_text(path) == "cmd0\ncmd1\n");
		CHECK((sfs::status(path).permissions() & sfs::perms::all)
			== (sfs::perms::owner_read | sfs::perms::owner_write));
		sfs::remove(path);
	}
#endif

	TEST_CASE("a history file that cannot be written gives a warning") {
		const std::string path = "doctest_repl_history_no_folder/history";
		repl_history h(repl_history_policy{ path });
		auto r = h.store("cmd1");
		CHECK(r.has_value());
		CHECK_FALSE(r.report().has_error());
		std::ostringstream os;
		r.report().print(os, term::colors(false));
		CHECK(os.str().find("Cannot write file") != std::string::npos);
		CHECK(os.str().find(path) != std::string::npos);
		CHECK(os.str().find("errno=") != std::string::npos);
		CHECK(h.size() == 1);
		CHECK_FALSE(std::filesystem::exists(path));
	}

	TEST_CASE("a UTF-8 file name names one file to write and to read") {
		namespace sfs = std::filesystem;
		const std::string path = "doctest_repl_history_\xc3\xa9.tmp";
		const sfs::path native(fs::to_path(path));
		std::error_code ec;
		sfs::remove(native, ec);
		{
			repl_history h(repl_history_policy{ path });
			REQUIRE(h.store("cmd1").has_value());
		}
		std::ifstream f(native, std::ios::binary);
		const std::string stored((std::istreambuf_iterator<char>(f)),
			std::istreambuf_iterator<char>());
		f.close();
		CHECK(stored == "cmd1\n");
		repl_history again(repl_history_policy{ path });
		CHECK(again.size() == 1);
		sfs::remove(native, ec);
	}

	TEST_CASE("a dropped line moves the cursor to the end") {
		repl_history h(repl_history_policy{ "", not_key_import });
		h.store("cmd1");
		h.store("cmd2");
		REQUIRE(h.prev("").has_value());
		h.store("key import secret");
		auto up = h.prev("");
		REQUIRE(up.has_value());
		CHECK(*up == "cmd2");
	}

	TEST_CASE("an empty file keeps the history in memory only") {
		namespace fs = std::filesystem;
		std::error_code ec;
		const fs::path home = fs::current_path(ec);
		const fs::path dir = home / "doctest_repl_history_memory.tmp";
		fs::remove_all(dir, ec);
		REQUIRE(fs::create_directory(dir, ec));
		fs::current_path(dir, ec);
		REQUIRE_FALSE(ec);
		{
			repl_history h{};
			h.store("cmd1");
			h.store("cmd2");
			CHECK(h.size() == 2);
		}
		const bool nothing_written = fs::is_empty(dir, ec);
		fs::current_path(home, ec);
		fs::remove_all(dir, ec);
		CHECK(nothing_written);
	}
}

TEST_SUITE("repl: ask_secret") {

	using lines = std::vector<std::string>;

	TEST_CASE("a pipe gives each byte before the line end") {
		for (const char* secret : { "ab\x1b[D\x1bOAc", "ab\x1b", "a\x7f\x08",
				"a\rb", "a\x03" "b", "a\x04" "b", "\x03", "" }) {
			CAPTURE(secret);
			auto ev = run_secret_on("secret.\n" + std::string(secret)
				+ "\nnext.\n");
			REQUIRE(ev.secrets.size() == 1);
			REQUIRE(ev.secrets[0].has_value());
			CHECK(*ev.secrets[0] == secret);
			CHECK(ev.seen == lines{ "secret.", "next." });
			CHECK(ev.stored == "secret.\nnext.\n");
		}
	}

	TEST_CASE("a CR LF line comes without both bytes") {
		auto ev = run_secret_on("two.\r\nalpha\r\nbeta\r\n"
			"secret.\r\n\r\nsecret.\r\ntail\r");
		REQUIRE(ev.secrets.size() == 4);
		const lines expected{ "alpha", "beta", "", "tail" };
		for (size_t i = 0; i != expected.size(); ++i) {
			REQUIRE(ev.secrets[i].has_value());
			CHECK(*ev.secrets[i] == expected[i]);
		}
		CHECK(ev.seen == lines{ "two.", "secret.", "secret." });
		// the history keeps an equal line one time
		CHECK(ev.stored == "two.\nsecret.\n");
	}

	TEST_CASE("a CR LF answer before the secret gives no empty secret") {
		for (const char* input : { "yes secret.\r\ny\r\nalpha\r\n",
				"yes secret.\ry\ralpha\r" }) {
			CAPTURE(input);
			auto ev = run_secret_on(input);
			REQUIRE(ev.secrets.size() == 1);
			REQUIRE(ev.secrets[0].has_value());
			CHECK(*ev.secrets[0] == "alpha");
			CHECK(ev.seen == lines{ "yes secret." });
		}
	}

	TEST_CASE("a line longer than the limit is an error and is dropped") {
		const std::string x(idni::secret_max_size + 1, 'x');
		for (const char* rest : { "", "\x03leaked", "\x04leaked",
				"\rleaked", "\x1b" }) {
			CAPTURE(rest);
			auto ev = run_secret_on("secret.\n" + x + rest
				+ "\nsecret.\nok\n");
			REQUIRE(ev.secrets.size() == 2);
			CHECK_FALSE(ev.secrets[0].has_value());
			CHECK(ev.errors[0].find(
				parser_strings::messages::secret_too_long)
				!= std::string::npos);
			REQUIRE(ev.secrets[1].has_value());
			CHECK(*ev.secrets[1] == "ok");
			CHECK(ev.seen == lines{ "secret.", "secret." });
			CHECK(ev.stored == "secret.\n");
		}
	}

#ifdef SECRET_PAGES_CAN_FAIL
	// The line @p secret gives the error with no @p part of it, and the
	// question after it gets its own line.
	void check_no_pages(const std::string& secret, size_t pages,
		const char* part)
	{
		auto ev = run_secret_on("secret.\n" + secret + "\nsecret.\nabc\n",
			pages);
		REQUIRE(ev.secrets.size() == 2);
		CHECK_FALSE(ev.secrets[0].has_value());
		CHECK(ev.errors[0].find(
			parser_strings::messages::secret_out_of_memory)
			!= std::string::npos);
		CHECK(ev.errors[0].find(part) == std::string::npos);
		REQUIRE(ev.secrets[1].has_value());
		CHECK(*ev.secrets[1] == "abc");
	}

	TEST_CASE("no page for the first byte is an error and the REPL goes on") {
		check_no_pages("hunter2\x7f\x7f" "hunter2", 1, "hunter2");
	}

	TEST_CASE("no pages for a growth is an error and the REPL goes on") {
		const size_t page = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
		// a page over the limit of a secret needs no growth
		if (page > idni::secret_max_size) return;
		check_no_pages(std::string(page + 100, 'q'), 2, "qqqq");
	}
#endif

#ifdef _WIN32
	TEST_CASE("the keys of a console") {
		console_keys console;
		if (!console.ok) {
			MESSAGE("no console, so the case does nothing");
			return;
		}
		const auto press = [](WORD vk, wchar_t w, DWORD state = 0,
			WORD count = 1) {
			return key_event(true, vk, w, state, count);
		};
		const auto alt_up = [](wchar_t w) {
			return key_event(false, VK_MENU, w, 0, 1);
		};
		const INPUT_RECORD esc = press(VK_ESCAPE, 27);
		const INPUT_RECORD h = press('H', L'h'), n = press('N', L'n');
		const DWORD alt = LEFT_ALT_PRESSED;
		struct row { std::vector<INPUT_RECORD> keys; std::string want; };
		const row rows[] = {
			{ { esc, h, n }, "hn" },
			{ { esc, esc, h, n }, "hn" },
			{ { esc, press(VK_OEM_4, L'['), h, n }, "[hn" },
			{ { press(VK_ESCAPE, 27, 0, 3), h, n }, "hn" },
			{ { h, press(VK_LEFT, 0, 0, 2), n }, "hn" },
			{ { h, press(VK_HOME, 0), press(VK_END, 0), n }, "hn" },
			{ { h, press('Z', L'z', 0, 3), n }, "hzzzn" },
			{ { h, press('Z', L'z', 0, 0), n }, "hzn" },
			{ { h, key_event(false, 'Z', L'z', 0, 1), n }, "hn" },
			{ { h, press(VK_MENU, 0, alt), press(VK_NUMPAD1, 0, alt),
				alt_up(0x20AC), n }, "h\xE2\x82\xACn" },
			{ { h, press(VK_MENU, 0, alt), press(VK_HOME, 0, alt),
				alt_up(0xE9), n }, "h\xC3\xA9n" },
			{ { h, press(VK_MENU, 0, alt), alt_up(0), n }, "hn" },
			{ { press(0, 0xD83D), press(0, 0xDE00), n },
				"\xF0\x9F\x98\x80n" },
			{ { press(0, 0xD83D), press(0, 0xDE00, 0, 2), n },
				"\xF0\x9F\x98\x80\xF0\x9F\x98\x80n" },
			{ { alt_up(0xD83D), press(VK_MENU, 0, alt), alt_up(0xDE00), n },
				"\xF0\x9F\x98\x80n" },
			{ { h, press(0, 0xD83D), n }, "h\xEF\xBF\xBDn" },
			{ { press(0, 0xD83D), press(0, 0xD83D), press(0, 0xDE00), n },
				"\xEF\xBF\xBD\xF0\x9F\x98\x80n" },
			{ { h, press(0, 0xDE00), n }, "h\xEF\xBF\xBDn" },
		};
		size_t i = 0;
		for (const row& t : rows) {
			CAPTURE(i);
			++i;
			const auto a = console.ask(t.keys);
			REQUIRE(a.has_value());
			CHECK(std::string(a.value().view()) == t.want);
		}
		const auto big = console.ask({ press('Z', L'z', 0, 0xFFFF) });
		CHECK_FALSE(big.has_value());
		CHECK(big.report().first_error_message()
			== parser_strings::messages::secret_too_long);
		CHECK(term::input_buffer.empty());
		// keys that come after the Enter, in less than the pause
		using clock = std::chrono::steady_clock;
		std::vector<clock::time_point> sent{ clock::now() };
		std::thread late([&] {
			for (int i = 0; i != 10; ++i) {
				::Sleep(40);
				DWORD written = 0;
				::WriteConsoleInputW(term::hIn, &n, 1, &written);
				sent.push_back(clock::now());
			}
		});
		const auto a = console.ask({ h, n });
		late.join();
		REQUIRE(a.has_value());
		CHECK(a.value().view() == "hn");
		DWORD left = 1;
		::GetNumberOfConsoleInputEvents(term::hIn, &left);
		long long gap_ms = 0;
		for (size_t k = 1; k < sent.size(); ++k)
			gap_ms = std::max<long long>(gap_ms,
				std::chrono::duration_cast<std::chrono::milliseconds>(
					sent[k] - sent[k - 1]).count());
		// a slow runner can sleep past the pause, and the key after
		// such a gap is no paste, so it stays
		if (left != 0 && gap_ms >= secret_key_gap_ms)
			MESSAGE((std::string("keys not checked: key_gap_ms=")
				+ std::to_string(gap_ms)));
		else {
			INFO((std::string("key_gap_ms=") + std::to_string(gap_ms)));
			CHECK(left == 0);
		}
	}
#endif

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	TEST_CASE("a terminal that went away before the front gives no secret") {
		const pid_t child = ::fork();
		REQUIRE(child >= 0);
		if (child == 0) {
			const int m = ::posix_openpt(O_RDWR | O_NOCTTY);
			if (m < 0 || ::grantpt(m) != 0 || ::unlockpt(m) != 0
					|| ::setsid() < 0)
				::_exit(2);
			const int s =::open(::ptsname(m), O_RDWR);
			if (s < 0 || ::dup2(s, STDIN_FILENO) < 0) ::_exit(3);
			std::signal(SIGHUP, SIG_IGN);
			// the end of the master side hangs the terminal up
			::close(m);
			::alarm(20);
			secret_evaluator ev;
			repl<secret_evaluator> r(ev, "> ", {});
			const auto a = r.ask_secret("Token: ");
			std::ostringstream os;
			a.report().print(os);
			::_exit(!a.has_value() && os.str().find(
				parser_strings::messages::secret_read_failed)
				!= std::string::npos ? 0 : 1);
		}
		int status = 0;
		REQUIRE(::waitpid(child, &status, 0) == child);
		REQUIRE(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 0);
	}

	TEST_CASE("a signal ends a question with a stopped output") {
		// The output stops before the prompt, or before the prompt after a
		// continue. The main thread takes the signal.
		for (bool before : { true, false }) {
			CAPTURE(before);
			pty_child c;
			start_on_pty(c, [before] {
				std::signal(SIGUSR1, [](int) { ::tcflow(STDIN_FILENO, TCOOFF); });
				secret_evaluator ev;
				repl<secret_evaluator> r(ev, "> ", {});
				if (before) std::raise(SIGUSR1);
				std::thread([&r] { r.ask_secret("Token: "); }).join();
				return 1;
			});
			REQUIRE(wait_for_mode(c.master, ICANON, false));
			if (!before) {
				REQUIRE(wait_for_text(c.master, "Token: "));
				REQUIRE(::kill(c.pid, SIGUSR1) == 0);
				::usleep(200000);
				REQUIRE(::kill(c.pid, SIGSTOP) == 0);
				REQUIRE(::kill(c.pid, SIGCONT) == 0);
			}
			// the time for the write of the prompt
			::usleep(300000);
			REQUIRE(::kill(c.pid, SIGTERM) == 0);
			const int status = wait_for(c);
			REQUIRE(status != -1);
			REQUIRE(WIFSIGNALED(status));
			CHECK(WTERMSIG(status) == SIGTERM);
			CHECK(wait_for_mode(c.master, ICANON | ECHO, true));
		}
	}

	TEST_CASE("a prompt that cannot be written leaves std::cerr as it is") {
		for (bool throws : { false, true }) {
			CAPTURE(throws);
			pty_child c;
			start_on_pty(c, [throws] {
				const int null = ::open("/dev/null", O_RDONLY);
				if (null < 0 || ::dup2(null, STDERR_FILENO) < 0) return 2;
				if (throws) std::cerr.exceptions(std::ios_base::badbit);
				const int rc = read_hunter2();
				if (rc != 0) return rc;
				return std::cerr.good() && !std::ferror(stderr) ? 0 : 3;
			});
			REQUIRE(wait_for_mode(c.master, ICANON, false));
			REQUIRE(::write(c.master, "hunter2\r", 8) == 8);
			CHECK(wait_for(c) == 0);
		}
	}

	TEST_CASE("the output of the program comes before the question") {
		pty_child c;
		start_on_pty(c, [] {
			struct late : std::stringbuf {
				int sync() override {
					struct sigaction now{};
					// the flush comes before the handlers of the question
					if (::sigaction(SIGTERM, nullptr, &now) == 0
							&& now.sa_handler == SIG_DFL)
						std::cerr.rdbuf()->sputn("first ", 6);
					return 0;
				}
			} buf;
			std::ostream tied(&buf);
			std::cerr.tie(&tied);
			const int rc = read_hunter2();
			std::cerr.tie(nullptr);
			return rc;
		});
		REQUIRE(wait_for_text(c.master, "first Token: "));
		REQUIRE(::write(c.master, "hunter2\r", 8) == 8);
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("Ctrl-C is a signal before the line end of a question") {
		pty_child c;
		start_on_pty(c, [] {
			struct watch : std::stringbuf {
				bool key_signals = false;
				std::streamsize xsputn(const char* s,
					std::streamsize n) override
				{
					if (n == 1 && *s == '\n')
						key_signals = has_mode(STDIN_FILENO, ISIG);
					return n;
				}
			} buf;
			secret_evaluator ev;
			repl<secret_evaluator> r(ev, "> ", {});
			std::streambuf* old = std::cerr.rdbuf(&buf);
			{
				repl_stop_signal::scope stop;
				r.ask_secret("Token: ");
			}
			std::cerr.rdbuf(old);
			return buf.key_signals ? 0 : 1;
		});
		REQUIRE(wait_for_mode(c.master, ICANON, false));
		REQUIRE(::write(c.master, "hunter2\r", 8) == 8);
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("the line mode of a raw terminal ends a line at Enter") {
		pty_child c;
		start_on_pty(c, [] {
			const auto icrnl = [] {
				termios t{};
				return ::tcgetattr(STDIN_FILENO, &t) == 0
					&& (t.c_iflag & ICRNL) != 0;
			};
			if (!icrnl()) return 1;
			{
				secret_evaluator ev;
				repl<secret_evaluator> r(ev, "> ", {});
				if (icrnl()) return 2;
				term::enable_getline_mode();
				if (!icrnl()) return 3;
				term::disable_getline_mode();
				if (icrnl()) return 4;
			}
			return icrnl() ? 0 : 5;
		});
		const int status = wait_for(c);
		REQUIRE(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 0);
	}

	TEST_CASE("a question after the end of another repl leaves no raw mode") {
		pty_child c;
		start_on_pty(c, [] {
			secret_evaluator ev;
			repl<secret_evaluator> r(ev, "> ", {});
			{ repl<secret_evaluator> other(ev, "> ", {}); }
			const auto a = r.ask_secret("Token: ");
			if (!a.has_value() || a.value().view() != "hunter2") return 1;
			return has_mode(STDIN_FILENO, ICANON | ECHO | ISIG) ? 0 : 2;
		});
		REQUIRE(wait_for_text(c.master, "Token: "));
		REQUIRE(::write(c.master, "hunter2\n", 8) == 8);
		CHECK(wait_for(c) == 0);
	}

#ifdef __linux__
	TEST_CASE("a cancelled part is wiped when the program gets the signal") {
		pty_child c;
		start_on_pty(c, [] {
			std::signal(SIGTERM, [](int) {
				part_in_handler = memory_holds_part();
			});
			secret_evaluator ev;
			repl<secret_evaluator> r(ev, "> ", {});
			if (r.ask_secret("Token: ").has_value()) return 4;
			if (part_in_handler != 0) return 5;
			// the search finds a part that is there
			secret_bytes held;
			for (size_t i = 0; i != hidden_part.size(); ++i)
				if (!held.try_push_back(part_byte(i))) return 7;
			return memory_holds_part() == 1 ? 0 : 6;
		});
		REQUIRE(wait_for_text(c.master, "Token: "));
		for (size_t i = 0; i != hidden_part.size(); ++i) {
			const char key = part_byte(i);
			REQUIRE(::write(c.master, &key, 1) == 1);
		}
		// The question takes the part before the signal.
		::usleep(200000);
		REQUIRE(::kill(c.pid, SIGTERM) == 0);
		CHECK(wait_for(c) == 0);
	}
#endif

	TEST_CASE("a question out of the foreground warns about the rest") {
		pty_child c;
		start_on_pty(c, [] {
			std::signal(SIGTTOU, SIG_IGN);
			const pid_t job = ::fork();
			if (job < 0) return 2;
			if (job == 0) {
				::setpgid(0, 0);
				::tcsetpgrp(STDIN_FILENO, ::getpid());
				std::signal(SIGTERM, [](int) {});
				secret_evaluator ev;
				repl<secret_evaluator> r(ev, "> ", {});
				const auto a = r.ask_secret("Token: ");
				std::ostringstream os;
				a.report().print(os);
				::_exit(!a.has_value() && os.str().find(
					parser_strings::messages::secret_rest_stays)
					!= std::string::npos ? 0 : 1);
			}
			// the raw mode comes before the question
			::usleep(300000);
			::tcsetpgrp(STDIN_FILENO, ::getpgrp());
			::kill(job, SIGTERM);
			int status = 0;
			if (::waitpid(job, &status, 0) != job) return 3;
			return status == 0 ? 0 : 4;
		});
		CHECK(wait_for(c) == 0);
	}
#endif
}

TEST_SUITE("repl_front") {
	struct counting_front : idni::repl_front {
		std::string prompt;
		int clears = 0;
		void set_prompt(const std::string& p) override { prompt = p; }
		void clear() override { ++clears; }
		diagnostics::result<idni::secret_bytes> ask_secret(
			const std::string&) override {
			return diagnostics::result<idni::secret_bytes>(
				idni::secret_bytes{});
		}
		diagnostics::result<bool> ask_yes_no(const std::string&) override {
			return diagnostics::result<bool>(true);
		}
		bool stop_requested() override { return false; }
	};
	struct front_evaluator { idni::repl_front* front = nullptr; };
	struct typed_evaluator { idni::repl<typed_evaluator>* r = nullptr; };

	TEST_CASE("link_front sets the member front and calls no fallback") {
		counting_front f;
		front_evaluator e;
		bool fell_back = false;
		idni::link_front(e, &f, [&](auto&) { fell_back = true; });
		REQUIRE(e.front == &f);
		CHECK_FALSE(fell_back);
		e.front->set_prompt("tgf> ");
		e.front->clear();
		CHECK(f.prompt == "tgf> ");
		CHECK(f.clears == 1);
	}

	TEST_CASE("link_front calls the fallback when the evaluator has no front") {
		counting_front f;
		typed_evaluator e;
		int calls = 0;
		idni::link_front(e, &f, [&](typed_evaluator& x) {
			CHECK(&x == &e);
			++calls;
		});
		CHECK(calls == 1);
		CHECK(e.r == nullptr);
	}

	TEST_CASE("repl is a repl_front") {
		CHECK(std::is_base_of_v<idni::repl_front,
			idni::repl<typed_evaluator>>);
		CHECK(std::is_base_of_v<idni::repl_front,
			idni::repl<front_evaluator>>);
	}
}

TEST_SUITE("repl: the history warnings of a run") {

	TEST_CASE("run gives the warning of each lost history line") {
		const std::string in_path = cleaned("doctest_repl_run_input.tmp");
		std::ofstream(in_path, std::ios::binary) << "a.\nb.\n";
		const int saved = dup_fd(0);
		const int in = open_read(in_path.c_str());
		REQUIRE(saved >= 0);
		REQUIRE(in >= 0);
		REQUIRE(dup2_fd(in, 0) == 0);
		close_fd(in);
		recording_evaluator ev;
		const std::string history = "doctest_repl_history_no_folder/history";
		diagnostics::result<int> run;
		{
			repl<recording_evaluator> r(ev, "> ", { history });
			r.echo = false;
			run = r.run();
		}
		dup2_fd(saved, 0);
		close_fd(saved);
		std::filesystem::remove(in_path);
		CHECK(ev.seen == std::vector<std::string>{ "a.", "b." });
		REQUIRE(run.has_value());
		CHECK(run.value() == 0);
		CHECK_FALSE(run.report().has_error());
		std::ostringstream os;
		run.report().print(os, term::colors(false));
		const std::string text = os.str();
		size_t lost = 0;
		for (size_t p = text.find("Cannot write file");
				p != std::string::npos;
				p = text.find("Cannot write file", p + 1)) ++lost;
		CHECK(lost == 2u);
	}
}

TEST_SUITE("run_repl") {

	// An evaluator that keeps one front end pointer and counts its prompts.
	struct prompting_evaluator {
		repl_front* front = nullptr;
		int prompts = 0;
		std::vector<std::string> seen;
		void reprompt() { ++prompts; front->set_prompt("t> "); }
		diagnostics::result<int> eval(const std::string& s) {
			seen.push_back(s);
			diagnostics::result<int> res;
			res = 0;
			return res;
		}
	};

	TEST_CASE("the line REPL runs, sets the prompt and gives the history warnings") {
		// This test has no FTXUI, so both values of legacy run the line REPL.
		for (const bool legacy : { true, false }) {
			CAPTURE(legacy);
			const std::string in_path = cleaned("doctest_run_repl_input.tmp");
			std::ofstream(in_path, std::ios::binary) << "a.\nb.\n";
			const int saved = dup_fd(0);
			const int in = open_read(in_path.c_str());
			REQUIRE(saved >= 0);
			REQUIRE(in >= 0);
			REQUIRE(dup2_fd(in, 0) == 0);
			close_fd(in);
			prompting_evaluator ev;
			std::ostringstream out;
			auto old = std::cout.rdbuf(out.rdbuf());
			auto run = run_repl(ev, legacy, repl_history_policy{
				"doctest_repl_history_no_folder/history" });
			std::cout.rdbuf(old);
			dup2_fd(saved, 0);
			close_fd(saved);
			std::filesystem::remove(in_path);
			CHECK(ev.prompts >= 1);
			CHECK(ev.seen == std::vector<std::string>{ "a.", "b." });
			REQUIRE(run.has_value());
			CHECK(run.value() == 0);
			CHECK_FALSE(run.report().has_error());
			CHECK_FALSE(run.report().nodes().empty());
		}
	}
}
