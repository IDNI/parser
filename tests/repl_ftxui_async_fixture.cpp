// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "utility/diagnostics.h"
#include "utility/repl_ftxui.h"
#include "secret_pages_test.h"

using namespace std::chrono_literals;

struct slow_evaluator {
	idni::repl_front* front = nullptr;
	// the number of the question, so a test tells two equal answers apart
	int asks = 0;

	void reprompt() {
		front->set_prompt("test> ");
		front->set_continuation_prompt("...> ");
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
		} else if (text == "secret") {
			auto secret = front->ask_secret("Secret: ");
			if (!secret.has_value())
				std::cout << "secret: none, stop: " << stop_text() << "\n";
			else std::cout << "secret: " << secret.value().size()
				<< " bytes, " << (secret.value().view() == "hunter2"
					? "matches" : "differs") << "\n";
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
		} else if (text == "check") {
			std::cout << "stop: " << stop_text() << "\n";
			result = 0;
		} else if (text == "fail") {
			// a failed statement of an evaluator with stop_on_error
			std::cout << "failed: " << text << "\n";
			result.error(idni::diagnostics::code::runtime_error,
				"the statement fail failed");
		} else if (text == "incomplete") result = 2;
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

int main(int argc, char** argv) {
	if (argc > 1 && std::string(argv[1]) == "--hex")
		return print_stdin_hex();
	slow_evaluator evaluator;
	if (argc > 1 && std::string(argv[1]) == "--plain") {
		idni::repl<slow_evaluator> repl(evaluator, "test> ", {});
		evaluator.reprompt();
		auto run = repl.run();
		if (run.report().has_error())
			run.report().print(std::cerr, idni::term::colors(false));
		return run.has_value() ? run.value() : 1;
	}
	idni::repl_ftxui repl(evaluator, "test> ", {});
	auto run = repl.run();
	if (run.report().has_error())
		run.report().print(std::cerr, idni::term::colors(false));
	return run.has_value() ? run.value() : 1;
}
