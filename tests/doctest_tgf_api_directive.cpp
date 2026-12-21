// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for the @api directive of a TGF load and the grammar option api.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"

#include <string>
#include <vector>

using namespace std;
using namespace idni;
namespace ps = idni::parser_strings;

namespace {

const string api_rules =
	"start    => value.\n"
	"value    => object | arr | q_str | number | true_sym | false_sym\n"
	"          | null_sym | internal.\n"
	"object   => '{' q_str ':' value '}'.\n"
	"arr      => '[' value ']'.\n"
	"q_str    => '\"' 'a' '\"'.\n"
	"number   => '1'.\n"
	"true_sym => \"true\".\n"
	"false_sym => \"false\".\n"
	"null_sym => \"null\".\n"
	"internal => 'x'.\n";

const string api_forms =
	"@api internal.\n"
	"@api object :map, key=q_str, value=value, duplicates=last.\n"
	"@api arr :list, element=value.\n"
	"@api q_str :string, decode=json.\n"
	"@api number :number, type=double.\n"
	"@api true_sym :bool_true.\n"
	"@api false_sym :bool_false.\n"
	"@api null_sym :null.\n"
	"@api value :raw.\n";

diagnostics::result<grammar<char>> load(nonterminals<char>& nts,
	const string& src, bool presplit)
{
	return presplit ? tgf<char>::from_string_presplit(nts, src)
		: tgf<char>::from_string(nts, src);
}

size_t id_of(const nonterminals<char>& nts, const string& name) {
	auto id = nts.find(name);
	REQUIRE(id.has_value());
	return *id;
}

string text_of(const diagnostics::report& rep, ps::id_t k) {
	auto t = rep.error_text_attr(k);
	return t ? string(*t) : string("<none>");
}

} // namespace

TEST_SUITE("tgf: @api directive") {
	TEST_CASE("each form gives its override entry") {
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			options_repository repo;
			options_scope scope(repo);
			nonterminals<char> nts;
			auto gr = load(nts, api_forms + api_rules, presplit);
			REQUIRE(gr.has_value());
			grammar<char> g = std::move(gr).value();
			const auto& api = g.opt().api;
			using opts = map<string, string>;
			const map<string, api_override> want = {
				{ "internal",  { "", {} } },
				{ "object",    { "map", opts{ { "key", "q_str" },
					{ "value", "value" }, { "duplicates", "last" } } } },
				{ "arr",       { "list", opts{ { "element", "value" } } } },
				{ "q_str",     { "string", opts{ { "decode", "json" } } } },
				{ "number",    { "number", opts{ { "type", "double" } } } },
				{ "true_sym",  { "bool_true", {} } },
				{ "false_sym", { "bool_false", {} } },
				{ "null_sym",  { "null", {} } },
				{ "value",     { "raw", {} } },
			};
			CHECK(api.size() == want.size());
			for (const auto& [name, o] : want) {
				CAPTURE(name);
				auto it = api.find(id_of(nts, name));
				REQUIRE(it != api.end());
				CHECK(it->second.shape == o.shape);
				CHECK(it->second.options == o.options);
			}
			REQUIRE(repo.declare(grammar_option_set()).has_value());
			REQUIRE(g.bind_options().has_value());
			const auto entries = repo.get<option_list>("api");
			CHECK(entries.size() == want.size());
			CHECK(ranges::find(entries, "internal") != entries.end());
			CHECK(ranges::find(entries,
				"object: map duplicates=last key=q_str value=value")
					!= entries.end());
			g.unbind_options();
		}
	}

	TEST_CASE("a grammar with no @api has no override") {
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load(nts, api_rules, presplit);
			REQUIRE(gr.has_value());
			CHECK(gr.value().opt().api.empty());
		}
	}

	TEST_CASE("a write of the option api goes through the codec") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = load(nts, api_rules, false);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(repo.declare(grammar_option_set()).has_value());
		REQUIRE(g.bind_options().has_value());
		CHECK(repo.set("api", option_value(option_list{
			"arr: list element=value", "internal" })).has_value());
		REQUIRE(g.opt().api.size() == 2);
		CHECK(g.opt().api.at(id_of(nts, "arr")).options.at("element")
			== "value");
		auto bad = repo.set("api", option_value(option_list{
			"arr: list", "internal" }));
		CHECK(bad.has_error());
		CHECK(text_of(bad.report(), ps::label::option) == "element");
		CHECK(g.opt().api.size() == 2);
		auto twice = repo.set("api", option_value(option_list{
			"internal", "internal: raw" }));
		CHECK(twice.has_error());
		CHECK(twice.report().first_error_message()
			== ps::messages::api_target_twice);
		g.unbind_options();
	}

	TEST_CASE("each malformed directive fails the load") {
		struct bad_case {
			string directives;
			string_view message;
			string target, option;
		};
		const vector<bad_case> cases = {
			{ "@api object :shape_x.", ps::messages::api_unknown_shape,
				"object", "shape_x" },
			{ "@api object :map, key=q_str, value=value, sort=yes.",
				ps::messages::api_unknown_option, "object", "sort" },
			{ "@api true_sym :bool_true, x=y.",
				ps::messages::api_unknown_option, "true_sym", "x" },
			{ "@api object :map, key=q_str, key=q_str, value=value.",
				ps::messages::api_option_twice, "object", "key" },
			{ "@api object :map, key=q_str.",
				ps::messages::api_missing_option, "object", "value" },
			{ "@api arr :list.", ps::messages::api_missing_option,
				"arr", "element" },
			{ "@api object :map, key=q_str, value=value, duplicates=first.",
				ps::messages::api_bad_value, "object", "duplicates" },
			{ "@api number :number, type=float.",
				ps::messages::api_bad_value, "number", "type" },
			{ "@api q_str :string, decode=c_like.",
				ps::messages::api_unknown_profile, "q_str", "decode" },
			{ "@api arr :list, element.", ps::messages::api_form,
				"arr", "element" },
			{ "@api arr, q_str.", ps::messages::api_form, "arr",
				"@api arr, q_str." },
			{ "@api arr :list, element=value; q_str :raw.",
				ps::messages::api_form, "arr",
				"@api arr :list, element=value; q_str :raw." },
			{ "@api q_str.\n@api q_str :raw.",
				ps::messages::api_target_twice, "q_str", "<none>" },
			{ "@api missing_rule.", ps::messages::api_unknown_target,
				"missing_rule", "<none>" },
		};
		for (bool presplit : { false, true })
		for (const auto& c : cases) {
			CAPTURE(presplit);
			CAPTURE(c.directives);
			nonterminals<char> nts;
			auto gr = load(nts, c.directives + "\n" + api_rules, presplit);
			CHECK_FALSE(gr.has_value());
			const auto& rep = gr.report();
			CHECK(rep.first_error_code()
				== diagnostics::code::invalid_argument);
			CHECK(rep.first_error_message() == c.message);
			CHECK(text_of(rep, ps::label::target) == c.target);
			CHECK(text_of(rep, ps::label::option) == c.option);
			CHECK(rep.error_attr(ps::label::line).has_value());
		}
	}

	TEST_CASE("a misspelled target creates no nonterminal") {
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load(nts, "@api missing_rule.\n" + api_rules,
				presplit);
			CHECK_FALSE(gr.has_value());
			CHECK_FALSE(nts.find("missing_rule").has_value());
		}
	}

	TEST_CASE("a @dynamic name is a target") {
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load(nts, "@dynamic dyn.\n@api dyn :raw.\n"
				"start => dyn | 'a'.\n", presplit);
			REQUIRE(gr.has_value());
			const auto& api = gr.value().opt().api;
			REQUIRE(api.size() == 1);
			auto it = api.find(id_of(nts, "dyn"));
			REQUIRE(it != api.end());
			CHECK(it->second.shape == "raw");
		}
	}

	TEST_CASE("a rule that the load adds for a negation is no target") {
		const string rules = "start => id.\nid => chars & ~kw.\n"
			"chars => 'a'+.\nkw => \"ab\".\n";
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load(nts, "@api __N_0.\n" + rules, presplit);
			CHECK_FALSE(gr.has_value());
			CHECK(gr.report().first_error_message()
				== ps::messages::api_unknown_target);
		}
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = load(nts, rules, false);
		REQUIRE(gr.has_value());
		REQUIRE(nts.find("__N_0").has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(repo.declare(grammar_option_set()).has_value());
		REQUIRE(g.bind_options().has_value());
		auto bad = repo.set("api", option_value(option_list{ "__N_0" }));
		CHECK(bad.has_error());
		CHECK(bad.report().first_error_message()
			== ps::messages::api_unknown_target);
		CHECK(repo.set("api", option_value(option_list{ "id" }))
			.has_value());
		g.unbind_options();
	}

	TEST_CASE("a rule of the text that starts with __N_ is a target") {
		for (bool presplit : { false, true }) {
			CAPTURE(presplit);
			nonterminals<char> nts;
			auto gr = load(nts, "@api __N_x.\nstart => __N_x.\n"
				"__N_x => 'a'.\n", presplit);
			REQUIRE(gr.has_value());
			CHECK(gr.value().opt().api.contains(id_of(nts, "__N_x")));
		}
	}

	TEST_CASE("a write of the option api accepts the targets of @api") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = load(nts, "@dynamic dyn.\nstart => ref | dyn | rule.\n"
			"rule => 'a'.\n", false);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(repo.declare(grammar_option_set()).has_value());
		REQUIRE(g.bind_options().has_value());
		// ref is only referenced, so it has a nonterminal and no rule
		REQUIRE(nts.find("ref").has_value());
		auto bad = repo.set("api", option_value(option_list{ "ref: raw" }));
		CHECK(bad.has_error());
		CHECK(bad.report().first_error_message()
			== ps::messages::api_unknown_target);
		CHECK(text_of(bad.report(), ps::label::target) == "ref");
		CHECK(g.opt().api.empty());
		CHECK(repo.set("api", option_value(option_list{
			"rule: raw", "dyn" })).has_value());
		CHECK(g.opt().api.size() == 2);
		g.unbind_options();
	}

	TEST_CASE("a write of an unknown target creates no nonterminal") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		auto gr = load(nts, "@api arr :list, element=value.\n" + api_rules,
			false);
		REQUIRE(gr.has_value());
		grammar<char> g = std::move(gr).value();
		REQUIRE(repo.declare(grammar_option_set()).has_value());
		REQUIRE(g.bind_options().has_value());
		auto bad = repo.set("api", option_value(option_list{
			"missing_rule: raw" }));
		CHECK(bad.has_error());
		CHECK(bad.report().first_error_code()
			== diagnostics::code::invalid_argument);
		CHECK(bad.report().first_error_message()
			== ps::messages::invalid_symbol);
		CHECK_FALSE(nts.find("missing_rule").has_value());
		REQUIRE(g.opt().api.size() == 1);
		CHECK(g.opt().api.contains(id_of(nts, "arr")));
		g.unbind_options();
	}

	TEST_CASE("an error gives the line of its directive") {
		nonterminals<char> nts;
		auto gr = load(nts, "@api arr :list.\n" + api_rules
			+ "@api missing_rule.\n", false);
		CHECK_FALSE(gr.has_value());
		CHECK(gr.report().error_attr(ps::label::line) == 1);
		nonterminals<char> nts2;
		auto late = load(nts2, api_rules + "@api missing_rule.\n", true);
		CHECK_FALSE(late.has_value());
		CHECK(late.report().error_attr(ps::label::line) == 12);
	}
}
