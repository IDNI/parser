// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Shared fixture for the tgf serve and connect tests. Every platform runs
// `tgf serve --json --port 0` as a process and reads the port from its listening
// line, then connects with a plain socket.

#ifndef __IDNI__PARSER__TESTS__TGF_SERVE_TEST_FIXTURE_H__
#define __IDNI__PARSER__TESTS__TGF_SERVE_TEST_FIXTURE_H__

#include "../quiet_doctest.h"
#include "../src/utility/environment.h"
#include "tgf/tgf_cli.h"
#include "format/json/json.h"
#include "tgf_serve_process.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace tgf_serve_test {

inline std::string grammar_path() {
	return std::string(PROJECT_SOURCE_DIR) + "/tests/fixtures/tiny.tgf";
}

// The options of an evaluator in a test: JSON output, terminal colors and
// the path restriction of a server session.
inline idni::tgf_repl_options repl_options(bool json = true,
	bool colors = true, bool no_server_paths = false)
{
	idni::tgf_repl_options opt;
	opt.json = json;
	opt.colors = colors;
	opt.no_server_paths = no_server_paths;
	return opt;
}

// The path of the program @p name. ctest passes it in the variable @p env,
// so a Windows backslash needs no escaping; the build path is the fallback.
inline std::string program_path(const char* env, const std::string& name) {
	auto path = idni::env_value(env);
	REQUIRE(path.has_value());
	if (path.value() && !path.value()->empty()) return *path.value();
#ifdef _WIN32
	return std::string(PROJECT_BINARY_DIR) + "/" + name + ".exe";
#else
	return std::string(PROJECT_BINARY_DIR) + "/" + name;
#endif
}

inline std::string tgf_binary_path() {
	return program_path("TGF_BINARY_PATH", "tgf");
}

inline std::string tgf_connect_binary_path() {
	return program_path("TGF_CONNECT_BINARY_PATH", "tgf-connect");
}

inline std::string test_child_binary_path() {
	return program_path("TGF_TEST_CHILD_PATH", "tgf_serve_test_child");
}

// A server on a free port, started as a real process. @p grammar
// overrides the shared fixture path, so a test can start a server from
// its own copy of a grammar file. @p binary overrides the tgf binary.
struct serve_fixture {
	serve_fixture(size_t max_sessions = 16,
		size_t max_line = 16777216,
		const std::string& log_dir = "", bool no_log = true,
		const std::string& grammar = "",
		const std::vector<std::string>& extra = {},
		const std::string& binary = "")
	{
		std::vector<std::string> args;
		args.push_back(grammar.empty() ? grammar_path() : grammar);
		args.push_back("serve");
		args.push_back("--json");
		args.push_back("--port");
		args.push_back("0");
		args.push_back("--max-sessions");
		args.push_back(std::to_string(max_sessions));
		args.push_back("--max-line");
		args.push_back(std::to_string(max_line));
		if (!log_dir.empty()) {
			args.push_back("--log-dir");
			args.push_back(log_dir);
		}
		if (no_log) args.push_back("--no-log");
		for (const auto& a : extra) args.push_back(a);
		REQUIRE(proc.start(binary.empty() ? tgf_binary_path() : binary,
			args));
		const bool websocket = std::any_of(extra.begin(), extra.end(),
			[](const auto& arg) {
				return arg == "--ws-port" || arg.starts_with("--ws-port=");
			});
		for (size_t i = 0; i < (websocket ? 2u : 1u); ++i) {
			std::string line;
			REQUIRE(proc.read_stdout_line(line, 30000));
			listening_lines.push_back(line);
			auto v = idni::format::json::tree::get(std::string_view(line));
			REQUIRE(v.has_value());
			using tree = idni::format::json::tree;
			idni::tref l = tree::get(v.value()).find("listening");
			REQUIRE(l != nullptr);
			idni::tref p = tree::get(l).find("port");
			idni::tref k = tree::get(l).find("kind");
			REQUIRE(p != nullptr);
			REQUIRE(k != nullptr);
			REQUIRE(tree::get(p).get_number() > 0);
			REQUIRE(tree::get(p).get_number() <= 65535);
			const auto bound = static_cast<uint16_t>(tree::get(p).get_number());
			if (tree::get(k).get_string() == "tcp") port = bound;
			else if (tree::get(k).get_string() == "websocket") ws_port = bound;
			else FAIL("unexpected listener kind");
		}
		REQUIRE(port != 0);
		if (websocket) REQUIRE(ws_port != 0);
	}

	uint16_t bound_port() const { return port; }
	uint16_t websocket_port() const { return ws_port; }

	child_process proc;
	uint16_t port = 0;
	uint16_t ws_port = 0;
	std::vector<std::string> listening_lines;
};

using jt = idni::format::json::tree;

// Parse one response line. A handle holds it, so a later gc keeps it.
inline idni::htref parse_line(const std::string& line) {
	auto p = jt::get(std::string_view(line));
	REQUIRE(p.has_value());
	return jt::geth(p.value());
}

// The member @p key of the object @p o, or nullptr when it is absent.
inline const jt* member(const jt& o, std::string_view key) {
	idni::tref m = o.find(key);
	return m ? &jt::get(m) : nullptr;
}
inline const jt* member(const jt* o, std::string_view key) {
	return o ? member(*o, key) : nullptr;
}
inline const jt* member(const idni::htref& o, std::string_view key) {
	return member(jt::get(o), key);
}

// True when a report node or one of its children has the key @p key.
inline bool json_node_has_key(const jt& node, const std::string& key) {
	std::vector<const jt*> pending{ &node };
	while (!pending.empty()) {
		const jt& current = *pending.back();
		pending.pop_back();
		if (auto k = member(current, "key"); k && k->is_string()
				&& k->get_string() == key) return true;
		if (auto ch = member(current, "children"); ch && ch->is_array())
			for (const jt& c : ch->children_trees())
				pending.push_back(&c);
	}
	return false;
}

// True when the report of @p resp, or of one of its eval results, holds
// the key @p key.
inline bool report_contains_key(const jt& resp, const std::string& key) {
	auto has_key = [&key](const jt& rep) {
		auto nodes = member(rep, "nodes");
		if (!nodes || !nodes->is_array()) return false;
		for (const jt& n : nodes->children_trees())
			if (json_node_has_key(n, key)) return true;
		return false;
	};
	if (auto rep = member(resp, "report"); rep && has_key(*rep))
		return true;
	// An eval response carries the report of each statement.
	if (auto res = member(resp, "results"); res && res->is_array())
		for (const jt& e : res->children_trees())
			if (auto rep = member(e, "report"); rep && has_key(*rep))
				return true;
	return false;
}
inline bool report_contains_key(const idni::htref& resp,
	const std::string& key)
{
	return report_contains_key(jt::get(resp), key);
}

// A unique temporary directory, so the log test works on both platforms.
inline std::string make_temp_dir(const std::string& prefix) {
#ifdef _WIN32
	char buf[MAX_PATH] = {};
	::GetTempPathA(MAX_PATH, buf);
	std::string base(buf);
	// Forward slashes avoid the TGF string escape on a later load.
	for (auto& c : base) if (c == '\\') c = '/';
	std::string path = base + prefix
		+ std::to_string(::GetCurrentProcessId());
	::_mkdir(path.c_str());
	return path;
#else
	std::string tmpl = "/tmp/" + prefix + "XXXXXX";
	REQUIRE(::mkdtemp(tmpl.data()) != nullptr);
	return tmpl;
#endif
}

#ifndef _WIN32
// A FIFO for the hold command of the test child, which waits until
// release(). The end of this object ends the wait too, so a failed test
// leaves no child that waits.
struct child_hold {
	child_hold() : dir(make_temp_dir("tgf_serve_hold_")),
		fifo(dir + "/release")
	{
		REQUIRE(::mkfifo(fifo.c_str(), 0600) == 0);
		fd = ::open(fifo.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
		REQUIRE(fd >= 0);
	}
	~child_hold() {
		if (fd >= 0) ::close(fd);
		std::error_code ec;
		std::filesystem::remove_all(dir, ec);
	}
	child_hold(const child_hold&) = delete;
	child_hold& operator=(const child_hold&) = delete;
	std::string request(int id) const {
		return "{\"id\":" + std::to_string(id)
			+ ",\"cmd\":\"hold\",\"fifo\":\"" + fifo + "\"}";
	}
	void release() { REQUIRE(::write(fd, "\n", 1) == 1); }
private:
	std::string dir, fifo;
	int fd = -1;
};
#endif

} // namespace tgf_serve_test

#endif // __IDNI__PARSER__TESTS__TGF_SERVE_TEST_FIXTURE_H__
