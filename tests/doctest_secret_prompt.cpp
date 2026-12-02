// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <type_traits>

#include "utility/secret_prompt.h"
#include "secret_pages_test.h"

#if defined(__linux__) || defined(__APPLE__)
#	include <csignal>
#	include <cstdlib>
#	include <fcntl.h>
#	include <poll.h>
#	include <sstream>
#	include <sys/ioctl.h>
#	include <pthread.h>
#	include <sys/wait.h>
#	include <termios.h>
#	include <thread>
#	include <unistd.h>
#	define SECRET_PROMPT_PTY_TESTS 1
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
}
#endif
