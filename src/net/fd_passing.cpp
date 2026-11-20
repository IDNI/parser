// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "fd_passing.h"

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)

#include <cerrno>
#include <cstring>
#include <utility>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>

#include "parser_strings.h"

namespace idni {

namespace {

using messages = parser_strings::messages;

// One extra slot shows a sender with too many descriptors as a full array,
// not only as a cut control message.
constexpr size_t control_fds = fd_frame_max_fds + 1;

union control_buffer {
	alignas(cmsghdr) char bytes[CMSG_SPACE(sizeof(int) * control_fds)];
	cmsghdr align;
};

template <typename T>
void errno_error(diagnostics::result<T>& r, std::string_view msg, int err) {
	r.error(diagnostics::code::io_error, msg,
		{ { parser_strings::label::error_number,
			static_cast<int_t>(err) } });
}

int send_flags() noexcept {
#ifdef MSG_NOSIGNAL
	return MSG_NOSIGNAL;
#else
	return 0;
#endif
}

int receive_flags() noexcept {
#ifdef MSG_CMSG_CLOEXEC
	return MSG_CMSG_CLOEXEC;
#else
	return 0;
#endif
}

// Without MSG_CMSG_CLOEXEC a fork between the receive and this call can
// still copy the descriptor. The callers of this file are single threaded.
bool set_cloexec(int fd) noexcept {
#ifdef MSG_CMSG_CLOEXEC
	static_cast<void>(fd);
	return true;
#else
	const int flags = ::fcntl(fd, F_GETFD);
	return flags >= 0 && ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0;
#endif
}

// Take each descriptor of the control data of @p msg into @p out. False
// when the array is full or the control data is cut. Each descriptor
// that does not fit is closed.
bool take_rights(msghdr& msg, received_fds& out) noexcept {
	bool ok = (msg.msg_flags & MSG_CTRUNC) == 0;
	for (cmsghdr* c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
		if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS)
			continue;
		const size_t n = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
		const unsigned char* data = CMSG_DATA(c);
		for (size_t i = 0; i != n; ++i) {
			int fd = -1;
			std::memcpy(&fd, data + i * sizeof(int), sizeof(int));
			if (!out.add(fd)) ok = false;
		}
	}
	return ok;
}

} // namespace

received_fds::received_fds(received_fds&& other) noexcept
	: fds_(other.fds_), count_(other.count_)
{
	other.fds_.fill(-1);
	other.count_ = 0;
}

received_fds& received_fds::operator=(received_fds&& other) noexcept {
	if (this == &other) return *this;
	close_all();
	fds_ = other.fds_;
	count_ = other.count_;
	other.fds_.fill(-1);
	other.count_ = 0;
	return *this;
}

received_fds::~received_fds() { close_all(); }

int received_fds::release(size_t i) noexcept {
	return std::exchange(fds_[i], -1);
}

bool received_fds::add(int fd) noexcept {
	if (count_ == fds_.size()) {
		::close(fd);
		return false;
	}
	fds_[count_++] = fd;
	return true;
}

void received_fds::close_all() noexcept {
	for (int& fd : fds_)
		if (fd >= 0) ::close(std::exchange(fd, -1));
	count_ = 0;
}

diagnostics::result<void> send_fd_frame(int sock,
	std::span<const std::byte> frame, std::span<const int> fds)
{
	diagnostics::result<void> r;
	if (frame.empty() || fds.size() > fd_frame_max_fds)
		return r.with_error(diagnostics::code::invalid_argument,
			messages::net_fd_frame_invalid);
#if !defined(MSG_NOSIGNAL) && defined(SO_NOSIGPIPE)
	const int on = 1;
	if (::setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on) != 0) {
		errno_error(r, messages::net_fd_send_failed, errno);
		return r;
	}
#endif
	control_buffer control{};
	size_t sent = 0;
	while (sent < frame.size()) {
		iovec iov{};
		iov.iov_base = const_cast<std::byte*>(frame.data() + sent);
		iov.iov_len = frame.size() - sent;
		msghdr msg{};
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;
		if (sent == 0 && !fds.empty()) {
			const size_t bytes = sizeof(int) * fds.size();
			msg.msg_control = control.bytes;
			msg.msg_controllen = CMSG_SPACE(bytes);
			cmsghdr* c = CMSG_FIRSTHDR(&msg);
			c->cmsg_level = SOL_SOCKET;
			c->cmsg_type = SCM_RIGHTS;
			c->cmsg_len = CMSG_LEN(bytes);
			std::memcpy(CMSG_DATA(c), fds.data(), bytes);
		}
		const ssize_t n = ::sendmsg(sock, &msg, send_flags());
		if (n < 0 && errno == EINTR) continue;
		if (n < 0) {
			errno_error(r, messages::net_fd_send_failed, errno);
			return r;
		}
		sent += static_cast<size_t>(n);
	}
	return std::move(r).with_value();
}

diagnostics::result<received_fds> receive_fd_frame(int sock,
	std::span<std::byte> frame, size_t max_fds)
{
	diagnostics::result<received_fds> r;
	if (frame.empty() || max_fds > fd_frame_max_fds)
		return r.with_error(diagnostics::code::invalid_argument,
			messages::net_fd_frame_invalid);
	received_fds fds;
	bool rights_ok = true;
	size_t got = 0;
	while (got < frame.size()) {
		iovec iov{};
		iov.iov_base = frame.data() + got;
		iov.iov_len = frame.size() - got;
		control_buffer control{};
		msghdr msg{};
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;
		msg.msg_control = control.bytes;
		msg.msg_controllen = sizeof control.bytes;
		const ssize_t n = ::recvmsg(sock, &msg, receive_flags());
		if (n < 0 && errno == EINTR) continue;
		if (n < 0) {
			errno_error(r, messages::net_fd_receive_failed, errno);
			return r;
		}
		if (!take_rights(msg, fds)) rights_ok = false;
		if (n == 0)
			return r.with_error(diagnostics::code::io_error,
				messages::net_connection_lost);
		got += static_cast<size_t>(n);
	}
	if (!rights_ok || fds.size() > max_fds)
		return r.with_error(diagnostics::code::out_of_range,
			messages::net_fd_too_many);
	for (size_t i = 0; i != fds.size(); ++i)
		if (!set_cloexec(fds.get(i))) {
			errno_error(r, messages::net_fd_receive_failed, errno);
			return r;
		}
	return std::move(r).with_value(std::move(fds));
}

} // namespace idni

#endif // !_WIN32 && !__EMSCRIPTEN__
