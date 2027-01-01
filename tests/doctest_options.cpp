// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for the options repository: declare, typed access, last write wins,
// bound fields, the current repository, text access, the environment and the
// command line.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define OPTIONS_TEST_THREADS 1
#	include <thread>
#endif

#include "../src/utility/options.h"
#include "../src/utility/environment.h"
#include "test_env.h"

using namespace std;
using namespace idni;

namespace {

// Every error and warning of a report, one per line.
string messages_of(const diagnostics::report& rep) {
	string out;
	for (size_t i = 0; i < rep.nodes().size(); ++i)
		if (auto m = rep.format_message(i); !m.empty()) out += m + "\n";
	return out;
}

bool contains(const string& text, const string& part) {
	return text.find(part) != string::npos;
}

// A writable argv that lives as long as the object.
struct argv_of {
	vector<string> store;
	vector<char*> ptrs;
	argv_of(initializer_list<const char*> args)
		: store(args.begin(), args.end())
	{
		for (auto& s : store) ptrs.push_back(s.data());
	}
	int argc() const { return static_cast<int>(ptrs.size()); }
	char** argv() { return ptrs.data(); }
};

option_set tool_set() {
	return option_set{
		.options = {
			{ "help", "cli", false, "show the help",
				{ { "", 'h' } } },
			{ "verbose", "cli", false, "print more",
				{ { "", 'v' } } },
			{ "count", "run", size_t{ 1 }, "how many times",
				{ { "run", 'n' } } },
			{ "name", "run", string("x"), "a name",
				{ { "run", 's', string("none") } } },
			{ "tags", "run", option_list{}, "the tags",
				{ { "run", 't' } } },
			{ "force", "run", false, "force it",
				{ { "run", 'f' }, { "show", 'f' } } },
			{ "quiet", "run", false, "print less",
				{ { "run", 'q' } } },
			{ "input", "show", string(""), "the input",
				{ { "show" } }, false },
		},
		.commands = {
			{ "run", "run the tool" },
			{ "show", "show the state" },
		},
	};
}

// A repository with the tool set.
struct fixture {
	options_repository repo;
	fixture() { REQUIRE(repo.declare(tool_set()).has_value()); }
};

// A set of numbers in a list option.
struct int_set_codec {
	option_value to_value(const set<int>& field) const {
		option_list out;
		for (int x : field) out.push_back(to_string(x));
		return out;
	}
	diagnostics::result<set<int>> from_value(const option_value& v) const {
		diagnostics::result<set<int>> r;
		set<int> out;
		if (const auto* list = get_if<option_list>(&v))
			for (const auto& s : *list) {
				int x = 0;
				const char* end = s.data() + s.size();
				auto [p, ec] = from_chars(s.data(), end, x);
				if (ec != errc{} || p != end) return r.with_error(
					diagnostics::code::invalid_argument,
					"not a number");
				out.insert(x);
			}
		return r.with_value(std::move(out));
	}
};

// An "ids" list and a "flag" on the global surface.
option_set ids_set() {
	return option_set{ .options = {
		{ "ids", "test", option_list{}, "", { { "" } } },
		{ "flag", "test", false, "", { { "" } } } } };
}

// An even count. Its error names the option, as the codec of a program does.
struct even_count_codec {
	option_value to_value(const size_t& field) const { return field; }
	diagnostics::result<size_t> from_value(const option_value& v) const {
		diagnostics::result<size_t> r;
		const size_t n = get<size_t>(v);
		if (n % 2) return r.with_error(diagnostics::code::invalid_argument,
			parser_strings::messages::option_bad_value,
			{ { parser_strings::label::name, "count" },
			  { parser_strings::label::value, to_string(n) } });
		return r.with_value(n);
	}
};

// The lines of messages_of(), in order.
vector<string> message_lines(const diagnostics::report& rep) {
	vector<string> out;
	istringstream is(messages_of(rep));
	for (string line; getline(is, line);) out.push_back(line);
	return out;
}

args_config tool_config() {
	args_config cfg;
	cfg.name = "tool";
	cfg.description = "a test tool";
	return cfg;
}

} // namespace

TEST_SUITE("environment") {

TEST_CASE("an unset variable has no value") {
	test_unsetenv("ENV_VALUE_TEST");
	auto value = env_value("ENV_VALUE_TEST");
	REQUIRE(value.has_value());
	CHECK_FALSE(value.value().has_value());
}

TEST_CASE("an empty variable has an empty value") {
	test_setenv("ENV_VALUE_TEST", "");
	auto value = env_value("ENV_VALUE_TEST");
	test_unsetenv("ENV_VALUE_TEST");
	REQUIRE(value.has_value());
	REQUIRE(value.value().has_value());
	CHECK(value.value()->empty());
}

TEST_CASE("a variable value is copied from a bounded name") {
	test_setenv("ENV_VALUE", "copied");
	const std::string storage = "ENV_VALUE_suffix";
	auto value = env_value(std::string_view(storage.data(), 9));
	test_setenv("ENV_VALUE", "changed");
	test_unsetenv("ENV_VALUE");
	REQUIRE(value.has_value());
	REQUIRE(value.value().has_value());
	CHECK(*value.value() == "copied");
}

TEST_CASE("a name with NUL gives an error that names the variable") {
	const std::string name("ENV_VALUE\0suffix", 16);
	auto value = env_value(name);
	CHECK_FALSE(value.has_value());
	CHECK(value.report().has_error());
	CHECK(value.report().first_error_code() == diagnostics::code::runtime_error);
	const auto index = value.report().first_error_index();
	REQUIRE(index.has_value());
	const auto message = value.report().format_message(*index);
	CHECK(message.find("ENV_VALUE") != std::string::npos);
	CHECK(message.find("suffix") != std::string::npos);
}

}

TEST_SUITE("options declare") {

TEST_CASE("declare gives the fallback") {
	fixture f;
	CHECK(f.repo.get<bool>("help") == false);
	CHECK(f.repo.get<size_t>("count") == 1u);
	CHECK(f.repo.get<string>("name") == "x");
	CHECK(f.repo.get<option_list>("tags").empty());
	CHECK(f.repo.names() == vector<string>{ "help", "verbose", "count",
		"name", "tags", "force", "quiet", "input" });
}

TEST_CASE("find gives a declared option by name") {
	fixture f;
	auto count = f.repo.find("count");
	REQUIRE(count != nullptr);
	CHECK(count->name == "count");
	CHECK(count->owner == "run");
	CHECK(count->fallback == option_value(size_t{ 1 }));
	CHECK(f.repo.find("no-such-option") == nullptr);
	// a later declare keeps the spec valid
	REQUIRE(f.repo.declare(option_set{ .options = {
		{ "extra", "run", false, "", {} } } }).has_value());
	CHECK(count->help == "how many times");
	CHECK(f.repo.find("extra") != nullptr);
}

TEST_CASE("a second declare of a name is an error") {
	fixture f;
	auto same = f.repo.declare(option_set{ .options = {
		{ "count", "run", size_t{ 2 }, "", {} } } });
	CHECK(same.has_error());
	CHECK(contains(messages_of(same.report()), "Option already exists"));
	auto other = f.repo.declare(option_set{ .options = {
		{ "count", "run", false, "", {} } } });
	CHECK(other.has_error());
	CHECK(f.repo.get<size_t>("count") == 1u);
	CHECK(f.repo.names().size() == 8);
}

TEST_CASE("a name twice in one set declares nothing") {
	options_repository repo;
	auto r = repo.declare(option_set{ .options = {
		{ "a", "", false, "", {} },
		{ "b", "", false, "", {} },
		{ "a", "", true, "", {} } } });
	CHECK(r.has_error());
	CHECK(contains(messages_of(r.report()), "Option already exists"));
	CHECK(repo.names().empty());
}

TEST_CASE("a command twice is an error") {
	options_repository repo;
	auto r = repo.declare(option_set{ .commands = {
		{ "run", "" }, { "run", "other" } } });
	CHECK(r.has_error());
	CHECK(contains(messages_of(r.report()), "Command already exists"));
}

TEST_CASE("declare takes an equal spec again") {
	fixture f;
	f.repo.set("count", 4);
	REQUIRE(f.repo.declare(tool_set()).has_value());
	CHECK(f.repo.names().size() == 8);
	CHECK(f.repo.get<size_t>("count") == 4u);
	auto other = f.repo.declare(option_set{ .options = {
		{ "count", "run", size_t{ 1 }, "another help", {} } } });
	CHECK(other.has_error());
}

TEST_CASE("add_surface puts an option on a command") {
	fixture f;
	REQUIRE(f.repo.add_surface("count", { "run", 'c' }).has_value());
	// an equal surface again changes nothing
	REQUIRE(f.repo.add_surface("count", { "run", 'c' }).has_value());
	auto spec = f.repo.find("count");
	REQUIRE(spec);
	CHECK(ranges::count(spec->surfaces, option_surface{ "run", 'c' }) == 1);
	argv_of a{ "tool", "run", "-c", "3" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(), tool_config())
		.has_value());
	CHECK(f.repo.get<size_t>("count") == 3u);
	auto unknown = f.repo.add_surface("nope", { "run", 'z' });
	CHECK(unknown.has_error());
	CHECK(contains(messages_of(unknown.report()), "Unknown option"));
	// count has the letter n on run
	CHECK(f.repo.add_surface("name", { "run", 'n' }).has_error());
}

TEST_CASE("declare keeps a surface that add_surface added") {
	fixture f;
	REQUIRE(f.repo.add_surface("count", { "run", 'c' }).has_value());
	REQUIRE(f.repo.declare(tool_set()).has_value());
	argv_of a{ "tool", "run", "-c", "4" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(), tool_config())
		.has_value());
	CHECK(f.repo.get<size_t>("count") == 4u);
}

TEST_CASE("two options with one short letter on one command") {
	options_repository repo;
	auto r = repo.declare(option_set{ .options = {
		{ "alpha", "", false, "", { { "run", 'x' } } },
		{ "beta", "", false, "", { { "run", 'x' } } } } });
	CHECK(r.has_error());
	const string msg = messages_of(r.report());
	CHECK(contains(msg, "alpha"));
	CHECK(contains(msg, "beta"));
	CHECK(repo.names().empty());
	// the same letter on two commands is fine
	auto ok = repo.declare(option_set{ .options = {
		{ "alpha", "", false, "", { { "run", 'x' } } },
		{ "beta", "", false, "", { { "show", 'x' } } } } });
	CHECK(ok.has_value());
	// a later set is checked against the declared options too
	auto late = repo.declare(option_set{ .options = {
		{ "gamma", "", false, "", { { "run", 'x' } } } } });
	CHECK(late.has_error());
}

} // TEST_SUITE

TEST_SUITE("options kind") {

TEST_CASE("kind_of gives the kind of a value and of a spec") {
	CHECK(kind_of(option_value(true)) == option_kind::flag);
	CHECK(kind_of(option_value(size_t{ 1 })) == option_kind::numeric);
	CHECK(kind_of(option_value(string("x"))) == option_kind::text);
	CHECK(kind_of(option_value(option_list{})) == option_kind::list);
	for (const auto& spec : tool_set().options)
		CHECK(kind_of(spec) == kind_of(spec.fallback));
}

} // TEST_SUITE

TEST_SUITE("options values") {

TEST_CASE("set takes a literal and an int") {
	fixture f;
	f.repo.set("name", "abc");
	f.repo.set("count", 3);
	CHECK(f.repo.get<string>("name") == "abc");
	CHECK(f.repo.get<size_t>("count") == 3u);
}

TEST_CASE("set of an option_value checks the name and the kind") {
	fixture f;
	REQUIRE(f.repo.set("count", option_value(size_t{ 5 })).has_value());
	CHECK(f.repo.get<size_t>("count") == 5u);
	auto other = f.repo.set("count", option_value(true));
	CHECK(other.has_error());
	CHECK(contains(messages_of(other.report()),
		"The value has another kind than the option"));
	CHECK(f.repo.get<size_t>("count") == 5u);
	auto unknown = f.repo.set("nope", option_value(true));
	CHECK(unknown.has_error());
	CHECK(contains(messages_of(unknown.report()), "Unknown option"));
}

TEST_CASE("set of an option_value goes through the codec and the hook") {
	options_repository repo;
	REQUIRE(repo.declare(ids_set()).has_value());
	set<int> ids{ 7 };
	size_t runs = 0;
	REQUIRE(repo.bind("ids", ids, int_set_codec{}, [&] { ++runs; })
		.has_value());
	auto bad = repo.set("ids", option_value(option_list{ "x" }));
	CHECK(bad.has_error());
	CHECK(contains(messages_of(bad.report()), "not a number"));
	CHECK(ids == set<int>{ 7 });
	CHECK(runs == 0);
	REQUIRE(repo.set("ids", option_value(option_list{ "1", "2" }))
		.has_value());
	CHECK(ids == set<int>{ 1, 2 });
	CHECK(runs == 1);
	repo.unbind("ids");
}

TEST_CASE("the last write wins") {
	fixture f;
	f.repo.set("count", size_t{ 5 });
	CHECK(f.repo.get<size_t>("count") == 5u);
	REQUIRE(f.repo.set_text("count", "6").has_value());
	CHECK(f.repo.get<size_t>("count") == 6u);
	test_setenv("OPTTEST_COUNT", "7");
	auto env = f.repo.load_env("OPTTEST_");
	test_unsetenv("OPTTEST_COUNT");
	REQUIRE(env.has_value());
	CHECK(f.repo.get<size_t>("count") == 7u);
	argv_of a{ "tool", "run", "--count", "8" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(), tool_config())
		.has_value());
	CHECK(f.repo.get<size_t>("count") == 8u);
	// an earlier kind of write after a later one wins too
	f.repo.set("count", size_t{ 9 });
	CHECK(f.repo.get<size_t>("count") == 9u);
	REQUIRE(f.repo.set_text("count", "4").has_value());
	CHECK(f.repo.get<size_t>("count") == 4u);
}

} // TEST_SUITE

TEST_SUITE("options bind") {

TEST_CASE("a bound option lives in its field") {
	fixture f;
	bool force = false;
	size_t count = 0;
	REQUIRE(f.repo.bind("force", force).has_value());
	REQUIRE(f.repo.bind("count", count).has_value());
	// with no stored value the field keeps what it holds
	CHECK(f.repo.get<size_t>("count") == 0u);
	f.repo.set("count", 5);
	CHECK(count == 5u);
	count = 6;
	CHECK(f.repo.get<size_t>("count") == 6u);
	REQUIRE(f.repo.set_text("force", "on").has_value());
	CHECK(force);
	argv_of a{ "tool", "run", "--count", "7", "--force", "false" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(), tool_config())
		.has_value());
	CHECK(count == 7u);
	CHECK(!force);
	test_setenv("OPTTEST_COUNT", "8");
	auto env = f.repo.load_env("OPTTEST_");
	test_unsetenv("OPTTEST_COUNT");
	REQUIRE(env.has_value());
	CHECK(count == 8u);
	f.repo.unbind("count");
	f.repo.unbind("force");
}

TEST_CASE("bind puts a stored value into the field") {
	fixture f;
	f.repo.set("count", 4);
	size_t count = 0;
	REQUIRE(f.repo.bind("count", count).has_value());
	CHECK(count == 4u);
	f.repo.unbind("count");
}

TEST_CASE("unbind keeps the value for the next bind") {
	fixture f;
	size_t first = 0, second = 0;
	REQUIRE(f.repo.bind("count", first).has_value());
	f.repo.set("count", 3);
	f.repo.unbind("count");
	first = 9;
	CHECK(f.repo.get<size_t>("count") == 3u);
	REQUIRE(f.repo.bind("count", second).has_value());
	CHECK(second == 3u);
	f.repo.unbind("count");
}

TEST_CASE("reset gives the default to the options of one owner") {
	fixture f;
	bool force = true;
	REQUIRE(f.repo.bind("force", force).has_value());
	f.repo.set("count", 5);
	f.repo.set("verbose", true);
	f.repo.reset("run");
	CHECK(!force);
	CHECK(f.repo.get<size_t>("count") == 1u);
	CHECK(f.repo.get<bool>("verbose"));
	f.repo.unbind("force");
}

TEST_CASE("reset_option gives the default to one option") {
	fixture f;
	f.repo.set("count", size_t{ 5 });
	f.repo.set("quiet", true);
	REQUIRE(f.repo.reset_option("count").has_value());
	CHECK(f.repo.get<size_t>("count") == 1u);
	CHECK(f.repo.get<bool>("quiet"));
}

TEST_CASE("reset_option writes the default into a bound field") {
	fixture f;
	bool force = true;
	size_t runs = 0;
	REQUIRE(f.repo.bind("force", force, [&] { ++runs; }).has_value());
	REQUIRE(f.repo.reset_option("force").has_value());
	CHECK(!force);
	CHECK(runs == 1);
	f.repo.unbind("force");
}

TEST_CASE("reset_option makes an option not given") {
	fixture f;
	bool force = true;
	REQUIRE(f.repo.bind("force", force).has_value());
	REQUIRE(f.repo.set_text("force", "true").has_value());
	REQUIRE(f.repo.set_text("count", "5").has_value());
	REQUIRE(f.repo.given("force"));
	REQUIRE(f.repo.given("count"));
	REQUIRE(f.repo.reset_option("force").has_value());
	REQUIRE(f.repo.reset_option("count").has_value());
	CHECK_FALSE(f.repo.given("force"));
	CHECK_FALSE(f.repo.given("count"));
	f.repo.unbind("force");
}

TEST_CASE("reset makes the options of one owner not given") {
	fixture f;
	bool force = true;
	REQUIRE(f.repo.bind("force", force).has_value());
	REQUIRE(f.repo.set_text("force", "true").has_value());
	REQUIRE(f.repo.set_text("count", "5").has_value());
	REQUIRE(f.repo.given("force"));
	REQUIRE(f.repo.given("count"));
	f.repo.reset("run");
	CHECK_FALSE(f.repo.given("force"));
	CHECK_FALSE(f.repo.given("count"));
	f.repo.unbind("force");
}

TEST_CASE("reset_option of an unknown name is an error") {
	fixture f;
	auto r = f.repo.reset_option("nope");
	CHECK(r.has_error());
	CHECK(contains(messages_of(r.report()), "Unknown option"));
	CHECK(contains(messages_of(r.report()), "nope"));
}

TEST_CASE("a codec binds a field of another type") {
	options_repository repo;
	REQUIRE(repo.declare(ids_set()).has_value());
	set<int> ids;
	REQUIRE(repo.bind("ids", ids, int_set_codec{}).has_value());
	REQUIRE(repo.set_text("ids", "1, 2").has_value());
	CHECK(ids == set<int>{ 1, 2 });
	auto text = repo.get_text("ids");
	REQUIRE(text.has_value());
	CHECK(text.value() == "1, 2");
	auto bad = repo.set_text("ids", "x");
	CHECK(bad.has_error());
	CHECK(contains(messages_of(bad.report()), "not a number"));
	CHECK(ids == set<int>{ 1, 2 });
	repo.unbind("ids");
	CHECK(repo.get<option_list>("ids") == option_list{ "1", "2" });
}

TEST_CASE("the hook runs once per write and not on a failed write") {
	options_repository repo;
	REQUIRE(repo.declare(ids_set()).has_value());
	set<int> ids;
	size_t runs = 0;
	REQUIRE(repo.bind("ids", ids, int_set_codec{}, [&] { ++runs; })
		.has_value());
	CHECK(runs == 0);
	repo.set("ids", option_list{ "3" });
	CHECK(runs == 1);
	REQUIRE(repo.set_text("ids", "4").has_value());
	CHECK(runs == 2);
	CHECK(repo.set_text("ids", "y").has_error());
	CHECK(runs == 2);
	argv_of a{ "tool", "--ids", "5", "--ids", "6" };
	REQUIRE(repo.parse_args(a.argc(), a.argv()).has_value());
	CHECK(runs == 3);
	CHECK(ids == set<int>{ 5, 6 });
	repo.reset("test");
	CHECK(runs == 4);
	CHECK(ids.empty());
	repo.unbind("ids");
}

TEST_CASE("parse_args writes no field when a value does not fit") {
	options_repository repo;
	REQUIRE(repo.declare(ids_set()).has_value());
	set<int> ids{ 1 };
	bool flag = false;
	REQUIRE(repo.bind("ids", ids, int_set_codec{}).has_value());
	REQUIRE(repo.bind("flag", flag).has_value());
	argv_of a{ "tool", "--flag", "--ids", "x" };
	auto r = repo.parse_args(a.argc(), a.argv());
	CHECK(r.has_error());
	CHECK(!flag);
	CHECK(ids == set<int>{ 1 });
	repo.unbind("flag");
	repo.unbind("ids");
}

} // TEST_SUITE

TEST_SUITE("options current repository") {

TEST_CASE("options gives the same repository twice on one thread") {
	options_repository& first = options();
	CHECK(&options() == &first);
}

TEST_CASE("a value set through options is read through options") {
	options_repository mine;
	options_scope scope(mine);
	REQUIRE(options().declare(option_set{ .options = {
		{ "current-test", "test", size_t{ 0 }, "", {} } } }).has_value());
	options().set("current-test", 5);
	CHECK(options().get<size_t>("current-test") == 5u);
	CHECK(mine.get<size_t>("current-test") == 5u);
}

TEST_CASE("a scope makes another repository current") {
	options_repository& outer = options();
	options_repository mine;
	{
		options_scope scope(mine);
		CHECK(&options() == &mine);
	}
	CHECK(&options() == &outer);
}

TEST_CASE("scopes nest") {
	options_repository& outer = options();
	options_repository a, b;
	{
		options_scope sa(a);
		{
			options_scope sb(b);
			CHECK(&options() == &b);
		}
		CHECK(&options() == &a);
	}
	CHECK(&options() == &outer);
}

#ifdef OPTIONS_TEST_THREADS
TEST_CASE("another thread has its own repository") {
	options_repository* here = &options();
	options_repository* there = nullptr;
	options_repository mine;
	options_scope scope(mine);
	thread t([&] { there = &options(); });
	t.join();
	CHECK(there != nullptr);
	CHECK(there != here);
	CHECK(there != &mine);
}

TEST_CASE("a scope on another thread sets the repository of the first") {
	options_repository mine;
	options_scope scope(mine);
	REQUIRE(options().declare(option_set{ .options = {
		{ "handed-test", "test", size_t{ 0 }, "", {} } } }).has_value());
	bool set = false;
	thread t([&, repo = &options()] {
		options_scope handed(*repo);
		set = options().set_text("handed-test", "7").has_value();
	});
	t.join();
	CHECK(set);
	CHECK(options().get<size_t>("handed-test") == 7);
	CHECK(options().set_text("handed-test", "8").has_value());
}
#endif

} // TEST_SUITE

TEST_SUITE("options command defaults") {

// An option with a default for the command "run" and none for "show".
option_set echo_set() {
	return option_set{
		.options = {
			{ "echo", "", false, "echo the input",
				{ { "run", 'e', true }, { "show", 'e' } } },
		},
		.commands = { { "run", "" }, { "show", "" } },
	};
}

TEST_CASE("a command default applies when no value is stored") {
	options_repository repo;
	REQUIRE(repo.declare(echo_set()).has_value());
	CHECK(!repo.get<bool>("echo"));
	argv_of run{ "tool", "run" };
	REQUIRE(repo.parse_args(run.argc(), run.argv()).has_value());
	CHECK(repo.get<bool>("echo"));
	auto text = repo.get_text("echo");
	REQUIRE(text.has_value());
	CHECK(text.value() == "true");
	argv_of show{ "tool", "show" };
	REQUIRE(repo.parse_args(show.argc(), show.argv()).has_value());
	CHECK(!repo.get<bool>("echo"));
}

TEST_CASE("a stored value wins over the command default") {
	options_repository repo;
	REQUIRE(repo.declare(echo_set()).has_value());
	repo.set("echo", false);
	argv_of run{ "tool", "run" };
	REQUIRE(repo.parse_args(run.argc(), run.argv()).has_value());
	CHECK(!repo.get<bool>("echo"));
}

TEST_CASE("a command default goes into a bound field") {
	options_repository repo;
	REQUIRE(repo.declare(echo_set()).has_value());
	bool echo = false;
	REQUIRE(repo.bind("echo", echo).has_value());
	argv_of run{ "tool", "run" };
	REQUIRE(repo.parse_args(run.argc(), run.argv()).has_value());
	CHECK(echo);
	echo = false;
	argv_of show{ "tool", "show" };
	REQUIRE(repo.parse_args(show.argc(), show.argv()).has_value());
	CHECK(!echo);
	argv_of given{ "tool", "run", "-e", "false" };
	REQUIRE(repo.parse_args(given.argc(), given.argv()).has_value());
	CHECK(!echo);
	ostringstream help;
	repo.help(help, "run");
	CHECK(contains(help.str(), "echo the input (default: true)"));
	repo.unbind("echo");
}

TEST_CASE("a reset gives the command default to the next run") {
	options_repository repo;
	REQUIRE(repo.declare(echo_set()).has_value());
	bool echo = true;
	REQUIRE(repo.bind("echo", echo).has_value());
	argv_of first{ "tool", "run", "-e", "false" };
	REQUIRE(repo.parse_args(first.argc(), first.argv()).has_value());
	CHECK(!echo);
	repo.reset("");
	argv_of second{ "tool", "run" };
	REQUIRE(repo.parse_args(second.argc(), second.argv()).has_value());
	CHECK(echo);
	repo.unbind("echo");
}

TEST_CASE("the help of a command shows its default") {
	options_repository repo;
	REQUIRE(repo.declare(echo_set()).has_value());
	ostringstream run, show;
	repo.help(run, "run");
	repo.help(show, "show");
	CHECK(contains(run.str(), "echo the input (default: true)"));
	CHECK(contains(show.str(), "echo the input (default: false)"));
}

TEST_CASE("a command default of another kind is an error") {
	options_repository repo;
	auto r = repo.declare(option_set{ .options = {
		{ "echo", "", false, "", { { "run", 'e', size_t{ 1 } } } } } });
	CHECK(r.has_error());
	const string msg = messages_of(r.report());
	CHECK(contains(msg, "echo"));
	CHECK(contains(msg, "run"));
	CHECK(repo.names().empty());
}

TEST_CASE("a default on the global surface is an error of declare") {
	options_repository repo;
	auto r = repo.declare(option_set{ .options = {
		{ "echo", "", false, "", { { "", 'e', true } } } } });
	CHECK(r.has_error());
	const string msg = messages_of(r.report());
	CHECK(contains(msg, "A default on the global surface does not apply"));
	CHECK(contains(msg, "echo"));
	CHECK(repo.names().empty());
}

TEST_CASE("a default on the global surface is an error of add_surface") {
	options_repository repo;
	REQUIRE(repo.declare(option_set{ .options = {
		{ "echo", "", false, "", {} } } }).has_value());
	auto r = repo.add_surface("echo", { "", 'e', true });
	CHECK(r.has_error());
	CHECK(contains(messages_of(r.report()),
		"A default on the global surface does not apply"));
	auto spec = repo.find("echo");
	REQUIRE(spec);
	CHECK(spec->surfaces.empty());
}

} // TEST_SUITE

TEST_SUITE("options text") {

TEST_CASE("set_text and get_text use the kind") {
	fixture f;
	REQUIRE(f.repo.set_text("force", "On").has_value());
	CHECK(f.repo.get<bool>("force"));
	REQUIRE(f.repo.set_text("tags", "a, b ,, c > d")
		.has_value());
	CHECK(f.repo.get<option_list>("tags")
		== option_list{ "a", "b", "c > d" });
	auto text = f.repo.get_text("tags");
	REQUIRE(text.has_value());
	CHECK(text.value() == "a, b, c > d");
}

TEST_CASE("set_text trims the text of every kind") {
	fixture f;
	REQUIRE(f.repo.set_text("force", " true ").has_value());
	CHECK(f.repo.get<bool>("force"));
	REQUIRE(f.repo.set_text("count", " 7 ").has_value());
	CHECK(f.repo.get<size_t>("count") == 7u);
	REQUIRE(f.repo.set_text("name", "  abc ").has_value());
	CHECK(f.repo.get<string>("name") == "abc");
	REQUIRE(f.repo.set_text("tags", "  a ,b ,  c  ").has_value());
	CHECK(f.repo.get<option_list>("tags") == option_list{ "a", "b", "c" });
	REQUIRE(f.repo.set_text("name", "   ").has_value());
	CHECK(f.repo.get<string>("name").empty());
	CHECK(f.repo.set_text("count", "   ").has_error());
	CHECK(f.repo.set_text("force", "   ").has_error());
}

TEST_CASE("the environment and the command line trim a value") {
	fixture f;
	test_setenv("OPTTEST_COUNT", " 3 ");
	auto env = f.repo.load_env("OPTTEST_");
	test_unsetenv("OPTTEST_COUNT");
	REQUIRE(env.has_value());
	CHECK(!env.has_error());
	CHECK(f.repo.get<size_t>("count") == 3u);
	argv_of a{ "tool", "run", "--count", " 4 " };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(), tool_config())
		.has_value());
	CHECK(f.repo.get<size_t>("count") == 4u);
}

TEST_CASE("the text of a list reads back as the list") {
	const option_list tags{ "a,b", "", " c ", "d\"e", "f\\g", "h\n",
		"plain" };
	fixture f;
	f.repo.set("tags", tags);
	auto text = f.repo.get_text("tags");
	REQUIRE(text.has_value());
	fixture g;
	REQUIRE(g.repo.set_text("tags", text.value()).has_value());
	CHECK(g.repo.get<option_list>("tags") == tags);
}

TEST_CASE("a quoted string is one entry or one text") {
	fixture f;
	REQUIRE(f.repo.set_text("tags", "\"a, b\", c").has_value());
	CHECK(f.repo.get<option_list>("tags") == option_list{ "a, b", "c" });
	REQUIRE(f.repo.set_text("name", "\"  abc \"").has_value());
	CHECK(f.repo.get<string>("name") == "  abc ");
	auto text = f.repo.get_text("name");
	REQUIRE(text.has_value());
	CHECK(text.value() == "\"  abc \"");
	REQUIRE(f.repo.set_text("name", "\"x\"").has_value());
	CHECK(f.repo.get<string>("name") == "x");
	argv_of a{ "tool", "run", "--tags", "\"a,b\", c" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(), tool_config())
		.has_value());
	CHECK(f.repo.get<option_list>("tags") == option_list{ "a,b", "c" });
}

TEST_CASE("a raw text option keeps the text as given") {
	options_repository repo;
	REQUIRE(repo.declare(option_set{
		.options = { { "expr", "run", string(), "an expression",
			{ { "run", 'e' } }, true, true } },
		.commands = { { "run", "run the tool" } } }).has_value());
	const string text = "  \"a\"  ";
	REQUIRE(repo.set_text("expr", text).has_value());
	CHECK(repo.get<string>("expr") == text);
	auto back = repo.get_text("expr");
	REQUIRE(back.has_value());
	CHECK(back.value() == text);
	argv_of a{ "tool", "run", "-e", "\"x\"" };
	REQUIRE(repo.parse_args(a.argc(), a.argv(), tool_config())
		.has_value());
	CHECK(repo.get<string>("expr") == "\"x\"");
}

TEST_CASE("a bad quoted string is an error") {
	fixture f;
	CHECK(f.repo.set_text("name", "\"abc").has_error());
	CHECK(f.repo.set_text("tags", "\"a\" b").has_error());
	auto r = f.repo.set_text("name", "\"\\q\"");
	CHECK(r.has_error());
	const string msg = messages_of(r.report());
	CHECK(contains(msg, "The option does not take the value"));
	CHECK(contains(msg, "Unknown escape"));
	CHECK(f.repo.get<string>("name") == "x");
}

TEST_CASE("set_text with a bad value is an error") {
	fixture f;
	auto r = f.repo.set_text("count", "4x");
	CHECK(r.has_error());
	const string msg = messages_of(r.report());
	CHECK(contains(msg, "count"));
	CHECK(contains(msg, "4x"));
	CHECK(f.repo.get<size_t>("count") == 1u);
	CHECK(f.repo.set_text("force", "maybe").has_error());
	CHECK(f.repo.set_text("count", "").has_error());
}

TEST_CASE("an unknown name is an error") {
	fixture f;
	CHECK(f.repo.set_text("nope", "1").has_error());
	CHECK(f.repo.get_text("nope").has_error());
}

TEST_CASE("load_env reads the variables and reports a bad value") {
	fixture f;
	test_setenv("OPTTEST_FORCE", "OFF");
	test_setenv("OPTTEST_COUNT", "x");
	test_setenv("OPTTEST_INPUT", "file");
	f.repo.set("force", true);
	auto r = f.repo.load_env("OPTTEST_");
	test_unsetenv("OPTTEST_FORCE");
	test_unsetenv("OPTTEST_COUNT");
	test_unsetenv("OPTTEST_INPUT");
	CHECK(r.has_error());
	const string msg = messages_of(r.report());
	CHECK(contains(msg, "OPTTEST_COUNT"));
	CHECK(contains(msg, "x"));
	CHECK(!f.repo.get<bool>("force"));
	CHECK(f.repo.get<size_t>("count") == 1u);
	// input does not read the environment
	CHECK(f.repo.get<string>("input").empty());
}

TEST_CASE("load_env gives one error with the reason of a codec error") {
	fixture f;
	size_t even = 0;
	REQUIRE(f.repo.bind("count", even, even_count_codec{}).has_value());
	test_setenv("OPTTEST_COUNT", "3");
	auto r = f.repo.load_env("OPTTEST_");
	test_unsetenv("OPTTEST_COUNT");
	f.repo.unbind("count");
	CHECK(r.has_error());
	const auto lines = message_lines(r.report());
	REQUIRE(lines.size() == 1);
	CHECK(contains(lines[0], "environment variable"));
	CHECK(contains(lines[0], "name=OPTTEST_COUNT"));
	CHECK(contains(lines[0], "option=count"));
	CHECK(contains(lines[0], "value=3"));
	CHECK(contains(lines[0], "reason=The option does not take the value"));
	CHECK(even == 0u);
}

TEST_CASE("load_env gives one error for a value of another kind") {
	fixture f;
	test_setenv("OPTTEST_COUNT", "x");
	auto r = f.repo.load_env("OPTTEST_");
	test_unsetenv("OPTTEST_COUNT");
	CHECK(r.has_error());
	const auto lines = message_lines(r.report());
	REQUIRE(lines.size() == 1);
	CHECK(contains(lines[0], "environment variable"));
	CHECK(contains(lines[0], "name=OPTTEST_COUNT"));
	CHECK(contains(lines[0], "option=count"));
	CHECK(contains(lines[0], "value=x"));
}

TEST_CASE("load_env reports a bad quoted string with its detail") {
	fixture f;
	test_setenv("OPTTEST_NAME", "\"\\q\"");
	auto r = f.repo.load_env("OPTTEST_");
	test_unsetenv("OPTTEST_NAME");
	CHECK(r.has_error());
	const string msg = messages_of(r.report());
	CHECK(contains(msg, "OPTTEST_NAME"));
	CHECK(contains(msg, "Unknown escape"));
	CHECK(f.repo.get<string>("name") == "x");
}

// "bin" reads OWNTEST_BIN, "off" reads no variable, "plain" the prefix form.
option_set env_name_set() {
	return option_set{ .options = {
		{ .name = "bin", .owner = "run", .fallback = string("b"),
			.help = "the binary", .env_name = "OWNTEST_BIN" },
		{ .name = "off", .owner = "run", .fallback = string("o"),
			.help = "no variable", .from_env = false,
			.env_name = "OWNTEST_OFF" },
		{ "plain", "run", string("p"), "a plain option" },
	} };
}

TEST_CASE("load_env reads the own variable name of an option") {
	options_repository repo;
	REQUIRE(repo.declare(env_name_set()).has_value());
	test_setenv("OWNTEST_BIN", "own");
	test_setenv("OPTTEST_BIN", "prefixed");
	test_setenv("OPTTEST_PLAIN", "plain value");
	auto r = repo.load_env("OPTTEST_");
	test_unsetenv("OWNTEST_BIN");
	test_unsetenv("OPTTEST_BIN");
	test_unsetenv("OPTTEST_PLAIN");
	REQUIRE(r.has_value());
	CHECK(repo.get<string>("bin") == "own");
	CHECK(repo.given("bin"));
	CHECK(repo.get<string>("plain") == "plain value");
}

TEST_CASE("load_env ignores the prefix name of an option with an own name") {
	options_repository repo;
	REQUIRE(repo.declare(env_name_set()).has_value());
	test_setenv("OPTTEST_BIN", "prefixed");
	auto r = repo.load_env("OPTTEST_");
	test_unsetenv("OPTTEST_BIN");
	REQUIRE(r.has_value());
	CHECK(repo.get<string>("bin") == "b");
	CHECK_FALSE(repo.given("bin"));
}

TEST_CASE("load_env reads no own variable when from_env is false") {
	options_repository repo;
	REQUIRE(repo.declare(env_name_set()).has_value());
	test_setenv("OWNTEST_OFF", "given");
	test_setenv("OPTTEST_OFF", "given");
	auto r = repo.load_env("OPTTEST_");
	test_unsetenv("OWNTEST_OFF");
	test_unsetenv("OPTTEST_OFF");
	REQUIRE(r.has_value());
	CHECK(repo.get<string>("off") == "o");
}

TEST_CASE("load_env names the own variable in an error") {
	options_repository repo;
	REQUIRE(repo.declare(option_set{ .options = {
		{ .name = "count", .owner = "run", .fallback = size_t{ 1 },
			.help = "how many", .env_name = "OWNTEST_COUNT" },
	} }).has_value());
	test_setenv("OWNTEST_COUNT", "x");
	auto r = repo.load_env("OPTTEST_");
	test_unsetenv("OWNTEST_COUNT");
	CHECK(r.has_error());
	const auto lines = message_lines(r.report());
	REQUIRE(lines.size() == 1);
	CHECK(contains(lines[0], "name=OWNTEST_COUNT"));
	CHECK(contains(lines[0], "option=count"));
}

TEST_CASE("declare refuses the same option with another own variable") {
	options_repository repo;
	REQUIRE(repo.declare(env_name_set()).has_value());
	REQUIRE(repo.declare(env_name_set()).has_value());
	auto other = repo.declare(option_set{ .options = {
		{ .name = "bin", .owner = "run", .fallback = string("b"),
			.help = "the binary", .env_name = "OTHER_BIN" } } });
	CHECK(other.has_error());
}

} // TEST_SUITE

TEST_SUITE("options command line") {

TEST_CASE("--name=value and --name value") {
	fixture f;
	argv_of a{ "tool", "run", "--count=3", "--name", "abc" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	REQUIRE(r.has_value());
	CHECK(r.value().command == "run");
	CHECK(r.value().command_given);
	CHECK(f.repo.get<size_t>("count") == 3u);
	CHECK(f.repo.get<string>("name") == "abc");
}

TEST_CASE("values lists the options of argv in argv order") {
	fixture f;
	argv_of a{ "tool", "-v", "run", "--name", "abc", "-t", "a",
		"--count", "2", "--tags", "b", "--count", "3", "-f" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	REQUIRE(r.has_value());
	// one entry per option, at its first place, with its final value
	const vector<pair<string, option_value>> want{
		{ "verbose", true },
		{ "name", string("abc") },
		{ "tags", option_list{ "a", "b" } },
		{ "count", size_t{ 3 } },
		{ "force", true },
	};
	CHECK(r.value().values == want);
	argv_of none{ "tool", "run" };
	auto empty = f.repo.parse_args(none.argc(), none.argv(),
		tool_config());
	REQUIRE(empty.has_value());
	CHECK(empty.value().values.empty());
}

TEST_CASE("-abc sets several short flags and -x takes a value") {
	fixture f;
	argv_of a{ "tool", "run", "-fq", "-n", "5" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	REQUIRE(r.has_value());
	CHECK(f.repo.get<bool>("force"));
	CHECK(f.repo.get<bool>("quiet"));
	CHECK(f.repo.get<size_t>("count") == 5u);
}

TEST_CASE("a flag with no value, and a flag with a value") {
	fixture f;
	argv_of a{ "tool", "-v", "run", "--force", "--quiet", "off" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	REQUIRE(r.has_value());
	CHECK(f.repo.get<bool>("verbose"));
	CHECK(f.repo.get<bool>("force"));
	CHECK(!f.repo.get<bool>("quiet"));
}

TEST_CASE("a repeated list appends and the last value wins otherwise") {
	fixture f;
	argv_of a{ "tool", "run", "-t", "a,b", "--tags", "c",
		"--count", "1", "--count", "2" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	REQUIRE(r.has_value());
	CHECK(f.repo.get<option_list>("tags")
		== option_list{ "a", "b", "c" });
	CHECK(f.repo.get<size_t>("count") == 2u);
}

TEST_CASE("the default command takes the options after the global ones") {
	fixture f;
	args_config cfg = tool_config();
	cfg.default_command = "run";
	argv_of a{ "tool", "-v", "--count", "2" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), cfg);
	REQUIRE(r.has_value());
	CHECK(r.value().command == "run");
	CHECK(f.repo.get<bool>("verbose"));
	CHECK(f.repo.get<size_t>("count") == 2u);
}

TEST_CASE("the input list and the default command when there are inputs") {
	fixture f;
	args_config cfg = tool_config();
	cfg.default_command = "run";
	cfg.default_command_when_inputs = "show";
	argv_of a{ "tool", "-" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), cfg);
	REQUIRE(r.has_value());
	CHECK(r.value().inputs == vector<string>{ "-" });
	CHECK(r.value().command == "show");
}

TEST_CASE("a URL is an input") {
	for (const char* url : { "http://example.com/a?b=c", "tcp://127.0.0.1:5000",
		"git+ssh://host/repo", "localhost:8080", "127.0.0.1:1" })
	{
		fixture f;
		args_config cfg = tool_config();
		cfg.default_command = "run";
		cfg.default_command_when_inputs = "show";
		argv_of a{ "tool", url };
		auto r = f.repo.parse_args(a.argc(), a.argv(), cfg);
		REQUIRE(r.has_value());
		CHECK(r.value().inputs == vector<string>{ url });
		CHECK(r.value().command == "show");
	}
}

TEST_CASE("a directory is an input") {
	const string dir = std::filesystem::temp_directory_path().string();
	fixture f;
	argv_of a{ "tool", "run", dir.c_str() };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	REQUIRE(r.has_value());
	CHECK(r.value().inputs == vector<string>{ dir });
}

TEST_CASE("a word that is no file and no URL is an error") {
	for (const char* word : { "no-such-input", "host:port", "host:",
		":80", "://x", "1http://x", "a b:80" })
	{
		fixture f;
		argv_of a{ "tool", "run", word };
		auto r = f.repo.parse_args(a.argc(), a.argv(),
			tool_config());
		CHECK(r.has_error());
		CHECK(contains(messages_of(r.report()),
			"Invalid command, or no such file or URL"));
	}
}

TEST_CASE("given names the options that argv or the environment wrote") {
	fixture f;
	CHECK_FALSE(f.repo.given("verbose"));
	CHECK_FALSE(f.repo.given("no such option"));
	test_setenv("GIVEN_TEST_QUIET", "true");
	REQUIRE(f.repo.load_env("GIVEN_TEST_").has_value());
	test_unsetenv("GIVEN_TEST_QUIET");
	CHECK(f.repo.given("quiet"));
	argv_of a{ "tool", "-v" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(), tool_config())
		.has_value());
	CHECK(f.repo.given("verbose"));
	CHECK_FALSE(f.repo.given("help"));
	// a typed set is a write of the program, set_text one of the user
	f.repo.set("force", true);
	CHECK_FALSE(f.repo.given("force"));
	REQUIRE(f.repo.set_text("force", "false").has_value());
	CHECK(f.repo.given("force"));
}

TEST_CASE("--help sets the help option") {
	fixture f;
	argv_of a{ "tool", "-h" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	REQUIRE(r.has_value());
	CHECK(f.repo.get<bool>("help"));
	CHECK(r.value().command.empty());
	CHECK(!r.value().command_given);
}

TEST_CASE("an unknown option is an error with the help text") {
	fixture f;
	argv_of a{ "tool", "run", "--count", "7", "--nope" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	CHECK(r.has_error());
	CHECK(contains(messages_of(r.report()), "Unknown option"));
	ostringstream printed;
	r.report().print(printed);
	CHECK(contains(printed.str(), "Commands:"));
	// nothing is stored on an error
	CHECK(f.repo.get<size_t>("count") == 1u);
}

TEST_CASE("an unknown option before the command with no default") {
	fixture f;
	argv_of a{ "tool", "--count", "2" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	CHECK(r.has_error());
}

TEST_CASE("an unknown option is named without its value") {
	struct form { argv_of a; string name; };
	form forms[] = {
		{ { "tool", "--name=hidden-value", "run" }, "name=--name" },
		{ { "tool", "-shidden-value", "run" }, "name=-s" },
		{ { "tool", "run", "-fxhidden-value" }, "name=-fx" },
		// a long name of the surface with one dash holds no value
		{ { "tool", "-verbose", "run" }, "name=-verbose" },
		{ { "tool", "run", "-force" }, "name=-force" },
	};
	for (auto& fm : forms) {
		fixture f;
		auto r = f.repo.parse_args(fm.a.argc(), fm.a.argv(), tool_config());
		CHECK(r.has_error());
		const string msg = messages_of(r.report());
		CHECK(contains(msg, "Unknown option"));
		CHECK(contains(msg, fm.name));
		CHECK_FALSE(contains(msg, "hidden-value"));
	}
}

TEST_CASE("an unknown command is an error") {
	fixture f;
	args_config cfg = tool_config();
	cfg.default_command = "missing";
	argv_of a{ "tool" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), cfg);
	CHECK(r.has_error());
	CHECK(contains(messages_of(r.report()), "Unknown command"));
}

TEST_CASE("a missing argument and a bad value are errors") {
	fixture f;
	argv_of missing{ "tool", "run", "--count" };
	CHECK(f.repo.parse_args(missing.argc(), missing.argv(),
		tool_config()).has_error());
	argv_of inner{ "tool", "run", "-nf", "3" };
	CHECK(f.repo.parse_args(inner.argc(), inner.argv(),
		tool_config()).has_error());
	argv_of bad{ "tool", "run", "--count", "x" };
	auto r = f.repo.parse_args(bad.argc(), bad.argv(), tool_config());
	CHECK(r.has_error());
	CHECK(contains(messages_of(r.report()), "count"));
	argv_of second{ "tool", "run", "show" };
	CHECK(f.repo.parse_args(second.argc(), second.argv(),
		tool_config()).has_error());
	argv_of nofile{ "tool", "run", "no-such-file-here" };
	CHECK(f.repo.parse_args(nofile.argc(), nofile.argv(),
		tool_config()).has_error());
}

TEST_CASE("a flag takes each true and false word") {
	for (const char* w : { "1", "t", "on", "yes", "true", "TRUE" }) {
		fixture f;
		argv_of a{ "tool", "run", "--force", w };
		REQUIRE(f.repo.parse_args(a.argc(), a.argv(),
			tool_config()).has_value());
		CHECK(f.repo.get<bool>("force"));
	}
	for (const char* w : { "0", "f", "off", "no", "false", "False" }) {
		fixture f;
		f.repo.set("force", true);
		argv_of a{ "tool", "run", "--force", w };
		REQUIRE(f.repo.parse_args(a.argc(), a.argv(),
			tool_config()).has_value());
		CHECK(!f.repo.get<bool>("force"));
	}
	fixture f;
	argv_of a{ "tool", "run", "--force=true", "--quiet=false" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(),
		tool_config()).has_value());
	CHECK(f.repo.get<bool>("force"));
	CHECK(!f.repo.get<bool>("quiet"));
}

TEST_CASE("a flag does not take a file") {
	fixture f;
	argv_of a{ "tool", "run", "-f", "-", "--quiet", "-" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	REQUIRE(r.has_value());
	CHECK(f.repo.get<bool>("force"));
	CHECK(f.repo.get<bool>("quiet"));
	CHECK(r.value().inputs == vector<string>{ "-", "-" });
}

TEST_CASE("false on the command line wins over a true default") {
	options_repository repo;
	REQUIRE(repo.declare(option_set{ .options = {
		{ "color", "", true, "", { { "", 'c' } } } } }).has_value());
	argv_of a{ "tool", "--color", "false" };
	REQUIRE(repo.parse_args(a.argc(), a.argv()).has_value());
	CHECK(!repo.get<bool>("color"));
}

TEST_CASE("a text value") {
	fixture f;
	argv_of space{ "tool", "run", "--name", "hello world" };
	REQUIRE(f.repo.parse_args(space.argc(), space.argv(),
		tool_config()).has_value());
	CHECK(f.repo.get<string>("name") == "hello world");
	argv_of missing{ "tool", "run", "--name" };
	CHECK(f.repo.parse_args(missing.argc(), missing.argv(),
		tool_config()).has_error());
}

TEST_CASE("several options of several kinds") {
	fixture f;
	argv_of a{ "tool", "run", "--force", "--count", "2", "--name", "ok" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(),
		tool_config()).has_value());
	CHECK(f.repo.get<bool>("force"));
	CHECK(f.repo.get<size_t>("count") == 2u);
	CHECK(f.repo.get<string>("name") == "ok");
}

TEST_CASE("the help text of the program and of a command") {
	fixture f;
	args_config cfg = tool_config();
	cfg.help_header = "tool <file>";
	argv_of a{ "tool" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(), cfg).has_value());
	ostringstream program;
	f.repo.help(program);
	const string p = program.str();
	CHECK(contains(p, "tool <file> [ options ] <command>"));
	CHECK(contains(p, "a test tool"));
	CHECK(contains(p, "Options:"));
	CHECK(contains(p, "--verbose\t-v\tprint more"));
	CHECK(contains(p, "Commands:"));
	CHECK(contains(p, "\trun\t\t\trun the tool"));
	ostringstream run;
	f.repo.help(run, "run");
	const string c = run.str();
	CHECK(contains(c, "tool <file> run [ options ]"));
	CHECK(contains(c, "Command options:"));
	CHECK(contains(c, "--count\t\t-n\thow many times (default: 1)"));
	// the surface default text replaces the value in the help
	CHECK(contains(c, "(default: none)"));
}

TEST_CASE("numeric help can hide a default without changing its value") {
	option_spec hidden{ "port", "run", size_t{ 0 }, "optional port",
		{ { "" }, { "run", '\0', size_t{ 12 } } } };
	hidden.show_default = false;
	option_spec visible{ "count", "run", size_t{ 7 }, "how many",
		{ { "" }, { "run" } } };
	options_repository repo;
	REQUIRE(repo.declare({ .options = { hidden, visible },
		.commands = { { "run", "run the tool" } } }).has_value());
	size_t port = 0;
	REQUIRE(repo.bind("port", port).has_value());
	CHECK(port == 0);
	CHECK_FALSE(repo.given("port"));
	ostringstream program, command;
	repo.help(program);
	repo.help(command, "run");
	for (const auto& text : { program.str(), command.str() }) {
		CHECK(contains(text, "optional port\n"));
		CHECK_FALSE(contains(text, "optional port (default:"));
		CHECK(contains(text, "how many (default: 7)"));
	}
	argv_of a{ "tool", "run" };
	REQUIRE(repo.parse_args(a.argc(), a.argv(), tool_config()).has_value());
	CHECK(port == 12);
	CHECK_FALSE(repo.given("port"));
	argv_of b{ "tool", "run", "--port", "0" };
	REQUIRE(repo.parse_args(b.argc(), b.argv(), tool_config()).has_value());
	CHECK(port == 0);
	CHECK(repo.given("port"));
	CHECK(kind_of(*repo.find("port")) == option_kind::numeric);
	REQUIRE(repo.declare({ .options = { hidden } }).has_value());
}

TEST_CASE("the help shows the declared default and no trailing space") {
	fixture f;
	args_config cfg = tool_config();
	cfg.help_header = "tool <file>";
	argv_of a{ "tool", "--help", "--verbose" };
	REQUIRE(f.repo.parse_args(a.argc(), a.argv(), cfg).has_value());
	REQUIRE(f.repo.get<bool>("help"));
	ostringstream program, run;
	f.repo.help(program);
	f.repo.help(run, "run");
	const string p = program.str();
	CHECK(contains(p, "show the help (default: false)"));
	CHECK(contains(p, "print more (default: false)"));
	for (const string& text : { p, run.str() }) {
		istringstream lines(text);
		for (string line; getline(lines, line); )
			CHECK_MESSAGE(!line.ends_with(' '),
				(std::string("line: '") + line + "'"));
	}
}

} // TEST_SUITE

TEST_SUITE("options free inputs") {

TEST_CASE("a command with free_inputs takes a word that names no file as an input") {
	option_set s = tool_set();
	s.commands[1].free_inputs = true;
	options_repository repo;
	REQUIRE(repo.declare(s).has_value());
	argv_of show{ "tool", "show", "no such word" };
	auto r = repo.parse_args(show.argc(), show.argv(), tool_config());
	REQUIRE(r.has_value());
	CHECK(r.value().command == "show");
	CHECK(r.value().inputs == vector<string>{ "no such word" });
	argv_of run{ "tool", "run", "no such word" };
	CHECK_FALSE(repo.parse_args(run.argc(), run.argv(), tool_config())
		.has_value());
}

TEST_CASE("args_config free_inputs takes a word before the command as an input") {
	fixture f;
	args_config cfg = tool_config();
	cfg.free_inputs = true;
	argv_of a{ "tool", "no such word", "run" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), cfg);
	REQUIRE(r.has_value());
	CHECK(r.value().command == "run");
	CHECK(r.value().inputs == vector<string>{ "no such word" });
	CHECK_FALSE(f.repo.parse_args(a.argc(), a.argv(), tool_config())
		.has_value());
}

} // TEST_SUITE

TEST_SUITE("options after --") {

TEST_CASE("without keep_after_options the words after -- are inputs") {
	fixture f;
	argv_of a{ "tool", "run", "-", "--", "5", "-v" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), tool_config());
	REQUIRE(r.has_value());
	CHECK(r.value().inputs == vector<string>{ "-", "5", "-v" });
	CHECK(r.value().after_options.empty());
	CHECK_FALSE(f.repo.get<bool>("verbose"));
}

TEST_CASE("keep_after_options keeps the words after -- apart") {
	fixture f;
	args_config cfg = tool_config();
	cfg.keep_after_options = true;
	argv_of a{ "tool", "run", "-", "--", "5", "-v" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), cfg);
	REQUIRE(r.has_value());
	CHECK(r.value().command == "run");
	CHECK(r.value().inputs == vector<string>{ "-" });
	CHECK(r.value().after_options == vector<string>{ "5", "-v" });
	CHECK_FALSE(f.repo.get<bool>("verbose"));
}

TEST_CASE("keep_after_options with no word after --") {
	fixture f;
	args_config cfg = tool_config();
	cfg.keep_after_options = true;
	argv_of a{ "tool", "run", "-", "--" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), cfg);
	REQUIRE(r.has_value());
	CHECK(r.value().inputs == vector<string>{ "-" });
	CHECK(r.value().after_options.empty());
}

TEST_CASE("keep_after_options takes a second -- as a word") {
	fixture f;
	args_config cfg = tool_config();
	cfg.keep_after_options = true;
	argv_of a{ "tool", "run", "--", "a", "--", "b" };
	auto r = f.repo.parse_args(a.argc(), a.argv(), cfg);
	REQUIRE(r.has_value());
	CHECK(r.value().inputs.empty());
	CHECK(r.value().after_options == vector<string>{ "a", "--", "b" });
}

TEST_CASE("the words after -- choose the default command with inputs") {
	for (bool keep : { false, true }) {
		CAPTURE(keep);
		fixture f;
		args_config cfg = tool_config();
		cfg.default_command = "run";
		cfg.default_command_when_inputs = "show";
		cfg.keep_after_options = keep;
		argv_of a{ "tool", "--", "x" };
		auto r = f.repo.parse_args(a.argc(), a.argv(), cfg);
		REQUIRE(r.has_value());
		CHECK(r.value().command == "show");
		CHECK_FALSE(r.value().command_given);
		if (keep) {
			CHECK(r.value().inputs.empty());
			CHECK(r.value().after_options == vector<string>{ "x" });
		} else {
			CHECK(r.value().inputs == vector<string>{ "x" });
			CHECK(r.value().after_options.empty());
		}
	}
}

} // TEST_SUITE
