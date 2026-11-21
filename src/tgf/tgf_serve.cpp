// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The handle list of a child process needs Vista or later, and this must be
// set before any Windows SDK header.
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#endif

#include "tgf_serve.h"

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <deque>
#include <exception>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
// Keep windows.h from pulling in the older winsock.h, which conflicts with
// the winsock2.h that Boost.Asio includes.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <span>
#include <thread>
#include <type_traits>

#include "net/fd_passing.h"
#endif

// The dep script ships headers only, so Boost.System must stay header-only.
#ifndef BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_ERROR_CODE_HEADER_ONLY
#endif
#ifndef BOOST_SYSTEM_HEADER_ONLY
#define BOOST_SYSTEM_HEADER_ONLY
#endif

#include <boost/asio.hpp>
#ifdef _WIN32
#include <boost/asio/windows/stream_handle.hpp>
#else
#include <boost/asio/posix/stream_descriptor.hpp>
#endif
#include <boost/asio/steady_timer.hpp>

#include "format/json/json.h"
#include "net/line_reader.h"
#include "net/line_server.h"
#include "net/line_server_asio.h"
#include "net/line_support.h"
#include "parser_strings.h"
#include "utility/diagnostics.h"
#include "utility/filesystem.h"
#include "utility/win_args.h"

namespace idni {

namespace ba = boost::asio;
using boost::system::error_code;
using jt = format::json::tree;
using format::json::string_member;
using tp = tgf_protocol;

// The relay end of one child pipe: a POSIX file descriptor or an
// overlapped Windows named-pipe handle. Both support the same Asio stream
// operations, so the relay code below is shared.
#ifdef _WIN32
using child_pipe = ba::windows::stream_handle;
#else
using child_pipe = ba::posix::stream_descriptor;
#endif

// The idle timer ticks at this interval.
inline constexpr int serve_tick_ms = 200;
// The log event of a child that exits.
inline constexpr const char* serve_child_exit_event = "child-exit";

static void add_session_start_error(diagnostics::report& rep,
	int_t error_number)
{
	rep.error(diagnostics::code::runtime_error,
		parser_strings::messages::session_start_failed,
		{ { parser_strings::label::error_number, error_number } });
}

struct tgf_child;
struct tgf_serve_state;
struct tgf_session_relay;

#ifndef _WIN32
// The frames between the server and the spawner. All frames have one size,
// so a read never parses a length.
enum class spawn_kind : uint32_t { start = 1, started, signal, exited };
inline constexpr size_t spawn_id_max = 64;
struct spawn_frame {
	spawn_kind kind{};
	int32_t pid = 0;
	// The key of a session child. Unlike a pid, the server never gives a
	// number again, so a frame never reaches a later child.
	uint64_t seq = 0;
	// the errno of started, the signal of signal, the exit code of exited
	int32_t value = 0;
	uint32_t id_size = 0;
	std::array<char, spawn_id_max> id{};
};
static_assert(std::is_trivially_copyable_v<spawn_frame>);

static std::span<const std::byte> frame_bytes(const spawn_frame& f) {
	return std::as_bytes(std::span(&f, 1));
}
static std::span<std::byte> frame_bytes(spawn_frame& f) {
	return std::as_writable_bytes(std::span(&f, 1));
}
#endif

// The error answer to a line that reaches no session.
static tref serve_error_response(const diagnostics::report& rep) {
	return tgf_repl_evaluator_base::error_response(jt::_null(), rep);
}

// The `quit` answer of the end-session request: no state.
static tref serve_quit_response(tref id) {
	return jt::build_object({
		jt::build_pair(tp::id, id),
		jt::build_pair(tp::cmd, jt::build_string(
			tgf_repl_evaluator_base::name_of(
				tgf_repl_parser::quit_cmd))),
		jt::build_pair(tp::status, jt::build_string(
			tgf_repl_evaluator_base::status_name(cmd_status::quit))) });
}

// A line server session that relays each line to a tgf child process.
struct tgf_session_relay : session_handler {
	explicit tgf_session_relay(tgf_serve_state& s) : state(s) {}
	~tgf_session_relay() override;

	// the table of children by session id
	tgf_serve_state& state;
	// pipes, pid or process handle, detached buffer
	std::shared_ptr<tgf_child> child;
	// valid from on_open until on_close returns
	reply_sink* out = nullptr;

	void on_open(tref first_line, reply_sink& o) override;
	void on_line(tref request, reply_sink& o) override;
	void on_close() override;
	void on_server_event(tref event) override;

	void send(tref v);
	/// Send one line of the child as it is.
	void send_text(const std::string& line);
	/// Answer with the error @p msg and close after the answer.
	void refuse(diagnostics::code c, std::string_view msg);
	void refuse(diagnostics::report rep);
	void close_after_flush();
	void detach();
};

// One grammar session: a child process, its pipes and the attached relay.
struct tgf_child : std::enable_shared_from_this<tgf_child> {
	tgf_child(ba::io_context& io, tgf_serve_state* s, std::string sid);

	std::string id;
	tgf_serve_state* st;
#ifdef _WIN32
	// Owned process handle; null once the child was reaped.
	HANDLE process = nullptr;
#else
	pid_t pid = -1;
	// the key of the child in the frames of the spawner
	uint64_t seq = 0;
#endif
	child_pipe to_child;
	child_pipe from_child;
	child_pipe child_stderr;
	// null while no client is attached
	tgf_session_relay* relay = nullptr;
	std::string line;
	bool dropping = false;
	std::string err_line;
	bool err_dropping = false;
	bool ended = false;
	bool shutting_down = false;
	std::array<char, 8192> read_buf{};
	std::array<char, 4096> err_buf{};
	std::deque<std::string> out;
	// bytes in out
	size_t out_bytes = 0;
	// True while the read of the client stops for this child.
	bool read_paused = false;
	std::vector<std::string> detached;
	size_t detached_bytes = 0;
	size_t open_requests = 0;
	// A forwarded quit closes the connection after its answer. The count
	// says how many answers are still ahead of that answer.
	bool quit_pending = false;
	size_t quit_wait = 0;
	// The exit code of the child, once it is known, and a guard so the
	// child-exit event is written once in shutdown_session.
	int exit_code = -1;
	bool have_exit_code = false;
	bool child_exit_logged = false;
	std::chrono::steady_clock::time_point last_activity;
	// The last child output, the idle reference while a request waits.
	std::chrono::steady_clock::time_point last_child_output;
	// Stops a child that does not exit after end-session.
	ba::steady_timer end_timer;
	fs::file_ostream log;
	bool log_ok = false;

	void start_read();
	void on_read(error_code ec, size_t n);
	void start_stderr_read();
	void on_stderr_read(error_code ec, size_t n);
	void deliver(std::string l);
	void attach(tgf_session_relay* r);
	void send_to_child(std::string text);
	void write_next();
	/// Stop or start the read of the client by the open requests and the
	/// queued bytes.
	void update_read_state();
	void start_end_timer();
	void log_write(tref v);
	void log_event(tref v);
	void log_store(tref v);
};

// The tgf side of the server: the children, their table, the logs and the
// events. Its Asio objects live on the loop of the line server.
struct tgf_serve_state {
	explicit tgf_serve_state(const serve_options& o);
	~tgf_serve_state();

	/// Take the loop of the line server at the first session.
	void bind_io();
	/// The stop of the line server: end every child and give up the loop.
	void stop();

	void handle_new(tgf_session_relay& r, const std::string& first_line);
	void handle_attach(tgf_session_relay& r, const std::string& id,
		const std::string& first_line);
	diagnostics::result<std::shared_ptr<tgf_child>> fork_session(
		const std::string& id);
#ifdef _WIN32
	diagnostics::result<std::shared_ptr<tgf_child>> start_child(
		const std::string& id);
#endif
	/// End the child of @p s. With @p wait the call waits for the exit,
	/// for the stop, when the loop runs no more.
	void shutdown_session(const std::shared_ptr<tgf_child>& s,
		bool wait = false);
	/// Write the exit of a reaped child and close its log.
	void finish_child(const std::shared_ptr<tgf_child>& s);
	void end_session(const std::shared_ptr<tgf_child>& s, tref id);
	void reap_children();
#ifndef _WIN32
	/// Fork the spawner before any client byte, so each session child is
	/// a fork of a process that never holds a request.
	diagnostics::result<void> start_spawner();
	struct spawned { pid_t pid; uint64_t seq; };
	/// Start the session child @p id on the pipe ends @p fds in the
	/// spawner and give its pid and its key.
	diagnostics::result<spawned> spawn_child(const std::string& id,
		std::span<const int> fds);
	void spawner_signal(uint64_t seq, int sig);
	/// Wait for the exit of the child of @p s, when the loop runs no more.
	void wait_exit(tgf_child& s);
	bool read_spawner(spawn_frame& f);
	/// Take each frame that waits on the control socket, then reap.
	void drain_spawner();
	void watch_spawner();
	void on_spawner_gone();
	void handle_exit(uint64_t seq, int code);
	void close_spawner();
#endif
	void start_idle_timer();
	void check_idle();

	void log_failure(diagnostics::report detail = {});
	void open_session_log(tgf_child& s);
	void log_event(tref v, tgf_child* s);

	serve_options opt;
	// empty turns every log off
	std::string log_dir;
	ba::io_context* io = nullptr;
	std::unique_ptr<ba::steady_timer> idle_timer;
#ifndef _WIN32
	int spawner_fd = -1;
	pid_t spawner_pid = -1;
	bool spawner_gone = false;
	// Watches the control socket on the loop. It owns spawner_fd.
	std::unique_ptr<child_pipe> spawner_watch;
	struct child_exit { uint64_t seq; int code; };
	// the key of the last start
	uint64_t last_seq = 0;
	// Exits that a blocking read took, for the next reap_children.
	std::vector<child_exit> pending_exits;
	bool reap_posted = false;
#endif
	std::map<std::string, std::shared_ptr<tgf_child>> sessions;
	// Ended sessions whose child still runs. The reap writes their exit.
	std::vector<std::shared_ptr<tgf_child>> reaping;
	bool log_failure_reported = false;
	diagnostics::report report;
	bool stopped = false;
	// True while a tick is scheduled, so a new session only arms it once.
	bool idle_tick_running = false;
};

#ifndef _WIN32
// Give up the address space of the child, so one session cannot take the
// whole machine. A failed call leaves the limit unchanged and puts the
// reason in @p r, which the child hello carries.
static void apply_child_limits(size_t mb, diagnostics::report& r) {
	if (mb == 0) return;
	struct rlimit cur;
	if (::getrlimit(RLIMIT_AS, &cur) != 0) {
		r.error(diagnostics::code::runtime_error,
			parser_strings::messages::session_memory_failed);
		return;
	}
	rlim_t want = static_cast<rlim_t>(mb) * 1024 * 1024;
	if (want > cur.rlim_max) {
		r.error(diagnostics::code::runtime_error,
			parser_strings::messages::session_memory_failed);
		return;
	}
	struct rlimit rl = cur;
	rl.rlim_cur = want;
	if (::setrlimit(RLIMIT_AS, &rl) != 0)
		r.error(diagnostics::code::runtime_error,
			parser_strings::messages::session_memory_failed);
}

static void close_fds_from(int first) {
#ifdef SYS_close_range
	if (::syscall(SYS_close_range, static_cast<unsigned>(first), ~0u, 0u)
			== 0) return;
#endif
	long max = ::sysconf(_SC_OPEN_MAX);
	if (max < 0 || max > (1L << 20)) max = 1L << 20;
	for (long fd = first; fd < max; ++fd) ::close(static_cast<int>(fd));
}

// The parent does not list its descriptors, so the child closes every
// descriptor above stderr.
static void close_inherited_fds() { close_fds_from(3); }

// The child runs the JSON loop on the pipes and never returns. @p limits
// carries the errors of apply_child_limits() into the first hello.
[[noreturn]] static void child_run(const serve_options& opt,
	const std::string& id, diagnostics::report limits)
{
	tgf_repl_evaluator* re = opt.evaluator;
	if (!re) ::_exit(1);
	re->begin_server_session(id);
	// A forked child keeps the loaded grammar but reload must use the
	// stored text, so a reload never needs a path here too.
	re->make_grammar_source_backed();
	// The fork came in server frames that hold gc pauses, and the child never
	// returns to them. Their count would stop each gc of the child.
	bintree<format::json::node>::gc_pause_depth.store(0);
	bintree<tgf_repl_evaluator::parser_type::pnode>::gc_pause_depth.store(0);
	std::cin.clear();
	std::cout.clear();
	tgf_json_loop(*re, std::cin, std::cout, opt.max_line, false,
		std::move(limits), opt.child_command);
	std::cout.flush();
	::_exit(0);
}

// The exit code of a wait status: the code, or 128 plus the signal.
static int exit_code_of(int status) {
	return WIFEXITED(status) ? WEXITSTATUS(status)
		: (WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1);
}

// Stop the child process with no Asio call.
static void kill_child(tgf_child& s) {
	if (s.pid <= 0) return;
	s.st->spawner_signal(s.seq, SIGKILL);
	s.st->wait_exit(s);
	s.pid = -1;
}

// The session child: the pipe ends on 0, 1 and 2, then the JSON loop.
[[noreturn]] static void session_child(const serve_options& opt,
	const spawn_frame& req, const received_fds& fds)
{
	const std::string id(req.id.data(), req.id_size);
	// Copy the pipe ends to fresh descriptors first, so the dup2 order
	// onto 0, 1 and 2 can never clobber another end.
	int in_fd = ::fcntl(fds.get(0), F_DUPFD, 3);
	int out_fd = ::fcntl(fds.get(1), F_DUPFD, 3);
	int err_fd = ::fcntl(fds.get(2), F_DUPFD, 3);
	if (in_fd < 0 || out_fd < 0 || err_fd < 0) ::_exit(1);
	if (::dup2(in_fd, STDIN_FILENO) < 0) ::_exit(1);
	if (::dup2(out_fd, STDOUT_FILENO) < 0) ::_exit(1);
	if (::dup2(err_fd, STDERR_FILENO) < 0) ::_exit(1);
	// This also closes the pipe ends, their copies and the control socket.
	close_inherited_fds();
	// A session child dies on a signal, unlike the spawner.
	std::signal(SIGTERM, SIG_DFL);
	std::signal(SIGINT, SIG_DFL);
	std::signal(SIGCHLD, SIG_DFL);
	diagnostics::report limits;
	apply_child_limits(opt.session_memory_mb, limits);
	child_run(opt, id, std::move(limits));
}

// The write end of the SIGCHLD pipe of the spawner.
static int spawner_wake_fd = -1;

static void spawner_on_sigchld(int) {
	const int saved = errno;
	const char c = 0;
	[[maybe_unused]] const ssize_t n = ::write(spawner_wake_fd, &c, 1);
	errno = saved;
}

// The spawner process: it makes each session child and is its parent.
struct spawner {
	const serve_options& opt;
	int ctl;
	// The live children by key. Only a live child gets a signal.
	std::map<uint64_t, pid_t> live;

	void send(const spawn_frame& f) {
		static_cast<void>(send_fd_frame(ctl, frame_bytes(f), {}));
	}

	void reap() {
		for (;;) {
			int status = 0;
			const pid_t p = ::waitpid(-1, &status, WNOHANG);
			if (p <= 0) return;
			auto it = std::find_if(live.begin(), live.end(),
				[p](const auto& kv) { return kv.second == p; });
			if (it == live.end()) continue;
			spawn_frame f;
			f.kind = spawn_kind::exited;
			f.pid = p;
			f.seq = it->first;
			f.value = exit_code_of(status);
			live.erase(it);
			send(f);
		}
	}

	// The caller checks the frame.
	void start(const spawn_frame& req, received_fds& fds) {
		spawn_frame reply;
		reply.kind = spawn_kind::started;
		reply.seq = req.seq;
		const pid_t pid = ::fork();
		if (pid == 0) session_child(opt, req, fds);
		if (pid < 0) reply.value = errno;
		else {
			live[req.seq] = pid;
			reply.pid = pid;
		}
		fds.close_all();
		send(reply);
	}

	void send_signal(const spawn_frame& req) {
		auto it = live.find(req.seq);
		if (it != live.end()) ::kill(it->second, req.value);
	}

	// The server is gone: end each child as the server ends a session.
	[[noreturn]] void finish() {
		for (const auto& [seq, p] : live) ::kill(p, SIGTERM);
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::seconds(opt.end_timeout_seconds);
		while (!live.empty() && std::chrono::steady_clock::now() < deadline)
		{
			reap();
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		for (const auto& [seq, p] : live) ::kill(p, SIGKILL);
		for (const auto& [seq, p] : live) {
			int status = 0;
			while (::waitpid(p, &status, 0) < 0 && errno == EINTR) {}
		}
		::_exit(0);
	}
};

// A start frame carries 3 pipe ends and an id. A signal frame carries no
// descriptor and only the signals of a session end.
static bool valid_request(const spawn_frame& req, size_t fds) {
	if (req.kind == spawn_kind::start)
		return fds == 3 && req.id_size != 0 && req.id_size <= spawn_id_max;
	return req.kind == spawn_kind::signal && fds == 0
		&& (req.value == SIGTERM || req.value == SIGKILL);
}

// The spawner holds the grammar and the options, and no client byte.
[[noreturn]] static void spawner_run(const serve_options& opt, int ctl) {
	if (ctl != 3) {
		if (::dup2(ctl, 3) < 0) ::_exit(1);
		ctl = 3;
	}
	close_fds_from(4);
	const int null_fd = ::open("/dev/null", O_RDWR);
	if (null_fd < 0 || ::dup2(null_fd, STDIN_FILENO) < 0
			|| ::dup2(null_fd, STDOUT_FILENO) < 0) ::_exit(1);
	::close(null_fd);
	// The stop of the server still talks to the spawner after a Ctrl-C,
	// and a session child keeps the ignored SIGPIPE of the server.
	std::signal(SIGINT, SIG_IGN);
	std::signal(SIGTERM, SIG_IGN);
	std::signal(SIGPIPE, SIG_IGN);
	int wake[2] = { -1, -1 };
	if (::pipe(wake) != 0) ::_exit(1);
	for (const int fd : wake) {
		::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
		::fcntl(fd, F_SETFD, FD_CLOEXEC);
	}
	spawner_wake_fd = wake[1];
	struct sigaction sa{};
	sa.sa_handler = spawner_on_sigchld;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
	if (::sigaction(SIGCHLD, &sa, nullptr) != 0) ::_exit(1);
	spawner sp{ opt, ctl, {} };
	for (;;) {
		pollfd p[2] = { { ctl, POLLIN, 0 }, { wake[0], POLLIN, 0 } };
		if (::poll(p, 2, -1) < 0) {
			if (errno == EINTR) continue;
			sp.finish();
		}
		if (p[1].revents) {
			char buf[64];
			while (::read(wake[0], buf, sizeof buf) > 0) {}
		}
		sp.reap();
		if (!p[0].revents) continue;
		spawn_frame req;
		auto got = receive_fd_frame(ctl, frame_bytes(req), fd_frame_max_fds);
		// The server is the only peer, so each bad frame ends the spawner.
		if (!got.has_value() || !valid_request(req, got.value().size())) {
			if (got.has_value()) got.value().close_all();
			sp.finish();
		}
		if (req.kind == spawn_kind::start) sp.start(req, got.value());
		else sp.send_signal(req);
	}
}
#else
// The path of the running executable, so a session starts a second tgf.
static std::wstring current_executable() {
	std::wstring buf(512, L'\0');
	for (;;) {
		DWORD n = ::GetModuleFileNameW(nullptr, buf.data(),
			static_cast<DWORD>(buf.size()));
		if (n == 0) return {};
		if (n < buf.size()) return buf.substr(0, n);
		buf.resize(buf.size() * 2);
	}
}

// Stop the child process with no Asio call.
static void kill_child(tgf_child& s) {
	if (!s.process) return;
	::TerminateProcess(s.process, 1);
	DWORD code = 0;
	if (::WaitForSingleObject(s.process, 1000) == WAIT_OBJECT_0
			&& ::GetExitCodeProcess(s.process, &code)) {
		s.exit_code = static_cast<int>(code);
		s.have_exit_code = true;
	}
	::CloseHandle(s.process);
	s.process = nullptr;
}
#endif

tgf_child::tgf_child(ba::io_context& io, tgf_serve_state* s,
	std::string sid)
	: id(std::move(sid)), st(s), to_child(io), from_child(io),
	  child_stderr(io), end_timer(io)
{
	last_activity = std::chrono::steady_clock::now();
	last_child_output = last_activity;
}

tgf_serve_state::tgf_serve_state(const serve_options& o) : opt(o) {
	if (opt.max_sessions == 0) opt.max_sessions = 1;
#ifdef _WIN32
	// --session-memory needs setrlimit, which Windows has no equivalent
	// of; the server warns once and starts the child without a limit.
	if (opt.session_memory_mb != 0)
		report.warning(parser_strings::messages::session_memory_unsupported);
#endif
	if (opt.no_log) return;
	if (!opt.log_dir.empty()) { log_dir = opt.log_dir; return; }
	auto home = fs::expand_home("~/.tau/tgf/logs");
	if (home.has_value()) log_dir = std::move(home).value();
	else report.append(home.report());
	// The line server makes the folder and owns server.log, before the
	// first session log opens here.
}

void tgf_serve_state::open_session_log(tgf_child& s) {
	if (log_dir.empty()) return;
	auto opened = line_log::open_session(log_dir, s.id);
	s.log_ok = opened.has_value();
	if (s.log_ok) s.log = std::move(opened).value();
	else log_failure(std::move(opened).report());
}

tgf_serve_state::~tgf_serve_state() {
	if (stopped) return;
	// An exception ended the loop before on_stop, so the loop is gone.
	// Stop the processes and leave the Asio objects, which need the loop.
	for (auto& kv : sessions) kill_child(*kv.second);
	static_cast<void>(new std::map<std::string,
		std::shared_ptr<tgf_child>>(std::move(sessions)));
	static_cast<void>(idle_timer.release());
#ifndef _WIN32
	static_cast<void>(spawner_watch.release());
	close_spawner();
#endif
}

void tgf_serve_state::bind_io() {
	if (io) return;
	io = &line_server_io();
	idle_timer = std::make_unique<ba::steady_timer>(*io);
#ifndef _WIN32
	if (spawner_fd < 0 || spawner_gone) return;
	spawner_watch = std::make_unique<child_pipe>(*io);
	error_code ec;
	spawner_watch->assign(spawner_fd, ec);
	if (ec) {
		spawner_watch.reset();
		return;
	}
	watch_spawner();
#endif
}

void tgf_serve_state::stop() {
	std::vector<std::shared_ptr<tgf_child>> live;
	for (auto& kv : sessions) live.push_back(kv.second);
	// the loop has ended, so each child is waited for here
	for (auto& s : live) shutdown_session(s, true);
	sessions.clear();
	for (auto& s : std::vector(std::move(reaping))) {
		kill_child(*s);
		finish_child(s);
	}
	reaping.clear();
	idle_timer.reset();
#ifndef _WIN32
	pending_exits.clear();
	close_spawner();
#endif
	io = nullptr;
	stopped = true;
}

void tgf_serve_state::log_failure(diagnostics::report detail) {
	if (log_failure_reported) return;
	log_failure_reported = true;
	if (detail.has_error()) {
		report.append(std::move(detail));
		return;
	}
	report.error(diagnostics::code::io_error,
		parser_strings::messages::log_write_failed);
}

void tgf_serve_state::log_event(tref v, tgf_child* s) {
	line_server_log(v);
	if (s) s->log_event(v);
}

void tgf_child::log_write(tref v) {
	// The copy runs also with --no-log, so it comes before the log check.
	if (st->opt.debug_sessions) line_server_debug(v, id);
	log_store(v);
}

// The server prints an event itself, so it skips the session log copy.
void tgf_child::log_event(tref v) {
	log_store(v);
}

void tgf_child::log_store(tref v) {
	if (!log_ok) return;
	if (!line_log::append(log, v)) {
		log_ok = false;
		st->log_failure();
	}
}

void tgf_serve_state::handle_new(tgf_session_relay& r,
	const std::string& first_line)
{
	if (sessions.size() >= opt.max_sessions) {
		r.refuse(diagnostics::code::out_of_range,
			parser_strings::messages::too_many_sessions);
		return;
	}
	auto sid = new_session_id();
	while (sid.has_value() && sessions.find(sid.value()) != sessions.end())
		sid = new_session_id();
	if (!sid.has_value()) {
		r.refuse(std::move(sid).report());
		return;
	}
	std::string id = std::move(sid).value();
	auto s = fork_session(id);
	if (!s.has_value()) {
		r.refuse(std::move(s).report());
		return;
	}
	auto child = std::move(s).value();
	sessions[id] = child;
	// The idle tick runs while a session exists, also on Windows where
	// it polls the child handles.
	start_idle_timer();
	r.child = child;
	child->attach(&r);
	// The child writes one unsolicited hello, so count it as an open
	// request: a request that arrives before the hello must not shift
	// the count.
	child->open_requests = 1;
	child->start_read();
	child->start_stderr_read();
	// The log holds the first line of the connection too.
	child->log_write(line_log::text("in", first_line));
	log_event(line_log::session_event(tp::new_session, id), child.get());
}

void tgf_serve_state::handle_attach(tgf_session_relay& r,
	const std::string& id, const std::string& first_line)
{
	auto it = sessions.find(id);
	if (it == sessions.end() || it->second->ended) {
		r.refuse(diagnostics::code::invalid_argument,
			parser_strings::messages::unknown_session);
		return;
	}
	auto s = it->second;
	if (s->relay) {
		r.refuse(diagnostics::code::invalid_argument,
			parser_strings::messages::session_attached);
		return;
	}
	r.child = s;
	s->attach(&r);
	s->log_write(line_log::text("in", first_line));
	log_event(line_log::session_event(tp::attach, id), s.get());
	// A re-attach asks the child for a fresh hello after the buffer.
	++s->open_requests;
	s->send_to_child(jt::get(jt::build_object({ jt::build_pair(tp::cmd,
		jt::build_string(tp::hello)) })).to_str() + "\n");
}

tgf_session_relay::~tgf_session_relay() {
	detach();
}

void tgf_session_relay::on_open(tref first_line, reply_sink& o) {
	out = &o;
	const std::string text = jt::get(first_line).to_str();
	const std::string* cmd = string_member(first_line, tp::cmd);
	if (cmd && *cmd == tp::new_session) {
		state.handle_new(*this, text);
		return;
	}
	if (cmd && *cmd == tp::attach) {
		const std::string* id = string_member(first_line, tp::session);
		if (!id) {
			refuse(diagnostics::code::invalid_argument,
				parser_strings::messages::missing_field);
			return;
		}
		state.handle_attach(*this, *id, text);
		return;
	}
	refuse(diagnostics::code::invalid_argument,
		parser_strings::messages::unknown_command);
}

void tgf_session_relay::on_line(tref request, reply_sink& o) {
	out = &o;
	auto s = child;
	if (!s || s->ended) { close_after_flush(); return; }
	s->last_activity = std::chrono::steady_clock::now();
	std::string line = jt::get(request).to_str();
	s->log_write(line_log::text("in", line));
	// The parent owns quit and end-session, so it reads the command of
	// every line to intercept them. Every other line goes to the child.
	const std::string* cmd = string_member(request, tp::cmd);
	tref id = jt::_null();
	if (tref i = jt::get(request).find(tp::id); i) id = i;
	if (cmd && tgf_repl_evaluator_base::command_of(*cmd)
			== tgf_repl_parser::quit_cmd) {
		// The child answers quit and keeps the session. The parent
		// closes the connection after that answer, so it counts the
		// answers in order.
		state.log_event(line_log::session_event(
			tgf_repl_evaluator_base::name_of(
				tgf_repl_parser::quit_cmd), s->id), s.get());
		++s->open_requests;
		s->quit_pending = true;
		s->quit_wait = s->open_requests;
		s->send_to_child(line + "\n");
		return;
	}
	if (cmd && *cmd == tp::end_session) {
		state.end_session(s, id);
		return;
	}
	++s->open_requests;
	s->send_to_child(line + "\n");
}

void tgf_session_relay::on_close() {
	if (child && child->relay == this) {
		state.log_event(line_log::session_event("detach", child->id), child.get());
		child->relay = nullptr;
	}
	out = nullptr;
}

void tgf_session_relay::on_server_event(tref event) {
	if (child) child->log_event(event);
}

void tgf_session_relay::detach() {
	if (child && child->relay == this) child->relay = nullptr;
	out = nullptr;
}

void tgf_session_relay::send(tref v) {
	if (out) out->write(v);
}

void tgf_session_relay::send_text(const std::string& line) {
	if (out) out->write(line);
}

void tgf_session_relay::refuse(diagnostics::code c, std::string_view msg)
{
	diagnostics::report rep;
	rep.error(c, msg);
	refuse(std::move(rep));
}

void tgf_session_relay::refuse(diagnostics::report rep) {
	send(serve_error_response(rep));
	close_after_flush();
}

// The close can run on_close at once, which clears out.
void tgf_session_relay::close_after_flush() {
	if (reply_sink* o = out) o->close();
}

#ifndef _WIN32
diagnostics::result<std::shared_ptr<tgf_child>>
tgf_serve_state::fork_session(
	const std::string& id)
{
	diagnostics::result<std::shared_ptr<tgf_child>> res;
	int p2c[2] = { -1, -1 };
	int c2p[2] = { -1, -1 };
	int e2p[2] = { -1, -1 };
	if (::pipe(p2c) != 0) {
		add_session_start_error(res.report(), static_cast<int_t>(errno));
		return res;
	}
	if (::pipe(c2p) != 0) {
		const int_t error_number = static_cast<int_t>(errno);
		::close(p2c[0]);
		::close(p2c[1]);
		add_session_start_error(res.report(), error_number);
		return res;
	}
	if (::pipe(e2p) != 0) {
		const int_t error_number = static_cast<int_t>(errno);
		::close(p2c[0]);
		::close(p2c[1]);
		::close(c2p[0]);
		::close(c2p[1]);
		add_session_start_error(res.report(), error_number);
		return res;
	}
	const int child_ends[3] = { p2c[0], c2p[1], e2p[1] };
	auto spawned = spawn_child(id, child_ends);
	::close(p2c[0]);
	::close(c2p[1]);
	::close(e2p[1]);
	if (!spawned.has_value()) {
		::close(p2c[1]);
		::close(c2p[0]);
		::close(e2p[0]);
		res.report().append(std::move(spawned).report());
		return res;
	}
	auto s = std::make_shared<tgf_child>(*io, this, id);
	s->pid = spawned.value().pid;
	s->seq = spawned.value().seq;
	error_code ec;
	s->to_child.assign(p2c[1], ec);
	if (ec) {
		::close(p2c[1]);
		::close(c2p[0]);
		::close(e2p[0]);
		add_session_start_error(res.report(), static_cast<int_t>(ec.value()));
		return res;
	}
	s->from_child.assign(c2p[0], ec);
	if (ec) {
		::close(c2p[0]);
		::close(e2p[0]);
		add_session_start_error(res.report(), static_cast<int_t>(ec.value()));
		return res;
	}
	s->child_stderr.assign(e2p[0], ec);
	if (ec) {
		::close(e2p[0]);
		add_session_start_error(res.report(), static_cast<int_t>(ec.value()));
		return res;
	}
	open_session_log(*s);
	res.emplace(std::move(s));
	return res;
}

#else // _WIN32

diagnostics::result<std::shared_ptr<tgf_child>>
tgf_serve_state::fork_session(
	const std::string& id)
{
	return start_child(id);
}

// The init line of a Windows session child: the grammar text, the start
// symbol, the option values and the line limit. The child applies it
// before its first hello, so the session starts with the state of the
// server.
static tref serve_init_line(const tgf_repl_evaluator& re,
	size_t max_line)
{
	trefs init;
	// A built-in grammar is compiled into the child, so its key is absent
	// and the child keeps it; null means the child starts with none.
	if (re.has_grammar() && !re.has_fixed_grammar()) {
		trefs g{ jt::build_pair(tp::name, jt::build_string(re.filename())),
			jt::build_pair(tp::source,
				jt::build_string(re.grammar_text())) };
		trefs used;
		for (const auto& [name, text] : re.grammar_sources())
			used.push_back(jt::build_pair(name, jt::build_string(text)));
		if (!used.empty()) g.push_back(jt::build_pair(tp::sources,
			jt::build_object(used)));
		init.push_back(jt::build_pair(tp::grammar, jt::build_object(g)));
	}
	else if (!re.has_grammar())
		init.push_back(jt::build_pair(tp::grammar, jt::_null()));
	init.push_back(jt::build_pair(tp::start, re.start_symbol().empty()
		? jt::_null() : jt::build_string(re.start_symbol())));
	init.push_back(jt::build_pair(tp::options, re.option_values()));
	init.push_back(jt::build_pair(tp::max_line,
		jt::build_number(static_cast<double>(max_line))));
	return jt::build_object({
		jt::build_pair(tp::init, jt::build_object(init)) });
}

// A Windows session is a second tgf process. Each pipe has an overlapped
// server end for the relay and a plain client end that the child inherits
// as one of its standard handles.
diagnostics::result<std::shared_ptr<tgf_child>>
tgf_serve_state::start_child(
	const std::string& id)
{
	diagnostics::result<std::shared_ptr<tgf_child>> res;
	struct pipe_pair { HANDLE parent = nullptr; HANDLE child = nullptr; };
	pipe_pair in, out, err;
	// Another process must neither guess the name nor open the pipe.
	const user_only_security security;
	auto nonce = new_session_id();
	if (!security.descriptor()) {
		add_session_start_error(res.report(),
			static_cast<int_t>(::GetLastError()));
		return res;
	}
	if (!nonce.has_value()) {
		res.report().append(std::move(nonce).report());
		return res;
	}
	const std::wstring base = L"\\\\.\\pipe\\tgf_"
		+ win_widen(nonce.value()) + L"_";
	auto make_pair = [&base, &security](const wchar_t* tag,
		bool parent_writes, pipe_pair& p) -> bool
	{
		std::wstring name = base + tag;
		SECURITY_ATTRIBUTES sa{};
		sa.nLength = sizeof sa;
		sa.lpSecurityDescriptor = security.descriptor();
		sa.bInheritHandle = FALSE;
		HANDLE server = ::CreateNamedPipeW(name.c_str(),
			(parent_writes ? PIPE_ACCESS_OUTBOUND
				: PIPE_ACCESS_INBOUND) | FILE_FLAG_OVERLAPPED
				| FILE_FLAG_FIRST_PIPE_INSTANCE,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT
				| PIPE_REJECT_REMOTE_CLIENTS,
			1, 65536, 65536, 0, &sa);
		if (server == INVALID_HANDLE_VALUE) return false;
		SECURITY_ATTRIBUTES csa{};
		csa.nLength = sizeof csa;
		csa.bInheritHandle = TRUE;
		// Defense in depth, the parent opens this end: no impersonation.
		HANDLE client = ::CreateFileW(name.c_str(),
			parent_writes ? GENERIC_READ : GENERIC_WRITE,
			0, &csa, OPEN_EXISTING,
			SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
		if (client == INVALID_HANDLE_VALUE) {
			::CloseHandle(server);
			return false;
		}
		p.parent = server;
		p.child = client;
		return true;
	};
	auto close_all = [&] {
		HANDLE hs[6] = { in.parent, in.child, out.parent,
			out.child, err.parent, err.child };
		for (HANDLE h : hs) if (h) ::CloseHandle(h);
		in = out = err = pipe_pair{};
	};
	if (!make_pair(L"in", true, in)
			|| !make_pair(L"out", false, out)
			|| !make_pair(L"err", false, err)) {
		const int_t error_number = static_cast<int_t>(::GetLastError());
		close_all();
		add_session_start_error(res.report(), error_number);
		return res;
	}
	std::wstring exe = current_executable();
	if (exe.empty()) {
		const int_t error_number = static_cast<int_t>(::GetLastError());
		close_all();
		add_session_start_error(res.report(), error_number);
		return res;
	}
	std::wstring cmd = win_quote_arg(exe);
	cmd += L" repl --json --session " + win_quote_arg(win_widen(id));
	cmd += L" --init-stdin";
	STARTUPINFOEXW si{};
	si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	si.StartupInfo.hStdInput = in.child;
	si.StartupInfo.hStdOutput = out.child;
	si.StartupInfo.hStdError = err.child;
	HANDLE inherit[3] = { in.child, out.child, err.child };
	SIZE_T attr_size = 0;
	::InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
	std::vector<char> attr_buf(attr_size);
	LPPROC_THREAD_ATTRIBUTE_LIST attrs =
		reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
			attr_buf.data());
	bool have_attrs = attr_size != 0
		&& ::InitializeProcThreadAttributeList(attrs, 1, 0,
			&attr_size);
	bool attrs_initialized = have_attrs;
	if (have_attrs && !::UpdateProcThreadAttribute(attrs, 0,
			PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit,
			sizeof inherit, nullptr, nullptr))
		have_attrs = false;
	si.StartupInfo.cb = have_attrs ? sizeof(STARTUPINFOEXW)
		: sizeof(STARTUPINFO);
	si.lpAttributeList = have_attrs ? attrs : nullptr;
	PROCESS_INFORMATION pi{};
	BOOL ok = ::CreateProcessW(exe.c_str(), cmd.data(), nullptr,
		nullptr, TRUE,
		have_attrs ? EXTENDED_STARTUPINFO_PRESENT : 0,
		nullptr, nullptr, &si.StartupInfo, &pi);
	if (attrs_initialized) ::DeleteProcThreadAttributeList(attrs);
	if (!ok) {
		const int_t error_number = static_cast<int_t>(::GetLastError());
		close_all();
		add_session_start_error(res.report(), error_number);
		return res;
	}
	::CloseHandle(pi.hThread);
	// The parent owns only the server ends; the child owns the client ends.
	::CloseHandle(in.child); in.child = nullptr;
	::CloseHandle(out.child); out.child = nullptr;
	::CloseHandle(err.child); err.child = nullptr;
	auto s = std::make_shared<tgf_child>(*io, this, id);
	s->process = pi.hProcess;
	error_code ec;
	s->to_child.assign(in.parent, ec);
	if (ec) {
		close_all();
		::TerminateProcess(pi.hProcess, 1);
		::CloseHandle(pi.hProcess);
		s->process = nullptr;
		add_session_start_error(res.report(), static_cast<int_t>(ec.value()));
		return res;
	}
	in.parent = nullptr;
	s->from_child.assign(out.parent, ec);
	if (ec) {
		close_all();
		::TerminateProcess(pi.hProcess, 1);
		::CloseHandle(pi.hProcess);
		s->process = nullptr;
		add_session_start_error(res.report(), static_cast<int_t>(ec.value()));
		return res;
	}
	out.parent = nullptr;
	s->child_stderr.assign(err.parent, ec);
	if (ec) {
		close_all();
		::TerminateProcess(pi.hProcess, 1);
		::CloseHandle(pi.hProcess);
		s->process = nullptr;
		add_session_start_error(res.report(), static_cast<int_t>(ec.value()));
		return res;
	}
	err.parent = nullptr;
	open_session_log(*s);
	// The child reads the init line before its first hello, so the parent
	// writes it right after the start.
	std::string init_text = jt::get(serve_init_line(*opt.evaluator,
		opt.max_line)).to_str();
	s->log_write(line_log::text("in", init_text));
	s->send_to_child(std::move(init_text) + "\n");
	res.emplace(std::move(s));
	return res;
}

#endif // _WIN32

void tgf_serve_state::shutdown_session(const std::shared_ptr<tgf_child>& s,
	bool wait)
{
	if (!s || s->shutting_down) return;
	s->shutting_down = true;
	s->ended = true;
	if (s->relay) s->relay->close_after_flush();
	// Some Boost versions have no cancel(ec), and a timer cancel reports no error.
	s->end_timer.cancel();
	bool running = false;
#ifdef _WIN32
	if (s->process) {
		DWORD code = 0;
		if (::WaitForSingleObject(s->process, 0) == WAIT_OBJECT_0
				&& ::GetExitCodeProcess(s->process, &code)) {
			s->exit_code = static_cast<int>(code);
			s->have_exit_code = true;
			::CloseHandle(s->process);
			s->process = nullptr;
		} else if (wait) kill_child(*s);
		else {
			::TerminateProcess(s->process, 1);
			running = true;
		}
	}
#else
	if (s->pid > 0 && !s->have_exit_code) {
		if (wait) kill_child(*s);
		else {
			// The exit frame of the spawner writes the exit, and the
			// end timer stops a child that ignores SIGTERM.
			spawner_signal(s->seq, SIGTERM);
			running = !spawner_gone;
		}
	}
	// A child of a dead spawner belongs to init, so its pid is not ours.
	if (spawner_gone) s->pid = -1;
#endif
	error_code ec;
	s->to_child.close(ec);
	s->from_child.close(ec);
	s->child_stderr.close(ec);
	sessions.erase(s->id);
	if (running) {
		reaping.push_back(s);
		s->start_end_timer();
		start_idle_timer();
		return;
	}
	finish_child(s);
}

void tgf_serve_state::finish_child(const std::shared_ptr<tgf_child>& s) {
	// The exit is written once, whichever of the pipe read or the reap
	// reaches the session first.
	if (s->have_exit_code && !s->child_exit_logged) {
		s->child_exit_logged = true;
		trefs ev = line_log::event_base(serve_child_exit_event);
		ev.push_back(jt::build_pair(tp::session,
			jt::build_string(s->id)));
		ev.push_back(jt::build_pair("exit", jt::build_number(
			static_cast<double>(s->exit_code))));
		log_event(jt::build_object(ev), s.get());
	}
	s->log.close();
	std::erase(reaping, s);
}

// end-session: the parent answers, closes the input of the child and keeps
// the entry until the child exits, so its exit code reaches the log.
void tgf_serve_state::end_session(const std::shared_ptr<tgf_child>& s,
	tref id)
{
	if (!s || s->ended) return;
	s->ended = true;
	tref resp = serve_quit_response(id);
	s->log_write(line_log::text("out", jt::get(resp).to_str()));
	if (tgf_session_relay* r = s->relay) {
		r->send(resp);
		r->close_after_flush();
	}
	log_event(line_log::session_event(tp::end_session, s->id), s.get());
	// Closing the write end hands the child an end of input, so its JSON
	// loop returns without a quit of its own.
	error_code ec;
	s->to_child.close(ec);
	// A child that does not exit within a short time is stopped.
	s->start_end_timer();
}

void tgf_serve_state::reap_children() {
#ifdef _WIN32
	// The idle tick polls each process handle, which is the only wait a
	// Windows child gives without a second thread.
	auto exited = [](const std::shared_ptr<tgf_child>& s) {
		return s->process && ::WaitForSingleObject(s->process, 0)
			== WAIT_OBJECT_0;
	};
	std::vector<std::shared_ptr<tgf_child>> dead;
	for (auto& kv : sessions) if (exited(kv.second)) dead.push_back(kv.second);
	// shutdown_session reads the exit code before it closes the handle.
	for (auto& s : dead) shutdown_session(s);
	for (auto& s : std::vector(reaping)) {
		if (!exited(s)) continue;
		DWORD code = 0;
		if (::GetExitCodeProcess(s->process, &code)) {
			s->exit_code = static_cast<int>(code);
			s->have_exit_code = true;
		}
		::CloseHandle(s->process);
		s->process = nullptr;
		s->end_timer.cancel();
		finish_child(s);
	}
#else
	reap_posted = false;
	for (const auto& e : std::exchange(pending_exits, {}))
		handle_exit(e.seq, e.code);
#endif
}

#ifndef _WIN32
void tgf_serve_state::handle_exit(uint64_t seq, int code) {
	std::shared_ptr<tgf_child> found;
	for (auto& kv : sessions)
		if (kv.second->seq == seq) { found = kv.second; break; }
	for (auto& r : reaping)
		if (!found && r->seq == seq) found = r;
	if (!found) return;
	found->exit_code = code;
	found->have_exit_code = true;
	// The spawner reaped the child, so do not signal it again.
	found->pid = -1;
	if (found->shutting_down) {
		found->end_timer.cancel();
		finish_child(found);
	} else shutdown_session(found);
}

diagnostics::result<void> tgf_serve_state::start_spawner() {
	diagnostics::result<void> res;
	int sv[2] = { -1, -1 };
	if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
		add_session_start_error(res.report(), static_cast<int_t>(errno));
		return res;
	}
	std::cout.flush();
	const pid_t pid = ::fork();
	if (pid < 0) {
		const int_t error_number = static_cast<int_t>(errno);
		::close(sv[0]);
		::close(sv[1]);
		add_session_start_error(res.report(), error_number);
		return res;
	}
	if (pid == 0) {
		::close(sv[0]);
		spawner_run(opt, sv[1]);
	}
	::close(sv[1]);
	::fcntl(sv[0], F_SETFD, FD_CLOEXEC);
	spawner_fd = sv[0];
	spawner_pid = pid;
	return std::move(res).with_value();
}

bool tgf_serve_state::read_spawner(spawn_frame& f) {
	if (spawner_gone) return false;
	if (receive_fd_frame(spawner_fd, frame_bytes(f), 0).has_value())
		return true;
	on_spawner_gone();
	return false;
}

diagnostics::result<tgf_serve_state::spawned>
tgf_serve_state::spawn_child(const std::string& id, std::span<const int> fds)
{
	diagnostics::result<spawned> res;
	if (spawner_gone || id.size() > spawn_id_max) {
		res.error(diagnostics::code::runtime_error,
			parser_strings::messages::session_start_failed);
		return res;
	}
	spawn_frame f;
	f.kind = spawn_kind::start;
	f.seq = ++last_seq;
	f.id_size = static_cast<uint32_t>(id.size());
	std::copy(id.begin(), id.end(), f.id.begin());
	if (!send_fd_frame(spawner_fd, frame_bytes(f), fds).has_value()) {
		on_spawner_gone();
		res.error(diagnostics::code::runtime_error,
			parser_strings::messages::session_start_failed);
		return res;
	}
	for (spawn_frame r; read_spawner(r); ) {
		if (r.kind == spawn_kind::exited) {
			pending_exits.push_back({ r.seq, r.value });
			if (io && !reap_posted) {
				reap_posted = true;
				ba::post(*io, [this] { reap_children(); });
			}
			continue;
		}
		if (r.kind != spawn_kind::started || r.seq != f.seq) continue;
		if (r.pid > 0)
			return std::move(res).with_value(spawned{ r.pid, r.seq });
		add_session_start_error(res.report(), static_cast<int_t>(r.value));
		return res;
	}
	res.error(diagnostics::code::runtime_error,
		parser_strings::messages::session_start_failed);
	return res;
}

void tgf_serve_state::spawner_signal(uint64_t seq, int sig) {
	if (spawner_gone || seq == 0) return;
	spawn_frame f;
	f.kind = spawn_kind::signal;
	f.seq = seq;
	f.value = sig;
	if (!send_fd_frame(spawner_fd, frame_bytes(f), {}).has_value())
		on_spawner_gone();
}

void tgf_serve_state::wait_exit(tgf_child& s) {
	for (auto it = pending_exits.begin(); it != pending_exits.end(); ++it)
		if (it->seq == s.seq) {
			s.exit_code = it->code;
			s.have_exit_code = true;
			pending_exits.erase(it);
			return;
		}
	for (spawn_frame r; read_spawner(r); ) {
		if (r.kind != spawn_kind::exited) continue;
		if (r.seq != s.seq) {
			pending_exits.push_back({ r.seq, r.value });
			continue;
		}
		s.exit_code = r.value;
		s.have_exit_code = true;
		return;
	}
}

// A blocking read of a session start can take a frame before the watch,
// so the read waits for no frame here.
void tgf_serve_state::drain_spawner() {
	for (;;) {
		if (spawner_gone) break;
		pollfd p{ spawner_fd, POLLIN, 0 };
		if (::poll(&p, 1, 0) <= 0) break;
		spawn_frame f;
		if (!read_spawner(f)) break;
		if (f.kind == spawn_kind::exited)
			pending_exits.push_back({ f.seq, f.value });
	}
	reap_children();
}

void tgf_serve_state::watch_spawner() {
	if (!spawner_watch || spawner_gone) return;
	spawner_watch->async_wait(child_pipe::wait_read, [this](error_code ec) {
		if (ec || spawner_gone) return;
		drain_spawner();
		watch_spawner();
	});
}

// The running sessions keep their pipes. Only a new session needs the
// spawner.
void tgf_serve_state::on_spawner_gone() {
	if (spawner_gone) return;
	spawner_gone = true;
	report.error(diagnostics::code::runtime_error,
		parser_strings::messages::spawner_exited);
	log_event(jt::build_object(line_log::event_base(
		parser_strings::messages::spawner_exit_event)), nullptr);
	for (auto& kv : sessions) kv.second->pid = -1;
	for (auto& r : std::vector(reaping)) {
		r->pid = -1;
		r->end_timer.cancel();
		finish_child(r);
	}
	if (spawner_pid > 0 && ::waitpid(spawner_pid, nullptr, WNOHANG)
			== spawner_pid) spawner_pid = -1;
}

void tgf_serve_state::close_spawner() {
	if (spawner_watch) {
		error_code ec;
		spawner_watch->close(ec);
		spawner_watch.reset();
	} else if (spawner_fd >= 0) ::close(spawner_fd);
	spawner_fd = -1;
	if (spawner_pid <= 0) return;
	int status = 0;
	while (::waitpid(spawner_pid, &status, 0) < 0 && errno == EINTR) {}
	spawner_pid = -1;
}
#endif

void tgf_serve_state::start_idle_timer() {
	if (idle_tick_running || !idle_timer) return;
	idle_tick_running = true;
	idle_timer->expires_after(std::chrono::milliseconds(serve_tick_ms));
	idle_timer->async_wait([this](error_code ec) {
		idle_tick_running = false;
		if (ec) return;
#ifdef _WIN32
		reap_children();
#else
		// The watch of the control socket can miss a frame.
		drain_spawner();
#endif
		check_idle();
		// No session means no tick; the next session arms it again.
		if (!sessions.empty() || !reaping.empty()) start_idle_timer();
	});
}

void tgf_serve_state::check_idle() {
	if (opt.idle_timeout_minutes == 0) return;
	auto now = std::chrono::steady_clock::now();
	auto limit = std::chrono::minutes(opt.idle_timeout_minutes);
	std::vector<std::shared_ptr<tgf_child>> dead;
	for (auto& kv : sessions) {
		auto& s = kv.second;
		if (s->ended) continue;
		// A request that waits on the child measures the idle time
		// from the last child output, so a hung child is ended too.
		auto ref = s->open_requests != 0 ? s->last_child_output
			: s->last_activity;
		if (now - ref >= limit) dead.push_back(s);
	}
	for (auto& s : dead) {
		log_event(line_log::session_event("idle-timeout", s->id), s.get());
		shutdown_session(s);
	}
}

void tgf_child::start_read() {
	auto self = shared_from_this();
	from_child.async_read_some(ba::buffer(read_buf),
		[self](error_code ec, size_t n) { self->on_read(ec, n); });
}

void tgf_child::on_read(error_code ec, size_t n) {
	if (ec) { st->shutdown_session(shared_from_this()); return; }
	if (ended) {
		// end-session closed the child input, but a pending answer may
		// still be in the pipe. Drain and discard it so the child never
		// blocks on a full pipe and the session leaves the table.
		feed_lines(line, dropping, st->opt.max_answer,
			read_buf.data(), n, [](std::string&) {}, [](std::string&) {});
	} else {
		feed_lines(line, dropping, st->opt.max_answer,
			read_buf.data(), n,
			[this](std::string& l) { deliver(std::move(l)); },
			[this](std::string&) {
				st->shutdown_session(shared_from_this());
			});
	}
	// The answers are relayed and logged, so no JSON tref is left.
	jt::gc_if_grown();
	if (!shutting_down) start_read();
}

void tgf_child::start_stderr_read() {
	if (ended) return;
	auto self = shared_from_this();
	child_stderr.async_read_some(ba::buffer(err_buf),
		[self](error_code ec, size_t n) { self->on_stderr_read(ec, n); });
}

void tgf_child::on_stderr_read(error_code ec, size_t n) {
	if (ec) return;
	// A long line logs its first bytes and drops its tail.
	auto log_line = [this](std::string& l) {
		log_write(line_log::text("stderr", l));
	};
	// A Windows child ends its lines with CR LF.
	feed_lines(err_line, err_dropping, st->opt.max_stderr_line,
		err_buf.data(), n, [&log_line](std::string& l) {
			if (!l.empty() && l.back() == '\r') l.pop_back();
			log_line(l);
		}, log_line);
	if (!ended) start_stderr_read();
}

void tgf_child::deliver(std::string l) {
	last_activity = std::chrono::steady_clock::now();
	last_child_output = last_activity;
	if (open_requests > 0) --open_requests;
	update_read_state();
	bool close_after = false;
	if (quit_pending) {
		if (quit_wait > 0) --quit_wait;
		if (quit_wait == 0) { quit_pending = false; close_after = true; }
	}
	log_write(line_log::text("out", l));
	if (tgf_session_relay* r = relay) {
		r->send_text(l);
		if (close_after) r->close_after_flush();
		return;
	}
	// The client is gone: keep the line for the next attach.
	detached_bytes += l.size() + 1;
	detached.push_back(std::move(l));
	size_t dropped = 0;
	while (detached_bytes > st->opt.detached_buffer && !detached.empty()) {
		detached_bytes -= detached.front().size() + 1;
		detached.erase(detached.begin());
		++dropped;
	}
	if (dropped) {
		trefs ev = line_log::event_base("dropped-buffer-lines");
		ev.push_back(jt::build_pair(tp::session, jt::build_string(id)));
		ev.push_back(jt::build_pair("count", jt::build_number(
			static_cast<double>(dropped))));
		st->log_event(jt::build_object(ev), this);
	}
}

void tgf_child::attach(tgf_session_relay* r) {
	relay = r;
	if (read_paused && r->out) r->out->pause_read(true);
	last_activity = std::chrono::steady_clock::now();
	if (detached.empty()) return;
	for (auto& l : detached) r->send_text(l);
	detached.clear();
	detached_bytes = 0;
}

void tgf_child::send_to_child(std::string text) {
	if (ended) return;
	out_bytes += text.size();
	out.push_back(std::move(text));
	if (out.size() == 1) write_next();
	update_read_state();
}

// A client that sends faster than the child reads waits, so the queue of
// the child stays bounded.
void tgf_child::update_read_state() {
	const bool full = open_requests >= st->opt.max_open_requests
		|| out_bytes >= st->opt.max_line;
	if (full == read_paused) return;
	read_paused = full;
	if (relay && relay->out) relay->out->pause_read(full);
}

void tgf_child::write_next() {
	if (ended || out.empty()) return;
	auto self = shared_from_this();
	ba::async_write(to_child, ba::buffer(out.front()),
		[self](error_code ec, size_t) {
			if (ec) {
				self->st->shutdown_session(self);
				return;
			}
			self->out_bytes -= self->out.front().size();
			self->out.pop_front();
			self->update_read_state();
			self->write_next();
		});
}

// Stop a child that does not exit after end-session.
void tgf_child::start_end_timer() {
	end_timer.expires_after(
		std::chrono::seconds(st->opt.end_timeout_seconds));
	auto self = shared_from_this();
	end_timer.async_wait([self](error_code ec) {
		if (ec) return;
		if (!self->shutting_down) {
			self->st->shutdown_session(self);
			return;
		}
		// The child ignored the end: force it, and the reap writes the exit.
#ifdef _WIN32
		if (self->process) ::TerminateProcess(self->process, 1);
#else
		if (self->pid > 0) self->st->spawner_signal(self->seq, SIGKILL);
#endif
	});
}

static diagnostics::result<int> serve_run_impl(const serve_options& opt)
{
	diagnostics::result<int> res;
	if (!opt.evaluator) {
		res.error(diagnostics::code::invalid_argument,
			parser_strings::messages::session_start_failed);
		return res;
	}
	tgf_serve_state state(opt);
	// with no home folder the user names a log folder or turns logs off
	if (state.report.has_error()) {
		res.report().append(std::move(state.report));
		return res;
	}
#ifndef _WIN32
	if (auto started = state.start_spawner(); !started.has_value()) {
		res.report().append(std::move(started).report());
		return res;
	}
#endif
	line_server_options o;
	// the caller checks the range of the port
	o.listen = { { .kind = line_transport_kind::tcp,
		.port = static_cast<uint16_t>(opt.port), .secure = opt.tls } };
	if (opt.ws_port) o.listen.push_back({
		.kind = line_transport_kind::websocket,
		.port = static_cast<uint16_t>(*opt.ws_port), .secure = opt.tls });
	// Any web page can reach this local port. The empty allowlist refuses
	// every browser Origin to protect the sessions.
	o.allowed_origins = opt.allowed_origins;
	o.tls_cert_file = opt.tls_cert_file;
	o.tls_key_file = opt.tls_key_file;
	// The relay counts the children, so a connection is no session.
	o.max_sessions = std::numeric_limits<size_t>::max();
	// The relay ends an idle child, also one with no client.
	o.idle_timeout_seconds = 0;
	o.max_line = opt.max_line;
	o.write_timeout_seconds = opt.write_timeout_seconds;
	o.first_line_timeout_seconds = opt.first_line_timeout_seconds;
	o.max_pending = opt.max_pending;
	o.log_dir = state.log_dir;
	o.json = opt.json;
	o.debug_sessions = opt.debug_sessions;
	o.handler_logs = true;
	o.make_handler = [&state](const line_session&) {
		state.bind_io();
		return std::make_unique<tgf_session_relay>(state);
	};
	o.on_stop = [&state] { state.stop(); };
#ifdef _WIN32
	// A JSON line ends with LF only, as format::json::write_line writes it.
	if (opt.json) ::_setmode(::_fileno(stdout), _O_BINARY);
#endif
	o.on_output = [](std::string_view line) {
		std::cout << line << std::endl;
	};
	auto run = line_server_run(o);
	const std::optional<int> value = run.has_value()
		? std::optional<int>(run.value()) : std::nullopt;
	res.report().append(std::move(run).report());
	res.report().append(std::move(state.report));
	if (value && !res.report().has_error()) res.emplace(*value);
	return res;
}

diagnostics::result<int> tgf_serve_run(const serve_options& opt)
{
	diagnostics::result<int> res;
	try {
		return serve_run_impl(opt);
	} catch (const std::exception&) {
		res.error(diagnostics::code::runtime_error,
			parser_strings::messages::serve_failed);
		return res;
	} catch (...) {
		res.error(diagnostics::code::runtime_error,
			parser_strings::messages::serve_failed);
		return res;
	}
}

} // namespace idni
