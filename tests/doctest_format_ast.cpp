// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for the typed read views of tgf gen --ast: the accessor forms,
// the names, the detection of lists, maps and strings, and the generator.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "ast_forms_parser_ast.generated.h"
#include "ast_names_parser_ast.generated.h"
#include "json_ast_parser_ast.generated.h"
#include "ast_literal_parser_ast.generated.h"
#include "ast_paths_parser_ast.generated.h"
#include "ast_root_parser_ast.generated.h"
#include "ast_mutual_parser_ast.generated.h"
#include "ast_amb_parser_ast.generated.h"
#include "ast_alts_parser_ast.generated.h"
#include "ast_api_parser_ast.generated.h"
#include "ast_derived_parser_ast.generated.h"
#include "ast_derived_path_parser_ast.generated.h"
#include "ast_derived_trim_parser_ast.generated.h"
#include "format/tgf/tgf.h"
#include "tgf/parser_gen.h"
#include "shaping_projection.h"

#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

using namespace std;
using namespace idni;

namespace fa = ast_forms_parser_ast;
namespace na = names::ast_names_parser_ast;
namespace ja = json_ast_parser_ast;
namespace la = ast_literal_parser_ast;
namespace pa = ast_paths_parser_ast;
namespace ra = ast_root_parser_ast;
namespace ma = ast_mutual_parser_ast;
namespace aa = ast_amb_parser_ast;
namespace lt = ast_alts_parser_ast;
namespace api = ast_api_parser_ast;
namespace da = ast_derived_parser_ast;
namespace dp = ast_derived_path_parser_ast;
namespace dt = ast_derived_trim_parser_ast;
namespace ps = idni::parser_strings;

namespace {

// The shaped tree of @p text, and a handle that keeps it.
template <typename P>
pair<tref, htref> parse(const string& text) {
	auto r = P::instance().parse(text.data(), text.size());
	REQUIRE(r.found);
	const tref t = r.get_shaped_tree2();
	return { t, P::tree::geth(t) };
}

template <typename V>
V must(::idni::diagnostics::result<V> r) {
	REQUIRE(r.has_value());
	return r.value();
}

using strings = vector<string>;

template <typename V>
concept has_val = requires(const V& v) { v.val(); };
template <typename V>
concept has_text = requires(const V& v) { v.text(); };
template <typename V>
concept has_a = requires(const V& v) { v.a(); };
template <typename V>
concept has_alts = requires(const V& v) {
	v.alt_0(); v.alt_1(); v.alt_2(); v.b(); };

string text_attr(const diagnostics::report& rep, ps::id_t k) {
	auto t = rep.error_text_attr(k);
	return t ? string(*t) : string("<none>");
}

string read_file(const string& path) {
	ifstream in(path);
	ostringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

// A view with no accessor of an alternative still compiles, and fails here.
template <typename V>
void check_alts() {
	if constexpr (!has_alts<V>)
		FAIL_CHECK("the view has no accessor of an alternative");
	else {
		const auto [aa_root, keep1] = parse<ast_alts_parser>("aa");
		const auto s = must(V::from(aa_root));
		REQUIRE(s.alt_0().has_value());
		CHECK(get<0>(*s.alt_0()).terminals() == "a");
		CHECK(get<1>(*s.alt_0()).terminals() == "a");
		CHECK_FALSE(s.alt_1().has_value());
		CHECK_FALSE(s.alt_2());
		const auto [ab_root, keep2] = parse<ast_alts_parser>("ab");
		const auto t = must(V::from(ab_root));
		CHECK_FALSE(t.alt_0().has_value());
		REQUIRE(t.alt_1().has_value());
		CHECK(get<1>(*t.alt_1()).terminals() == "b");
		REQUIRE(t.b().has_value());
		CHECK_FALSE(t.alt_2());
		const auto [x_root, keep3] = parse<ast_alts_parser>("x");
		const auto u = must(V::from(x_root));
		CHECK(u.alt_2());
		CHECK_FALSE(u.alt_0().has_value());
		CHECK_FALSE(u.b().has_value());
	}
}

template <typename V>
concept has_as_string = requires(const V& v) { v.as_string(); };
template <typename V>
concept has_as_double = requires(const V& v) { v.as_double(); };
template <typename V>
concept has_as_bool = requires(const V& v) { v.as_bool(); };
template <typename V>
concept has_is_null = requires(const V& v) { v.is_null(); };
template <typename V>
concept has_items = requires(const V& v) { v.items(); v.size(); v.at(0); };
template <typename V>
concept has_value_field = requires(const V& v) { v.value(); };
template <typename V>
concept has_optional_0 = requires(const V& v) { v.optional_0(); };
template <typename V>
concept has_str = requires(const V& v) { v.str(); };

// The value view of @p text in the grammar ast_api, and its handle.
template <typename A>
auto api_value(const string& text) {
	const auto [root, keep] = parse<ast_api_parser>(text);
	return pair{ must(A::start::from(root)).value(), keep };
}

// The accessors of each @api shape of the grammar ast_api, with the views
// in @p A. A view with an inferred shape still compiles, and fails here.
template <typename A>
void check_api() {
	using obj = typename A::obj;
	using str = typename A::str;
	using sq = typename A::sq;
	using num = typename A::num;
	using arr = typename A::arr;
	using bag = typename A::bag;
	using pair_v = typename A::pair;
	if constexpr (!has_as_string<str> || !has_as_string<sq>
		|| !has_as_double<num> || !has_as_double<typename A::odd>)
		FAIL_CHECK("a string or a number has no value accessor");
	else {
		// the last value of a key in the place of its first entry, and a
		// key with its escapes decoded
		const auto [v, keep] = api_value<A>(R"({"a\nb": 1, "k": 1, "k": 2})");
		const obj o = must(v.as_obj());
		const auto es = o.entries();
		REQUIRE(es.size() == 2);
		CHECK(es[0].first.text() == "a\\nb");
		CHECK(must(es[0].first.as_string()) == "a\nb");
		CHECK(must(es[1].first.as_string()) == "k");
		CHECK(must(must(es[1].second.as_num()).as_double()) == 2.0);
		CHECK(o.contains("a\nb"));
		CHECK_FALSE(o.contains("a\\nb"));
		REQUIRE(o.find("k").has_value());
		CHECK(must(must(o.find("k")->as_num()).as_double()) == 2.0);
		const auto [s, keep2] = api_value<A>(R"("x\u0041y")");
		CHECK(must(must(s.as_str()).as_string()) == "xAy");
		const auto [bad, keep3] = api_value<A>(R"("\uD800")");
		CHECK(must(bad.as_str()).as_string().has_error());
		const auto [q, keep4] = api_value<A>("'ab1'");
		CHECK(must(must(q.as_sq()).as_string()) == "ab1");
		const auto [n, keep5] = api_value<A>("-12.5e2");
		CHECK(must(must(n.as_num()).as_double()) == -12.5e2);
		const auto [big, keep6] = api_value<A>("1e400");
		CHECK(must(big.as_num()).as_double().report().first_error_message()
			== ps::messages::ast_number_range);
		// the number reads the whole text of the node
		const auto [odd, keep7] = api_value<A>("#12");
		CHECK(must(odd.as_odd()).as_double().report().first_error_message()
			== ps::messages::ast_not_a_number);
	}
	if constexpr (!has_items<arr> || !has_items<bag>)
		FAIL_CHECK("a list override gives no items()");
	else {
		const auto [a, keep1] = api_value<A>("[1, true, (2;)]");
		const arr l = must(a.as_arr());
		REQUIRE(l.size() == 3);
		CHECK(l.items()[1].is_yes());
		REQUIRE(l.at(2).has_value());
		const bag b = must(l.at(2)->as_bag());
		CHECK(b.size() == 1);
		REQUIRE(b.at(0).has_value());
		CHECK(b.at(0)->terminals() == "2");
		CHECK_FALSE(b.at(1).has_value());
	}
	if constexpr (!has_as_bool<typename A::yes>
		|| !has_as_bool<typename A::no> || !has_is_null<typename A::nil>)
		FAIL_CHECK("a Boolean or a null has no value accessor");
	else {
		const auto [t, keep1] = api_value<A>("true");
		CHECK(must(t.as_yes()).as_bool());
		const auto [f, keep2] = api_value<A>("false");
		CHECK_FALSE(must(f.as_no()).as_bool());
		const auto [z, keep3] = api_value<A>("null");
		CHECK(must(z.as_nil()).is_null());
	}
	// an override replaces the inferred accessors
	if constexpr (has_value_field<bag> || has_optional_0<num>
		|| has_str<pair_v>) FAIL_CHECK("a view keeps an inferred accessor");
}

} // namespace

TEST_SUITE("format ast: accessor forms") {
	// the types of the accessors, by the table of the forms
	static_assert(is_same_v<decltype(declval<fa::stmt_view>().name()),
		fa::name_view>);
	static_assert(is_same_v<decltype(declval<fa::stmt_view>().note()),
		optional<fa::note_view>>);
	static_assert(is_same_v<decltype(declval<fa::block_view>().stmt()),
		vector<fa::stmt_view>>);
	static_assert(is_same_v<decltype(declval<fa::attrs_view>().key_val()),
		vector<tuple<fa::key_view, fa::val_view>>>);
	static_assert(is_same_v<decltype(declval<fa::expr_view>().as_add()),
		::idni::diagnostics::result<fa::add_view>>);
	static_assert(is_same_v<decltype(declval<fa::term_view>().digit()),
		strings>);
	static_assert(is_same_v<decltype(declval<fa::start_view>().items()),
		vector<fa::stmt_view>>);
	// a field with no bounds in the shaped tree gets no accessor
	static_assert(!has_val<fa::twice_view>);

	TEST_CASE("each form reads its children") {
		const auto [root, keep] = parse<ast_forms_parser>(
			"x = 1 + (2+3) #hi [a:1 bc:22 ];yy = 4;");
		const fa::start_view s = must(fa::start_view::from(root));
		CHECK(s.ref() == root);
		REQUIRE(s.size() == 2);
		CHECK_FALSE(s.at(2).has_value());
		const fa::stmt_view st = s.items()[0];
		CHECK(st.name().alpha() == strings{ "x" });
		CHECK(st.name().terminals() == "x");
		REQUIRE(st.expr().is_add());
		CHECK_FALSE(st.expr().is_term());
		const fa::add_view add = must(st.expr().as_add());
		CHECK(must(add.expr().as_term()).digit() == strings{ "1" });
		CHECK(add.term().digit().empty());
		REQUIRE(add.term().expr().has_value());
		CHECK(add.term().expr()->is_add());
		REQUIRE(st.note().has_value());
		CHECK(st.note()->alpha() == strings{ "h", "i" });
		REQUIRE(st.attrs().has_value());
		const auto kv = st.attrs()->key_val();
		REQUIRE(kv.size() == 2);
		CHECK(get<0>(kv[0]).alpha() == strings{ "a" });
		CHECK(get<1>(kv[0]).digit() == strings{ "1" });
		CHECK(get<0>(kv[1]).alpha() == strings{ "b", "c" });
		CHECK(get<1>(kv[1]).digit() == strings{ "2", "2" });
		const fa::stmt_view st2 = *s.at(1);
		CHECK(st2.name().alpha() == strings{ "y", "y" });
		CHECK_FALSE(st2.note().has_value());
		CHECK_FALSE(st2.attrs().has_value());
		CHECK(must(st2.expr().as_term()).digit() == strings{ "4" });
		CHECK(st2.terminals() == "yy=4;");
	}

	TEST_CASE("from() checks the node kind") {
		const auto [root, keep] = parse<ast_forms_parser>("x = 1;");
		auto wrong = fa::stmt_view::from(root);
		CHECK(wrong.has_error());
		CHECK(wrong.report().first_error_message()
			== ps::messages::ast_wrong_kind);
		CHECK(fa::start_view::from(nullptr).has_error());
		CHECK_FALSE(static_cast<bool>(fa::stmt_view{}));
		CHECK(must(fa::start_view::from(root)).at(0).has_value());
		auto as_term = must(fa::start_view::from(root)).items()[0]
			.expr().as_add();
		CHECK(as_term.has_error());
	}
}

TEST_SUITE("format ast: names") {
	// a keyword, the members ref and size, the type tref, the namespace
	// names and the view type a_view get other names
	static_assert(is_same_v<decltype(declval<na::item_view>().class_()),
		na::class_view>);
	static_assert(is_same_v<decltype(declval<na::item_view>().ref_0()),
		na::ref_view>);
	static_assert(is_same_v<decltype(declval<na::item_view>().size_1()),
		na::size_view>);
	static_assert(is_same_v<decltype(declval<na::item_view>().tref_0()),
		na::tref_view>);
	static_assert(is_same_v<decltype(declval<na::item_view>().names_0()),
		na::names_view>);
	static_assert(is_same_v<decltype(declval<na::item_view>().a()),
		na::a_view>);
	static_assert(is_same_v<decltype(declval<na::item_view>().a_view_0()),
		na::a_view_view>);

	TEST_CASE("the renamed accessors read their children") {
		const auto [root, keep] = parse<names::ast_names_parser>("crsstnav");
		const na::item_view it = must(na::start_view::from(root)).item();
		CHECK(it.class_().terminals() == "c");
		CHECK(it.ref_0().terminals() == "r");
		CHECK(it.size_0().terminals() == "s");
		CHECK(it.size_1().terminals() == "s");
		CHECK(it.tref_0().terminals() == "t");
		CHECK(it.names_0().terminals() == "n");
		CHECK(it.a().terminals() == "a");
		CHECK(it.a_view_0().terminals() == "v");
	}
}

TEST_SUITE("format ast: detection on json.tgf") {
	static_assert(is_same_v<decltype(declval<ja::object_view>().entries()),
		vector<pair<ja::q_str_view, ja::value_view>>>);
	static_assert(is_same_v<decltype(declval<ja::arr_view>().at(0)),
		optional<ja::value_view>>);
	static_assert(is_same_v<decltype(declval<ja::q_str_view>().text()),
		string>);

	TEST_CASE("an object is a map with structural entries") {
		const auto [root, keep] = parse<json_ast_parser>(
			"{\"name\":\"Ada\",\"items\":[1,2,3],\"k\":1,\"k\":2}");
		const ja::value_view v = must(ja::start_view::from(root)).value();
		REQUIRE(v.is_object());
		const ja::object_view o = must(v.as_object());
		const auto e = o.entries();
		REQUIRE(e.size() == 4);
		strings keys;
		for (const auto& [k, x] : e) keys.push_back(k.text());
		CHECK(keys == strings{ "name", "items", "k", "k" });
		REQUIRE(o.find("k").has_value());
		CHECK(must(o.find("k")->as_number()).terminals() == "1");
		CHECK(must(o.find("name")->as_q_str()).text() == "Ada");
		CHECK(o.contains("items"));
		CHECK_FALSE(o.contains("absent"));
		const ja::arr_view a = must(o.find("items")->as_arr());
		CHECK(a.size() == 3);
		CHECK(a.items().size() == 3);
		REQUIRE(a.at(1).has_value());
		CHECK(must(a.at(1)->as_number()).terminals() == "2");
		CHECK_FALSE(a.at(3).has_value());
	}

	TEST_CASE("a string view reads the node of its path end") {
		const auto [root, keep] = parse<json_ast_parser>(
			"{\"name\":\"Ada\"}");
		const ja::object_view o = must(must(ja::start_view::from(root))
			.value().as_object());
		REQUIRE(o.entries().size() == 1);
		const tref key = o.entries()[0].first.ref();
		const ja::q_str_view q = must(ja::q_str_view::from(key));
		CHECK(q.text() == "name");
		CHECK(must(ja::str_view::from(key)).text() == "name");
		const ja::value_view v = o.entries()[0].second;
		REQUIRE(v.is_q_str());
		CHECK(must(ja::q_str_view::from(must(v.as_q_str()).ref())).text()
			== "Ada");
	}

	TEST_CASE("empty values and a lexical string") {
		const auto [root, keep] = parse<json_ast_parser>(
			"[[],{},\"a\\\\nb\",\"\"]");
		const ja::arr_view a = must(must(ja::start_view::from(root))
			.value().as_arr());
		REQUIRE(a.size() == 4);
		CHECK(must(a.at(0)->as_arr()).size() == 0);
		CHECK(must(a.at(0)->as_arr()).items().empty());
		CHECK(must(a.at(1)->as_object()).entries().empty());
		CHECK_FALSE(must(a.at(1)->as_object()).contains(""));
		// no decoder in this slice: the text keeps its escapes
		CHECK(must(a.at(2)->as_q_str()).text() == "a\\\\nb");
		CHECK(must(a.at(3)->as_q_str()).text().empty());
	}
}

TEST_SUITE("format ast: literals and paths") {
	static_assert(is_same_v<decltype(declval<la::start_view>().optional_0()),
		bool>);
	// the path a > b matches only for the input bb
	static_assert(!has_a<pa::start_view>);

	TEST_CASE("a kept sign tells the literal optional") {
		const auto [minus, keep1] = parse<ast_literal_parser>("-12");
		const la::start_view m = must(la::start_view::from(minus));
		CHECK(m.optional_0());
		CHECK(m.digit() == strings{ "1", "2" });
		const auto [plain, keep2] = parse<ast_literal_parser>("12");
		CHECK_FALSE(must(la::start_view::from(plain)).optional_0());
	}

	TEST_CASE("the root of a recursive inlined start is its path end") {
		for (const string& in : strings{ "aa", "xaa", "xxaa" }) {
			INFO(in);
			const auto [root, keep] = parse<ast_root_parser>(in);
			CHECK(ra::start_view::from(root).has_value());
			CHECK(ra::a_view::from(root).has_value());
		}
	}

	TEST_CASE("the root of two inlines in each other is its path end") {
		for (const string& in : strings{ "aa", "xaa", "xyaa", "xyxaa" }) {
			INFO(in);
			const auto [root, keep] = parse<ast_mutual_parser>(in);
			CHECK(ma::start_view::from(root).has_value());
			CHECK(ma::a_view::from(root).has_value());
		}
	}

	TEST_CASE("an accessor of an alternative reads its fields") {
		check_alts<lt::start_view>();
	}

	TEST_CASE("an inlined derived class reads the node of its derivation") {
		const auto [root, keep] = parse<ast_derived_parser>("znn");
		const auto x = must(da::start_view::from(root)).x();
		CHECK(x.alt_0().has_value());
		CHECK_FALSE(x.alt_1().has_value());
		const auto [other, keep2] = parse<ast_derived_parser>("nnnn");
		const auto y = must(da::start_view::from(other)).x();
		CHECK_FALSE(y.alt_0().has_value());
		CHECK(y.alt_1().has_value());
	}

	TEST_CASE("a path inline below a derived class reads its path end") {
		const auto [root, keep] = parse<ast_derived_path_parser>("ab");
		const auto w = must(dp::start_view::from(root)).w();
		CHECK(w.size() == 2);
		REQUIRE(w.at(0).has_value());
		CHECK(w.at(0)->terminals() == "a");
	}

	TEST_CASE("each @api shape gives its accessors") {
		struct views {
			using start = api::start_view;
			using obj = api::obj_view;
			using str = api::str_view;
			using sq = api::sq_view;
			using num = api::num_view;
			using arr = api::arr_view;
			using bag = api::bag_view;
			using pair = api::pair_view;
			using yes = api::yes_view;
			using no = api::no_view;
			using nil = api::nil_view;
			using odd = api::odd_view;
		};
		check_api<views>();
	}

	TEST_CASE("from() names an ambiguity node") {
		const auto [root, keep] = parse<ast_amb_parser>("x");
		using tree = ast_amb_parser::tree;
		tref amb = nullptr;
		auto find = [&](const auto& self, tref t) -> void {
			if (amb || !t) return;
			if (tree::get(t).is(ast_amb_parser_nonterminals::__AMB__))
				amb = t;
			for (const tref c : tree::get(t).get_children()) self(self, c);
		};
		find(find, root);
		REQUIRE(amb != nullptr);
		CHECK(aa::start_view::from(amb).report().first_error_message()
			== ps::messages::ast_ambiguity_node);
		CHECK(aa::a_view::from(amb).report().first_error_message()
			== ps::messages::ast_ambiguity_node);
		CHECK(aa::a_view::from(nullptr).report().first_error_message()
			== ps::messages::ast_wrong_kind);
	}

	TEST_CASE("a path inline keeps the node when the path does not match") {
		const auto [cc, keep1] = parse<ast_paths_parser>("cc");
		const tref a = ast_paths_parser::tree::get(cc).first();
		const pa::a_view av = must(pa::a_view::from(a));
		CHECK(av.is_c());
		CHECK_FALSE(av.is_b());
		const auto [bb, keep2] = parse<ast_paths_parser>("bb");
		const tref b = ast_paths_parser::tree::get(bb).first();
		CHECK(pa::b_view::from(b).has_value());
		CHECK(pa::a_view::from(b).has_error());
	}
}

TEST_SUITE("format ast: the generator") {
	parser_gen_options gen_options(const string& name) {
		parser_gen_options o;
		// the temporary folder of macOS and Windows ends with a separator
		o.output_dir = (filesystem::temp_directory_path() / "").string();
		o.name = name;
		o.ast = true;
		return o;
	}

	// the warnings and the AST header of the grammar @p tgf
	pair<string, string> generated(const string& name, const string& tgf) {
		auto r = generate_parser_cpp_from_string<char>(name + ".tgf", tgf,
			gen_options(name));
		REQUIRE(r.has_value());
		ostringstream printed;
		r.report().print(printed);
		const string text = read_file(r.value().back());
		for (const auto& f : r.value()) filesystem::remove(f);
		return { printed.str(), text };
	}

	TEST_CASE("a trim below the derivation of a derived class") {
		CHECK_FALSE(has_text<dt::q_view>);
		const auto [warnings, text] = generated("fa_derived_trim_parser",
			read_file(string(FIXTURES_DIR) + "/ast_derived_trim.tgf"));
		CHECK(warnings.find(string(ps::messages::ast_lost_string_body))
			!= string::npos);
		CHECK(text.find("q_view::text()") == string::npos);
	}

	TEST_CASE("a conditional path gives a warning and a raw parent") {
		const auto [warnings, text] = generated("fa_path_parser",
			"@inline a > b.\nstart => a.\na => b | c.\nb => \"bb\".\n"
			"c => \"cc\".\n");
		CHECK(warnings.find(string(ps::messages::ast_conditional_path))
			!= string::npos);
		CHECK(warnings.find("rule=start name=a") != string::npos);
		CHECK(text.find("start_view::a()") == string::npos);
	}

	TEST_CASE("a path that never matches keeps the node and its accessor") {
		const auto [warnings, text] = generated("fa_never_parser",
			"@inline a > b.\nstart => a.\na => \"aa\".\nb => \"bb\".\n");
		CHECK(warnings.find(string(ps::messages::ast_conditional_path))
			== string::npos);
		CHECK(text.find("inline a_view start_view::a() const {")
			!= string::npos);
		CHECK(text.find("support_::checked<a_view>(t, "
			"fa_never_parser_nonterminals::a)") != string::npos);
	}

	TEST_CASE("a path that never matches gives way to the next path") {
		const auto [warnings, text] = generated("fa_next_parser",
			"@inline a > b, a > c.\nstart => a.\nb => \"bb\".\n"
			"a => c.\nc => \"cc\".\n");
		CHECK(warnings.find(string(ps::messages::ast_conditional_path))
			== string::npos);
		CHECK(text.find("support_::checked<a_view>(t, "
			"fa_next_parser_nonterminals::c)") != string::npos);
		CHECK(text.find("inline a_view start_view::a() const {")
			!= string::npos);
	}

	TEST_CASE("an inlined and trimmed string body gives a warning") {
		const auto [warnings, text] = generated("fa_inl_body_parser",
			"@use char class digit.\n@trim body.\n@inline body.\n"
			"start => quoted.\nquoted => '\"' body '\"'.\n"
			"body => digit*.\n");
		CHECK(warnings.find(string(ps::messages::ast_lost_string_body))
			!= string::npos);
		CHECK(text.find("quoted_view::text()") == string::npos);
	}

	TEST_CASE("a body whose text the shaping erases gives a warning") {
		const auto [warnings, text] = generated("fa_erased_parser",
			"@use char class digit.\n@trim digit.\nstart => quoted.\n"
			"quoted => '\"' body '\"'.\nbody => digit*.\n");
		CHECK(warnings.find(string(ps::messages::ast_lost_string_body))
			!= string::npos);
		CHECK(text.find("quoted_view::text()") == string::npos);
	}

	TEST_CASE("the terminal trim counts the parent after the inline") {
		// the terminals of helper stay below start, so a sign of the
		// repeat does not tell the repeat apart
		const auto [warnings, text] = generated("fa_parent_parser",
			"@inline helper.\n@trim all terminals except children of "
			"start.\nstart => '-'* helper.\nhelper => \"--\".\n");
		CHECK(warnings.find(string(ps::messages::ast_unrecoverable_literal))
			!= string::npos);
		CHECK(warnings.find("rule=start name=repeat_0") != string::npos);
		CHECK(text.find("repeat_0") == string::npos);
	}

	TEST_CASE("the terminal trim of children counts after the inline") {
		// h => '-' is a derived class, whose unknown character already
		// stops the count, so h has two characters
		const auto [warnings, text] = generated("fa_children_parser",
			"@inline h.\n@trim children terminals start.\n"
			"start => h*.\nh => \"-+\".\n");
		CHECK(warnings.find(string(ps::messages::ast_unrecoverable_literal))
			!= string::npos);
		CHECK(warnings.find("rule=start name=repeat_0") != string::npos);
		CHECK(text.find("repeat_0") == string::npos);
	}

	TEST_CASE("a path inline at the body loses its text") {
		const auto [warnings, text] = generated("fa_body_path_parser",
			"@use char class digit.\n@inline body > part.\nstart => obj.\n"
			"obj => '{' [pair (',' pair)*] '}'.\npair => quoted ':' part.\n"
			"quoted => '\"' body '\"'.\nbody => part+.\npart => digit.\n");
		CHECK(warnings.find(string(ps::messages::ast_lost_string_body))
			!= string::npos);
		CHECK(warnings.find("rule=quoted name=body") != string::npos);
		CHECK(text.find("quoted_view::text()") == string::npos);
		// quoted is no map key, so obj is a list of pair
		CHECK(text.find("obj_view::entries()") == string::npos);
		CHECK(text.find("obj_view::items()") != string::npos);
	}

	TEST_CASE("a path inline at the string rule past the body loses its text") {
		const auto [warnings, text] = generated("fa_rule_path_parser",
			"@use char class digit.\n@inline quoted > body > part.\n"
			"start => obj.\nobj => '{' [pair (',' pair)*] '}'.\n"
			"pair => quoted ':' num.\nquoted => '\"' body '\"'.\n"
			"body => part+.\npart => digit.\nnum => digit+.\n");
		CHECK(warnings.find(string(ps::messages::ast_lost_string_body))
			!= string::npos);
		CHECK(warnings.find("rule=quoted name=body") != string::npos);
		CHECK(text.find("quoted_view::text()") == string::npos);
		CHECK(text.find("obj_view::entries()") == string::npos);
	}

	TEST_CASE("a path inline below the body loses its text") {
		const auto [warnings, text] = generated("fa_below_path_parser",
			"@use char class digit.\n@inline wrap > part.\n"
			"start => quoted.\nquoted => '\"' body '\"'.\n"
			"body => wrap+.\nwrap => part part.\npart => digit.\n");
		CHECK(warnings.find(string(ps::messages::ast_lost_string_body))
			!= string::npos);
		CHECK(text.find("quoted_view::text()") == string::npos);
	}

	TEST_CASE("a trimmed string body gives a warning and no text") {
		const auto [warnings, text] = generated("fa_body_parser",
			"@use char class digit.\n@trim body.\nstart => quoted.\n"
			"quoted => '\"' body '\"'.\nbody => digit*.\n");
		CHECK(warnings.find(string(ps::messages::ast_lost_string_body))
			!= string::npos);
		CHECK(text.find("quoted_view::text()") == string::npos);
	}

	TEST_CASE("a name with a suffix holds no double underscore") {
		const auto [warnings, text] = generated("fa_class_parser",
			"start => class class.\nclass => 'c'.\n");
		CHECK(text.find("class_view class_0() const;") != string::npos);
		CHECK(text.find("class_view class_1() const;") != string::npos);
		CHECK(text.find("class__") == string::npos);
	}

	TEST_CASE("a trimmed literal gives a warning") {
		const auto [warnings, text] = generated("fa_trimmed_parser",
			"@use char classes digit.\n@trim all terminals.\n"
			"start => '-'? digit+.\n");
		CHECK(warnings.find(string(ps::messages::ast_unrecoverable_literal))
			!= string::npos);
		CHECK(warnings.find("rule=start name=optional_0") != string::npos);
		CHECK(text.find("optional_0") == string::npos);
	}

	TEST_CASE("a delimiter that is no quote makes no string") {
		const auto [warnings, text] = generated("fa_wrapped_parser",
			"@use char classes digit.\nstart => wrapped.\n"
			"wrapped => 'x' digit* 'x'.\n");
		CHECK(text.find("wrapped_view::text()") == string::npos);
		const auto [w2, quoted] = generated("fa_quoted_parser",
			"@use char classes digit.\nstart => wrapped.\n"
			"wrapped => '\\'' digit* '\\''.\n");
		CHECK(quoted.find("wrapped_view::text()") != string::npos);
	}

	// the printed report of the grammar @p tgf, which gives an error and
	// no file
	string refused(const string& name, const string& tgf) {
		const auto o = gen_options(name);
		const string header = o.output_dir + name + ".generated.h";
		const string ast = o.output_dir + name + "_ast.generated.h";
		filesystem::remove(header);
		filesystem::remove(ast);
		auto r = generate_parser_cpp_from_string<char>(name + ".tgf", tgf, o);
		CHECK_FALSE(r.has_value());
		CHECK_FALSE(filesystem::exists(header));
		CHECK_FALSE(filesystem::exists(ast));
		if (r.has_value()) for (const auto& f : r.value())
			filesystem::remove(f);
		ostringstream printed;
		r.report().print(printed);
		return printed.str();
	}

	TEST_CASE("an @api override that does not fit gives an error") {
		struct row { string id, tgf, message, attrs; };
		const string str = "q => '\"' b '\"'.\nb => alpha*.\n";
		const string kv = "k => '\"' kb '\"'.\nkb => alpha*.\nv => 'v'.\n";
		const vector<row> rows{
			{ "a string shape on a rule with no quotes",
				"@api r :string.\nstart => r.\nr => a b.\na => 'a'.\n"
				"b => 'b'.\n", string(ps::messages::api_shape_mismatch),
				"target=r option=string" },
			{ "the json profile on a string in single quotes",
				"@use char class alpha.\n@api q :string, decode=json.\n"
				"start => q.\nq => '\\'' b '\\''.\nb => alpha*.\n",
				string(ps::messages::api_shape_mismatch),
				"target=q option=decode" },
			{ "a string whose body the shaping removes",
				"@use char class alpha.\n@trim b.\n@api q :string.\n"
				"start => q.\n" + str,
				string(ps::messages::api_text_removed),
				"target=q option=string" },
			{ "a number whose text the shaping removes",
				"@use char class digit.\n@trim all terminals.\n"
				"@api n :number, type=double.\nstart => n.\nn => digit+.\n",
				string(ps::messages::api_text_removed),
				"target=n option=number" },
			{ "a shape on a rule that the shaping inlines",
				"@inline a.\n@api a :raw.\nstart => a.\na => \"aa\".\n",
				string(ps::messages::api_no_node), "target=a option=raw" },
			{ "a list element that is no field of the rule",
				"@api r :list, element=c.\nstart => r c.\nr => a*.\n"
				"a => 'a'.\nc => 'c'.\n", string(ps::messages::api_no_field),
				"target=r option=element" },
			{ "a list element at two places",
				"@api r :list, element=a.\nstart => r.\nr => a b a.\n"
				"a => 'a'.\nb => 'b'.\n",
				string(ps::messages::api_not_unique),
				"target=r option=element" },
			{ "a map key that is no field of an item",
				"@use char class alpha.\n@api r :map, key=c, value=v.\n"
				"start => r c.\nr => p*.\np => k v.\nc => 'c'.\n" + kv,
				string(ps::messages::api_no_field), "target=r option=key" },
			{ "a map value that is no field of an item",
				"@use char class alpha.\n@api r :map, key=k, value=c.\n"
				"start => r c.\nr => p*.\np => k v.\nc => 'c'.\n" + kv,
				string(ps::messages::api_no_field),
				"target=r option=value" },
			{ "two items with the key and the value",
				"@use char class alpha.\n@api r :map, key=k, value=v.\n"
				"start => r.\nr => p* s*.\np => k v.\ns => k v.\n" + kv,
				string(ps::messages::api_not_unique), "target=r option=key" },
			{ "an optional map value",
				"@use char class alpha.\n@api r :map, key=k, value=v.\n"
				"start => r.\nr => p*.\np => k ['=' v].\n" + kv,
				string(ps::messages::api_bad_role),
				"target=r option=value" },
			{ "a map key with no text",
				"@api r :map, key=a, value=v.\nstart => r.\nr => p*.\n"
				"p => a v.\na => 'a'.\nv => 'v'.\n",
				string(ps::messages::api_bad_role), "target=r option=key" },
			{ "a map key whose body the shaping removes",
				"@use char class alpha.\n@trim kb.\n"
				"@api r :map, key=k, value=v.\nstart => r.\nr => p*.\n"
				"p => k v.\n" + kv, string(ps::messages::api_text_removed),
				"target=r option=key" },
			{ "an excluded rule that a view reads",
				"@api a.\nstart => a b.\na => 'a'.\nb => 'b'.\n",
				string(ps::messages::api_excluded_needed),
				"target=a rule=start" },
			{ "an unknown decode profile",
				"@use char class alpha.\n@api q :string, decode=c.\n"
				"start => q.\n" + str,
				string(ps::messages::api_unknown_profile),
				"target=q option=decode" },
		};
		for (const auto& r : rows) {
			const string row = r.id + "\n" + r.tgf;
			INFO(row);
			const string printed = refused("fa_api_parser", r.tgf);
			INFO(printed);
			CHECK(printed.find(r.message) != string::npos);
			CHECK(printed.find(r.attrs) != string::npos);
		}
	}

	TEST_CASE("an error of a directive @api names its place") {
		const auto o = gen_options("fa_place_parser");
		auto r = generate_parser_cpp_from_string<char>("fa_place.tgf",
			string("start => r.\n@api r :string.\nr => a b.\na => 'a'.\n"
			"b => 'b'.\n"), o);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== ps::messages::api_shape_mismatch);
		CHECK(r.report().error_attr(ps::label::line) == 2);
		CHECK(r.report().error_attr(ps::label::col).has_value());
		if (r.has_value()) for (const auto& f : r.value())
			filesystem::remove(f);
	}

	TEST_CASE("an error of an entry of the option api has no place") {
		options_repository repo;
		options_scope scope(repo);
		REQUIRE(repo.declare(grammar_option_set()).has_value());
		repo.set("describe-rules", true);
		nonterminals<char> nts;
		auto lg = tgf<char>::from_string(nts,
			string("start => r.\nr => a b.\na => 'a'.\nb => 'b'.\n"));
		REQUIRE(lg.has_value());
		grammar<char> g = std::move(lg).value();
		REQUIRE(g.bind_options().has_value());
		REQUIRE(repo.set("api", option_value(option_list{ "r: string" }))
			.has_value());
		auto r = generate_parser_cpp<char>("fa_noplace.tgf", g,
			gen_options("fa_noplace_parser"));
		g.unbind_options();
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== ps::messages::api_shape_mismatch);
		CHECK(text_attr(r.report(), ps::label::target) == "r");
		CHECK_FALSE(r.report().error_attr(ps::label::line).has_value());
		if (r.has_value()) for (const auto& f : r.value())
			filesystem::remove(f);
	}

	TEST_CASE("a map decodes each key once") {
		const auto [warnings, text] = generated("fa_keyed_parser",
			"@use char class alpha.\n"
			"@api r :map, key=k, value=v, duplicates=last.\n"
			"@api k :string, decode=json.\nstart => r.\nr => p*.\n"
			"p => k v.\nk => '\"' kb '\"'.\nkb => alpha*.\nv => 'v'.\n");
		// the private member keeps the decoded key beside each entry
		CHECK(text.find("private:\n\tstd::vector<std::pair<std::optional<"
			"std::string>, std::pair<k_view, v_view>>> keyed_() const;")
			!= string::npos);
		CHECK(text.find("key_of(x.first)") == string::npos);
		CHECK(text.find("\tfor (auto& x : keyed_())\n"
			"\t\tif (x.first == key) return x.second.second;")
			!= string::npos);
	}

	TEST_CASE("an excluded rule has no view, and a raw view no accessor") {
		const auto [warnings, text] = generated("fa_api_parser",
			"@trim w.\n@api w.\n@api p :raw.\nstart => w p.\n"
			"p => a b.\na => 'a'.\nb => 'b'.\nw => ' '*.\n");
		CHECK(text.find("struct w_view") == string::npos);
		CHECK(text.find("struct p_view {") != string::npos);
		CHECK(text.find("p_view::a()") == string::npos);
		CHECK(text.find("inline p_view start_view::p() const {")
			!= string::npos);
	}

	TEST_CASE("a grammar made in C++ code gives an error and no file") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> p;
		p(start, prods<char>(string("a")));
		grammar<char> g(nts, p, start, {});
		const auto o = gen_options("fa_cxx_parser");
		const string header = o.output_dir + "fa_cxx_parser.generated.h";
		const string ast = o.output_dir + "fa_cxx_parser_ast.generated.h";
		filesystem::remove(header);
		filesystem::remove(ast);
		auto r = generate_parser_cpp<char>("fa_cxx.tgf", g, o);
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== ps::messages::ast_need_rule_descriptions);
		CHECK_FALSE(filesystem::exists(header));
		CHECK_FALSE(filesystem::exists(ast));
	}

	TEST_CASE("the files come in their order") {
		for (bool builders : { false, true })
		for (bool header_only : { true, false }) {
			CAPTURE(builders);
			CAPTURE(header_only);
			options_repository repo;
			options_scope scope(repo);
			REQUIRE(repo.declare(grammar_option_set()).has_value());
			auto o = gen_options("fa_order_parser");
			o.builders = builders;
			o.header_only = header_only;
			auto r = generate_parser_cpp_from_string<char>("fa_order.tgf",
				string("start => a 'b'. a => 'a'."), o);
			REQUIRE(r.has_value());
			strings want{ o.output_dir + "fa_order_parser.generated.h" };
			if (builders) want.push_back(o.output_dir
				+ "fa_order_parser_builders.generated.h");
			want.push_back(o.output_dir + "fa_order_parser_ast.generated.h");
			if (!header_only) want.push_back(o.output_dir
				+ "fa_order_parser.generated.cpp");
			CHECK(r.value() == want);
			// the load option gets its old value back
			CHECK_FALSE(repo.get<bool>("describe-rules"));
			for (const auto& f : r.value()) filesystem::remove(f);
		}
	}

	TEST_CASE("a field with no bounds and a lost inline give a warning") {
		auto o = gen_options("fa_forms_parser");
		auto r = generate_parser_cpp_from_file<char>(
			string(FIXTURES_DIR) + "/ast_forms.tgf", o);
		REQUIRE(r.has_value());
		ostringstream printed;
		r.report().print(printed);
		CHECK(printed.str().find(string(
			ps::messages::ast_unrecoverable_field)) != string::npos);
		CHECK(printed.str().find("rule=twice name=val") != string::npos);
		for (const auto& f : r.value()) filesystem::remove(f);
		auto lost = generate_parser_cpp_from_string<char>("fa_lost.tgf",
			string("@inline a.\nstart => a.\na => 'x' a | 'y'.\n"),
			gen_options("fa_lost_parser"));
		REQUIRE(lost.has_value());
		ostringstream lost_printed;
		lost.report().print(lost_printed);
		CHECK(lost_printed.str().find(string(ps::messages::ast_lost_inline))
			!= string::npos);
		for (const auto& f : lost.value()) filesystem::remove(f);
	}

	// The shaping table: each shaping step at each place of a string or a
	// literal form, and the result that the runtime order gives.
	enum class want { text, lost, raw, count, unrecoverable, none, kind };
	struct shaping_row {
		string id, tgf;
		want w;
		strings present = {}, absent = {}, warns = {}, quiet = {};
	};
	const string cond(ps::messages::ast_conditional_path);

	// start > par > quoted > body > part, with text in body and in part
	string body_form(const string& dirs, const string& par = "quoted",
		const string& body = "(part '_')+",
		const string& part = "digit '-'")
	{
		return "@use char class digit.\n" + dirs + "start => par.\n"
			"par => " + par + ".\nquoted => '\"' body '\"'.\n"
			"body => " + body + ".\npart => " + part + ".\n";
	}
	// start > par > quoted > part, the repeat between the quotes
	string rep_form(const string& dirs, const string& par = "quoted",
		const string& rep = "(part '_')+",
		const string& part = "digit '-'")
	{
		return "@use char class digit.\n" + dirs + "start => par.\n"
			"par => " + par + ".\nquoted => '\"' " + rep + " '\"'.\n"
			"part => " + part + ".\n";
	}
	// start > par > num, where M is the mark * or ? of the literal form
	string lit_form(const string& dirs, const string& num = "'-'M digit+",
		const string& par = "num", const string& more = "")
	{
		return "@use char class digit.\n" + dirs + "start => par.\n"
			"par => " + par + ".\nnum => " + num + ".\n" + more;
	}
	// the terminals of the literal form in the inlined node h
	string lit_b(const string& dirs) {
		return lit_form("@inline h.\n" + dirs, "hM digit+", "num",
			"h => \"-+\".\n");
	}
	// the terminals of the literal form also in the inlined node k below h
	string lit_n(const string& dirs) {
		return lit_form("@inline h, k.\n" + dirs, "hM digit+", "num",
			"h => k '+'.\nk => \"-~\".\n");
	}

	void check_row(const shaping_row& r, const string& mark = "") {
		const string lit = mark == "?" ? "optional_0" : "repeat_0";
		auto fill = [](string s, const string& from, const string& to) {
			for (size_t i = 0; (i = s.find(from, i)) != string::npos;
				i += to.size()) s.replace(i, from.size(), to);
			return s;
		};
		const string tgf = fill(r.tgf, "M", mark);
		const auto gen = generated("fa_table_parser", tgf);
		const string& warnings = gen.first;
		const string& text = gen.second;
		const string row = r.id + " " + mark + "\n" + tgf + warnings;
		INFO(row);
		auto has = [](const string& s, const string& x) {
			return s.find(x) != string::npos;
		};
		const string lost(ps::messages::ast_lost_string_body);
		const string unrec(ps::messages::ast_unrecoverable_literal);
		const string acc = "num_view::" + lit + "()";
		switch (r.w) {
		case want::text:
			CHECK(has(text, "quoted_view::text()"));
			CHECK_FALSE(has(warnings, lost));
			break;
		case want::lost:
			CHECK(has(warnings, lost));
			CHECK(has(warnings, "rule=quoted name="));
			CHECK_FALSE(has(text, "quoted_view::text()"));
			break;
		case want::raw:
			CHECK_FALSE(has(text, "quoted_view::text()"));
			CHECK_FALSE(has(warnings, lost));
			break;
		case want::count:
			CHECK(has(text, acc));
			CHECK_FALSE(has(warnings, unrec));
			break;
		case want::unrecoverable:
			CHECK(has(warnings, unrec));
			CHECK(has(warnings, "rule=num name=" + lit));
			CHECK_FALSE(has(text, acc));
			break;
		case want::none:
			CHECK_FALSE(has(text, acc));
			CHECK_FALSE(has(warnings, unrec));
			break;
		case want::kind: break;
		}
		for (const auto& x : r.present) CHECK(has(text, fill(x, "LIT", lit)));
		for (const auto& x : r.absent)
			CHECK_FALSE(has(text, fill(x, "LIT", lit)));
		for (const auto& x : r.warns) CHECK(has(warnings, x));
		for (const auto& x : r.quiet) CHECK_FALSE(has(warnings, x));
	}

	// A string shape reads the elements of a rule by their places.
	TEST_CASE("a null in the sequence of a string keeps its text") {
		string tgf = body_form("@trim par.\n");
		const string from = "quoted => '\"' body '\"'.";
		const size_t at = tgf.find(from);
		REQUIRE(at != string::npos);
		tgf.replace(at, from.size(),
			"quoted => '\"' null body \"\" '\"'.");
		check_row({ "null in a string", tgf, want::text });
	}

	TEST_CASE("the shaping table: a string body") {
		const string some = "quoted | digit", alt = "(part | '_')+";
		const vector<shaping_row> rows{
			{ "P trim", body_form("@trim par.\n"), want::text },
			{ "S trim", body_form("@trim quoted.\n"), want::text },
			{ "B trim", body_form("@trim body.\n"), want::lost },
			{ "N trim", body_form("@trim part.\n"), want::lost },
			{ "P children", body_form("@trim children par.\n"), want::text },
			{ "S children", body_form("@trim children quoted.\n"),
				want::raw },
			{ "B children", body_form("@trim children body.\n"), want::lost },
			{ "N children", body_form("@trim children part.\n"), want::lost },
			{ "P children terminals",
				body_form("@trim children terminals par.\n"), want::text },
			{ "S children terminals",
				body_form("@trim children terminals quoted.\n"), want::raw },
			{ "B children terminals",
				body_form("@trim children terminals body.\n"), want::lost },
			{ "N children terminals",
				body_form("@trim children terminals part.\n"), want::lost },
			{ "all terminals", body_form("@trim all terminals.\n"),
				want::raw },
			{ "P all terminals except", body_form(
				"@trim all terminals except children of par.\n"), want::raw },
			{ "S all terminals except", body_form(
				"@trim all terminals except children of quoted.\n"),
				want::lost },
			{ "B all terminals except", body_form(
				"@trim all terminals except children of body.\n"),
				want::raw },
			{ "N all terminals except", body_form(
				"@trim all terminals except children of part.\n"),
				want::raw },
			{ "P inline", body_form("@inline par.\n"), want::text,
				{ "start_view::quoted()" } },
			{ "S inline", body_form("@inline quoted.\n"), want::text,
				{ "par_view::body()" } },
			{ "B inline", body_form("@inline body.\n"), want::text },
			{ "N inline", body_form("@inline part.\n"), want::text },
			{ "P path to S each", body_form("@inline par > quoted.\n"),
				want::text, { "par_view::text()" } },
			{ "P path to S some", body_form("@inline par > quoted.\n", some),
				want::text, {}, {}, { cond, "rule=start name=par" } },
			{ "P path to S never",
				body_form("@inline par > quoted > quoted.\n"), want::text },
			{ "P path to B each",
				body_form("@inline par > quoted > body.\n"), want::text,
				{ "par_view::text()" } },
			{ "P path to B some",
				body_form("@inline par > quoted > body.\n", some),
				want::text, {}, {}, { cond, "rule=start name=par" } },
			{ "P path to B never", body_form("@inline par > body.\n"),
				want::text },
			{ "P path to N each",
				body_form("@inline par > quoted > body > part.\n"),
				want::text, {}, { "par_view::text()" } },
			{ "P path to N some",
				body_form("@inline par > quoted > body > part.\n", some),
				want::text, {}, {}, { cond, "rule=start name=par" } },
			{ "P path to N never", body_form("@inline par > part.\n"),
				want::text },
			{ "S path to B each", body_form("@inline quoted > body.\n"),
				want::text },
			{ "S path to B never",
				body_form("@inline quoted > body > body.\n"), want::text },
			{ "S path to N each",
				body_form("@inline quoted > body > part.\n"), want::lost },
			{ "S path to N some", body_form(
				"@inline quoted > body > part.\n", "quoted", alt),
				want::text, {}, {}, { cond, "rule=par name=quoted" } },
			{ "S path to N never",
				body_form("@inline quoted > body > digit.\n"), want::text },
			{ "B path to N each", body_form("@inline body > part.\n"),
				want::lost },
			{ "B path to N some",
				body_form("@inline body > part.\n", "quoted", alt),
				want::lost },
			{ "B path to N never", body_form("@inline body > digit.\n"),
				want::text },
			{ "N path each", body_form("@inline part > digit.\n"),
				want::lost },
			{ "N path some", body_form("@inline part > digit.\n", "quoted",
				"(part '_')+", "digit '-' | '-' '-'"), want::lost },
			{ "N path never", body_form("@inline part > part.\n"),
				want::text },
			{ "S inline and path to N",
				body_form("@inline quoted, quoted > body > part.\n"),
				want::text, { "par_view::body()", "body_view::text()" } },
		};
		for (const auto& r : rows) check_row(r);
	}

	TEST_CASE("the shaping table: the repeat between the quotes") {
		const string some = "quoted | digit", alt = "(part | '_')+";
		const vector<shaping_row> rows{
			{ "P trim", rep_form("@trim par.\n"), want::text },
			{ "S trim", rep_form("@trim quoted.\n"), want::text },
			{ "N trim", rep_form("@trim part.\n"), want::lost },
			{ "P children", rep_form("@trim children par.\n"), want::text },
			{ "S children", rep_form("@trim children quoted.\n"), want::raw },
			{ "N children", rep_form("@trim children part.\n"), want::lost },
			{ "P children terminals",
				rep_form("@trim children terminals par.\n"), want::text },
			{ "S children terminals",
				rep_form("@trim children terminals quoted.\n"), want::raw },
			{ "N children terminals",
				rep_form("@trim children terminals part.\n"), want::lost },
			{ "all terminals", rep_form("@trim all terminals.\n"),
				want::raw },
			{ "P all terminals except", rep_form(
				"@trim all terminals except children of par.\n"), want::raw },
			{ "S all terminals except", rep_form(
				"@trim all terminals except children of quoted.\n"),
				want::lost },
			{ "N all terminals except", rep_form(
				"@trim all terminals except children of part.\n"),
				want::raw },
			{ "P inline", rep_form("@inline par.\n"), want::text,
				{ "start_view::quoted()" } },
			{ "S inline", rep_form("@inline quoted.\n"), want::text,
				{ "par_view::part()" } },
			{ "N inline", rep_form("@inline part.\n"), want::text },
			{ "P path to S each", rep_form("@inline par > quoted.\n"),
				want::text, { "par_view::text()" } },
			{ "P path to S some", rep_form("@inline par > quoted.\n", some),
				want::text, {}, {}, { cond, "rule=start name=par" } },
			{ "P path to S never",
				rep_form("@inline par > quoted > quoted.\n"), want::text },
			{ "P path to N each",
				rep_form("@inline par > quoted > part.\n"), want::text, {},
				{ "par_view::text()" } },
			{ "P path to N some",
				rep_form("@inline par > quoted > part.\n", some),
				want::text, {}, {}, { cond, "rule=start name=par" } },
			{ "P path to N never", rep_form("@inline par > part.\n"),
				want::text },
			{ "S path to N each", rep_form("@inline quoted > part.\n"),
				want::lost },
			{ "S path to N some",
				rep_form("@inline quoted > part.\n", "quoted", alt),
				want::text, {}, {}, { cond, "rule=par name=quoted" } },
			{ "S path to N never", rep_form("@inline quoted > digit.\n"),
				want::text },
			{ "N path each", rep_form("@inline part > digit.\n"),
				want::lost },
			{ "N path some", rep_form("@inline part > digit.\n", "quoted",
				"(part '_')+", "digit '-' | '-' '-'"), want::lost },
			{ "N path never", rep_form("@inline part > part.\n"),
				want::text },
		};
		for (const auto& r : rows) check_row(r);
	}

	TEST_CASE("the shaping table: a literal-only repeat and optional") {
		const vector<shaping_row> rows{
			{ "P trim", lit_form("@trim par.\n"), want::count },
			{ "S trim", lit_form("@trim num.\n"), want::count },
			{ "B trim", lit_b("@trim h.\n"), want::none },
			{ "N trim", lit_n("@trim k.\n"), want::unrecoverable },
			{ "P children", lit_form("@trim children par.\n"), want::count },
			{ "S children", lit_form("@trim children num.\n"),
				want::unrecoverable },
			{ "B children", lit_b("@trim children h.\n"),
				want::unrecoverable },
			{ "N children", lit_n("@trim children k.\n"),
				want::unrecoverable },
			{ "P children terminals",
				lit_form("@trim children terminals par.\n"), want::count },
			{ "S children terminals",
				lit_form("@trim children terminals num.\n"),
				want::unrecoverable },
			{ "B children terminals",
				lit_b("@trim children terminals h.\n"), want::unrecoverable },
			{ "N children terminals",
				lit_n("@trim children terminals k.\n"), want::unrecoverable },
			{ "all terminals", lit_form("@trim all terminals.\n"),
				want::unrecoverable },
			{ "P all terminals except", lit_form(
				"@trim all terminals except children of par.\n"),
				want::unrecoverable },
			{ "S all terminals except", lit_form(
				"@trim all terminals except children of num.\n"),
				want::count },
			{ "B all terminals except",
				lit_b("@trim all terminals except children of h.\n"),
				want::unrecoverable },
			{ "N all terminals except",
				lit_n("@trim all terminals except children of k.\n"),
				want::unrecoverable },
			{ "P inline", lit_form("@inline par.\n"), want::count,
				{ "start_view::num()" } },
			{ "S inline", lit_form("@inline num.\n"), want::count,
				{ "par_view::LIT()" } },
			{ "S inline and path past the form",
				lit_form("@inline num, num > digit.\n"), want::count,
				{ "par_view::LIT()", "support_::checked<num_view>(t, "
					"fa_table_parser_nonterminals::num)" } },
			{ "B inline", lit_b(""), want::count },
			{ "N inline", lit_n(""), want::count },
			{ "P path to S each", lit_form("@inline par > num.\n"),
				want::count, { "par_view::LIT()" } },
			{ "P path to S some", lit_form("@inline par > num.\n",
				"'-'M digit+", "num | digit"), want::count, {}, {},
				{ cond, "rule=start name=par" } },
			{ "P path to S never", lit_form("@inline par > num > num.\n"),
				want::count },
			{ "P path to B never", lit_b("@inline par > num > h.\n"),
				want::count },
			{ "P path to N never", lit_n("@inline par > num > h > k.\n"),
				want::count },
			{ "P path past the form each",
				lit_form("@inline par > num > digit.\n"), want::count, {},
				{ "par_view::LIT()" } },
			{ "P path past the form some",
				lit_form("@inline par > num > digit.\n", "'-'M digit+",
					"num | digit"), want::count, {}, {},
				{ cond, "rule=start name=par" } },
			{ "P path past the form never",
				lit_form("@inline par > digit.\n"), want::count },
			{ "S path to B never", lit_b("@inline num > h.\n"),
				want::count },
			{ "S path to N never", lit_n("@inline num > h > k.\n"),
				want::count },
			{ "S path past the form each",
				lit_form("@inline num > digit.\n"), want::unrecoverable },
			{ "S path past the form some", lit_form(
				"@inline num > digit.\n", "'-'M digit*"), want::count, {},
				{}, { cond, "rule=par name=num" } },
			{ "S path past the form never",
				lit_form("@inline num > num.\n"), want::count },
			{ "B path never", lit_b("@inline h > num.\n"), want::count },
			{ "B path to N never", lit_n("@inline h > k.\n"), want::count },
			{ "N path never", lit_n("@inline k > num.\n"), want::count },
		};
		for (const char* mark : { "*", "?" })
			for (const auto& r : rows) check_row(r, mark);
	}

	TEST_CASE("the shaping table: an inlined start rule") {
		// the node inline keeps the root, so a path at the start matches
		const string start = "support_::checked<start_view>(t, "
			"fa_table_parser_nonterminals::";
		const string top = "support_::checked<top_view>(t, "
			"fa_table_parser_nonterminals::";
		const vector<shaping_row> rows{
			{ "start inline and path each",
				"@inline start, start > a.\nstart => a.\na => \"aa\".\n",
				want::kind, { start + "a)" }, { start + "start)" } },
			{ "recursive start inline and path", "@inline start, start > a.\n"
				"start => a | 'x' start.\na => \"aa\".\n", want::kind,
				{ start + "a)" }, { start + "start)" } },
			{ "two inlines in each other below the start",
				"@inline p, q, start > a.\nstart => p.\np => a | 'x' q.\n"
				"q => a | 'y' p.\na => \"aa\".\n", want::kind,
				{ start + "a)" }, { start + "start)" } },
			{ "@start inline and path each", "@start top.\n"
				"@inline top, top > a.\ntop => a.\na => \"aa\".\n",
				want::kind, { top + "a)" }, { top + "top)" } },
			{ "a rule named start that is not the start", "@start top.\n"
				"@inline start, start > a.\ntop => start.\nstart => a.\n"
				"a => \"aa\".\n", want::kind, { start + "start)",
				"top_view::a()" }, { start + "a)" } },
		};
		for (const auto& r : rows) check_row(r);
	}

	TEST_CASE("the shaping table: alternatives and guards") {
		const string field = string(ps::messages::ast_unrecoverable_field);
		const string guard = string(ps::messages::ast_guard_layouts);
		const string ab = "a => 'a'.\nb => 'b'.\nc => 'c'.\n";
		const vector<shaping_row> rows{
			{ "alternatives with one kind twice",
				"start => a a | a b.\n" + ab, want::kind,
				{ "std::optional<std::tuple<a_view, a_view>> alt_0() const;",
				  "std::optional<std::tuple<a_view, b_view>> alt_1() const;",
				  "std::optional<b_view> b() const;" },
				{ " a() const;" }, {}, { field } },
			{ "alternatives with one and two fields",
				"start => a | 'x' b c.\n" + ab, want::kind,
				{ "std::optional<a_view> alt_0() const;",
				  "std::optional<std::tuple<b_view, c_view>> alt_1() const;",
				  "std::optional<a_view> a() const;" } },
			{ "an alternative with no field",
				"start => 'x' | a.\n" + ab, want::kind,
				{ "bool alt_0() const;",
				  "std::optional<a_view> alt_1() const;" } },
			{ "class fields in the alternatives",
				"@use char class digit.\nstart => digit digit | digit a.\n"
				+ ab, want::kind,
				{ "std::optional<std::tuple<std::string, std::string>> "
				  "alt_0() const;" } },
			{ "alternatives with the same kinds",
				"start => a b 'x' | a b 'y'.\n" + ab, want::kind,
				{ "a_view a() const;" }, { "alt_0" } },
			{ "an alternative with a repeat",
				"start => a+ | b.\n" + ab, want::kind, {}, { "alt_0" } },
			{ "a choice of rule nodes", "start => a | b.\n" + ab,
				want::kind, { "is_a()" }, { "alt_0" } },
			{ "an alternative with a trimmed part with text",
				"@trim c.\nstart => a c | b.\n" + ab, want::kind, {},
				{ "alt_0" } },
			{ "guarded alternatives that all alternatives cover",
				"@enable g1.\n@enable g2.\nstart => r.\nr[g1] => a.\n"
				"r[g2] => b c.\n" + ab, want::kind,
				{ "inline std::optional<a_view> r_view::a() const {",
				  "r_view::alt_0()" }, {}, {}, { guard } },
			{ "a guard set that gives a list",
				"@enable g1.\nstart => r.\nr => a*.\nr[g1] => b.\n" + ab,
				want::kind, {}, { "r_view::items()" }, { guard, "rule=r" } },
			{ "guarded alternatives with one layout",
				"@enable g1.\n@enable g2.\nstart => r.\nr[g1] => a b 'x'.\n"
				"r[g2] => a b 'y'.\n" + ab, want::kind,
				{ "inline a_view r_view::a() const {" }, {}, {}, { guard } },
			{ "an inlined rule with guarded alternatives",
				"@enable g1.\n@enable g2.\n@inline h.\nstart => r.\n"
				"r => h.\nh[g1] => a.\nh[g2] => b.\n"
				// one character would make h a class with no field
				"a => \"aa\".\nb => \"bb\".\n", want::kind,
				{ "inline std::optional<a_view> r_view::a() const {",
				  "inline bool h_view::is_a() const {" }, {}, {}, { guard } },
			{ "a guarded alternative beside alternatives with no guard",
				"@enable g1.\nstart => s.\ns => x | y.\ns[g1] => z.\n"
				"x => \"xx\".\ny => \"yy\".\nz => \"zz\".\n", want::kind,
				{ "s_view::is_x()", "s_view::is_y()", "s_view::is_z()" }, {},
				{}, { guard } },
			{ "the same rule beside a rule with another guard",
				"@enable g1.\n@enable g2.\nstart => s w.\ns => x | y.\n"
				"s[g1] => z.\nw[g2] => \"ww\".\nx => \"xx\".\n"
				"y => \"yy\".\nz => \"zz\".\n", want::kind,
				{ "s_view::is_x()", "s_view::is_y()", "s_view::is_z()" }, {},
				{}, { guard } },
			{ "a guard set that all alternatives give as fields",
				"@enable g1.\nstart => r.\nr => a | b.\nr[g1] => c d.\n"
				"a => \"aa\".\nb => \"bb\".\nc => \"cc\".\nd => \"dd\".\n",
				want::kind,
				{ "inline std::optional<a_view> r_view::a() const {",
				  "inline std::optional<b_view> r_view::b() const {",
				  "inline std::optional<c_view> r_view::c() const {",
				  "inline std::optional<d_view> r_view::d() const {",
				  "std::optional<a_view> r_view::alt_0() const {",
				  "std::optional<b_view> r_view::alt_1() const {",
				  "std::optional<std::tuple<c_view, d_view>> "
				  "r_view::alt_2() const {" }, {}, {}, { guard } },
			{ "a rule with no guard beside a guarded rule",
				"@enable g1.\nstart => r q.\nr[g1] => a.\nq => b c.\n"
				+ ab, want::kind, { "inline b_view q_view::b() const {" },
				{}, {}, { "rule=q" } },
		};
		for (const auto& r : rows) check_row(r);
	}

	using projection = shaping_projection<char, char>;
	using pkind = projection::kind;

	TEST_CASE("a loop count with no upper bound saturates") {
		// start => a a a a a a | a a a a a a start start start start, with
		// start inlined: the upper count grows by four times in each round
		projection::item six{ .k = pkind::seq };
		for (int i = 0; i != 6; ++i)
			six.sub.push_back({ .k = pkind::field, .id = 2 });
		projection::item branch = six;
		for (int i = 0; i != 4; ++i)
			branch.sub.push_back({ .k = pkind::lost, .id = 1, .loop = true });
		const projection::item top{ .k = pkind::alt, .sub = { six, branch } };
		const auto c = projection::count_loops(top, 1, 2);
		CHECK(c.lo == 6);
		CHECK(c.hi == projection::many);
	}

	TEST_CASE("two inlines in each other count one node") {
		// start => p, p => a | 'x' q, q => a | 'y' p, with p and q inlined
		const projection::item a{ .k = pkind::seq,
			.sub = { { .k = pkind::field, .id = 4 } } };
		projection::item q{ .k = pkind::alt, .inl = 3, .sub = { a,
			{ .k = pkind::seq, .sub = { { .k = pkind::term, .codes = { 'y' } },
				{ .k = pkind::lost, .id = 2, .loop = true } } } } };
		projection::item p{ .k = pkind::alt, .inl = 2, .sub = { a,
			{ .k = pkind::seq, .sub = { { .k = pkind::term,
				.codes = { 'x' } }, q } } } };
		const projection::item top{ .k = pkind::seq, .sub = { p } };
		const auto c = projection::count_loops(top, 1, 4);
		CHECK(c.lo == 1);
		CHECK(c.hi == 1);
	}
}
