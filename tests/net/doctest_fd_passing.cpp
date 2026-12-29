// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/fd_passing.h"

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)

#include <array>
#include <cstddef>
#include <cstring>
#include <vector>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

using namespace idni;

namespace {

struct socket_pair {
	int a = -1;
	int b = -1;
	socket_pair() {
		int sv[2] = { -1, -1 };
		REQUIRE(::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
		a = sv[0];
		b = sv[1];
	}
	~socket_pair() { close_a(); close_b(); }
	void close_a() { if (a >= 0) ::close(a); a = -1; }
	void close_b() { if (b >= 0) ::close(b); b = -1; }
};

struct pipe_ends {
	int read = -1;
	int write = -1;
	pipe_ends() {
		int p[2] = { -1, -1 };
		REQUIRE(::pipe(p) == 0);
		read = p[0];
		write = p[1];
	}
	~pipe_ends() { close_read(); close_write(); }
	void close_read() { if (read >= 0) ::close(read); read = -1; }
	void close_write() { if (write >= 0) ::close(write); write = -1; }
};

std::array<std::byte, 4> frame_of(unsigned char v) {
	return { std::byte{ v }, std::byte{ 1 }, std::byte{ 2 },
		std::byte{ 3 } };
}

bool cloexec(int fd) {
	const int flags = ::fcntl(fd, F_GETFD);
	return flags >= 0 && (flags & FD_CLOEXEC) != 0;
}

// True when the read end gives end of input, so no write end is open.
bool reads_eof(int fd) {
	char c = 0;
	return ::read(fd, &c, 1) == 0;
}

} // namespace

TEST_SUITE("fd passing") {

	TEST_CASE("a frame with no descriptor arrives") {
		socket_pair s;
		const auto out = frame_of(7);
		REQUIRE(send_fd_frame(s.a, out, {}).has_value());
		std::array<std::byte, 4> in{};
		auto r = receive_fd_frame(s.b, in, fd_frame_max_fds);
		REQUIRE(r.has_value());
		CHECK(r.value().size() == 0);
		CHECK(in == out);
	}

	TEST_CASE("a frame with one descriptor gives a working pipe end") {
		socket_pair s;
		pipe_ends p;
		const auto out = frame_of(1);
		const int fds[] = { p.write };
		REQUIRE(send_fd_frame(s.a, out, fds).has_value());
		p.close_write();
		std::array<std::byte, 4> in{};
		auto r = receive_fd_frame(s.b, in, 1);
		REQUIRE(r.has_value());
		REQUIRE(r.value().size() == 1);
		CHECK(in == out);
		const int w = r.value().get(0);
		CHECK(cloexec(w));
		REQUIRE(::write(w, "x", 1) == 1);
		char c = 0;
		REQUIRE(::read(p.read, &c, 1) == 1);
		CHECK(c == 'x');
		r.value().close_all();
		CHECK(reads_eof(p.read));
	}

	TEST_CASE("a frame with three descriptors keeps their order") {
		socket_pair s;
		pipe_ends p0, p1, p2;
		const auto out = frame_of(3);
		const int fds[] = { p0.write, p1.write, p2.write };
		REQUIRE(send_fd_frame(s.a, out, fds).has_value());
		p0.close_write();
		p1.close_write();
		p2.close_write();
		std::array<std::byte, 4> in{};
		auto r = receive_fd_frame(s.b, in, fd_frame_max_fds);
		REQUIRE(r.has_value());
		REQUIRE(r.value().size() == 3);
		CHECK(in == out);
		const std::array<int, 3> reads = { p0.read, p1.read, p2.read };
		for (size_t i = 0; i != 3; ++i) {
			CHECK(cloexec(r.value().get(i)));
			const char v = static_cast<char>('a' + i);
			REQUIRE(::write(r.value().get(i), &v, 1) == 1);
			char c = 0;
			REQUIRE(::read(reads[i], &c, 1) == 1);
			CHECK(c == v);
		}
	}

	TEST_CASE("release gives the descriptor to the caller") {
		socket_pair s;
		pipe_ends p;
		const auto out = frame_of(2);
		const int fds[] = { p.write };
		REQUIRE(send_fd_frame(s.a, out, fds).has_value());
		p.close_write();
		std::array<std::byte, 4> in{};
		int kept = -1;
		{
			auto r = receive_fd_frame(s.b, in, 1);
			REQUIRE(r.has_value());
			kept = r.value().release(0);
			CHECK(r.value().get(0) == -1);
		}
		REQUIRE(kept >= 0);
		REQUIRE(::write(kept, "y", 1) == 1);
		::close(kept);
		char c = 0;
		REQUIRE(::read(p.read, &c, 1) == 1);
		CHECK(c == 'y');
		CHECK(reads_eof(p.read));
	}

	TEST_CASE("a closed peer gives an error") {
		socket_pair s;
		s.close_a();
		std::array<std::byte, 4> in{};
		auto r = receive_fd_frame(s.b, in, 1);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().has_error());
		const auto out = frame_of(4);
		auto w = send_fd_frame(s.b, out, {});
		CHECK_FALSE(w.has_value());
	}

	TEST_CASE("a peer that closes in the middle of a frame gives an error") {
		socket_pair s;
		pipe_ends p;
		const auto out = frame_of(5);
		const int fds[] = { p.write };
		REQUIRE(send_fd_frame(s.a, out, fds).has_value());
		p.close_write();
		s.close_a();
		std::array<std::byte, 8> in{};
		auto r = receive_fd_frame(s.b, in, 1);
		CHECK_FALSE(r.has_value());
		CHECK(reads_eof(p.read));
	}

	TEST_CASE("more descriptors than allowed give an error and are closed") {
		socket_pair s;
		pipe_ends p0, p1, p2;
		const auto out = frame_of(6);
		const int fds[] = { p0.write, p1.write, p2.write };
		REQUIRE(send_fd_frame(s.a, out, fds).has_value());
		p0.close_write();
		p1.close_write();
		p2.close_write();
		std::array<std::byte, 4> in{};
		auto r = receive_fd_frame(s.b, in, 1);
		CHECK_FALSE(r.has_value());
		CHECK(reads_eof(p0.read));
		CHECK(reads_eof(p1.read));
		CHECK(reads_eof(p2.read));
	}

	TEST_CASE("a frame with four descriptors gives an error and closes all") {
		socket_pair s;
		std::vector<pipe_ends> p(4);
		std::array<int, 4> fds{};
		for (size_t i = 0; i != 4; ++i) fds[i] = p[i].write;
		const char byte = 'z';
		iovec iov{};
		iov.iov_base = const_cast<char*>(&byte);
		iov.iov_len = 1;
		alignas(cmsghdr) char control[CMSG_SPACE(sizeof fds)] = {};
		msghdr msg{};
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;
		msg.msg_control = control;
		msg.msg_controllen = sizeof control;
		cmsghdr* c = CMSG_FIRSTHDR(&msg);
		c->cmsg_level = SOL_SOCKET;
		c->cmsg_type = SCM_RIGHTS;
		c->cmsg_len = CMSG_LEN(sizeof fds);
		std::memcpy(CMSG_DATA(c), fds.data(), sizeof fds);
		REQUIRE(::sendmsg(s.a, &msg, 0) == 1);
		for (auto& e : p) e.close_write();
		std::array<std::byte, 1> in{};
		auto r = receive_fd_frame(s.b, in, fd_frame_max_fds);
		CHECK_FALSE(r.has_value());
		for (auto& e : p) CHECK(reads_eof(e.read));
	}

	TEST_CASE("an empty frame or too many descriptors are refused") {
		socket_pair s;
		const int fds[] = { 0, 1, 2, 0 };
		CHECK_FALSE(send_fd_frame(s.a, {}, {}).has_value());
		const auto out = frame_of(8);
		CHECK_FALSE(send_fd_frame(s.a, out, fds).has_value());
		std::array<std::byte, 4> in{};
		CHECK_FALSE(receive_fd_frame(s.b, {}, 1).has_value());
		CHECK_FALSE(receive_fd_frame(s.b, in, 4).has_value());
	}
}

#endif // !_WIN32 && !__EMSCRIPTEN__
