// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for `tgf connect`: a remote evaluator against a server. The text
// output is compared with the local REPL renderer.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "serve/tgf_serve_test_fixture.h"
#include "../src/tgf/tgf_cli.h"
#include "../src/tgf/tgf_connect.h"
#include "../src/tgf/tgf_serve.h"
#include "../src/tgf/repl_client_evaluator.h"
#include "format/json/json.h"
#include "net/line_test_peer.h"
#include "net/line_transport.h"
#include "utility/repl_client_evaluator_base.h"

#include <chrono>
#include <deque>
#include <memory>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

// The dep script ships headers only, so Boost.System must stay header-only.
#ifndef BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_ERROR_CODE_HEADER_ONLY
#endif
#ifndef BOOST_SYSTEM_HEADER_ONLY
#define BOOST_SYSTEM_HEADER_ONLY
#endif

#include <boost/asio.hpp>
#include <boost/asio/ip/tcp.hpp>

using namespace idni;
using namespace idni::format;
using tgf_serve_test::grammar_path;
using tgf_serve_test::member;
using tgf_serve_test::parse_line;
using tgf_serve_test::repl_options;
using tgf_serve_test::serve_fixture;
using jt = idni::format::json::tree;

namespace ba = boost::asio;
using ba::ip::tcp;
using boost::system::error_code;

static std::string write_temp_grammar(const std::string& text) {
	std::string dir = tgf_serve_test::make_temp_dir("tgf_connect_");
	std::string path = dir + "/g.tgf";
	std::ofstream f(path, std::ios::binary);
	f << text;
	f.close();
	return path;
}

static void remove_temp_grammar(const std::string& path) {
	std::filesystem::remove_all(std::filesystem::path(path).parent_path());
}

// The text the local REPL prints for the last of @p srcs, with or
// without colors. The remote text must match it byte for byte. The caller
// passes the same commands in the same order as the session, so a command
// that adds productions to the grammar sees them too.
static std::string local_text(const std::string& grammar,
	const std::vector<std::string>& srcs, bool colors = false)
{
	tgf_repl_evaluator local(grammar, repl_options(false, colors));
	eval_result last;
	for (const auto& src : srcs) {
		last = local.run(src);
		REQUIRE_FALSE(last.results.empty());
	}
	std::ostringstream os;
	local.render_text(last.results.front(), os);
	return os.str();
}

// The client options for @p target, attached to @p session when it is
// not empty.
static connect_options client_of(connect_target target,
	const std::string& session = "")
{
	connect_options c;
	c.target = std::move(target);
	if (!session.empty()) c.open_fields = jt::geth(jt::build_object({
		jt::build_pair("session", jt::build_string(session)) }));
	return c;
}

// A client connected to the test server on 127.0.0.1.
static bool open_local(repl_client_evaluator& remote, uint16_t port,
	const std::string& session)
{
	return remote.open_session(client_of({ .kind = line_transport_kind::tcp,
		.host = "127.0.0.1", .port = port }, session));
}

struct line_capture_peer {
	bool received = false;
	std::string request;
	// The peer comes after the fields that its thread writes, so it ends first.
	line_test::one_peer<tcp::acceptor> peer{ tcp::endpoint(tcp::v4(), 0) };
	uint16_t port = peer.acceptor.local_endpoint().port();

	line_capture_peer() {
		peer.start([this](tcp::socket& sock) {
			ba::streambuf buf;
			auto read_line = [&sock, &buf](std::string& line) {
				error_code read_ec;
				ba::read_until(sock, buf, '\n', read_ec);
				if (read_ec) return false;
				std::istream in(&buf);
				return static_cast<bool>(std::getline(in, line));
			};
			auto write_line = [&sock](const std::string& line) {
				error_code write_ec;
				ba::write(sock, ba::buffer(line), write_ec);
				return !write_ec;
			};
			std::string first;
			if (!read_line(first)) return;
			std::ostringstream hello;
			format::json::write_line(jt::build_object({
				jt::build_pair("hello", jt::build_object({
					jt::build_pair("session", jt::build_string("capture")) })),
				jt::build_pair("state", jt::build_object({})) }), hello);
			if (!write_line(hello.str())) return;
			if (!read_line(request)) return;
			received = true;
			std::ostringstream response;
			format::json::write_line(jt::build_object({
				jt::build_pair("status", jt::build_string("error")) }),
				response);
			write_line(response.str());
		});
	}

	void join() { peer.wait(); }
};

static std::string report_text(const diagnostics::report& rep) {
	std::ostringstream os;
	rep.print(os, term::colors(false));
	return os.str();
}

static bool report_has_remote_tls_refusal(const diagnostics::report& rep) {
	return report_text(rep).find(parser_strings::messages::net_remote_serve_needs_tls)
		!= std::string::npos;
}

static const htref& bad_attach_session_fields() {
	static const htref fields = jt::geth(jt::build_object({
		jt::build_pair("session",
			jt::build_string(std::string(32, '0'))) }));
	return fields;
}

static tgf_connect_options connect_opt(connect_target target) {
	tgf_connect_options opt;
	opt.client.target = std::move(target);
	opt.client.open_fields = bad_attach_session_fields();
	opt.status = false;
	return opt;
}

TEST_SUITE("connect: require tls for a remote host") {
	using msg = parser_strings::messages;
	constexpr const char* remote_host = "192.0.2.1";

	TEST_CASE("plain remote host needs tls") {
		tgf_connect_options opt;
		opt.client.target = { .kind = line_transport_kind::tcp,
			.host = remote_host, .port = 1 };
		auto r = tgf_connect_run(opt);
		CHECK_FALSE(r.has_value());
		CHECK(report_text(r.report()).find(msg::net_remote_serve_needs_tls)
			!= std::string::npos);
	}

	TEST_CASE("tgf:// remote address needs tls") {
		auto t = parse_connect_iri("tgf://192.0.2.1:1");
		REQUIRE(t.has_value());
		tgf_connect_options opt;
		opt.client.target = std::move(t).value();
		auto r = tgf_connect_run(opt);
		CHECK_FALSE(r.has_value());
		CHECK(report_text(r.report()).find(msg::net_remote_serve_needs_tls)
			!= std::string::npos);
	}

	TEST_CASE("loopback names pass the check") {
		serve_fixture f;
		for (const char* host : { "127.0.0.1", "localhost", "::1" }) {
			CAPTURE(host);
			auto ok = tgf_connect_run(connect_opt({ .kind =
				line_transport_kind::tcp, .host = host,
				.port = f.bound_port() }));
			CHECK_FALSE(report_has_remote_tls_refusal(ok.report()));
		}
		auto bad = tgf_connect_run(connect_opt({ .kind =
			line_transport_kind::tcp, .host = remote_host, .port = 1 }));
		CHECK_FALSE(bad.has_value());
		CHECK(report_has_remote_tls_refusal(bad.report()));
	}

	TEST_CASE("ws:// remote address needs tls") {
		auto t = parse_connect_iri("ws://192.0.2.1:1/");
		REQUIRE(t.has_value());
		auto r = tgf_connect_run(connect_opt(std::move(t).value()));
		CHECK_FALSE(r.has_value());
		CHECK(report_has_remote_tls_refusal(r.report()));
	}

	TEST_CASE("tgfs:// to a remote address passes the check") {
		auto secure = parse_connect_iri("tgfs://192.0.2.1:1");
		REQUIRE(secure.has_value());
		tgf_connect_options opt = connect_opt(std::move(secure).value());
		opt.client.limits.connect_timeout_seconds = 2;
		auto ok = tgf_connect_run(opt);
		CHECK_FALSE(report_has_remote_tls_refusal(ok.report()));
		auto plain = parse_connect_iri("tgf://192.0.2.1:1");
		REQUIRE(plain.has_value());
		auto bad = tgf_connect_run(connect_opt(std::move(plain).value()));
		CHECK_FALSE(bad.has_value());
		CHECK(report_has_remote_tls_refusal(bad.report()));
	}
}

TEST_CASE("connect: grammar, load, parse, quit and attach again") {
	serve_fixture f;

	std::ostringstream sink;
	repl_client_evaluator remote(sink, repl_options(false, false));
	REQUIRE(open_local(remote, f.bound_port(), ""));
	CHECK(remote.session_id().size() == 32);

	// The text of grammar comes from the data and equals the local text.
	sink.str("");
	sink.clear();
	auto gr = remote.eval("grammar");
	REQUIRE(gr.has_value());
	CHECK(gr.value() == 0);
	CHECK(sink.str() == local_text(grammar_path(), { "grammar" }));

	// load reads the file on the client and sends the text.
	// The dead rule gives `unreachable` a production to render, and its
	// char class makes both commands color a nonterminal with TC_CC.
	std::string gpath = write_temp_grammar(
		"@use char classes digit, alpha.\n"
		"start => num.\n"
		"num   => digit+.\n"
		"dead  => alpha.\n");
	sink.str("");
	sink.clear();
	auto lr = remote.eval("load \"" + gpath + "\"");
	REQUIRE(lr.has_value());
	CHECK(lr.value() == 0);
	CHECK(sink.str().find("loaded:") != std::string::npos);

	// The text of parse comes from the data and equals the local text.
	sink.str("");
	sink.clear();
	auto pr = remote.eval("parse \"123\"");
	REQUIRE(pr.has_value());
	CHECK(pr.value() == 0);
	CHECK(sink.str() == local_text(gpath, { "parse \"123\"" }));

	// quit ends the client; the session stays.
	std::string id = remote.session_id();
	sink.str("");
	sink.clear();
	auto qr = remote.eval("quit");
	REQUIRE(qr.has_value());
	CHECK(qr.value() == 1);

	// Attach again with the id, with colors on the client only.
	std::ostringstream sink2;
	repl_client_evaluator remote2(sink2, repl_options(false, true));
	REQUIRE(open_local(remote2, f.bound_port(), id));
	CHECK(remote2.session_id() == id);

	// The production listings carry the nonterminal ids and colors, so the
	// remote text matches the live local REPL text. Colors are on, so a
	// character class nonterminal takes the character class color.
	sink2.str("");
	sink2.clear();
	auto ir = remote2.eval("internal-grammar");
	REQUIRE(ir.has_value());
	CHECK(ir.value() == 0);
	CHECK(sink2.str() == local_text(gpath,
		{ "parse \"123\"", "internal-grammar" }, true));

	sink2.str("");
	sink2.clear();
	auto ig = remote2.eval("igrammar");
	REQUIRE(ig.has_value());
	CHECK(ig.value() == 0);
	CHECK(sink2.str() == local_text(gpath,
		{ "parse \"123\"", "igrammar" }, true));

	sink2.str("");
	sink2.clear();
	auto ur = remote2.eval("unreachable");
	REQUIRE(ur.has_value());
	CHECK(ur.value() == 0);
	CHECK(sink2.str() == local_text(gpath,
		{ "parse \"123\"", "unreachable" }, true));

	sink2.str("");
	sink2.clear();
	auto vr = remote2.eval("version");
	REQUIRE(vr.has_value());
	CHECK(vr.value() == 0);
	CHECK_FALSE(sink2.str().empty());

	remove_temp_grammar(gpath);
}

TEST_CASE("connect: a bad escape is an error and sends nothing") {
	serve_fixture f;
	std::ostringstream sink;
	repl_client_evaluator remote(sink, repl_options(false, false));
	REQUIRE(open_local(remote, f.bound_port(), ""));
	sink.str("");
	sink.clear();
	std::ostringstream err;
	auto old = std::cerr.rdbuf(err.rdbuf());
	auto r = remote.eval("parse \"\\q\"");
	std::cerr.rdbuf(old);
	REQUIRE(r.has_value());
	CHECK(sink.str().empty());
	CHECK_FALSE(err.str().empty());
	// the session still answers in order
	auto v = remote.eval("version");
	REQUIRE(v.has_value());
	CHECK(sink.str().find("version") != std::string::npos);
}

TEST_CASE("internal-grammar text keeps a space terminal") {
	std::string gpath = write_temp_grammar("start => 'a' ' ' word.\n"
		"word => 'b'.\n");
	std::string text = local_text(gpath, { "i" });
	CHECK(text.find("=> 'a' ' ' word(") != std::string::npos);
	remove_temp_grammar(gpath);
}

TEST_CASE("parse tree text quotes a terminal") {
	std::string gpath = write_temp_grammar("start => 'a' ' ' q.\n"
		"q => '\\''.\n");
	std::string text = local_text(gpath, { "parse \"a '\"" });
	CHECK(text.find("'a'[0, 1]") != std::string::npos);
	CHECK(text.find("' '[1, 2]") != std::string::npos);
	CHECK(text.find("'\\''[2, 3]") != std::string::npos);
	remove_temp_grammar(gpath);
}

TEST_CASE("connect: many answers keep the client cache small") {
	serve_fixture f;
	std::string gpath = write_temp_grammar(
		"@use char classes digit, alpha.\n"
		"start => num.\n"
		"num   => digit+.\n"
		"dead  => alpha.\n");
	std::ostringstream sink;
	repl_client_evaluator remote(sink, repl_options(false, true));
	REQUIRE(open_local(remote, f.bound_port(), ""));
	auto lr = remote.eval("load \"" + gpath + "\"");
	REQUIRE(lr.has_value());
	CHECK(lr.value() == 0);
	// Each answer has new nodes, so the cache grows past the gc limit.
	for (size_t i = 0; i != 400; ++i) {
		auto pr = remote.eval("parse \"" + std::to_string(1000 + i)
			+ "\"");
		REQUIRE(pr.has_value());
		CHECK(pr.value() == 0);
	}
	CHECK(format::json::tree::m_size() < 16384);
	// The character class color comes from the state of the client.
	sink.str("");
	sink.clear();
	auto ur = remote.eval("unreachable");
	REQUIRE(ur.has_value());
	CHECK(ur.value() == 0);
	CHECK(sink.str() == local_text(gpath, { "unreachable" }, true));
	remove_temp_grammar(gpath);
}

TEST_CASE("connect --json: hello, load and answers as JSON lines") {
	serve_fixture f;

	std::ostringstream sink;
	repl_client_evaluator remote(sink, repl_options(true, false));
	REQUIRE(open_local(remote, f.bound_port(), ""));
	CHECK(remote.load_grammar(grammar_path()) == cmd_status::ok);
	// The empty line gets no answer, and nothing after quit is sent.
	std::istringstream in(
		"{\"id\":1,\"cmd\":\"version\"}\n"
		"\n"
		"{\"id\":2,\"cmd\":\"quit\"}\n"
		"{\"id\":3,\"cmd\":\"version\"}\n");
	CHECK(remote.run_json(in) == 0);

	std::vector<htref> lines;
	std::istringstream out(sink.str());
	for (std::string l; std::getline(out, l); ) {
		lines.push_back(parse_line(l));
	}
	REQUIRE(lines.size() == 4);
	CHECK(member(lines[0], "hello") != nullptr);
	CHECK(member(lines[1], "status")->get_string() == "ok");
	CHECK(member(lines[2], "id")->get_number() == 1);
	CHECK(member(lines[2], "status")->get_string() == "ok");
	CHECK(member(lines[3], "id")->get_number() == 2);
	CHECK(member(lines[3], "status")->get_string() == "quit");
}

TEST_CASE("connect --json answers a refused line and goes on") {
	serve_fixture f;

	std::ostringstream sink;
	repl_client_evaluator remote(sink, repl_options(true, false));
	REQUIRE(open_local(remote, f.bound_port(), ""));
	CHECK(remote.load_grammar(grammar_path()) == cmd_status::ok);
	// The inner CR fails the line check, so the line is never sent.
	std::istringstream in(
		"a\rb\n"
		"{\"id\":1,\"cmd\":\"version\"}\n");
	CHECK(remote.run_json(in) == 0);

	std::vector<htref> lines;
	std::istringstream out(sink.str());
	for (std::string l; std::getline(out, l); ) {
		lines.push_back(parse_line(l));
	}
	REQUIRE(lines.size() == 4);
	CHECK(member(lines[0], "hello") != nullptr);
	CHECK(member(lines[1], "status")->get_string() == "ok");
	REQUIRE(member(lines[2], "id") != nullptr);
	CHECK(member(lines[2], "id")->is_null());
	CHECK(member(lines[2], "status")->get_string() == "error");
	CHECK(member(lines[3], "id")->get_number() == 1);
	CHECK(member(lines[3], "status")->get_string() == "ok");
}

TEST_CASE("connect --json forwards non-JSON input unchanged") {
	line_capture_peer peer;
	std::ostringstream sink;
	{
		repl_client_evaluator remote(sink, repl_options(true, false));
		REQUIRE(remote.open_session(client_of({
			.kind = line_transport_kind::tcp,
			.host = "127.0.0.1", .port = peer.port })));
		std::istringstream in("not-json\n");
		CHECK(remote.run_json(in) == 0);
	}
	peer.join();
	CHECK(peer.received);
	CHECK(peer.request == "not-json");
}

TEST_CASE("connect --json drops CR at the end of an input line") {
	line_capture_peer peer;
	std::ostringstream sink;
	{
		repl_client_evaluator remote(sink, repl_options(true, false));
		REQUIRE(remote.open_session(client_of({
			.kind = line_transport_kind::tcp,
			.host = "127.0.0.1", .port = peer.port })));
		std::istringstream in("\r\n");
		CHECK(remote.run_json(in) == 0);
	}
	peer.join();
	CHECK_FALSE(peer.received);
}

TEST_CASE("connect: the address argument forms") {
	auto ok = [](const std::string& iri, const std::string& host,
		uint16_t port)
	{
		auto t = parse_connect_iri(iri);
		REQUIRE(t.has_value());
		CHECK(t.value().host == host);
		CHECK(t.value().port == port);
	};
	ok("tgf://localhost:4101", "localhost", 4101);
	ok("tgf://localhost:4101/", "localhost", 4101);
	ok("tgf://localhost", "localhost", 4000);
	ok("localhost:4101", "localhost", 4101);
	ok("localhost", "localhost", 4000);
	ok("127.0.0.1:4101", "127.0.0.1", 4101);
	ok("[::1]:4101", "::1", 4101);
	ok("[::1]", "::1", 4000);
	// a non-ASCII host name: "buecher" with u-umlaut, in UTF-8
	ok("b\xc3\xbc" "cher.example:5000", "b\xc3\xbc" "cher.example", 5000);
	for (const char* bad : { "http://localhost:4000",
		"tgf://localhost:4000/x", "localhost:99999", "localhost:0",
		"localhost:", "tgf://user@localhost", "localhost?a",
		"localhost#a", "::1:4000", "[::1", "[]:4000", "[::1]x",
		"tgf://", "" })
	{
		auto t = parse_connect_iri(bad);
		CHECK_FALSE(t.has_value());
		// The error names the argument.
		if (*bad) CHECK(report_text(t.report()).find(bad)
			!= std::string::npos);
	}
}

TEST_CASE("connect: a host name or an address reaches the server") {
	serve_fixture f;
	for (const char* host : { "localhost", "127.0.0.1" }) {
		std::ostringstream sink;
		repl_client_evaluator remote(sink, repl_options(false, false));
		CHECK(remote.open_session(
			client_of({ .kind = line_transport_kind::tcp,
				.host = host, .port = f.bound_port() })));
		CHECK(remote.session_id().size() == 32);
	}
	for (std::string iri : { "tgf://localhost:", "localhost:",
		"127.0.0.1:" })
	{
		auto t = parse_connect_iri(iri + std::to_string(f.bound_port()));
		REQUIRE(t.has_value());
		std::ostringstream sink;
		repl_client_evaluator remote(sink, repl_options(false, false));
		CHECK(remote.open_session(client_of(t.value())));
	}
}

TEST_CASE("connect: an unknown host gives the resolve error") {
	std::ostringstream sink;
	repl_client_evaluator remote(sink, repl_options(false, false));
	CHECK_FALSE(remote.open_session(
		client_of({ .kind = line_transport_kind::tcp,
			.host = "no-such-host.invalid", .port = 4101 })));
	std::string text = report_text(remote.take_report());
	CHECK(text.find("Could not resolve the server host")
		!= std::string::npos);
	CHECK(text.find("no-such-host.invalid") != std::string::npos);
}

TEST_CASE("connect: the FTXUI REPL path turns tree-lock on before the session") {
	const connect_target nowhere{ .kind = line_transport_kind::tcp,
		.host = "no-such-host.invalid", .port = 4101 };
	for (bool json : { false, true }) {
		CAPTURE(json);
		options_repository repo;
		options_scope scope(repo);
		tree_store_lock = false;
		tgf_connect_options opt;
		opt.client = client_of(nowhere);
		opt.client.json = json;
		opt.client.legacy_repl = false;
		// the session fails, so the lock comes before it
		CHECK(tgf_connect_run(opt).report().has_error());
		CHECK(tree_store_lock == !json);
		if (!json) CHECK(repo.get<bool>("tree-lock"));
		tree_store_lock = false;
	}
}

TEST_CASE("connect: an address argument with --port is an error") {
	tgf_serve_test::child_process proc;
	REQUIRE(proc.start(tgf_serve_test::tgf_binary_path(), {
		"connect", "localhost:4101", "-p", "4101" }));
	std::string all, line;
	while (proc.read_stderr_line(line, 10000)) all += line + "\n";
	CHECK(all.find("either as an address argument") != std::string::npos);
}

TEST_CASE("connect -c false prints a server error without colors") {
	serve_fixture f;
	for (bool colors : { false, true }) {
		tgf_serve_test::child_process proc;
		REQUIRE(proc.start(tgf_serve_test::tgf_binary_path(), {
			"connect", "-p", std::to_string(f.bound_port()),
			"-c", colors ? "true" : "false",
			"--session", std::string(32, '0'), "--legacy-repl" }));
		std::string all, line;
		while (proc.read_stderr_line(line, 10000)) all += line + "\n";
		CHECK(all.find("Unknown session id") != std::string::npos);
		// The colored run proves the check sees an escape sequence.
		CHECK((all.find('\x1b') != std::string::npos) == colors);
	}
}

TEST_CASE("connect: prints the answers buffered before an attach") {
	std::string dir = tgf_serve_test::make_temp_dir(
		"tgf_connect_buffered_");
#ifdef TAU_TEST_HAS_TEST_CHILD
	// The child holds the answer until the server detaches the client.
	serve_fixture f(16, 100000, dir, false, "", {},
		tgf_serve_test::test_child_binary_path());
	tgf_serve_test::child_hold hold;
#else
	serve_fixture f(16, 100000, dir, false);
#endif
	std::string id;
	{
		// A raw client starts a session, asks for a parse of a few
		// hundred digits and drops the socket right after. The answer
		// arrives with no client and waits in the session buffer.
		ba::io_context io;
		tcp::socket sock(io);
		error_code ec;
		sock.connect(tcp::endpoint(ba::ip::make_address(
			"127.0.0.1"), f.bound_port()), ec);
		REQUIRE_FALSE(ec);
		auto send = [&](const std::string& line) {
			std::string s = line + "\n";
			ba::write(sock, ba::buffer(s), ec);
			REQUIRE_FALSE(ec);
		};
		send(R"({"cmd":"new"})");
		ba::streambuf buf;
		ba::read_until(sock, buf, '\n', ec);
		REQUIRE_FALSE(ec);
		std::istream is(&buf);
		std::string hello_line;
		std::getline(is, hello_line);
		auto hello = parse_line(hello_line);
		auto h = member(hello, "hello");
		REQUIRE(h != nullptr);
		auto sid = member(h, "session");
		REQUIRE(sid != nullptr);
		id = sid->get_string();
#ifdef TAU_TEST_HAS_TEST_CHILD
		send(hold.request(0));
#endif
		std::string digits(200, '1');
		send("{\"id\":1,\"cmd\":\"parse\",\"input\":\""
			+ digits + "\"}");
		sock.close(ec);
	}
	// Poll the session log until the parse answer is logged as an `out`
	// line after the `detach` event. The session detaches first, so that
	// order means the answer is held for the next attach.
	bool detached = false, released = false, buffered = false;
	auto deadline = std::chrono::steady_clock::now()
		+ std::chrono::seconds(10);
	while (!buffered && std::chrono::steady_clock::now() < deadline) {
		for (const auto& e : std::filesystem::directory_iterator(dir)) {
			std::string name = e.path().filename().string();
			if (name.find(id) == std::string::npos) continue;
			if (name.size() < 4
					|| name.substr(name.size() - 4) != ".log")
				continue;
			std::ifstream in(e.path());
			std::string log_line;
			long long line_no = 0, detach_at = -1, answer_at = -1;
			while (std::getline(in, log_line)) {
				if (log_line.find("\"event\":\"detach\"")
						!= std::string::npos)
					detach_at = line_no;
				else if (log_line.find("\"dir\":\"out\"")
						!= std::string::npos
						&& log_line.find("parse")
						!= std::string::npos)
					answer_at = line_no;
				++line_no;
			}
			if (detach_at >= 0) detached = true;
			if (detach_at >= 0 && answer_at > detach_at)
				buffered = true;
			if (buffered) break;
		}
		if (detached && !released) {
			released = true;
#ifdef TAU_TEST_HAS_TEST_CHILD
			hold.release();
#endif
		}
		if (!buffered)
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	CHECK(detached);
	CHECK(buffered);

	std::ostringstream sink;
	repl_client_evaluator remote(sink, repl_options(false, false));
	REQUIRE(open_local(remote, f.bound_port(), id));
	CHECK(remote.session_id() == id);
	std::string text = sink.str();
	CHECK(text.find("earlier answers:\n") != std::string::npos);
	CHECK(text.find("parsed terminals:") != std::string::npos);
	// The server holds the session log open, so stop it before the remove.
	f.proc.stop();
	std::filesystem::remove_all(dir);
}

namespace {

struct fake_peer {
	std::deque<std::string> answers;
	std::vector<std::string> sent;
	size_t closes = 0;
	size_t destroyed = 0;
};

struct fake_transport : line_transport {
	explicit fake_transport(std::shared_ptr<fake_peer> p) : peer(std::move(p)) {}
	~fake_transport() override { ++peer->destroyed; }
	read_status read_line(std::string& line) override {
		if (peer->answers.empty()) return read_status::closed;
		line = std::move(peer->answers.front());
		peer->answers.pop_front();
		return read_status::ok;
	}
	bool peer_closed() override { return false; }
	void close() override { ++peer->closes; }
	void set_limits(const line_limits&) override {}
protected:
	bool write_line(std::string_view line) override {
		peer->sent.emplace_back(line);
		return true;
	}
private:
	std::shared_ptr<fake_peer> peer;
};

// The tgf client on a fake link: the first answer is the opening line.
struct fake_client : repl_client_evaluator {
	fake_client(std::ostream& out, std::shared_ptr<fake_peer> p, bool json)
		: repl_client_evaluator(out, repl_options(json, false)),
		  peer(std::move(p)) {}
	using repl_client_evaluator::transport;
	std::string command;

protected:
	diagnostics::result<std::unique_ptr<line_transport>> open_transport(
		const connect_options&, std::string_view cmd, htref& first) override
	{
		command = cmd;
		auto link = std::make_unique<fake_transport>(peer);
		std::string line;
		REQUIRE(link->read_line(line) == read_status::ok);
		first = jt::geth(jt::get(std::string_view(line)).value());
		return diagnostics::result<std::unique_ptr<line_transport>>(
			std::move(link));
	}

private:
	std::shared_ptr<fake_peer> peer;
};

constexpr const char* fake_hello =
	R"({"hello":{"session":"fake"},"state":{}})";
constexpr const char* fake_version =
	R"({"cmd":"version","status":"ok","result":{"version":"fake-version"}})";

std::vector<std::string> lines_of(const std::string& text) {
	std::vector<std::string> lines;
	std::istringstream in(text);
	for (std::string l; std::getline(in, l); ) lines.push_back(l);
	return lines;
}

} // namespace

TEST_CASE("connect --json: a refused line gets one error and the link stays") {
	auto peer = std::make_shared<fake_peer>();
	peer->answers = { fake_hello, R"({"id":2,"status":"ok"})" };
	std::ostringstream sink;
	fake_client remote(sink, peer, true);
	REQUIRE(remote.open_session(client_of({})));
	auto* link = remote.transport();
	// A NUL byte makes the transport refuse the line before a write.
	std::istringstream in(std::string("{\"id\":1}\0x\n", 11)
		+ "{\"id\":2,\"cmd\":\"version\"}\n");
	CHECK(remote.run_json(in) == 0);
	CHECK(remote.transport() == link);
	CHECK(peer->closes == 0);
	CHECK(peer->sent == std::vector<std::string>{
		R"({"id":2,"cmd":"version"})" });
	const auto lines = lines_of(sink.str());
	REQUIRE(lines.size() == 3);
	CHECK(member(parse_line(lines[0]), "hello") != nullptr);
	const auto error = parse_line(lines[1]);
	CHECK(member(error, "id")->is_null());
	CHECK(member(error, "status")->get_string() == "error");
	CHECK(member(parse_line(lines[2]), "id")->get_number() == 2);
}

TEST_CASE("connect --json: a failed file read keeps the request id") {
	auto peer = std::make_shared<fake_peer>();
	peer->answers = { fake_hello };
	std::ostringstream sink;
	fake_client remote(sink, peer, true);
	REQUIRE(remote.open_session(client_of({})));
	auto* link = remote.transport();
	std::istringstream in(R"({"id":7,"cmd":"load","file":""})" "\n"
		R"({"id":8,"cmd":"parse_file","file":""})" "\n");
	CHECK(remote.run_json(in) == 0);
	CHECK(remote.transport() == link);
	CHECK(peer->sent.empty());
	const auto lines = lines_of(sink.str());
	REQUIRE(lines.size() == 3);
	const auto load = parse_line(lines[1]);
	CHECK(member(load, "id")->get_number() == 7);
	CHECK(member(load, "status")->get_string() == "error");
	const auto parse = parse_line(lines[2]);
	CHECK(member(parse, "id")->get_number() == 8);
	CHECK(member(parse, "status")->get_string() == "error");
}

TEST_CASE("connect --json: an answer that is no JSON keeps the request id") {
	auto peer = std::make_shared<fake_peer>();
	peer->answers = { fake_hello, "not json" };
	std::ostringstream sink;
	fake_client remote(sink, peer, true);
	REQUIRE(remote.open_session(client_of({})));
	std::istringstream in(R"({"id":9,"cmd":"version"})" "\n");
	CHECK(remote.run_json(in) == 0);
	const auto lines = lines_of(sink.str());
	REQUIRE(lines.size() == 2);
	const auto error = parse_line(lines[1]);
	CHECK(member(error, "id")->get_number() == 9);
	CHECK(member(error, "status")->get_string() == "error");
}

TEST_CASE("connect: a new session without hello fails and closes the link") {
	auto peer = std::make_shared<fake_peer>();
	peer->answers = { fake_version, fake_hello };
	std::ostringstream sink;
	fake_client remote(sink, peer, false);
	CHECK_FALSE(remote.open_session(client_of({})));
	CHECK(remote.command == "new");
	CHECK(remote.take_report().has_error());
	CHECK(remote.transport() == nullptr);
	CHECK(remote.session_id().empty());
	CHECK(peer->closes == 1);
	CHECK(peer->destroyed == 1);
	CHECK(peer->answers.size() == 1);
	CHECK(sink.str().empty());
}

TEST_CASE("connect: a failed attach prints the buffered answers and cleans up") {
	diagnostics::report unknown;
	unknown.error(diagnostics::code::invalid_argument,
		parser_strings::messages::unknown_session);
	auto peer = std::make_shared<fake_peer>();
	peer->answers = { fake_version, jt::get(tgf_repl_evaluator_base::
		error_response(jt::_null(), unknown)).to_str() };
	std::ostringstream sink, err;
	fake_client remote(sink, peer, false);
	auto old = std::cerr.rdbuf(err.rdbuf());
	const bool opened = remote.open_session(client_of({}, "abc"));
	std::cerr.rdbuf(old);
	CHECK_FALSE(opened);
	CHECK(err.str().find(parser_strings::messages::unknown_session)
		!= std::string::npos);
	CHECK(remote.command == "attach");
	CHECK(report_text(remote.take_report()).find(
		parser_strings::messages::connect_failed) != std::string::npos);
	CHECK(remote.transport() == nullptr);
	CHECK(remote.session_id().empty());
	CHECK(peer->closes == 1);
	CHECK(peer->destroyed == 1);
	CHECK(sink.str() == "earlier answers:\nfake-version\n");
}

TEST_CASE("connect: an attach skips a buffered line that is no JSON") {
	auto peer = std::make_shared<fake_peer>();
	peer->answers = { fake_version, "not json", fake_version, fake_hello };
	std::ostringstream sink;
	fake_client remote(sink, peer, false);
	REQUIRE(remote.open_session(client_of({}, "abc")));
	CHECK(remote.session_id() == "fake");
	CHECK(remote.transport() != nullptr);
	CHECK(sink.str() == "earlier answers:\nfake-version\nfake-version\n");
	CHECK_FALSE(remote.take_report().has_error());
}

// A grammar file g.tgf that uses lib/w.tgf, in a new folder. The path of g.tgf.
static std::string write_two_file_grammar(const std::string& main_text,
	const std::string& used_text)
{
	const std::string path = write_temp_grammar(main_text);
	const auto lib = std::filesystem::path(path).parent_path() / "lib";
	std::filesystem::create_directories(lib);
	std::ofstream(lib / "w.tgf", std::ios::binary) << used_text;
	return path;
}

// The one line that a fake server got for a load of @p path.
static std::string sent_load(const std::string& path, std::string& out) {
	auto peer = std::make_shared<fake_peer>();
	peer->answers = { fake_hello, R"({"id":3,"cmd":"load","status":"ok"})" };
	std::ostringstream sink;
	fake_client remote(sink, peer, true);
	REQUIRE(remote.open_session(client_of({})));
	std::istringstream in(R"({"id":3,"cmd":"load","file":")" + path
		+ "\"}\n");
	CHECK(remote.run_json(in) == 0);
	out = sink.str();
	return peer->sent.size() == 1 ? peer->sent[0] : std::string();
}

static const std::string two_file_main = "@use \"lib/w.tgf\".\nstart => w+.\n";
static const std::string two_file_used = "w => 'w' | 'v'.\n";

TEST_CASE("connect --json: a load sends the texts of the used files") {
	const std::string path = write_two_file_grammar(two_file_main,
		two_file_used);
	std::string out;
	const std::string sent = sent_load(path, out);
	remove_temp_grammar(path);
	REQUIRE_FALSE(sent.empty());
	const auto req = parse_line(sent);
	CHECK(member(req, "cmd")->get_string() == "load");
	CHECK(member(req, "name")->get_string() == path);
	CHECK(member(req, "source")->get_string() == two_file_main);
	CHECK(member(req, "file") == nullptr);
	auto sources = member(req, "sources");
	REQUIRE(sources != nullptr);
	REQUIRE(sources->is_object());
	CHECK(sources->get_children().size() == 1);
	const std::string name = std::filesystem::path("lib/w.tgf")
		.lexically_normal().string();
	REQUIRE(member(*sources, name) != nullptr);
	CHECK(member(*sources, name)->get_string() == two_file_used);
}

TEST_CASE("connect --json: a load of a grammar with no used file sends no sources") {
	const std::string path = write_temp_grammar("start => 'a'.\n");
	std::string out;
	const std::string sent = sent_load(path, out);
	remove_temp_grammar(path);
	CHECK(sent == R"({"id":3,"cmd":"load","name":")" + path
		+ R"(","source":"start => 'a'.\n"})");
}

TEST_CASE("connect --json: a missing used file gives the error of the loader") {
	const std::string path = write_temp_grammar(
		"@use \"lib/none.tgf\".\nstart => 'a'.\n");
	std::string out;
	const std::string sent = sent_load(path, out);
	remove_temp_grammar(path);
	CHECK(sent.empty());
	const auto lines = lines_of(out);
	REQUIRE(lines.size() == 2);
	const auto error = parse_line(lines[1]);
	CHECK(member(error, "id")->get_number() == 3);
	CHECK(member(error, "status")->get_string() == "error");
	CHECK(lines[1].find("none.tgf") != std::string::npos);
}

TEST_CASE("connect: a grammar of two files loads and parses on a server") {
	serve_fixture f;
	std::ostringstream sink;
	repl_client_evaluator remote(sink, repl_options(false, false));
	REQUIRE(open_local(remote, f.bound_port(), ""));
	const std::string path = write_two_file_grammar(two_file_main,
		two_file_used);
	auto lr = remote.eval("load \"" + path + "\"");
	REQUIRE(lr.has_value());
	CHECK(lr.value() == 0);
	CHECK(sink.str().find("loaded:") != std::string::npos);
	CHECK(sink.str().find("missing") == std::string::npos);
	sink.str("");
	sink.clear();
	auto pr = remote.eval("parse \"wvw\"");
	REQUIRE(pr.has_value());
	CHECK(pr.value() == 0);
	CHECK(sink.str() == local_text(path, { "parse \"wvw\"" }));
	remove_temp_grammar(path);
}

TEST_CASE("connect --json: the hello line is written one time") {
	auto peer = std::make_shared<fake_peer>();
	peer->answers = { fake_version, fake_hello };
	std::ostringstream sink;
	fake_client remote(sink, peer, true);
	REQUIRE(remote.open_session(client_of({}, "abc")));
	std::istringstream first(""), second("");
	CHECK(remote.run_json(first) == 0);
	CHECK(remote.run_json(second) == 0);
	const auto lines = lines_of(sink.str());
	REQUIRE(lines.size() == 2);
	CHECK(member(parse_line(lines[0]), "cmd")->get_string() == "version");
	CHECK(member(parse_line(lines[1]), "hello") != nullptr);
}

#ifdef TAU_TEST_HAS_TGF_CONNECT
// Read stdout of @p proc until a line holds @p text. All lines read go to
// @p all, so a failed check shows them.
static bool read_until(tgf_serve_test::child_process& proc,
	const std::string& text, std::string& all)
{
	std::string line;
	while (proc.read_stdout_line(line, 20000)) {
		all += line + "\n";
		if (line.find(text) != std::string::npos) return true;
	}
	return false;
}

TEST_CASE("tgf-connect: version over the text REPL") {
	serve_fixture f;
	tgf_serve_test::child_process proc;
	REQUIRE(proc.start(tgf_serve_test::tgf_connect_binary_path(), {
		"-p", std::to_string(f.bound_port()), "-c", "false",
		"--legacy-repl" }));
	std::string all;
	INFO(all);
	CHECK(read_until(proc, "session ", all));
	REQUIRE(proc.write_stdin("version"));
	CHECK(read_until(proc, "TGF version", all));
	REQUIRE(proc.write_stdin("quit"));
	CHECK(read_until(proc, "Quit.", all));
}

TEST_CASE("tgf-connect: a grammar file argument loads into the session") {
	serve_fixture f;
	std::string gpath = write_temp_grammar("start => 'a'+.\n");
	tgf_serve_test::child_process proc;
	// The file comes before the address: the .tgf name tells them apart.
	REQUIRE(proc.start(tgf_serve_test::tgf_connect_binary_path(), {
		gpath, "tgf://127.0.0.1:" + std::to_string(f.bound_port()),
		"-c", "false", "--legacy-repl" }));
	std::string all;
	INFO(all);
	CHECK(read_until(proc, "loaded: " + gpath, all));
	REQUIRE(proc.write_stdin("version"));
	CHECK(read_until(proc, "TGF version", all));
	REQUIRE(proc.write_stdin("quit"));
	CHECK(read_until(proc, "Quit.", all));
	proc.stop();
	remove_temp_grammar(gpath);
}

TEST_CASE("tgf-connect --json: hello, then the version answer") {
	serve_fixture f;
	tgf_serve_test::child_process proc;
	REQUIRE(proc.start(tgf_serve_test::tgf_connect_binary_path(), {
		"--json", "-p", std::to_string(f.bound_port()) }));
	std::string line;
	REQUIRE(proc.read_stdout_line(line, 20000));
	CHECK(member(parse_line(line), "hello") != nullptr);
	REQUIRE(proc.write_stdin(R"({"id":1,"cmd":"version"})"));
	REQUIRE(proc.read_stdout_line(line, 20000));
	const auto v = parse_line(line);
	const auto* id = member(v, "id");
	REQUIRE(id != nullptr);
	CHECK(id->get_number() == 1);
	CHECK(member(v, "status")->get_string() == "ok");
	const auto* result = member(v, "result");
	REQUIRE(result != nullptr);
	const auto* version = member(result, "version");
	REQUIRE(version != nullptr);
	CHECK(version->get_string().find("TGF version") != std::string::npos);
	REQUIRE(proc.write_stdin(R"({"id":2,"cmd":"quit"})"));
	REQUIRE(proc.read_stdout_line(line, 20000));
	CHECK(line.find("\"quit\"") != std::string::npos);
}

TEST_CASE("tgf-connect: the inputs it refuses") {
	auto stderr_of = [](const std::vector<std::string>& args) {
		tgf_serve_test::child_process proc;
		REQUIRE(proc.start(tgf_serve_test::tgf_connect_binary_path(),
			args));
		std::string all, line;
		while (proc.read_stderr_line(line, 10000)) all += line + "\n";
		return all;
	};
	// A .tgf name is a grammar file even when it does not exist.
	CHECK(stderr_of({ "no-such-grammar.tgf", "-p", "1" })
		.find("TGF file does not exist") != std::string::npos);
	CHECK(stderr_of({ "localhost:1", "localhost:2" })
		.find("one server address at most") != std::string::npos);
	CHECK(stderr_of({ "localhost:1", "-p", "1" })
		.find("either as an address argument") != std::string::npos);
	CHECK(stderr_of({ "-H", "192.0.2.1", "-p", "1" })
		.find(parser_strings::messages::net_remote_serve_needs_tls)
		!= std::string::npos);
	CHECK(stderr_of({ "tgf://192.0.2.1:1" })
		.find(parser_strings::messages::net_remote_serve_needs_tls)
		!= std::string::npos);
}
#endif
