// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REPL_H__
#define __IDNI__PARSER__UTILITY__REPL_H__

#include <cctype>
#include <cerrno>
#include <csignal>
#include <iostream>
#include <filesystem>
#include <optional>
#include <vector>
#include <string>
#include <string_view>
#include <utility>
#include <climits>
#include <stdio.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#include "characters.h"
#include "term.h"
#include "repl_history.h"
#include "secret_prompt.h"
#include "../parser_strings.h"

namespace idni {

/// A pause of this length ends the paste that a secret question drops, and
/// a lone Escape.
inline constexpr int secret_key_gap_ms = 100;

/// The calls an evaluator makes on the front end that runs it, so one
/// pointer serves repl<> and repl_ftxui<>.
struct repl_front {
	virtual ~repl_front() = default;
	virtual void set_prompt(const std::string& p) = 0;
	/// Sets the prompt of the lines after the first while the input is
	/// incomplete. A front with no such lines ignores it.
	virtual void set_continuation_prompt(const std::string&) {}
	virtual void clear() = 0;
	/// Ask the user for a secret while the REPL runs.
	virtual diagnostics::result<secret_bytes> ask_secret(
		const std::string& prompt) = 0;
	/// Ask a yes or no question while the REPL runs. A line that is no
	/// answer asks again. The question and the answer stay out of the
	/// history. The end of the input is an error.
	virtual diagnostics::result<bool> ask_yes_no(
		const std::string& prompt) = 0;
	/// True after the user asked to stop the command that runs now. A
	/// loop of an evaluator asks it between two steps. The next command
	/// starts with false.
	virtual bool stop_requested() = 0;
};

/// The SIGINT of a command that a REPL runs. The first SIGINT asks the
/// command to stop. A second SIGINT ends the process as without the REPL,
/// so a command that never asks can still be stopped.
struct repl_stop_signal {
	/// Clears the flag and catches SIGINT until the scope ends. A raw
	/// terminal gets its interrupt key back for that time.
	struct scope {
		scope() {
			flag = 0;
			old_ = std::signal(SIGINT, on_signal);
			interrupt_key(true);
		}
		~scope() {
			interrupt_key(false);
			std::signal(SIGINT, old_ == SIG_ERR ? SIG_DFL : old_);
			flag = 0;
		}
		scope(const scope&) = delete;
		scope& operator=(const scope&) = delete;
	private:
		void (*old_)(int);
	};
	/// Gives a question of the command the raw keys, Ctrl-C included,
	/// until the scope ends.
	struct raw_keys {
		raw_keys() : was_(key_on) {
			interrupt_key(false);
#ifdef _WIN32
			// Ctrl-C comes as a key, so the question can cancel.
			if (term::opened && ::GetConsoleMode(term::hIn, &mode_))
				changed_ = ::SetConsoleMode(term::hIn,
					mode_ & ~DWORD{ ENABLE_PROCESSED_INPUT }) != 0;
#endif
		}
		~raw_keys() {
#ifdef _WIN32
			if (changed_) ::SetConsoleMode(term::hIn, mode_);
#endif
			interrupt_key(was_);
		}
		raw_keys(const raw_keys&) = delete;
		raw_keys& operator=(const raw_keys&) = delete;
	private:
		bool was_;
#ifdef _WIN32
		DWORD mode_ = 0;
		bool changed_ = false;
#endif
	};
	static bool requested() { return flag != 0; }
	static inline volatile std::sig_atomic_t flag = 0;
	static inline bool key_on = false;
private:
	static void on_signal(int) {
		if (flag) {
#ifndef _WIN32
			// the default action leaves no destructor to restore the terminal
			if (term::opened)
				tcsetattr(STDIN_FILENO, TCSANOW, &term::orig_attrs);
#endif
			std::signal(SIGINT, SIG_DFL);
			std::raise(SIGINT);
			return;
		}
		flag = 1;
	}
	/// POSIX only: raw_keys makes Ctrl-C a key of a Windows console. A
	/// background process changes the mode only when SIGTTOU stops it
	/// until it is in the foreground.
	static void interrupt_key([[maybe_unused]] bool on) {
#ifndef _WIN32
		if (!term::opened || key_on == on) return;
		struct sigaction ttou{};
		if (!secret_prompt_detail::in_foreground()
				&& (::sigaction(SIGTTOU, nullptr, &ttou) != 0
					|| ttou.sa_handler != SIG_DFL))
			return;
		termios attrs = term::raw_attrs;
		if (on) {
			attrs.c_lflag |= ISIG;
			// only Ctrl-C becomes a signal, Ctrl-\ and Ctrl-Z stay keys
			attrs.c_cc[VQUIT] = _POSIX_VDISABLE;
			attrs.c_cc[VSUSP] = _POSIX_VDISABLE;
		}
		tcsetattr(STDIN_FILENO, TCSANOW, &attrs);
		key_on = on;
#endif
	}
};

/// Link the evaluator @p re to the front end @p f through its member
/// front, or call @p fallback with @p re when it has no such member.
template <typename evaluator_t, typename fallback_t>
void link_front(evaluator_t& re, repl_front* f, fallback_t fallback) {
	if constexpr (requires { re.front; }) re.front = f;
	else fallback(re);
}

/// Print the report @p rep of an eval() of @p re with its print_report, or
/// as text on stderr when it has no such member.
template <typename evaluator_t>
void print_eval_report(const evaluator_t& re, const diagnostics::report& rep)
{
	if constexpr (requires { re.print_report(rep); }) re.print_report(rep);
	else rep.print(std::cerr, term::colors(false));
}

/// True when @p ran has no value or an error report. A result with no value
/// and no error gets the error statement_failed, so a report tells it.
inline bool eval_failed(diagnostics::result<int>& ran) {
	if (ran.has_value() && !ran.report().has_error()) return false;
	if (!ran.report().has_error()) ran.error(diagnostics::code::runtime_error,
		parser_strings::messages::statement_failed);
	return true;
}

/// The result of a pipe front at the end of its input. The error holds no
/// text of the @p open statement, because the text can hold a secret.
inline diagnostics::result<int> end_of_pipe(diagnostics::result<int>& res,
	bool open)
{
	if (open) return res.with_error(diagnostics::code::parse_error,
		parser_strings::messages::input_ends_in_statement);
	return res.with_value(0);
}

/// Remove one trailing '\r' of @p line, the rest of a CRLF line end.
inline void drop_cr(std::string& line) {
	if (!line.empty() && line.back() == '\r') line.pop_back();
}

/// A byte of a UTF-8 character after its lead byte.
inline bool utf8_continuation(char c) {
	return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

/// The backspace of a secret in both fronts: drops the last UTF-8
/// character, its continuation bytes and then its lead byte.
inline void pop_utf8_char(secret_bytes& s) {
	while (!s.empty() && utf8_continuation(s.view().back())) s.pop_back();
	if (!s.empty()) s.pop_back();
}

/// The answer of one line to a yes or no question: y or yes is true, n or
/// no is false, in any case and with the spaces around it ignored. Any
/// other line is no answer.
inline std::optional<bool> parse_yes_no(std::string_view line) {
	const size_t first = line.find_first_not_of(" \t");
	if (first == std::string_view::npos) return std::nullopt;
	const size_t last = line.find_last_not_of(" \t");
	const std::string word =
		ascii_to_lower(line.substr(first, last - first + 1));
	if (word == "y" || word == "yes") return true;
	if (word == "n" || word == "no") return false;
	return std::nullopt;
}

/// Ask @p prompt on stderr and read lines of std::cin until one is an
/// answer (see parse_yes_no).
inline diagnostics::result<bool> read_yes_no(std::string_view prompt) {
	diagnostics::result<bool> r;
	for (std::string line;;) {
		std::cerr << prompt << std::flush;
		if (!std::getline(std::cin, line)) {
			std::cerr << '\n';
			return r.with_error(diagnostics::code::io_error, std::cin.bad()
				? parser_strings::messages::answer_read_failed
				: parser_strings::messages::answer_input_ended);
		}
		drop_cr(line);
		if (auto answer = parse_yes_no(line)) return r.with_value(*answer);
	}
}

/// The terminal front. evaluator_t gives
/// diagnostics::result<int> eval(const std::string&) and a pointer back to
/// the front. docs/repl.md gives the full contract of evaluator_t.
template <typename evaluator_t>
struct repl : repl_front {
	repl(evaluator_t& re, std::string prompt = "> ",
		const repl_history_policy& history = {})
		: re_(re), prompt_(prompt), history_(history)
	{
		link_front(re, this, [this](auto& e) { e.r = this; });
		term::open();
	}
	~repl() override { term::close(); }
	bool echo = true;
	/// The report holds every failed write of the history file.
	diagnostics::result<int> run() {
		diagnostics::result<int> res;
		clear_input();
		reset_input();
		while (1) {
			std::string s;
			char ch;
			std::ptrdiff_t read;
			while ((read = term::in(ch)) == 1) {
				if (std::exchange(cr_ended_, false) && ch == 10) continue;
				TDBG(std::cerr << "\n";) TDBG(print_debug();)
				TDBG(std::cerr << " <pressed '" << ch << "' = "
						<< static_cast<int>(ch) << ">";)
				// control characters
				if (ch == 3 || ch == 4) // ctrl-c or d
					return end_input(res);
				if      (ch == 1) home();
				else if (ch == 5) end();
				else if (ch == 8 || ch == 127) backspace();
				else if (ch == 27) { // escape seq
					char c;
					if (term::in(c) != 1 || c != 91
						|| term::in(c) != 1) continue;
					if (c == 49) { // ctrl
						if (term::in(c)!=1 || c != 59 ||
						    term::in(c)!=1 || c != 53 ||
						    term::in(c)!=1) continue;
						if      (c == 65) ctrl_up();
						else if (c == 66) ctrl_down();
						else if (c == 67) ctrl_right();
						else if (c == 68) ctrl_left();
					}
					else if (c == 65) up();
					else if (c == 66) down();
					else if (c == 67) right();
					else if (c == 68) left();
					else if (c == 70) end();
					else if (c == 72) home();
					else if (c == 51)
						if (term::in(c) == 1
							&& c == 126) del();
					//#ifdef DEBUG
					//else std::cerr << "unknown escape seq: "
					//	<< static_cast<int>(c) << "\n";
					//#endif // DEBUG
				}
				else {  // not a control char or ENTER
					if (input_.empty()
						&& (ch == 10 || ch == 13))
							continue;
					if (echo) term::out(std::string{ ch == 13 ? '\n' : ch });
					pos_++;
					// add to input
					if (ch == 10 || ch == 13) {
						cr_ended_ = ch == 13;
						s = enter();
						break; // exit input loop to evaluate
					} else write(ch);
				}
				TDBG(std::cerr << "\n";) TDBG(print_debug();)
			}
			// A text that ends with a line feed was in eval() already.
			if (read == 0 && is_pipe_ && !input_.empty()
				&& input_.back() != '\n')
			{
				if (echo) term::out("\n");
				pos_++;
				s = enter();
			}
			if (!s.empty()) { // evaluate input
				//TDBG(std::cerr << " <input_size(): " << input_.size() << " post: " << (pos_-1) << ">";)
				//if (pos_ - 1 < input_.size()) split_line();
				//else {
					auto ret = evaluate(s, res);
					if (ret < 0) return res;
					if (ret == 1) break;
					if (ret == 2 && read == 1) continue;
				//}
			}
#ifndef _WIN32
			if (read < 0 && secret_prompt_detail::read_again(errno,
					STDIN_FILENO))
				continue;
#endif
			if (read < 0) return res.with_error(diagnostics::code::io_error,
				parser_strings::messages::input_read_failed);
			if (read == 0 && is_pipe_) return end_input(res);
		}
		return res.with_value(0);
	}
	/// Ends run(). Only a pipe gives an error for a text in the input.
	diagnostics::result<int> end_input(diagnostics::result<int>& res) {
		const bool open = is_pipe_ && !input_.empty();
		if (open) term::out("\n");
		return end_of_pipe(res, open);
	}
	void split_line() {
		if (is_pipe_) return;
		size_t r = r_;
		clear_input();
		input_.insert(it_at(pos_ - 1), '\n');
		print_input(), go(r, 0);
	}
	/// Merges the report of the history store into @p res. A pipe merges
	/// the error report of eval() into @p res and gives -1. An interactive
	/// REPL prints that report and goes on.
	int evaluate(const std::string& line, diagnostics::result<int>& res) {
		std::string s = line;
		// only the first command, maybe over several lines, starts the input
		if (!input_started_) term::drop_utf8_bom(s);
		diagnostics::result<int> ran;
		{
			repl_stop_signal::scope stop;
			ran = re_.eval(s);
		}
		const int ret = ran.has_value() ? ran.value() : 0;
		if (ret != 2) input_started_ = true;
		TDBG(std::cerr << " <EVAL: " << ret << ">";)
		if (ret == 2) { // Unexpected end of file, continue
			input_.insert(it_at(pos_ - 1), '\n');
			// the interactive editor starts continuation rows at
			// column 0 (see update_widths), so only a pipe shows it
			if (is_pipe_) term::out(continuation_prompt_.c_str(),
				continuation_prompt_.size());
			return ret;
		}
		res.merge(history_.store(s));
		if (eval_failed(ran)) {
			if (is_pipe_) {
				res.merge(std::move(ran));
				return -1;
			}
			print_eval_report(re_, ran.report());
		}
		if (ret == 1) return ret; // exit loop if 1
		reset_input();
		return 0;
	}
	/// Sets the prompt
	void prompt(const std::string& p) {
		TDBG(std::cerr << " <PROMPT: `" << p << "`>";)
		update_widths(), clear_input();
		prompt_ = p, print_input();
		TDBG(std::cerr << " <PROMPT PRINTED>";)
	}
	std::string enter() {
		TDBG(std::cerr << " <ENTER>";)
		auto s = get();
		new_line();
		TDBG(std::cerr << "\n";) TDBG(print_debug();)
		return s;
	}
	void write(char ch) {
		TDBG(std::cerr << " <WRITE: '" << ch << "' = "
			<< static_cast<int>(ch) << ">";)
		size_t r = r_, c = c_;
		TDBG(print_debug();)
		clear_input();
		input_.insert(it_at(pos_ - 1), ch);
		if (is_pipe_) return;
		print_input();
		go(r, c);
		TDBG(print_debug();)
		if (utf8_continuation(ch)) return; // its lead byte took the column
		if (c_ >= lws_[r_]) next_line();
		else c_++, term::cursor_right();
		TDBG(print_debug();)
	}
	void set_prompt(const std::string& p) override { prompt_ = p; }
	/// Sets the prompt of the lines after the first while the input is
	/// incomplete (pipe mode only); empty by default
	void set_continuation_prompt(const std::string& p) override {
		continuation_prompt_ = p;
	}
	void clear() override { if (!is_pipe_) term::clear(); }
	/// On a raw terminal, Ctrl-C or Ctrl-D gives answer_cancelled and drops
	/// the rest of the typed line. In pipe mode, or on a POSIX terminal that
	/// is not raw, the rules of read_secret() apply. See docs/secrets.md.
	diagnostics::result<secret_bytes> ask_secret(const std::string& prompt)
		override
	{
		using secret_prompt_detail::show;
#ifndef _WIN32
		// The end of another repl gave the terminal back to the program.
		if (!is_pipe_ && !term::opened) return read_secret(prompt);
#endif
		diagnostics::result<secret_bytes> r;
		// The flush and the line end can block, so Ctrl-C is a signal in both.
		if (std::ostream* tied = std::cerr.tie()) tied->flush();
		{
			repl_stop_signal::raw_keys keys;
			if (is_pipe_) {
				show(prompt);
				read_secret_line(r);
			} else read_secret_keys(prompt, r);
		}
		show("\n");
		return r;
	}
	/// The terminal is raw here, so the keys come one by one and the
	/// question echoes them itself.
	diagnostics::result<bool> ask_yes_no(const std::string& prompt) override
	{
		diagnostics::result<bool> r;
		repl_stop_signal::raw_keys keys;
		for (;;) {
			std::cerr << prompt << std::flush;
			std::string line;
			bool ended = false;
			for (char ch = 0;;) {
				const std::ptrdiff_t read = term::in(ch);
				if (read < 0) {
					std::cerr << '\n';
					return r.with_error(diagnostics::code::io_error,
						parser_strings::messages::answer_read_failed);
				}
				// a raw terminal gives 0 when no key comes in time
				if (read == 0) {
					if (is_pipe_) { ended = true; break; }
					continue;
				}
				if (ch == 3 || ch == 4) { ended = true; break; }
				// as in run(): an empty line end, also the LF of a CR LF,
				// asks nothing
				if ((ch == 10 || ch == 13) && line.empty()) continue;
				if (ch == 10 || ch == 13) {
					cr_ended_ = ch == 13;
					break;
				}
				if (ch == 8 || ch == 127) {
					if (line.empty()) continue;
					line.pop_back();
					if (!is_pipe_) std::cerr << "\b \b" << std::flush;
				} else {
					line.push_back(ch);
					if (!is_pipe_) std::cerr << ch << std::flush;
				}
			}
			std::cerr << '\n';
			if (auto answer = parse_yes_no(line))
				return r.with_value(*answer);
			if (ended) return r.with_error(diagnostics::code::io_error,
				parser_strings::messages::answer_input_ended);
		}
	}
	/// A SIGINT, or Ctrl-C on a terminal, during the current command.
	bool stop_requested() override { return repl_stop_signal::requested(); }
	/// Returns the current prompt
	std::string prompt() const { return prompt_; }
private:
	/// The secret of ask_secret() from a pipe or a file.
	void read_secret_line(diagnostics::result<secret_bytes>& r) {
		using namespace secret_prompt_detail;
		// the LF of a CR LF that ended the line before the question
		bool drop_lf = std::exchange(cr_ended_, false);
		secret_line line(secret_max_size);
		for (;;) {
			wiped<char> ch;
			const std::ptrdiff_t read = term::in(ch.v);
#ifndef _WIN32
			if (read < 0 && read_again(errno, STDIN_FILENO)) continue;
#endif
			if (read < 0 || (read == 0 && input_gone())) {
				r.error(diagnostics::code::io_error,
					parser_strings::messages::secret_read_failed);
				return;
			}
			if (read == 0) break;
			if (std::exchange(drop_lf, false) && ch.v == '\n') continue;
			if (!line.add(ch.v)) break;
		}
		line.finish(r);
	}
	/// True for a terminal that went away and for a closed stdin. Their
	/// end of the input must not pass as a secret.
	static bool input_gone() {
#ifdef _WIN32
		return false;
#else
		errno = 0;
		return !::isatty(STDIN_FILENO)
			&& (errno == EIO || errno == ENXIO || errno == EBADF);
#endif
	}
#ifndef _WIN32
	/// A default action ends the process when the destructor of the guard
	/// hands its signal over, so the terminal gets the mode of the shell.
	struct shell_mode_on_signal {
		secret_prompt_detail::terminal_prompt& guard;
		~shell_mode_on_signal() {
			using namespace secret_prompt_detail;
			if (!in_foreground()) return;
			for (size_t i = 0; i != ending_signals; ++i)
				if (prompt_came[i] && prompt_old[i].sa_handler == SIG_DFL) {
					guard.after = term::orig_attrs;
					set_terminal_mode(term::orig_attrs);
					return;
				}
		}
	};
#endif
	/// The secret of ask_secret() from the keys of a raw terminal. The
	/// signals and a stop act as in read_secret().
	void read_secret_keys(const std::string& prompt,
		diagnostics::result<secret_bytes>& r)
	{
		using namespace secret_prompt_detail;
		using messages = parser_strings::messages;
		int state = read_got;
#ifdef _WIN32
		const auto in = [&state](char& c) {
			const std::ptrdiff_t n = term::in(c);
			// The console waits for a key, so no key is a failure.
			state = n == 1 ? read_got : read_failed;
			return state == read_got;
		};
		// One event gives a whole sequence, so a lone ESC has no rest.
		const auto in_rest = [&in, &state](char& c) {
			if (!term::input_buffer.empty()) return in(c);
			state = read_none;
			return false;
		};
		const auto drop_rest = [] {
			while (!term::input_buffer.empty()) term::pop_input();
			::FlushConsoleInputBuffer(term::hIn);
		};
		const auto drop_paste = [&drop_rest] {
			do drop_rest();
			while (::WaitForSingleObject(term::hIn, secret_key_gap_ms)
				== WAIT_OBJECT_0);
		};
		const auto ask = [](std::string_view text) { show(text); };
#else
		terminal_prompt guard(term::raw_attrs);
		const shell_mode_on_signal shell_mode{ guard };
		if (!guard.ok) {
			r.error(diagnostics::code::io_error,
				messages::secret_signals_unwatched);
			return;
		}
		if (state = guard.take_echo_off(); state != read_got) {
			r.error(diagnostics::code::io_error, state == read_cancelled
				? messages::answer_cancelled
				: messages::secret_terminal_echo);
			return;
		}
		// No key comes in the time that ends a lone ESC.
		const auto in = [&guard, &state](char& c) {
			state = guard.read_byte(c, secret_key_gap_ms);
			return state == read_got;
		};
		const auto& in_rest = in;
		const auto drop_rest = [&guard, &r] {
			if (!guard.drop_typed()) r.warning(messages::secret_rest_stays);
		};
		// The keys of a paste behind the key that ends the question, until
		// no key comes in time.
		const auto drop_paste = [this, &in, &drop_rest] {
			wiped<char> c;
			while (in(c.v)) cr_ended_ = c.v == 13;
			drop_rest();
		};
		const auto ask = [&guard](std::string_view text) {
			guard.show_prompt(text);
		};
#endif
		ask(prompt);
		secret_bytes s;
		bool too_long = false;
		bool no_memory = false;
		// the LF of a CR LF that ended the line before the question
		bool drop_lf = std::exchange(cr_ended_, false);
		for (;;) {
			wiped<char> ch;
			bool key = in(ch.v);
			if (key && std::exchange(drop_lf, false) && ch.v == 10) continue;
			while (key && ch.v == 27)
				key = skip_escape_sequence(ch.v, in_rest);
#ifndef _WIN32
			if (state == read_restart) {
				state = guard.ask_again();
				if (state == read_got) {
					s.clear(), too_long = no_memory = false;
					ask("\n" + prompt);
					continue;
				}
			}
#endif
			if (state != read_got && state != read_none) {
				drop_rest();
				r.error(diagnostics::code::io_error, state == read_cancelled
					? messages::answer_cancelled
					: messages::secret_read_failed);
				return;
			}
			if (!key) continue;
			if (ch.v == 3 || ch.v == 4) {
				drop_paste();
				r.error(diagnostics::code::io_error,
					messages::answer_cancelled);
				return;
			}
			if (ch.v == 10 || ch.v == 13) {
				// the keys behind the Enter are no statement
				cr_ended_ = ch.v == 13;
				drop_paste();
				break;
			}
			if (too_long || no_memory) continue;
			if (ch.v == 8 || ch.v == 127) pop_utf8_char(s);
			else if (!s.try_push_back(ch.v)) {
				no_memory = true;
				s.clear();
			}
			if (s.size() > secret_max_size) {
				too_long = true;
				s.clear();
			}
		}
		if (no_memory) r.error(diagnostics::code::out_of_memory,
			messages::secret_out_of_memory);
		else if (too_long) r.error(diagnostics::code::out_of_range,
			messages::secret_too_long,
			{ { parser_strings::label::limit, secret_max_size } });
		else r.emplace(std::move(s));
	}
	/// Reads the rest of a CSI, an SS3 or an Alt key sequence with @p in. A
	/// lone ESC ends when no key comes in time. A control byte is no part
	/// of a sequence: true, and @p c holds it as the next key.
	static bool skip_escape_sequence(char& c, const auto& in) {
		const auto control = [&c] {
			return static_cast<unsigned char>(c) < 0x20;
		};
		// An Alt key or an SS3 can end with a character above ASCII.
		const auto skip_char_rest = [&c, &in, &control] {
			const auto lead = static_cast<unsigned char>(c);
			for (int k = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2
					: lead >= 0xC0 ? 1 : 0; k != 0; --k) {
				if (!in(c)) return false;
				if (control()) return true;
			}
			return false;
		};
		if (!in(c)) return false;
		if (control()) return true;
		if (c == 'O') {
			if (!in(c)) return false;
			return control() || skip_char_rest();
		}
		if (c != '[') return skip_char_rest();
		if (!in(c)) return false;
		if (control()) return true;
		// The Linux console sends F1 to F5 as ESC [ [ and one letter.
		if (c == '[') return in(c) && control();
		// parameter and intermediate bytes, then one final byte
		while (c < 0x40 || c > 0x7E) {
			if (!in(c)) return false;
			if (control()) return true;
		}
		return false;
	}
	/// Iterator at index i: an iterator moves by a signed difference while the
	/// index is a size, so the single conversion lives here.
	std::vector<char>::iterator it_at(size_t i) {
		return input_.begin() + static_cast<std::ptrdiff_t>(i);
	}
	/// Returns the current input as a string
	std::string get() const {
		return std::string(input_.begin(), input_.end());
	}
	/// Sets the current input from a string
	void set(const std::string& s) {
		clear_input();
		input_.assign(s.begin(), s.end()), pos_ = input_.size();
		print_input();
	}
	/// Clears the input line (set to empty)
	void set() { clear_input(), input_.clear(), pos_ = 0, print_input(); }
#ifdef TERM_DEBUG
	void print_debug() {
		std::cerr << " <POS: " << pos_ << ", IN.SIZE: " << input_.size()
			<< ", R: " << r_ << ", C: " << c_ << " LWS:";
		for (size_t i = 0; i != lws_.size(); ++i)
			std::cerr << " " << lws_[i];
		std::cerr << " >";
	}
#endif // TERM_DEBUG
	void prev_line() {
		TDBG(std::cerr << " <PREV LINE: [" << r_ << ", " << c_ << "]>";)
		if (r_) {
			TDBG(print_debug();) TDBG(std::cerr << " <PREV LINE: ["
				<< r_ << ", " << c_ << "] -> ";)
			c_ = lws_[--r_];
			TDBG(std::cerr << "[" << r_ << ", " << c_ << "] >";)
			term::cursor_up();
			term::cursor_right(c_);
		}
	}
	void next_line() {
		TDBG(std::cerr << " <NEXT LINE: [" << r_ << ", " << c_ << "]>";)
		term::cursor_left(c_);
		term::cursor_down();
		new_line();
	}
	void new_line() {
		if (is_pipe_) return;
		lws_[r_++] = c_, c_ = 0;
		TDBG(std::cerr << " <NEW LINE: [" << r_ << ", " << c_ << "]>";)
		while (lws_.size() <= r_) lws_.push_back(0);
	}
	void go(size_t r, size_t c) {
		if (is_pipe_) return;
		TDBG(std::cerr << " <GO: [" << r << ", " << c << "] -> "
			<< "relative [up:" << (r_ - r) << ", left: "
			<< (c_ - c) << "]";)
		if (r < r_) term::cursor_up(r_ - r);
		else term::cursor_down(r - r_);
		if (c < c_) term::cursor_left(c_ - c);
		else term::cursor_right(c - c_);
		r_ = r, c_ = c;
		TDBG(std::cerr << " >";)
	}
	/// Moves the position, and not the cursor, over one UTF-8 character.
	void prev_char() {
		do pos_--; while (pos_ && utf8_continuation(input_[pos_]));
	}
	void next_char() {
		do pos_++;
		while (pos_ < input_.size() && utf8_continuation(input_[pos_]));
	}
	/// Delete character before the cursor
	void backspace() {
		if (pos_ == 0) return;
		size_t r = r_, c = c_;
		if (c) c--;
		else if (r) c = lws_[--r];
		clear_input();
		const size_t to = pos_;
		prev_char();
		input_.erase(it_at(pos_), it_at(to));
		print_input();
		go(r, c);
	}
	/// Delete character after the cursor
	void del() {
		if (pos_ >= input_.size()) return;
		size_t r = r_, c = c_;
		clear_input();
		const size_t from = pos_;
		next_char();
		input_.erase(it_at(from), it_at(pos_));
		pos_ = from;
		print_input();
		go(r, c);
	}
	/// Move cursor left
	void left() {
		if (pos_) {
			prev_char();
			if (c_) c_--, term::cursor_left();
			else if (r_) prev_line();
		}
	}
	/// Move cursor right
	void right() {
		if (pos_ < input_.size()) {
			next_char();
			if (c_ >= lws_[r_]) next_line();
			else c_++, term::cursor_right();
		}
	}
	/// Move cursor word left
	void ctrl_left() {
		if (pos_ == 0) return;
		left();
		while (pos_ > 0 && !std::isalnum(input_[pos_]))     left();
		while (pos_ > 0 &&  std::isalnum(input_[pos_ - 1])) left();
	}
	/// Move cursor word right
	void ctrl_right() {
		if (pos_ == input_.size()) return;
		right();
		while (pos_ < input_.size()
			&& !std::isalnum(input_[pos_-1])) right();
		while (pos_ < input_.size()
			&&  std::isalnum(input_[pos_]))   right();
	}
	/// Move cursor to the beginning of the line
	void home() {
		while (pos_) left();
	}
	/// Move cursor to the end of the line
	void end() {
		while (pos_ < input_.size()) right();
	}
	/// Previous history input
	void up() {
		if (auto t = history_.prev(get())) set(*t);
	}
	/// Next history input
	void down() {
		if (auto t = history_.next()) set(*t);
	}
	/// Go to first input in history
	void ctrl_up() {
		if (auto t = history_.first()) set(*t);
	}
	/// Go beyond the end of history into a new input
	void ctrl_down() {
		if (auto t = history_.past_end()) set(*t);
	}
	/// Store the string (mostly the current input) in history
	diagnostics::result<void> store(const std::string& s) {
		return history_.store(s);
	}
	size_t printed_size(const std::string& s) const {
		size_t size = 0;
		bool in_escape = false;
		// count characters skip escapes
		for (auto c : s) if (in_escape) {
				if (c == 'm') in_escape = false;
			} else if (c == '\033') in_escape = true;
			else if (!utf8_continuation(c)) size++;
		return size;
	}
	void reset_input() {
		TDBG(std::cerr << " <RESET INPUT>";)
		input_.clear(), pos_ = 0, print_input();
		if (is_pipe_) term::out(prompt_.c_str(), prompt_.size());
	}
	void update_widths() {
		if (is_pipe_) return;
		auto [h, w] = term::get_termsize();
		term_h_ = h, term_w_ = w, r_ = c_ = 0;
		size_t ps = printed_size(prompt_);
		if (ps > 0 && term_w_) r_ = (ps - 1) / term_w_, c_ = ps % term_w_;
		else r_ = 0, c_ = 0;
		// one full width for each row of the prompt above the cursor row
		lws_.assign(r_, term_w_ - 1);
		lws_.push_back(c_);
		size_t x = 0;
		TDBG(std::cerr << " <PROMPT SIZE: " << ps
			<< ", R: " << r_ << ", C: " << c_ << ">";)
		while (x <= input_.size()) {
			TDBG(std::cerr << " <POS: " << pos_
				<< ", x: " << x << ">";)
			if (x == input_.size()) break;
			const char ch = input_[x++];
			if (ch == '\n') new_line();
			else if (!utf8_continuation(ch)) {
				if (c_ + 1 >= term_w_) new_line();
				else lws_[r_] = ++c_;
			}
		}
		TDBG(print_debug();)
	}
	void clear_input() {
		if (is_pipe_) return;
		TDBG(std::cerr << " <CLEAR INPUT";)
		if (r_ < lws_.size() - 1)
			term::cursor_down(lws_.size() - 1 - r_);
		r_ = lws_.size() - 1;
		while (r_) r_--, term::clear_line(), term::cursor_up();
		c_ = 0, term::clear_line();
		TDBG(std::cerr << ">";)
	}
	void print_input() { /// refresh input line
		if (is_pipe_) return;
		TDBG(std::cerr << " <REFRESH INPUT ";)
		auto [h, w] = term::get_termsize();
		term_h_ = h, term_w_ = w;
		size_t ps = printed_size(prompt_);
		size_t l = printed_size(get()) + ps;
		TDBG(std::cerr << "POS: " << pos_ << ", DIM[" << w << "," << h
			<< "]" << ", SIZE: " << l << "(" << ps << ")" << "\n`"
			<< get() << "`\n";)
		TDBG(std::cerr << " <PRINTING " << printed_size(prompt_)
			<< " + " << input_.size() << ">";)
		term::out(prompt_.c_str(), prompt_.size());
		term::out(input_.data(), input_.size());
		if (term_w_ && l % term_w_ == 0) term::out("\n");
		update_widths();
// #ifdef TERM_DEBUG
// 		std::stringstream ss;
// 		ss << "[";
// 		ss << "hpos: " << hpos_ << ", ";
// 		ss << "history: " << history_.size() << ", ";
// 		ss << "pos: " << pos_ << ", ";
// 		ss << "size: " << input_.size() << ", ";
// 		ss << "end: " << (pos_ >= input_.size() ? "yes" : "no");
// 		ss << "] ";
// 		std::cerr << ss.str() << "\n";
// #endif // TERM_DEBUG
		TDBG(std::cerr << " <INPUT REFRESHED>\n\n----------\n\n";)
	}
	evaluator_t& re_;
	std::string prompt_;
	std::string continuation_prompt_;
	repl_history history_;
	std::vector<char> input_;
	size_t pos_ = 0; /// cursor position in input
	size_t term_h_ = 0, term_w_ = 0; /// term height and width
	size_t r_ = 0, c_ = 0; /// current cursor's row and column
	std::vector<size_t> lws_{ 0 }; /// input line widths
	bool is_pipe_ = !term::is_tty(stdin);
	bool input_started_ = false;
	/// A CR ended the last line, so its LF can stand before the next byte.
	bool cr_ended_ = false;
};

} // idni namespace
#endif // __IDNI__PARSER__UTILITY__REPL_H__