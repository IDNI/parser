// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <atomic>
#include <cassert>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <limits>
#include <streambuf>
#include <string>
#include <string_view>
#include <thread>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <signal.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#endif

#include "format/json/json.h"
#include "utility/diagnostics.h"
#include "utility/repl_ftxui.h"
#include "utility/tree.h"
#include "secret_pages_test.h"

using namespace std::chrono_literals;

#ifdef __linux__
#include <sys/ioctl.h>
// repl_slow_keys.cpp
extern "C" int fixture_slow_keys;
extern "C" int fixture_hold_threads;
extern "C" const int fixture_can_hold_threads;
extern "C" int fixture_cr_columns, fixture_cr_lines;
extern "C" void fixture_change_size();
extern "C" const unsigned long fixture_tiocgwinsz;
const unsigned long fixture_tiocgwinsz = TIOCGWINSZ;
#endif

// The stdout of the screen. From arm() until the dialog draws, each write
// of the loop thread posts a typed line. FTXUI writes between the start of
// the dialog and the stop of its key thread, so a line stands in the queue.
struct key_injector : std::streambuf {
	explicit key_injector(std::streambuf* out)
		: out_(out), loop_(std::this_thread::get_id()) {}
	void arm() {
		screen_ = ftxui::ScreenInteractive::Active();
		armed_.store(screen_ != nullptr, std::memory_order_release);
	}
protected:
	int_type overflow(int_type c) override {
		return traits_type::eq_int_type(c, traits_type::eof())
			? out_->pubsync(), traits_type::not_eof(c)
			: out_->sputc(traits_type::to_char_type(c));
	}
	std::streamsize xsputn(const char* s, std::streamsize n) override {
		const std::streamsize written = out_->sputn(s, n);
		if (std::this_thread::get_id() == loop_
				&& armed_.load(std::memory_order_acquire)) {
			if (std::string_view(s, static_cast<size_t>(n)).find("Secret:")
					!= std::string_view::npos)
				armed_.store(false, std::memory_order_release);
			else {
				screen_->PostEvent(ftxui::Event::Character("leaked"));
				screen_->PostEvent(ftxui::Event::Return);
			}
		}
		return written;
	}
	int sync() override { return out_->pubsync(); }
private:
	std::streambuf* out_;
	std::thread::id loop_;
	ftxui::ScreenInteractive* screen_ = nullptr;
	std::atomic<bool> armed_{ false };
};

struct slow_evaluator {
	idni::repl_front* front = nullptr;
	// the number of the question, so a test tells two equal answers apart
	int asks = 0;
	int thread_evals = 0;
	key_injector* injector = nullptr;
	std::string prompt = "test> ";
	std::string continuation = "...> ";

	void reprompt() {
		front->set_prompt(prompt);
		front->set_continuation_prompt(continuation);
	}

	const char* stop_text() { return front->stop_requested() ? "yes" : "no"; }

	void print_report(const idni::diagnostics::report& rep) const {
		rep.print(std::cerr, idni::term::colors(false));
	}

	// Asks for a secret that gets no block of @p pages pages.
	void ask_with_no_pages([[maybe_unused]] size_t pages) {
#ifdef SECRET_PAGES_CAN_FAIL
		const no_secret_pages none(pages);
		auto secret = front->ask_secret("Secret: ");
		std::cout << "no pages: " << (secret.has_value() ? "a value"
			: secret.report().first_error_code()
				== idni::diagnostics::code::out_of_memory
			? "out of memory" : "another error") << "\n";
#else
		std::cout << "no pages: not here\n";
#endif
	}

	idni::diagnostics::result<int> eval(const std::string& text) {
		idni::diagnostics::result<int> result;
		if (text == "slow") {
			std::cout << "complete line\n";
			std::this_thread::sleep_for(400ms);
			std::cout << "partial output";
			std::this_thread::sleep_for(200ms);
			result = 0;
		} else if (text == "late") {
			// a new prompt before the end, as an evaluator that reprompts
			std::cout << "late output\n";
			front->set_prompt("late> ");
			// The test creates late.gate in the working folder after it saw
			// the evaluation run. The 10 s bound ends a test that never does.
			const auto end = std::chrono::steady_clock::now() + 10s;
			while (!std::filesystem::exists("late.gate")
					&& std::chrono::steady_clock::now() < end)
				std::this_thread::sleep_for(10ms);
			result = 0;
		} else if (text == "ask") {
			auto answer = front->ask_yes_no("Sure? ");
			++asks;
			if (!answer.has_value())
				std::cout << "answer: none, stop: " << stop_text()
					<< ", ask " << asks << "\n";
			else std::cout << "answer: "
				<< (answer.value() ? "yes" : "no") << "\n";
			result = 0;
		} else if (text == "secret" || text == "slow secret"
				|| text == "queued secret" || text == "two secrets") {
			// a test types keys before the dialog of "slow secret" opens
			if (text == "slow secret") std::this_thread::sleep_for(1s);
			if (text == "queued secret" && injector) injector->arm();
			for (int i = text == "two secrets" ? 2 : 1; i != 0; --i) {
				auto secret = front->ask_secret("Secret: ");
				if (!secret.has_value())
					std::cout << "secret: none, stop: " << stop_text()
						<< "\n";
				else std::cout << "secret: " << secret.value().size()
					<< " bytes, " << (secret.value().view() == "hunter2"
						? "matches" : "differs") << "\n";
			}
			result = 0;
		} else if (text == "no page" || text == "no growth") {
			ask_with_no_pages(text == "no page" ? 1 : 2);
			result = 0;
		} else if (text == "loop") {
			// a step of 50 ms gives a test 5 s to stop it
			std::cout << "loop start, stop: " << stop_text() << "\n";
			int step = 0;
			while (step < 100 && !front->stop_requested()) {
				std::this_thread::sleep_for(50ms);
				if (++step == 1) std::cout << "loop step 1\n";
			}
			std::cout << (step < 100 ? "loop stopped" : "loop done")
				<< "\n";
			result = 0;
		} else if (text == "spin") {
			// It does not read the stop request. The test creates spin.gate,
			// and the 30 s bound ends a test that never does.
			const auto end = std::chrono::steady_clock::now() + 30s;
			while (!std::filesystem::exists("spin.gate")
					&& std::chrono::steady_clock::now() < end)
				std::this_thread::sleep_for(10ms);
			result = 0;
		} else if (text == "thread") {
			thread_local bool seen = false;
			std::cout << "thread: " << (thread_evals++ == 0 ? "first"
				: seen ? "same" : "new") << "\n";
			seen = true;
			result = 0;
		} else if (text == "check") {
			std::cout << "stop: " << stop_text() << "\n";
			result = 0;
		} else if (text == "fail") {
			// a failed statement of an evaluator with stop_on_error
			std::cout << "failed: " << text << "\n";
			result.error(idni::diagnostics::code::runtime_error,
				"the statement fail failed");
		} else if (text == "narrow") {
			// the size of --size-at-cr, before the loop draws again
			std::cout << "narrow output\n";
#ifdef __linux__
			fixture_change_size();
#endif
			result = 0;
		} else if (text.ends_with("incomplete")) result = 2;
		else if (text == "quit") {
			std::cout << "Quit.\n";
			result = 1;
		} else {
			std::cout << "evaluated: " << text << "\n";
			result = 0;
		}
		return result;
	}
};

// Prints every byte of stdin as two hex digits, so a test sees what a pipe
// delivers, a byte order mark included.
int print_stdin_hex() {
#ifdef _WIN32
	// text mode would turn CR LF into LF and stop at a Ctrl-Z byte
	_setmode(_fileno(stdin), _O_BINARY);
#endif
	const char* digits = "0123456789abcdef";
	std::string out;
	for (int c; (c = std::getchar()) != EOF; ) {
		if (!out.empty()) out += ' ';
		out += digits[(c >> 4) & 0xf];
		out += digits[c & 0xf];
	}
	std::cout << out << "\n";
	return 0;
}

#ifndef _WIN32
// Drops the unread keys in a process that is not in the foreground.
int drop_in_background() {
	const pid_t job = ::fork();
	if (job == 0) {
		::setpgid(0, 0);
		::_exit(idni::drop_unread_keys() ? 1 : 0);
	}
	int status = 0;
	if (job < 0 || ::waitpid(job, &status, 0) != job) return 1;
	std::cout << (status == 0 ? "the keys can stay\n" : "no keys stay\n");
	return 0;
}

// The SIGHUP handler of a host program. The mode tells if the screen gave
// the terminal back before the handler ran.
std::atomic<int> host_hangups{ 0 };
std::atomic<bool> host_saw_raw{ false };
void on_host_hangup(int) {
	termios now{};
	if (::tcgetattr(STDIN_FILENO, &now) == 0 && !(now.c_lflag & ICANON))
		host_saw_raw = true;
	++host_hangups;
}

void print_host_hangups() {
	std::cout << "host hangups: " << host_hangups << ", raw: "
		<< (host_saw_raw ? "yes" : "no") << std::endl;
}
#endif

#ifdef __linux__
// A field of struct winsize is an unsigned short, and 0 means no size.
bool read_size_field(std::string_view& text, int& value) {
	unsigned long n = 0;
	const auto [end, error] = std::from_chars(text.data(),
		text.data() + text.size(), n);
	if (error != std::errc() || n == 0
			|| n > std::numeric_limits<unsigned short>::max())
		return false;
	value = static_cast<int>(n);
	text.remove_prefix(static_cast<size_t>(end - text.data()));
	return true;
}

bool read_size_at_cr(std::string_view text) {
	if (!read_size_field(text, fixture_cr_columns) || !text.starts_with('x'))
		return false;
	text.remove_prefix(1);
	return read_size_field(text, fixture_cr_lines) && text.empty();
}
#endif

int main(int argc, char** argv) {
	if (argc > 1 && std::string(argv[1]) == "--hex")
		return print_stdin_hex();
#ifndef _WIN32
	// SIGUSR1 has no SA_RESTART, so it interrupts a read of a pipe.
	struct sigaction wake{};
	wake.sa_handler = [](int) {};
	sigemptyset(&wake.sa_mask);
	::sigaction(SIGUSR1, &wake, nullptr);
#endif
#ifdef __linux__
	if (argc > 1 && std::string(argv[1]) == "--slow-keys")
		fixture_slow_keys = 1;
#endif
	// --hold-threads lets a fast evaluation end before the next draw
	for (int i = 1; i < argc; ++i)
		if (std::string(argv[i]) == "--hold-threads") {
#ifdef __linux__
			fixture_hold_threads = fixture_can_hold_threads;
			if (fixture_hold_threads != 0) continue;
#endif
			std::cout << "hold threads: not here" << std::endl;
			return 0;
		}
#ifndef _WIN32
	if (argc > 1 && std::string(argv[1]) == "--background-drop")
		return drop_in_background();
#endif
	// --parse-first parses as tgf connect does before its REPL, and
	// --tree-lock turns the lock on as tgf connect does
	for (int i = 1; i < argc; ++i)
		if (std::string(argv[i]) == "--tree-lock")
			idni::tree_store_lock = true;
	for (int i = 1; i < argc; ++i)
		if (std::string(argv[i]) == "--parse-first"
				&& !idni::format::json::tree::get(
					std::string_view("{\"hello\": 1}")).has_value())
			return 1;
	slow_evaluator evaluator;
	idni::repl_history_policy history;
	for (int i = 1; i + 1 < argc; ++i) {
		if (std::string(argv[i]) == "--prompt")
			evaluator.prompt = argv[i + 1];
		if (std::string(argv[i]) == "--continuation")
			evaluator.continuation = argv[i + 1];
		if (std::string(argv[i]) == "--history")
			history.file = argv[i + 1];
	}
	// --size-at-cr COLUMNSxLINES: the size after the first CR
	for (int i = 1; i < argc; ++i)
		if (std::string(argv[i]) == "--size-at-cr") {
			// a missing value is a bad value too
			const char* value = i + 1 < argc ? argv[i + 1] : "";
#ifdef __linux__
			if (read_size_at_cr(value)) continue;
			std::cout << "size at cr: bad value " << value << std::endl;
			return 2;
#else
			std::cout << "size at cr: not here" << std::endl;
			return 0;
#endif
		}
	if (argc > 1 && std::string(argv[1]) == "--plain") {
		idni::repl<slow_evaluator> repl(evaluator, "test> ", {});
		evaluator.reprompt();
		auto run = repl.run();
		if (run.report().has_error())
			run.report().print(std::cerr, idni::term::colors(false));
		return run.has_value() ? run.value() : 1;
	}
	key_injector injector(std::cout.rdbuf());
	evaluator.injector = &injector;
	std::streambuf* out = std::cout.rdbuf(&injector);
	idni::repl_ftxui repl(evaluator, "test> ", history);
#ifndef _WIN32
	// --host-hangup runs a second screen after a line, as a host program
	// with its own SIGHUP handler can do
	const bool host_hangup = argc > 1
		&& std::string(argv[1]) == "--host-hangup";
	if (host_hangup) {
		struct sigaction host{};
		host.sa_handler = on_host_hangup;
		sigemptyset(&host.sa_mask);
		host.sa_flags = SA_RESTART;
		::sigaction(SIGHUP, &host, nullptr);
	}
#endif
	auto run = repl.run();
#ifndef _WIN32
	if (host_hangup && run.has_value() && run.value() == 0) {
		print_host_hangups();
		std::string go;
		std::getline(std::cin, go);
		run = repl.run();
		print_host_hangups();
	}
#endif
	std::cout.rdbuf(out);
	if (run.report().has_error())
		run.report().print(std::cerr, idni::term::colors(false));
	return run.has_value() ? run.value() : 1;
}
