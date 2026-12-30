// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for the TGF CLI surface - subcommand routing and option defaults.
//

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "../src/tgf/tgf_cli.h"
#include "../src/build_stamp.h"
#include "../src/tgf/parser_gen.h"
#include "../src/parser_strings.h"
#include "../src/utility/environment.h"
#include "test_env.h"
#include "tgf_run_capture.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <sstream>
#include <streambuf>
#include <utility>

using namespace std;
using namespace idni;

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

// A repository with the options of the tgf tool on their commands. A short
// letter used twice on one command fails the fixture.
struct tgf_options_fixture {
	options_repository repo;
	tgf_options_fixture() {
		for (const auto* set : { &tgf_option_set(), &grammar_option_set(),
			&parser_option_set(), &tgf_repl_option_set() })
				REQUIRE(repo.declare(*set).has_value());
		for (const auto& [name, surface] : tgf_surfaces())
			REQUIRE(repo.add_surface(name, surface).has_value());
	}
	diagnostics::result<parsed_args> parse(
		initializer_list<const char*> args)
	{
		vector<string> store(args.begin(), args.end());
		vector<char*> argv;
		for (auto& a : store) argv.push_back(a.data());
		return repo.parse_args(static_cast<int>(argv.size()),
			argv.data(), tgf_args_config());
	}
};

TEST_SUITE("tgf cli: evaluator option defaults") {
	TEST_CASE("the REPL option defaults match the evaluator fields") {
		const tgf_repl_options defaults{};
		const std::pair<std::string_view, bool> values[] = {
			{ "print-terminals", defaults.print_terminals },
			{ "status", defaults.status },
			{ "print-ambiguity", defaults.print_ambiguity },
			{ "print-graphs", defaults.print_graphs },
			{ "print-tml-rules", defaults.tml_rules },
			{ "print-tml-facts", defaults.tml_facts },
			{ "print-input", defaults.print_input },
			{ "colors", defaults.colors },
			{ "json", defaults.json },
			{ "stop-on-error", defaults.stop_on_error },
		};
		REQUIRE(tgf_repl_option_set().options.size() == std::size(values));
		for (const auto& [name, expected] : values) {
			auto it = std::find_if(tgf_repl_option_set().options.begin(),
				tgf_repl_option_set().options.end(),
				[name](const option_spec& option) {
					return option.name == name;
				});
			REQUIRE(it != tgf_repl_option_set().options.end());
			REQUIRE(std::holds_alternative<bool>(it->fallback));
			CHECK(std::get<bool>(it->fallback) == expected);
		}
	}

	TEST_CASE("command line errors write text and return one") {
		std::ostringstream err;
		std::streambuf* old = std::cerr.rdbuf(err.rdbuf());
		const int code = command_line_error("bad command");
		std::cerr.rdbuf(old);
		CHECK(code == 1);
		CHECK(err.str() == "bad command\n");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: subcommand routing
// ---------------------------------------------------------------------------

TEST_SUITE("tgf cli: subcommands") {

	TEST_CASE("default command is repl") {
		tgf_options_fixture f;
		auto r = f.parse({ "tgf" });
		REQUIRE(r.has_value());
		CHECK(r.value().command == "repl");
	}

	TEST_CASE("invalid subcommand") {
		tgf_options_fixture f;
		CHECK(f.parse({ "tgf", "invalid" }).has_error());
	}

	TEST_CASE("each command routes") {
		for (const char* c : { "grammar", "gen", "parse", "repl",
			"serve", "connect", "test" })
		{
			tgf_options_fixture f;
			auto r = f.parse({ "tgf", c });
			REQUIRE(r.has_value());
			CHECK(r.value().command == c);
		}
	}

	TEST_CASE("repl --legacy-repl defaults to false") {
		tgf_options_fixture f;
		REQUIRE(f.parse({ "tgf", "repl" }).has_value());
		CHECK(!f.repo.get<bool>("legacy-repl"));
	}

	TEST_CASE("repl -X enables legacy terminal REPL") {
		tgf_options_fixture f;
		REQUIRE(f.parse({ "tgf", "repl", "-X" }).has_value());
		CHECK(f.repo.get<bool>("legacy-repl"));
	}

	TEST_CASE("repl --legacy-repl long form") {
		tgf_options_fixture f;
		REQUIRE(f.parse({ "tgf", "repl", "--legacy-repl" }).has_value());
		CHECK(f.repo.get<bool>("legacy-repl"));
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: gen subcommand options
// ---------------------------------------------------------------------------

TEST_SUITE("tgf cli: gen options") {

	TEST_CASE("gen default options") {
		tgf_options_fixture f;
		auto r = f.parse({ "tgf", "gen" });
		REQUIRE(r.has_value());
		CHECK(r.value().command == "gen");
		CHECK(!f.repo.get<bool>("help"));
		CHECK(f.repo.get<string>("name").empty());
		CHECK(f.repo.get<string>("decoder").empty());
		CHECK(f.repo.get<string>("encoder").empty());
		CHECK(f.repo.get<string>("output").empty());
		CHECK(f.repo.get<bool>("header-only"));
	}

	TEST_CASE("gen with --name and --help") {
		tgf_options_fixture f;
		auto r = f.parse({ "tgf", "gen", "--name", "my_other_parser",
			"--help" });
		REQUIRE(r.has_value());
		CHECK(r.value().command == "gen");
		CHECK(f.repo.get<bool>("help"));
		CHECK(f.repo.get<string>("name") == "my_other_parser");
	}

	TEST_CASE("gen --dynamic takes name=value entries") {
		tgf_options_fixture f;
		REQUIRE(f.parse({ "tgf", "gen", "-D",
			"ba_type=sbf,ba_type=tau" }).has_value());
		CHECK(f.repo.get<option_list>("dynamic")
			== option_list{ "ba_type=sbf", "ba_type=tau" });
	}

	TEST_CASE("gen with invalid option") {
		tgf_options_fixture f;
		CHECK(f.parse({ "tgf", "gen", "--invalid" }).has_error());
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: global / default-command options
// ---------------------------------------------------------------------------

TEST_SUITE("tgf cli: global options") {

	TEST_CASE("grammar command accepts -N for nullable") {
		tgf_options_fixture f;
		auto r = f.parse({ "tgf", "grammar", "-N" });
		REQUIRE(r.has_value());
		CHECK(r.value().command == "grammar");
		CHECK(f.repo.get<bool>("nullable"));
	}

	TEST_CASE("the grammar flag has a default per command") {
		tgf_options_fixture f;
		REQUIRE(f.parse({ "tgf", "grammar" }).has_value());
		CHECK(f.repo.get<bool>("grammar"));
		REQUIRE(f.parse({ "tgf", "parse" }).has_value());
		CHECK(!f.repo.get<bool>("grammar"));
	}

	TEST_CASE("-G names the enabled productions on each command") {
		for (const char* c : { "grammar", "parse", "gen", "repl",
			"serve", "test" })
		{
			tgf_options_fixture f;
			auto r = f.parse({ "tgf", c, "-G", "a,b" });
			REQUIRE(r.has_value());
			CHECK(f.repo.get<option_list>("enabled-productions")
				== option_list{ "a", "b" });
		}
	}

	TEST_CASE("invalid global option") {
		tgf_options_fixture f;
		CHECK(f.parse({ "tgf", "--invalid" }).has_error());
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: derived character class report and switch
// ---------------------------------------------------------------------------

#if defined(TAU_TEST_HAS_TGF_CLI) && defined(PROJECT_SOURCE_DIR)

static string csv_path() {
	return string(PROJECT_SOURCE_DIR) + "/src/format/csv/csv.tgf";
}

static string json_path() {
	return string(PROJECT_SOURCE_DIR) + "/src/format/json/json.tgf";
}

TEST_SUITE("tgf cli: help") {

	TEST_CASE("-h with no command prints the program help") {
		string out = capture_tgf_run({ "tgf", "-h" }).out;
		CHECK(out.find("Commands:") != string::npos);
	}

	TEST_CASE("parse -h prints the help of the command") {
		string out = capture_tgf_run({ "tgf", "parse", "-h" }).out;
		CHECK(out.find("Command options:") != string::npos);
		CHECK(out.find("Commands:") == string::npos);
	}
}

// The last line of @p out that starts with @p prefix.
static string last_line_with(const string& out, const string& prefix) {
	string last, line;
	istringstream is(out);
	while (getline(is, line))
		if (line.rfind(prefix, 0) == 0) last = line;
	return last;
}

TEST_SUITE("tgf cli: a load writes the command line again") {


	TEST_CASE("-G holds over the directives of a loaded grammar") {
		// csv.tgf enables comma, crlf and no_header itself
		string out = capture_tgf_run({ "tgf", csv_path(), "repl",
			"-c", "false", "-G", "tab", "-e",
			"load \"" + csv_path() + "\" . get enabled-productions" }).out;
		string ep = last_line_with(out, "enabled-productions:");
		CHECK(ep.find("tab") != string::npos);
		CHECK(ep.find("comma") == string::npos);
	}

	TEST_CASE("--variant wins over the default profile of a loaded grammar") {
		// rfc4180 is the first profile of csv.tgf, so it is the default
		string out = capture_tgf_run({ "tgf", csv_path(), "repl",
			"-c", "false", "--variant", "tab", "-e",
			"get variant . get enabled-productions . load \""
			+ csv_path() + "\" . get variant" }).out;
		string first = last_line_with(out, "enabled-productions:");
		CHECK(first.find("tab") != string::npos);
		CHECK(first.find("comma") == string::npos);
		string v = last_line_with(out, "variant:");
		CHECK(v.find("tab") != string::npos);
		CHECK(v.find("rfc4180") == string::npos);
	}

	TEST_CASE("set variant in the REPL selects a profile of csv.tgf") {
		string out = capture_tgf_run({ "tgf", csv_path(), "repl",
			"-c", "false", "-e",
			"set variant tab_lf . get enabled-productions" }).out;
		string ep = last_line_with(out, "enabled-productions:");
		CHECK(ep.find("tab") != string::npos);
		CHECK(ep.find("lf") != string::npos);
		CHECK(ep.find("crlf") == string::npos);
		CHECK(ep.find("comma") == string::npos);
	}

	TEST_CASE("a parse option survives a load and a grammar option not") {
		// -p false is not written again: print-graphs is no grammar option
		string out = capture_tgf_run({ "tgf", csv_path(), "repl",
			"-c", "false", "-p", "false", "-e",
			"set gc false . set trim record . set print-graphs true . "
			"load \"" + csv_path() + "\" . get gc . get trim . "
			"get print-graphs" }).out;
		CHECK(last_line_with(out, "gc:").find("off") != string::npos);
		// csv.tgf trims EOL, SEP and DQUOTE itself
		string trim = last_line_with(out, "trim:");
		CHECK(trim.find("record") == string::npos);
		CHECK(trim.find("EOL") != string::npos);
		CHECK(last_line_with(out, "print-graphs:").find("on")
			!= string::npos);
	}
}

TEST_SUITE("tgf cli: a load keeps the load rules") {

	static string grammar_file(const string& name, const string& text) {
		const auto path = std::filesystem::temp_directory_path() / name;
		ofstream f(path);
		f << text;
		return path.string();
	}

	static string first_error(diagnostics::report report) {
		auto index = report.first_error_index();
		return index ? report.format_message(*index) : string();
	}

	static string repl_text(tgf_repl_evaluator& re, const string& command) {
		std::ostringstream out;
		std::streambuf* old = cout.rdbuf(out.rdbuf());
		re.eval(command);
		cout.rdbuf(old);
		return out.str();
	}

	static void repl(tgf_repl_evaluator& re, const string& command) {
		repl_text(re, command);
	}

	TEST_CASE("a REPL unproductive-error holds over a good load") {
		const string good = grammar_file("tgf_cli_load_good.tgf",
			"start => 'a'.\n");
		const string bad = grammar_file("tgf_cli_load_unproductive.tgf",
			"start => 'a' missing.\n");
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		repl(re, "set unproductive-error true");
		REQUIRE(re.load_file(good));
		re.take_report();
		CHECK_FALSE(re.load_file(bad));
		CHECK(first_error(re.take_report()).find(
			parser_strings::messages::unproductive_nonterminal)
				!= string::npos);
		std::filesystem::remove(good);
		std::filesystem::remove(bad);
	}

	TEST_CASE("a reload keeps the REPL unproductive-error") {
		const string path = grammar_file("tgf_cli_reload_rule.tgf",
			"start => 'a'.\n");
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		repl(re, "set unproductive-error true");
		REQUIRE(re.load_file(path));
		REQUIRE(re.reload(path));
		re.take_report();
		grammar_file("tgf_cli_reload_rule.tgf",
			"start => 'a' missing.\n");
		CHECK_FALSE(re.reload(path));
		CHECK(first_error(re.take_report()).find(
			parser_strings::messages::unproductive_nonterminal)
				!= string::npos);
		CHECK(idni::options().get<bool>("unproductive-error"));
		std::filesystem::remove(path);
	}

	TEST_CASE("a failed load prints a load text") {
		const string bad = grammar_file("tgf_cli_load_fail_text.tgf",
			"start => 'a' missing.\n");
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		repl(re, "set unproductive-error true");
		// The REPL reads a backslash in a quoted argument as an escape.
		const string arg = std::filesystem::path(bad).generic_string();
		const string out = repl_text(re, "load \"" + arg + "\"");
		CHECK(out.rfind("load failed: " + arg, 0) == 0);
		CHECK(out.find("reload failed:") == string::npos);
		std::filesystem::remove(bad);
	}

	TEST_CASE("a failed reload prints a reload text") {
		const string path = grammar_file("tgf_cli_reload_fail_text.tgf",
			"start => 'a'.\n");
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		repl(re, "set unproductive-error true");
		REQUIRE(re.load_file(path));
		re.take_report();
		grammar_file("tgf_cli_reload_fail_text.tgf",
			"start => 'a' missing.\n");
		const string out = repl_text(re, "reload");
		CHECK(out.find("reload failed: " + path) != string::npos);
		std::filesystem::remove(path);
	}

	TEST_CASE("a directive option takes the value of the new grammar") {
		const string path = grammar_file("tgf_cli_load_trim.tgf",
			"@trim x.\nstart => 'a' x.\nx => 'b'.\n");
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		repl(re, "set trim start");
		REQUIRE(re.load_file(path));
		CHECK(idni::options().get<option_list>("trim")
			== option_list{ "x" });
		std::filesystem::remove(path);
	}

	TEST_CASE("a REPL derive-char-classes holds over a reload") {
		const string path = grammar_file("tgf_cli_reload_derive.tgf",
			"start => 'a'.\n");
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		REQUIRE(re.load_file(path));
		repl(re, "set derive-char-classes false");
		REQUIRE(re.reload(path));
		CHECK_FALSE(idni::options().get<bool>("derive-char-classes"));
		CHECK_FALSE(re.g().opt().derive_char_classes);
		std::filesystem::remove(path);
	}

	TEST_CASE("a new evaluator starts with the default load rules") {
		options_repository mine;
		options_scope scope(mine);
		{
			tgf_repl_evaluator re(tgf_repl_evaluator::options{});
			repl(re, "set unproductive-error true");
		}
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		CHECK_FALSE(idni::options().get<bool>("unproductive-error"));
	}
}

TEST_SUITE("tgf cli: reload data") {
	TEST_CASE("reload data restores a source-backed grammar") {
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		REQUIRE(re.load_source("memory", "start => 'a'.\n"));
		auto data = re.reload_data("unused.tgf");
		auto loaded = format::json::tree::get(data).find("loaded");
		REQUIRE(loaded);
		CHECK(format::json::tree::get(loaded).get_bool());
		const auto* name = format::json::string_member(data, "grammar");
		REQUIRE(name);
		CHECK(*name == "memory");
	}
}

TEST_SUITE("tgf cli: file read reports") {
	TEST_CASE("a missing grammar file keeps its path") {
		const auto path = std::filesystem::temp_directory_path()
			/ "tgf_cli_missing_grammar.tgf";
		std::filesystem::remove(path);
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		CHECK_FALSE(re.load_file_source(path.string()));
		auto report = re.take_report();
		auto index = report.first_error_index();
		REQUIRE(index);
		CHECK(report.format_message(*index).find(
			path.filename().string()) != string::npos);
	}

	TEST_CASE("a failed reload keeps its path") {
		const auto path = std::filesystem::temp_directory_path()
			/ "tgf_cli_failed_reload.tgf";
		{
			std::ofstream f(path);
			f << "start => 'a'.\n";
		}
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(path.string());
		REQUIRE(re.good());
		re.take_report();
		std::filesystem::remove(path);
		CHECK_FALSE(re.reload(path.string()));
		auto report = re.take_report();
		auto index = report.first_error_index();
		REQUIRE(index);
		CHECK(report.format_message(*index).find(
			path.filename().string()) != string::npos);
	}
}

TEST_SUITE("tgf cli: environment") {

	TEST_CASE("TGF_MAX_LENGTH sets max-length") {
		const string csv = csv_path();
		test_setenv("TGF_MAX_LENGTH", "7");
		string out = capture_tgf_run({ "tgf", csv, "repl",
			"-c", "false", "-e", "get max-length" }).out;
		test_unsetenv("TGF_MAX_LENGTH");
		CHECK(last_line_with(out, "max-length:").find("7")
			!= string::npos);
	}
}

TEST_SUITE("tgf cli: grammar options") {

	TEST_CASE("--char-classes adds a class to the loaded grammar") {
		namespace fs = std::filesystem;
		const string path = (fs::temp_directory_path()
			/ "tgf_cli_char_classes.tgf").string();
		{
			ofstream f(path);
			f << "start => alpha+.\n";
		}
		string without = capture_tgf_run({ "tgf", path, "parse",
			"-e", "ab", "-c", "false" }).out;
		string with = capture_tgf_run({ "tgf", path, "parse",
			"-e", "ab", "-c", "false", "--char-classes", "alpha" }).out;
		CHECK(without.find("parsed terminals: ab") == string::npos);
		CHECK(with.find("parsed terminals: ab") != string::npos);
		fs::remove(path);
	}

	// The terminals block of a generated header.
	static string terminals_block(const string& header) {
		ifstream in(header);
		REQUIRE(in.is_open());
		ostringstream ss;
		ss << in.rdbuf();
		const string text = ss.str();
		const auto b = text.find("terminals() {");
		REQUIRE(b != string::npos);
		return text.substr(b, text.find("};", b) - b);
	}

	TEST_CASE("gen -D writes a dynamic value and keeps UTF-8 terminals") {
		namespace fs = std::filesystem;
		const string dir = fs::temp_directory_path().string() + "/";
		const string path = dir + "tgf_cli_gen.tgf";
		// U+00E9 is above 0x7F, so its UTF-8 bytes show a truncation
		const string src = "@dynamic tn.\nstart => tn | \"\\u00e9\".\n";
		{
			ofstream f(path);
			f << src;
		}
		capture_tgf_run({ "tgf", path, "gen", "-D", "tn=v", "-O", dir,
			"-o", "tgf_cli_gen.generated.h",
			"-n", "tgf_cli_gen_parser" });
		const string tool_header = dir + "tgf_cli_gen.generated.h";
		ifstream in(tool_header);
		REQUIRE(in.is_open());
		ostringstream text;
		text << in.rdbuf();
		CHECK(text.str().find("{ \"tn\", { \"v\" } }") != string::npos);

		// the direct load gives tn the value of -D as its default
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, string(
			"@dynamic tn defaults v.\nstart => tn | \"\\u00e9\".\n"));
		REQUIRE(gr.has_value());
		parser_gen_options gopt;
		gopt.output_dir = dir;
		gopt.output = "tgf_cli_gen_direct.generated.h";
		gopt.name = "tgf_cli_gen_direct_parser";
		REQUIRE(generate_parser_cpp<char>(path, gr.value(), gopt)
			.has_value());
		const string direct_header = dir + gopt.output;
		CHECK(terminals_block(tool_header)
			== terminals_block(direct_header));
		in.close();
		fs::remove(path);
		fs::remove(tool_header);
		fs::remove(direct_header);
	}

	TEST_CASE("gen on a grammar with no production warns") {
		namespace fs = std::filesystem;
		const string dir = fs::temp_directory_path().string() + "/";
		const string path = dir + "tgf_cli_gen_empty.tgf";
		const string header = dir + "tgf_cli_gen_empty.generated.h";
		{
			ofstream f(path);
			f << "# a comment only\n";
		}
		fs::remove(header);
		string out = capture_tgf_run({ "tgf", path, "gen", "-O", dir,
			"-o", "tgf_cli_gen_empty.generated.h",
			"-n", "tgf_cli_gen_empty_parser" }).out;
		CHECK(out.find(parser_strings::messages::empty_grammar)
			!= string::npos);
		CHECK_FALSE(fs::exists(header));
		fs::remove(path);
	}

	// A main file and its used file with another escape profile, in a
	// folder of their own.
	struct used_file_grammar {
		const std::filesystem::path dir;
		const string main = "@use \"lib/l.tgf\".\n"
			"start => \"\\x41\" smile.\n";
		const string lib = "@escape json.\nsmile => \"\\uD83D\\uDE00\".\n";
		explicit used_file_grammar(const string& name)
			: dir(std::filesystem::temp_directory_path() / name)
		{
			std::filesystem::remove_all(dir);
			std::filesystem::create_directories(dir / "lib");
			ofstream(dir / "main.tgf", ios::binary) << main;
			ofstream(dir / "lib" / "l.tgf", ios::binary) << lib;
		}
		~used_file_grammar() {
			std::error_code ec;
			std::filesystem::remove_all(dir, ec);
		}
		string main_path() const { return (dir / "main.tgf").string(); }
		static string read(const std::filesystem::path& p) {
			ifstream in(p, ios::binary);
			REQUIRE(in.is_open());
			ostringstream ss;
			ss << in.rdbuf();
			return ss.str();
		}
	};

	TEST_CASE("gen writes the rules of a used file") {
		used_file_grammar f("tgf_cli_gen_use");
		auto run = capture_tgf_run({ "tgf", f.main_path(), "gen",
			"-O", f.dir.string() + "/", "-o", "use.generated.h",
			"-n", "tgf_cli_gen_use_parser" });
		CAPTURE(run.out);
		CHECK(run.code == 0);
		const string h = f.read(f.dir / "use.generated.h");
		CHECK(h.find("\"smile\"") != string::npos);
	}

	TEST_CASE("gen of a source load equals gen of the files") {
		used_file_grammar f("tgf_cli_gen_use_source");
		parser_gen_options gopt;
		gopt.output = "use.generated.h";
		gopt.name = "tgf_cli_gen_use_parser";
		gopt.output_dir = (f.dir / "from_file").string() + "/";
		std::filesystem::create_directories(gopt.output_dir);
		auto from_file = generate_parser_cpp_from_file<char>(
			f.main_path(), gopt);
		REQUIRE(from_file.has_value());
		const string expected = f.read(gopt.output_dir + gopt.output);
		// the source load and the generation read no file
		std::filesystem::remove(f.dir / "main.tgf");
		std::filesystem::remove_all(f.dir / "lib");
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		REQUIRE(re.load_source(f.main_path(), f.main,
			{ { "lib/l.tgf", f.lib } }));
		gopt.output_dir = (f.dir / "from_source").string() + "/";
		std::filesystem::create_directories(gopt.output_dir);
		auto from_source = generate_parser_cpp_from_string<char>(
			f.main_path(), re.grammar_text(), re.grammar_sources(), gopt);
		const string why(from_source.report().first_error_message());
		CAPTURE(why);
		REQUIRE(from_source.has_value());
		CHECK(f.read(gopt.output_dir + gopt.output) == expected);
	}

	TEST_CASE("gen of a file used as x gives the names of the load") {
		namespace fs = std::filesystem;
		const auto dir = fs::temp_directory_path() / "tgf_cli_gen_use_as";
		fs::remove_all(dir);
		fs::create_directories(dir / "lib");
		const string main = "@use \"lib/l.tgf\" as l with smile as Smile.\n"
			"start => \"\\x41\" Smile l::rest.\n";
		const string lib = "@escape json.\nsmile => \"\\uD83D\\uDE00\".\n"
			"rest => 'r'.\n";
		ofstream(dir / "main.tgf", ios::binary) << main;
		ofstream(dir / "lib" / "l.tgf", ios::binary) << lib;
		parser_gen_options gopt;
		gopt.output = "use_as.generated.h";
		gopt.name = "tgf_cli_gen_use_as_parser";
		gopt.output_dir = (dir / "from_file").string() + "/";
		fs::create_directories(gopt.output_dir);
		auto from_file = generate_parser_cpp_from_file<char>(
			(dir / "main.tgf").string(), gopt);
		REQUIRE(from_file.has_value());
		const string expected = used_file_grammar::read(
			gopt.output_dir + gopt.output);
		CHECK(expected.find("\"l::rest\"") != string::npos);
		CHECK(expected.find("l__rest,") != string::npos);
		CHECK(expected.find("\"Smile\"") != string::npos);
		CHECK(expected.find("\"l::smile\"") == string::npos);
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		REQUIRE(re.load_source((dir / "main.tgf").string(), main,
			{ { "lib/l.tgf", lib } }));
		gopt.output_dir = (dir / "from_source").string() + "/";
		fs::create_directories(gopt.output_dir);
		auto from_source = generate_parser_cpp_from_string<char>(
			(dir / "main.tgf").string(), re.grammar_text(),
			re.grammar_sources(), gopt);
		REQUIRE(from_source.has_value());
		CHECK(used_file_grammar::read(gopt.output_dir + gopt.output)
			== expected);
		fs::remove_all(dir);
	}

#ifndef _WIN32
	// A link needs a privilege on Windows, and a backslash is no file name
	// character there.
	TEST_CASE("gen --depfile names the files that the load read") {
		namespace fs = std::filesystem;
		const auto dir = fs::temp_directory_path() / "tgf_cli_depfile_link";
		fs::remove_all(dir);
		fs::create_directories(dir / "main");
		fs::create_directories(dir / "other" / "lib");
		fs::create_directories(dir / "out");
		fs::create_directory_symlink(dir / "other" / "lib",
			dir / "main" / "lib");
		ofstream(dir / "main" / "m.tgf", ios::binary)
			<< "@use \"lib/x.tgf\".\nstart => x.\n";
		ofstream(dir / "other" / "lib" / "x.tgf", ios::binary)
			<< "@use \"../y.tgf\".\nx => y.\n";
		ofstream(dir / "other" / "y.tgf", ios::binary) << "y => \"q\".\n";
		auto run = capture_tgf_run({ "tgf", (dir / "main" / "m.tgf").string(),
			"gen", "-O", (dir / "out").string(), "-n", "m_parser",
			"--depfile", (dir / "m.d").string() });
		CAPTURE(run.out);
		REQUIRE(run.code == 0);
		const string d = used_file_grammar::read(dir / "m.d");
		CAPTURE(d);
		CHECK(d.find(" " + fs::canonical(dir / "other" / "y.tgf").string()
			+ "\n") != string::npos);
		CHECK(d.find(" " + fs::canonical(dir / "other" / "lib" / "x.tgf")
			.string() + " ") != string::npos);
		CHECK(d.find("main/y.tgf") == string::npos);
		fs::remove_all(dir);
	}

	TEST_CASE("gen --depfile escapes a path as Make reads it") {
		namespace fs = std::filesystem;
		const auto base = fs::temp_directory_path() / "tgf_cli_depfile_esc";
		fs::remove_all(base);
		// a backslash stays as it is, except in a run before a space
		const auto dir = base / R"(dep a#b$c\d\ e)";
		fs::create_directories(dir);
		fs::create_directories(base / "out");
		ofstream(dir / "m.tgf", ios::binary) << "start => \"q\".\n";
		auto run = capture_tgf_run({ "tgf", (dir / "m.tgf").string(),
			"gen", "-O", (base / "out").string(), "-n", "m_parser",
			"--depfile", (base / "m.d").string() });
		CAPTURE(run.out);
		REQUIRE(run.code == 0);
		const string d = used_file_grammar::read(base / "m.d");
		CAPTURE(d);
		CHECK(d.find(fs::canonical(base).string()
			+ R"(/dep\ a\#b$$c\d\\\ e/m.tgf)") != string::npos);
		fs::remove_all(base);
	}
#endif
}

static const string high_range_tgf =
	"start => high+.\nhigh => '\\U000F0000'..'\\U000F0010'.\n";

/// The result of gen on @p src with the options @p opts.
struct gen_run {
	tgf_run_capture run;
	bool written = false;
	string header;
};

static gen_run run_gen(const string& stem, const string& src,
	const vector<string>& opts)
{
	namespace fs = std::filesystem;
	const string dir = fs::temp_directory_path().string() + "/";
	const string path = dir + stem + ".tgf";
	const string header = dir + stem + ".generated.h";
	{
		ofstream f(path);
		f << src;
	}
	fs::remove(header);
	vector<string> args{ "tgf", path, "gen", "-O", dir,
		"-o", stem + ".generated.h", "-n", stem + "_parser" };
	args.insert(args.end(), opts.begin(), opts.end());
	gen_run r;
	r.run = capture_tgf_run(args);
	r.written = fs::exists(header);
	if (r.written) {
		ifstream in(header);
		ostringstream text;
		text << in.rdbuf();
		r.header = text.str();
	}
	fs::remove(path);
	fs::remove(header);
	return r;
}

TEST_SUITE("tgf cli: gen terminal type") {

	TEST_CASE("gen --terminal-type char32_t loads a range above U+007F") {
		gen_run r = run_gen("tgf_cli_tt_c32", high_range_tgf,
			{ "--terminal-type", "char32_t" });
		CHECK(r.run.code == 0);
		REQUIRE(r.written);
		CHECK(r.header.find("using terminal_type = char32_t;")
			!= string::npos);
		CHECK(r.header.find("static_cast<terminal_type>(0xf0000)")
			!= string::npos);
		CHECK(r.header.find("o.codec.decode") == string::npos);
		CHECK(r.header.find("recoders.h") == string::npos);
	}

	TEST_CASE("gen trims spaces from the two type texts") {
		// a quoted value keeps its spaces, which the option read trims
		gen_run r = run_gen("tgf_cli_tt_c32_sp", high_range_tgf,
			{ "--terminal-type", "\" char32_t \"",
			  "--char-type", "\" char \"" });
		CHECK(r.run.code == 0);
		REQUIRE(r.written);
		CHECK(r.header.find("using terminal_type = char32_t;")
			!= string::npos);
		CHECK(r.header.find("using char_type     = char;")
			!= string::npos);
		CHECK(r.header.find("static_cast<terminal_type>(0xf0000)")
			!= string::npos);
	}

	TEST_CASE("gen --utf8 keeps the UTF-8 recoders") {
		gen_run r = run_gen("tgf_cli_tt_utf8", high_range_tgf,
			{ "--utf8", "true" });
		CHECK(r.run.code == 0);
		REQUIRE(r.written);
		CHECK(r.header.find("using terminal_type = char32_t;")
			!= string::npos);
		CHECK(r.header.find(
			"o.codec.decode = idni::utf8_to_u32_conv;")
			!= string::npos);
	}

	TEST_CASE("gen with no type option keeps char terminals") {
		gen_run r = run_gen("tgf_cli_tt_none",
			"start => 'a'..'z'.\n", {});
		CHECK(r.run.code == 0);
		REQUIRE(r.written);
		CHECK(r.header.find("using terminal_type = char;")
			!= string::npos);
		CHECK(r.header.find("o.codec") == string::npos);

		gen_run high = run_gen("tgf_cli_tt_none_high",
			high_range_tgf, {});
		CHECK(high.run.code == 1);
		CHECK_FALSE(high.written);
		CHECK(high.run.out.find(
			parser_strings::messages::char_class_range_byte)
			!= string::npos);
	}

	TEST_CASE("gen --terminal-type bool keeps a bit grammar") {
		gen_run r = run_gen("tgf_cli_tt_bool", "start => '\\x01'+.\n",
			{ "--terminal-type", "bool", "--decoder", "my::dec" });
		CHECK(r.run.code == 0);
		REQUIRE(r.written);
		CHECK(r.header.find("using terminal_type = bool;")
			!= string::npos);
		CHECK(r.header.find("o.codec.decode = my::dec;")
			!= string::npos);
		CHECK(r.header.find("'\\0', '\\x1', ") != string::npos);
	}

	TEST_CASE("gen with an unusable terminal type gives an error") {
		for (const string type : { "wchar_t", "char8_t", "char16_t",
			"signed char", "unsigned char", "unsigned", "long long",
			"const char", "std::uint8_t", "std::byte", "" })
		{
			CAPTURE(type);
			gen_run r = run_gen("tgf_cli_tt_unusable", "start => 'a'.\n",
				{ "--terminal-type", type });
			CHECK(r.run.code == 1);
			CHECK_FALSE(r.written);
			CHECK(r.run.out.find(
				parser_strings::messages::gen_terminal_type_unusable)
				!= string::npos);
			CHECK(r.run.out.find("(value=" + type) != string::npos);
		}
	}

	TEST_CASE("gen writes an alias of char into the header of char") {
		const string src = "start => 'a' | \"bc\" | 'x'..'z'.\n";
		gen_run plain = run_gen("tgf_cli_alias", src, {});
		REQUIRE(plain.written);
		for (const string option : { "--terminal-type", "--char-type" }) {
			CAPTURE(option);
			gen_run r = run_gen("tgf_cli_alias", src,
				{ option, "my::letter" });
			CHECK(r.run.code == 0);
			REQUIRE(r.written);
			CHECK(r.header.find("= my::letter;") != string::npos);
			string text = r.header;
			for (size_t at; (at = text.find("my::letter"))
				!= string::npos; ) text.replace(at, 10, "char");
			CHECK(text == plain.header);
		}
	}

	TEST_CASE("gen names each unusable type in one run") {
		gen_run r = run_gen("tgf_cli_both_unusable", "start => 'a'.\n",
			{ "--char-type", "wchar_t", "--terminal-type", "" });
		CHECK(r.run.code == 1);
		CHECK_FALSE(r.written);
		CHECK(r.run.out.find(
			parser_strings::messages::gen_char_type_unusable)
			!= string::npos);
		CHECK(r.run.out.find(
			parser_strings::messages::gen_terminal_type_unusable)
			!= string::npos);
	}

	TEST_CASE("gen --json gives the error of an unusable type") {
		gen_run r = run_gen("tgf_cli_tt_json", "start => 'a'.\n",
			{ "--json", "true", "--terminal-type", "char16_t" });
		CHECK(r.run.code == 1);
		CHECK_FALSE(r.written);
		CHECK(r.run.out.find(
			parser_strings::messages::gen_terminal_type_unusable)
			!= string::npos);
		CHECK(r.run.out.find("\"status\"") != string::npos);
	}

	TEST_CASE("gen --char-type char keeps the header") {
		const string src = "start => 'a' | \"bc\" | 'x'..'z'.\n";
		gen_run plain = run_gen("tgf_cli_ct_char", src, {});
		gen_run typed = run_gen("tgf_cli_ct_char", src,
			{ "--char-type", "char" });
		CHECK(plain.run.code == 0);
		CHECK(typed.run.code == 0);
		REQUIRE(plain.written);
		REQUIRE(typed.written);
		CHECK(typed.header == plain.header);
		CHECK(typed.header.find("using char_type     = char;")
			!= string::npos);
	}

	TEST_CASE("gen with an unusable char type gives an error") {
		for (const string type : { "char32_t", "wchar_t", "char8_t",
			"char16_t", "signed char", "unsigned char", "bool",
			"const char", "std::uint8_t", "" })
		{
			CAPTURE(type);
			gen_run r = run_gen("tgf_cli_ct_unusable", "start => 'a'.\n",
				{ "--char-type", type });
			CHECK(r.run.code == 1);
			CHECK_FALSE(r.written);
			CHECK(r.run.out.find(
				parser_strings::messages::gen_char_type_unusable)
				!= string::npos);
			CHECK(r.run.out.find("(value=" + type) != string::npos);
		}
	}

	TEST_CASE("gen --utf8 wins over the two type options") {
		gen_run r = run_gen("tgf_cli_ct_utf8", high_range_tgf,
			{ "--char-type", "char32_t", "--terminal-type", "char16_t",
				"--utf8", "true" });
		CHECK(r.run.code == 0);
		REQUIRE(r.written);
		CHECK(r.header.find("using char_type     = char;")
			!= string::npos);
		CHECK(r.header.find("using terminal_type = char32_t;")
			!= string::npos);
	}

	TEST_CASE("gen of a grammar with ranges only reads no terminal") {
		gen_run ranges = run_gen("tgf_cli_ranges_only",
			"start => ('a'..'z' | 'A'..'Z')+.\n", {});
		CHECK(ranges.run.code == 0);
		REQUIRE(ranges.written);
		CHECK(ranges.header.find("const auto& ts") == string::npos);
		gen_run plain = run_gen("tgf_cli_ranges_and_a",
			"start => ('a'..'z' | '_')+.\n", {});
		CHECK(plain.run.code == 0);
		REQUIRE(plain.written);
		CHECK(plain.header.find("const auto& ts = terminals();")
			!= string::npos);
	}
}

TEST_SUITE("tgf cli: derived character classes") {

	TEST_CASE("grammar --char-class-report lists unescaped as derived") {
		string json = json_path();
		string out = capture_tgf_run({ "tgf", json, "grammar",
			"--char-class-report" }).out;
		CHECK(out.find("derived:") != string::npos);
		CHECK(out.find("unescaped") != string::npos);
		CHECK(out.find("rejected:") != string::npos);
	}

	TEST_CASE("parse --derive-char-classes false matches the default") {
		string json = json_path();
		string on = capture_tgf_run({ "tgf", json, "parse",
			"-e", "\"a\"", "-c", "false" }).out;
		string off = capture_tgf_run({ "tgf", json, "parse",
			"-e", "\"a\"", "-c", "false",
			"--derive-char-classes", "false" }).out;
		CHECK(!on.empty());
		CHECK(on == off);
	}

	TEST_CASE("parse --derive-char-classes false turns the classes off") {
		string json = json_path();
		string on = capture_tgf_run({ "tgf", json, "parse",
			"-e", "\"a", "-v", "detailed" }).out;
		string off = capture_tgf_run({ "tgf", json, "parse",
			"-e", "\"a", "-v", "detailed",
			"--derive-char-classes", "false" }).out;
		CHECK(on.find("expecting unescaped") != string::npos);
		CHECK(off.find("expecting unescaped") == string::npos);
		CHECK(on != off);
	}
}

TEST_SUITE("tgf cli: negation prefix") {

	TEST_CASE("--negation-prefix false keeps the old body") {
		namespace fs = std::filesystem;
		const string path = (fs::temp_directory_path()
			/ "tgf_cli_negation_prefix.tgf").string();
		{
			ofstream f(path);
			f << "@use char classes any.\n"
				"start => any_run & ~('a' any_run).\n"
				"any_run => null | any_run any.\n";
		}
		string on = capture_tgf_run({ "tgf", path, "grammar" }).out;
		string off = capture_tgf_run({ "tgf", path, "grammar",
			"--negation-prefix", "false" }).out;
		CHECK(on.find("# prefix test") != string::npos);
		CHECK(off.find("# prefix test") == string::npos);
		CHECK(off.find("# conjunctive") != string::npos);
		for (const char* in : { "ab", "b", "a", "ba" }) {
			string a = capture_tgf_run({ "tgf", path, "parse",
				"-e", in, "-c", "false" }).out;
			string b = capture_tgf_run({ "tgf", path, "parse",
				"-e", in, "-c", "false", "--negation-prefix", "false" }).out;
			const bool fails = a.find("Syntax Error") != string::npos;
			CHECK(fails == (b.find("Syntax Error") != string::npos));
			// a prefix test keeps no item of the tail,
			// so an error lists fewer symbols
			if (!fails) CHECK(a == b);
		}
		CHECK(capture_tgf_run({ "tgf", path, "parse", "-e", "ab", "-c",
			"false" }).out.find("Syntax Error") != string::npos);
		fs::remove(path);
	}

	// A free head gives a suffix test, and a free tail a prefix test.
	TEST_CASE("a suffix test has its own mark in the text and the JSON") {
		namespace fs = std::filesystem;
		const string path = (fs::temp_directory_path()
			/ "tgf_cli_suffix_test.tgf").string();
		{
			ofstream f(path);
			f << "@use char classes any.\n"
				"start => s | t.\n"
				"s => any_run & (any_run q).\n"
				"t => 'x' any_run & ('x' q any_run).\n"
				"q => 'b' | 'a' 'b'.\n"
				"any_run => null | any_run any.\n";
		}
		auto lines_with = [](const string& out, const string& mark) {
			size_t n = 0;
			istringstream lines(out);
			for (string line; getline(lines, line);)
				n += line.find(mark) != string::npos;
			return n;
		};
		const string on = capture_tgf_run({ "tgf", path, "grammar" }).out,
			off = capture_tgf_run({ "tgf", path, "grammar",
				"--conjunct-prefix", "false" }).out;
		CHECK(lines_with(on, "# suffix test") == 1);
		CHECK(lines_with(on, "# prefix test") == 1);
		CHECK(lines_with(on, "# prefix test\t # suffix test") == 0);
		CHECK(lines_with(on, "s(") != 0);
		CHECK(lines_with(off, "# suffix test") == 0);
		CHECK(lines_with(off, "# prefix test") == 0);
		const string json_on = capture_tgf_run({ "tgf", path, "grammar",
			"--json" }).out, json_off = capture_tgf_run({ "tgf", path,
			"grammar", "--json", "--conjunct-prefix", "false" }).out;
		auto count = [](const string& s, const string& what) {
			size_t n = 0;
			for (size_t at = s.find(what); at != string::npos;
				at = s.find(what, at + 1)) ++n;
			return n;
		};
		CHECK(count(json_on, "\"suffix_test\":true") == 1);
		CHECK(count(json_on, "\"prefix_test\":true") == 1);
		CHECK(count(json_on, "# suffix test") == 1);
		CHECK(count(json_off, "\"suffix_test\":true") == 0);
		CHECK(count(json_off, "\"suffix_test\":false")
			== count(json_off, "\"prefix_test\":false"));
		fs::remove(path);
	}
}

TEST_SUITE("tgf cli: negation cycles") {

	TEST_CASE("tgf parse reports a negation cycle") {
		namespace fs = std::filesystem;
		const string path = (fs::temp_directory_path()
			/ "tgf_cli_negation_cycle.tgf").string();
		ofstream(path) << "start => a.\na => d & ~b.\nb => d & ~a.\n"
			"d => \"x\".\n";
		auto r = capture_tgf_run({ "tgf", path, "parse", "-c", "false",
			"-e", "x" });
		fs::remove(path);
		const string all = r.out + r.err;
		CHECK(r.code == 1);
		CHECK_MESSAGE(all.find(parser_strings::messages::negation_cycle_span)
			!= string::npos, all);
		CHECK_MESSAGE(all.find("name=a, b") != string::npos, all);
	}

	// `q` does not reach the cycle of `a` and `b`
	const string warn_cycle = "start => a | 'q'.\na => d & ~b.\n"
		"b => d & ~a.\nd => \"x\".\n";
	const string empty_cycle = "start => a 'q'.\na => e & ~a.\n"
		"e => null.\n";
	const string no_cycle = "start => a | 'q'.\na => d & ~b.\n"
		"b => 'y'.\nd => \"x\".\n";
	// only the variant `on` enables the cycle of `a` and `b`
	const string guarded = "@variants on: g1; off: g2.\n"
		"@variant off.\nstart => a | 'q'.\na => d & ~b.\n"
		"b[g1] => d & ~a.\nb[g2] => d.\nd => \"x\".\n";
	const string unproductive = "start => missing_rule | 'a'.\n";

	static size_t count_of(const string& text, string_view part) {
		size_t n = 0;
		for (size_t at = text.find(part); at != string::npos;
			at = text.find(part, at + 1)) ++n;
		return n;
	}

	// Run `tgf <grammar> <args...>` on the grammar text @p src. The input
	// `q` is the expression of parse and the one row of test.
	static tgf_run_capture run_on(const string& src, const string& command,
		const vector<string>& extra = {})
	{
		namespace fs = std::filesystem;
		const string g = (fs::temp_directory_path()
			/ "tgf_cli_cycle_report.tgf").string();
		const string t = (fs::temp_directory_path()
			/ "tgf_cli_cycle_report.tgf.test").string();
		ofstream(g) << src;
		ofstream(t) << "start : q.\n";
		vector<string> args{ "tgf", g, command };
		// test has no color option
		if (command == "test") args.push_back(t);
		else args.insert(args.end(), { "-c", "false" });
		if (command == "parse") args.insert(args.end(), { "-e", "q" });
		args.insert(args.end(), extra.begin(), extra.end());
		auto r = capture_tgf_run(args);
		fs::remove(g), fs::remove(t);
		return r;
	}

	TEST_CASE("each command prints a negation cycle warning once") {
		for (const string cmd : { "grammar", "parse", "test" }) {
			auto r = run_on(warn_cycle, cmd);
			CHECK_MESSAGE(r.code == 0, (cmd + "\n" + r.out));
			CHECK_MESSAGE(count_of(r.out, parser_strings::messages
				::negation_cycle_possible) == 1, (cmd + "\n" + r.out));
			CHECK_MESSAGE(r.out.find("name=a, b") != string::npos,
				(cmd + "\n" + r.out));
		}
	}

	TEST_CASE("each command stops on a negation cycle error") {
		for (const string cmd : { "grammar", "parse", "test" }) {
			auto r = run_on(empty_cycle, cmd);
			CHECK_MESSAGE(r.code == 1, (cmd + "\n" + r.out));
			CHECK_MESSAGE(count_of(r.out, parser_strings::messages
				::negation_cycle_empty) == 1, (cmd + "\n" + r.out));
			// the command stops before its work
			CHECK_MESSAGE(r.out.find("running test") == string::npos,
				(cmd + "\n" + r.out));
			CHECK_MESSAGE(r.out.find("G0:") == string::npos,
				(cmd + "\n" + r.out));
		}
	}

	TEST_CASE("each command prints no cycle message without a cycle") {
		for (const string cmd : { "grammar", "parse", "test" }) {
			auto r = run_on(no_cycle, cmd);
			CHECK_MESSAGE(r.code == 0, (cmd + "\n" + r.out));
			CHECK_MESSAGE(r.out.find("Negations") == string::npos,
				(cmd + "\n" + r.out));
		}
	}

	TEST_CASE("the cycle report follows the variant of the command") {
		auto on = run_on(guarded, "grammar", { "--variant", "on" });
		CHECK_MESSAGE(count_of(on.out, parser_strings::messages
			::negation_cycle_possible) == 1, on.out);
		auto off = run_on(guarded, "grammar", { "--variant", "off" });
		CHECK_MESSAGE(off.out.find("Negations") == string::npos, off.out);
		auto def = run_on(guarded, "grammar");
		CHECK_MESSAGE(def.out.find("Negations") == string::npos, def.out);
	}

	TEST_CASE("test JSON summary omits an info-only report") {
		auto r = run_on(no_cycle, "test", { "--json" });
		CHECK_MESSAGE(r.code == 0, r.out);
		CHECK_MESSAGE(r.out.find("\"test_summary\"") != string::npos,
			r.out);
		CHECK_MESSAGE(r.out.find("\"report\"") == string::npos, r.out);
		CHECK_MESSAGE(r.out.find("Scope.") == string::npos, r.out);
	}

	TEST_CASE("test JSON summary carries a load warning") {
		auto r = run_on(warn_cycle, "test", { "--json" });
		CHECK_MESSAGE(r.code == 0, r.out);
		CHECK_MESSAGE(r.out.find("\"test_summary\"") != string::npos,
			r.out);
		CHECK_MESSAGE(r.out.find("\"report\"") != string::npos, r.out);
		CHECK_MESSAGE(r.out.find("Negations can form a cycle")
			!= string::npos, r.out);
	}

	TEST_CASE("a JSON command carries the cycle report") {
		auto w = run_on(warn_cycle, "parse", { "--json" });
		CHECK_MESSAGE(w.code == 0, w.out);
		CHECK_MESSAGE(count_of(w.out, parser_strings::messages
			::negation_cycle_possible) == 1, w.out);
		auto e = run_on(empty_cycle, "parse", { "--json" });
		CHECK_MESSAGE(e.code == 1, e.out);
		CHECK_MESSAGE(e.out.find("\"status\":\"error\"") != string::npos,
			e.out);
		CHECK_MESSAGE(count_of(e.out, parser_strings::messages
			::negation_cycle_empty) == 1, e.out);
	}

	// The option goes to the current repository, so it must not reach the
	// next test.
	TEST_CASE("unproductive-error stops the tool and names the nonterminal") {
		options_repository repo;
		options_scope scope(repo);
		auto warning = run_on(unproductive, "grammar");
		CHECK_MESSAGE(warning.code == 0, warning.out);
		auto error = run_on(unproductive, "grammar",
			{ "--unproductive-error" });
		CHECK_MESSAGE(error.code != 0, error.out);
		CHECK_MESSAGE(count_of(error.out, parser_strings::messages
			::unproductive_nonterminal) == 1, error.out);
		CHECK_MESSAGE(count_of(error.out, "name=missing_rule") == 1,
			error.out);
	}

	TEST_CASE("unproductive-error keeps the variant of the command") {
		options_repository repo;
		options_scope scope(repo);
		auto on = run_on(guarded, "grammar",
			{ "--unproductive-error", "--variant", "on" });
		CHECK_MESSAGE(on.code == 0, on.out);
		CHECK_MESSAGE(count_of(on.out, parser_strings::messages
			::negation_cycle_possible) == 1, on.out);
		auto off = run_on(guarded, "grammar",
			{ "--unproductive-error", "--variant", "off" });
		CHECK_MESSAGE(off.code == 0, off.out);
		CHECK_MESSAGE(off.out.find("Negations") == string::npos, off.out);
	}

	TEST_CASE("unproductive-error prints the cycle report once") {
		for (const string cmd : { "grammar", "parse", "test" }) {
			options_repository repo;
			options_scope scope(repo);
			auto w = run_on(warn_cycle, cmd, { "--unproductive-error" });
			CHECK_MESSAGE(w.code == 0, (cmd + "\n" + w.out));
			CHECK_MESSAGE(count_of(w.out, parser_strings::messages
				::negation_cycle_possible) == 1, (cmd + "\n" + w.out));
			auto e = run_on(empty_cycle, cmd, { "--unproductive-error" });
			CHECK_MESSAGE(e.code == 1, (cmd + "\n" + e.out));
			CHECK_MESSAGE(count_of(e.out, parser_strings::messages
				::negation_cycle_empty) == 1, (cmd + "\n" + e.out));
		}
	}
}

TEST_SUITE("tgf cli: report colors") {

	TEST_CASE("a failed parse with -c false prints no escape sequence") {
		string off = capture_tgf_run({ "tgf", json_path(),
			"parse", "-c", "false", "-e", "{" }).out;
		CHECK_FALSE(off.empty());
		CHECK(off.find('\x1b') == string::npos);
		// The same failure with colors on proves the check sees colors.
		string on = capture_tgf_run({ "tgf", json_path(),
			"parse", "-c", "true", "-e", "{" }).out;
		CHECK(on.find('\x1b') != string::npos);
	}

	TEST_CASE("a command error with -c false prints no escape sequence") {
		string off = capture_tgf_run({ "tgf", "parse", "-c", "false",
			"-e", "1" }).out;
		CHECK_FALSE(off.empty());
		CHECK(off.find('\x1b') == string::npos);
	}

	TEST_CASE("a command report follows its output terminal by default") {
		options_repository mine;
		options_scope scope(mine);
		auto r = capture_tgf_run({ "tgf", "parse", "-e", "1" }, "", false);
		CHECK(r.code == 1);
		REQUIRE_FALSE(r.err.empty());
		CHECK((r.err.find('\x1b') != string::npos) == term::is_tty(stderr));
	}

	TEST_CASE("TGF_COLORS controls command reports in a pipe") {
		auto current = env_value("TGF_COLORS");
		REQUIRE(current.has_value());
		auto saved = std::move(current).value();
		for (const char* value : { "false", "true" }) {
			options_repository mine;
			options_scope scope(mine);
			test_setenv("TGF_COLORS", value);
			auto r = capture_tgf_run({ "tgf", "parse", "-e", "1" }, "", false);
			CHECK(r.code == 1);
			CHECK_FALSE(r.err.empty());
			CHECK((r.err.find('\x1b') != string::npos) == (string(value) == "true"));
		}
		if (saved) test_setenv("TGF_COLORS", saved->c_str());
		else test_unsetenv("TGF_COLORS");
	}
}

TEST_SUITE("tgf cli: parse exit code") {

	TEST_CASE("-e: a valid input gives 0, a syntax error gives 1") {
		CHECK(capture_tgf_run({ "tgf", json_path(), "parse", "-e",
			"[1,2]" }).code == 0);
		CHECK(capture_tgf_run({ "tgf", json_path(), "parse", "-e",
			"[1," }).code == 1);
	}

	TEST_CASE("-i <file>: a valid input gives 0, a syntax error gives 1") {
		namespace fs = std::filesystem;
		const auto dir = fs::temp_directory_path();
		const string good = (dir / "tgf_cli_exit_good.json").string();
		const string bad = (dir / "tgf_cli_exit_bad.json").string();
		ofstream(good) << "{\"a\":[1]}";
		ofstream(bad) << "{\"a\":";
		CHECK(capture_tgf_run({ "tgf", json_path(), "parse", "-i",
			good }).code == 0);
		CHECK(capture_tgf_run({ "tgf", json_path(), "parse", "-i",
			bad }).code == 1);
		fs::remove(good);
		fs::remove(bad);
	}

	TEST_CASE("-i -: stdin gives the same exit codes") {
		CHECK(capture_tgf_run({ "tgf", json_path(), "parse", "-i", "-" },
			"true").code == 0);
		CHECK(capture_tgf_run({ "tgf", json_path(), "parse", "-i", "-" },
			"tru").code == 1);
	}

	TEST_CASE("--json gives the same exit codes") {
		CHECK(capture_tgf_run({ "tgf", json_path(), "parse", "--json",
			"-e", "null" }).code == 0);
		CHECK(capture_tgf_run({ "tgf", json_path(), "parse", "--json",
			"-e", "nul" }).code == 1);
	}

	TEST_CASE("--grammar prints before the parse tree") {
		options_repository mine;
		options_scope scope(mine);
		const string tiny = string(PROJECT_SOURCE_DIR)
			+ "/tests/fixtures/tiny.tgf";
		auto r = capture_tgf_run({ "tgf", tiny, "parse", "--grammar",
			"-e", "123", "-c", "false" }, "", false);
		const auto grammar = r.out.find("internal grammar for symbol");
		const auto parsed = r.out.find("parsed graph:");
		REQUIRE(grammar != string::npos);
		REQUIRE(parsed != string::npos);
		CHECK(grammar < parsed);
	}
}

// Each case has its own repository, so no value of an earlier run stays.
TEST_SUITE("tgf cli: highlight") {

	// The output lines of a run that writes errors to their own stream.
	static std::vector<string> lines_of(const string& out) {
		std::vector<string> v;
		std::istringstream is(out);
		for (string l; std::getline(is, l); ) v.push_back(l);
		return v;
	}

	TEST_CASE("-e gives one JSON line for each token, in bytes") {
		options_repository mine;
		options_scope scope(mine);
		auto r = capture_tgf_run({ "tgf", json_path(), "highlight", "-e",
			"{\"\xc3\xa9\":1}" }, "", false);
		CHECK(r.code == 0);
		CHECK(r.err.empty());
		CHECK(lines_of(r.out) == std::vector<string>{
			"{\"start\":0,\"end\":1,\"line\":0,\"col\":0,\"type\":\"type\"}",
			"{\"start\":1,\"end\":5,\"line\":0,\"col\":1,"
				"\"type\":\"string\"}",
			"{\"start\":5,\"end\":6,\"line\":0,\"col\":5,\"type\":\"type\"}",
			"{\"start\":6,\"end\":7,\"line\":0,\"col\":6,"
				"\"type\":\"number\"}",
			"{\"start\":7,\"end\":8,\"line\":0,\"col\":7,\"type\":\"type\"}" });
	}

	TEST_CASE("-i - reads stdin and gives the tokens of -e") {
		options_repository mine;
		options_scope scope(mine);
		const string text = "{\"k\":[1,true,null],\n\"b\":\"x\"}";
		auto e = capture_tgf_run({ "tgf", json_path(), "highlight", "-e",
			text }, "", false);
		auto i = capture_tgf_run({ "tgf", json_path(), "highlight", "-i",
			"-" }, text, false);
		CHECK(e.code == 0);
		CHECK(i.code == 0);
		CHECK(i.out == e.out);
		// the second line starts at byte 20
		CHECK(i.out.find("{\"start\":20,\"end\":23,\"line\":1,\"col\":0,")
			!= string::npos);
	}

	TEST_CASE("--colors prints the input in colors") {
		options_repository mine;
		options_scope scope(mine);
		const string text = "[1,true]";
		auto r = capture_tgf_run({ "tgf", json_path(), "highlight", "-e",
			text, "--colors" }, "", false);
		CHECK(r.code == 0);
		CHECK(r.out.find("\x1b[") != string::npos);
		string plain;
		for (size_t k = 0; k < r.out.size(); ++k) {
			if (r.out[k] == '\x1b') {
				while (k < r.out.size() && r.out[k] != 'm') ++k;
				continue;
			}
			plain += r.out[k];
		}
		CHECK(plain == text);
	}

	TEST_CASE("an input that does not parse still gives tokens and 0") {
		options_repository mine;
		options_scope scope(mine);
		auto r = capture_tgf_run({ "tgf", json_path(), "highlight", "-e",
			"{\"k\":[1," }, "", false);
		CHECK(r.code == 0);
		const auto lines = lines_of(r.out);
		REQUIRE(lines.size() >= 3);
		CHECK(lines.front().starts_with("{\"start\":0,"));
	}

	TEST_CASE("colors has the default false on highlight only") {
		options_repository mine;
		options_scope scope(mine);
		const string help = capture_tgf_run({ "tgf", "highlight", "-h" }).out;
		const auto at = help.find("\t--colors");
		REQUIRE(at != string::npos);
		const string line = help.substr(at, help.find('\n', at) - at);
		CHECK(line.find("(default: false)") != string::npos);
		const string parse = capture_tgf_run({ "tgf", "parse", "-h" }).out;
		const auto p = parse.find("\t--colors");
		REQUIRE(p != string::npos);
		CHECK(parse.substr(p, parse.find('\n', p) - p)
			.find("(default: true)") != string::npos);
		auto run_in_own = [](std::vector<string> args) {
			options_repository own;
			options_scope own_scope(own);
			return capture_tgf_run(args, "", false);
		};
		auto off = run_in_own({ "tgf", json_path(), "highlight", "-e", "[1]",
			"-c", "false" });
		auto plain = run_in_own({ "tgf", json_path(), "highlight", "-e",
			"[1]" });
		CHECK(plain.out == off.out);
		CHECK(plain.out.find("\x1b[") == string::npos);
	}

	TEST_CASE("a grammar that does not load gives 1") {
		options_repository mine;
		options_scope scope(mine);
		namespace fs = std::filesystem;
		const string bad = (fs::temp_directory_path()
			/ "tgf_cli_highlight_bad.tgf").string();
		ofstream(bad) << "start => .\n";
		auto r = capture_tgf_run({ "tgf", bad, "highlight", "-e", "x" },
			"", false);
		CHECK(r.code == 1);
		CHECK(r.out.find("{\"start\"") == string::npos);
		CHECK_FALSE(r.err.empty());
		fs::remove(bad);
	}
}

// Both variants parse the same words, each with its own token type.
static string head_tgf(const string& directive) {
	return "@use char class alpha, alnum, space, any.\n"
		"@variants v1: g1; v2: g2.\n"
		"@variant v1.\n"
		"@highlight keyword: word_a; string: word_b.\n" + directive +
		"start     => _ [ directive _ ] item (_ item)* _.\n"
		"head      => _ [ directive ] [ rest ].\n"
		"rest      => any+ & ~('@' any*).\n"
		"directive => '@' key ' ' value '.'.\n"
		"key       => \"variant\" | \"other\".\n"
		"value     => alnum+.\n"
		"item[g1]  => word_a.\n"
		"item[g2]  => word_b.\n"
		"word_a    => alpha+.\n"
		"word_b    => alpha+.\n"
		"_         => space*.\n";
}

static const char* head_pattern = "directive > (key > \"variant\") % (value)";

TEST_SUITE("tgf cli: highlight variant") {

	namespace fs = std::filesystem;

	// The path of a new grammar file with @p directive.
	static string head_file(const string& name, const string& directive) {
		const string path = (fs::temp_directory_path() / name).string();
		ofstream(path) << head_tgf(directive);
		return path;
	}

	static string last_line(const string& out) {
		std::istringstream is(out);
		string last;
		for (string l; std::getline(is, l); ) last = l;
		return last;
	}

	TEST_CASE("the head of the text selects the variant of the tokens") {
		options_repository mine;
		options_scope scope(mine);
		const string g = head_file("tgf_cli_head_variant.tgf",
			string("@highlight variant: head, ") + head_pattern + ".\n");
		auto plain = capture_tgf_run({ "tgf", g, "highlight", "-e", "abc" },
			"", false);
		CHECK(plain.code == 0);
		CHECK(plain.err.empty());
		CHECK(last_line(plain.out).find("\"type\":\"keyword\"")
			!= string::npos);
		auto v2 = capture_tgf_run({ "tgf", g, "highlight", "-e",
			"@variant v2.\nabc" }, "", false);
		CHECK(v2.code == 0);
		CHECK(v2.err.empty());
		CHECK(last_line(v2.out) == "{\"start\":13,\"end\":16,\"line\":1,"
			"\"col\":0,\"type\":\"string\"}");
		fs::remove(g);
	}

	TEST_CASE("an unknown head variant prints a warning and gives 0") {
		options_repository mine;
		options_scope scope(mine);
		const string g = head_file("tgf_cli_head_unknown.tgf",
			string("@highlight variant: head, ") + head_pattern + ".\n");
		auto r = capture_tgf_run({ "tgf", g, "highlight", "-e",
			"@variant v9.\nabc" }, "", false);
		CHECK(r.code == 0);
		CHECK(r.err.find(parser_strings::messages::unknown_variant)
			!= string::npos);
		CHECK(r.err.find("v9") != string::npos);
		CHECK(last_line(r.out).find("\"type\":\"keyword\"")
			!= string::npos);
		fs::remove(g);
	}

	TEST_CASE("--highlight-variant sets the head rule and the pattern") {
		options_repository mine;
		options_scope scope(mine);
		const string g = head_file("tgf_cli_head_option.tgf", "");
		const string text = "@variant v2.\nabc";
		auto off = capture_tgf_run({ "tgf", g, "highlight", "-e", text },
			"", false);
		CHECK(off.code == 0);
		CHECK(last_line(off.out).find("\"type\":\"keyword\"")
			!= string::npos);
		auto on = capture_tgf_run({ "tgf", g, "highlight", "-e", text,
			"--highlight-variant", string("head, ") + head_pattern },
			"", false);
		CHECK(on.code == 0);
		CHECK(on.err.empty());
		CHECK(last_line(on.out).find("\"type\":\"string\"")
			!= string::npos);
		fs::remove(g);
	}
}

TEST_SUITE("tgf cli: trim keeps the root") {

	TEST_CASE("parse --trim start prints the tree with the root") {
		namespace fs = std::filesystem;
		const string path = (fs::temp_directory_path()
			/ "tgf_cli_trim_root.tgf").string();
		{
			ofstream f(path);
			f << "start => 'a'.\n";
		}
		auto r = capture_tgf_run({ "tgf", path, "parse", "--trim",
			"start", "-e", "a", "-c", "false" });
		CHECK(r.code == 0);
		CHECK(r.out.find("parsed graph:\n\tstart(") != string::npos);
		CHECK(r.out.find("\t\t'a'[0, 1]") != string::npos);
		fs::remove(path);
	}

	TEST_CASE("set trim start in the REPL, then a parse") {
		const string tiny = string(PROJECT_SOURCE_DIR)
			+ "/tests/fixtures/tiny.tgf";
		auto r = capture_tgf_run({ "tgf", tiny, "repl", "-c", "false",
			"-e", "set trim start . parse 123" });
		CHECK(r.code == 0);
		CHECK(r.out.find("parsed graph:\n\tstart(") != string::npos);
		CHECK(r.out.find("\t\tnum(") != string::npos);
	}
}

TEST_SUITE("tgf cli: regular") {

	// w has a proven longest end, its helper has none, p embeds itself, and
	// the start does not reach unused
	static tgf_run_capture run_regular(const vector<string>& names) {
		namespace fs = std::filesystem;
		const string path = (fs::temp_directory_path()
			/ "tgf_cli_regular.tgf").string();
		ofstream(path) << "start => w | start ',' w | p.\n"
			"w => 'a'+ !>'b'.\np => '(' p ')' | 'c'.\nunused => 'd'.\n";
		vector<string> args{ "tgf", path, "regular" };
		args.insert(args.end(), names.begin(), names.end());
		auto r = capture_tgf_run(args);
		fs::remove(path);
		return r;
	}

	TEST_CASE("regular prints the counts and the four lists") {
		auto r = run_regular({});
		CHECK(r.code == 0);
		CHECK(r.out == "reachable 4, regular 2, not regular 2, predicted 1\n"
			"predicted (size, DFA states, references, name):\n"
			"\t5\t3\t1\tw\n"
			"not regular (name: reason):\n"
			"\tp: self-embedding: p in the middle of a rule of p\n"
			"\tstart: references p, which is not regular\n"
			"longest end (name):\n"
			"\tw\n"
			"all ends (name: reason):\n"
			"\t__E_w_0: a character that continues it can follow it: U+61\n");
	}

	TEST_CASE("regular with names prints one entry for each name") {
		auto r = run_regular({ "w", "p", "unused", "nosuch" });
		CHECK(r.code == 0);
		CHECK(r.out == "reachable 4, regular 2, not regular 2, predicted 1\n"
			"w (size 5, DFA states 3) =\n"
			"\t([a] ([a]* >[\\x00-ac-\\u{ffffffff}]|eof))\n"
			"\tlongest end\n"
			"p: not regular: self-embedding: p in the middle of a rule of p\n"
			"unused: not reachable\n"
			"nosuch: not reachable\n");
	}
}

// On Windows tgf_main reads the command line of the test process instead.
#ifndef _WIN32
TEST_SUITE("tgf cli: tgf_main") {

	TEST_CASE("tgf_main gives its arguments to tgf_run") {
		string a0 = "tgf", a1 = "-h";
		char* argv[] = { a0.data(), a1.data(), nullptr };
		ostringstream os;
		streambuf* old_out = cout.rdbuf(os.rdbuf());
		int rc = tgf_main(2, argv);
		cout.rdbuf(old_out);
		CHECK(rc == 0);
		CHECK(os.str().find("Commands:") != string::npos);
	}
}
#endif // _WIN32

TEST_SUITE("tgf cli: tgf_command") {

	TEST_CASE("tgf_command_spec gives the entry of each command") {
		const std::pair<tgf_command, string> names[] = {
			{ tgf_command::grammar, "grammar" },
			{ tgf_command::parse, "parse" },
			{ tgf_command::highlight, "highlight" },
			{ tgf_command::gen, "gen" },
			{ tgf_command::repl, "repl" },
			{ tgf_command::serve, "serve" },
			{ tgf_command::connect, "connect" },
			{ tgf_command::test, "test" },
			{ tgf_command::regular, "regular" },
		};
		CHECK(tgf_option_set().commands.size() == std::size(names));
		for (const auto& [c, name] : names) {
			CAPTURE(name);
			CHECK(tgf_command_spec(c).name == name);
		}
		CHECK(tgf_args_config().default_command == "repl");
		CHECK(tgf_args_config().default_command_when_inputs == "repl");
	}
}

// Checks the lines of a rendered parse tree: after the header line, line k
// has k + 1 tabs and the id depth - 1 - k. It keeps no copy of the text.
struct tree_text_check_buf : std::streambuf {
	explicit tree_text_check_buf(size_t depth) : depth(depth) {
		setp(buf, buf + sizeof buf);
	}
	size_t depth, lines = 0, bad = 0, tabs = 0;
	uint64_t id = 0;
	bool in_id = false;
	char buf[4096];
	void scan() {
		for (char* c = pbase(); c != pptr(); ++c) {
			if (*c == '\t') ++tabs;
			else if (*c == '(') in_id = true;
			else if (*c == ')') in_id = false;
			else if (in_id) id = id * 10 + uint64_t(*c - '0');
			else if (*c == '\n') {
				// line 0 is the header "parsed graph:"
				if (lines != 0 && (tabs != lines
						|| id != depth - lines))
					++bad;
				++lines, tabs = 0, id = 0;
			}
		}
		setp(buf, buf + sizeof buf);
	}
	int overflow(int c) override {
		scan();
		if (c != traits_type::eof()) *pptr() = char(c), pbump(1);
		return 0;
	}
	int sync() override { return scan(), 0; }
};

TEST_SUITE("tgf cli: accessor tables") {
	TEST_CASE("repeated calls return the same table objects") {
		CHECK(&tgf_option_set() == &tgf_option_set());
		CHECK(&tgf_repl_option_set() == &tgf_repl_option_set());
		CHECK(&tgf_grammar_commands() == &tgf_grammar_commands());
		CHECK(&tgf_surface_rows() == &tgf_surface_rows());
		CHECK(&tgf_surfaces() == &tgf_surfaces());
		CHECK(&tgf_args_config() == &tgf_args_config());
	}
}

TEST_SUITE("tgf cli: render_text") {
	TEST_CASE("the parse tree of a chain 30000 levels deep renders each "
		"level on its own line with one more tab")
	{
		using jt = format::json::tree;
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator::options opt;
		opt.colors = false;
		tgf_repl_evaluator re(opt);
		// the text grows with the square of the depth
		constexpr size_t depth = 30000;
		auto node = [](size_t id, tref child) {
			trefs v{ jt::build_pair("symbol", jt::build_string("a")),
				jt::build_pair("id", jt::build_number(
					static_cast<double>(id))),
				jt::build_pair("range", jt::build_array({
					jt::build_number(0), jt::build_number(0) })) };
			if (child) v.push_back(jt::build_pair("children",
				jt::build_array({ child })));
			return jt::build_object(v);
		};
		tref t = node(0, nullptr);
		for (size_t i = 1; i != depth; ++i) t = node(i, t);
		cmd_result r;
		r.cmd = "parse";
		r.data = jt::geth(jt::build_object({
			jt::build_pair("tree", t) }));
		tree_text_check_buf buf(depth);
		std::ostream os(&buf);
		re.render_text(r, os);
		os.flush();
		CHECK(buf.lines == depth + 1);
		CHECK(buf.bad == 0);
	}
}

TEST_SUITE("tgf cli: shared argument reader") {
	TEST_CASE("multiple info flags print only the first result") {
		options_repository mine;
		options_scope scope(mine);
		REQUIRE(options().declare(tgf_option_set()).has_value());
		string a0 = "tgf", a1 = "--version", a2 = "--license";
		char* argv[] = { a0.data(), a1.data(), a2.data() };
		std::ostringstream out, err;
		auto* old_out = std::cout.rdbuf(out.rdbuf());
		auto* old_err = std::cerr.rdbuf(err.rdbuf());
		int code = -1;
		auto args = tgf_read_args(3, argv, tgf_args_config(), code);
		std::cout.rdbuf(old_out);
		std::cerr.rdbuf(old_err);
		CHECK_FALSE(args.has_value());
		CHECK(code == 0);
		CHECK(out.str() == string(tauparser::full_version()) + "\n");
		CHECK(err.str().empty());
	}
}

TEST_SUITE("tgf cli: info flag priority") {
	TEST_CASE("only the highest-priority info flag prints") {
		auto version_value = env_value("TGF_VERSION");
		REQUIRE(version_value.has_value());
		auto saved_version = std::move(version_value).value();
		auto license_value = env_value("TGF_LICENSE");
		REQUIRE(license_value.has_value());
		auto saved_license = std::move(license_value).value();
		auto help_value = env_value("TGF_HELP");
		REQUIRE(help_value.has_value());
		auto saved_help = std::move(help_value).value();
		test_unsetenv("TGF_VERSION");
		test_unsetenv("TGF_LICENSE");
		test_unsetenv("TGF_HELP");
		auto run = [](std::vector<std::string> args) {
			options_repository mine;
			options_scope scope(mine);
			return capture_tgf_run(args, "", false);
		};
		auto version_result = run({ "tgf", "--version", "--license" });
		CHECK(version_result.code == 0);
		CHECK(version_result.out == run({ "tgf", "--version" }).out);
		auto help_result = run({ "tgf", "--version", "--license", "--help" });
		CHECK(help_result.code == 0);
		CHECK(help_result.out == run({ "tgf", "--help" }).out);
		if (saved_version) test_setenv("TGF_VERSION", saved_version->c_str());
		else test_unsetenv("TGF_VERSION");
		if (saved_license) test_setenv("TGF_LICENSE", saved_license->c_str());
		else test_unsetenv("TGF_LICENSE");
		if (saved_help) test_setenv("TGF_HELP", saved_help->c_str());
		else test_unsetenv("TGF_HELP");
	}
}

TEST_SUITE("tgf cli: the REPL on the evaluator base") {

	static string tiny_grammar() {
		return string(PROJECT_SOURCE_DIR) + "/tests/fixtures/tiny.tgf";
	}

	TEST_CASE("a cut text gives the info incomplete input") {
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator::options opt;
		opt.colors = false;
		tgf_repl_evaluator re(tiny_grammar(), opt);
		auto r = re.eval("p");
		REQUIRE(r.has_value());
		CHECK(r.value() == 2);
		CHECK(r.report().nodes().size() == 1);
		std::ostringstream os;
		r.report().print(os, term::colors(false));
		CHECK(os.str().find(parser_strings::messages::incomplete_input)
			!= string::npos);
	}

	TEST_CASE("an answer and a report have colors only on a terminal") {
		options_repository mine;
		options_scope scope(mine);
		auto ok = capture_tgf_run({ "tgf", tiny_grammar(), "repl",
			"-e", "parse 1" }, "", false);
		REQUIRE(ok.out.find("parsed graph:") != string::npos);
		CHECK((ok.out.find('\x1b') != string::npos)
			== term::is_tty(stdout));
		auto bad = capture_tgf_run({ "tgf", tiny_grammar(), "repl",
			"-e", "parse 1x" }, "", false);
		REQUIRE_FALSE(bad.err.empty());
		CHECK((bad.err.find('\x1b') != string::npos)
			== term::is_tty(stderr));
	}

	TEST_CASE("a colors option of the user gives colors in a pipe") {
		options_repository mine;
		options_scope scope(mine);
		auto r = capture_tgf_run({ "tgf", tiny_grammar(), "repl",
			"-c", "true", "-e", "parse 1x" }, "", false);
		CHECK(r.err.find('\x1b') != string::npos);
	}

	TEST_CASE("enable colors forces color output in a pipe") {
		auto current = env_value("TGF_COLORS");
		REQUIRE(current.has_value());
		auto saved = std::move(current).value();
		test_unsetenv("TGF_COLORS");
		auto run = [](const string& command) {
			options_repository mine;
			options_scope scope(mine);
			return capture_tgf_run({ "tgf", tiny_grammar(), "repl",
				"-e", command }, "", false);
		};
		auto enabled = run("enable colors . parse 1x");
		CHECK(enabled.err.find('\x1b') != string::npos);
		auto disabled = run("disable colors . parse 1x");
		CHECK(disabled.err.find('\x1b') == string::npos);
		if (saved) test_setenv("TGF_COLORS", saved->c_str());
		else test_unsetenv("TGF_COLORS");
	}

	TEST_CASE("the debug graph prints with the tree renderer") {
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator::options opt;
		opt.colors = false;
		tgf_repl_evaluator re(tiny_grammar(), opt);
		std::ostringstream out;
		std::streambuf* old = cout.rdbuf(out.rdbuf());
		re.eval("set debug true");
		out.str("");
		re.eval("parse 1");
		cout.rdbuf(old);
		CHECK(out.str().find("input command graph:\nparsed graph:\n\tstart(")
			!= string::npos);
	}
}

TEST_SUITE("tgf cli: the REPL words parse_file and igrammar") {

	static string tiny_path() {
		return string(PROJECT_SOURCE_DIR) + "/tests/fixtures/tiny.tgf";
	}

	TEST_CASE("igrammar prints what internal-grammar prints") {
		options_repository mine;
		options_scope scope(mine);
		auto old_word = capture_tgf_run({ "tgf", tiny_path(), "repl",
			"-c", "false", "-e", "internal-grammar" });
		auto new_word = capture_tgf_run({ "tgf", tiny_path(), "repl",
			"-c", "false", "-e", "igrammar" });
		REQUIRE(old_word.out.find("start") != string::npos);
		CHECK(new_word.code == 0);
		CHECK(new_word.out == old_word.out);
	}

	TEST_CASE("parse_file parses what parse file parses") {
		options_repository mine;
		options_scope scope(mine);
		const auto path = std::filesystem::temp_directory_path()
			/ "tgf_cli_parse_file_input.txt";
		{
			std::ofstream f(path, std::ios::binary);
			f << "123";
		}
		const string quoted = "\"" + path.generic_string() + "\"";
		auto old_word = capture_tgf_run({ "tgf", tiny_path(), "repl",
			"-c", "false", "-e", "parse file " + quoted });
		auto new_word = capture_tgf_run({ "tgf", tiny_path(), "repl",
			"-c", "false", "-e", "parse_file " + quoted });
		std::filesystem::remove(path);
		REQUIRE(old_word.out.find("parsed graph:") != string::npos);
		CHECK(new_word.code == 0);
		CHECK(new_word.out == old_word.out);
	}
}

TEST_SUITE("tgf cli: the build shaping of a parse") {

	// True when a parse of @p src, after the REPL command @p cmd, shapes
	// the tree during the build.
	static bool shapes_in_build(const string& src, const string& cmd) {
		options_repository mine;
		options_scope scope(mine);
		tgf_repl_evaluator::options opt;
		opt.colors = false;
		tgf_repl_evaluator re(opt);
		REQUIRE(re.load_source("memory", src));
		if (!cmd.empty()) re.eval(cmd);
		return re.build_parse_options().build_shaping != nullptr;
	}

	const string plain = "start => 'a' b.\nb => 'b' | 'c'.\n";

	TEST_CASE("a plain parse shapes the tree during the build") {
		CHECK(shapes_in_build(plain, ""));
	}

	TEST_CASE("each reader of the raw tree turns the build shaping off") {
		CHECK_FALSE(shapes_in_build(plain, "set print-tml-facts true"));
		CHECK_FALSE(shapes_in_build("@ambiguous b.\n" + plain, ""));
		CHECK_FALSE(shapes_in_build(plain, "set build-shaping false"));
	}

	TEST_CASE("a user value true keeps the build shaping") {
		CHECK(shapes_in_build("@ambiguous b.\n" + plain,
			"set build-shaping true"));
	}
}

TEST_SUITE("tgf cli: a quoted REPL input keeps its #") {

	// The texts of the leaves of a parse tree in JSON, in order.
	static string leaf_text(tref tree) {
		using jt = format::json::tree;
		string text;
		vector<tref> stack{ tree };
		while (!stack.empty()) {
			const jt& n = jt::get(stack.back());
			stack.pop_back();
			if (tref t = n.find("text")) {
				text += jt::get(t).get_string();
				continue;
			}
			tref kids = n.find("children");
			if (!kids) continue;
			vector<tref> next;
			for (const jt& k : jt::get(kids).children_trees())
				next.push_back(k.get());
			stack.insert(stack.end(), next.rbegin(), next.rend());
		}
		return text;
	}

	// The text of the tree of the one parse in the REPL text @p src, on a
	// grammar that takes any text.
	static string parsed_text(const string& src) {
		options_repository mine;
		options_scope scope(mine);
		bintree<format::json::node>::gc_pause pause;
		tgf_repl_evaluator::options opt;
		opt.colors = false;
		tgf_repl_evaluator re(opt);
		REQUIRE(re.load_source("any", "@use char class any.\nstart => any+."));
		eval_result er = re.run(src);
		REQUIRE(er.results.size() == 1);
		CHECK(er.results[0].status == cmd_status::ok);
		tref tree = format::json::tree::get(er.results[0].data->get())
			.find("tree");
		REQUIRE(tree != nullptr);
		return leaf_text(tree);
	}

	TEST_CASE("a quoted input keeps its #") {
		CHECK(parsed_text("parse \"x = 0 # c\"") == "x = 0 # c");
	}

	TEST_CASE("a # after the quotes starts a comment") {
		CHECK(parsed_text("parse \"a # b\" # c") == "a # b");
	}

	TEST_CASE("an input with no quote parses unquoted") {
		CHECK(parsed_text("parse x = 0") == "x = 0");
	}
}

TEST_SUITE("tgf cli: the text print of a parse tree") {

	using json_store = bintree<format::json::node>;
	const char* const items = "start => item+.\nitem => 'a' | 'b' | 'c'.\n";

	// The text of a parse of @p input, and in @p json_nodes the JSON nodes
	// that the parse and its print add to the store.
	static string printed(bool as_text, const string& input,
		size_t& json_nodes)
	{
		options_repository mine;
		options_scope scope(mine);
		json_store::gc_pause pause;
		tgf_repl_evaluator::options opt;
		opt.colors = false;
		tgf_repl_evaluator re(opt);
		REQUIRE(re.load_source("memory", items));
		re.print_tree_as_text(as_text);
		const size_t before = json_store::store_stats().entries;
		cmd_result r;
		r.cmd = tgf_repl_evaluator::name_of(tgf_repl_parser::parse_cmd);
		r.data = format::json::tree::geth(
			re.parse(input.c_str(), input.size()));
		std::ostringstream os;
		re.render_text(r, os);
		json_nodes = json_store::store_stats().entries - before;
		return os.str();
	}

	// The text print runs first. A text print that builds the JSON tree
	// adds all its nodes, and the JSON print then finds them.
	TEST_CASE("a text print builds no JSON tree of the parse tree") {
		const string input = "abcacbbacabcbcaacbabcabbca";
		size_t text_nodes = 0, json_nodes = 0;
		const string text = printed(true, input, text_nodes);
		const string json = printed(false, input, json_nodes);
		CHECK(text.find("parsed graph:\n\tstart(") != string::npos);
		CHECK(text == json);
		CAPTURE(text_nodes);
		CAPTURE(json_nodes);
		CHECK(text_nodes < json_nodes);
	}

	// eval() prints through run_statement, and run() keeps the JSON tree
	// in its data. eval() runs first, as in the case above.
	TEST_CASE("a REPL parse prints with no JSON tree of the parse tree") {
		const string input = "cbacbbcabacabcacbbaccab";
		options_repository mine;
		options_scope scope(mine);
		json_store::gc_pause pause;
		tgf_repl_evaluator::options opt;
		opt.colors = false;
		tgf_repl_evaluator re(opt);
		REQUIRE(re.load_source("memory", items));
		std::ostringstream out;
		std::streambuf* old = cout.rdbuf(out.rdbuf());
		size_t before = json_store::store_stats().entries;
		re.eval("parse " + input);
		const size_t text_nodes = json_store::store_stats().entries - before;
		cout.rdbuf(old);
		before = json_store::store_stats().entries;
		eval_result er = re.run("parse " + input);
		const size_t json_nodes = json_store::store_stats().entries - before;
		REQUIRE(er.results.size() == 1);
		CHECK(out.str().find("parsed graph:\n\tstart(") != string::npos);
		CHECK(format::json::tree::get(er.results[0].data->get())
			.find("tree") != nullptr);
		CAPTURE(text_nodes);
		CAPTURE(json_nodes);
		CHECK(text_nodes < json_nodes);
	}
}

#endif // TAU_TEST_HAS_TGF_CLI && PROJECT_SOURCE_DIR
