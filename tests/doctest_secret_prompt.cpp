// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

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
void stdin_from(const std::string& input) {
	std::ofstream(input_path, std::ios::binary) << input;
	REQUIRE(std::freopen(input_path, "rb", stdin) != nullptr);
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
		if (pid > 0) { ::kill(pid, SIGKILL); ::waitpid(pid, nullptr, 0); }
		if (master >= 0) ::close(master);
	}
};

template <typename F>
void start_on_pty(pty_child& c, F body) {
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
	const int null = ::open("/dev/null", O_WRONLY);
	if (null >= 0) ::dup2(null, STDERR_FILENO);
	::close(c.master);
	::_exit(body());
}

// The master side reads the mode of the slave side.
bool echo_on(int fd) {
	termios t{};
	return ::tcgetattr(fd, &t) == 0 && (t.c_lflag & ECHO) != 0;
}

bool wait_for_echo_off(int master) {
	for (int i = 0; i != 500; ++i) {
		if (!echo_on(master)) return true;
		::usleep(10000);
	}
	return false;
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
				::usleep(600000);
			});
			auto r = read_secret("secret: ");
			other.join();
			unblocked.join();
			return cancelled(r) && echo_on(STDIN_FILENO) ? 0 : 1;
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
