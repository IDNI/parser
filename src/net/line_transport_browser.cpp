// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "line_transport.h"

#include <emscripten.h>

#include <string>
#include <utility>

#include "parser_strings.h"

namespace idni {
namespace {

EM_JS(void, browser_ws_setup, (), {
	if (Module['tau_line_websockets']) return;
	const api = Module['tau_line_websockets'] = {
		handles: new Map(), next_handle: 1,
		deadline: seconds => seconds ? performance.now() + (seconds >>> 0) * 1000 : Infinity,
		clear_buffers(s) {
			s.queue.length = 0;
			s.bytes = 0;
			s.current = null;
		},
		wake(s) {
			for (const finish of Array.from(s.waiters)) finish();
		},
		wait(s, milliseconds) {
			return new Promise(resolve => {
				let timer_id = null;
				const finish = () => {
					s.waiters.delete(finish);
					if (timer_id !== null) {
						clearTimeout(timer_id);
						s.timer_ids.delete(timer_id);
					}
					resolve();
				};
				s.waiters.add(finish);
				if (milliseconds !== Infinity) {
					// Browser timer delays must fit a signed 32-bit integer.
					timer_id = setTimeout(finish, Math.min(Math.max(0, milliseconds), 2147483647));
					s.timer_ids.add(timer_id);
				}
			});
		},
		close_socket(s) {
			if (!s.socket) return;
			try {
				if (s.socket.readyState < 2) s.socket.close(1000);
				if (s.socket.readyState === 3) s.closed = true;
			} catch (_) { s.closed = true; }
		},
		stop(s, status, discard) {
			if (s.terminal !== 4) s.terminal = status;
			if (discard) api.clear_buffers(s);
			api.wake(s);
			api.close_socket(s);
		},
		check_limits(s) {
			if ((s.max_messages && s.queue.length > s.max_messages) ||
				(s.max_bytes && s.bytes > s.max_bytes) ||
				(s.max_line && s.queue.some(bytes => bytes.length > s.max_line)))
				api.stop(s, 4, true);
		},
		release(s) {
			if (!s || !s.active) return;
			s.active = false;
			s.terminal = 2;
			api.clear_buffers(s);
			api.wake(s);
			for (const [name, listener] of Object.entries(s.listeners)) {
				try { s.socket.removeEventListener(name, listener); } catch (_) {}
			}
			s.listeners = {};
			api.close_socket(s);
			api.handles.delete(s.handle);
		}
	};
});

EM_ASYNC_JS(int, browser_ws_open, (const char* url, size_t timeout_seconds,
	size_t max_line, size_t max_messages, size_t max_bytes), {
	const api = Module['tau_line_websockets'];
	const s = {
		handle: api.next_handle++, socket: null, active: true, opened: false,
		closed: false, closing: false, terminal: 0, queue: [], bytes: 0,
		current: null, waiters: new Set(), timer_ids: new Set(), listeners: {},
		max_line: max_line >>> 0, max_messages: max_messages >>> 0,
		max_bytes: max_bytes >>> 0
	};
	api.handles.set(s.handle, s);
	const deadline = api.deadline(timeout_seconds);
	try {
		s.socket = new WebSocket(UTF8ToString(url));
		s.socket.binaryType = 'arraybuffer';
		s.listeners = {
			open: () => {
				if (!s.active || s.terminal || s.closing) return;
				s.opened = true;
				api.wake(s);
			},
			message: event => {
				if (!s.active || s.terminal || s.closing) return;
				try {
					const data = event.data;
					const text = typeof data === 'string';
					let size = 0;
					if (text) {
						for (const character of data) {
							const point = character.codePointAt(0);
							size += point < 128 ? 1 : point < 2048 ? 2 : point < 65536 ? 3 : 4;
						}
					} else if (data instanceof ArrayBuffer) size = data.byteLength;
					else { api.stop(s, 2, true); return; }
					if ((s.max_line && size > s.max_line) ||
						(s.max_messages && s.queue.length + 1 > s.max_messages) ||
						(s.max_bytes && s.bytes + size > s.max_bytes)) {
						api.stop(s, 4, true);
						return;
					}
					const bytes = text ? new TextEncoder().encode(data) : new Uint8Array(data);
					s.queue.push(bytes);
					s.bytes += size;
					api.wake(s);
				} catch (_) { api.stop(s, 2, true); }
			},
			error: () => { if (s.active) api.stop(s, 2, false); },
			close: () => {
				if (!s.active) return;
				s.closed = true;
				// A complete reply must survive a later close event.
				if (!s.terminal) s.terminal = 2;
				api.wake(s);
			}
		};
		for (const [name, listener] of Object.entries(s.listeners))
			s.socket.addEventListener(name, listener);
		while (s.active && !s.opened && !s.terminal) {
			const remaining = deadline - performance.now();
			if (remaining <= 0) break;
			await api.wait(s, remaining);
		}
		if (s.active && s.opened) return s.handle;
	} catch (_) {}
	api.release(s);
	return 0;
});

EM_ASYNC_JS(int, browser_ws_send, (int handle, const char* data, size_t size,
	size_t timeout_seconds), {
	const api = Module['tau_line_websockets'];
	const s = api.handles.get(handle);
	if (!s || !s.active || s.terminal || s.closing) return 0;
	const deadline = api.deadline(timeout_seconds);
	try {
		if (s.socket.readyState !== 1) { api.stop(s, 2, true); return 0; }
		// The borrowed heap view must not survive an await.
		{
			const view = HEAPU8.subarray(data >>> 0, (data >>> 0) + (size >>> 0));
			// TextDecoder refuses a view of a shared heap (threads).
			const shared = typeof SharedArrayBuffer !== 'undefined' &&
				view.buffer instanceof SharedArrayBuffer;
			const bytes = shared ? view.slice() : view;
			const text = new TextDecoder('utf-8', {ignoreBOM: true, fatal: true}).decode(bytes);
			s.socket.send(text);
		}
		while (s.active && !s.terminal && !s.closing && s.socket.readyState === 1) {
			if (s.socket.bufferedAmount === 0) return 1;
			const remaining = deadline - performance.now();
			if (remaining <= 0) break;
			await api.wait(s, Math.min(4, remaining));
		}
	} catch (_) {}
	api.stop(s, 2, true);
	return 0;
});

// The read compares with performance.now(). emscripten_get_now() has another
// origin in a build with pthreads, so the deadline comes from here.
EM_JS(double, browser_ws_deadline, (size_t timeout_seconds), {
	return Module['tau_line_websockets'].deadline(timeout_seconds);
});

// deadline is a time of browser_ws_deadline. A tick above 0 gives 5 when it
// passes with no message, so the caller can ask its stop function.
EM_ASYNC_JS(int, browser_ws_read, (int handle, double deadline,
	double tick_milliseconds), {
	const api = Module['tau_line_websockets'];
	const s = api.handles.get(handle);
	if (!s) return 2;
	const tick_end = tick_milliseconds > 0
		? performance.now() + tick_milliseconds : Infinity;
	while (s.active) {
		if (s.queue.length) {
			s.current = s.queue.shift();
			s.bytes -= s.current.length;
			return 1;
		}
		if (s.terminal) {
			const status = s.terminal;
			s.terminal = 2;
			return status;
		}
		const now = performance.now();
		if (deadline - now <= 0) api.stop(s, 3, true);
		else if (tick_end - now <= 0) return 5;
		else await api.wait(s, Math.min(deadline, tick_end) - now);
	}
	return 2;
});

EM_JS(size_t, browser_ws_size, (int handle), {
	const s = Module['tau_line_websockets'].handles.get(handle);
	return s && s.current ? s.current.length : 0;
});

EM_JS(void, browser_ws_take, (int handle, char* data, size_t size), {
	const s = Module['tau_line_websockets'].handles.get(handle);
	if (!s || !s.current) return;
	HEAPU8.set(s.current.subarray(0, size >>> 0), data >>> 0);
	s.current = null;
});

EM_JS(void, browser_ws_set_limits, (int handle, size_t max_line,
	size_t max_messages, size_t max_bytes), {
	const api = Module['tau_line_websockets'];
	const s = api.handles.get(handle);
	if (!s) return;
	s.max_line = max_line >>> 0;
	s.max_messages = max_messages >>> 0;
	s.max_bytes = max_bytes >>> 0;
	api.check_limits(s);
});

EM_ASYNC_JS(void, browser_ws_close, (int handle, size_t timeout_seconds), {
	const api = Module['tau_line_websockets'];
	const s = api.handles.get(handle);
	if (!s) return;
	s.closing = true;
	api.stop(s, 2, true);
	const deadline = api.deadline(timeout_seconds);
	while (s.active && !s.closed) {
		const remaining = deadline - performance.now();
		if (remaining <= 0) break;
		await api.wait(s, remaining);
	}
	api.release(s);
});

EM_JS(void, browser_ws_release, (int handle), {
	const api = Module['tau_line_websockets'];
	if (api) api.release(api.handles.get(handle));
});

EM_JS(int, browser_ws_peer_closed, (int handle), {
	const api = Module['tau_line_websockets'];
	const s = api.handles.get(handle);
	if (!s || !s.active) return 1;
	if (s.queue.length || s.current) return 0;
	if (s.closed || s.terminal === 2) return 1;
	if (s.socket && s.socket.readyState === 3) return 1;
	return 0;
});

struct browser_websocket_transport final : line_transport {
	browser_websocket_transport(int handle, const line_limits& limits)
		: handle_(handle), limits_(limits) {}
	~browser_websocket_transport() override { browser_ws_release(handle_); }

	bool write_line(std::string_view line) override {
		return browser_ws_send(handle_, line.data(), line.size(),
			limits_.timeout_seconds) == 1;
	}
	bool peer_closed() override {
		return browser_ws_peer_closed(handle_) == 1;
	}
	read_status read_line(std::string& line) override {
		line.clear();
		const double deadline = browser_ws_deadline(limits_.timeout_seconds);
		// a set_limits inside the function does not replace the one that runs
		const std::function<bool()> stop = limits_.stop;
		const double tick = stop
			? static_cast<double>(line_stop_tick.count()) : 0.0;
		for (;;) {
			switch (browser_ws_read(handle_, deadline, tick)) {
			case 1:
				line.resize(browser_ws_size(handle_));
				browser_ws_take(handle_, line.data(), line.size());
				if (!line.empty() && line.back() == '\r') line.pop_back();
				return read_status::ok;
			case 2: return read_status::closed;
			case 3: return read_status::timeout;
			case 4: return read_status::too_long;
			case 5:
				if (!asks_stop(stop)) continue;
				return read_status::stopped;
			default: return read_status::closed;
			}
		}
	}
	void close() override {
		if (const int handle = std::exchange(handle_, 0))
			browser_ws_close(handle, limits_.close_timeout_seconds);
	}
	void set_limits(const line_limits& limits) override {
		limits_ = limits;
		browser_ws_set_limits(handle_, limits.max_line,
			limits.max_buffered_messages, limits.max_buffered_bytes);
	}

private:
	// A stop or a throw of the stop function releases the socket with no
	// wait for the close event.
	bool asks_stop(const std::function<bool()>& stop) {
		bool stopped = false;
		try {
			stopped = stop();
		} catch (...) {
			browser_ws_release(std::exchange(handle_, 0));
			throw;
		}
		if (stopped) browser_ws_release(std::exchange(handle_, 0));
		return stopped;
	}

	int handle_;
	line_limits limits_;
};

} // namespace

diagnostics::result<std::unique_ptr<line_transport>> line_connect(
	const connect_target& target, const line_limits& limits)
{
	diagnostics::result<std::unique_ptr<line_transport>> res;
	if (target.secure && target.kind != line_transport_kind::websocket) {
		res.error(diagnostics::code::invalid_argument,
			parser_strings::messages::net_bad_address);
		return res;
	}
	if (target.kind == line_transport_kind::websocket) {
		if (target.host.empty()) {
			res.error(diagnostics::code::invalid_argument,
				parser_strings::messages::net_bad_address);
			return res;
		}
		std::string host = target.host.find(':') == std::string::npos
			? target.host : "[" + target.host + "]";
		const std::string url = std::string(target.secure ? "wss://" : "ws://")
			+ host + ":" + std::to_string(target.port) + target.ws_path;
		browser_ws_setup();
		const int handle = browser_ws_open(url.c_str(),
			limits.connect_timeout_seconds, limits.max_line,
			limits.max_buffered_messages, limits.max_buffered_bytes);
		if (!handle) {
			res.error(diagnostics::code::io_error,
				parser_strings::messages::connect_server_failed,
				{ { parser_strings::label::value,
					host + ":" + std::to_string(target.port) } });
			return res;
		}
		return res.with_value(std::make_unique<browser_websocket_transport>(
			handle, limits));
	}
	res.error(diagnostics::code::unsupported_operation,
		parser_strings::messages::net_transport_not_built,
		{ { parser_strings::label::value,
			std::string(kind_name(target.kind)) } });
	return res;
}

} // namespace idni
