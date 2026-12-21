// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__FD_PASSING_H__
#define __IDNI__PARSER__NET__FD_PASSING_H__

// Windows and wasm have no SCM_RIGHTS, so there the header is empty.
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)

#include <array>
#include <cstddef>
#include <span>

#include "utility/diagnostics.h"

namespace idni {

/// The most descriptors that one frame carries.
inline constexpr size_t fd_frame_max_fds = 3;

/// The descriptors of one received frame. The destructor closes each
/// descriptor that the caller did not take with release().
class received_fds {
public:
	received_fds() = default;
	received_fds(received_fds&& other) noexcept;
	received_fds& operator=(received_fds&& other) noexcept;
	received_fds(const received_fds&) = delete;
	received_fds& operator=(const received_fds&) = delete;
	~received_fds();

	[[nodiscard]] size_t size() const noexcept { return count_; }
	/// The descriptor @p i, or -1 after its release().
	[[nodiscard]] int get(size_t i) const noexcept { return fds_[i]; }
	/// Give the descriptor @p i to the caller, who closes it.
	[[nodiscard]] int release(size_t i) noexcept;
	/// Add @p fd. False when the frame is full; the call then closes @p fd.
	bool add(int fd) noexcept;
	void close_all() noexcept;

private:
	std::array<int, fd_frame_max_fds> fds_{ -1, -1, -1 };
	size_t count_ = 0;
};

/// Send @p frame with @p fds on the blocking Unix stream socket @p sock.
/// The descriptors go with the first byte, so @p frame is not empty. A
/// peer that is gone gives an error and no SIGPIPE.
diagnostics::result<void> send_fd_frame(int sock,
	std::span<const std::byte> frame, std::span<const int> fds);

/// Fill @p frame from @p sock, with at most @p max_fds descriptors that
/// have FD_CLOEXEC. Too many descriptors or an early end of input gives an
/// error and closes each received descriptor.
diagnostics::result<received_fds> receive_fd_frame(int sock,
	std::span<std::byte> frame, size_t max_fds);

} // namespace idni

#endif // !_WIN32 && !__EMSCRIPTEN__

#endif // __IDNI__PARSER__NET__FD_PASSING_H__
