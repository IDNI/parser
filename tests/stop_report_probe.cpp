// Stops itself with SIGTSTP, so a test can check that the shell sees the
// stop. Modes: raise-main, raise-thread, kill-main, kill-thread,
// catch-raise-thread and catch-kill-thread.
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <string>
#include <thread>
#include <unistd.h>

namespace {

std::atomic<int> caught{ 0 };

void on_stop(int) { ++caught; }

bool ends_with(const std::string& text, const std::string& end) {
	return text.size() >= end.size()
		&& text.compare(text.size() - end.size(), end.size(), end) == 0;
}

} // namespace

int main(int argc, char** argv) {
	if (argc != 2) return 2;
	const std::string mode = argv[1];
	const bool catch_first = mode.rfind("catch-", 0) == 0;
	const std::string stop_kind = catch_first ? mode.substr(6) : mode;
	const bool by_raise = stop_kind.rfind("raise", 0) == 0;
	const bool in_thread = ends_with(mode, "-thread");
	if (catch_first) {
		// the order of FTXUI: a handler takes one stop, then the default
		// action comes back before the real stop
		std::signal(SIGTSTP, on_stop);
		std::raise(SIGTSTP);
		if (caught != 1) return 3;
		std::signal(SIGTSTP, SIG_DFL);
	}
	auto stop = [by_raise] {
		if (by_raise) std::raise(SIGTSTP);
		else ::kill(::getpid(), SIGTSTP);
	};
	std::atomic<bool> done{ false };
	std::printf("probe ready\n");
	std::fflush(stdout);
	std::thread other([&] {
		if (in_thread) return stop();
		while (!done)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
	});
	if (!in_thread) stop();
	done = true;
	other.join();
	std::printf("probe resumed\n");
	std::fflush(stdout);
	return 0;
}
