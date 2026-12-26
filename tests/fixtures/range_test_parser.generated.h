// This file is generated from a file range_test.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
#ifndef __RANGE_TEST_PARSER_H__
#define __RANGE_TEST_PARSER_H__

#include "parser.h"
#include "recoders.h"

namespace range_test_parser_data {

using char_type     = char;
using terminal_type = char32_t;

inline static constexpr size_t nt_bits = 3;

inline const std::vector<std::string>& symbol_names() {
	static const std::vector<std::string> v{
	"", "low", "__E_range_00E0_00E5", "high", "wrap", "start", "__AMB__", 
};
	return v;
}

inline ::idni::nonterminals<char_type, terminal_type>& nts() {
	static ::idni::nonterminals<char_type, terminal_type> v{
		symbol_names() };
	return v;
}

inline std::vector<terminal_type>& terminals() {
	static std::vector<terminal_type> v{
	U'\0', U'\x119', 
};
	return v;
}

inline ::idni::char_class_fns<terminal_type>& char_classes() {
	static ::idni::char_class_fns<terminal_type> v = [] {
	auto cc = ::idni::predefined_char_classes<char_type,
		terminal_type>({
	}, nts());
	cc.range(1, static_cast<terminal_type>(0x0), static_cast<terminal_type>(0x41));
	cc.range(2, static_cast<terminal_type>(0xe0), static_cast<terminal_type>(0xe5));
	cc.range(3, static_cast<terminal_type>(0x1f600), static_cast<terminal_type>(0x10ffff));
	return cc;
	}();
	return v;
}

// cl leaves the guard of a static in progress when its aggregate init throws
#if defined(_MSC_VER) && !defined(__clang__)
__declspec(noinline)
#endif
inline ::idni::grammar<char_type, terminal_type>::options
	make_grammar_options()
{
	return {
	.transform_negation = false,
	.auto_disambiguate = true,
	.shaping = {
		.trim_terminals = false,
		.inline_char_classes = false
	}
};
}

inline ::idni::grammar<char_type, terminal_type>::options&
	grammar_options()
{
	static ::idni::grammar<char_type, terminal_type>::options v =
		make_grammar_options();
	return v;
}

inline auto make_parser_options() {
	auto o = ::idni::default_parser_options<char_type, terminal_type>();
	o.codec.decode = idni::utf8_to_u32_conv;
	o.codec.encode = idni::u32_to_utf8_conv;
	return o;
}

inline ::idni::prods<char_type, terminal_type>& start_symbol() {
	static ::idni::prods<char_type, terminal_type> v{ nts()(5) };
	return v;
}

inline idni::prods<char_type, terminal_type>& productions() {
	static idni::prods<char_type, terminal_type> p = [] {
	idni::prods<char_type, terminal_type>
		p, nul(idni::lit<char_type, terminal_type>{});
	const auto& ts = terminals();
	auto& ns = nts();
	#define  T(x) (idni::prods<char_type, terminal_type>{ ts[x] })
	#define NT(x) (idni::prods<char_type, terminal_type>{ ns(x) })
//G0:   start(5)             => '\u0119' __E_range_00E0_00E5(2).
	p(NT(5), (T(1)+NT(2)));
//G1:   start(5)             => low(1).
	p(NT(5), (NT(1)));
//G2:   start(5)             => __E_range_00E0_00E5(2).
	p(NT(5), (NT(2)));
//G3:   start(5)             => wrap(4).
	p(NT(5), (NT(4)));
//G4:   wrap(4)              => high(3).
	p(NT(4), (NT(3)));
	#undef T
	#undef NT
	return p;
	}();
	return p;
}

inline ::idni::grammar<char_type, terminal_type>& grammar() {
	static ::idni::grammar<char_type, terminal_type> v(nts(),
		productions(), start_symbol(), char_classes(),
		grammar_options());
	return v;
}

inline std::shared_ptr<::idni::grammar<char_type, terminal_type>>
	make_grammar()
{
	return std::make_shared<::idni::grammar<char_type,
		terminal_type>>(nts(), productions(), start_symbol(),
		char_classes(), grammar_options());
}

inline std::shared_ptr<::idni::grammar<char_type, terminal_type>>
	make_thread_grammar()
{
	static const std::shared_ptr<const ::idni::grammar<char_type,
		terminal_type>> prototype = [] {
		auto g = make_grammar();
		if (g->opt().regular_scan) (void)g->regular();
		return g;
	}();
	auto g = make_grammar();
	g->adopt_regular(*prototype);
	return g;
}

} // namespace range_test_parser_data

struct range_test_parser_nonterminals {
	enum nonterminal {
		nul, low, __E_range_00E0_00E5, high, wrap, start, __AMB__, 
	};
};

#ifdef _MSC_VER
// the base parser puts its chart indexes on a cache line, so the padding is wanted
#	pragma warning(push)
#	pragma warning(disable : 4324)
#endif
struct range_test_parser : public idni::parser<char, char32_t>, public range_test_parser_nonterminals {
	static range_test_parser& instance() {
		static range_test_parser inst;
		return inst;
	}
	// each thread owns its grammar, because a parse writes into it
	static range_test_parser& thread_instance() {
		[[maybe_unused]] thread_local const bool checked =
			(assert(::idni::thread_use_ok()), true);
		thread_local range_test_parser inst(
			range_test_parser_data::make_thread_grammar());
		return inst;
	}
	range_test_parser() : idni::parser<char_type, terminal_type>(
		range_test_parser_data::grammar(),
		range_test_parser_data::make_parser_options()) {}
	explicit range_test_parser(std::shared_ptr<
		::idni::grammar<char_type, terminal_type>> g)
		: idni::parser<char_type, terminal_type>(std::move(g),
		range_test_parser_data::make_parser_options()) {}
	size_t id(const std::basic_string<char_type>& name) {
		return range_test_parser_data::nts().get(name);
	}
	const std::basic_string<char_type>& name(size_t id) {
		return range_test_parser_data::nts().get(id);
	}
	symbol_type literal(const nonterminal& nt) {
		return symbol_type(nt, &range_test_parser_data::nts());
	}
};
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

#endif // __RANGE_TEST_PARSER_H__
