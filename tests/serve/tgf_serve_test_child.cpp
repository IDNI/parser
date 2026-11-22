// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// A tgf serve for the tests with extra commands of the session child.

// Usage: <grammar> serve [--json] [--no-log] [--debug-sessions] [--log-dir
// DIR] [--port N] [--max-sessions N] [--max-line N] [--max-open-requests N]
// [--max-stderr-line N] [--end-timeout N]

#include "tgf/tgf_cli.h"
#include "tgf/tgf_serve.h"
#include "format/json/json.h"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <iostream>
#include <string>
#include <string_view>

using namespace idni;
using jt = format::json::tree;

static tref ok_answer(tref q, const char* cmd) {
	tref id = jt::get(q).find("id");
	return jt::build_object({ jt::build_pair("id", id ? id : jt::_null()),
		jt::build_pair("cmd", jt::build_string(cmd)),
		jt::build_pair("status", jt::build_string("ok")) });
}

// A long stderr line and a short one, for the stderr limit of the server.
// With "crlf" the lines end with CR LF, as on Windows.
static tref stderr_lines(tref q) {
	tref n = jt::get(q).find("bytes");
	if (!n || !jt::get(n).is_number()) return nullptr;
	tref crlf = jt::get(q).find("crlf");
	const std::string end = crlf && jt::get(crlf).is_bool()
		&& jt::get(crlf).get_bool() ? "\r\n" : "\n";
	std::string text(static_cast<size_t>(jt::get(n).get_number()), 'x');
	text += end + "short" + end;
	for (size_t at = 0; at != text.size(); ) {
		const ssize_t w = ::write(STDERR_FILENO, text.data() + at,
			text.size() - at);
		if (w < 0 && errno == EINTR) continue;
		if (w < 0) return nullptr;
		at += static_cast<size_t>(w);
	}
	return ok_answer(q, "stderr");
}

// The child waits for a byte or the end of the FIFO, so the test decides
// when the child reads its next request.
static tref hold(tref q) {
	const std::string* fifo = format::json::string_member(q, "fifo");
	if (!fifo) return nullptr;
	const int fd = ::open(fifo->c_str(), O_RDONLY);
	if (fd < 0) return nullptr;
	char c = 0;
	while (::read(fd, &c, 1) < 0 && errno == EINTR) {}
	::close(fd);
	return ok_answer(q, "hold");
}

// Then only the SIGKILL of the server stops the child.
static tref ignore_term(tref q) {
	std::signal(SIGTERM, SIG_IGN);
	return ok_answer(q, "ignore-term");
}

static tref child_command(tref q) {
	const std::string* cmd = format::json::string_member(q, "cmd");
	if (!cmd) return nullptr;
	if (*cmd == "stderr") return stderr_lines(q);
	if (*cmd == "hold") return hold(q);
	if (*cmd == "ignore-term") return ignore_term(q);
	return nullptr;
}

int main(int argc, char** argv) {
	if (argc < 3 || std::string_view(argv[2]) != "serve") return 2;
	serve_options opt;
	for (int i = 3; i < argc; ++i) {
		const std::string_view a = argv[i];
		const bool has_value = i + 1 < argc;
		if (a == "--json") opt.json = true;
		else if (a == "--no-log") opt.no_log = true;
		else if (a == "--debug-sessions") opt.debug_sessions = true;
		else if (a == "--log-dir" && has_value) opt.log_dir = argv[++i];
		else if (a == "--port" && has_value)
			opt.port = std::stoul(argv[++i]);
		else if (a == "--max-sessions" && has_value)
			opt.max_sessions = std::stoul(argv[++i]);
		else if (a == "--max-line" && has_value)
			opt.max_line = std::stoul(argv[++i]);
		else if (a == "--max-stderr-line" && has_value)
			opt.max_stderr_line = std::stoul(argv[++i]);
		else if (a == "--max-open-requests" && has_value)
			opt.max_open_requests = std::stoul(argv[++i]);
		else if (a == "--end-timeout" && has_value)
			opt.end_timeout_seconds = std::stoul(argv[++i]);
		else {
			std::cerr << "unknown argument: " << a << "\n";
			return 2;
		}
	}
	tgf_repl_evaluator re(argv[1]);
	opt.evaluator = &re;
	opt.child_command = child_command;
	auto r = tgf_serve_run(opt);
	tgf_repl_evaluator_base::print_report(r.report(), opt.json, false);
	return r.has_value() ? r.value() : 1;
}
