// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for the AST views of the JSON grammar: with the JSON policy they
// give the values and the order of format::json::tree, and with no @api
// line the detection finds the maps, the lists and the strings.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "json_ast_parser_ast.generated.h"
#include "json_auto_parser_ast.generated.h"
#include "format/json/json_ast_policy.h"

#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace std;
using namespace idni;

namespace ja = json_ast_parser_ast;
namespace jo = json_auto_parser_ast;
namespace jt = idni::format::json;
namespace pol = idni::format::json::ast_policy;
namespace ps = idni::parser_strings;

namespace {

template <typename V>
V must(::idni::diagnostics::result<V> r) {
	REQUIRE(r.has_value());
	return r.value();
}

// The root view of @p text, and the handle that keeps its tree.
template <typename P, typename Start>
auto view_of(const string& text) {
	auto r = P::instance().parse(text.data(), text.size());
	REQUIRE(r.found);
	const tref t = r.get_shaped_tree2();
	return pair{ must(Start::from(t)).value(), P::tree::geth(t) };
}
auto api_of(const string& text) {
	return view_of<json_ast_parser, ja::start_view>(text);
}
auto auto_of(const string& text) {
	return view_of<json_auto_parser, jo::start_view>(text);
}

// The JSON tree of @p text, and the handle that keeps it.
auto tree_of(const string& text) {
	auto r = jt::tree::get(string_view(text));
	REQUIRE(r.has_value());
	return pair{ &jt::tree::get(r.value()), jt::tree::geth(r.value()) };
}

size_t count(const jt::tree& t) {
	size_t n = 0;
	for (const auto& c : t.children_trees()) (void)c, ++n;
	return n;
}

template <typename V>
concept has_as_string = requires(const V& v) { v.as_string(); };
template <typename V>
concept has_as_double = requires(const V& v) { v.as_double(); };
template <typename V>
concept has_as_bool = requires(const V& v) { v.as_bool(); };

// The view @p v gives the value of the JSON tree @p t, in the same order.
void same(const ja::value_view& v, const jt::tree& t) {
	if (t.is_null()) {
		REQUIRE(v.is_null_sym());
		CHECK(must(v.as_null_sym()).is_null());
	}
	else if (t.is_bool()) {
		REQUIRE(v.is_true_sym() == t.get_bool());
		REQUIRE(v.is_false_sym() != t.get_bool());
		if (t.get_bool()) CHECK(must(v.as_true_sym()).as_bool());
		else CHECK_FALSE(must(v.as_false_sym()).as_bool());
	}
	else if (t.is_number()) {
		const double d = must(pol::number(must(v.as_number())));
		CHECK(d == t.get_number());
		CHECK(signbit(d) == signbit(t.get_number()));
	}
	else if (t.is_string()) {
		const auto s = must(v.as_q_str());
		CHECK(must(s.as_string()) == t.get_string());
		CHECK(must(pol::text(s)) == t.get_string());
	}
	else if (t.is_array()) {
		const auto a = must(v.as_arr());
		const auto items = a.items();
		REQUIRE(items.size() == count(t));
		CHECK(a.size() == items.size());
		CHECK_FALSE(a.at(items.size()).has_value());
		size_t i = 0;
		for (const auto& c : t.children_trees()) same(items[i++], c);
	}
	else {
		REQUIRE(t.is_object());
		const auto o = must(v.as_object());
		const auto es = o.entries();
		REQUIRE(es.size() == count(t));
		size_t i = 0;
		for (const auto& c : t.children_trees()) {
			CHECK(must(es[i].first.as_string()) == c.get_string());
			same(es[i].second, c.value_tree());
			const auto found = o.find(c.get_string());
			const tref tf = t.find(c.get_string());
			REQUIRE(found.has_value());
			REQUIRE(tf != nullptr);
			same(*found, jt::tree::get(tf));
			++i;
		}
	}
}

// The views of @p text and the JSON tree of @p text give the same values.
ja::value_view compare(const string& text) {
	INFO(text);
	const auto [v, keep] = api_of(text);
	const auto [t, keep2] = tree_of(text);
	same(v, *t);
	return v;
}

} // namespace

TEST_SUITE("format ast: the JSON policy") {
	TEST_CASE("an empty object and an empty array") {
		const auto o = must(compare("{}").as_object());
		CHECK(o.entries().empty());
		CHECK_FALSE(o.find("x").has_value());
		CHECK_FALSE(o.contains("x"));
		const auto a = must(compare("[]").as_arr());
		CHECK(a.size() == 0);
		CHECK(a.items().empty());
		CHECK_FALSE(a.at(0).has_value());
	}

	TEST_CASE("the values of an object, in their order") {
		const string text = R"({"name":"Ada","items":[1,2,3],"ok":true,)"
			R"("off":false,"nil":null})";
		const auto [v, keep] = api_of(text);
		const auto [t, keep2] = tree_of(text);
		same(v, *t);
		const auto o = must(v.as_object());
		vector<string> keys;
		for (const auto& [k, x] : o.entries())
			keys.push_back(must(k.as_string()));
		CHECK(keys == vector<string>{ "name", "items", "ok", "off", "nil" });
		CHECK(must(must(o.find("name")->as_q_str()).as_string()) == "Ada");
		const auto items = must(o.find("items")->as_arr());
		REQUIRE(items.size() == 3);
		CHECK(must(pol::number(must(items.at(2)->as_number()))) == 3);
		CHECK(o.find("nil")->is_null_sym());
		CHECK_FALSE(o.find("absent").has_value());
		CHECK(t->find("absent") == nullptr);
	}

	TEST_CASE("the escapes of the keys and the values") {
		const string text = R"({"a\\b":"line\n\u0041",)"
			R"("music":"\uD834\uDD1E"})";
		const auto [v, keep] = api_of(text);
		const auto [t, keep2] = tree_of(text);
		same(v, *t);
		const auto o = must(v.as_object());
		REQUIRE(o.find("a\\b").has_value());
		CHECK(must(must(o.find("a\\b")->as_q_str()).as_string())
			== "line\nA");
		CHECK(must(must(o.find("music")->as_q_str()).as_string())
			== "\xF0\x9D\x84\x9E");
	}

	TEST_CASE("nested values and an empty string") {
		const string text = R"({"nested":[{},[],{"x":-12.5e2}],"empty":""})";
		const auto [v, keep] = api_of(text);
		const auto [t, keep2] = tree_of(text);
		same(v, *t);
		const auto o = must(v.as_object());
		CHECK(o.entries().size() == 2);
		const auto nested = must(o.find("nested")->as_arr());
		REQUIRE(nested.size() == 3);
		const auto inner = must(nested.at(2)->as_object());
		CHECK(must(pol::number(must(inner.find("x")->as_number())))
			== -1250);
		CHECK(must(must(o.find("empty")->as_q_str()).as_string()).empty());
	}

	TEST_CASE("a repeated key keeps its first place and its last value") {
		const string text = R"({"k":1,"k":2,"z":3})";
		const auto o = must(compare(text).as_object());
		const auto es = o.entries();
		REQUIRE(es.size() == 2);
		CHECK(must(es[0].first.as_string()) == "k");
		CHECK(must(es[1].first.as_string()) == "z");
		CHECK(must(pol::number(must(o.find("k")->as_number()))) == 2);
		CHECK(must(pol::number(must(o.find("z")->as_number()))) == 3);
	}

	TEST_CASE("the numbers are the doubles of the JSON tree") {
		const string text = "[0,-0,1.25,1e2,9007199254740993]";
		const auto [v, keep] = api_of(text);
		const auto [t, keep2] = tree_of(text);
		same(v, *t);
		const auto a = must(v.as_arr());
		REQUIRE(a.size() == 5);
		const auto n1 = must(a.at(1)->as_number());
		CHECK(must(pol::number(n1)) == 0);
		CHECK_FALSE(signbit(must(pol::number(n1))));
		// the view keeps the text of a large integer, and its double
		// is the double of the tree
		const auto n4 = must(a.at(4)->as_number());
		CHECK(n4.terminals() == "9007199254740993");
		CHECK(t->child_tree(4).get_integer_text() == "9007199254740993");
		CHECK(must(n4.as_double()) == t->child_tree(4).get_number());
	}

	TEST_CASE("a lone surrogate and a number out of range give an error") {
		const auto [s, keep1] = api_of(R"("\uD800")");
		CHECK(must(s.as_q_str()).as_string().has_error());
		CHECK(pol::text(must(s.as_q_str())).has_error());
		CHECK(jt::tree::get(string_view(R"("\uD800")")).has_error());
		const auto [n, keep2] = api_of("1e400");
		const auto num = must(n.as_number());
		CHECK(pol::number(num).report().first_error_message()
			== ps::messages::json_invalid_number);
		CHECK(num.as_double().report().first_error_message()
			== ps::messages::ast_number_range);
		CHECK(jt::tree::get(string_view("1e400")).has_error());
	}

	TEST_CASE("a number below the smallest double reads as 0") {
		const auto [v, keep] = api_of("1e-400");
		const auto [t, keep2] = tree_of("1e-400");
		same(v, *t);
		const auto num = must(v.as_number());
		CHECK(must(num.as_double()) == 0);
		CHECK(must(pol::number(num)) == 0);
		CHECK(t->get_number() == 0);
	}
}

TEST_SUITE("format ast: the JSON grammar with no @api line") {
	TEST_CASE("the detection finds the maps, the lists and the strings") {
		static_assert(!has_as_string<jo::q_str_view>);
		static_assert(!has_as_double<jo::number_view>);
		static_assert(!has_as_bool<jo::true_sym_view>);
		const string text = R"({"k":[1,"x"],"k":2,"a\\b":"\u0041"})";
		const auto [v, keep] = auto_of(text);
		const auto o = must(v.as_object());
		// the structural entries keep each repeated key
		const auto es = o.entries();
		REQUIRE(es.size() == 3);
		CHECK(es[0].first.text() == "k");
		CHECK(es[1].first.text() == "k");
		CHECK(es[2].first.text() == "a\\\\b");
		CHECK(must(pol::text(es[2].first)) == "a\\b");
		CHECK(must(es[2].second.as_q_str()).text() == "\\u0041");
		CHECK(must(pol::text(must(es[2].second.as_q_str()))) == "A");
		// find() gives the first entry of a key
		const auto first = must(o.find("k")->as_arr());
		REQUIRE(first.size() == 2);
		CHECK(must(pol::number(must(first.at(0)->as_number()))) == 1);
		CHECK(must(first.at(1)->as_q_str()).text() == "x");
		CHECK(must(pol::number(must(es[1].second.as_number()))) == 2);
	}
}
