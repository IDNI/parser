// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REPL_FTXUI_TMPL_H__
#define __IDNI__PARSER__UTILITY__REPL_FTXUI_TMPL_H__

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <concepts>
#include <csignal>
#include <functional>
#include <future>
#include <iostream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <streambuf>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <io.h>
#ifndef STDIN_FILENO
#define STDIN_FILENO 0
#endif
#define isatty _isatty
#else
#include <poll.h>
#include <unistd.h>
#endif

#include <ftxui/component/component.hpp>
#include <ftxui/component/component_options.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/loop.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/string.hpp>
#include <ftxui/screen/terminal.hpp>

#include "characters.h"
#include "options.h"
#include "repl_ftxui.h"
#include "term.h"

namespace idni {

// FTXUI gives no write access to the text of an event.
inline void wipe_key(const ftxui::Event& e) {
	const std::string& s = e.input();
	wipe(reinterpret_cast<std::byte*>(const_cast<char*>(s.data())),
		s.size());
}

// Drops the keys that wait in the terminal. False when they can stay: a
// background process drops none, because they can belong to another program.
inline bool drop_unread_keys() {
#if defined(_WIN32)
	return ::FlushConsoleInputBuffer(::GetStdHandle(STD_INPUT_HANDLE)) != 0;
#elif defined(__EMSCRIPTEN__)
	return true;
#else
	if (!secret_prompt_detail::in_foreground()) return false;
	int r;
	do r = ::tcflush(STDIN_FILENO, TCIFLUSH);
	while (r != 0 && errno == EINTR);
	return r == 0;
#endif
}

#ifndef _WIN32
// A stop of FTXUI sets the echo on and off in one task, so a check between
// two tasks needs the continue to see it.
inline std::atomic<bool> dialog_resumed{ false };
inline void on_dialog_resumed(int) { dialog_resumed = true; }
#endif

// The dialog loop can take a signal behind the task that ends it. Then only
// this flag tells that the screen below must end too.
inline std::atomic<bool> dialog_signalled{ false };
// a signal handler writes it, so a lock would be unsafe
static_assert(std::atomic<bool>::is_always_lock_free);
#ifndef _WIN32
inline std::atomic<void (*)(int)> dialog_next[NSIG];
inline void on_dialog_signal(int s) {
	dialog_signalled = true;
	if (auto next = dialog_next[s].load()) next(s);
}
// The old handler is read before the install, so a signal in between
// still reaches it. Windows has no sigaction and sends no SIGTERM.
inline void watch_dialog_signals() {
	for (int s : { SIGTERM, SIGINT, SIGABRT }) {
		struct sigaction old{}, own{};
		if (::sigaction(s, nullptr, &old) != 0) continue;
		// a stop with no uninstall keeps ours, which must not call itself
		if (old.sa_handler == on_dialog_signal) continue;
		const bool callable = !(old.sa_flags & SA_SIGINFO)
			&& old.sa_handler != SIG_DFL && old.sa_handler != SIG_IGN;
		dialog_next[s] = callable ? old.sa_handler : nullptr;
		own.sa_handler = on_dialog_signal;
		sigemptyset(&own.sa_mask);
		own.sa_flags = SA_RESTART;
		::sigaction(s, &own, nullptr);
	}
}

// FTXUI gives the terminal back only for its own signals. A SIGHUP takes
// the exit of a SIGTERM, and comes again after the screen ends.
inline std::atomic<bool> hangup_seen{ false };
inline std::atomic<void (*)(int)> hangup_exit{ nullptr };
// signal handlers read it and dialog_next, so a lock would be unsafe
static_assert(std::atomic<void (*)(int)>::is_always_lock_free);
struct hangup_watch {
	// Before the screen starts, so a second SIGHUP gives back this mode.
	hangup_watch() {
		mode_kept_ = ::tcgetattr(STDIN_FILENO, &mode_) == 0;
		master_ = secret_prompt_detail::stdin_is_master();
	}
	// After the install of the screen, so SIGTERM has the handler of FTXUI.
	void watch() {
		struct sigaction term{}, own{};
		if (::sigaction(SIGTERM, nullptr, &term) != 0
			|| (term.sa_flags & SA_SIGINFO)
			|| term.sa_handler == SIG_DFL || term.sa_handler == SIG_IGN)
			return;
		if (::sigaction(SIGHUP, nullptr, &old_) != 0) return;
		// nohup ignores it, and the screen must keep it so
		if (!(old_.sa_flags & SA_SIGINFO) && old_.sa_handler == SIG_IGN)
			return;
		hangup_exit = term.sa_handler;
		hangup_seen = false;
		own.sa_handler = on_hangup;
		sigemptyset(&own.sa_mask);
		own.sa_flags = SA_RESTART;
		watched_ = ::sigaction(SIGHUP, &own, nullptr) == 0;
	}
	// The end of the screen can wait for a command that does not stop, so
	// a second SIGHUP gives the terminal back and goes on at once.
	static void on_hangup(int) {
		if (!hangup_seen.exchange(true)) {
			dialog_signalled = true;
			if (auto record = hangup_exit.load()) record(SIGTERM);
			return;
		}
		const int error = errno;
		// in_foreground() calls ptsname, which a signal handler must not
		const pid_t group = ::tcgetpgrp(STDIN_FILENO);
		if (master_ || group < 0 || group == ::getpgrp()) {
			write_screen_end();
			if (mode_kept_) secret_prompt_detail::set_terminal_mode(mode_);
		}
		::sigaction(SIGHUP, &old_, nullptr);
		// this raise takes the place of the raise of pass_on()
		hangup_seen = false;
		std::raise(SIGHUP);
		errno = error;
	}
	// The handler from before gets the SIGHUP after the screen ends. The
	// default action ends the process.
	void pass_on() {
		if (!std::exchange(watched_, false)) return;
		::sigaction(SIGHUP, &old_, nullptr);
		hangup_exit = nullptr;
		if (hangup_seen.exchange(false)) std::raise(SIGHUP);
	}
	// A SIGHUP came, and the terminal that sent it does not answer any more.
	static bool terminal_gone() {
		pollfd in{ STDIN_FILENO, POLLIN, 0 };
		return hangup_seen && ::poll(&in, 1, 0) > 0
			&& (in.revents & (POLLHUP | POLLERR | POLLNVAL));
	}
	// An exception must not lose a SIGHUP that came.
	~hangup_watch() { pass_on(); }
private:
	// The end of a TerminalOutput screen with no mouse, before the cursor
	// shape. The screen can still run, so its own end is missing, and a
	// frame that the signal cuts can leave a style.
	static constexpr std::string_view screen_end = "\x1b[0m\x1b[?7h\x1b[?25h";
	// std::to_string allocates, which a signal handler must not
	static void write_screen_end() {
		char text[screen_end.size() + 16];
		size_t n = sizeof text;
		text[--n] = 'q';
		text[--n] = ' ';
		long long shape = cursor_reset_shape();
		const bool negative = shape < 0;
		if (negative) shape = -shape;
		do text[--n] = static_cast<char>('0' + shape % 10);
		while (shape /= 10);
		if (negative) text[--n] = '-';
		text[--n] = '[';
		text[--n] = '\x1b';
		n -= screen_end.size();
		std::copy(screen_end.begin(), screen_end.end(), text + n);
		fs::detail::write_all(STDOUT_FILENO,
			std::string_view(text + n, sizeof text - n));
	}
	static int cursor_reset_shape() {
#ifdef FTXUI_HAS_CURSOR_RESET_SHAPE
		// a signal handler reads it, so a lock would be unsafe
		static_assert(std::atomic<int>::is_always_lock_free);
		return ftxui::ScreenInteractive::CursorResetShape().load();
#else
		// an unpatched FTXUI keeps the reported shape private
		return 0;
#endif
	}
	// on_hangup reads them, and hangup_seen publishes them to its thread
	static inline termios mode_{};
	static inline struct sigaction old_{};
	static inline bool mode_kept_ = false, master_ = false;
	bool watched_ = false;
};
#endif

inline std::mutex& repl_stream_mutex() {
	static std::mutex value;
	return value;
}

// True when evaluator_t opts into single-key handling (see repl_key_action).
template <typename E>
concept has_on_repl_key = requires(E& e, const std::string& k) {
	{ e.on_repl_key(k) } -> std::convertible_to<repl_key_action>;
};

// Neutral key token for on_repl_key: named for specials, else the character.
static inline std::string key_token(const ftxui::Event& e) {
	using namespace ftxui;
	if (e == Event::Return) return "enter";
	if (e == Event::Escape) return "escape";
	if (e == Event::CtrlC)  return "ctrl-c";
	if (e == Event::CtrlD)  return "ctrl-d";
	if (e.is_character())   return e.character();
	return {};
}

class thread_routing_streambuf : public std::streambuf {
public:
	using written_t = std::vector<std::pair<bool, std::string>>;

	thread_routing_streambuf(std::streambuf* passthrough,
		written_t& written, std::mutex& mutex, bool is_err)
		: passthrough_(passthrough), written_(written), mutex_(mutex),
			is_err_(is_err) {}

	void set_routed_thread(std::thread::id id) {
		routed_thread_.store(id, std::memory_order_release);
	}

protected:
	int_type overflow(int_type c) override {
		if (traits_type::eq_int_type(c, traits_type::eof())) return c;
		char ch = traits_type::to_char_type(c);
		if (is_routed()) {
			std::lock_guard<std::mutex> lock(mutex_);
			run().push_back(ch);
		} else return passthrough_->sputc(ch);
		return c;
	}

	std::streamsize xsputn(const char* s, std::streamsize n) override {
		if (is_routed()) {
			std::lock_guard<std::mutex> lock(mutex_);
			run().append(s, static_cast<size_t>(n));
			return n;
		}
		return passthrough_->sputn(s, n);
	}

	int sync() override {
		if (is_routed()) return 0;
		return passthrough_->pubsync();
	}

private:
	bool is_routed() const {
		return std::this_thread::get_id()
			== routed_thread_.load(std::memory_order_acquire);
	}

	// The run this stream appends to; the caller holds mutex_.
	std::string& run() {
		if (written_.empty() || written_.back().first != is_err_)
			written_.emplace_back(is_err_, std::string{});
		return written_.back().second;
	}

	std::streambuf* passthrough_;
	std::atomic<std::thread::id> routed_thread_{};
	written_t& written_;
	std::mutex& mutex_;
	bool is_err_;
};

// Renders a string carrying ANSI SGR sequences (as produced by term::colors)
// into a styled FTXUI element. Only the finite palette term::colors emits is
// handled; unrecognized codes are ignored.
static inline ftxui::Element ansi_to_element(const std::string& s) {
	using namespace ftxui;
	auto base_color = [](int idx, bool bright) -> Color {
		switch (idx) {
		case 0: return bright ? Color::GrayDark : Color::Black;
		case 1: return bright ? Color::RedLight : Color::Red;
		case 2: return bright ? Color::GreenLight : Color::Green;
		case 3: return bright ? Color::YellowLight : Color::Yellow;
		case 4: return bright ? Color::BlueLight : Color::Blue;
		case 5: return bright ? Color::MagentaLight : Color::Magenta;
		case 6: return bright ? Color::CyanLight : Color::Cyan;
		case 7: return bright ? Color::White : Color::GrayLight;
		}
		return Color::Default;
	};
	Color       fg = Color::Default, bg = Color::Default;
	bool        has_fg = false, has_bg = false;
	bool        bold = false, dim = false, ul = false, inv = false;
	Elements    spans;
	std::string buf;
	auto        flush = [&] {
		if (buf.empty()) return;
		Element e = text(buf);
		if (has_fg) e = e | color(fg);
		if (has_bg) e = e | bgcolor(bg);
		if (bold) e = e | ftxui::bold;
		if (dim) e = e | ftxui::dim;
		if (ul) e = e | underlined;
		if (inv) e = e | inverted;
		spans.push_back(e);
		buf.clear();
	};
	auto apply = [&](int p) {
		if (p == 0) {
			fg = bg = Color::Default;
			has_fg = has_bg = false;
			bold = dim = ul = inv = false;
		} else if (p == 1)           bold       = true;
		else if (p == 2)             dim        = true;
		else if (p == 4)             ul         = true;
		else if (p == 7)             inv        = true;
		else if (p == 21 || p == 22) bold = dim = false;
		else if (p == 24)            ul         = false;
		else if (p == 27)            inv        = false;
		else if (p >= 30 && p <= 37) {
				fg = base_color(p - 30, false), has_fg = true;
		} else if (p == 39) {
				fg = Color::Default,            has_fg = false;
		} else if (p >= 90 && p <= 97) {
				fg = base_color(p - 90, true),  has_fg = true;
		} else if (p >= 40 && p <= 47) {
				bg = base_color(p - 40, false), has_bg = true;
		} else if (p == 49) {
				bg = Color::Default,            has_bg = false;
		} else if (p >= 100 && p <= 107) {
				bg = base_color(p - 100, true), has_bg = true;
		}
		// other codes (blink, hidden, ...) are ignored
	};
	for (size_t i = 0; i < s.size();) {
		if (s[i] == '\033' && i + 1 < s.size() && s[i + 1] == '[') {
			flush(), i += 2;
			int cur = 0;
			while (i < s.size() && s[i] != 'm') {
				char c = s[i++];
				if (c >= '0' && c <= '9')
					cur = cur * 10 + (c - '0');
				else if (c == ';') apply(cur), cur = 0;
			}
			if (i < s.size() && s[i] == 'm') apply(cur), i++;
		} else buf += s[i++];
	}
	flush();
	return spans.empty() ? text("") : hbox(spans);
}

// A line count feeds size_t positions, and std::count returns a signed
// difference, so count newlines in size_t directly.
static inline size_t count_newlines(const char* s, size_t n) {
	size_t c = 0;
	for (size_t i = 0; i != n; ++i) if (s[i] == '\n') ++c;
	return c;
}

// Prints newlines so real rows exist below the cursor, then moves back up.
static inline void pad_scroll_rows(size_t newlines, size_t moveup) {
	if (newlines > 0)
		std::cout << std::string(newlines, '\n');
	if (moveup > 0) std::cout << "\033[" << moveup << "A";
}

// One character of a prompt with its combining characters, or one ANSI SGR
// sequence, which takes no column. FTXUI and a terminal decode invalid UTF-8
// in different ways, so each such byte becomes U+FFFD.
struct prompt_cell {
	std::string text;
	size_t width;

	bool is_sgr() const { return text[0] == '\033'; }
	bool is_slash() const { return text == "/" || text == "\\"; }
};

static inline std::vector<prompt_cell> prompt_cells(const std::string& s) {
	std::vector<prompt_cell> cells;
	for (size_t i = 0, end; i < s.size(); i = end) {
		end = i + 1;
		if (s[i] == '\033' && end < s.size() && s[end] == '[') {
			end = std::min(s.find('m', end), s.size() - 1) + 1;
			cells.push_back({ s.substr(i, end - i), 0 });
			continue;
		}
		char32_t ch;
		const size_t size = peek_codepoint(
			reinterpret_cast<const utf8char*>(s.data()) + i,
			s.size() - i, ch);
		std::string text = "\xEF\xBF\xBD";
		if (size != SIZE_MAX) text = s.substr(i, size), end = i + size;
		const size_t width = static_cast<size_t>(ftxui::string_width(text));
		if (width == 0 && !cells.empty() && cells.back().width)
			cells.back().text += text;
		else cells.push_back({ std::move(text), width });
	}
	return cells;
}

static inline size_t cells_width(const std::vector<prompt_cell>& cells,
	size_t from, size_t to)
{
	size_t width = 0;
	for (size_t i = from; i < to; ++i) width += cells[i].width;
	return width;
}

static inline size_t visible_width(const std::string& s) {
	const auto cells = prompt_cells(s);
	return cells_width(cells, 0, cells.size());
}

static constexpr std::string_view prompt_cut_mark = "...";

// Puts the mark in the place of the cells [from, to). The SGR sequences stay,
// so the rest keeps its colors.
static inline std::string cut_cells(const std::vector<prompt_cell>& cells,
	size_t from, size_t to, std::string_view mark)
{
	std::string s;
	for (size_t i = 0; i < cells.size(); ++i) {
		if (i == from) s += mark;
		if (i < from || i >= to || cells[i].is_sgr()) s += cells[i].text;
	}
	return s;
}

// Cuts folders out of the quoted path, so its width gets closer to @p max.
// The file name goes last, because it tells more than its folders.
static inline std::string shorten_quoted_path(const std::string& prompt,
	size_t max)
{
	const auto cells = prompt_cells(prompt);
	const auto is_quote = [](const prompt_cell& c) { return c.text == "\""; };
	const auto open = std::find_if(cells.begin(), cells.end(), is_quote);
	if (open == cells.end()) return prompt;
	const size_t from = static_cast<size_t>(open - cells.begin()) + 1;
	size_t end = cells.size();
	while (!is_quote(cells[end - 1])) --end;
	if (--end <= from) return prompt;
	const size_t mark = prompt_cut_mark.size();
	const size_t path = cells_width(cells, from, end);
	const size_t rest = cells_width(cells, 0, cells.size()) - path;
	const size_t room = std::max(max > rest ? max - rest : 0, mark);
	if (path <= room) return prompt;
	size_t tail = end;
	while (tail > from && !cells[tail - 1].is_slash()) --tail;
	if (tail > from) --tail;
	size_t width = cells_width(cells, tail, end);
	// a cut file name shows no folder, also when a wide character leaves room
	const bool whole_name = width + mark <= room;
	while (width + mark > room) width -= cells[tail++].width;
	size_t head = from;
	for (size_t i = from; whole_name && i < tail; ++i) {
		width += cells[i].width;
		if (width + mark > room) break;
		if (cells[i].is_slash()) head = i + 1;
	}
	return cut_cells(cells, head, tail, prompt_cut_mark);
}

// The columns of the last word and the spaces behind it.
static inline size_t last_word_width(const std::vector<prompt_cell>& cells) {
	size_t width = 0;
	bool in_word = false;
	for (size_t i = cells.size(); i > 0; --i) {
		const prompt_cell& c = cells[i - 1];
		if (c.text == " " && in_word) break;
		if (c.text != " " && c.width) in_word = true;
		width += c.width;
	}
	return width;
}

// Fits a prompt into max columns. The end of a prompt asks for the input, so
// the quoted path gets shorter first, and then the start goes.
static inline std::string fit_prompt(const std::string& prompt, size_t max) {
	const auto whole = prompt_cells(prompt);
	std::string s = cut_cells(whole, 0, 0, "");
	if (cells_width(whole, 0, whole.size()) <= max) return s;
	s = shorten_quoted_path(s, max);
	const auto cells = prompt_cells(s);
	size_t width = cells_width(cells, 0, cells.size());
	if (width <= max) return s;
	const std::string_view mark = last_word_width(cells)
		+ prompt_cut_mark.size() <= max ? prompt_cut_mark : "";
	size_t tail = 0;
	while (width + mark.size() > max) width -= cells[tail++].width;
	return cut_cells(cells, 0, tail, mark);
}

// --- repl_ftxui ------------------------------------------------------------

template <typename evaluator_t>
repl_ftxui<evaluator_t>::repl_ftxui(evaluator_t& re, std::string prompt,
                                    const repl_history_policy& history)
        : re_(re),
          eval_widget_(re, [this](const std::function<void()>& fn) {
		restore_io(fn); }, [this](const std::function<void()>& fn) {
		print_above_frame(fn); }, [this] { return frame_fits(); }),
          prompt_(std::move(prompt)),
          history_(history) {
	link_front(re_, this, [this](auto& e) { e.r_ftx = this; });
}

template <typename evaluator_t>
diagnostics::result<void> repl_ftxui<evaluator_t>::store_history(
	const std::string& s)
{
	return history_.store(s);
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::set_input(const std::string& s) {
	input_text_ = s;
	cursor_pos_ = static_cast<int>(s.size());
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::clear_input() {
	input_text_.clear();
	cursor_pos_ = 0;
}

// History navigation — mirrors repl<>::up/down/ctrl_up/ctrl_down exactly,
// including pushing dirty current input when navigating away from the end.
template <typename evaluator_t>
void repl_ftxui<evaluator_t>::history_up() {
	if (auto t = history_.prev(input_text_)) set_input(*t);
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::history_down() {
	if (auto t = history_.next()) set_input(*t);
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::history_first() {
	if (auto t = history_.first()) set_input(*t);
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::history_last() {
	if (auto t = history_.past_end()) set_input(*t);
}

template <typename evaluator_t>
diagnostics::result<int> repl_ftxui<evaluator_t>::run() {
#ifdef __EMSCRIPTEN__
	return run_interactive();
#else
	return isatty(STDIN_FILENO) ? run_interactive() : run_pipe();
#endif
}

template <typename evaluator_t>
bool repl_ftxui<evaluator_t>::read_pipe_line(std::string& line) {
	using traits = std::char_traits<char>;
	line.clear();
	for (int ch; (ch = std::cin.get()) != traits::eof();) {
		if (std::exchange(cr_ended_, false) && ch == '\n') continue;
		cr_ended_ = ch == '\r';
		if (ch == '\n' || ch == '\r') return true;
		line.push_back(traits::to_char_type(ch));
	}
	return !line.empty();
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::drop_line_feed() {
	if (std::exchange(cr_ended_, false) && std::cin.peek() == '\n')
		std::cin.get();
}

template <typename evaluator_t>
diagnostics::result<int> repl_ftxui<evaluator_t>::run_pipe() {
	using namespace std;
	diagnostics::result<int> res;
#ifdef _WIN32
	// A text mode read of a statement would change the bytes of a secret
	// that stands behind it in the stdio buffer.
	secret_prompt_detail::binary_stdin binary;
	if (!binary.ok()) return res.with_error(diagnostics::code::io_error,
		parser_strings::messages::stdin_binary_failed);
#endif
	re_.reprompt(); // populate prompt_
	string acc, line;
	bool first_line = true;
	cout << prompt_;
	cout.flush();
	while (true) {
		if (!read_pipe_line(line)) {
			cout << "\n";
			break;
		}
		// only the first line starts the input; acc keeps it without the mark
		if (first_line) term::drop_utf8_bom(line), first_line = false;
		cout << line << "\n";
		string full = acc.empty() ? line : acc + "\n" + line;
		if (full.empty()) continue;
		diagnostics::result<int> ran;
		{
			repl_stop_signal::scope stop;
			ran = re_.eval(full);
		}
		const int ret = ran.has_value() ? ran.value() : 0;
		if (ret == 2) {
			acc = std::move(full);
			cout << continuation_prompt_;
			cout.flush();
			continue;
		} // incomplete
		// store on ok and quit (matches repl<>)
		res.merge(store_history(full));
		acc.clear();
		if (eval_failed(ran)) {
			res.merge(std::move(ran));
			return res;
		}
		if (ret == 1) break;
		cout << prompt_;
		cout.flush();
	}
	return end_of_pipe(res, !acc.empty());
}

template <typename evaluator_t>
diagnostics::result<int> repl_ftxui<evaluator_t>::run_interactive() {
	using namespace ftxui;

	auto screen = ScreenInteractive::TerminalOutput();
	screen.TrackMouse(false);
	// Take control of Ctrl+C; handle it in the CatchEvent below.
	screen.ForceHandleCtrlC(false);
	screen_ = &screen;
	re_.reprompt();

	InputOption opt;
	opt.content         = &input_text_;
	opt.cursor_position = &cursor_pos_;
	opt.multiline       = true;
	opt.transform       = [](InputState state) { return state.element; };
	Component input     = Input(opt);

	// Prompt rendered as a left gutter, one row per input line: the prompt,
	// then the continuation prompt. While an evaluation runs, the spinner row
	// replaces the prompt row.
	Component line = Renderer(input, [this, input] {
		const Dimensions size = Terminal::Size();
		frame_columns_ = size.dimx, frame_lines_ = size.dimy;
		// the event comes after the output of this frame
		if (keys_wait_frame_) screen_->PostEvent(Event::Custom);
		frame_rows_ = 1, frame_cursor_row_ = 0;
		if (eval_widget_.active()) return eval_widget_.render();
		Elements rows;
		size_t h = count_newlines(input_text_.data(),
			input_text_.size()) + 1;
		frame_rows_ = h;
		frame_cursor_row_ = count_newlines(input_text_.data(),
			std::min(static_cast<size_t>(cursor_pos_),
				input_text_.size()));
		const size_t max = gutter_max();
		for (size_t i = 0; i != h; ++i)
			rows.push_back(ansi_to_element(gutter(i, max)));
		Element editor = input_text_.empty()
			? (text(" ") | focusCursorBarBlinking)
			: input->Render();
		return hbox({ vbox(std::move(rows)), editor });
	});

	// Is the cursor on the first / last line of the (possibly multiline) buffer?
	auto on_first_line = [this] {
		size_t cp = std::min((size_t) cursor_pos_, input_text_.size());
		return input_text_.find('\n') >= cp; // no '\n' before cursor
	};
	auto on_last_line = [this] {
		size_t cp = std::min((size_t) cursor_pos_, input_text_.size());
		return input_text_.find('\n', cp) == std::string::npos;
	};

	// Prints the prompt and the submitted rows into terminal history before
	// the spinner frame covers them. Keys and Enter in one batch get no draw
	// in between, so each row is printed from the buffer, with one limit.
	auto commit_input_rows = [this] {
		print_above_frame([this] {
			const size_t max = gutter_max();
			for (size_t row = 0, pos = 0, end; pos <= input_text_.size();
				++row, pos = end + 1)
			{
				end = std::min(input_text_.find('\n', pos),
					input_text_.size());
				std::cout << gutter(row, max)
					<< input_text_.substr(pos, end - pos) << '\n';
			}
		});
	};

	auto start_eval = [this](std::string text, bool store,
		bool allow_incomplete) {
		int cursor = cursor_pos_;
		eval_widget_.start(screen_, std::move(text), cursor, store,
			allow_incomplete,
			[this](int result, const std::string& saved_text,
				int saved_cursor, bool save_history,
				bool restore_incomplete) {
				apply_eval_result(result, saved_text, saved_cursor,
					save_history, restore_incomplete);
			});
	};

	Component root;
	// A replayed Enter can start the next evaluation, which then keeps the
	// keys after it.
	auto replay_typed_keys = [&] {
		for (const Event& k : std::exchange(typed_keys_, {})) {
			root->OnEvent(k);
			wipe_key(k);
		}
	};
	auto size_changed = [this] { return !frame_fits(); };
	drop_keys_ = false;
	keys_wait_frame_ = false;
	frame_columns_ = frame_lines_ = 0;
	root = CatchEvent(line, [&](Event e) {
		const bool typed = e != Event::Custom && !e.is_mouse()
			&& !e.is_cursor_position() && !e.is_cursor_shape();
		if (drop_keys_ && typed) {
			if (e == Event::CtrlC) eval_widget_.request_stop();
			wipe_key(e);
			return true;
		}
		if (eval_widget_.active()) {
			if (e == Event::Custom) {
				eval_widget_.handle_custom_event();
				if (!eval_widget_.active()) replay_typed_keys();
			} else if (e == Event::CtrlC) eval_widget_.request_stop();
			else if (typed) {
				// a move leaves the bytes of a short string in e
				typed_keys_.push_back(e);
				wipe_key(e);
			}
			return true;
		}
		if (e == Event::Custom && keys_wait_frame_) {
			if (!size_changed()) {
				keys_wait_frame_ = false;
				replay_typed_keys();
			}
			return true;
		}
		// Enter prints the rows of the input where the last frame stands, so
		// a key after a resize waits for the frame of the new size.
		if (typed && (keys_wait_frame_ || size_changed())) {
			keys_wait_frame_ = true;
			typed_keys_.push_back(e);
			wipe_key(e);
			return true;
		}
		// Single-key hook: let the evaluator claim a keypress (e.g. a
		// single-key continue/quit prompt) before normal editing sees it.
		if constexpr (has_on_repl_key<evaluator_t>) {
			if (std::string k = key_token(e);
				!k.empty())
			{
				auto act = re_.on_repl_key(k);
				if (act.kind == repl_key_action::consume)
					return true;
				if (act.kind == repl_key_action::submit) {
					commit_input_rows();
					start_eval(act.line, false, false);
					return true;
				}
			}
		}
		// Enter starts evaluation and leaves the UI loop responsive.
		if (e == Event::Return) {
			if (input_text_.empty()) return true;
			commit_input_rows();
			start_eval(input_text_, true, true);
			return true;
		}
		// Up/Down: history at the buffer's first/last line, otherwise let the
		// multiline Input move the cursor between lines.
		if (e == Event::ArrowUp) {
			if (on_first_line()) return history_up(), true;
			return false;
		}
		if (e == Event::ArrowDown) {
			if (on_last_line()) return history_down(), true;
			return false;
		}
		if (e == Event::ArrowUpCtrl) return history_first(), true;
		if (e == Event::ArrowDownCtrl) return history_last(), true;
		// Ctrl+A / Ctrl+E: Home / End
		if (e == Event::CtrlA) return cursor_pos_ = 0, true;
		if (e == Event::CtrlE)
			return cursor_pos_ = (int)input_text_.size(), true;
		// Ctrl+K: kill to end of line.
		if (e == Event::CtrlK) {
			size_t cp = std::min((size_t)cursor_pos_,
			                     input_text_.size());
			size_t nl = input_text_.find('\n', cp);
			if (nl == std::string::npos)
				nl = input_text_.size();
			input_text_.erase(cp, nl - cp);
			// cursor_pos_ stays at cp (text after it was removed)
			return true;
		}
		// Ctrl+U: kill to start of line.
		if (e == Event::CtrlU) {
			size_t cp = std::min((size_t)cursor_pos_,
			                     input_text_.size());
			size_t sol = input_text_.rfind('\n',
			        cp > 0 ? cp - 1 : std::string::npos);
			size_t from = sol == std::string::npos ? 0 : sol + 1;
			input_text_.erase(from, cp - from);
			cursor_pos_ = (int)from;
			return true;
		}
		// Ctrl+W: delete word backward (alphanumeric word boundaries).
		if (e == Event::CtrlW) {
			size_t cp = std::min(static_cast<size_t>(cursor_pos_),
			                  input_text_.size());
			if (cp == 0) return true;
			size_t end = cp;
			// skip trailing non-alnum
			while (cp > 0 && !std::isalnum(
			        (unsigned char)input_text_[cp - 1]))
				--cp;
			// skip alnum word
			while (cp > 0 && std::isalnum(
			        (unsigned char)input_text_[cp - 1]))
				--cp;
			input_text_.erase(cp, end - cp);
			cursor_pos_ = static_cast<int>(cp);
			return true;
		}
		// Ctrl+C: cancel a non-empty buffer in place (FTXUI redraws a clean
		// empty prompt); exit when the buffer is already empty.
		if (e == Event::CtrlC) {
			if (input_text_.empty()) return request_end(), true;
			return clear_input(), true;
		}
		// Ctrl+D: always exit.
		if (e == Event::CtrlD) return request_end(), true;
		return false;
	});

	end_requested_ = false;
	loop_running_ = true;
#ifndef _WIN32
	hangup_watch hangup;
#endif
	{
		Loop loop(&screen, root);
#ifndef _WIN32
		hangup.watch();
#endif
		loop.Run();
#ifndef _WIN32
		// no screen counts the exit any more, so pass_on() takes a SIGHUP
		hangup_exit = nullptr;
#endif
	}
	loop_running_ = false;
#ifndef _WIN32
	// Nobody at a closed terminal can send the second SIGHUP that ends the
	// wait for a command, so the first one then ends it.
	while (!eval_widget_.ends_within(std::chrono::seconds(2)))
		if (hangup.terminal_gone()) { hangup.pass_on(); break; }
#endif
	eval_widget_.shutdown();
	drop_typed_keys();
	screen_ = nullptr;
#ifndef _WIN32
	hangup.pass_on();
#endif
	diagnostics::result<int> res;
	res.report().append(std::move(history_report_));
	history_report_ = {};
	return res.with_value(0);
}

template <typename evaluator_t>
repl_eval_widget<evaluator_t>::repl_eval_widget(evaluator_t& evaluator,
	restore_fn restore, restore_fn print_above_frame,
	std::function<bool()> frame_fits)
	: evaluator_(evaluator), restore_(std::move(restore)),
	  print_above_frame_(std::move(print_above_frame)),
	  frame_fits_(std::move(frame_fits)) {}

template <typename evaluator_t>
repl_eval_widget<evaluator_t>::~repl_eval_widget() {
	stop_worker();
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::worker_loop() {
	for (;;) {
		std::function<void()> job;
		{
			std::unique_lock<std::mutex> lock(eval_mutex_);
			eval_cv_.wait(lock,
				[this] { return eval_queued_ || worker_exit_; });
			if (!eval_queued_) return;
			eval_queued_ = false;
			job = std::move(eval_job_);
		}
		job();
		{
			std::lock_guard<std::mutex> lock(eval_mutex_);
			eval_busy_ = false;
		}
		eval_cv_.notify_all();
	}
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::wait_eval() {
	std::unique_lock<std::mutex> lock(eval_mutex_);
	eval_cv_.wait(lock, [this] { return !eval_busy_; });
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::stop_worker() {
	{
		std::lock_guard<std::mutex> lock(eval_mutex_);
		worker_exit_ = true;
	}
	eval_cv_.notify_all();
	if (worker_.joinable()) worker_.join();
}

template <typename evaluator_t>
bool repl_eval_widget<evaluator_t>::active() const {
	return active_.load(std::memory_order_relaxed);
}

template <typename evaluator_t>
auto repl_eval_widget<evaluator_t>::render() const {
	using namespace ftxui;
	using namespace std::chrono;
	int64_t micros = duration_cast<microseconds>(
		steady_clock::now() - started_).count();
	return hbox({ spinner(15, spinner_frame_), text("  evaluating  "),
		text(diagnostics::report::format_time(micros)) });
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::start(ftxui::ScreenInteractive* screen,
	std::string text, int cursor, bool store, bool allow_incomplete,
	completion_fn completion)
{
	screen_ = screen;
	text_ = std::move(text);
	cursor_ = cursor;
	store_ = store;
	allow_incomplete_ = allow_incomplete;
	completion_ = std::move(completion);
	result_ = 0;
	stop_requested_.store(false, std::memory_order_relaxed);
	spinner_frame_ = 0;
	started_ = std::chrono::steady_clock::now();
	done_.store(false, std::memory_order_relaxed);
	active_.store(true, std::memory_order_relaxed);
	{
		std::lock_guard<std::mutex> lock(screen_io_mutex_);
		loop_ended_ = false;
	}
	{
		std::lock_guard<std::mutex> lock(written_mutex_);
		written_.clear();
	}

	stream_lock_ = std::unique_lock<std::mutex>(repl_stream_mutex());
	saved_cout_buf_ = std::cout.rdbuf();
	saved_cerr_buf_ = std::cerr.rdbuf();
	out_tsb_ = std::make_unique<thread_routing_streambuf>(
		saved_cout_buf_, written_, written_mutex_, false);
	err_tsb_ = std::make_unique<thread_routing_streambuf>(
		saved_cerr_buf_, written_, written_mutex_, true);
	std::cout.rdbuf(out_tsb_.get());
	std::cerr.rdbuf(err_tsb_.get());

	ticker_running_.store(true, std::memory_order_relaxed);
	ticker_ = std::thread([this] {
		while (ticker_running_.load(std::memory_order_relaxed)) {
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			post_event(screen_, true);
		}
	});
	// the evaluator reads and sets the options of the thread that runs
	// the REPL, which waits for the worker and leaves them alone meanwhile
	auto job = [this, repo = &idni::options()] {
		options_scope scope(*repo);
		out_tsb_->set_routed_thread(std::this_thread::get_id());
		err_tsb_->set_routed_thread(std::this_thread::get_id());
		auto ran = evaluator_.eval(text_);
		// the interactive REPL prints the error of a stopped text and goes on
		if (eval_failed(ran)) print_eval_report(evaluator_, ran.report());
		result_ = ran.has_value() ? ran.value() : 0;
		done_.store(true, std::memory_order_release);
		post_event(screen_);
	};
	{
		std::lock_guard<std::mutex> lock(eval_mutex_);
		eval_job_ = std::move(job);
		eval_queued_ = true;
		eval_busy_ = true;
		// a run of the REPL after shutdown() starts a new worker
		if (!worker_.joinable()) worker_exit_ = false;
	}
	if (!worker_.joinable())
		worker_ = std::thread([this] { worker_loop(); });
	eval_cv_.notify_all();
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::handle_custom_event() {
	if (!active()) return;
	++spinner_frame_;
	if (clear_requested_.exchange(false)) {
		std::lock_guard<std::mutex> lock(screen_io_mutex_);
		restore_([] { term::clear(); });
	}
	if (done_.load(std::memory_order_acquire)) finish();
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::finish() {
	// The output waits for a frame of the new size, as a key does. The
	// ticker still runs, so its next event comes after that frame.
	if (frame_fits_ && !frame_fits_()) return;
	ticker_running_.store(false, std::memory_order_relaxed);
	if (ticker_.joinable()) ticker_.join();
	wait_eval();
	drain_output(true);
	std::cout.rdbuf(saved_cout_buf_);
	std::cerr.rdbuf(saved_cerr_buf_);
	saved_cout_buf_ = saved_cerr_buf_ = nullptr;
	out_tsb_.reset();
	err_tsb_.reset();
	stream_lock_.unlock();
	stop_requested_.store(false, std::memory_order_relaxed);
	active_.store(false, std::memory_order_relaxed);
	if (completion_)
		completion_(result_, text_, cursor_, store_, allow_incomplete_);
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::drain_output(bool flush_partial) {
	// Complete lines only, unless flush_partial: every run up to the last
	// newline written.
	std::vector<std::pair<bool, std::string>> ready;
	{
		std::lock_guard<std::mutex> lock(written_mutex_);
		if (flush_partial) ready.swap(written_);
		else for (auto it = written_.rbegin(); it != written_.rend(); ++it) {
			size_t newline = it->second.rfind('\n');
			if (newline == std::string::npos) continue;
			auto last = std::prev(it.base());
			ready.assign(written_.begin(), last);
			ready.emplace_back(last->first,
				last->second.substr(0, newline + 1));
			last->second.erase(0, newline + 1);
			written_.erase(written_.begin(), last);
			break;
		}
	}
	std::erase_if(ready, [](const auto& run) { return run.second.empty(); });
	if (ready.empty()) return;
	if (flush_partial && ready.back().second.back() != '\n')
		ready.back().second += '\n';
	std::lock_guard<std::mutex> lock(screen_io_mutex_);
	const auto print = [&] {
		for (const auto& [is_err, run] : ready)
			(is_err ? std::cerr : std::cout) << run << std::flush;
	};
	// The end of the loop restored the terminal, and a second restore throws.
	if (loop_ended_) return print();
	print_above_frame_(print);
}

template <typename evaluator_t>
bool repl_eval_widget<evaluator_t>::post_and_wait(
	const std::function<void()>& task)
{
	bool done = false;
	std::unique_lock<std::mutex> lock(screen_io_mutex_);
	if (loop_ended_) return false;
	ticker_paused_.store(true, std::memory_order_relaxed);
	// The FTXUI senders and its exit stack are not thread safe, so
	// only the loop thread may uninstall and install the screen.
	screen_->Post([this, &task, &done] {
		task();
		std::lock_guard<std::mutex> ran(screen_io_mutex_);
		done = true;
		loop_cv_.notify_all();
	});
	loop_cv_.wait(lock, [this, &done] { return done || loop_ended_; });
	ticker_paused_.store(false, std::memory_order_relaxed);
	return done;
}

template <typename evaluator_t>
bool repl_eval_widget<evaluator_t>::run_on_loop(
	const std::function<void()>& fn)
{
	return post_and_wait([this, &fn] {
		drain_output(true);
		fn();
	});
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::post_event(
	ftxui::ScreenInteractive* screen, bool from_ticker)
{
	// The loop thread resets the sender that PostEvent reads in each restore.
	std::lock_guard<std::mutex> lock(screen_io_mutex_);
	if (from_ticker && (!ticker_running_.load(std::memory_order_relaxed)
		|| ticker_paused_.load(std::memory_order_relaxed))) return;
	if (screen) screen->PostEvent(ftxui::Event::Custom);
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::request_redraw(
	ftxui::ScreenInteractive* screen)
{
	post_event(screen);
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::request_stop() {
	if (active()) stop_requested_.store(true, std::memory_order_relaxed);
}

template <typename evaluator_t>
bool repl_eval_widget<evaluator_t>::stop_requested() const {
	return stop_requested_.load(std::memory_order_relaxed);
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::request_clear() {
	if (!active()) return;
	clear_requested_.store(true, std::memory_order_relaxed);
	post_event(screen_);
}

template <typename evaluator_t>
bool repl_eval_widget<evaluator_t>::ends_within(std::chrono::seconds time) {
	{
		std::lock_guard<std::mutex> lock(screen_io_mutex_);
		loop_ended_ = true;
		loop_cv_.notify_all();
	}
	// the command that runs now ends with the loop
	stop_requested_.store(true, std::memory_order_relaxed);
	std::unique_lock<std::mutex> lock(eval_mutex_);
	return eval_cv_.wait_for(lock, time, [this] { return !eval_busy_; });
}

template <typename evaluator_t>
void repl_eval_widget<evaluator_t>::shutdown() {
	const bool ended = ends_within(std::chrono::seconds(0));
	if (ended && !ticker_.joinable()) return stop_worker();
	ticker_running_.store(false, std::memory_order_relaxed);
	if (ticker_.joinable()) ticker_.join();
	stop_worker();
	drain_output(true);
	if (saved_cout_buf_) std::cout.rdbuf(saved_cout_buf_);
	if (saved_cerr_buf_) std::cerr.rdbuf(saved_cerr_buf_);
	out_tsb_.reset();
	err_tsb_.reset();
	if (stream_lock_.owns_lock()) stream_lock_.unlock();
	active_.store(false, std::memory_order_relaxed);
	screen_ = nullptr;
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::apply_eval_result(int result,
	const std::string& text, int cursor, bool store, bool allow_incomplete)
{
	if (result == 2 && allow_incomplete) {
		input_text_ = text;
		size_t cp = std::min(static_cast<size_t>(cursor), input_text_.size());
		input_text_.insert(cp, 1, '\n');
		cursor_pos_ = static_cast<int>(cp) + 1;
	} else {
		if (store)
			history_report_.append(std::move(store_history(text)).report());
		clear_input();
	}
	if (result == 1) {
		drop_typed_keys();
		request_end();
	} else if (screen_) screen_->PostEvent(ftxui::Event::Custom);
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::request_end() {
	end_requested_ = true;
	if (screen_) screen_->Exit();
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::restore_io(const std::function<void()>& fn) {
	screen_->WithRestoredIO(fn)();
	if (end_requested_ && loop_running_) screen_->Exit();
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::print_above_frame(
	const std::function<void()>& print)
{
	restore_io([&] {
		const size_t height = static_cast<size_t>(
			std::max(screen_->dimy(), 0));
		// The cursor of a frame that fills the terminal has no known row, but
		// a move up ends at the top and a move down at the last row.
		const bool cut = height != 0 && frame_rows_ > height;
		const size_t up = height == 0 ? 0 : cut ? height : frame_cursor_row_;
		if (up > 0) std::cout << "\033[" << up << "A";
		std::cout << "\r\033[J";
		print();
		// The next draw moves as if the cursor stood in the old frame, so the
		// cursor goes to the row that it had there.
		if (height > 0) pad_scroll_rows(height - 1,
			cut ? 0 : height - 1 - frame_cursor_row_);
		std::cout.flush();
	});
}

template <typename evaluator_t>
bool repl_ftxui<evaluator_t>::frame_fits() const {
	const ftxui::Dimensions size = ftxui::Terminal::Size();
	return size.dimx == frame_columns_ && size.dimy == frame_lines_;
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::drop_typed_keys() {
	for (const ftxui::Event& k : typed_keys_) wipe_key(k);
	typed_keys_.clear();
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::set_prompt(const std::string& p) {
	{
		std::lock_guard<std::mutex> lock(prompt_mutex());
		prompt_ = p;
	}
	eval_widget_.request_redraw(screen_);
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::set_continuation_prompt(const std::string& p) {
	{
		std::lock_guard<std::mutex> lock(prompt_mutex());
		continuation_prompt_ = p;
	}
	eval_widget_.request_redraw(screen_);
}

template <typename evaluator_t>
size_t repl_ftxui<evaluator_t>::gutter_max() const {
	// The screen keeps its old width until the first draw after a resize.
	const size_t columns = static_cast<size_t>(
		std::max(ftxui::Terminal::Size().dimx, 0));
	size_t input = 0;
	for (size_t pos = 0, end; pos <= input_text_.size(); pos = end + 1) {
		end = std::min(input_text_.find('\n', pos), input_text_.size());
		input = std::max(input, static_cast<size_t>(
			ftxui::string_width(input_text_.substr(pos, end - pos))));
	}
	++input; // the cursor behind the text
	std::lock_guard<std::mutex> lock(prompt_mutex_);
	return std::max(columns > input ? columns - input : 0,
		std::min(last_word_width(prompt_cells(prompt_)), columns / 2));
}

template <typename evaluator_t>
std::string repl_ftxui<evaluator_t>::gutter(size_t row, size_t max) {
	std::lock_guard<std::mutex> lock(prompt_mutex());
	const std::string prompt = fit_prompt(prompt_, max);
	const std::string continuation = fit_prompt(continuation_prompt_, max);
	size_t pw = visible_width(prompt);
	size_t cw = visible_width(continuation);
	size_t w = std::max(pw, cw);
	// the prompt keeps its column, the continuation prompt ends where it ends
	if (row == 0) return prompt + std::string(w - pw, ' ');
	return std::string(w - cw, ' ') + continuation;
}

template <typename evaluator_t>
void repl_ftxui<evaluator_t>::clear() {
	if (!screen_) return;
	if (eval_widget_.active()) {
		eval_widget_.request_clear();
		return;
	}
	restore_io([] { term::clear(); });
}

// A modal dialog below the last output, with no alternate screen. A signal in
// it calls @p end_below. @p key returns true to close. @p drop_rest drops the
// keys behind it until a gap of secret_key_gap_ms. False when some can stay.
inline bool run_screen_dialog(const std::function<ftxui::Element()>& content,
	const std::function<bool(const ftxui::Event&)>& key,
	const std::function<void()>& end_below, bool drop_rest = false)
{
	using namespace ftxui;
	auto screen = ScreenInteractive::TerminalOutput();
	screen.TrackMouse(false);
	screen.ForceHandleCtrlC(false);
	Component box = Renderer([&] { return content() | border | center; });
#ifndef _WIN32
	// The mode of the dialog.
	termios held{};
	struct sigaction resumed{}, old_resumed{};
	resumed.sa_handler = on_dialog_resumed;
	sigemptyset(&resumed.sa_mask);
	resumed.sa_flags = SA_RESTART;
	dialog_resumed = false;
	const bool watched = ::sigaction(SIGCONT, &resumed, &old_resumed) == 0;
#endif
	using clock = std::chrono::steady_clock;
	bool closed = false, leaving = false, ended = false;
	clock::time_point last_key;
	// The task still runs when the loop takes a signal after the post, so
	// ended alone does not tell that no signal came.
	const auto leave = [&] {
		if (std::exchange(leaving, true)) return;
		screen.Post([&] { ended = true, screen.Exit(); });
	};
	const auto close = [&] {
		closed = true, last_key = clock::now();
		if (!drop_rest) leave();
	};
	// A stop can show the keys typed in it, and a shell can set the echo
	// on. The dialog then closes with no answer.
	const auto close_when_shown = [&] {
#ifndef _WIN32
		using namespace secret_prompt_detail;
		const bool resumed = dialog_resumed.exchange(false);
		// A stop puts back the handlers from before the loop, and the
		// resume installs those of FTXUI again, so ours goes on top again.
		if (resumed) watch_dialog_signals();
		if (!drop_rest) return;
		if (!resumed && !echo_shown()) return;
		if (in_foreground()) set_terminal_mode(held);
		if (!closed) close();
#endif
	};
	Component root = CatchEvent(box, [&](Event e) {
		close_when_shown();
		// the keys behind the key that closes are dropped
		if (closed) last_key = clock::now();
		else if (key(e)) close();
		wipe_key(e);
		return true;
	});
	{
		Loop loop(&screen, root);
#ifndef _WIN32
		::tcgetattr(STDIN_FILENO, &held);
		dialog_signalled = false;
		watch_dialog_signals();
#endif
		// FTXUI posts a task each 15 ms, so the check runs without a key.
		while (!loop.HasQuitted()) {
			loop.RunOnceBlocking();
			close_when_shown();
			if (closed && clock::now() - last_key
					>= std::chrono::milliseconds(secret_key_gap_ms))
				leave();
		}
	}
#ifndef _WIN32
	if (watched) ::sigaction(SIGCONT, &old_resumed, nullptr);
#endif
	ScreenInteractive* below = ScreenInteractive::Active();
	bool dropped = true;
	// The key thread of the screen below can hold keys that it read before
	// the drop. Its end puts them into the queue.
	if (drop_rest && below)
		below->WithRestoredIO([&] { dropped = drop_unread_keys(); })();
	else if (drop_rest) dropped = drop_unread_keys();
	// A signal ended the dialog, so it ends the screen below too.
	if ((!ended || dialog_signalled) && end_below) end_below();
	return dropped;
}

template <typename evaluator_t>
bool repl_ftxui<evaluator_t>::stop_requested() {
	if (!screen_) return repl_stop_signal::requested();
	return eval_widget_.stop_requested();
}

// The dialog of ask_yes_no.
inline diagnostics::result<bool> ask_yes_no_in_dialog(
	const std::string& prompt, const std::function<void()>& end_below)
{
	using namespace ftxui;
	diagnostics::result<bool> r;
	std::optional<bool> answer;
	bool yes_selected = false;
	auto button = [](const char* label, bool selected) {
		Element b = text(label);
		return selected ? b | inverted : b;
	};
	run_screen_dialog([&] {
		return vbox({ text(prompt),
			hbox({ button("[ Yes ]", yes_selected), text(" "),
				button("[ No ]", !yes_selected) }) });
	}, [&](const Event& e) {
		if (e == Event::Character('y') || e == Event::Character('Y'))
			return answer = true, true;
		if (e == Event::Character('n') || e == Event::Character('N'))
			return answer = false, true;
		if (e == Event::Return) return answer = yes_selected, true;
		if (e == Event::Escape || e == Event::CtrlC || e == Event::CtrlD)
			return true;
		if (e == Event::ArrowLeft || e == Event::ArrowRight
				|| e == Event::Tab || e == Event::TabReverse)
			yes_selected = !yes_selected;
		return false;
	}, end_below);
	if (!answer) return r.with_error(diagnostics::code::io_error,
		parser_strings::messages::answer_cancelled);
	return r.with_value(*answer);
}

// The dialog of ask_secret: one star for each character, the bytes of each
// key event in secret_bytes. Over secret_max_size bytes, or with no page
// for a byte, the dialog drops the secret and each later key.
inline diagnostics::result<secret_bytes> ask_secret_in_dialog(
	const std::string& prompt, const std::function<void()>& end_below)
{
	using namespace ftxui;
	diagnostics::result<secret_bytes> r;
	secret_bytes secret;
	size_t chars = 0;
	bool given = false;
	bool too_long = false;
	bool no_memory = false;
	const bool dropped = run_screen_dialog([&] {
		return vbox({ text(prompt),
			hbox({ text(std::string(chars, '*')),
				text(" ") | focusCursorBarBlinking }) });
	}, [&](const Event& e) {
		if (e == Event::Return) return given = true, true;
		if (e == Event::Escape || e == Event::CtrlC || e == Event::CtrlD)
			return true;
		if (too_long || no_memory) return false;
		if (e == Event::Backspace) {
			if (secret.empty()) return false;
			pop_utf8_char(secret);
			--chars;
			return false;
		}
		if (e.is_character()) {
			for (char c : e.input()) if (!secret.try_push_back(c)) {
				no_memory = true;
				secret.clear();
				return false;
			}
			++chars;
			if (secret.size() > secret_max_size) {
				too_long = true;
				secret.clear();
			}
		}
		return false;
	}, end_below, true);
	if (!dropped)
		r.warning(parser_strings::messages::secret_rest_stays);
	if (!given) {
		secret.clear();
		return r.with_error(diagnostics::code::io_error,
			parser_strings::messages::answer_cancelled);
	}
	if (no_memory) return r.with_error(diagnostics::code::out_of_memory,
		parser_strings::messages::secret_out_of_memory);
	if (too_long) return r.with_error(diagnostics::code::out_of_range,
		parser_strings::messages::secret_too_long,
		{ { parser_strings::label::limit, secret_max_size } });
	return r.with_value(std::move(secret));
}

template <typename evaluator_t>
diagnostics::result<secret_bytes> repl_ftxui<evaluator_t>::ask_secret(
	const std::string& prompt)
{
	if (!screen_) {
		drop_line_feed();
		return read_secret(prompt);
	}
	diagnostics::result<secret_bytes> r;
	auto ask = [&] {
		// a later question of an ended REPL would wait for a user who left
		if (end_requested_) {
			r.error(diagnostics::code::io_error,
				parser_strings::messages::answer_cancelled);
			return;
		}
		// Keys typed before the question are no answer, and a replay
		// would put the secret into the input line and the history.
		drop_typed_keys();
		drop_keys_ = true;
		r = ask_secret_in_dialog(prompt, [this] { request_end(); });
		// The queue can hold keys from before the dialog, so the drop
		// ends behind them.
		screen_->Post([this] { drop_keys_ = false; });
	};
	// The nested loop of the dialog suspends this screen itself.
	if (!eval_widget_.active()) ask();
	else if (!eval_widget_.run_on_loop(ask))
		r.error(diagnostics::code::io_error,
			parser_strings::messages::answer_cancelled);
	return r;
}

template <typename evaluator_t>
diagnostics::result<bool> repl_ftxui<evaluator_t>::ask_yes_no(
	const std::string& prompt)
{
	if (!screen_) {
		drop_line_feed();
		return read_yes_no(prompt);
	}
	diagnostics::result<bool> r;
	auto ask = [&] {
		// a later question of an ended REPL would wait for a user who left
		if (end_requested_) {
			r.error(diagnostics::code::io_error,
				parser_strings::messages::answer_cancelled);
			return;
		}
		r = ask_yes_no_in_dialog(prompt, [this] { request_end(); });
	};
	// The nested loop of the dialog suspends this screen itself, so the
	// terminal must not be restored around it.
	if (!eval_widget_.active()) ask();
	else if (!eval_widget_.run_on_loop(ask))
		r.error(diagnostics::code::io_error,
			parser_strings::messages::answer_cancelled);
	return r;
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__REPL_FTXUI_TMPL_H__
