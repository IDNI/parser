// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__NET__LINE_TEST_PEER_H__
#define __IDNI__PARSER__TESTS__NET__LINE_TEST_PEER_H__

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <future>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#ifndef _WIN32
#include <sys/socket.h>
#include <unistd.h>
#endif

// The dep script ships headers only, so Boost.System must stay header-only.
#ifndef BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_ERROR_CODE_HEADER_ONLY
#endif
#ifndef BOOST_SYSTEM_HEADER_ONLY
#define BOOST_SYSTEM_HEADER_ONLY
#endif

#include <boost/asio.hpp>

namespace line_test {

// One accepted connection, served on a thread of its own. The accept and
// the serve end at the time limit, so a client that never connects or never
// sends fails the test and does not hang it.
template <typename Acceptor>
struct one_peer {
	using socket_type = typename Acceptor::protocol_type::socket;
	using clock = std::chrono::steady_clock;
	using error_code = boost::system::error_code;

	boost::asio::io_context io;
	Acceptor acceptor;
	// The peer owns the accepted socket, so a stream on it takes a reference.
	socket_type sock{ io };
	std::thread thread;
	std::chrono::milliseconds limit{ 10000 };
	// Read these only after wait().
	bool expired = false;
	bool no_cut_fd = false;

	template <typename Endpoint>
	explicit one_peer(const Endpoint& ep) : acceptor(io, ep) {}
	one_peer(const one_peer&) = delete;
	one_peer& operator=(const one_peer&) = delete;
	~one_peer() {
		wait();
		CHECK_MESSAGE(!expired,
			std::string("the test peer reached its time limit"));
		CHECK_MESSAGE(!no_cut_fd,
			std::string("the test peer got no descriptor for its watchdog"));
	}

	template <typename Serve>
	void start(Serve serve) {
		const auto deadline = clock::now() + limit;
		watchdog = std::thread([this, deadline] { watch(deadline); });
		thread = std::thread([this, deadline, serve]() mutable {
			const bool ok = accept_until(deadline);
			// Also a failed or late accept sets it, so wait_accepted ends.
			accept_done.set_value();
			if (ok) serve(sock);
			finish();
		});
	}

	// The Asio accept on macOS fails for a local client that closed
	// already, so a client that sends and closes waits for the accept.
	bool wait_accepted() {
		return accept_done.get_future().wait_for(std::chrono::seconds(30))
			== std::future_status::ready;
	}

	void wait() {
		if (thread.joinable()) thread.join();
		if (watchdog.joinable()) watchdog.join();
	}

private:
	std::thread watchdog;
	std::promise<void> accept_done;
	std::mutex m;
	std::condition_variable cv;
	bool done = false;
	bool accepted = false;
#ifndef _WIN32
	// The serve can close sock, also through a stream, and its descriptor
	// number can then come back for another socket. The watchdog uses a copy.
	int cut_fd = -1;
#endif

	bool accept_until(clock::time_point deadline) {
		std::optional<error_code> result;
		acceptor.async_accept(sock,
			[&result](const error_code& ec) { result = ec; });
		io.run_until(deadline);
		if (!result) {
			error_code ec;
			acceptor.close(ec);
			io.restart();
			io.run();
		}
		std::lock_guard<std::mutex> lock(m);
		// A late accept gets no serve, also when the watchdog came first.
		if (clock::now() >= deadline || !result
				|| *result == boost::asio::error::operation_aborted)
			expired = true;
		accepted = !expired && result && !*result;
#ifndef _WIN32
		// The watchdog wakes the serve only through the copy.
		// With no copy, the serve does not start.
		if (accepted) cut_fd = ::dup(sock.native_handle());
		if (accepted && cut_fd < 0) {
			no_cut_fd = true;
			accepted = false;
		}
#endif
		return accepted;
	}

	void finish() {
		{
			std::lock_guard<std::mutex> lock(m);
			done = true;
			error_code ec;
			sock.close(ec);
#ifndef _WIN32
			if (cut_fd >= 0) ::close(cut_fd);
			cut_fd = -1;
#endif
		}
		cv.notify_all();
	}

	void watch(clock::time_point deadline) {
		std::unique_lock<std::mutex> lock(m);
		if (cv.wait_until(lock, deadline, [this] { return done; })) return;
		expired = true;
		if (!accepted) return;
#ifdef _WIN32
		// Windows wakes a blocked call of another thread only on a close.
		error_code ec;
		sock.shutdown(socket_type::shutdown_both, ec);
		sock.close(ec);
#else
		if (cut_fd >= 0) ::shutdown(cut_fd, SHUT_RDWR);
#endif
	}
};

// Waits for a peer of the caller also on a failed REQUIRE, so the locals
// that the serve writes end after the serve.
template <typename Peer>
struct wait_on_exit {
	Peer& peer;
	~wait_on_exit() { peer.wait(); }
};

// Calls poke until @p t sets done, then joins @p t. A thread that misses
// the limit uses the locals of the test, so no join and no detach is safe:
// the test reports the miss and ends the process.
template <typename Poke>
void join_within(std::thread& t, const std::atomic<bool>& done, Poke poke,
	std::chrono::milliseconds limit = std::chrono::seconds(30))
{
	if (!t.joinable()) return;
	const auto deadline = std::chrono::steady_clock::now() + limit;
	while (!done) {
		if (std::chrono::steady_clock::now() >= deadline) {
			FAIL_CHECK("a test thread did not end in its time limit");
			std::abort();
		}
		poke();
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	t.join();
}

} // namespace line_test

#endif // __IDNI__PARSER__TESTS__NET__LINE_TEST_PEER_H__
