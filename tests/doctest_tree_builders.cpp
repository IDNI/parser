// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for the builders of tgf gen --builders: a built tree prints a text
// that parses to the same shaped tree.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "format/tgf/tgf.h"
#include "tgf/parser_gen.h"
#include "builders_expr_parser_builders.generated.h"
#include "builders_repeat_parser_builders.generated.h"
#include "builders_inline_parser_builders.generated.h"
#include "builders_names_parser_builders.generated.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <type_traits>

using namespace std;
using namespace idni;

namespace eb = builders_expr_parser_builders;
namespace rb = builders_repeat_parser_builders;
namespace ib = builders_inline_parser_builders;
namespace nb = builders_names_parser_builders;

namespace {

// A built node has no position in a text.
template <typename P>
tref zero_spans(tref t) {
	using tree = typename P::tree;
	using pnode = typename P::pnode;
	auto zero = [](tref n) {
		const auto& v = tree::get(n);
		trefs ch;
		for (tref c : v.children()) ch.push_back(c);
		return tree::get(pnode(v.value.first, { 0, 0 }), ch);
	};
	return post_order<pnode>(t).apply_unique(zero);
}

template <typename P>
string dump(tref t) {
	ostringstream os;
	if (t) P::tree::get(t).print(os);
	return os.str();
}

// The text of @p built parses to the shaped tree of @p built.
template <typename P>
void round_trip(tref built, tref (*shaped)(tref), const string& text) {
	REQUIRE(built);
	CHECK(P::tree::get(built).get_terminals() == text);
	auto& p = P::instance();
	auto r = p.parse(text.data(), text.size());
	REQUIRE(r.found);
	const tref parsed = zero_spans<P>(r.get_shaped_tree2());
	const tref expected = zero_spans<P>(shaped(built));
	CAPTURE(dump<P>(parsed));
	CAPTURE(dump<P>(expected));
	CHECK(parsed == expected);
}

template <typename P>
bool has_helper_node(tref t) {
	bool found = false;
	auto helper = [&found](tref n) {
		const auto& l = P::tree::get(n).value.first;
		if (l.nt() && l.to_std_string().rfind("__", 0) == 0) found = true;
		return true;
	};
	pre_order<typename P::pnode>(t).visit(helper);
	return found;
}

// The expression trees of the expr and the inline grammars. A namespace is
// no template argument, so a macro gives one struct for each namespace.
#define EXPRESSIONS(NAME, NS) \
struct NAME { \
	static tref number(char c) { return NS::make_number({ c }); } \
	static tref factor(char c) { return NS::make_factor(number(c)); } \
	static tref term(char c) { return NS::make_term(factor(c)); } \
	/* (1+2)*3 */ \
	static tref sum_times() { \
		tref sum = NS::make_expr(NS::make_add(NS::make_expr(term('1')), \
			term('2'))); \
		tref paren = NS::make_term(NS::make_factor( \
			NS::make_paren(sum))); \
		return NS::make_start(NS::make_expr(NS::make_term( \
			NS::make_mul(paren, factor('3'))))); \
	} \
	/* 1-2-3 */ \
	static tref differences() { \
		tref left = NS::make_expr(NS::make_sub( \
			NS::make_expr(term('1')), term('2'))); \
		return NS::make_start(NS::make_expr(NS::make_sub(left, \
			term('3')))); \
	} \
};
EXPRESSIONS(expr_trees, eb)
EXPRESSIONS(inline_trees, ib)
#undef EXPRESSIONS

string read_file(const string& path) {
	ifstream in(path);
	ostringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

parser_gen_options gen_options(const string& name, bool builders) {
	parser_gen_options o;
	o.output_dir = filesystem::temp_directory_path().string() + "/";
	o.name = name;
	o.builders = builders;
	return o;
}

} // namespace

TEST_SUITE("tree builders: round trips") {
	TEST_CASE("an expression grammar") {
		using P = builders_expr_parser;
		round_trip<P>(expr_trees::sum_times(), &eb::shaped, "(1+2)*3");
		round_trip<P>(expr_trees::differences(), &eb::shaped,
			"1-2-3");
		round_trip<P>(eb::make_start(eb::make_expr(eb::make_term(
			eb::make_factor(eb::make_number({ '4', '2' }))))),
			&eb::shaped, "42");
	}

	TEST_CASE("a grammar with an EBNF repeat and an optional") {
		using P = builders_repeat_parser;
		auto item = [](vector<char> ds) { return rb::make_item(ds); };
		round_trip<P>(rb::make_start(rb::make_list(nullopt)), &rb::shaped,
			"[]");
		round_trip<P>(rb::make_start(rb::make_list(make_tuple(item({ '1' }),
			vector<tref>{}))), &rb::shaped, "[1]");
		round_trip<P>(rb::make_start(rb::make_list(make_tuple(item({ '1' }),
			vector<tref>{ item({ '2', '2' }), item({ '3' }) }))),
			&rb::shaped, "[1,22,3]");
	}

	TEST_CASE("a built tree has no helper node") {
		tref list = rb::make_start(rb::make_list(make_tuple(
			rb::make_item({ '1' }), vector<tref>{ rb::make_item({ '2' }) })));
		REQUIRE(list);
		CHECK_FALSE(has_helper_node<builders_repeat_parser>(list));
		CHECK_FALSE(has_helper_node<builders_expr_parser>(
			expr_trees::sum_times()));
	}

	TEST_CASE("a grammar with @inline") {
		using P = builders_inline_parser;
		round_trip<P>(inline_trees::sum_times(), &ib::shaped, "(1+2)*3");
		round_trip<P>(inline_trees::differences(), &ib::shaped,
			"1-2-3");
	}

	TEST_CASE("a rule name that clashes with a name of the body") {
		static_assert(is_same_v<decltype(&nb::make_clash), tref (*)(tref)>);
		round_trip<builders_names_parser>(nb::make_start(nb::make_clash(
			nb::make_ch_())), &nb::shaped, "ax");
	}

	TEST_CASE("a parameter name that an index gives twice") {
		static_assert(is_same_v<decltype(&nb::make_triple),
			tref (*)(tref, tref, tref)>);
		round_trip<builders_names_parser>(nb::make_start(nb::make_triple(
			nb::make_a(), nb::make_a(), nb::make_a_0())), &nb::shaped,
			"aab");
	}

	TEST_CASE("a rule named with a C++ keyword") {
		static_assert(is_same_v<decltype(&nb::make_class_),
			tref (*)(tref)>);
		round_trip<builders_names_parser>(nb::make_start(nb::make_class_(
			nb::make_a())), &nb::shaped, "ca");
	}

	TEST_CASE("an optional with terminals only takes a bool") {
		static_assert(is_same_v<decltype(&nb::make_flag), tref (*)(bool)>);
		round_trip<builders_names_parser>(nb::make_start(nb::make_flag(
			false)), &nb::shaped, "f");
		round_trip<builders_names_parser>(nb::make_start(nb::make_flag(
			true)), &nb::shaped, "f!");
	}

	TEST_CASE("a repeat with terminals only takes a count") {
		static_assert(is_same_v<decltype(&nb::make_count),
			tref (*)(size_t)>);
		round_trip<builders_names_parser>(nb::make_start(nb::make_count(0)),
			&nb::shaped, "n");
		round_trip<builders_names_parser>(nb::make_start(nb::make_count(3)),
			&nb::shaped, "n---");
	}

#ifdef NDEBUG
	TEST_CASE("a wrong argument gives nullptr") {
		CHECK(eb::make_number({}) == nullptr);
		CHECK(eb::make_expr(expr_trees::factor('1')) == nullptr);
	}
#endif
}

TEST_SUITE("tree builders: the generator") {
	TEST_CASE("a grammar made in C++ code gives an error and no file") {
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps;
		ps(start, prods<char>(string("a")));
		grammar<char> g(nts, ps, start, {});
		const auto o = gen_options("tb_cxx_parser", true);
		const string header = o.output_dir + "tb_cxx_parser.generated.h";
		const string builders = o.output_dir
			+ "tb_cxx_parser_builders.generated.h";
		filesystem::remove(header);
		filesystem::remove(builders);
		auto r = generate_parser_cpp<char>("tb_cxx.tgf", g, o);
		CHECK_FALSE(r.has_value());
		CHECK(r.has_error());
		ostringstream printed;
		r.report().print(printed);
		CHECK(printed.str().find(string(parser_strings::messages
			::builders_need_rule_descriptions)) != string::npos);
		CHECK_FALSE(filesystem::exists(header));
		CHECK_FALSE(filesystem::exists(builders));
	}

	TEST_CASE("the option builders false writes no builder header") {
		const auto o = gen_options("tb_off_parser", false);
		const string builders = o.output_dir
			+ "tb_off_parser_builders.generated.h";
		filesystem::remove(builders);
		auto r = generate_parser_cpp_from_string<char>("tb_off.tgf",
			string("start => 'a'."), o);
		REQUIRE(r.has_value());
		CHECK(r.value().size() == 1);
		CHECK_FALSE(filesystem::exists(builders));
		filesystem::remove(r.value()[0]);
	}

	TEST_CASE("the option builders true names the builder header") {
		for (bool header_only : { true, false }) {
			CAPTURE(header_only);
			options_repository repo;
			options_scope scope(repo);
			REQUIRE(repo.declare(grammar_option_set()).has_value());
			auto o = gen_options("tb_on_parser", true);
			o.header_only = header_only;
			const string builders = o.output_dir
				+ "tb_on_parser_builders.generated.h";
			auto r = generate_parser_cpp_from_string<char>("tb_on.tgf",
				string("start => a 'b'. a => 'a'."), o);
			REQUIRE(r.has_value());
			CHECK(r.value().size() == (header_only ? 2u : 3u));
			CHECK(r.value()[1] == builders);
			const string text = read_file(builders);
			CHECK(text.find("inline tref make_start(tref a)")
				!= string::npos);
			CHECK(text.find("inline tref make_a()") != string::npos);
			// the load option gets its old value back
			CHECK_FALSE(repo.get<bool>("describe-rules"));
			for (const auto& f : r.value()) filesystem::remove(f);
		}
	}

	TEST_CASE("two overloads with the same parameters get the tag alt") {
		const auto o = gen_options("tb_alt_parser", true);
		auto r = generate_parser_cpp_from_string<char>("tb_alt.tgf",
			string("start => op.\nop => '+' | '-' | a 'x' | a 'y' | a.\n"
				"a => 'a' 'a'.\n"), o);
		REQUIRE(r.has_value());
		const string text = read_file(r.value()[1]);
		for (const string sig : { "make_op(alt<0>)", "make_op(alt<1>)",
			"make_op(alt<2>, tref a)", "make_op(alt<3>, tref a)",
			"make_op(alt<4>, tref child)" })
		{
			CAPTURE(sig);
			CHECK(text.find("inline tref " + sig + " {") != string::npos);
		}
		for (const auto& f : r.value()) filesystem::remove(f);
	}

	TEST_CASE("each parameter name differs from each other name") {
		auto o = gen_options("tb_names_parser", true);
		o.ns = "ch_::tref";
		auto r = generate_parser_cpp_from_string<char>("tb_names.tgf",
			string("start => ch_ 'x' | a a a_0 'y' | class 'z' | p0 '-'*.\n"
				"ch_ => 'a'.\na => 'a'.\na_0 => 'b'.\nclass => 'c'.\n"
				"p0 => 'p' 'p'.\n"), o);
		REQUIRE(r.has_value());
		const string text = read_file(r.value()[1]);
		for (const string sig : { "make_start(alt<0>, tref ch__0)",
			"make_start(tref a_0, tref a_1, tref a_0_0)",
			"make_start(alt<2>, tref class_)",
			"make_start(tref p0, std::size_t p1)" })
		{
			CAPTURE(sig);
			CHECK(text.find("inline tref " + sig + " {") != string::npos);
		}
		CHECK(text.find("for (std::size_t x0 = 0; x0 != p1; ++x0)")
			!= string::npos);
		for (const auto& f : r.value()) filesystem::remove(f);
	}

	TEST_CASE("a skipped form gives a warning and no function") {
		const auto o = gen_options("tb_skip_parser", true);
		auto r = generate_parser_cpp_from_string<char>("tb_skip.tgf",
			string("@dynamic dyn defaults x.\n"
				"start => a | b & c | g | dyn.\n"
				"g => (a | 'x') 'y'.\n"
				"a => 'a'.\nb => 'a'.\nc => 'a'.\n"), o);
		REQUIRE(r.has_value());
		ostringstream printed;
		r.report().print(printed);
		const string report = printed.str();
		using m = parser_strings::messages;
		for (auto msg : { m::builders_skip_alternative,
			m::builders_need_label, m::builders_skip_dynamic })
		{
			CAPTURE(msg);
			CHECK(report.find(string(msg)) != string::npos);
		}
		const string text = read_file(r.value()[1]);
		CHECK(text.find("make_start(tref child)") != string::npos);
		CHECK(text.find("make_g(") == string::npos);
		CHECK(text.find("make_dyn(") == string::npos);
		for (const auto& f : r.value()) filesystem::remove(f);
	}
}
