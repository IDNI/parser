// This file is generated from a file examples/csv_parser10/csv.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
#ifndef __CSV_PARSER_H__
#define __CSV_PARSER_H__

#include "parser.h"
#include "recoders.h"

namespace csv_parser_data {

using char_type     = char;
using terminal_type = char32_t;

inline static constexpr size_t nt_bits = 5;

inline const std::vector<std::string>& symbol_names() {
	static const std::vector<std::string> v{
	"", "digit", "printable", "integer", "__E_integer_0", "__E_integer_1", "quote", "esc", "escaping", "unescaped", 
	"escaped", "strchar", "str", "__E_str_2", "nullvalue", "val", "eol", "__E_eol_3", "row", "__E_row_4", 
	"__E_row_5", "rows", "__E_rows_6", "__E_rows_7", "start", "__N_0", "__AMB__", 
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
	U'\0', U'-', U'"', U'\\', U'\r', U'\n', U',', 
};
	return v;
}

inline ::idni::char_class_fns<terminal_type>& char_classes() {
	static ::idni::char_class_fns<terminal_type> v =
	::idni::predefined_char_classes<char_type, terminal_type>({
		"digit",
	}, {
		{ "unicode_printable", "printable" },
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
	static ::idni::prods<char_type, terminal_type> v{ nts()(24) };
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
//G0:   __E_integer_0(4)     => '-'.
	p(NT(4), (T(1)));
//G1:   __E_integer_0(4)     => null.
	p(NT(4), (nul));
//G2:   __E_integer_1(5)     => digit(1).
	p(NT(5), (NT(1)));
//G3:   __E_integer_1(5)     => __E_integer_1(5) digit(1).
	p(NT(5), (NT(5)+NT(1)));
//G4:   integer(3)           => __E_integer_0(4) __E_integer_1(5).
	p(NT(3), (NT(4)+NT(5)));
//G5:   quote(6)             => '"'.
	p(NT(6), (T(2)));
//G6:   esc(7)               => '\\'.
	p(NT(7), (T(3)));
//G7:   escaping(8)          => quote(6).
	p(NT(8), (NT(6)));
//G8:   escaping(8)          => esc(7).
	p(NT(8), (NT(7)));
//G9:   __N_0(25)            => escaping(8).
	p(NT(25), (NT(8)));
//G10:  unescaped(9)         => printable(2) & ~( __N_0(25) ).	 # conjunctive
	p(NT(9), (NT(2)) & ~(NT(25)));
//G11:  escaped(10)          => esc(7) escaping(8).
	p(NT(10), (NT(7)+NT(8)));
//G12:  strchar(11)          => unescaped(9).
	p(NT(11), (NT(9)));
//G13:  strchar(11)          => escaped(10).
	p(NT(11), (NT(10)));
//G14:  __E_str_2(13)        => null.
	p(NT(13), (nul));
//G15:  __E_str_2(13)        => __E_str_2(13) strchar(11).
	p(NT(13), (NT(13)+NT(11)));
//G16:  str(12)              => quote(6) __E_str_2(13) quote(6).
	p(NT(12), (NT(6)+NT(13)+NT(6)));
//G17:  nullvalue(14)        => null.
	p(NT(14), (nul));
//G18:  val(15)              => integer(3).
	p(NT(15), (NT(3)));
//G19:  val(15)              => str(12).
	p(NT(15), (NT(12)));
//G20:  val(15)              => nullvalue(14).
	p(NT(15), (NT(14)));
//G21:  __E_eol_3(17)        => '\r'.
	p(NT(17), (T(4)));
//G22:  __E_eol_3(17)        => null.
	p(NT(17), (nul));
//G23:  eol(16)              => __E_eol_3(17) '\n'.
	p(NT(16), (NT(17)+T(5)));
//G24:  __E_row_4(19)        => ',' val(15).
	p(NT(19), (T(6)+NT(15)));
//G25:  __E_row_5(20)        => null.
	p(NT(20), (nul));
//G26:  __E_row_5(20)        => __E_row_5(20) __E_row_4(19).
	p(NT(20), (NT(20)+NT(19)));
//G27:  row(18)              => val(15) __E_row_5(20).
	p(NT(18), (NT(15)+NT(20)));
//G28:  __E_rows_6(22)       => eol(16) row(18).
	p(NT(22), (NT(16)+NT(18)));
//G29:  __E_rows_7(23)       => null.
	p(NT(23), (nul));
//G30:  __E_rows_7(23)       => __E_rows_7(23) __E_rows_6(22).
	p(NT(23), (NT(23)+NT(22)));
//G31:  rows(21)             => row(18) __E_rows_7(23).
	p(NT(21), (NT(18)+NT(23)));
//G32:  start(24)            => rows(21).
	p(NT(24), (NT(21)));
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

} // namespace csv_parser_data

struct csv_parser_nonterminals {
	enum nonterminal {
		nul, digit, printable, integer, __E_integer_0, __E_integer_1, quote, esc, escaping, unescaped, 
		escaped, strchar, str, __E_str_2, nullvalue, val, eol, __E_eol_3, row, __E_row_4, 
		__E_row_5, rows, __E_rows_6, __E_rows_7, start, __N_0, __AMB__, 
	};
};

#ifdef _MSC_VER
// the base parser puts its chart indexes on a cache line, so the padding is wanted
#	pragma warning(push)
#	pragma warning(disable : 4324)
#endif
struct csv_parser : public idni::parser<char, char32_t>, public csv_parser_nonterminals {
	static csv_parser& instance() {
		static csv_parser inst;
		return inst;
	}
	// each thread owns its grammar, because a parse writes into it
	static csv_parser& thread_instance() {
		[[maybe_unused]] thread_local const bool checked =
			(assert(::idni::thread_use_ok()), true);
		thread_local csv_parser inst(
			csv_parser_data::make_thread_grammar());
		return inst;
	}
	csv_parser() : idni::parser<char_type, terminal_type>(
		csv_parser_data::grammar(),
		csv_parser_data::make_parser_options()) {}
	explicit csv_parser(std::shared_ptr<
		::idni::grammar<char_type, terminal_type>> g)
		: idni::parser<char_type, terminal_type>(std::move(g),
		csv_parser_data::make_parser_options()) {}
	size_t id(const std::basic_string<char_type>& name) {
		return csv_parser_data::nts().get(name);
	}
	const std::basic_string<char_type>& name(size_t id) {
		return csv_parser_data::nts().get(id);
	}
	symbol_type literal(const nonterminal& nt) {
		return symbol_type(nt, &csv_parser_data::nts());
	}
};
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

#endif // __CSV_PARSER_H__
