// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__SECRET_PROMPT_TMPL_H__
#define __IDNI__PARSER__UTILITY__SECRET_PROMPT_TMPL_H__

#include "secret_prompt.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>

#include "characters.h"
#include "../parser_strings.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#	include <fcntl.h>
#	include <io.h>
#	include <windows.h>
#	if defined(__MINGW32__) && defined(_UCRT)
// The UCRT has this call, and the MinGW header does not declare it.
extern "C" int __cdecl _get_stream_buffer_pointers(FILE* stream,
	char*** base, char*** next, int** count);
#	endif
#else
#	include <fcntl.h>
#	include <limits.h>
#	include <poll.h>
#	include <signal.h>
#	include <sys/stat.h>
#	include <termios.h>
#	include <unistd.h>
#endif

namespace idni {

namespace secret_prompt_detail {

// A local copy of secret bytes, wiped on each path out of its scope.
template <typename T>
struct wiped {
	static_assert(std::is_trivially_copyable_v<T>);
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

// Writes to std::cerr through an own stream. A write that a signal breaks
// then throws nothing and fails no later output of the program.
inline void show(std::string_view text) {
	if (!std::cerr.good()) return;
	const bool failed = std::ferror(stderr) != 0;
	std::ostream out(std::cerr.rdbuf());
	out << text << std::flush;
	if (!failed) std::clearerr(stderr);
}

// The results of a read of one byte or one unit.
inline constexpr int read_got = 1;
inline constexpr int read_end = 0;
inline constexpr int read_failed = -1;
// A signal or a console control event ended the read.
inline constexpr int read_cancelled = -2;
// The process was stopped, so the question starts again.
inline constexpr int read_restart = -3;
// No key came in time.
inline constexpr int read_none = -4;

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
// Each echo change and the event flag change under this lock, so no order
// of an event and a read leaves the echo off.
inline SRWLOCK echo_lock = SRWLOCK_INIT;

struct echo_locked {
	echo_locked() { ::AcquireSRWLockExclusive(&echo_lock); }
	~echo_locked() { ::ReleaseSRWLockExclusive(&echo_lock); }
	echo_locked(const echo_locked&) = delete;
	echo_locked& operator=(const echo_locked&) = delete;
};

inline BOOL WINAPI restore_echo(DWORD) {
	echo_locked lock;
	::SetConsoleMode(echo_handle, echo_mode);
	console_event = true;
	return FALSE;
}

struct echo_guard {
	echo_guard(HANDLE h, DWORD mode) {
		{
			echo_locked lock;
			echo_handle = h, echo_mode = mode;
			console_event = false;
		}
		ok = ::SetConsoleCtrlHandler(restore_echo, TRUE) != 0;
	}
	~echo_guard() {
		if (!ok) return;
		give_back();
		::SetConsoleCtrlHandler(restore_echo, FALSE);
	}
	echo_guard(const echo_guard&) = delete;
	echo_guard& operator=(const echo_guard&) = delete;
	int take_echo_off() {
		echo_locked lock;
		if (console_event) return read_cancelled;
		return ::SetConsoleMode(echo_handle,
			echo_mode & ~DWORD{ ENABLE_ECHO_INPUT })
			? read_got : read_failed;
	}
	bool give_back() {
		echo_locked lock;
		return ::SetConsoleMode(echo_handle, echo_mode) != 0;
	}
	bool drop_typed() {
		return ::FlushConsoleInputBuffer(echo_handle) != 0;
	}
	bool ok = false;
};

// A text mode stream cuts a line at byte 0x1A and drops a CR.
struct binary_stdin {
	binary_stdin() : fd(_fileno(stdin)),
		old(fd < 0 ? -1 : _setmode(fd, _O_BINARY)) {}
	~binary_stdin() { if (old != -1) _setmode(fd, old); }
	binary_stdin(const binary_stdin&) = delete;
	binary_stdin& operator=(const binary_stdin&) = delete;
	bool ok() const { return old != -1; }
	const int fd;
	const int old;
};

// The count of the bytes in the stdio buffer of stdin, -1 on an error.
inline int stdin_buffered() {
#if defined(_UCRT) || defined(_MSC_VER)
	char** base = nullptr;
	char** next = nullptr;
	int* count = nullptr;
	if (::_get_stream_buffer_pointers(stdin, &base, &next, &count) != 0)
		return -1;
	return std::max(0, *count);
#else
	return std::max(0, stdin->_cnt);
#endif
}

// Reads past the stdio buffer when it is empty. Else the buffer would keep
// raw CR LF line ends for the next text mode read of the program.
inline int read_pipe_byte(char& c) {
	const int fd = _fileno(stdin);
	if (fd < 0) return read_failed;
	const int buffered = stdin_buffered();
	if (buffered < 0) return read_failed;
	if (buffered == 0) {
		const int n = _read(fd, &c, 1);
		return n == 1 ? read_got : n == 0 ? read_end : read_failed;
	}
	wiped<int> ch;
	ch.v = std::fgetc(stdin);
	if (ch.v == EOF) return std::ferror(stdin) ? read_failed : read_end;
	c = static_cast<char>(ch.v);
	return read_got;
}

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

// The signals that a read of a terminal catches. The first ones end it.
inline constexpr int prompt_signals[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT,
	SIGPIPE, SIGALRM, SIGCONT };
inline constexpr size_t ending_signals = 6;
inline struct sigaction prompt_old[std::size(prompt_signals)]{};
// The signals that came and that wait for the program.
inline std::atomic<bool> prompt_came[std::size(prompt_signals)]{};
inline std::atomic<bool> prompt_resumed{ false };
// The handlers that run now, on each thread.
inline std::atomic<int> prompt_handlers{ 0 };
// A handler writes one byte here, so a poll on stdin wakes also when the
// signal comes before the poll or runs on another thread. -1: no read.
inline int prompt_wake_read = -1;
inline std::atomic<int> prompt_wake_write{ -1 };

inline bool prompt_cancelled() {
	for (size_t i = 0; i != ending_signals; ++i)
		if (prompt_came[i]) return true;
	return false;
}

// The process gets the signal and not this thread, which can block it.
inline void hand_over(size_t i) {
	if (prompt_came[i].exchange(false))
		::kill(::getpid(), prompt_signals[i]);
}

inline void on_prompt_signal(int sig) {
	const int saved = errno;
	++prompt_handlers;
	size_t i = 0;
	while (prompt_signals[i] != sig) ++i;
	prompt_came[i] = true;
	if (sig == SIGCONT) prompt_resumed = true;
	const int fd = prompt_wake_write;
	if (fd >= 0) {
		const char b = 1;
		[[maybe_unused]] const ssize_t n = ::write(fd, &b, 1);
	}
	--prompt_handlers;
	// The read ended before this thread could tell it about the signal.
	if (fd < 0) hand_over(i);
	errno = saved;
}

inline bool open_wake_pipe() {
	int fds[2];
	if (::pipe(fds) != 0) return false;
	prompt_wake_read = fds[0], prompt_wake_write = fds[1];
	for (int fd : fds) {
		const int flags = ::fcntl(fd, F_GETFL);
		if (flags == -1 || ::fcntl(fd, F_SETFD, FD_CLOEXEC) == -1
				|| ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1)
			return false;
	}
	return true;
}

inline void close_wake_pipe() {
	const int fd = prompt_wake_write.exchange(-1);
	// A handler on another thread can still write to this number.
	while (prompt_handlers != 0) ::poll(nullptr, 0, 1);
	if (fd >= 0) ::close(fd);
	if (prompt_wake_read >= 0) ::close(prompt_wake_read);
	prompt_wake_read = -1;
}

// A master side of a pty has the name of another terminal, and the group
// of its slave side.
inline bool stdin_is_master() { return ::ptsname(STDIN_FILENO) != nullptr; }

// True when the terminal takes a mode change of this process. A terminal
// that does not control the process takes it always.
inline bool in_foreground() {
#ifdef __EMSCRIPTEN__
	return true;
#else
	const pid_t group = ::tcgetpgrp(STDIN_FILENO);
	return group < 0 || group == ::getpgrp() || stdin_is_master();
#endif
}

inline bool echo_is_on() {
	termios now{};
	return ::tcgetattr(STDIN_FILENO, &now) == 0 && (now.c_lflag & ECHO);
}

// True when a read must drop its line. wasm has the echo on always.
inline bool echo_shown() {
#ifdef __EMSCRIPTEN__
	return false;
#else
	return echo_is_on();
#endif
}

inline bool set_terminal_mode(const termios& mode) {
	int r;
	do r = ::tcsetattr(STDIN_FILENO, TCSANOW, &mode);
	while (r != 0 && errno == EINTR);
	return r == 0;
}

// Stops a background process until it is in the foreground: the system
// sends SIGTTOU for tcdrain. False when no stop is possible.
inline bool wait_for_foreground() {
	struct sigaction now{};
	if (::sigaction(SIGTTOU, nullptr, &now) != 0
			|| now.sa_handler != SIG_DFL)
		return false;
	return ::tcdrain(STDIN_FILENO) == 0 ? in_foreground() : errno == EINTR;
}

// An own open terminal: O_NONBLOCK on stdin changes other programs, and a
// blocking read sees no signal that comes between a poll and the read.
// A wasm pipe looks like a terminal.
inline int open_terminal() {
#ifndef __EMSCRIPTEN__
	char name[256];
	if (!stdin_is_master()
			&& ::ttyname_r(STDIN_FILENO, name, sizeof(name)) == 0)
		if (const int fd = ::open(name, O_RDONLY | O_NOCTTY | O_NONBLOCK
				| O_CLOEXEC); fd >= 0)
			return fd;
#endif
	return STDIN_FILENO;
}

// True when @p fd is the terminal of stdin, which in_foreground() reads.
inline bool same_terminal_as_stdin(int fd) {
	struct stat own{}, in{};
	return ::fstat(fd, &own) == 0 && ::fstat(STDIN_FILENO, &in) == 0
		&& S_ISCHR(own.st_mode) && S_ISCHR(in.st_mode)
		&& own.st_rdev == in.st_rdev;
}

// The terminal while a question reads it: it catches the signals, holds
// the mode of the read, and gives the mode of the program back.
struct terminal_prompt {
	// Reads with the mode of the terminal, with no echo and no stop key.
	terminal_prompt() {
		ok = open_wake_pipe();
		struct sigaction sa{};
		sa.sa_handler = on_prompt_signal;
		sigemptyset(&sa.sa_mask);
		while (ok && set != std::size(prompt_signals)) {
			const int sig = prompt_signals[set];
			ok = ::sigaction(sig, nullptr, &prompt_old[set]) == 0;
			// A program that handles or ignores these two reads on.
			const bool keep = (sig == SIGPIPE || sig == SIGALRM)
				&& prompt_old[set].sa_handler != SIG_DFL;
			if (ok && !keep) ok = ::sigaction(sig, &sa, nullptr) == 0;
			if (ok) ++set;
		}
		fd = open_terminal();
		stdin_terminal = same_terminal_as_stdin(fd);
	}
	// Reads with @p held, and gives it back after the read.
	explicit terminal_prompt(const termios& held) : terminal_prompt() {
		after = quiet = held;
		have_mode = true;
	}
	~terminal_prompt() {
		give_back();
		if (fd != STDIN_FILENO) ::close(fd);
		for (size_t i = 0; i != set; ++i)
			::sigaction(prompt_signals[i], &prompt_old[i], nullptr);
		close_wake_pipe();
		// The program sees each signal as if no prompt ran: a default
		// action ends the process now, with the echo back.
		for (size_t i = 0; i != std::size(prompt_signals); ++i) hand_over(i);
	}
	terminal_prompt(const terminal_prompt&) = delete;
	terminal_prompt& operator=(const terminal_prompt&) = delete;

	// A background process must not change the mode of another program.
	int take_echo_off() {
		for (;;) {
			prompt_resumed = false;
			if (prompt_cancelled()) return read_cancelled;
			if (!in_foreground()) {
				if (!wait_for_foreground()) return read_cancelled;
				continue;
			}
			if (!have_mode) {
				if (::tcgetattr(STDIN_FILENO, &after) != 0)
					return read_failed;
				quiet = after;
				// ICANON stays, so the terminal keeps its line editing. A
				// stop key is a byte, because a stop shows typed bytes.
				quiet.c_lflag &= ~static_cast<tcflag_t>(ECHO);
				quiet.c_cc[VSUSP] = _POSIX_VDISABLE;
#ifdef VDSUSP
				quiet.c_cc[VDSUSP] = _POSIX_VDISABLE;
#endif
				have_mode = true;
			}
			// poll waits for VMIN bytes, and the read takes one.
			if (!(quiet.c_lflag & ICANON))
				quiet.c_cc[VMIN] = 1, quiet.c_cc[VTIME] = 0;
			changed = true;
			return set_terminal_mode(quiet) ? read_got : read_failed;
		}
	}
	// False when the echo can stay off. A background process changes no
	// mode, so it only looks.
	bool give_back() {
		if (!changed) return true;
		if (!in_foreground()) return !(after.c_lflag & ECHO) || echo_is_on();
		changed = !set_terminal_mode(after);
		return !changed;
	}
	// Starts the question again. A byte that came with the echo on is
	// dropped, so it is no part of the secret.
	int ask_again() {
		const int n = take_echo_off();
		return n == read_got && !drop_typed() ? read_failed : n;
	}
	// Drops the bytes that nobody read. False when they can stay: a
	// background process drops none, because the next bytes can belong to
	// another program.
	bool drop_typed() {
#ifdef __EMSCRIPTEN__
		return true;
#else
		if (!in_foreground()) return false;
		int r;
		do r = ::tcflush(STDIN_FILENO, TCIFLUSH);
		while (r != 0 && errno == EINTR);
		return r == 0;
#endif
	}
	// read_got when @p ready_fd is ready for @p events. A signal ends the
	// wait, also one that another thread takes.
	int wait_for(int ready_fd, short events, int timeout_ms = -1) {
		for (;;) {
			if (prompt_cancelled()) return read_cancelled;
			if (prompt_resumed) return read_restart;
			pollfd fds[2] = { { ready_fd, events, 0 },
				{ prompt_wake_read, POLLIN, 0 } };
			const int ready = ::poll(fds, 2, timeout_ms);
			if (ready < 0 && errno != EINTR) return read_failed;
			if (ready < 0) continue;
			// A handler can run after a poll that saw the descriptor ready.
			if (prompt_cancelled()) return read_cancelled;
			if (prompt_resumed) return read_restart;
			if (ready == 0) return read_none;
			if (!fds[1].revents) {
				// Bytes from before a hangup are still read.
				hung_up = (fds[0].revents
					& (POLLHUP | POLLERR | POLLNVAL)) != 0;
				return hung_up && !(fds[0].revents & events)
					? read_failed : read_got;
			}
			char drop[16];
			while (::read(prompt_wake_read, drop, sizeof(drop)) > 0) {}
		}
	}
	// Shows no prompt after a signal: the next read_byte handles it.
	void show_prompt(std::string_view prompt) {
		// With a closed stderr, a descriptor of the read can have its number.
		for (int own : { prompt_wake_read, prompt_wake_write.load(), fd })
			if (own == STDERR_FILENO) return;
		const int n = wait_for(STDERR_FILENO, POLLOUT);
		if (n != read_cancelled && n != read_restart) show(prompt);
	}
	// Reads past the stdio buffer, so no copy of the secret stays there.
	int read_byte(char& c, int timeout_ms = -1) {
		for (;;) {
			const int ready = wait_for(fd, POLLIN, timeout_ms);
			if (ready != read_got) return ready;
			// After a resume in the background, the stdin terminal gives
			// EIO and the restart checks the foreground. stdin_terminal is
			// set once from open_terminal(), so another terminal keeps SIGTTIN.
			sigset_t ttin, old{};
			sigemptyset(&ttin);
			sigaddset(&ttin, SIGTTIN);
			if (stdin_terminal) ::pthread_sigmask(SIG_BLOCK, &ttin, &old);
			const ssize_t n = ::read(fd, &c, 1);
			const int error = errno;
			if (stdin_terminal) ::pthread_sigmask(SIG_SETMASK, &old, nullptr);
			if (n < 0 && error == EIO && stdin_terminal && !in_foreground())
				return read_restart;
			if (n < 0 && error != EINTR && error != EAGAIN)
				return read_failed;
			if (n < 0) continue;
			// The line came with the echo on, so the screen shows it.
			if (prompt_resumed || echo_shown()) return read_restart;
			if (n == 1) return read_got;
			// A terminal that went away leaves a part of the line. Its
			// device can still pass isatty, so the hangup decides first.
			return !hung_up && ::isatty(fd) ? read_end : read_failed;
		}
	}
	termios quiet{}, after{};
	// The descriptor of the poll and the read.
	int fd = STDIN_FILENO;
	// fd is the terminal of stdin, so a background read can restart.
	bool stdin_terminal = false;
	bool ok = false;
	bool have_mode = false;
private:
	// The terminal can have a mode of the read.
	bool changed = false;
	// The last wait saw a hangup or an error of its descriptor.
	bool hung_up = false;
	// The count of the handlers that are set.
	size_t set = 0;
};

// True when a failed read with @p error can go on at the same byte. Else
// the rest of a line would pass as a full secret.
inline bool read_again(int error, int fd) {
	if (error == EINTR) return true;
	if (error != EAGAIN) return false;
	pollfd p{ fd, POLLIN, 0 };
	return ::poll(&p, 1, -1) >= 0 || errno == EINTR;
}

// A pipe is read through stdio, so the order with earlier reads stays.
inline int read_pipe_byte(char& c) {
	for (;;) {
		errno = 0;
		wiped<int> ch;
		ch.v = std::fgetc(stdin);
		if (ch.v != EOF) {
			c = static_cast<char>(ch.v);
			return read_got;
		}
		if (!std::ferror(stdin)) return read_end;
		if (!read_again(errno, STDIN_FILENO)) return read_failed;
		std::clearerr(stdin);
	}
}
#endif

} // namespace secret_prompt_detail

inline diagnostics::result<secret_bytes> read_secret(std::string_view prompt,
	size_t max_size)
{
	using namespace secret_prompt_detail;
	using messages = parser_strings::messages;
	diagnostics::result<secret_bytes> r;
	const auto refused = [&r](std::string_view message) {
		r.error(diagnostics::code::io_error, message);
	};
	// The output of the program comes before the prompt. Its flush can
	// block, so it comes before the handlers too.
	if (std::ostream* tied = std::cerr.tie()) tied->flush();
	bool terminal = false;
	// A line of this size is refused, because the terminal can cut it.
	size_t cut_at = std::numeric_limits<size_t>::max();
	// The handlers come before the echo change, so a caught signal or an
	// event gives the echo back. The prompt comes after the echo change.
#ifdef _WIN32
	std::optional<echo_guard> guard;
	std::optional<binary_stdin> binary;
	const HANDLE handle = stdin_handle();
	DWORD mode = 0;
	terminal = handle != INVALID_HANDLE_VALUE
		&& GetConsoleMode(handle, &mode);
	if (terminal) {
		cut_at = terminal_line_limit;
		guard.emplace(handle, mode);
	} else if (binary.emplace(); !binary->ok()) {
		refused(messages::secret_read_failed);
		return r;
	}
	constexpr auto echo_message = messages::secret_console_echo;
#else
	std::optional<terminal_prompt> guard;
	errno = 0;
	terminal = isatty(STDIN_FILENO);
	// A terminal that went away, or a closed stdin. Its end of the input
	// must not pass as an empty secret.
	if (!terminal && (errno == EIO || errno == ENXIO || errno == EBADF)) {
		refused(messages::secret_read_failed);
		return r;
	}
	if (terminal) guard.emplace();
	constexpr auto echo_message = messages::secret_terminal_echo;
#endif
	const auto give_back = [&] {
		if (guard && !guard->give_back())
			r.warning(messages::secret_echo_stays);
	};
	if (guard && !guard->ok) {
		guard.reset();
		refused(messages::secret_signals_unwatched);
		return r;
	}
	if (guard) {
		const int n = guard->take_echo_off();
		std::string_view message = n == read_cancelled
			? messages::answer_cancelled : echo_message;
#ifndef _WIN32
		if (n == read_failed && !guard->have_mode)
			message = messages::secret_terminal_mode;
		if (guard->after.c_lflag & ICANON) cut_at = terminal_line_limit();
#endif
		if (n != read_got) {
			give_back();
			refused(message);
			return r;
		}
	}
#ifdef __EMSCRIPTEN__
	if (terminal && echo_is_on()) r.warning(messages::secret_echo_on);
#endif
	const auto ask = [&] {
#ifndef _WIN32
		if (guard) return guard->show_prompt(prompt);
#endif
		show(prompt);
	};
	ask();
	const size_t limit = std::min(max_size, cut_at - 1);
	secret_line line(limit);
	size_t line_size = 0;
#ifdef _WIN32
	wiped<wchar_t> pending;
#endif
	// The rest of a read that gives no value must not reach the next read.
	const auto drop_rest = [&] {
		if (guard && !guard->drop_typed())
			r.warning(messages::secret_rest_stays);
	};
	// The write of the line end can block, so the program gets its signals
	// before it.
	const auto end_line = [&] {
		give_back();
		guard.reset();
		show("\n");
	};
	int n = read_got;
	for (;;) {
		wiped<char32_t> cp;
		wiped<char> c;
#ifdef _WIN32
		// The console gives UTF-16, so the secret is UTF-8 as on POSIX.
		if (terminal) {
			n = read_console_char(handle, pending.v, cp.v);
			c.v = cp.v < 0x80 ? static_cast<char>(cp.v) : '\0';
			// The CR of the console is the line end.
			if (c.v != '\r') line_size += cp.v > 0xFFFF ? 2 : 1;
		} else n = read_pipe_byte(c.v), ++line_size;
#else
		n = terminal ? guard->read_byte(c.v) : read_pipe_byte(c.v);
		++line_size;
		if (n == read_restart) {
			n = guard->ask_again();
			if (n == read_got) {
				line = secret_line(limit), line_size = 0;
				ask();
				continue;
			}
		}
#endif
		if (n != read_got || c.v == '\n') break;
		if (line_size >= cut_at) line.refuse();
		if (cp.v >= 0x80) {
			wiped<utf8char[4]> buf;
			const size_t k = emit_codepoint(cp.v, buf.v);
			for (size_t i = 0; i != k; ++i)
				line.add(reinterpret_cast<const char&>(buf.v[i]));
		} else line.add(c.v);
	}
	// The program gets its signals in end_line, so the part is wiped first.
	if (n < 0) line.refuse();
	if (n == read_end || line.refused()) drop_rest();
	end_line();
	if (n < 0) {
		refused(n == read_cancelled ? messages::answer_cancelled
			: messages::secret_read_failed);
		return r;
	}
	// Each return names r, so r is the returned object and no move of its
	// optional value happens, which g++ reads as maybe uninitialized.
	line.finish(r);
	return r;
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__SECRET_PROMPT_TMPL_H__
