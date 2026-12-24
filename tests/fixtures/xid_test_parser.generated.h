// This file is generated from a file xid.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
#ifndef __XID_TEST_PARSER_H__
#define __XID_TEST_PARSER_H__

#include "parser.h"
#include "recoders.h"

namespace xid_test_parser_data {

using char_type     = char;
using terminal_type = char32_t;

inline static constexpr size_t nt_bits = 4;

inline const std::vector<std::string>& symbol_names() {
	static const std::vector<std::string> v{
	"", "unicode_xid_start", "unicode_xid_continue", "start", "id", "__E_start_0", "__E_start_1", "__E_id_2", "__AMB__", 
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
	U'\0', U' ', 
};
	return v;
}

inline ::idni::char_class_fns<terminal_type>& char_classes() {
	static ::idni::char_class_fns<terminal_type> v =
	::idni::predefined_char_classes<char_type, terminal_type>({
		"unicode_xid_start",
		"unicode_xid_continue",
	}, nts());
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
	static ::idni::prods<char_type, terminal_type> v{ nts()(3) };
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
//G0:   __E_start_0(5)       => ' ' id(4).
	p(NT(5), (T(1)+NT(4)));
//G1:   __E_start_1(6)       => null.
	p(NT(6), (nul));
//G2:   __E_start_1(6)       => __E_start_1(6) __E_start_0(5).
	p(NT(6), (NT(6)+NT(5)));
//G3:   start(3)             => id(4) __E_start_1(6).
	p(NT(3), (NT(4)+NT(6)));
//G4:   __E_id_2(7)          => null.
	p(NT(7), (nul));
//G5:   __E_id_2(7)          => __E_id_2(7) unicode_xid_continue(2).
	p(NT(7), (NT(7)+NT(2)));
//G6:   id(4)                => unicode_xid_start(1) __E_id_2(7).
	p(NT(4), (NT(1)+NT(7)));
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

} // namespace xid_test_parser_data

struct xid_test_parser_nonterminals {
	enum nonterminal {
		nul, unicode_xid_start, unicode_xid_continue, start, id, __E_start_0, __E_start_1, __E_id_2, __AMB__, 
	};
};

#ifdef _MSC_VER
// the base parser puts its chart indexes on a cache line, so the padding is wanted
#	pragma warning(push)
#	pragma warning(disable : 4324)
#endif
struct xid_test_parser : public idni::parser<char, char32_t>, public xid_test_parser_nonterminals {
	static xid_test_parser& instance() {
		static xid_test_parser inst;
		return inst;
	}
	// each thread owns its grammar, because a parse writes into it
	static xid_test_parser& thread_instance() {
		[[maybe_unused]] thread_local const bool checked =
			(assert(::idni::thread_use_ok()), true);
		thread_local xid_test_parser inst(
			xid_test_parser_data::make_thread_grammar());
		return inst;
	}
	xid_test_parser() : idni::parser<char_type, terminal_type>(
		xid_test_parser_data::grammar(),
		xid_test_parser_data::make_parser_options()) {}
	explicit xid_test_parser(std::shared_ptr<
		::idni::grammar<char_type, terminal_type>> g)
		: idni::parser<char_type, terminal_type>(std::move(g),
		xid_test_parser_data::make_parser_options()) {}
	size_t id(const std::basic_string<char_type>& name) {
		return xid_test_parser_data::nts().get(name);
	}
	const std::basic_string<char_type>& name(size_t id) {
		return xid_test_parser_data::nts().get(id);
	}
	symbol_type literal(const nonterminal& nt) {
		return symbol_type(nt, &xid_test_parser_data::nts());
	}
};
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

#endif // __XID_TEST_PARSER_H__
