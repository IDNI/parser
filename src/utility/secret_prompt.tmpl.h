// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__SECRET_PROMPT_TMPL_H__
#define __IDNI__PARSER__UTILITY__SECRET_PROMPT_TMPL_H__

#include "secret_prompt.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <iostream>
#include <iterator>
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
#	include <io.h>
#	include <windows.h>
#else
#	include <fcntl.h>
#	include <poll.h>
#	include <termios.h>
#	include <unistd.h>
#endif

namespace idni {

namespace secret_prompt_detail {

#ifdef _WIN32
inline HANDLE stdin_handle() {
	return reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stdin)));
}

// A console control event runs on its own thread, and the default action
// ends the process, so the handler gives the echo back first.
inline HANDLE echo_handle = INVALID_HANDLE_VALUE;
inline DWORD echo_mode = 0;

inline BOOL WINAPI restore_echo(DWORD) {
	::SetConsoleMode(echo_handle, echo_mode);
	return FALSE;
}

struct echo_guard {
	echo_guard(HANDLE h, DWORD mode) {
		echo_handle = h, echo_mode = mode;
		::SetConsoleCtrlHandler(restore_echo, TRUE);
	}
	~echo_guard() {
		::SetConsoleMode(echo_handle, echo_mode);
		::SetConsoleCtrlHandler(restore_echo, FALSE);
	}
	echo_guard(const echo_guard&) = delete;
	echo_guard& operator=(const echo_guard&) = delete;
};

// One UTF-16 unit from the console: @p pending first, when it holds one.
inline int read_console_unit(HANDLE h, wchar_t& pending, wchar_t& w) {
	if (pending != 0) { w = pending, pending = 0; return 1; }
	DWORD n = 0;
	if (!::ReadConsoleW(h, &w, 1, &n, nullptr)) return -1;
	return n == 1 ? 1 : 0;
}

// One code point from the console. 1 for a code point, 0 at the end of
// the input, -1 on an error. A surrogate without its pair gives U+FFFD,
// and a unit after a lone high surrogate stays in @p pending.
inline int read_console_char(HANDLE h, wchar_t& pending, char32_t& cp) {
	wchar_t w[2] = {};
	int n = read_console_unit(h, pending, w[0]);
	if (n != 1) return n;
	cp = w[0];
	if (w[0] >= 0xDC00 && w[0] <= 0xDFFF) cp = 0xFFFD;
	else if (w[0] >= 0xD800 && w[0] <= 0xDBFF) {
		cp = 0xFFFD;
		n = read_console_unit(h, pending, w[1]);
		if (n < 0) return -1;
		if (n == 1 && w[1] >= 0xDC00 && w[1] <= 0xDFFF)
			cp = 0x10000 + ((char32_t(w[0]) - 0xD800) << 10)
				+ (char32_t(w[1]) - 0xDC00);
		else if (n == 1) pending = w[1];
	}
	wipe(reinterpret_cast<std::byte*>(w), sizeof(w));
	return 1;
}
#else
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
		::fcntl(fd, F_SETFD, FD_CLOEXEC);
		::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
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
		for (size_t i = 0; i != std::size(prompt_signals); ++i)
			::sigaction(prompt_signals[i], &sa, &prompt_old[i]);
	}
	~echo_guard() {
		::tcsetattr(STDIN_FILENO, TCSANOW, &echo_saved);
		for (size_t i = 0; i != std::size(prompt_signals); ++i)
			::sigaction(prompt_signals[i], &prompt_old[i], nullptr);
		close_wake_pipe();
		// The program sees the signal as if no prompt ran: a default
		// action ends the process now, with the echo back.
		if (prompt_signal != 0) std::raise(prompt_signal);
	}
	echo_guard(const echo_guard&) = delete;
	echo_guard& operator=(const echo_guard&) = delete;
	bool ok = false;
};
#endif

// 1 for a byte, 0 at the end of the input, -1 on an error. The terminal
// is read past the stdio buffer, so no copy of the secret stays there.
// A pipe is read through stdio, so the order with earlier reads stays.
inline int read_byte(bool terminal, char& c) {
	if (!terminal) {
		const int ch = std::fgetc(stdin);
		if (ch == EOF) return std::ferror(stdin) ? -1 : 0;
		c = static_cast<char>(ch);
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
#ifdef _WIN32
	const HANDLE handle = stdin_handle();
	DWORD mode = 0;
	terminal = handle != INVALID_HANDLE_VALUE
		&& GetConsoleMode(handle, &mode);
	if (terminal) {
		guard.emplace(handle, mode);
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
	secret_bytes s;
	bool no_memory = false;
	// With no page, the read goes on to the line end, so no rest of the
	// secret stays in the input for the next read.
	const auto add = [&](char b) {
		if (no_memory || s.try_push_back(b)) return;
		no_memory = true;
		s.clear();
	};
	bool cr = false;
	bool too_long = false;
#ifdef _WIN32
	wchar_t pending = 0;
#endif
	for (;;) {
		char32_t cp = 0;
		char c = 0;
		int n = 0;
#ifdef _WIN32
		// The console gives UTF-16, so the secret is UTF-8 as on POSIX.
		if (terminal) {
			n = read_console_char(handle, pending, cp);
			c = cp < 0x80 ? static_cast<char>(cp) : '\0';
		} else
#endif
		n = read_byte(terminal, c);
#ifndef _WIN32
		if (n < 0 && prompt_signal != 0) {
			std::cerr << '\n';
			s.clear();
			r.error(diagnostics::code::io_error,
				messages::answer_cancelled);
			return r;
		}
#endif
		if (n < 0) {
			std::cerr << '\n';
			r.error(diagnostics::code::io_error,
				messages::secret_read_failed);
			return r;
		}
		if (n == 0 || c == '\n') break;
		if (too_long) continue;
		if (cr) add('\r');
		cr = c == '\r';
		if (cr) continue;
		if (cp >= 0x80) {
			utf8char buf[4];
			const size_t k = emit_codepoint(cp, buf);
			for (size_t i = 0; i != k; ++i)
				add(static_cast<char>(buf[i]));
			wipe(reinterpret_cast<std::byte*>(buf), sizeof(buf));
		} else add(c);
		cp = 0, c = 0;
		// A pipe with no line end must not grow the locked pages.
		if (s.size() > max_size) {
			too_long = true;
			s.clear();
		}
	}
	std::cerr << '\n';
	if (no_memory) {
		r.error(diagnostics::code::out_of_memory,
			messages::secret_out_of_memory);
		return r;
	}
	if (too_long) {
		r.error(diagnostics::code::out_of_range,
			messages::secret_too_long,
			{ { parser_strings::label::limit, max_size } });
		return r;
	}
	// Each return names r, so r is the returned object and no move of its
	// optional value happens, which g++ reads as maybe uninitialized.
	r.emplace(std::move(s));
	return r;
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__SECRET_PROMPT_TMPL_H__
