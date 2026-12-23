// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <iostream>
#include <sstream>
#ifndef _WIN32
#	include <unistd.h>
#	include <stdio.h>
#	include <termios.h>
#	include <sys/ioctl.h>
#	ifdef __EMSCRIPTEN__
#		include <emscripten/em_asm.h>
#	endif
#else
#	include <algorithm>
#	include <io.h>
#	include <map>
#	include <deque>
#	include <vector>
// a full windows.h brings the winsock.h that conflicts with Boost.Asio
#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#endif

#include "term.h"

namespace idni::term {

inline bool opened = false;

#ifndef _WIN32
inline struct termios orig_attrs, raw_attrs;
#else
inline DWORD orig_in_mode = 0,  raw_in_mode = 0;
inline DWORD orig_out_mode = 0, raw_out_mode = 0;
inline HANDLE hIn = INVALID_HANDLE_VALUE;
inline HANDLE hOut = INVALID_HANDLE_VALUE;
inline bool init() {
	if (hIn == INVALID_HANDLE_VALUE)  hIn  = GetStdHandle(STD_INPUT_HANDLE);
	if (hOut == INVALID_HANDLE_VALUE) hOut = GetStdHandle(STD_OUTPUT_HANDLE);
	if (hIn == INVALID_HANDLE_VALUE || hOut == INVALID_HANDLE_VALUE) {
		std::cerr << "Error getting standard handles\n";
		return false;
	}
	return true;
}
#endif

inline bool open() {
	if (opened)    return true;
	if (!is_tty(stdin)) return false;
#ifndef _WIN32
	tcgetattr(STDIN_FILENO, &orig_attrs);
	raw_attrs = orig_attrs;
	raw_attrs.c_lflag &= ~static_cast<tcflag_t>(ECHO | ICANON | ISIG);
	// CR and LF stay two keys, so a CR LF is known as one line end
	raw_attrs.c_iflag &= ~static_cast<tcflag_t>(
		IXON | ICRNL | IGNCR | INLCR);
	raw_attrs.c_cc[VMIN] = 0;
	raw_attrs.c_cc[VTIME] = 1;
	tcsetattr(STDIN_FILENO, TCSANOW, &raw_attrs);
#else
	if (!init()) return false;
	// Get original console input mode
	if (!GetConsoleMode(hIn, &orig_in_mode)) {
		std::cerr << "Error getting console input mode\n";
		return false;
	}
	// Disable echo input, line input, and enable window/mouse input. A key
	// then comes as one event, not as the bytes of a sequence.
	raw_in_mode = orig_in_mode;
	raw_in_mode &= ~static_cast<DWORD>(ENABLE_ECHO_INPUT
		| ENABLE_LINE_INPUT | ENABLE_VIRTUAL_TERMINAL_INPUT);
	raw_in_mode |= ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT;

	if (!SetConsoleMode(hIn, raw_in_mode)) {
		std::cerr << "Error setting console input mode\n";
		return false;
	}
	// Get original console output mode
	if (!GetConsoleMode(hOut, &orig_out_mode)) {
		std::cerr << "Error getting console output mode\n";
		SetConsoleMode(hIn, orig_in_mode);
		return false;
	}
	// Enable virtual terminal processing to support ANSI escape codes
	raw_out_mode = orig_out_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
	if (!SetConsoleMode(hOut, raw_out_mode)) {
		std::cerr << "Error setting console output mode\n";
		SetConsoleMode(hIn, orig_in_mode);
		return false;
	}
#endif

	return opened = true;
}

inline void close() {
	if (!opened) return;

#ifndef _WIN32
	tcsetattr(STDIN_FILENO, TCSANOW, &orig_attrs);
#else
	SetConsoleMode(hIn,  orig_in_mode);
	SetConsoleMode(hOut, orig_out_mode);
#endif

	opened = false;
}

inline void enable_getline_mode() {
	if (!opened || !open()) return;
#ifndef _WIN32
	termios attrs;
	tcgetattr(STDIN_FILENO, &attrs);
	attrs.c_lflag |= ICANON;
	attrs.c_lflag |= ECHO;
	// a line of the terminal ends with an LF
	attrs.c_iflag |= orig_attrs.c_iflag & (ICRNL | IGNCR | INLCR);
	tcsetattr(STDIN_FILENO, TCSANOW, &attrs);
#else
	DWORD in_mode;
	GetConsoleMode(hIn, &in_mode);
	in_mode |= ENABLE_LINE_INPUT;
	in_mode |= ENABLE_ECHO_INPUT;
	SetConsoleMode(hIn, in_mode);
#endif
}

inline void disable_getline_mode() {
	if (!opened) return;
#ifndef _WIN32
	tcsetattr(STDIN_FILENO, TCSANOW, &raw_attrs);
#else
	SetConsoleMode(hIn, raw_in_mode);
#endif
}

inline void clear() { [[maybe_unused]] int result = std::system(
#ifndef _WIN32
	"clear"
#else
	"cls"
#endif
); }

#ifdef _WIN32
inline std::deque<char> input_buffer;
inline HANDLE input_buffer_handle = INVALID_HANDLE_VALUE;
// A byte can be a part of a secret, so it is wiped when it leaves.
inline char pop_input() {
	const char c = input_buffer.front();
	::SecureZeroMemory(&input_buffer.front(), 1);
	input_buffer.pop_front();
	return c;
}
// Adds a UTF-16 unit, with the half before it when @p high is not 0. Half
// of a pair gives U+FFFD.
inline void push_input(wchar_t high, wchar_t w, WORD count) {
	const wchar_t units[2] = { high, w };
	char utf8[4];
	const int n = WideCharToMultiByte(CP_UTF8, 0, high ? units : units + 1,
		high ? 2 : 1, utf8, 4, NULL, NULL);
	for (; count != 0; --count)
		input_buffer.insert(input_buffer.end(), utf8,
			utf8 + std::max(n, 0));
	::SecureZeroMemory(utf8, sizeof(utf8));
}
inline std::vector<char> translate_virtual_key(WORD vk, DWORD controlState) {
	static std::map<WORD, std::vector<char>> vk_map = {
		{ VK_HOME,       { 27, 91, 72 } },
		{ VK_END,        { 27, 91, 70 } },
		{ VK_BACK,       { 8 } },
		{ VK_RETURN,     { 10 } },
		{ VK_DELETE,     { 27, 91, 51, 126 } },
		{ VK_UP,         { 27, 91, 65 } },
		{ VK_DOWN,       { 27, 91, 66 } },
		{ VK_RIGHT,      { 27, 91, 67 } },
		{ VK_LEFT,       { 27, 91, 68 } }
	};
	static std::map<WORD, std::vector<char>> ctrl_vk_map = {
		{ VK_UP,         { 27, 91, 49, 59, 53, 65 } },
		{ VK_DOWN,       { 27, 91, 49, 59, 53, 66 } },
		{ VK_RIGHT,      { 27, 91, 49, 59, 53, 67 } },
		{ VK_LEFT,       { 27, 91, 49, 59, 53, 68 } }
	};
	if ((controlState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0) {
		if (auto it = ctrl_vk_map.find(vk); it != ctrl_vk_map.end())
			return it->second;
	} else if (auto it = vk_map.find(vk); it != vk_map.end())
		return it->second;
	return {};
}
#endif

inline std::ptrdiff_t in(char& c) {
#ifndef _WIN32
	const std::ptrdiff_t n = read(STDIN_FILENO, &c, 1);
	if (n == -1) return -1;
	return n;
#else
	// A redirect of stdin gives fd 0 a new handle, so read the current one.
	const intptr_t os_handle = _get_osfhandle(_fileno(stdin));
	if (os_handle == -1) return -1;
	const HANDLE input = reinterpret_cast<HANDLE>(os_handle);
	if (input != input_buffer_handle) {
		while (!input_buffer.empty()) pop_input();
		input_buffer_handle = input;
	}
	if (!input_buffer.empty()) {
		c = pop_input();
		return 1;
	}
	if (!init()) return -1;
	DWORD read;
	if (is_tty(stdin)) {
		// a key above U+FFFF comes as two events, one for each surrogate
		wchar_t high = 0;
		while (true) {
			INPUT_RECORD record;
			if (!ReadConsoleInputW(input, &record, 1, &read) || read == 0)
				return -1;
			if (record.EventType != KEY_EVENT) continue;
			const KEY_EVENT_RECORD& key = record.Event.KeyEvent;
			// the keys are UTF-8 with each console code page
			const wchar_t w = key.uChar.UnicodeChar;
			// a character of Alt and the number pad comes when Alt goes up
			if (!key.bKeyDown && (key.wVirtualKeyCode != VK_MENU || !w))
				continue;
			const WORD count = std::max<WORD>(key.wRepeatCount, 1);
			// Special key without an ASCII representation
			std::vector<char> seq;
			if (!w) seq = translate_virtual_key(key.wVirtualKeyCode,
				key.dwControlKeyState);
			if (!w && seq.empty()) continue;
			const bool pair = high && w >= 0xDC00 && w <= 0xDFFF;
			if (high && !pair) push_input(0, high, 1);
			if (!pair) high = 0;
			if (w >= 0xD800 && w <= 0xDBFF) { high = w; continue; }
			if (w) push_input(high, w, count);
			else for (WORD i = 0; i != count; ++i)
				input_buffer.insert(input_buffer.end(),
					seq.begin(), seq.end());
			high = 0;
			if (input_buffer.empty()) continue;
			c = pop_input();
			return 1;
		}
	} else { // pipe or file input
		char buffer[1024];
		// the end of a pipe is ERROR_BROKEN_PIPE
		if (!ReadFile(input, buffer, sizeof(buffer) - 1, &read, NULL))
			return GetLastError() == ERROR_BROKEN_PIPE ? 0 : -1;
		if (read == 0) return 0;
		input_buffer.insert(input_buffer.end(), buffer, buffer + read);
		::SecureZeroMemory(buffer, read);
		c = pop_input();
		return 1;
	}
#endif
}

inline std::ptrdiff_t in(char* s, size_t l) {
#ifndef _WIN32
	const std::ptrdiff_t n = read(STDIN_FILENO, s, l);
	if (n == -1) return -1;
	return n;
#else
	size_t count = 0;
	while (count < l) {
		char c;
		if (in(c) != 1) break;
		s[count++] = c;
	}
	return static_cast<int>(count);
#endif
}

inline void out(const char* data, size_t size) {
	// TODO (HIGH) handle write errors
	if (size == 0) return;
	// the text that an evaluator writes to std::cout comes before this text
	std::cout.flush();
#ifndef _WIN32
	const ssize_t written = write(STDOUT_FILENO, data, size);
	if (written < 0 || static_cast<size_t>(written) != size)
#else
	DWORD written;
	if (!init()) return;
	if (!WriteFile(hOut, data, static_cast<DWORD>(size), &written, NULL)
		|| written != size)
#endif
		std::cerr << "write error\n";
}

inline void out(const std::string& str) {
	out(str.c_str(), str.size());
}

inline void clear_line() {
	TDBG(std::cerr << " <CLEAR LINE>";)
	out("\r\033[K", 4);
}

// Direction moves one axis: A/B up/down, C/D right/left. The count is a
// magnitude, so the caller names the direction instead of the sign.
inline void cursor_move(size_t n, char dir) {
	if (n == 0) return;
	std::stringstream ss;
	ss << "\033[" << n << dir;
	out(ss.str().c_str(), ss.str().size());
}

inline void cursor_up(size_t n) {
	TDBG(std::cerr << " <UP: " << n << ">";)
	cursor_move(n, 'A');
}

inline void cursor_down(size_t n) { cursor_move(n, 'B'); }

inline void cursor_right(size_t n) {
	TDBG(std::cerr << " <RIGHT: " << n << ">";)
	cursor_move(n, 'C');
}

inline void cursor_left(size_t n) { cursor_move(n, 'D'); }

inline std::pair<unsigned short, unsigned short> get_termsize() {
#ifndef _WIN32
	struct winsize w;
	ioctl(STDOUT_FILENO, TIOCGWINSZ, &w);
	return { w.ws_row, w.ws_col };
#else
	CONSOLE_SCREEN_BUFFER_INFO csbi;
	if (!init()) return { 0, 0 };
	if (!GetConsoleScreenBufferInfo(hOut, &csbi)) return { 0, 0 };
	auto rows = static_cast<unsigned short>(
		csbi.srWindow.Bottom - csbi.srWindow.Top + 1);
	auto cols = static_cast<unsigned short>(
		csbi.srWindow.Right - csbi.srWindow.Left + 1);
	return { rows, cols };
#endif
}

inline bool is_tty(std::FILE* f) {
#ifdef _WIN32
	return _isatty(_fileno(f)) != 0;
#elif defined(__EMSCRIPTEN__)
	// The Emscripten file system shows each standard stream as a terminal,
	// also in a pipe. Under node, node knows the real stream.
	const int fd = fileno(f);
	const int node_tty = fd < 0 || fd > 2 ? -1 : MAIN_THREAD_EM_ASM_INT({
		if (typeof ENVIRONMENT_IS_NODE === 'undefined'
			|| !ENVIRONMENT_IS_NODE || typeof require === 'undefined')
				return -1;
		return require('tty').isatty($0) ? 1 : 0;
	}, fd);
	return node_tty < 0 ? isatty(fd) != 0 : node_tty == 1;
#else
	return isatty(fileno(f)) != 0;
#endif
}

} // namespace idni::term
