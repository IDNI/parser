// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__SECRET_PROMPT_TMPL_H__
#define __IDNI__PARSER__UTILITY__SECRET_PROMPT_TMPL_H__

#include "secret_prompt.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>

#include "characters.h"
#include "../parser_strings.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#	include <atomic>
#	include <io.h>
#	include <windows.h>
#else
#	include <fcntl.h>
#	include <limits.h>
#	include <poll.h>
#	include <termios.h>
#	include <unistd.h>
#endif

namespace idni {

namespace secret_prompt_detail {

// A local copy of secret bytes, wiped on each path out of its scope.
template <typename T>
struct wiped {
	wiped() = default;
	~wiped() { wipe(reinterpret_cast<std::byte*>(&v), sizeof(v)); }
	wiped(const wiped&) = delete;
	wiped& operator=(const wiped&) = delete;
	T v{};
};

// The line rules of a secret. LF ends the line, and a CR right before the
// end is dropped. A line over the limit or with no memory keeps no byte.
struct secret_line {
	explicit secret_line(size_t max_size) : max_size_(max_size) {}
	// False at the line end, which is no part of the secret.
	bool add(const char& c) {
		if (c == '\n') return false;
		if (cr_) keep('\r');
		cr_ = c == '\r';
		if (!cr_) keep(c);
		return true;
	}
	void refuse() {
		too_long_ = true;
		s_.clear();
	}
	bool refused() const { return too_long_ || no_memory_; }
	void finish(diagnostics::result<secret_bytes>& r) {
		if (no_memory_) r.error(diagnostics::code::out_of_memory,
			parser_strings::messages::secret_out_of_memory);
		else if (too_long_) r.error(diagnostics::code::out_of_range,
			parser_strings::messages::secret_too_long,
			{ { parser_strings::label::limit, max_size_ } });
		else r.emplace(std::move(s_));
	}
private:
	// An input with no line end must not grow the locked pages.
	void keep(const char& c) {
		if (refused()) return;
		if (!s_.try_push_back(c)) {
			no_memory_ = true;
			s_.clear();
		} else if (s_.size() > max_size_) refuse();
	}
	size_t max_size_;
	secret_bytes s_;
	bool cr_ = false;
	bool too_long_ = false;
	bool no_memory_ = false;
};

// The read result when a console control event ends the read.
inline constexpr int read_cancelled = -2;

#ifdef _WIN32
// The console host edits a line in LINE_INPUT_BUFFER_SIZE (256) units, CR
// LF included (microsoft/terminal, MIT license). It cuts a longer line.
inline constexpr size_t terminal_line_limit = 254;

inline HANDLE stdin_handle() {
	return reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stdin)));
}

// A console control event runs on its own thread, and the default action
// ends the process, so the handler gives the echo back first.
inline HANDLE echo_handle = INVALID_HANDLE_VALUE;
inline DWORD echo_mode = 0;
inline std::atomic<bool> console_event{ false };

inline BOOL WINAPI restore_echo(DWORD) {
	::SetConsoleMode(echo_handle, echo_mode);
	console_event = true;
	return FALSE;
}

struct echo_guard {
	echo_guard(HANDLE h, DWORD mode) {
		echo_handle = h, echo_mode = mode;
		console_event = false;
		ok = ::SetConsoleCtrlHandler(restore_echo, TRUE) != 0;
	}
	~echo_guard() {
		if (!ok) return;
		::SetConsoleMode(echo_handle, echo_mode);
		::SetConsoleCtrlHandler(restore_echo, FALSE);
	}
	echo_guard(const echo_guard&) = delete;
	echo_guard& operator=(const echo_guard&) = delete;
	bool ok = false;
};

// One UTF-16 unit from the console: @p pending first, when it holds one.
inline int read_console_unit(HANDLE h, wchar_t& pending, wchar_t& w) {
	if (pending != 0) { w = pending, pending = 0; return 1; }
	DWORD n = 0;
	::SetLastError(ERROR_SUCCESS);
	const BOOL read = ::ReadConsoleW(h, &w, 1, &n, nullptr);
	if (read && n == 1) {
		if (!console_event) return 1;
		// A system that goes on after the event shows the line, so it is
		// no secret. Its rest must not reach the next read.
		while (w != L'\n' && ::ReadConsoleW(h, &w, 1, &n, nullptr)
			&& n == 1) {}
		return read_cancelled;
	}
	// Ctrl+C gives success and no unit, as the end of the input does.
	if (::GetLastError() == ERROR_OPERATION_ABORTED || console_event)
		return read_cancelled;
	return read ? 0 : -1;
}

// One code point from the console. 1 for a code point, 0 at the end of
// the input, < 0 as read_console_unit. A surrogate with no pair gives
// U+FFFD, and a unit after a lone high surrogate stays in @p pending.
inline int read_console_char(HANDLE h, wchar_t& pending, char32_t& cp) {
	wiped<wchar_t[2]> units;
	wchar_t (&w)[2] = units.v;
	int n = read_console_unit(h, pending, w[0]);
	if (n != 1) return n;
	cp = w[0];
	if (w[0] >= 0xDC00 && w[0] <= 0xDFFF) cp = 0xFFFD;
	else if (w[0] >= 0xD800 && w[0] <= 0xDBFF) {
		cp = 0xFFFD;
		n = read_console_unit(h, pending, w[1]);
		if (n < 0) return n;
		if (n == 1 && w[1] >= 0xDC00 && w[1] <= 0xDFFF)
			cp = 0x10000 + ((char32_t(w[0]) - 0xD800) << 10)
				+ (char32_t(w[1]) - 0xDC00);
		else if (n == 1) pending = w[1];
	}
	return 1;
}
#else
// The line size from which the line discipline can cut a line.
inline size_t terminal_line_limit() {
#ifdef __linux__
	// termios(3): a line holds 4095 bytes and its line end.
	return 4095;
#else
	// POSIX gives the limit as MAX_CANON, with a least value of 255.
	const long n = ::fpathconf(STDIN_FILENO, _PC_MAX_CANON);
	return n > 0 ? static_cast<size_t>(n) : _POSIX_MAX_CANON;
#endif
}

// The signals that end a process while it waits for a line. Each one
// gives the echo back, then acts as the program wants.
inline constexpr int prompt_signals[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT };
inline termios echo_saved{};
inline struct sigaction prompt_old[std::size(prompt_signals)]{};
inline volatile std::sig_atomic_t prompt_signal = 0;
// The handler writes one byte here, so a poll on stdin wakes also when
// the signal comes before the poll or runs on another thread.
inline int prompt_wake[2] = { -1, -1 };

inline void on_prompt_signal(int sig) {
	const int saved = errno;
	::tcsetattr(STDIN_FILENO, TCSANOW, &echo_saved);
	prompt_signal = sig;
	if (prompt_wake[1] >= 0) {
		const char b = 1;
		[[maybe_unused]] const ssize_t n = ::write(prompt_wake[1], &b, 1);
	}
	errno = saved;
}

inline bool open_wake_pipe() {
	if (::pipe(prompt_wake) != 0) {
		prompt_wake[0] = prompt_wake[1] = -1;
		return false;
	}
	for (int fd : prompt_wake) {
		const int flags = ::fcntl(fd, F_GETFL);
		if (flags == -1 || ::fcntl(fd, F_SETFD, FD_CLOEXEC) == -1
				|| ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1)
			return false;
	}
	return true;
}

inline void close_wake_pipe() {
	for (int& fd : prompt_wake) if (fd >= 0) ::close(fd), fd = -1;
}

struct echo_guard {
	explicit echo_guard(const termios& saved) {
		echo_saved = saved;
		prompt_signal = 0;
		ok = open_wake_pipe();
		struct sigaction sa{};
		sa.sa_handler = on_prompt_signal;
		sigemptyset(&sa.sa_mask);
		sa.sa_flags = 0;
		while (ok && set != std::size(prompt_signals)) {
			ok = ::sigaction(prompt_signals[set], &sa,
				&prompt_old[set]) == 0;
			if (ok) ++set;
		}
	}
	~echo_guard() {
		::tcsetattr(STDIN_FILENO, TCSANOW, &echo_saved);
		for (size_t i = 0; i != set; ++i)
			::sigaction(prompt_signals[i], &prompt_old[i], nullptr);
		close_wake_pipe();
		// The program sees the signal as if no prompt ran: a default
		// action ends the process now, with the echo back.
		if (prompt_signal != 0) std::raise(prompt_signal);
	}
	echo_guard(const echo_guard&) = delete;
	echo_guard& operator=(const echo_guard&) = delete;
	bool ok = false;
	// The count of the handlers that are set.
	size_t set = 0;
};
#endif

// 1 for a byte, 0 at the end of the input, -1 on an error. The terminal
// is read past the stdio buffer, so no copy of the secret stays there.
// A pipe is read through stdio, so the order with earlier reads stays.
inline int read_byte(bool terminal, char& c) {
	if (!terminal) {
		wiped<int> ch;
		ch.v = std::fgetc(stdin);
		if (ch.v == EOF) return std::ferror(stdin) ? -1 : 0;
		c = static_cast<char>(ch.v);
		return 1;
	}
#ifndef _WIN32
	for (;;) {
		pollfd fds[2] = { { STDIN_FILENO, POLLIN, 0 },
			{ prompt_wake[0], POLLIN, 0 } };
		const int ready = ::poll(fds, 2, -1);
		if (prompt_signal != 0 || (ready > 0 && fds[1].revents)) return -1;
		if (ready < 0) {
			if (errno == EINTR) continue;
			return -1;
		}
		const ssize_t n = ::read(STDIN_FILENO, &c, 1);
		if (n >= 0) return n == 1 ? 1 : 0;
		if (errno != EINTR) return -1;
	}
#else
	return -1;
#endif
}

} // namespace secret_prompt_detail

inline diagnostics::result<secret_bytes> read_secret(std::string_view prompt,
	size_t max_size)
{
	using namespace secret_prompt_detail;
	using messages = parser_strings::messages;
	diagnostics::result<secret_bytes> r;
	std::cerr << prompt << std::flush;
	bool terminal = false;
	std::optional<echo_guard> guard;
	// A line of this size is refused, because the terminal can cut it.
	size_t cut_at = std::numeric_limits<size_t>::max();
#ifdef _WIN32
	const HANDLE handle = stdin_handle();
	DWORD mode = 0;
	terminal = handle != INVALID_HANDLE_VALUE
		&& GetConsoleMode(handle, &mode);
	if (terminal) {
		cut_at = terminal_line_limit;
		// The handler comes first, so an event never leaves the echo off.
		guard.emplace(handle, mode);
		if (!guard->ok) {
			guard.reset();
			r.error(diagnostics::code::io_error,
				messages::secret_signals_unwatched);
			return r;
		}
		if (!SetConsoleMode(handle, mode & ~DWORD{ ENABLE_ECHO_INPUT })) {
			guard.reset();
			r.error(diagnostics::code::io_error,
				messages::secret_console_echo);
			return r;
		}
	}
#else
	terminal = isatty(STDIN_FILENO);
	if (terminal) {
		termios saved{};
		if (tcgetattr(STDIN_FILENO, &saved) != 0) {
			r.error(diagnostics::code::io_error,
				messages::secret_terminal_mode);
			return r;
		}
		if (saved.c_lflag & ICANON) cut_at = terminal_line_limit();
		// The handlers come first, so a signal never leaves the echo off.
		guard.emplace(saved);
		if (!guard->ok) {
			guard.reset();
			r.error(diagnostics::code::io_error,
				messages::secret_signals_unwatched);
			return r;
		}
		// ICANON stays, so the terminal keeps its line editing.
		termios quiet = saved;
		quiet.c_lflag &= ~static_cast<tcflag_t>(ECHO);
		if (tcsetattr(STDIN_FILENO, TCSANOW, &quiet) != 0) {
			guard.reset();
			r.error(diagnostics::code::io_error,
				messages::secret_terminal_echo);
			return r;
		}
	}
#endif
	secret_line line(std::min(max_size, cut_at - 1));
	size_t line_size = 0;
#ifdef _WIN32
	wiped<wchar_t> pending;
#endif
	for (;;) {
		wiped<char32_t> cp;
		wiped<char> c;
		int n = 0;
#ifdef _WIN32
		// The console gives UTF-16, so the secret is UTF-8 as on POSIX.
		if (terminal) {
			n = read_console_char(handle, pending.v, cp.v);
			c.v = cp.v < 0x80 ? static_cast<char>(cp.v) : '\0';
			// The CR of the console is the line end.
			if (c.v != '\r') line_size += cp.v > 0xFFFF ? 2 : 1;
		} else
#endif
		n = read_byte(terminal, c.v), ++line_size;
		bool cancelled = n == read_cancelled;
#ifndef _WIN32
		cancelled = n < 0 && prompt_signal != 0;
#endif
		if (n < 0) {
			std::cerr << '\n';
			r.error(diagnostics::code::io_error, cancelled
				? messages::answer_cancelled
				: messages::secret_read_failed);
			return r;
		}
		if (n == 0 || c.v == '\n') break;
		if (line_size >= cut_at) line.refuse();
		if (cp.v >= 0x80) {
			wiped<utf8char[4]> buf;
			const size_t k = emit_codepoint(cp.v, buf.v);
			for (size_t i = 0; i != k; ++i)
				line.add(reinterpret_cast<const char&>(buf.v[i]));
		} else line.add(c.v);
	}
	std::cerr << '\n';
	// Each return names r, so r is the returned object and no move of its
	// optional value happens, which g++ reads as maybe uninitialized.
	line.finish(r);
	return r;
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__SECRET_PROMPT_TMPL_H__
