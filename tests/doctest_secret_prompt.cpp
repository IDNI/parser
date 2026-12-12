// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>

#include "utility/secret_prompt.h"
#include "secret_pages_test.h"

#if defined(__linux__) || defined(__APPLE__)
#	include <cerrno>
#	include <csignal>
#	include <cstdlib>
#	include <fcntl.h>
#	include <poll.h>
#	include <sstream>
#	include <sys/ioctl.h>
#	include <sys/resource.h>
#	include <sys/time.h>
#	include <pthread.h>
#	include <sys/wait.h>
#	include <termios.h>
#	include <thread>
#	include <unistd.h>
#	define SECRET_PROMPT_PTY_TESTS 1
#endif
#ifdef __linux__
#	include <cstddef>
#	include <linux/filter.h>
#	include <linux/seccomp.h>
#	include <sys/prctl.h>
#	include <sys/syscall.h>
#endif

using namespace idni;

static_assert(std::is_same_v<decltype(read_secret("")),
	diagnostics::result<secret_bytes>>);

namespace {

const char* input_path = "doctest_secret_prompt_input.tmp";

// stdin reads @p input from a file, so read_secret takes its pipe path.
void stdin_from(const std::string& input, const char* mode = "rb") {
	std::ofstream(input_path, std::ios::binary) << input;
	REQUIRE(std::freopen(input_path, mode, stdin) != nullptr);
}

#ifdef _WIN32
const char* null_device = "NUL";
#else
const char* null_device = "/dev/null";
#endif

// Windows cannot remove a file that stdin still holds open.
struct remove_input {
	~remove_input() {
		(void)std::freopen(null_device, "rb", stdin);
		std::error_code ec;
		std::filesystem::remove(input_path, ec);
	}
};

#ifdef SECRET_PAGES_CAN_FAIL
size_t page_bytes() { return static_cast<size_t>(::sysconf(_SC_PAGESIZE)); }

// Reads the first line of stdin with no block of @p pages pages. The report
// holds no @p part of the secret, and the next read gives the line "next".
void check_no_pages(size_t pages, const char* part) {
	{
		const no_secret_pages none(pages);
		auto r = read_secret("secret: ", 3 * page_bytes());
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_code()
			== diagnostics::code::out_of_memory);
		std::ostringstream os;
		r.report().print(os);
		CHECK(os.str().find(part) == std::string::npos);
	}
	auto next = read_secret("secret: ");
	REQUIRE(next.has_value());
	CHECK(next.value().view() == "next");
}
#endif

} // namespace

TEST_SUITE("read_secret from a pipe") {

	TEST_CASE("the line comes without its line end") {
		remove_input cleanup;
		stdin_from("s3cret\nnext\n");
		auto r = read_secret("secret: ");
		REQUIRE(r.has_value());
		CHECK(r.value().view() == "s3cret");
		CHECK(r.value().size() == 6);
		auto again = read_secret("secret: ");
		REQUIRE(again.has_value());
		CHECK(again.value().view() == "next");
	}

	TEST_CASE("a CR LF line comes without both bytes") {
		remove_input cleanup;
		stdin_from("pass\r\n");
		auto r = read_secret("secret: ");
		REQUIRE(r.has_value());
		CHECK(r.value().view() == "pass");
	}

	TEST_CASE("a CR inside the line stays") {
		remove_input cleanup;
		stdin_from("a\rb\n");
		auto r = read_secret("secret: ");
		REQUIRE(r.has_value());
		CHECK(r.value().view() == "a\rb");
	}

	TEST_CASE("a text mode stream keeps each byte of the secret") {
		remove_input cleanup;
		stdin_from("a\r\r\nab\x1a" "cd\nnext\r\nplain\r\nmore\r\n", "r");
		for (std::string_view want : { "a\r", "ab\x1a" "cd", "next" }) {
			auto r = read_secret("secret: ");
			REQUIRE(r.has_value());
			CHECK(r.value().view() == want);
		}
		// The program reads on in its own mode.
		char line[32] = {};
		REQUIRE(std::fgets(line, sizeof(line), stdin) != nullptr);
#ifdef _WIN32
		CHECK(std::string_view(line) == "plain\n");
#else
		CHECK(std::string_view(line) == "plain\r\n");
#endif
		// The stdio buffer holds this line.
		auto r = read_secret("secret: ");
		REQUIRE(r.has_value());
		CHECK(r.value().view() == "more");
	}

	TEST_CASE("the last line needs no line end") {
		remove_input cleanup;
		stdin_from("tail");
		auto r = read_secret("secret: ");
		REQUIRE(r.has_value());
		CHECK(r.value().view() == "tail");
	}

	TEST_CASE("an empty input gives an empty value") {
		remove_input cleanup;
		stdin_from("");
		auto r = read_secret("secret: ");
		REQUIRE(r.has_value());
		CHECK(r.value().empty());
		CHECK_FALSE(r.report().has_error());
	}

	TEST_CASE("a line longer than the limit is an error and is dropped") {
		remove_input cleanup;
		stdin_from("abcd\nabcde\nnext\n");
		auto fits = read_secret("secret: ", 4);
		REQUIRE(fits.has_value());
		CHECK(fits.value().view() == "abcd");
		auto r = read_secret("secret: ", 4);
		CHECK_FALSE(r.has_value());
		std::ostringstream os;
		r.report().print(os);
		CHECK(os.str().find(parser_strings::messages::secret_too_long)
			!= std::string::npos);
		auto again = read_secret("secret: ", 4);
		REQUIRE(again.has_value());
		CHECK(again.value().view() == "next");
	}

	TEST_CASE("a local copy of a secret byte is wiped at its end") {
		using copy = secret_prompt_detail::wiped<char[8]>;
		alignas(copy) unsigned char storage[sizeof(copy)];
		// volatile, so the writes and the reads stay around the end
		volatile unsigned char* bytes = storage;
		copy* c = ::new (static_cast<void*>(storage)) copy;
		for (size_t i = 0; i != sizeof(copy); ++i) bytes[i] = 'S';
		c->~copy();
		bool zero = true;
		for (size_t i = 0; i != sizeof(copy); ++i)
			zero = zero && bytes[i] == 0;
		CHECK(zero);
	}

	TEST_CASE("a pipe with no line end longer than the limit is an error") {
		remove_input cleanup;
		stdin_from(std::string(5000, 'x'));
		auto r = read_secret("secret: ");
		CHECK_FALSE(r.has_value());
		std::ostringstream os;
		r.report().print(os);
		CHECK(os.str().find(parser_strings::messages::secret_too_long)
			!= std::string::npos);
	}

#ifdef SECRET_PAGES_CAN_FAIL
	TEST_CASE("no page for the first byte is an error and the line is read") {
		remove_input cleanup;
		stdin_from("s3cret\nnext\n");
		check_no_pages(1, "s3cret");
	}

	TEST_CASE("no pages for a growth is an error and the line is read") {
		remove_input cleanup;
		const std::string secret(page_bytes() + 100, 'k');
		stdin_from(secret + "\nnext\n");
		check_no_pages(2, "kkkk");
	}
#endif
}

#ifdef SECRET_PROMPT_PTY_TESTS
namespace {

// A child in its own session with a pseudo terminal as stdin. The test
// writes the keys into the master side.
struct pty_child {
	int master = -1;
	pid_t pid = -1;
	~pty_child() {
		if (pid > 0) {
			pid_t got;
			do got = ::waitpid(pid, nullptr, WNOHANG);
			while (got < 0 && errno == EINTR);
			if (got == 0) { ::kill(pid, SIGKILL); ::waitpid(pid, nullptr, 0); }
		}
		if (master >= 0) ::close(master);
	}
};

struct setup_pipe {
	setup_pipe() { REQUIRE(::pipe(fds) == 0); }
	~setup_pipe() {
		if (fds[0] >= 0) ::close(fds[0]);
		if (fds[1] >= 0) ::close(fds[1]);
	}
	setup_pipe(const setup_pipe&) = delete;
	setup_pipe& operator=(const setup_pipe&) = delete;
	bool send(int code, int system_error = 0) const {
		const int result[2] = { code, system_error };
		ssize_t n;
		do n = ::write(fds[1], result, sizeof(result));
		while (n < 0 && errno == EINTR);
		return n == static_cast<ssize_t>(sizeof(result));
	}
	bool receive() {
		pollfd p{ fds[0], POLLIN, 0 };
		int ready;
		do ready = ::poll(&p, 1, 5000);
		while (ready < 0 && errno == EINTR);
		int result[2] = { -1, 0 };
		ssize_t n = -1;
		if (ready == 1) {
			do n = ::read(fds[0], result, sizeof(result));
			while (n < 0 && errno == EINTR);
		}
		step = result[0], error = result[1];
		return n == static_cast<ssize_t>(sizeof(result)) && step == 0;
	}
	[[noreturn]] void fail(int at) const {
		(void)send(at, errno);
		::_exit(90);
	}
	void close_read() { ::close(fds[0]); fds[0] = -1; }
	void close_write() { ::close(fds[1]); fds[1] = -1; }
	int fds[2] = { -1, -1 };
	int step = -1, error = 0;
};

template <typename F>
void start_on_pty(pty_child& c, F body, bool stderr_on_pty = false) {
	c.master = ::posix_openpt(O_RDWR | O_NOCTTY);
	REQUIRE(c.master >= 0);
	REQUIRE(::grantpt(c.master) == 0);
	REQUIRE(::unlockpt(c.master) == 0);
	const char* name = ::ptsname(c.master);
	REQUIRE(name != nullptr);
	const std::string slave = name;
	setup_pipe setup;
	c.pid = ::fork();
	REQUIRE(c.pid >= 0);
	if (c.pid != 0) {
		setup.close_write();
		const bool ready = setup.receive();
		INFO("PTY setup step=" << setup.step << " errno=" << setup.error);
		REQUIRE(ready);
		return;
	}
	setup.close_read();
	if (::setsid() < 0) setup.fail(1);
	const int s = ::open(slave.c_str(), O_RDWR);
	if (s < 0) setup.fail(2);
#ifdef TIOCSCTTY
	if (::ioctl(s, TIOCSCTTY, 0) != 0) setup.fail(3);
#endif
	if (::dup2(s, STDIN_FILENO) < 0) setup.fail(4);
	const int err = stderr_on_pty ? s : ::open("/dev/null", O_WRONLY);
	if (err < 0 || ::dup2(err, STDERR_FILENO) < 0) setup.fail(5);
	::close(c.master);
	if constexpr (std::is_invocable_v<F, setup_pipe&>) ::_exit(body(setup));
	else {
		if (!setup.send(0)) ::_exit(91);
		setup.close_write();
		::_exit(body());
	}
}

// The master side reads the mode of the slave side.
bool echo_on(int fd) {
	termios t{};
	return ::tcgetattr(fd, &t) == 0 && (t.c_lflag & ECHO) != 0;
}

bool wait_for_echo_off(int master) {
	for (int i = 0; i != 500; ++i) {
		termios mode{};
		if (::tcgetattr(master, &mode) == 0 && !(mode.c_lflag & ECHO))
			return true;
		::usleep(10000);
	}
	return false;
}

// A BSD terminal takes a write while its output is stopped. Linux makes it
// wait.
bool stopped_output_takes_writes(int master) {
	const int slave = ::open(::ptsname(master),
		O_WRONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
	if (slave < 0) return false;
	pollfd p{ slave, POLLOUT, 0 };
	const bool ready = ::poll(&p, 1, 0) == 1;
	::close(slave);
	return ready;
}

// The wait status of the child, or -1 when it runs past 5 seconds.
int wait_for(pty_child& c) {
	for (int i = 0; i != 500; ++i) {
		int status = 0;
		const pid_t got = ::waitpid(c.pid, &status, WNOHANG);
		if (got == c.pid) { c.pid = -1; return status; }
		::usleep(10000);
	}
	return -1;
}

// A BSD pty keeps output until the master reads it, so a tcdrain of the
// child waits for this read.
int wait_reading(pty_child& c, std::string& out) {
	char buf[256];
	pollfd p{ c.master, POLLIN, 0 };
	const auto read_some = [&](int timeout_ms) {
		if (::poll(&p, 1, timeout_ms) <= 0) return false;
		const ssize_t n = ::read(c.master, buf, sizeof(buf));
		if (n <= 0) return false;
		out.append(buf, static_cast<size_t>(n));
		return true;
	};
	const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (std::chrono::steady_clock::now() < end) {
		int status = 0;
		if (::waitpid(c.pid, &status, WNOHANG) == c.pid) {
			c.pid = -1;
			while (read_some(100)) {}
			return status;
		}
		read_some(10);
	}
	return -1;
}

// NO_MUTANT: pty_child and wait_for_stopped guard signals to owned children.
bool wait_for_stopped(pty_child& c, int sig) {
	for (int i = 0; i != 500; ++i) {
		int status = 0;
		const pid_t got = ::waitpid(c.pid, &status, WUNTRACED | WNOHANG);
		if (got == c.pid) {
			if (WIFSTOPPED(status)) return WSTOPSIG(status) == sig;
			c.pid = -1;
			return false;
		}
		if (got < 0 && errno != EINTR) {
			if (errno == ECHILD) c.pid = -1;
			return false;
		}
		::usleep(10000);
	}
	return false;
}

std::string output_of(int master) {
	std::string out;
	char buf[256];
	pollfd p{ master, POLLIN, 0 };
	while (::poll(&p, 1, 100) > 0) {
		const ssize_t n = ::read(master, buf, sizeof(buf));
		if (n <= 0) break;
		out.append(buf, static_cast<size_t>(n));
	}
	return out;
}

bool cancelled(const diagnostics::result<secret_bytes>& r) {
	std::ostringstream os;
	r.report().print(os);
	return !r.has_value() && os.str().find(
		parser_strings::messages::answer_cancelled) != std::string::npos;
}

volatile std::sig_atomic_t program_saw_sigint = 0;
volatile std::sig_atomic_t program_saw_signal = 0;

bool has_message(const diagnostics::result<secret_bytes>& r,
	std::string_view message)
{
	std::ostringstream os;
	r.report().print(os);
	return os.str().find(message) != std::string::npos;
}

bool write_all(int fd, const std::string& text) {
	for (size_t done = 0; done < text.size();) {
		const ssize_t n = ::write(fd, text.data() + done,
			text.size() - done);
		if (n <= 0) return false;
		done += static_cast<size_t>(n);
	}
	return true;
}

// The exit code of a child that reads a line of @p size bytes with the
// limit @p max_size: 0 for the whole line, 1 for secret_too_long. The
// terminal has the mode flags @p input_off and @p local_off off.
int exit_code_of_line(size_t size, size_t max_size, tcflag_t input_off = 0,
	tcflag_t local_off = 0, const std::string& end = "\n")
{
	pty_child c;
	start_on_pty(c, [=] {
		termios mode{};
		if (::tcgetattr(STDIN_FILENO, &mode) != 0) return 4;
		mode.c_iflag &= ~input_off;
		mode.c_lflag &= ~local_off;
		if (::tcsetattr(STDIN_FILENO, TCSANOW, &mode) != 0) return 5;
		auto r = read_secret("secret: ", max_size);
		if (r.has_value())
			return r.value().view() == std::string(size, 'x') ? 0 : 2;
		return has_message(r, parser_strings::messages::secret_too_long)
			? 1 : 3;
	});
	REQUIRE(wait_for_echo_off(c.master));
	REQUIRE(write_all(c.master, std::string(size, 'x') + end));
	const int status = wait_for(c);
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

bool wait_for_echo_on(int master) {
	for (int i = 0; i != 5000; ++i) {
		if (echo_on(master)) return true;
		::usleep(1000);
	}
	return false;
}

// Reads the master into @p out until it holds @p text @p count times.
bool wait_for_text(int master, std::string& out, std::string_view text,
	size_t count = 1, int tries = 100)
{
	for (int i = 0; i != tries; ++i) {
		size_t found = 0;
		for (size_t at = 0; (at = out.find(text, at)) != std::string::npos;
				at += text.size())
			++found;
		if (found >= count) return true;
		pollfd p{ master, POLLIN, 0 };
		char buf[256];
		if (::poll(&p, 1, 100) <= 0) continue;
		const ssize_t n = ::read(master, buf, sizeof(buf));
		if (n <= 0) return false;
		out.append(buf, static_cast<size_t>(n));
	}
	return false;
}

// macOS canonical input holds at most 1024 bytes.
constexpr size_t canonical_line_size = 512;

// The next line that the program reads is "cmd".
bool next_line_is_cmd() {
	char line[64] = {};
	const ssize_t n = ::read(STDIN_FILENO, line, sizeof(line) - 1);
	return n > 0 && std::string_view(line) == "cmd\n";
}

bool keep_input_on_signals() {
	termios mode{};
	if (::tcgetattr(STDIN_FILENO, &mode) != 0) return false;
	mode.c_lflag |= NOFLSH;
	return ::tcsetattr(STDIN_FILENO, TCSANOW, &mode) == 0;
}

// A child that acts as a shell: it runs @p body as a job and calls
// @p stopped with the job when it stops. Then it continues the job in the
// foreground. Its exit code is the code of @p stopped or of the job.
template <typename F, typename G>
void start_job_on_pty(pty_child& c, F body, G stopped) {
	start_on_pty(c, [=](setup_pipe& setup) {
		std::signal(SIGTTOU, SIG_IGN);
		setup_pipe job_setup;
		const pid_t job = ::fork();
		if (job < 0) setup.fail(10);
		if (job == 0) {
			job_setup.close_read();
			setup.close_write();
			// The shell sets the group too. On macOS a call can fail when
			// the group is already set, so only a wrong group is a fault.
			if (::setpgid(0, 0) != 0 && ::getpgrp() != ::getpid())
				job_setup.fail(11);
			if (::tcsetpgrp(STDIN_FILENO, ::getpid()) != 0)
				job_setup.fail(12);
			std::signal(SIGTTOU, SIG_DFL);
			if (!job_setup.send(0)) ::_exit(91);
			job_setup.close_write();
			::_exit(body());
		}
		pty_child owned_job;
		owned_job.pid = job;
		job_setup.close_write();
		if (::setpgid(job, job) != 0) {
			const int err = errno;
			if (::getpgid(job) != job) {
				(void)setup.send(13, err);
				return 60;
			}
		}
		if (!job_setup.receive()) {
			(void)setup.send(job_setup.step, job_setup.error);
			return 60;
		}
		if (!setup.send(0)) return 60;
		setup.close_write();
		int status = 0;
		if (::waitpid(job, &status, WUNTRACED) != job) return 61;
		if (!WIFSTOPPED(status)) { owned_job.pid = -1; return 62; }
		if (::tcsetpgrp(STDIN_FILENO, ::getpgrp()) != 0) return 65;
		if (const int rc = stopped(job); rc != 0) {
			::kill(-job, SIGKILL);
			return rc;
		}
		if (::tcsetpgrp(STDIN_FILENO, job) != 0) return 66;
		if (::kill(-job, SIGCONT) != 0) return 67;
		if (::waitpid(job, &status, 0) != job) return 63;
		owned_job.pid = -1;
		return WIFEXITED(status) ? WEXITSTATUS(status) : 64;
	}, true);
}

int read_hunter2() {
	auto r = read_secret("secret: ");
	return r.has_value() && r.value().view() == "hunter2"
		&& echo_on(STDIN_FILENO) ? 0 : 1;
}

int read_on_thread() {
	int rc = 1;
	std::thread([&rc] { rc = read_hunter2(); }).join();
	return rc;
}

// bash sets its own terminal mode when a job stops.
bool turn_echo_on() {
	termios mode{};
	if (::tcgetattr(STDIN_FILENO, &mode) != 0) return false;
	mode.c_lflag |= ECHO;
	return ::tcsetattr(STDIN_FILENO, TCSANOW, &mode) == 0;
}

#ifdef __linux__
#ifdef __NR_fcntl64
constexpr int fcntl_call = __NR_fcntl64;
#else
constexpr int fcntl_call = __NR_fcntl;
#endif

// From here on, the kernel refuses each system call @p call whose argument
// @p index is @p value.
bool refuse_call(int call, unsigned index, int value) {
	const auto arg = static_cast<unsigned>(offsetof(seccomp_data, args))
		+ index * 8;
	sock_filter code[] = {
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			static_cast<unsigned>(call), 0, 3),
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS, arg),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			static_cast<unsigned>(value), 0, 1),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
	};
	sock_fprog program{ static_cast<unsigned short>(std::size(code)), code };
	return ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0
		&& ::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0;
}

// The typed part with each byte one higher. No process of the test holds
// the part itself in one piece.
constexpr std::string_view hidden_part = "R[KXW";
volatile char hidden_step = 1;
char part_byte(size_t i) {
	return static_cast<char>(hidden_part[i] - hidden_step);
}

bool type_part(int master) {
	for (size_t i = 0; i != hidden_part.size(); ++i)
		if (!write_all(master, std::string(1, part_byte(i)))) return false;
	return true;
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

} // namespace

TEST_SUITE("read_secret from a terminal") {

	TEST_CASE("the keys do not echo and the echo comes back") {
		pty_child c;
		start_on_pty(c, [] {
			auto r = read_secret("secret: ");
			return r.has_value() && r.value().view() == "abc"
				&& echo_on(STDIN_FILENO) ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(::write(c.master, "abc\n", 4) == 4);
		const int status = wait_for(c);
		REQUIRE(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 0);
		CHECK(output_of(c.master).find("abc") == std::string::npos);
	}

	TEST_CASE("Ctrl-C cancels, gives the echo back and reaches the program") {
		pty_child c;
		start_on_pty(c, [] {
			std::signal(SIGINT, [](int) { program_saw_sigint = 1; });
			auto r = read_secret("secret: ");
			return cancelled(r) && echo_on(STDIN_FILENO)
				&& program_saw_sigint == 1 ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(::write(c.master, "ab\x03", 3) == 3);
		const int status = wait_for(c);
		REQUIRE(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 0);
	}

	TEST_CASE("a signal that another thread takes still cancels the read") {
		pty_child c;
		start_on_pty(c, [] {
			std::signal(SIGINT, [](int) { program_saw_sigint = 1; });
			// The reading thread blocks SIGINT, so the kernel gives it
			// to the other thread and the read gets no EINTR.
			sigset_t block;
			sigemptyset(&block);
			sigaddset(&block, SIGINT);
			::pthread_sigmask(SIG_BLOCK, &block, nullptr);
			std::thread other([] {
				::usleep(300000);
				::kill(::getpid(), SIGINT);
			});
			sigset_t none;
			sigemptyset(&none);
			std::thread unblocked([&none] {
				::pthread_sigmask(SIG_SETMASK, &none, nullptr);
				// a signal ends one sleep
				for (int i = 0; i != 200 && program_saw_sigint == 0; ++i)
					::usleep(10000);
			});
			auto r = read_secret("secret: ");
			for (int i = 0; i != 200 && program_saw_sigint == 0; ++i)
				::usleep(10000);
			other.join();
			unblocked.join();
			return cancelled(r) && echo_on(STDIN_FILENO)
				&& program_saw_sigint == 1 ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		const int status = wait_for(c);
		REQUIRE(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 0);
	}

	TEST_CASE("Ctrl-C with the default action ends the process with the echo") {
		pty_child c;
		start_on_pty(c, [] {
			std::signal(SIGINT, SIG_DFL);
			(void)read_secret("secret: ");
			return 2;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(::write(c.master, "\x03", 1) == 1);
		const int status = wait_for(c);
		REQUIRE(WIFSIGNALED(status));
		CHECK(WTERMSIG(status) == SIGINT);
		CHECK(echo_on(c.master));
	}

	TEST_CASE("SIGTERM, SIGHUP and SIGQUIT cancel and reach the program") {
		for (int sig : { SIGTERM, SIGHUP, SIGQUIT }) {
			CAPTURE(sig);
			pty_child c;
			start_on_pty(c, [sig] {
				std::signal(sig, [](int s) { program_saw_signal = s; });
				auto r = read_secret("secret: ");
				return cancelled(r) && echo_on(STDIN_FILENO)
					&& program_saw_signal == sig ? 0 : 1;
			});
			REQUIRE(wait_for_echo_off(c.master));
			REQUIRE(::kill(c.pid, sig) == 0);
			const int status = wait_for(c);
			REQUIRE(WIFEXITED(status));
			CHECK(WEXITSTATUS(status) == 0);
		}
	}

	TEST_CASE("SIGTERM, SIGHUP and SIGQUIT end the process with the echo") {
		for (int sig : { SIGTERM, SIGHUP, SIGQUIT }) {
			CAPTURE(sig);
			pty_child c;
			start_on_pty(c, [sig] {
				// SIGQUIT writes no core file here
				const rlimit no_core{ 0, 0 };
				if (::setrlimit(RLIMIT_CORE, &no_core) != 0) return 3;
				std::signal(sig, SIG_DFL);
				(void)read_secret("secret: ");
				return 2;
			});
			REQUIRE(wait_for_echo_off(c.master));
			REQUIRE(::kill(c.pid, sig) == 0);
			const int status = wait_for(c);
			REQUIRE(WIFSIGNALED(status));
			CHECK(WTERMSIG(status) == sig);
			CHECK(echo_on(c.master));
		}
	}

	TEST_CASE("a signal ends the process when the output is stopped") {
		// Ctrl-S comes after the prompt or before it. Before it, the read
		// runs on a thread, and the main thread takes the signal.
		for (int sig : { SIGTERM, SIGHUP }) for (bool before : { false, true }) {
			CAPTURE(sig);
			CAPTURE(before);
			pty_child c;
			start_on_pty(c, [sig, before] {
				std::signal(sig, SIG_DFL);
				if (before) ::usleep(300000);
				if (before) return read_on_thread();
				return read_hunter2();
			}, true);
			std::string screen;
			if (before) {
				REQUIRE(write_all(c.master, "\x13"));
				REQUIRE(wait_for_echo_off(c.master));
				// the time for the write of the prompt
				::usleep(200000);
			} else {
				REQUIRE(wait_for_text(c.master, screen, "secret: "));
				REQUIRE(write_all(c.master, "\x13"));
				::usleep(200000);
			}
			REQUIRE(::kill(c.pid, sig) == 0);
			const int status = wait_for(c);
			REQUIRE(WIFSIGNALED(status));
			CHECK(WTERMSIG(status) == sig);
			CHECK(echo_on(c.master));
		}
	}

	TEST_CASE("a signal in a stopped prompt loses no prompt and no output") {
		for (int sig : { SIGSTOP, SIGUSR1 }) {
			CAPTURE(sig);
			const auto start = std::chrono::steady_clock::now();
			std::ostringstream trace;
			const auto mark = [&](const char* event) {
				const auto elapsed = std::chrono::steady_clock::now() - start;
				trace << event << " us=" << std::chrono::duration_cast<
					std::chrono::microseconds>(elapsed).count() << '\n';
			};
			INFO("prompt trace: " << trace.str());
			pty_child c;
			start_on_pty(c, [] {
				// no SA_RESTART
				struct sigaction sa{};
				sa.sa_handler = [](int) {};
				::sigaction(SIGUSR1, &sa, nullptr);
				::usleep(300000);
				const int rc = read_hunter2();
				const bool good = std::cerr.good() && !std::ferror(stderr);
				std::cerr << "later" << std::endl;
				return good ? rc : 2;
			}, true);
			REQUIRE(write_all(c.master, "\x13"));
			REQUIRE(wait_for_echo_off(c.master));
			::usleep(200000);
			const bool taken = stopped_output_takes_writes(c.master);
			trace << "taken=" << taken << '\n';
			mark("signal send");
			REQUIRE(::kill(c.pid, sig) == 0);
			if (sig == SIGSTOP) {
				REQUIRE(wait_for_stopped(c, SIGSTOP));
				mark("stop observed");
				mark("resume send");
				REQUIRE(::kill(c.pid, SIGCONT) == 0);
			}
			::usleep(200000);
			mark("output resume send");
			REQUIRE(write_all(c.master, "\x11"));
			std::string screen;
			REQUIRE(wait_for_text(c.master, screen, "secret: "));
			mark("prompt observed");
			REQUIRE(write_all(c.master, "hunter2\n"));
			CHECK(wait_for_text(c.master, screen, "later"));
			size_t prompts = 0;
			for (size_t at = 0; (at = screen.find("secret: ", at))
					!= std::string::npos; at += 8) ++prompts;
			trace << "prompts=" << prompts << '\n';
			mark("output observed");
			// A resume asks again after a prompt that the terminal took.
			CHECK(prompts == (sig == SIGSTOP && taken ? 2u : 1u));
			CHECK(wait_for(c) == 0);
			CHECK(screen.find("hunter2") == std::string::npos);
		}
	}

	TEST_CASE("a prompt that cannot be written leaves std::cerr as it is") {
		for (bool throws : { false, true }) for (bool bad : { false, true }) {
			CAPTURE(throws);
			CAPTURE(bad);
			pty_child c;
			start_on_pty(c, [throws, bad] {
				const int null = ::open("/dev/null", O_RDONLY);
				if (null < 0 || ::dup2(null, STDERR_FILENO) < 0) return 4;
				if (bad) std::cerr.setstate(std::ios_base::badbit);
				else if (throws) std::cerr.exceptions(std::ios_base::badbit);
				const int rc = read_hunter2();
				if (rc != 0) return rc;
				if (std::ferror(stderr)) return 2;
				return std::cerr.bad() == bad ? 0 : 3;
			});
			REQUIRE(wait_for_echo_off(c.master));
			REQUIRE(write_all(c.master, "hunter2\n"));
			CHECK(wait_for(c) == 0);
		}
	}

	TEST_CASE("a closed stderr does not stop the read") {
		// 1: the write end of the wake pipe gets number 2, 2: the read end
		for (int first : { 1, 2 }) {
			CAPTURE(first);
			pty_child c;
			start_on_pty(c, [first] {
				for (int fd = first; fd != 3; ++fd) ::close(fd);
				const int rc = read_hunter2();
				return rc != 0 ? rc : std::cerr.good() ? 0 : 3;
			});
			REQUIRE(wait_for_echo_off(c.master));
			REQUIRE(write_all(c.master, "hunter2\n"));
			CHECK(wait_for(c) == 0);
		}
	}

	TEST_CASE("a failed std::cerr of the program shows no prompt") {
		pty_child c;
		start_on_pty(c, [] {
			std::cerr.setstate(std::ios_base::failbit);
			const int rc = read_hunter2();
			return std::cerr.fail() ? rc : 2;
		}, true);
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(write_all(c.master, "hunter2\n"));
		CHECK(wait_for(c) == 0);
		CHECK(output_of(c.master).find("secret") == std::string::npos);
	}

	TEST_CASE("the output of the program comes before the prompt") {
		pty_child c;
		start_on_pty(c, [] {
			struct late : std::stringbuf {
				int sync() override {
					// the flush comes with the echo on
					if (echo_on(STDIN_FILENO))
						std::cerr.rdbuf()->sputn("first ", 6);
					return 0;
				}
			} buf;
			std::ostream tied(&buf);
			std::cerr.tie(&tied);
			const int rc = read_hunter2();
			std::cerr.tie(nullptr);
			return rc;
		}, true);
		std::string screen;
		REQUIRE(wait_for_text(c.master, screen, "secret: "));
		CHECK(screen.find("first secret: ") != std::string::npos);
		REQUIRE(write_all(c.master, "hunter2\n"));
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("the echo is off when the prompt shows") {
		for (int i = 0; i != 50; ++i) {
			pty_child c;
			start_on_pty(c, [] { return read_hunter2(); }, true);
			std::string screen;
			REQUIRE(wait_for_text(c.master, screen, "secret: "));
			CHECK_FALSE(echo_on(c.master));
			REQUIRE(write_all(c.master, "hunter2\n"));
			CHECK(wait_for(c) == 0);
			CHECK((screen + output_of(c.master)).find("hunter2")
				== std::string::npos);
		}
	}

	TEST_CASE("after a signal no typed byte reaches the next read") {
		for (int sig : { SIGTERM, SIGHUP, SIGINT }) {
			CAPTURE(sig);
			pty_child c;
			start_on_pty(c, [sig] {
				std::signal(sig, [](int s) { program_saw_signal = s; });
				if (!keep_input_on_signals()) return 2;
				if (!cancelled(read_secret("secret: "))) return 3;
				return next_line_is_cmd() ? 0 : 1;
			});
			REQUIRE(wait_for_echo_off(c.master));
			REQUIRE(write_all(c.master, "hunter"));
			// The line discipline takes the bytes first.
			::usleep(100000);
			if (sig == SIGINT) REQUIRE(write_all(c.master, "\x03"));
			else REQUIRE(::kill(c.pid, sig) == 0);
			REQUIRE(wait_for_echo_on(c.master));
			REQUIRE(write_all(c.master, "cmd\n"));
			CHECK(wait_for(c) == 0);
		}
	}

	TEST_CASE("after an end of input no typed byte reaches the next read") {
		constexpr size_t size = canonical_line_size;
		pty_child c;
		start_on_pty(c, [] {
			auto r = read_secret("secret: ");
			if (!r.has_value() || r.value().size() != size) return 2;
			return next_line_is_cmd() ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		// The rest is there long before the read ends.
		REQUIRE(write_all(c.master, std::string(size, 'x') + "\x04\x04rest"));
		REQUIRE(wait_for_echo_on(c.master));
		REQUIRE(write_all(c.master, "cmd\n"));
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("after a line over the limit no typed byte stays") {
		pty_child c;
		start_on_pty(c, [] {
			auto r = read_secret("secret: ", 4);
			if (!has_message(r, parser_strings::messages::secret_too_long))
				return 2;
			return next_line_is_cmd() ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(write_all(c.master,
			std::string(canonical_line_size, 'x') + "\nrest"));
		REQUIRE(wait_for_echo_on(c.master));
		REQUIRE(write_all(c.master, "cmd\n"));
		CHECK(wait_for(c) == 0);
	}

#ifdef SECRET_PAGES_CAN_FAIL
	TEST_CASE("after a line with no page no typed byte stays") {
		pty_child c;
		start_on_pty(c, [] {
			{
				const no_secret_pages none(1);
				auto r = read_secret("secret: ");
				if (!has_message(r, parser_strings::messages
						::secret_out_of_memory))
					return 2;
			}
			return next_line_is_cmd() ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(write_all(c.master, "abc\nrest"));
		REQUIRE(wait_for_echo_on(c.master));
		REQUIRE(write_all(c.master, "cmd\n"));
		CHECK(wait_for(c) == 0);
	}
#endif

	TEST_CASE("a signal in the middle of a piped line loses no byte") {
		for (bool no_block : { false, true }) {
			CAPTURE(no_block);
			int fds[2];
			REQUIRE(::pipe(fds) == 0);
			const pid_t pid = ::fork();
			REQUIRE(pid >= 0);
			if (pid == 0) {
				::dup2(fds[0], STDIN_FILENO);
				::close(fds[1]);
				const int null = ::open("/dev/null", O_WRONLY);
				if (null >= 0) ::dup2(null, STDERR_FILENO);
				if (no_block) ::fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK);
				// no SA_RESTART
				struct sigaction sa{};
				sa.sa_handler = [](int s) { program_saw_signal = s; };
				::sigaction(SIGUSR1, &sa, nullptr);
				auto first = read_secret("secret: ");
				auto second = read_secret("secret: ");
				::_exit(first.has_value() && second.has_value()
					&& first.value().view() == "hunter2"
					&& second.value().view() == "second"
					&& program_saw_signal == SIGUSR1 ? 0 : 1);
			}
			::close(fds[0]);
			::usleep(200000);
			CHECK(write_all(fds[1], "hun"));
			::usleep(200000);
			::kill(pid, SIGUSR1);
			::usleep(200000);
			// the last line has no LF, so an error flag that stays shows
			CHECK(write_all(fds[1], "ter2\nsecond"));
			::close(fds[1]);
			int status = 0;
			REQUIRE(::waitpid(pid, &status, 0) == pid);
			CHECK(status == 0);
		}
	}

	TEST_CASE("each of two signals reaches the program") {
		for (bool term_handled : { false, true }) {
			CAPTURE(term_handled);
			pty_child c;
			start_on_pty(c, [term_handled] {
				std::signal(SIGINT, [](int) { program_saw_sigint = 1; });
				std::signal(SIGTERM, SIG_DFL);
				if (term_handled) std::signal(SIGTERM,
					[](int s) { program_saw_signal = s; });
				if (!cancelled(read_secret("secret: "))) return 2;
				return program_saw_sigint == 1
					&& program_saw_signal == SIGTERM ? 0 : 1;
			});
			REQUIRE(wait_for_echo_off(c.master));
			// The signals of a stopped process come together.
			REQUIRE(::kill(c.pid, SIGSTOP) == 0);
			REQUIRE(wait_for_stopped(c, SIGSTOP));
			REQUIRE(::kill(c.pid, SIGTERM) == 0);
			REQUIRE(::kill(c.pid, SIGINT) == 0);
			REQUIRE(::kill(c.pid, SIGCONT) == 0);
			const int status = wait_for(c);
			if (term_handled) CHECK(status == 0);
			else {
				REQUIRE(WIFSIGNALED(status));
				CHECK(WTERMSIG(status) == SIGTERM);
			}
			CHECK(echo_on(c.master));
		}
	}

	TEST_CASE("a signal that the reading thread blocks ends the process") {
		pty_child c;
		start_on_pty(c, [] {
			std::signal(SIGTERM, SIG_DFL);
			// a signal ends one sleep
			std::thread([] { for (;;) ::usleep(100000); }).detach();
			sigset_t block;
			sigemptyset(&block);
			sigaddset(&block, SIGTERM);
			::pthread_sigmask(SIG_BLOCK, &block, nullptr);
			(void)read_secret("secret: ");
			::usleep(1000000);
			return 2;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(::kill(c.pid, SIGTERM) == 0);
		const int status = wait_for(c);
		REQUIRE(WIFSIGNALED(status));
		CHECK(WTERMSIG(status) == SIGTERM);
		CHECK(echo_on(c.master));
	}

	TEST_CASE("a handler that runs after the read gives the signal on") {
		auto* old = std::signal(SIGTERM,
			[](int s) { program_saw_signal = s; });
		program_saw_signal = 0;
		secret_prompt_detail::on_prompt_signal(SIGTERM);
		CHECK(program_saw_signal == SIGTERM);
		std::signal(SIGTERM, old);
	}

	TEST_CASE("Ctrl-Z is a byte of the line and changes no mode") {
		for (bool ignored : { false, true }) {
			CAPTURE(ignored);
			pty_child c;
			start_on_pty(c, [ignored] {
				std::signal(SIGTSTP, ignored ? SIG_IGN : SIG_DFL);
				termios before{}, after{};
				if (::tcgetattr(STDIN_FILENO, &before) != 0) return 2;
				auto r = read_secret("secret: ");
				if (::tcgetattr(STDIN_FILENO, &after) != 0) return 3;
				return r.has_value() && r.value().view() == "hun\x1ater"
					&& before.c_cc[VSUSP] == after.c_cc[VSUSP] ? 0 : 1;
			}, true);
			std::string screen;
			REQUIRE(wait_for_text(c.master, screen, "secret: "));
			bool shown = false;
			for (char key : std::string("hun\x1ater")) {
				REQUIRE(write_all(c.master, std::string(1, key)));
				for (int i = 0; i != 20; ++i) {
					shown = shown || echo_on(c.master);
					::usleep(500);
				}
			}
			CHECK_FALSE(shown);
			REQUIRE(write_all(c.master, "\n"));
			CHECK(wait_for(c) == 0);
			CHECK((screen + output_of(c.master)).find("ter")
				== std::string::npos);
		}
	}

	TEST_CASE("a stop and a continue show no secret and ask again one time") {
		for (int sig : { SIGSTOP, SIGTSTP }) for (bool thread : { false, true }) {
			CAPTURE(sig);
			CAPTURE(thread);
			pty_child c;
			start_job_on_pty(c, [thread] {
				std::signal(SIGTSTP, SIG_DFL);
				return thread ? read_on_thread() : read_hunter2();
			}, [](pid_t) { return turn_echo_on() ? 0 : 70; });
			std::string screen;
			REQUIRE(wait_for_text(c.master, screen, "secret: "));
			const pid_t job = ::tcgetpgrp(c.master);
			REQUIRE(job > 0);
			REQUIRE(::kill(job, sig) == 0);
			REQUIRE(wait_for_text(c.master, screen, "secret: ", 2));
			CHECK_FALSE(echo_on(c.master));
			REQUIRE(write_all(c.master, "hunter2\n"));
			CHECK(wait_for(c) == 0);
			screen += output_of(c.master);
			CHECK(screen.find("hunter2") == std::string::npos);
			CHECK(screen.find("secret: ", screen.find("secret: ",
				screen.find("secret: ") + 1) + 1) == std::string::npos);
		}
	}

	TEST_CASE("a handler of the program for SIGTSTP runs one time") {
		for (bool thread : { false, true }) {
			CAPTURE(thread);
			pty_child c;
			start_on_pty(c, [thread] {
				program_saw_signal = 0;
				std::signal(SIGTSTP, [](int) {
					program_saw_signal = program_saw_signal + 1;
				});
				const int rc = thread ? read_on_thread() : read_hunter2();
				return rc == 0 && program_saw_signal == 1 ? 0 : 1;
			}, true);
			std::string screen;
			REQUIRE(wait_for_text(c.master, screen, "secret: "));
			REQUIRE(::kill(c.pid, SIGTSTP) == 0);
			CHECK_FALSE(wait_for_text(c.master, screen, "secret: ", 2, 5));
			REQUIRE(write_all(c.master, "hunter2\n"));
			CHECK(wait_for(c) == 0);
		}
	}

	TEST_CASE("a line that came with the echo on is no secret") {
		pty_child c;
		start_on_pty(c, [] { return read_hunter2(); }, true);
		std::string screen;
		REQUIRE(wait_for_text(c.master, screen, "secret: "));
		termios mode{};
		REQUIRE(::tcgetattr(c.master, &mode) == 0);
		mode.c_lflag |= ECHO;
		REQUIRE(::tcsetattr(c.master, TCSANOW, &mode) == 0);
		REQUIRE(write_all(c.master, "shown\nrest"));
		REQUIRE(wait_for_text(c.master, screen, "secret: ", 2));
		CHECK_FALSE(echo_on(c.master));
		REQUIRE(write_all(c.master, "hunter2\n"));
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("bg stops the read again and changes no terminal mode") {
		for (bool thread : { false, true }) {
			CAPTURE(thread);
			pty_child c;
			start_job_on_pty(c, [thread] {
				return thread ? read_on_thread() : read_hunter2();
			}, [](pid_t job) {
				if (!turn_echo_on()) return 70;
				::kill(-job, SIGCONT);
				int status = 0;
				if (::waitpid(job, &status, WUNTRACED) != job) return 71;
				if (!WIFSTOPPED(status)) return 72;
				if (WSTOPSIG(status) != SIGTTOU) return 73;
				return echo_on(STDIN_FILENO) ? 0 : 74;
			});
			std::string screen;
			REQUIRE(wait_for_text(c.master, screen, "secret: "));
			REQUIRE(::kill(::tcgetpgrp(c.master), SIGSTOP) == 0);
			REQUIRE(wait_for_text(c.master, screen, "secret: ", 2));
			// a SIGCONT handler on another thread can ask one more time
			::usleep(200000);
			REQUIRE(write_all(c.master, "hunter2\n"));
			CHECK(wait_for(c) == 0);
		}
	}

	TEST_CASE("a background process that cannot stop cancels the read") {
		// SIGTTOU with no default action lets it change the terminal
		enum { ignored, handled, blocked };
		for (int how : { ignored, handled, blocked }) {
			CAPTURE(how);
			pty_child c;
			start_job_on_pty(c, [how] {
				if (how == ignored) std::signal(SIGTTOU, SIG_IGN);
				if (how == handled) std::signal(SIGTTOU, [](int) {});
				sigset_t block;
				sigemptyset(&block);
				sigaddset(&block, SIGTTOU);
				if (how == blocked)
					::pthread_sigmask(SIG_BLOCK, &block, nullptr);
				auto r = read_secret("secret: ");
				std::ostringstream os;
				r.report().print(os);
				using messages = parser_strings::messages;
				// the echo is on, so there is no warning about it
				return os.str().find(messages::answer_cancelled)
						!= std::string::npos
					&& os.str().find(messages::secret_echo_stays)
						== std::string::npos ? 5 : 6;
			}, [](pid_t job) {
				// the mode and the line of the foreground program
				if (!keep_input_on_signals() || !turn_echo_on()) return 70;
				pollfd p{ STDIN_FILENO, POLLIN, 0 };
				if (::poll(&p, 1, 5000) != 1) return 71;
				::kill(-job, SIGCONT);
				int status = 0;
				if (::waitpid(job, &status, WUNTRACED) != job) return 72;
				if (!WIFEXITED(status) || WEXITSTATUS(status) != 5) {
					std::fprintf(stderr,
						"job status=%d WIFSTOPPED=%d WSTOPSIG=%d "
						"WIFSIGNALED=%d WTERMSIG=%d WIFEXITED=%d "
						"WEXITSTATUS=%d getpgrp=%ld tcgetpgrp=%ld\n",
						status, WIFSTOPPED(status),
						WIFSTOPPED(status) ? WSTOPSIG(status) : -1,
						WIFSIGNALED(status),
						WIFSIGNALED(status) ? WTERMSIG(status) : -1,
						WIFEXITED(status),
						WIFEXITED(status) ? WEXITSTATUS(status) : -1,
						static_cast<long>(::getpgrp()),
						static_cast<long>(::tcgetpgrp(STDIN_FILENO)));
					// macOS can drop this line at the exit, the exit code stays
					if (WIFSTOPPED(status)) return 100 + WSTOPSIG(status);
					if (WIFSIGNALED(status)) return 81;
					return 73;
				}
				termios now{};
				if (::tcgetattr(STDIN_FILENO, &now) != 0) return 74;
				if (!(now.c_lflag & ECHO) || !(now.c_lflag & NOFLSH))
					return 75;
				return next_line_is_cmd() ? 80 : 76;
			});
			std::string screen;
			REQUIRE(wait_for_text(c.master, screen, "secret: "));
			REQUIRE(::kill(::tcgetpgrp(c.master), SIGSTOP) == 0);
			REQUIRE(wait_for_echo_on(c.master));
			REQUIRE(write_all(c.master, "cmd\n"));
			std::string trace;
			const int status = wait_reading(c, trace);
			INFO((std::string("status=") + std::to_string(status)
				+ " trace=" + trace));
			REQUIRE(WIFEXITED(status));
			CHECK(WEXITSTATUS(status) == 80);
		}
	}

	TEST_CASE("a read that the background reaches stops at the foreground check") {
		pty_child c;
		start_on_pty(c, [](setup_pipe& setup) {
			std::signal(SIGTTOU, SIG_IGN);
			setup_pipe job_setup;
			const pid_t job = ::fork();
			if (job < 0) setup.fail(10);
			if (job == 0) {
				job_setup.close_read();
				setup.close_write();
				// The shell sets the group too. On macOS a call can fail when
				// the group is already set, so only a wrong group is a fault.
				if (::setpgid(0, 0) != 0 && ::getpgrp() != ::getpid())
					job_setup.fail(11);
				if (::tcsetpgrp(STDIN_FILENO, ::getpid()) != 0)
					job_setup.fail(12);
				std::signal(SIGTTOU, SIG_DFL);
				if (!job_setup.send(0)) ::_exit(91);
				job_setup.close_write();
				::_exit(read_hunter2());
			}
			pty_child owned_job;
			owned_job.pid = job;
			job_setup.close_write();
			if (::setpgid(job, job) != 0) {
				const int err = errno;
				if (::getpgid(job) != job) {
					(void)setup.send(13, err);
					return 60;
				}
			}
			if (!job_setup.receive()) {
				(void)setup.send(job_setup.step, job_setup.error);
				return 60;
			}
			if (!setup.send(0)) return 60;
			setup.close_write();
			// the job waits in its read, and no SIGCONT tells it the change
			if (!wait_for_echo_off(STDIN_FILENO)) return 70;
			::usleep(200000);
			if (::tcsetpgrp(STDIN_FILENO, ::getpgrp()) != 0) return 71;
			int status = 0;
			if (::waitpid(job, &status, WUNTRACED) != job) return 72;
			if (!WIFSTOPPED(status)) { owned_job.pid = -1; return 73; }
			return WSTOPSIG(status) == SIGTTOU ? 0 : 100 + WSTOPSIG(status);
		}, true);
		std::string screen;
		REQUIRE(wait_for_text(c.master, screen, "secret: "));
		const pid_t job = ::tcgetpgrp(c.master);
		for (int i = 0; i != 500 && ::tcgetpgrp(c.master) == job; ++i)
			::usleep(10000);
		REQUIRE(::tcgetpgrp(c.master) != job);
		REQUIRE(write_all(c.master, "x\n"));
		const int status = wait_for(c);
		REQUIRE(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 0);
	}

	TEST_CASE("a background read of another terminal stops with SIGTTIN") {
		using namespace secret_prompt_detail;
		pty_child in, other;
		for (pty_child* p : { &in, &other }) {
			p->master = ::posix_openpt(O_RDWR | O_NOCTTY);
			REQUIRE(p->master >= 0);
			REQUIRE(::grantpt(p->master) == 0);
			REQUIRE(::unlockpt(p->master) == 0);
		}
		const std::string in_name = ::ptsname(in.master);
		const std::string other_name = ::ptsname(other.master);
		setup_pipe ready;
		other.pid = ::fork();
		REQUIRE(other.pid >= 0);
		if (other.pid == 0) {
			// the shell: stdin is a terminal that does not control it
			ready.close_read();
			if (::setsid() < 0) ready.fail(1);
			const int ctty = ::open(other_name.c_str(), O_RDWR);
			if (ctty < 0) ready.fail(2);
#ifdef TIOCSCTTY
			if (::ioctl(ctty, TIOCSCTTY, 0) != 0) ready.fail(3);
#endif
			const int s = ::open(in_name.c_str(), O_RDWR | O_NOCTTY);
			if (s < 0 || ::dup2(s, STDIN_FILENO) < 0) ready.fail(4);
			const pid_t job = ::fork();
			if (job < 0) ready.fail(5);
			if (job == 0) {
				if (::setpgid(0, 0) != 0) ready.fail(6);
				terminal_prompt t;
				if (!t.ok || !t.stdin_terminal) ready.fail(7);
				const int own = t.fd;
				t.fd = ctty;
				t.stdin_terminal = same_terminal_as_stdin(ctty);
				if (t.stdin_terminal) ready.fail(8);
				if (!ready.send(0)) ::_exit(91);
				char ch = 0;
				const int n = t.read_byte(ch, 5000);
				t.fd = own;
				::_exit(n == read_failed ? 20 : 21);
			}
			ready.close_write();
			int status = 0;
			if (::waitpid(job, &status, WUNTRACED) != job) ::_exit(60);
			int rc = WIFEXITED(status) ? WEXITSTATUS(status) : 61;
			if (WIFSTOPPED(status)) {
				rc = WSTOPSIG(status) == SIGTTIN ? 0 : 100 + WSTOPSIG(status);
				::kill(job, SIGKILL);
				::waitpid(job, nullptr, 0);
			}
			::_exit(rc);
		}
		ready.close_write();
		const bool started = ready.receive();
		INFO("setup step=" << ready.step << " errno=" << ready.error);
		REQUIRE(started);
		REQUIRE(write_all(other.master, "x\n"));
		const int status = wait_for(other);
		REQUIRE(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 0);
	}

	TEST_CASE("a read with a mode of the caller keeps that mode") {
		pty_child c;
		start_job_on_pty(c, [] {
			using namespace secret_prompt_detail;
			termios raw{};
			if (::tcgetattr(STDIN_FILENO, &raw) != 0) return 2;
			raw.c_lflag &= ~static_cast<tcflag_t>(ECHO | ICANON);
			raw.c_cc[VMIN] = 0, raw.c_cc[VTIME] = 1;
			// the terminal has another mode before the read
			char c1 = 0;
			terminal_prompt t(raw);
			if (!t.ok || t.take_echo_off() != read_got) return 4;
			termios now{};
			if (::tcgetattr(STDIN_FILENO, &now) != 0) return 2;
			if (now.c_lflag & ICANON) return 3;
			if (t.read_byte(c1, 10) != read_none) return 5;
			std::cerr << "ready" << std::flush;
			if (t.read_byte(c1) != read_restart) return 6;
			if (t.ask_again() != read_got || echo_on(STDIN_FILENO)) return 7;
			std::cerr << "ready" << std::flush;
			return t.read_byte(c1) == read_got && c1 == 'k' ? 0 : 8;
		}, [](pid_t) { return turn_echo_on() ? 0 : 70; });
		std::string screen;
		REQUIRE(wait_for_text(c.master, screen, "ready"));
		REQUIRE(::kill(::tcgetpgrp(c.master), SIGSTOP) == 0);
		REQUIRE(wait_for_text(c.master, screen, "ready", 2));
		REQUIRE(write_all(c.master, "k"));
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a prompt with no reader ends the process with the echo on") {
		for (bool ignored : { false, true }) {
			CAPTURE(ignored);
			pty_child c;
			start_on_pty(c, [ignored] {
				std::signal(SIGPIPE, ignored ? SIG_IGN : SIG_DFL);
				int fds[2];
				if (::pipe(fds) != 0) return 2;
				::close(fds[0]);
				::dup2(fds[1], STDERR_FILENO);
				return read_hunter2();
			});
			if (ignored) {
				REQUIRE(wait_for_echo_off(c.master));
				REQUIRE(write_all(c.master, "hunter2\n"));
				CHECK(wait_for(c) == 0);
			} else {
				const int status = wait_for(c);
				REQUIRE(WIFSIGNALED(status));
				CHECK(WTERMSIG(status) == SIGPIPE);
			}
			CHECK(echo_on(c.master));
		}
	}

	TEST_CASE("an alarm ends the process with the echo on") {
		for (bool ignored : { false, true }) {
			CAPTURE(ignored);
			pty_child c;
			start_on_pty(c, [ignored] {
				std::signal(SIGALRM, ignored ? SIG_IGN : SIG_DFL);
				::alarm(1);
				return read_hunter2();
			});
			REQUIRE(wait_for_echo_off(c.master));
			if (ignored) {
				::usleep(1200000);
				REQUIRE(write_all(c.master, "hunter2\n"));
				CHECK(wait_for(c) == 0);
			} else {
				const int status = wait_for(c);
				REQUIRE(WIFSIGNALED(status));
				CHECK(WTERMSIG(status) == SIGALRM);
			}
			CHECK(echo_on(c.master));
		}
	}

	TEST_CASE("a timer with a handler does not end the read") {
		pty_child c;
		start_on_pty(c, [] {
			program_saw_signal = 0;
			std::signal(SIGALRM, [](int s) { program_saw_signal = s; });
			const itimerval each{ { 0, 20000 }, { 0, 20000 } };
			if (::setitimer(ITIMER_REAL, &each, nullptr) != 0) return 2;
			const int rc = read_hunter2();
			return rc == 0 && program_saw_signal == SIGALRM ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(write_all(c.master, "hun"));
		::usleep(300000);
		REQUIRE(write_all(c.master, "ter2\n"));
		CHECK(wait_for(c) == 0);
		CHECK(echo_on(c.master));
	}

	TEST_CASE("a SIGPIPE with a handler does not end the read") {
		pty_child c;
		start_on_pty(c, [] {
			program_saw_signal = 0;
			std::signal(SIGPIPE, [](int s) { program_saw_signal = s; });
			int fds[2];
			if (::pipe(fds) != 0) return 2;
			::close(fds[0]);
			::dup2(fds[1], STDERR_FILENO);
			const int rc = read_hunter2();
			return rc == 0 && program_saw_signal == SIGPIPE ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(write_all(c.master, "hunter2\n"));
		CHECK(wait_for(c) == 0);
		CHECK(echo_on(c.master));
	}

	TEST_CASE("a process out of the foreground warns about echo and rest") {
		pty_child c;
		start_on_pty(c, [] {
			std::signal(SIGTTOU, SIG_IGN);
			const pid_t job = ::fork();
			if (job < 0) return 60;
			if (job == 0) {
				::setpgid(0, 0);
				::tcsetpgrp(STDIN_FILENO, ::getpid());
				std::signal(SIGTERM, [](int s) { program_saw_signal = s; });
				auto r = read_secret("secret: ");
				std::ostringstream os;
				r.report().print(os);
				using messages = parser_strings::messages;
				::_exit(!r.has_value()
					&& os.str().find(messages::secret_echo_stays)
						!= std::string::npos
					&& os.str().find(messages::secret_rest_stays)
						!= std::string::npos ? 0 : 1);
			}
			if (!wait_for_echo_off(STDIN_FILENO)) return 61;
			// the time for the typed bytes
			::usleep(300000);
			::tcsetpgrp(STDIN_FILENO, ::getpgrp());
			::kill(job, SIGTERM);
			int status = 0;
			if (::waitpid(job, &status, 0) != job) return 62;
			// the background process changes no mode and drops no byte
			if (echo_on(STDIN_FILENO)) return 63;
			std::cerr << "job ended" << std::flush;
			char line[64] = {};
			if (::read(STDIN_FILENO, line, sizeof(line) - 1) < 0) return 64;
			if (std::string_view(line) != "huncmd\n") return 65;
			return status == 0 ? 0 : 66;
		}, true);
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(write_all(c.master, "hun"));
		std::string screen;
		REQUIRE(wait_for_text(c.master, screen, "job ended"));
		REQUIRE(write_all(c.master, "cmd\n"));
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a read that never took the terminal gives no warning") {
		pty_child c;
		start_on_pty(c, [] {
			// the job never is in the foreground and cannot stop
			std::signal(SIGTTOU, SIG_IGN);
			const pid_t job = ::fork();
			if (job < 0) return 60;
			if (job == 0) {
				::setpgid(0, 0);
				auto r = read_secret("secret: ");
				std::ostringstream os;
				r.report().print(os);
				using messages = parser_strings::messages;
				::_exit(os.str().find(messages::answer_cancelled)
						!= std::string::npos
					&& os.str().find(messages::secret_rest_stays)
						== std::string::npos
					&& os.str().find(messages::secret_echo_stays)
						== std::string::npos ? 0 : 1);
			}
			int status = 0;
			if (::waitpid(job, &status, 0) != job) return 62;
			return status == 0 ? 0 : 64;
		});
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a read of a terminal leaves no descriptor open") {
		pty_child c;
		start_on_pty(c, [] {
			const auto open_count = [] {
				int n = 0;
				for (int fd = 0; fd != 256; ++fd)
					if (::fcntl(fd, F_GETFD) != -1) ++n;
				return n;
			};
			const int before = open_count();
			const int rc = read_hunter2();
			return rc != 0 ? rc : open_count() == before ? 0 : 2;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(write_all(c.master, "hunter2\n"));
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a restart drops the part of the line that was read") {
		// 3000 bytes two times go over the limit, when the size stays
		for (const std::string& part : { std::string("hun"),
				std::string(3000, 'x') }) {
			const std::string whole(part.size(), 'y');
			CAPTURE(part.size());
			setup_pipe typed, consumed;
			pty_child c;
			start_on_pty(c, [&typed, &consumed, whole] {
				termios raw{};
				if (::tcgetattr(STDIN_FILENO, &raw) != 0) return 2;
				raw.c_lflag &= ~static_cast<tcflag_t>(ICANON);
				raw.c_cc[VMIN] = 1, raw.c_cc[VTIME] = 0;
				if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return 3;
				bool acknowledged = false;
				std::thread observer([&] {
					if (!typed.receive()) return;
					for (int i = 0; i != 500; ++i) {
						int unread = -1;
						if (::ioctl(STDIN_FILENO, FIONREAD, &unread) != 0) return;
						if (unread == 0) {
							acknowledged = consumed.send(0);
							return;
						}
						::usleep(10000);
					}
				});
				auto r = read_secret("secret: ");
				observer.join();
				return acknowledged && r.has_value()
					&& r.value().view() == whole ? 0 : 1;
			}, true);
			std::string screen;
			REQUIRE(wait_for_text(c.master, screen, "secret: "));
			REQUIRE(write_all(c.master, part));
			REQUIRE(typed.send(0));
			REQUIRE(consumed.receive());
			REQUIRE(::kill(c.pid, SIGSTOP) == 0);
			REQUIRE(wait_for_stopped(c, SIGSTOP));
			REQUIRE(::kill(c.pid, SIGCONT) == 0);
			REQUIRE(wait_for_text(c.master, screen, "secret: ", 2));
			REQUIRE(write_all(c.master, whole + "\n"));
			CHECK(wait_for(c) == 0);
		}
	}

	TEST_CASE("a signal ends a read that waits for the foreground") {
		pty_child c;
		start_job_on_pty(c, [] {
			std::signal(SIGTERM, [](int s) { program_saw_signal = s; });
			// back to the shell, so the read starts in the background
			std::signal(SIGTTOU, SIG_IGN);
			::tcsetpgrp(STDIN_FILENO, ::getppid());
			std::signal(SIGTTOU, SIG_DFL);
			return cancelled(read_secret("secret: "))
				&& program_saw_signal == SIGTERM ? 5 : 6;
		}, [](pid_t job) {
			::kill(job, SIGTERM);
			::kill(job, SIGCONT);
			int status = 0;
			if (::waitpid(job, &status, WUNTRACED) != job) return 70;
			return WIFEXITED(status) && WEXITSTATUS(status) == 5 ? 80 : 71;
		});
		const int status = wait_for(c);
		REQUIRE(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 80);
	}

	TEST_CASE("the read does not block and leaves stdin as it is") {
		pty_child c;
		start_on_pty(c, [] {
			using namespace secret_prompt_detail;
			const int flags = ::fcntl(STDIN_FILENO, F_GETFL);
			int own = -1;
			{
				terminal_prompt t;
				own = t.fd;
				if (!t.ok || own == STDIN_FILENO) return 2;
				if (!(::fcntl(own, F_GETFL) & O_NONBLOCK)) return 3;
				if (!(::fcntl(own, F_GETFD) & FD_CLOEXEC)) return 4;
				if (::fcntl(STDIN_FILENO, F_GETFL) != flags) return 5;
			}
			return ::fcntl(own, F_GETFD) == -1 ? 0 : 6;
		});
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a terminal that goes away gives no part of the secret") {
		pty_child c;
		start_on_pty(c, [] {
			std::signal(SIGHUP, SIG_IGN);
			::ioctl(STDIN_FILENO, TIOCNOTTY);
			termios raw{};
			if (::tcgetattr(STDIN_FILENO, &raw) != 0) return 2;
			raw.c_lflag &= ~static_cast<tcflag_t>(ICANON);
			raw.c_cc[VMIN] = 1, raw.c_cc[VTIME] = 0;
			if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return 3;
			if (read_secret("secret: ").has_value()) return 1;
			// the program asks again
			return has_message(read_secret("secret: "),
				parser_strings::messages::secret_read_failed) ? 0 : 4;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(write_all(c.master, "hun"));
		::usleep(100000);
		::close(c.master);
		c.master = -1;
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("the bytes before a hangup are read, then the read fails") {
		pty_child c;
		start_on_pty(c, [] {
			using namespace secret_prompt_detail;
			int fds[2];
			if (::pipe(fds) != 0) return 2;
			terminal_prompt t;
			if (!t.ok || t.take_echo_off() != read_got) return 3;
			if (::write(fds[1], "k", 1) != 1) return 4;
			::close(fds[1]);
			// a pipe with no writer reports POLLHUP, as a lost terminal does
			const int own = t.fd;
			t.fd = fds[0];
			char ch = 0;
			const int first = t.read_byte(ch, 1000);
			const int second = t.read_byte(ch, 1000);
			t.fd = own;
			::close(fds[0]);
			return first == read_got && ch == 'k' && second == read_failed
				? 0 : 5;
		});
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a closed stdin gives no empty secret") {
		pty_child c;
		start_on_pty(c, [] {
			// stdio knows the end of the input from before
			const int null = ::open("/dev/null", O_RDONLY);
			if (null < 0 || ::dup2(null, STDIN_FILENO) < 0) return 2;
			if (std::fgetc(stdin) != EOF) return 3;
			::close(STDIN_FILENO);
			return has_message(read_secret("secret: "),
				parser_strings::messages::secret_read_failed) ? 0 : 1;
		});
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a master side on stdin is read through stdin") {
		pty_child c;
		start_on_pty(c, [] {
			const int m = ::posix_openpt(O_RDWR | O_NOCTTY);
			if (m < 0 || ::grantpt(m) != 0 || ::unlockpt(m) != 0) return 2;
			const int s = ::open(::ptsname(m), O_RDWR | O_NOCTTY);
			if (s < 0) return 3;
			if (::isatty(m) == 0) return 0; // a pipe on this system
			if (::dup2(m, STDIN_FILENO) < 0) return 4;
			bool wrote = false;
			std::thread writer([&] {
				if (wait_for_echo_off(m)) wrote = write_all(s, "hunter2\n");
			});
			::alarm(4);
			auto r = read_secret("secret: ");
			writer.join();
			// the slave side can turn the LF into CR LF
			return wrote && r.has_value() && r.value().view() == "hunter2"
				? 0 : 1;
		});
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a terminal with no line mode ends at Enter for each VMIN") {
		for (int vmin : { 0, 1, 5 }) for (int vtime : { 0, 1 }) {
			CAPTURE(vmin);
			CAPTURE(vtime);
			pty_child c;
			start_on_pty(c, [=] {
				termios raw{}, now{};
				if (::tcgetattr(STDIN_FILENO, &raw) != 0) return 2;
				raw.c_lflag &= ~static_cast<tcflag_t>(ICANON);
				raw.c_cc[VMIN] = static_cast<cc_t>(vmin);
				raw.c_cc[VTIME] = static_cast<cc_t>(vtime);
				if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return 3;
				const int rc = read_hunter2();
				if (::tcgetattr(STDIN_FILENO, &now) != 0) return 4;
				if (now.c_cc[VMIN] != vmin || now.c_cc[VTIME] != vtime)
					return 5;
				return rc;
			});
			REQUIRE(wait_for_echo_off(c.master));
			REQUIRE(write_all(c.master, "hun"));
			::usleep(100000);
			REQUIRE(write_all(c.master, "ter2\n"));
			CHECK(wait_for(c) == 0);
		}
	}

	TEST_CASE("the end of a prompt object gives the echo back") {
		pty_child c;
		start_on_pty(c, [] {
			using namespace secret_prompt_detail;
			{
				terminal_prompt t;
				if (!t.ok || t.take_echo_off() != read_got) return 2;
				if (echo_on(STDIN_FILENO)) return 3;
			}
			return echo_on(STDIN_FILENO) ? 0 : 1;
		});
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("the limit of the caller stays when it is lower") {
		CHECK(exit_code_of_line(100, 100) == 0);
		CHECK(exit_code_of_line(101, 100) == 1);
	}

#ifdef __linux__
	TEST_CASE("a line that the terminal can cut is an error") {
		const size_t whole = 4094;
		CHECK(exit_code_of_line(whole, 4096) == 0);
		CHECK(exit_code_of_line(whole + 1, 4096) == 1);
		CHECK(exit_code_of_line(4200, 4096) == 1);
		// a CR that the terminal keeps is a byte of the line too
		CHECK(exit_code_of_line(4093, 4096, ICRNL, 0, "\r\n") == 0);
		CHECK(exit_code_of_line(4094, 4096, ICRNL, 0, "\r\n") == 1);
	}

	TEST_CASE("a terminal with no line mode cuts no line") {
		CHECK(exit_code_of_line(4096, 4096, 0, ICANON) == 0);
		CHECK(exit_code_of_line(4097, 4096, 0, ICANON) == 1);
	}

	TEST_CASE("a cancelled part is wiped when the program gets the signal") {
		for (bool raw : { true, false }) {
			CAPTURE(raw);
			pty_child c;
			start_on_pty(c, [raw] {
				std::signal(SIGTERM, [](int) {
					part_in_handler = memory_holds_part();
				});
				termios mode{};
				if (::tcgetattr(STDIN_FILENO, &mode) != 0) return 2;
				if (raw) mode.c_lflag &= ~static_cast<tcflag_t>(ICANON);
				if (::tcsetattr(STDIN_FILENO, TCSANOW, &mode) != 0) return 3;
				auto r = read_secret("secret: ");
				if (!cancelled(r)) return 4;
				if (part_in_handler != 0) return 5;
				// the search finds a part that is there
				secret_bytes held;
				for (size_t i = 0; i != hidden_part.size(); ++i)
					if (!held.try_push_back(part_byte(i))) return 7;
				return memory_holds_part() == 1 ? 0 : 6;
			});
			REQUIRE(wait_for_echo_off(c.master));
			REQUIRE(type_part(c.master));
			if (!raw) REQUIRE(write_all(c.master, "\x04"));
			// The read takes the part before the signal.
			::usleep(200000);
			REQUIRE(::kill(c.pid, SIGTERM) == 0);
			const int status = wait_for(c);
			REQUIRE(WIFEXITED(status));
			CHECK(WEXITSTATUS(status) == 0);
		}
	}

	TEST_CASE("a flush that fails gives a warning") {
		pty_child c;
		start_on_pty(c, [] {
			std::signal(SIGTERM, [](int s) { program_saw_signal = s; });
			if (!refuse_call(__NR_ioctl, 1, TCFLSH)) return 2;
			auto r = read_secret("secret: ");
			return !r.has_value() && has_message(r,
				parser_strings::messages::secret_rest_stays) ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(::kill(c.pid, SIGTERM) == 0);
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a terminal that cannot open again is read through stdin") {
		pty_child c;
		start_on_pty(c, [] {
			// O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC
			const int flags = O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC;
			if (!refuse_call(__NR_openat, 2, flags)) return 2;
			if (secret_prompt_detail::terminal_prompt().fd != STDIN_FILENO)
				return 3;
			return read_hunter2();
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(write_all(c.master, "hunter2\n"));
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("an error before the echo change writes no prompt") {
		pty_child c;
		start_on_pty(c, [] {
			if (!refuse_call(__NR_rt_sigaction, 0, SIGTERM)) return 3;
			return read_secret("secret: ").has_value() ? 1 : 0;
		}, true);
		// all output up to the exit, so no time limit decides the check
		std::string screen;
		const int status = wait_reading(c, screen);
		CHECK(screen.find("secret: ") == std::string::npos);
		CHECK(status == 0);
	}

	// Runs only in the job that the case below starts.
	TEST_CASE("job of a shell") {
		if (!std::getenv("IDNI_SECRET_JOB")) return;
		const int rc = read_hunter2();
		std::cout << "job gave " << rc << std::endl;
		::_exit(rc);
	}

	TEST_CASE("an echo that does not come back gives a warning") {
		pty_child c;
		start_on_pty(c, [] {
			// from the signal on, the kernel refuses a mode change:
			// TCSETS, and TCSETS2 of a newer libc
			std::signal(SIGUSR1, [](int) {
				refuse_call(__NR_ioctl, 1, TCSETS);
				refuse_call(__NR_ioctl, 1, 0x402C542B);
				program_saw_signal = 1;
			});
			auto r = read_secret("secret: ");
			return r.has_value() && has_message(r,
				parser_strings::messages::secret_echo_stays) ? 0 : 1;
		});
		REQUIRE(wait_for_echo_off(c.master));
		REQUIRE(::kill(c.pid, SIGUSR1) == 0);
		::usleep(100000);
		REQUIRE(write_all(c.master, "abc\n"));
		CHECK(wait_for(c) == 0);
	}

	TEST_CASE("a stop and fg in bash show no secret") {
		const char* bash = "/bin/bash";
		if (::access(bash, X_OK) != 0) return;
		const std::string exe = std::filesystem::read_symlink(
			"/proc/self/exe").string();
		pty_child c;
		start_on_pty(c, [=] {
			::dup2(STDIN_FILENO, STDOUT_FILENO);
			::setenv("LC_ALL", "C", 1);
			::setenv("HISTFILE", "", 1);
			// the default prompt of root ends in "# "
			::setenv("PS1", "$ ", 1);
			::setenv("IDNI_SECRET_JOB", "1", 1);
			::execl(bash, bash, "--norc", "--noprofile", "-i",
				static_cast<char*>(nullptr));
			return 90;
		}, true);
		std::string screen;
		REQUIRE(wait_for_text(c.master, screen, "$ "));
		REQUIRE(write_all(c.master, "'" + exe + "' -tc='job of a shell'\r"));
		REQUIRE(wait_for_text(c.master, screen, "secret: "));
		REQUIRE(::kill(::tcgetpgrp(c.master), SIGTSTP) == 0);
		REQUIRE(wait_for_text(c.master, screen, "Stopped"));
		REQUIRE(write_all(c.master, "fg\r"));
		REQUIRE(wait_for_text(c.master, screen, "secret: ", 2));
		REQUIRE(write_all(c.master, "hunter2\r"));
		CHECK(wait_for_text(c.master, screen, "job gave 0"));
		CHECK((screen + output_of(c.master)).find("hunter2")
			== std::string::npos);
	}

	TEST_CASE("a handler that cannot be set fails the read with the echo on") {
		pty_child c;
		start_on_pty(c, [] {
			for (int sig : { SIGINT, SIGHUP }) std::signal(sig, SIG_IGN);
			if (!refuse_call(__NR_rt_sigaction, 0, SIGTERM)) return 3;
			auto r = read_secret("secret: ");
			// SIGINT comes before the refused signal, SIGHUP after it
			for (int sig : { SIGINT, SIGHUP }) {
				struct sigaction now{};
				if (::sigaction(sig, nullptr, &now) != 0) return 4;
				if (now.sa_handler != SIG_IGN) return 5;
			}
			return !r.has_value() && has_message(r,
					parser_strings::messages::secret_signals_unwatched)
				&& echo_on(STDIN_FILENO) ? 0 : 1;
		});
		const int status = wait_for(c);
		REQUIRE(WIFEXITED(status));
		CHECK(WEXITSTATUS(status) == 0);
	}

	TEST_CASE("a wake pipe that cannot be made fails the read") {
		for (int refused : { -1, F_GETFL, F_SETFD, F_SETFL }) {
			CAPTURE(refused);
			pty_child c;
			start_on_pty(c, [refused] {
				// -1: no new descriptor, so there is no pipe
				const rlimit none{ 0, 0 };
				if (refused < 0 ? ::setrlimit(RLIMIT_NOFILE, &none) != 0
						: !refuse_call(fcntl_call, 1, refused))
					return 3;
				auto r = read_secret("secret: ");
				return !r.has_value() && has_message(r,
						parser_strings::messages::secret_signals_unwatched)
					&& echo_on(STDIN_FILENO) ? 0 : 1;
			});
			const int status = wait_for(c);
			REQUIRE(WIFEXITED(status));
			CHECK(WEXITSTATUS(status) == 0);
		}
	}
#endif
}
#endif
