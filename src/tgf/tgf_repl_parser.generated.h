// This file is generated from a file src/tgf/tgf_repl.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
#ifndef __TGF_REPL_PARSER_H__
#define __TGF_REPL_PARSER_H__

#include "parser.h"
#include "recoders.h"

namespace tgf_repl_parser_data {

using char_type     = char;
using terminal_type = char32_t;

inline static constexpr size_t nt_bits = 7;

inline const std::vector<std::string>& symbol_names() {
	static const std::vector<std::string> v{
	"", "eof", "alnum", "alpha", "space", "printable", "xdigit", "start", "_", "__E_start_0", 
	"statement", "__E___E_start_0_1", "__E___E_start_0_2", "grammar_cmd", "igrammar_cmd", "unreachable_cmd", "reload_cmd", "load_cmd", "start_cmd", "help_cmd", 
	"version_cmd", "license_cmd", "quit_cmd", "clear_cmd", "get_cmd", "set_cmd", "toggle_cmd", "enable_cmd", "disable_cmd", "add_cmd", 
	"del_cmd", "parse_file_cmd", "parse_cmd", "parse_sym", "__E_parse_cmd_3", "__", "parse_input", "parse_file_sym", "__E_parse_file_cmd_4", "filename", 
	"grammar_sym", "__E_grammar_cmd_5", "igrammar_sym", "__E_igrammar_cmd_6", "__E_igrammar_cmd_7", "symbol", "start_sym", "__E_start_cmd_8", "__E_start_cmd_9", "unreachable_sym", 
	"__E_unreachable_cmd_10", "__E_unreachable_cmd_11", "reload_sym", "__E_reload_cmd_12", "load_sym", "__E_load_cmd_13", "help_sym", "__E_help_cmd_14", "__E_help_cmd_15", "help_arg", 
	"version_sym", "__E_version_cmd_16", "license_sym", "__E_license_cmd_17", "quit_sym", "__E_quit_cmd_18", "clear_sym", "__E_clear_cmd_19", "get_sym", "__E_get_cmd_20", 
	"option_name", "set_sym", "__E_set_cmd_21", "__E_set_cmd_22", "option_value", "add_sym", "del_sym", "__E_del_cmd_23", "toggle_sym", "__E_toggle_cmd_24", 
	"enable_sym", "__E_enable_cmd_25", "disable_sym", "__E_disable_cmd_26", "quoted_string", "__L_parse_input_27", "parse_input_char_seq", "__E_parse_input_28", "__E_parse_input_29", "__E_option_name_30", 
	"__E_option_name_31", "__E_option_name_32", "option_word", "__E_option_value_33", "__E_option_value_34", "__E_option_word_35", "option_char", "__E_option_word_36", "__E_option_char_37", "__E_symbol_38", 
	"__E_symbol_39", "__E_symbol_40", "quoted_string_char", "__E_quoted_string_41", "unescaped_s", "escaped_s", "__E_unescaped_s_42", "__E_unescaped_s_43", "__E_escaped_s_44", "escape_char", 
	"esc_hex", "esc_u4", "esc_U8", "__E_esc_hex_45", "__E_esc_hex_46", "__E___47", "__E____48", "comment", "__E_comment_49", "__E_comment_50", 
	"__E_comment_51", "__N_0", "__N_1", "__AMB__", 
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
	U'\0', U'.', U'p', U'a', U'r', U's', U'e', U'f', U' ', 
	U'i', U'l', U'_', U'g', U'm', U'n', U't', U'-', U'u', U'c', 
	U'h', U'b', U'o', U'd', U'v', U'L', U'q', U'x', U'=', U'"', 
	U'\t', U'#', U'\\', U'/', U'X', U'U', U'\r', U'\n', 
};
	return v;
}

inline ::idni::char_class_fns<terminal_type>& char_classes() {
	static ::idni::char_class_fns<terminal_type> v =
	::idni::predefined_char_classes<char_type, terminal_type>({
		"eof",
		"alnum",
		"alpha",
		"space",
		"xdigit",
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
		.to_trim = {
			8, 35
		},
		.trim_terminals = true,
		.dont_trim_terminals_of = {
			45, 70, 84, 86, 96, 104, 105, 109, 110, 111,
			112
		},
		.inline_char_classes = true
	},
	.highlights = {
		{ "keyword", { "*_cmd", "*_sym", "statement", "option_name", "help_arg" } },
		{ "string", { "quoted_string", "unescaped_s", "escaped_s", "filename" } }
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
	static ::idni::prods<char_type, terminal_type> v{ nts()(7) };
	return v;
}

#ifdef TAU_PARSER_BUILD_HEADER_ONLY
inline idni::prods<char_type, terminal_type>& productions() {
	static idni::prods<char_type, terminal_type> p = [] {
	idni::prods<char_type, terminal_type>
		p, nul(idni::lit<char_type, terminal_type>{});
	const auto& ts = terminals();
	auto& ns = nts();
	#define  T(x) (idni::prods<char_type, terminal_type>{ ts[x] })
	#define NT(x) (idni::prods<char_type, terminal_type>{ ns(x) })
//G0:   __E___E_start_0_1(11) => _(8) '.' _(8) statement(10).
	p(NT(11), (NT(8)+T(1)+NT(8)+NT(10)));
//G1:   __E___E_start_0_2(12) => null.
	p(NT(12), (nul));
//G2:   __E___E_start_0_2(12) => __E___E_start_0_2(12) __E___E_start_0_1(11).
	p(NT(12), (NT(12)+NT(11)));
//G3:   __E_start_0(9)       => statement(10) __E___E_start_0_2(12) _(8).
	p(NT(9), (NT(10)+NT(12)+NT(8)));
//G4:   __E_start_0(9)       => null.
	p(NT(9), (nul));
//G5:   start(7)             => _(8) __E_start_0(9).
	p(NT(7), (NT(8)+NT(9)));
//G6:   statement(10)        => grammar_cmd(13).
	p(NT(10), (NT(13)));
//G7:   statement(10)        => igrammar_cmd(14).
	p(NT(10), (NT(14)));
//G8:   statement(10)        => unreachable_cmd(15).
	p(NT(10), (NT(15)));
//G9:   statement(10)        => reload_cmd(16).
	p(NT(10), (NT(16)));
//G10:  statement(10)        => load_cmd(17).
	p(NT(10), (NT(17)));
//G11:  statement(10)        => start_cmd(18).
	p(NT(10), (NT(18)));
//G12:  statement(10)        => help_cmd(19).
	p(NT(10), (NT(19)));
//G13:  statement(10)        => version_cmd(20).
	p(NT(10), (NT(20)));
//G14:  statement(10)        => license_cmd(21).
	p(NT(10), (NT(21)));
//G15:  statement(10)        => quit_cmd(22).
	p(NT(10), (NT(22)));
//G16:  statement(10)        => clear_cmd(23).
	p(NT(10), (NT(23)));
//G17:  statement(10)        => get_cmd(24).
	p(NT(10), (NT(24)));
//G18:  statement(10)        => set_cmd(25).
	p(NT(10), (NT(25)));
//G19:  statement(10)        => toggle_cmd(26).
	p(NT(10), (NT(26)));
//G20:  statement(10)        => enable_cmd(27).
	p(NT(10), (NT(27)));
//G21:  statement(10)        => disable_cmd(28).
	p(NT(10), (NT(28)));
//G22:  statement(10)        => add_cmd(29).
	p(NT(10), (NT(29)));
//G23:  statement(10)        => del_cmd(30).
	p(NT(10), (NT(30)));
//G24:  statement(10)        => parse_file_cmd(31).
	p(NT(10), (NT(31)));
//G25:  statement(10)        => parse_cmd(32).
	p(NT(10), (NT(32)));
//G26:  __E_parse_cmd_3(34)  => 'p'.
	p(NT(34), (T(2)));
//G27:  __E_parse_cmd_3(34)  => 'p' 'a' 'r' 's' 'e'.
	p(NT(34), (T(2)+T(3)+T(4)+T(5)+T(6)));
//G28:  parse_sym(33)        => __E_parse_cmd_3(34).
	p(NT(33), (NT(34)));
//G29:  parse_cmd(32)        => parse_sym(33) __(35) parse_input(36).
	p(NT(32), (NT(33)+NT(35)+NT(36)));
//G30:  __E_parse_file_cmd_4(38) => 'f'.
	p(NT(38), (T(7)));
//G31:  __E_parse_file_cmd_4(38) => 'p' 'f'.
	p(NT(38), (T(2)+T(7)));
//G32:  __E_parse_file_cmd_4(38) => 'p' 'a' 'r' 's' 'e' ' ' 'f' 'i' 'l' 'e'.
	p(NT(38), (T(2)+T(3)+T(4)+T(5)+T(6)+T(8)+T(7)+T(9)+T(10)+T(6)));
//G33:  __E_parse_file_cmd_4(38) => 'p' 'a' 'r' 's' 'e' '_' 'f' 'i' 'l' 'e'.
	p(NT(38), (T(2)+T(3)+T(4)+T(5)+T(6)+T(11)+T(7)+T(9)+T(10)+T(6)));
//G34:  parse_file_sym(37)   => __E_parse_file_cmd_4(38).
	p(NT(37), (NT(38)));
//G35:  parse_file_cmd(31)   => parse_file_sym(37) __(35) filename(39).
	p(NT(31), (NT(37)+NT(35)+NT(39)));
//G36:  __E_grammar_cmd_5(41) => 'g'.
	p(NT(41), (T(12)));
//G37:  __E_grammar_cmd_5(41) => 'g' 'r' 'a' 'm' 'm' 'a' 'r'.
	p(NT(41), (T(12)+T(4)+T(3)+T(13)+T(13)+T(3)+T(4)));
//G38:  grammar_sym(40)      => __E_grammar_cmd_5(41).
	p(NT(40), (NT(41)));
//G39:  grammar_cmd(13)      => grammar_sym(40).
	p(NT(13), (NT(40)));
//G40:  __E_igrammar_cmd_6(43) => 'i'.
	p(NT(43), (T(9)));
//G41:  __E_igrammar_cmd_6(43) => 'i' 'g'.
	p(NT(43), (T(9)+T(12)));
//G42:  __E_igrammar_cmd_6(43) => 'i' 'n' 't' 'e' 'r' 'n' 'a' 'l' '-' 'g' 'r' 'a' 'm' 'm' 'a' 'r'.
	p(NT(43), (T(9)+T(14)+T(15)+T(6)+T(4)+T(14)+T(3)+T(10)+T(16)+T(12)+T(4)+T(3)+T(13)+T(13)+T(3)+T(4)));
//G43:  __E_igrammar_cmd_6(43) => 'i' 'g' 'r' 'a' 'm' 'm' 'a' 'r'.
	p(NT(43), (T(9)+T(12)+T(4)+T(3)+T(13)+T(13)+T(3)+T(4)));
//G44:  igrammar_sym(42)     => __E_igrammar_cmd_6(43).
	p(NT(42), (NT(43)));
//G45:  __E_igrammar_cmd_7(44) => __(35) symbol(45).
	p(NT(44), (NT(35)+NT(45)));
//G46:  __E_igrammar_cmd_7(44) => null.
	p(NT(44), (nul));
//G47:  igrammar_cmd(14)     => igrammar_sym(42) __E_igrammar_cmd_7(44).
	p(NT(14), (NT(42)+NT(44)));
//G48:  __E_start_cmd_8(47)  => 's'.
	p(NT(47), (T(5)));
//G49:  __E_start_cmd_8(47)  => 's' 't' 'a' 'r' 't'.
	p(NT(47), (T(5)+T(15)+T(3)+T(4)+T(15)));
//G50:  start_sym(46)        => __E_start_cmd_8(47).
	p(NT(46), (NT(47)));
//G51:  __E_start_cmd_9(48)  => __(35) symbol(45).
	p(NT(48), (NT(35)+NT(45)));
//G52:  __E_start_cmd_9(48)  => null.
	p(NT(48), (nul));
//G53:  start_cmd(18)        => start_sym(46) __E_start_cmd_9(48).
	p(NT(18), (NT(46)+NT(48)));
//G54:  __E_unreachable_cmd_10(50) => 'u'.
	p(NT(50), (T(17)));
//G55:  __E_unreachable_cmd_10(50) => 'u' 'n' 'r' 'e' 'a' 'c' 'h' 'a' 'b' 'l' 'e'.
	p(NT(50), (T(17)+T(14)+T(4)+T(6)+T(3)+T(18)+T(19)+T(3)+T(20)+T(10)+T(6)));
//G56:  unreachable_sym(49)  => __E_unreachable_cmd_10(50).
	p(NT(49), (NT(50)));
//G57:  __E_unreachable_cmd_11(51) => __(35) symbol(45).
	p(NT(51), (NT(35)+NT(45)));
//G58:  __E_unreachable_cmd_11(51) => null.
	p(NT(51), (nul));
//G59:  unreachable_cmd(15)  => unreachable_sym(49) __E_unreachable_cmd_11(51).
	p(NT(15), (NT(49)+NT(51)));
//G60:  __E_reload_cmd_12(53) => 'r'.
	p(NT(53), (T(4)));
//G61:  __E_reload_cmd_12(53) => 'r' 'e' 'l' 'o' 'a' 'd'.
	p(NT(53), (T(4)+T(6)+T(10)+T(21)+T(3)+T(22)));
//G62:  reload_sym(52)       => __E_reload_cmd_12(53).
	p(NT(52), (NT(53)));
//G63:  reload_cmd(16)       => reload_sym(52).
	p(NT(16), (NT(52)));
//G64:  __E_load_cmd_13(55)  => 'l'.
	p(NT(55), (T(10)));
//G65:  __E_load_cmd_13(55)  => 'l' 'o' 'a' 'd'.
	p(NT(55), (T(10)+T(21)+T(3)+T(22)));
//G66:  load_sym(54)         => __E_load_cmd_13(55).
	p(NT(54), (NT(55)));
//G67:  load_cmd(17)         => load_sym(54) __(35) filename(39).
	p(NT(17), (NT(54)+NT(35)+NT(39)));
//G68:  __E_help_cmd_14(57)  => 'h'.
	p(NT(57), (T(19)));
//G69:  __E_help_cmd_14(57)  => 'h' 'e' 'l' 'p'.
	p(NT(57), (T(19)+T(6)+T(10)+T(2)));
//G70:  help_sym(56)         => __E_help_cmd_14(57).
	p(NT(56), (NT(57)));
//G71:  __E_help_cmd_15(58)  => __(35) help_arg(59).
	p(NT(58), (NT(35)+NT(59)));
//G72:  __E_help_cmd_15(58)  => null.
	p(NT(58), (nul));
//G73:  help_cmd(19)         => help_sym(56) __E_help_cmd_15(58).
	p(NT(19), (NT(56)+NT(58)));
//G74:  __E_version_cmd_16(61) => 'v'.
	p(NT(61), (T(23)));
//G75:  __E_version_cmd_16(61) => 'v' 'e' 'r' 's' 'i' 'o' 'n'.
	p(NT(61), (T(23)+T(6)+T(4)+T(5)+T(9)+T(21)+T(14)));
//G76:  version_sym(60)      => __E_version_cmd_16(61).
	p(NT(60), (NT(61)));
//G77:  version_cmd(20)      => version_sym(60).
	p(NT(20), (NT(60)));
//G78:  __E_license_cmd_17(63) => 'L'.
	p(NT(63), (T(24)));
//G79:  __E_license_cmd_17(63) => 'l' 'i' 'c' 'e' 'n' 's' 'e'.
	p(NT(63), (T(10)+T(9)+T(18)+T(6)+T(14)+T(5)+T(6)));
//G80:  license_sym(62)      => __E_license_cmd_17(63).
	p(NT(62), (NT(63)));
//G81:  license_cmd(21)      => license_sym(62).
	p(NT(21), (NT(62)));
//G82:  __E_quit_cmd_18(65)  => 'q'.
	p(NT(65), (T(25)));
//G83:  __E_quit_cmd_18(65)  => 'q' 'u' 'i' 't'.
	p(NT(65), (T(25)+T(17)+T(9)+T(15)));
//G84:  __E_quit_cmd_18(65)  => 'e'.
	p(NT(65), (T(6)));
//G85:  __E_quit_cmd_18(65)  => 'e' 'x' 'i' 't'.
	p(NT(65), (T(6)+T(26)+T(9)+T(15)));
//G86:  quit_sym(64)         => __E_quit_cmd_18(65).
	p(NT(64), (NT(65)));
//G87:  quit_cmd(22)         => quit_sym(64).
	p(NT(22), (NT(64)));
//G88:  __E_clear_cmd_19(67) => 'c' 'l' 's'.
	p(NT(67), (T(18)+T(10)+T(5)));
//G89:  __E_clear_cmd_19(67) => 'c' 'l' 'e' 'a' 'r'.
	p(NT(67), (T(18)+T(10)+T(6)+T(3)+T(4)));
//G90:  clear_sym(66)        => __E_clear_cmd_19(67).
	p(NT(66), (NT(67)));
//G91:  clear_cmd(23)        => clear_sym(66).
	p(NT(23), (NT(66)));
//G92:  get_sym(68)          => 'g' 'e' 't'.
	p(NT(68), (T(12)+T(6)+T(15)));
//G93:  __E_get_cmd_20(69)   => __(35) option_name(70).
	p(NT(69), (NT(35)+NT(70)));
//G94:  __E_get_cmd_20(69)   => null.
	p(NT(69), (nul));
//G95:  get_cmd(24)          => get_sym(68) __E_get_cmd_20(69).
	p(NT(24), (NT(68)+NT(69)));
//G96:  set_sym(71)          => 's' 'e' 't'.
	p(NT(71), (T(5)+T(6)+T(15)));
//G97:  __E_set_cmd_21(72)   => _(8) '=' _(8).
	p(NT(72), (NT(8)+T(27)+NT(8)));
//G98:  __E_set_cmd_21(72)   => __(35).
	p(NT(72), (NT(35)));
//G99:  __E_set_cmd_22(73)   => option_value(74).
	p(NT(73), (NT(74)));
//G100: __E_set_cmd_22(73)   => null.
	p(NT(73), (nul));
//G101: set_cmd(25)          => set_sym(71) __(35) option_name(70) __E_set_cmd_21(72) __E_set_cmd_22(73).
	p(NT(25), (NT(71)+NT(35)+NT(70)+NT(72)+NT(73)));
//G102: add_sym(75)          => 'a' 'd' 'd'.
	p(NT(75), (T(3)+T(22)+T(22)));
//G103: add_cmd(29)          => add_sym(75) __(35) option_name(70) __(35) option_value(74).
	p(NT(29), (NT(75)+NT(35)+NT(70)+NT(35)+NT(74)));
//G104: __E_del_cmd_23(77)   => 'd' 'e' 'l'.
	p(NT(77), (T(22)+T(6)+T(10)));
//G105: __E_del_cmd_23(77)   => 'd' 'e' 'l' 'e' 't' 'e'.
	p(NT(77), (T(22)+T(6)+T(10)+T(6)+T(15)+T(6)));
//G106: __E_del_cmd_23(77)   => 'r' 'm'.
	p(NT(77), (T(4)+T(13)));
//G107: __E_del_cmd_23(77)   => 'r' 'e' 'm'.
	p(NT(77), (T(4)+T(6)+T(13)));
//G108: __E_del_cmd_23(77)   => 'r' 'e' 'm' 'o' 'v' 'e'.
	p(NT(77), (T(4)+T(6)+T(13)+T(21)+T(23)+T(6)));
//G109: del_sym(76)          => __E_del_cmd_23(77).
	p(NT(76), (NT(77)));
//G110: del_cmd(30)          => del_sym(76) __(35) option_name(70) __(35) option_value(74).
	p(NT(30), (NT(76)+NT(35)+NT(70)+NT(35)+NT(74)));
//G111: __E_toggle_cmd_24(79) => 't' 'o' 'g'.
	p(NT(79), (T(15)+T(21)+T(12)));
//G112: __E_toggle_cmd_24(79) => 't' 'o' 'g' 'g' 'l' 'e'.
	p(NT(79), (T(15)+T(21)+T(12)+T(12)+T(10)+T(6)));
//G113: toggle_sym(78)       => __E_toggle_cmd_24(79).
	p(NT(78), (NT(79)));
//G114: toggle_cmd(26)       => toggle_sym(78) __(35) option_name(70).
	p(NT(26), (NT(78)+NT(35)+NT(70)));
//G115: __E_enable_cmd_25(81) => 'e' 'n'.
	p(NT(81), (T(6)+T(14)));
//G116: __E_enable_cmd_25(81) => 'e' 'n' 'a' 'b' 'l' 'e'.
	p(NT(81), (T(6)+T(14)+T(3)+T(20)+T(10)+T(6)));
//G117: enable_sym(80)       => __E_enable_cmd_25(81).
	p(NT(80), (NT(81)));
//G118: enable_cmd(27)       => enable_sym(80) __(35) option_name(70).
	p(NT(27), (NT(80)+NT(35)+NT(70)));
//G119: __E_disable_cmd_26(83) => 'd' 'i' 's'.
	p(NT(83), (T(22)+T(9)+T(5)));
//G120: __E_disable_cmd_26(83) => 'd' 'i' 's' 'a' 'b' 'l' 'e'.
	p(NT(83), (T(22)+T(9)+T(5)+T(3)+T(20)+T(10)+T(6)));
//G121: disable_sym(82)      => __E_disable_cmd_26(83).
	p(NT(82), (NT(83)));
//G122: disable_cmd(28)      => disable_sym(82) __(35) option_name(70).
	p(NT(28), (NT(82)+NT(35)+NT(70)));
//G123: parse_input(36)      => quoted_string(84).
	p(NT(36), (NT(84)));
//G124: __L_parse_input_27(85) => !>'"'.
	p(NT(85), idni::not_ahead((T(28))));
//G125: __E_parse_input_28(87) => printable(5).
	p(NT(87), (NT(5)));
//G126: __E_parse_input_28(87) => '\t'.
	p(NT(87), (T(29)));
//G127: __E_parse_input_29(88) => __E_parse_input_28(87).
	p(NT(88), (NT(87)));
//G128: __E_parse_input_29(88) => __E_parse_input_29(88) __E_parse_input_28(87).
	p(NT(88), (NT(88)+NT(87)));
//G129: parse_input_char_seq(86) => __E_parse_input_29(88).
	p(NT(86), (NT(88)));
//G130: parse_input(36)      => !>'"'(85) parse_input_char_seq(86).
	p(NT(36), (NT(85)+NT(86)));
//G131: help_arg(59)         => grammar_sym(40).
	p(NT(59), (NT(40)));
//G132: help_arg(59)         => igrammar_sym(42).
	p(NT(59), (NT(42)));
//G133: help_arg(59)         => unreachable_sym(49).
	p(NT(59), (NT(49)));
//G134: help_arg(59)         => start_sym(46).
	p(NT(59), (NT(46)));
//G135: help_arg(59)         => parse_sym(33).
	p(NT(59), (NT(33)));
//G136: help_arg(59)         => parse_file_sym(37).
	p(NT(59), (NT(37)));
//G137: help_arg(59)         => load_sym(54).
	p(NT(59), (NT(54)));
//G138: help_arg(59)         => reload_sym(52).
	p(NT(59), (NT(52)));
//G139: help_arg(59)         => clear_sym(66).
	p(NT(59), (NT(66)));
//G140: help_arg(59)         => help_sym(56).
	p(NT(59), (NT(56)));
//G141: help_arg(59)         => quit_sym(64).
	p(NT(59), (NT(64)));
//G142: help_arg(59)         => version_sym(60).
	p(NT(59), (NT(60)));
//G143: help_arg(59)         => license_sym(62).
	p(NT(59), (NT(62)));
//G144: help_arg(59)         => get_sym(68).
	p(NT(59), (NT(68)));
//G145: help_arg(59)         => set_sym(71).
	p(NT(59), (NT(71)));
//G146: help_arg(59)         => add_sym(75).
	p(NT(59), (NT(75)));
//G147: help_arg(59)         => del_sym(76).
	p(NT(59), (NT(76)));
//G148: help_arg(59)         => toggle_sym(78).
	p(NT(59), (NT(78)));
//G149: help_arg(59)         => enable_sym(80).
	p(NT(59), (NT(80)));
//G150: help_arg(59)         => disable_sym(82).
	p(NT(59), (NT(82)));
//G151: __E_option_name_30(89) => alpha(3).
	p(NT(89), (NT(3)));
//G152: __E_option_name_30(89) => '_'.
	p(NT(89), (T(11)));
//G153: __E_option_name_31(90) => alnum(2).
	p(NT(90), (NT(2)));
//G154: __E_option_name_31(90) => '_'.
	p(NT(90), (T(11)));
//G155: __E_option_name_31(90) => '-'.
	p(NT(90), (T(16)));
//G156: __E_option_name_32(91) => null.
	p(NT(91), (nul));
//G157: __E_option_name_32(91) => __E_option_name_32(91) __E_option_name_31(90).
	p(NT(91), (NT(91)+NT(90)));
//G158: option_name(70)      => __E_option_name_30(89) __E_option_name_32(91).
	p(NT(70), (NT(89)+NT(91)));
//G159: __E_option_value_33(93) => __(35) option_word(92).
	p(NT(93), (NT(35)+NT(92)));
//G160: __E_option_value_34(94) => null.
	p(NT(94), (nul));
//G161: __E_option_value_34(94) => __E_option_value_34(94) __E_option_value_33(93).
	p(NT(94), (NT(94)+NT(93)));
//G162: option_value(74)     => option_word(92) __E_option_value_34(94).
	p(NT(74), (NT(92)+NT(94)));
//G163: __E_option_word_35(95) => quoted_string(84).
	p(NT(95), (NT(84)));
//G164: __E_option_word_35(95) => option_char(96).
	p(NT(95), (NT(96)));
//G165: __E_option_word_36(97) => __E_option_word_35(95).
	p(NT(97), (NT(95)));
//G166: __E_option_word_36(97) => __E_option_word_36(97) __E_option_word_35(95).
	p(NT(97), (NT(97)+NT(95)));
//G167: option_word(92)      => __E_option_word_36(97).
	p(NT(92), (NT(97)));
//G168: __E_option_char_37(98) => space(4).
	p(NT(98), (NT(4)));
//G169: __E_option_char_37(98) => '.'.
	p(NT(98), (T(1)));
//G170: __E_option_char_37(98) => '='.
	p(NT(98), (T(27)));
//G171: __E_option_char_37(98) => '#'.
	p(NT(98), (T(30)));
//G172: __E_option_char_37(98) => '"'.
	p(NT(98), (T(28)));
//G173: __N_0(121)           => __E_option_char_37(98).
	p(NT(121), (NT(98)));
//G174: option_char(96)      => printable(5) & ~( __N_0(121) ).	 # conjunctive
	p(NT(96), (NT(5)) & ~(NT(121)));
//G175: __E_symbol_38(99)    => alpha(3).
	p(NT(99), (NT(3)));
//G176: __E_symbol_38(99)    => '_'.
	p(NT(99), (T(11)));
//G177: __E_symbol_39(100)   => alnum(2).
	p(NT(100), (NT(2)));
//G178: __E_symbol_39(100)   => '_'.
	p(NT(100), (T(11)));
//G179: __E_symbol_40(101)   => null.
	p(NT(101), (nul));
//G180: __E_symbol_40(101)   => __E_symbol_40(101) __E_symbol_39(100).
	p(NT(101), (NT(101)+NT(100)));
//G181: symbol(45)           => __E_symbol_38(99) __E_symbol_40(101).
	p(NT(45), (NT(99)+NT(101)));
//G182: filename(39)         => quoted_string(84).
	p(NT(39), (NT(84)));
//G183: __E_quoted_string_41(103) => null.
	p(NT(103), (nul));
//G184: __E_quoted_string_41(103) => __E_quoted_string_41(103) quoted_string_char(102).
	p(NT(103), (NT(103)+NT(102)));
//G185: quoted_string(84)    => '"' __E_quoted_string_41(103) '"'.
	p(NT(84), (T(28)+NT(103)+T(28)));
//G186: quoted_string_char(102) => unescaped_s(104).
	p(NT(102), (NT(104)));
//G187: quoted_string_char(102) => escaped_s(105).
	p(NT(102), (NT(105)));
//G188: __E_unescaped_s_42(106) => space(4).
	p(NT(106), (NT(4)));
//G189: __E_unescaped_s_42(106) => printable(5).
	p(NT(106), (NT(5)));
//G190: __E_unescaped_s_43(107) => '"'.
	p(NT(107), (T(28)));
//G191: __E_unescaped_s_43(107) => '\\'.
	p(NT(107), (T(31)));
//G192: __N_1(122)           => __E_unescaped_s_43(107).
	p(NT(122), (NT(107)));
//G193: unescaped_s(104)     => __E_unescaped_s_42(106) & ~( __N_1(122) ).	 # conjunctive
	p(NT(104), (NT(106)) & ~(NT(122)));
//G194: __E_escaped_s_44(108) => '"'.
	p(NT(108), (T(28)));
//G195: __E_escaped_s_44(108) => escape_char(109).
	p(NT(108), (NT(109)));
//G196: escaped_s(105)       => '\\' __E_escaped_s_44(108).
	p(NT(105), (T(31)+NT(108)));
//G197: escape_char(109)     => 'a'.
	p(NT(109), (T(3)));
//G198: escape_char(109)     => 'b'.
	p(NT(109), (T(20)));
//G199: escape_char(109)     => 'f'.
	p(NT(109), (T(7)));
//G200: escape_char(109)     => 'n'.
	p(NT(109), (T(14)));
//G201: escape_char(109)     => 'r'.
	p(NT(109), (T(4)));
//G202: escape_char(109)     => 't'.
	p(NT(109), (T(15)));
//G203: escape_char(109)     => 'v'.
	p(NT(109), (T(23)));
//G204: escape_char(109)     => '\\'.
	p(NT(109), (T(31)));
//G205: escape_char(109)     => '/'.
	p(NT(109), (T(32)));
//G206: escape_char(109)     => esc_hex(110).
	p(NT(109), (NT(110)));
//G207: escape_char(109)     => esc_u4(111).
	p(NT(109), (NT(111)));
//G208: escape_char(109)     => esc_U8(112).
	p(NT(109), (NT(112)));
//G209: __E_esc_hex_45(113)  => 'x'.
	p(NT(113), (T(26)));
//G210: __E_esc_hex_45(113)  => 'X'.
	p(NT(113), (T(33)));
//G211: __E_esc_hex_46(114)  => xdigit(6).
	p(NT(114), (NT(6)));
//G212: __E_esc_hex_46(114)  => null.
	p(NT(114), (nul));
//G213: esc_hex(110)         => __E_esc_hex_45(113) xdigit(6) __E_esc_hex_46(114).
	p(NT(110), (NT(113)+NT(6)+NT(114)));
//G214: esc_u4(111)          => 'u' xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	p(NT(111), (T(17)+NT(6)+NT(6)+NT(6)+NT(6)));
//G215: esc_U8(112)          => 'U' xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	p(NT(112), (T(34)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)));
//G216: __E___47(115)        => __(35).
	p(NT(115), (NT(35)));
//G217: __E___47(115)        => null.
	p(NT(115), (nul));
//G218: _(8)                 => __E___47(115).
	p(NT(8), (NT(115)));
//G219: __E____48(116)       => space(4).
	p(NT(116), (NT(4)));
//G220: __E____48(116)       => comment(117).
	p(NT(116), (NT(117)));
//G221: __(35)               => __E____48(116) _(8).
	p(NT(35), (NT(116)+NT(8)));
//G222: __E_comment_49(118)  => printable(5).
	p(NT(118), (NT(5)));
//G223: __E_comment_49(118)  => '\t'.
	p(NT(118), (T(29)));
//G224: __E_comment_50(119)  => null.
	p(NT(119), (nul));
//G225: __E_comment_50(119)  => __E_comment_50(119) __E_comment_49(118).
	p(NT(119), (NT(119)+NT(118)));
//G226: __E_comment_51(120)  => '\r'.
	p(NT(120), (T(35)));
//G227: __E_comment_51(120)  => '\n'.
	p(NT(120), (T(36)));
//G228: __E_comment_51(120)  => eof(1).
	p(NT(120), (NT(1)));
//G229: comment(117)         => '#' __E_comment_50(119) __E_comment_51(120).
	p(NT(117), (T(30)+NT(119)+NT(120)));
	#undef T
	#undef NT
	return p;
	}();
	return p;
}
#else
const ::idni::prod_table& productions_table();

inline idni::prods<char_type, terminal_type>& productions() {
	static idni::prods<char_type, terminal_type> p =
		::idni::prods_from_table<char_type, terminal_type>(
			productions_table(), terminals(), nts());
	return p;
}
#endif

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

} // namespace tgf_repl_parser_data

struct tgf_repl_parser_nonterminals {
	enum nonterminal {
		nul, eof, alnum, alpha, space, printable, xdigit, start, _, __E_start_0, 
		statement, __E___E_start_0_1, __E___E_start_0_2, grammar_cmd, igrammar_cmd, unreachable_cmd, reload_cmd, load_cmd, start_cmd, help_cmd, 
		version_cmd, license_cmd, quit_cmd, clear_cmd, get_cmd, set_cmd, toggle_cmd, enable_cmd, disable_cmd, add_cmd, 
		del_cmd, parse_file_cmd, parse_cmd, parse_sym, __E_parse_cmd_3, __, parse_input, parse_file_sym, __E_parse_file_cmd_4, filename, 
		grammar_sym, __E_grammar_cmd_5, igrammar_sym, __E_igrammar_cmd_6, __E_igrammar_cmd_7, symbol, start_sym, __E_start_cmd_8, __E_start_cmd_9, unreachable_sym, 
		__E_unreachable_cmd_10, __E_unreachable_cmd_11, reload_sym, __E_reload_cmd_12, load_sym, __E_load_cmd_13, help_sym, __E_help_cmd_14, __E_help_cmd_15, help_arg, 
		version_sym, __E_version_cmd_16, license_sym, __E_license_cmd_17, quit_sym, __E_quit_cmd_18, clear_sym, __E_clear_cmd_19, get_sym, __E_get_cmd_20, 
		option_name, set_sym, __E_set_cmd_21, __E_set_cmd_22, option_value, add_sym, del_sym, __E_del_cmd_23, toggle_sym, __E_toggle_cmd_24, 
		enable_sym, __E_enable_cmd_25, disable_sym, __E_disable_cmd_26, quoted_string, __L_parse_input_27, parse_input_char_seq, __E_parse_input_28, __E_parse_input_29, __E_option_name_30, 
		__E_option_name_31, __E_option_name_32, option_word, __E_option_value_33, __E_option_value_34, __E_option_word_35, option_char, __E_option_word_36, __E_option_char_37, __E_symbol_38, 
		__E_symbol_39, __E_symbol_40, quoted_string_char, __E_quoted_string_41, unescaped_s, escaped_s, __E_unescaped_s_42, __E_unescaped_s_43, __E_escaped_s_44, escape_char, 
		esc_hex, esc_u4, esc_U8, __E_esc_hex_45, __E_esc_hex_46, __E___47, __E____48, comment, __E_comment_49, __E_comment_50, 
		__E_comment_51, __N_0, __N_1, __AMB__, 
	};
};

#ifdef _MSC_VER
// the base parser puts its chart indexes on a cache line, so the padding is wanted
#	pragma warning(push)
#	pragma warning(disable : 4324)
#endif
struct tgf_repl_parser : public idni::parser<char, char32_t>, public tgf_repl_parser_nonterminals {
	static tgf_repl_parser& instance() {
		static tgf_repl_parser inst;
		return inst;
	}
	// each thread owns its grammar, because a parse writes into it
	static tgf_repl_parser& thread_instance() {
		[[maybe_unused]] thread_local const bool checked =
			(assert(::idni::thread_use_ok()), true);
		thread_local tgf_repl_parser inst(
			tgf_repl_parser_data::make_thread_grammar());
		return inst;
	}
	tgf_repl_parser() : idni::parser<char_type, terminal_type>(
		tgf_repl_parser_data::grammar(),
		tgf_repl_parser_data::make_parser_options()) {}
	explicit tgf_repl_parser(std::shared_ptr<
		::idni::grammar<char_type, terminal_type>> g)
		: idni::parser<char_type, terminal_type>(std::move(g),
		tgf_repl_parser_data::make_parser_options()) {}
	size_t id(const std::basic_string<char_type>& name) {
		return tgf_repl_parser_data::nts().get(name);
	}
	const std::basic_string<char_type>& name(size_t id) {
		return tgf_repl_parser_data::nts().get(id);
	}
	symbol_type literal(const nonterminal& nt) {
		return symbol_type(nt, &tgf_repl_parser_data::nts());
	}
};
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

#endif // __TGF_REPL_PARSER_H__
