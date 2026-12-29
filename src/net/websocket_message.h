// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__WEBSOCKET_MESSAGE_H__
#define __IDNI__PARSER__NET__WEBSOCKET_MESSAGE_H__

#include <memory>
#include <optional>
#include <utility>

#include <boost/asio/bind_immediate_executor.hpp>
#include <boost/asio/post.hpp>
#include <boost/beast/core/error.hpp>
#include <boost/beast/websocket/stream.hpp>

namespace idni {

namespace websocket_message_detail {

/// The most reads of a message in one handler run. The time limits and the
/// stop function of a reader get their turn between two handler runs.
inline constexpr int frames_in_a_run = 64;

/// The most completions that run inside each other. Beast reads empty frames
/// in one operation, so their count alone must not grow the stack.
inline constexpr int nested_completions = 16;

/// Runs a completion of @p Read in place up to nested_completions, then
/// posts it. Beast copies it many times for each frame, so it owns nothing.
template <typename Read>
struct nested_executor {
	Read* read;

	template <typename F>
	void execute(F f) const {
		if (read->depth >= nested_completions) {
			boost::asio::post(read->ws.get_executor(), std::move(f));
			return;
		}
		// The call can end the read and drop its last other owner.
		const auto keep = read->shared_from_this();
		++keep->depth;
		std::move(f)();
		--keep->depth;
	}
	bool operator==(const nested_executor&) const noexcept = default;
};

template <typename Ws, typename Buffer, typename Handler>
struct message_read
	: std::enable_shared_from_this<message_read<Ws, Buffer, Handler>>
{
	using error_code = boost::beast::error_code;
	using self_ptr = std::shared_ptr<message_read>;

	Ws& ws;
	Buffer& buf;
	Handler handler;
	int depth = 0;
	bool starting = false;
	// the result of a frame that was ready at the start of its read
	std::optional<error_code> ready;

	message_read(Ws& w, Buffer& b, Handler h)
		: ws(w), buf(b), handler(std::move(h)) {}

	static void run(const self_ptr& self, bool in_caller) {
		const nested_executor<message_read> in_place{ self.get() };
		for (int i = 0; i != frames_in_a_run; ++i) {
			self->ready.reset();
			self->starting = true;
			self->ws.async_read_some(self->buf, 0,
				boost::asio::bind_immediate_executor(in_place,
					[self](error_code ec, size_t) {
						if (self->starting) self->ready = ec;
						else if (self->ended(ec)) self->finish(ec);
						else run(self, false);
					}));
			self->starting = false;
			if (!self->ready) return;
			const error_code ec = *self->ready;
			if (!self->ended(ec)) continue;
			if (!in_caller) self->finish(ec);
			else boost::asio::post(self->ws.get_executor(),
				[self, ec] { self->finish(ec); });
			return;
		}
		boost::asio::post(self->ws.get_executor(),
			[self] { run(self, false); });
	}

	bool ended(const error_code& ec) const {
		return ec || ws.is_message_done();
	}

	// The handler can own the stream, so the read keeps no copy of it.
	void finish(const error_code& ec) {
		Handler h = std::move(handler);
		h(ec);
	}
};

} // namespace websocket_message_detail

/// Read one message of @p ws into @p buf, then call @p handler with its
/// error_code, never inside this call. @p ws and @p buf must live until then.
/// The header includes Boost, so it is no part of the SDK.
template <typename Ws, typename Buffer, typename Handler>
void async_read_message(Ws& ws, Buffer& buf, Handler handler) {
	using read = websocket_message_detail::message_read<Ws, Buffer, Handler>;
	read::run(std::make_shared<read>(ws, buf, std::move(handler)), true);
}

} // namespace idni

#endif // __IDNI__PARSER__NET__WEBSOCKET_MESSAGE_H__
