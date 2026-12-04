// This file is generated from a file src/format/tgf/tgf.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
#ifndef __TGF_PARSER_H__
#define __TGF_PARSER_H__

#include "parser.h"
#include "recoders.h"

namespace tgf_parser_data {

using char_type     = char;
using terminal_type = char32_t;

inline static constexpr size_t nt_bits = 7;

inline const std::vector<std::string>& symbol_names() {
	static const std::vector<std::string> v{
	"", "eof", "alnum", "alpha", "space", "printable", "xdigit", "start", "__E_start_0", "_", 
	"statement", "__E_start_1", "directive", "production", "start_statement", "sym", "__E_production_2", "production_guard", "alternation", "conjunction", 
	"__E_alternation_3", "__E_alternation_4", "concatenation", "__E_conjunction_5", "__E_conjunction_6", "factor", "__E_concatenation_7", "__", "__E_concatenation_8", "shorthand_rule", 
	"__E_factor_9", "optional", "__E_factor_10", "term", "repeat", "__E_factor_11", "none_or_repeat", "__E_factor_12", "neg", "__E_factor_13", 
	"group", "__E_term_14", "optional_group", "__E_term_15", "repeat_group", "__E_term_16", "terminal", "terminal_char", "terminal_string", "terminal_hex", 
	"terminal_range", "hex_bytes", "__E_terminal_hex_17", "__E___E_terminal_hex_17_18", "__E___E_terminal_hex_17_19", "__E_sym_20", "__E_sym_21", "__E_sym_22", "__E_terminal_char_23", "unescaped_c", 
	"escaped_c", "__E_unescaped_c_24", "__E_escaped_c_25", "escape_char", "__E_terminal_string_26", "unescaped_s", "escaped_s", "__E_terminal_string_27", "__E_unescaped_s_28", "__E_escaped_s_29", 
	"esc_hex", "esc_u4", "esc_U8", "__E_esc_hex_30", "__E_esc_hex_31", "directive_token", "__E_directive_32", "directive_name", "__E_directive_33", "directive_cmd", 
	"__E___E_directive_33_34", "sep", "__E___E___E_directive_33_34_35", "__E___E___E_directive_33_34_36", "__E_directive_37", "__E_directive_38", "dir_pair", "__E___E_directive_38_39", "__E___E_directive_38_40", "dir_list", 
	"__E_dir_pair_41", "dir_arg", "__E_dir_list_42", "__E_dir_list_43", "dir_alias", "tree_path", "dir_sym", "treemr_pattern", "__E_dir_arg_44", "pat_word", 
	"__E___E_dir_arg_44_45", "pat_space", "__E___E___E_dir_arg_44_45_46", "__E___E_dir_arg_44_47", "__E_tree_path_48", "__E_tree_path_49", "__E_dir_sym_50", "__E_dir_sym_51", "__E_dir_sym_52", "pat_unit", 
	"__E_treemr_pattern_53", "__E___E_treemr_pattern_53_54", "__E_treemr_pattern_55", "pat_char", "__E_pat_char_56", "comment", "__E_comment_57", "__E_comment_58", "__E_comment_59", "__N_0", 
	"__N_1", "__N_2", "__N_3", 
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
	U'\0', U'[', U']', U'=', U'>', U'.', U'|', U'&', U':', 
	U'?', U'+', U'*', U'~', U'(', U')', U'{', U'}', U'0', U'x', 
	U'_', U'\'', U'\\', U'"', U'a', U'b', U'f', U'n', U'r', U't', 
	U'v', U'/', U'X', U'u', U'U', U'@', U';', U'-', U',', U's', 
	U'#', U' ', U'\t', U'\r', U'\n', 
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
			9, 27, 81
		},
		.trim_terminals = true,
		.dont_trim_terminals_of = {
			15, 49, 51, 59, 60, 65, 66, 96
		},
		.to_inline = {
			{ 63 },
			{ 70 },
			{ 71 },
			{ 72 }
		},
		.inline_char_classes = true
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
//G0:   __E_start_0(8)       => _(9) statement(10).
	p(NT(8), (NT(9)+NT(10)));
//G1:   __E_start_1(11)      => null.
	p(NT(11), (nul));
//G2:   __E_start_1(11)      => __E_start_1(11) __E_start_0(8).
	p(NT(11), (NT(11)+NT(8)));
//G3:   start(7)             => __E_start_1(11) _(9).
	p(NT(7), (NT(11)+NT(9)));
//G4:   statement(10)        => directive(12).
	p(NT(10), (NT(12)));
//G5:   statement(10)        => production(13).
	p(NT(10), (NT(13)));
//G6:   start_statement(14)  => _(9) statement(10) _(9).
	p(NT(14), (NT(9)+NT(10)+NT(9)));
//G7:   production_guard(17) => sym(15).
	p(NT(17), (NT(15)));
//G8:   __E_production_2(16) => _(9) '[' _(9) production_guard(17) _(9) ']'.
	p(NT(16), (NT(9)+T(1)+NT(9)+NT(17)+NT(9)+T(2)));
//G9:   __E_production_2(16) => null.
	p(NT(16), (nul));
//G10:  production(13)       => sym(15) __E_production_2(16) _(9) '=' '>' _(9) alternation(18) _(9) '.'.
	p(NT(13), (NT(15)+NT(16)+NT(9)+T(3)+T(4)+NT(9)+NT(18)+NT(9)+T(5)));
//G11:  __E_alternation_3(20) => _(9) '|' _(9) conjunction(19).
	p(NT(20), (NT(9)+T(6)+NT(9)+NT(19)));
//G12:  __E_alternation_4(21) => null.
	p(NT(21), (nul));
//G13:  __E_alternation_4(21) => __E_alternation_4(21) __E_alternation_3(20).
	p(NT(21), (NT(21)+NT(20)));
//G14:  alternation(18)      => conjunction(19) __E_alternation_4(21).
	p(NT(18), (NT(19)+NT(21)));
//G15:  __E_conjunction_5(23) => _(9) '&' _(9) concatenation(22).
	p(NT(23), (NT(9)+T(7)+NT(9)+NT(22)));
//G16:  __E_conjunction_6(24) => null.
	p(NT(24), (nul));
//G17:  __E_conjunction_6(24) => __E_conjunction_6(24) __E_conjunction_5(23).
	p(NT(24), (NT(24)+NT(23)));
//G18:  conjunction(19)      => concatenation(22) __E_conjunction_6(24).
	p(NT(19), (NT(22)+NT(24)));
//G19:  __E_concatenation_7(26) => __(27) factor(25).
	p(NT(26), (NT(27)+NT(25)));
//G20:  __E_concatenation_8(28) => null.
	p(NT(28), (nul));
//G21:  __E_concatenation_8(28) => __E_concatenation_8(28) __E_concatenation_7(26).
	p(NT(28), (NT(28)+NT(26)));
//G22:  concatenation(22)    => factor(25) __E_concatenation_8(28).
	p(NT(22), (NT(25)+NT(28)));
//G23:  __E_factor_9(30)     => factor(25) _(9) ':' sym(15).
	p(NT(30), (NT(25)+NT(9)+T(8)+NT(15)));
//G24:  shorthand_rule(29)   => __E_factor_9(30).
	p(NT(29), (NT(30)));
//G25:  factor(25)           => shorthand_rule(29).
	p(NT(25), (NT(29)));
//G26:  __E_factor_10(32)    => term(33) '?'.
	p(NT(32), (NT(33)+T(9)));
//G27:  optional(31)         => __E_factor_10(32).
	p(NT(31), (NT(32)));
//G28:  factor(25)           => optional(31).
	p(NT(25), (NT(31)));
//G29:  __E_factor_11(35)    => term(33) '+'.
	p(NT(35), (NT(33)+T(10)));
//G30:  repeat(34)           => __E_factor_11(35).
	p(NT(34), (NT(35)));
//G31:  factor(25)           => repeat(34).
	p(NT(25), (NT(34)));
//G32:  __E_factor_12(37)    => term(33) '*'.
	p(NT(37), (NT(33)+T(11)));
//G33:  none_or_repeat(36)   => __E_factor_12(37).
	p(NT(36), (NT(37)));
//G34:  factor(25)           => none_or_repeat(36).
	p(NT(25), (NT(36)));
//G35:  __E_factor_13(39)    => '~' term(33).
	p(NT(39), (T(12)+NT(33)));
//G36:  neg(38)              => __E_factor_13(39).
	p(NT(38), (NT(39)));
//G37:  factor(25)           => neg(38).
	p(NT(25), (NT(38)));
//G38:  factor(25)           => term(33).
	p(NT(25), (NT(33)));
//G39:  __E_term_14(41)      => '(' _(9) alternation(18) _(9) ')'.
	p(NT(41), (T(13)+NT(9)+NT(18)+NT(9)+T(14)));
//G40:  group(40)            => __E_term_14(41).
	p(NT(40), (NT(41)));
//G41:  term(33)             => group(40).
	p(NT(33), (NT(40)));
//G42:  __E_term_15(43)      => '[' _(9) alternation(18) _(9) ']'.
	p(NT(43), (T(1)+NT(9)+NT(18)+NT(9)+T(2)));
//G43:  optional_group(42)   => __E_term_15(43).
	p(NT(42), (NT(43)));
//G44:  term(33)             => optional_group(42).
	p(NT(33), (NT(42)));
//G45:  __E_term_16(45)      => '{' _(9) alternation(18) _(9) '}'.
	p(NT(45), (T(15)+NT(9)+NT(18)+NT(9)+T(16)));
//G46:  repeat_group(44)     => __E_term_16(45).
	p(NT(44), (NT(45)));
//G47:  term(33)             => repeat_group(44).
	p(NT(33), (NT(44)));
//G48:  term(33)             => terminal(46).
	p(NT(33), (NT(46)));
//G49:  term(33)             => sym(15).
	p(NT(33), (NT(15)));
//G50:  terminal(46)         => terminal_char(47).
	p(NT(46), (NT(47)));
//G51:  terminal(46)         => terminal_string(48).
	p(NT(46), (NT(48)));
//G52:  terminal(46)         => terminal_hex(49).
	p(NT(46), (NT(49)));
//G53:  terminal(46)         => terminal_range(50).
	p(NT(46), (NT(50)));
//G54:  terminal_range(50)   => terminal_char(47) '.' '.' terminal_char(47).
	p(NT(50), (NT(47)+T(5)+T(5)+NT(47)));
//G55:  __E_terminal_hex_17(52) => xdigit(6).
	p(NT(52), (NT(6)));
//G56:  __E___E_terminal_hex_17_18(53) => xdigit(6) xdigit(6).
	p(NT(53), (NT(6)+NT(6)));
//G57:  __E___E_terminal_hex_17_19(54) => __E___E_terminal_hex_17_18(53).
	p(NT(54), (NT(53)));
//G58:  __E___E_terminal_hex_17_19(54) => __E___E_terminal_hex_17_19(54) __E___E_terminal_hex_17_18(53).
	p(NT(54), (NT(54)+NT(53)));
//G59:  __E_terminal_hex_17(52) => __E___E_terminal_hex_17_19(54).
	p(NT(52), (NT(54)));
//G60:  hex_bytes(51)        => __E_terminal_hex_17(52).
	p(NT(51), (NT(52)));
//G61:  terminal_hex(49)     => '0' 'x' hex_bytes(51).
	p(NT(49), (T(17)+T(18)+NT(51)));
//G62:  __E_sym_20(55)       => alpha(3).
	p(NT(55), (NT(3)));
//G63:  __E_sym_20(55)       => '_'.
	p(NT(55), (T(19)));
//G64:  __E_sym_21(56)       => alnum(2).
	p(NT(56), (NT(2)));
//G65:  __E_sym_21(56)       => '_'.
	p(NT(56), (T(19)));
//G66:  __E_sym_22(57)       => null.
	p(NT(57), (nul));
//G67:  __E_sym_22(57)       => __E_sym_22(57) __E_sym_21(56).
	p(NT(57), (NT(57)+NT(56)));
//G68:  sym(15)              => __E_sym_20(55) __E_sym_22(57).
	p(NT(15), (NT(55)+NT(57)));
//G69:  __E_terminal_char_23(58) => unescaped_c(59).
	p(NT(58), (NT(59)));
//G70:  __E_terminal_char_23(58) => escaped_c(60).
	p(NT(58), (NT(60)));
//G71:  terminal_char(47)    => '\'' __E_terminal_char_23(58) '\''.
	p(NT(47), (T(20)+NT(58)+T(20)));
//G72:  __E_unescaped_c_24(61) => '\''.
	p(NT(61), (T(20)));
//G73:  __E_unescaped_c_24(61) => '\\'.
	p(NT(61), (T(21)));
//G74:  __N_0(119)           => __E_unescaped_c_24(61).
	p(NT(119), (NT(61)));
//G75:  unescaped_c(59)      => printable(5) & ~( __N_0(119) ).	 # conjunctive
	p(NT(59), (NT(5)) & ~(NT(119)));
//G76:  __E_escaped_c_25(62) => '\''.
	p(NT(62), (T(20)));
//G77:  __E_escaped_c_25(62) => escape_char(63).
	p(NT(62), (NT(63)));
//G78:  escaped_c(60)        => '\\' __E_escaped_c_25(62).
	p(NT(60), (T(21)+NT(62)));
//G79:  __E_terminal_string_26(64) => unescaped_s(65).
	p(NT(64), (NT(65)));
//G80:  __E_terminal_string_26(64) => escaped_s(66).
	p(NT(64), (NT(66)));
//G81:  __E_terminal_string_27(67) => null.
	p(NT(67), (nul));
//G82:  __E_terminal_string_27(67) => __E_terminal_string_27(67) __E_terminal_string_26(64).
	p(NT(67), (NT(67)+NT(64)));
//G83:  terminal_string(48)  => '"' __E_terminal_string_27(67) '"'.
	p(NT(48), (T(22)+NT(67)+T(22)));
//G84:  __E_unescaped_s_28(68) => '"'.
	p(NT(68), (T(22)));
//G85:  __E_unescaped_s_28(68) => '\\'.
	p(NT(68), (T(21)));
//G86:  __N_1(120)           => __E_unescaped_s_28(68).
	p(NT(120), (NT(68)));
//G87:  unescaped_s(65)      => printable(5) & ~( __N_1(120) ).	 # conjunctive
	p(NT(65), (NT(5)) & ~(NT(120)));
//G88:  __E_escaped_s_29(69) => '"'.
	p(NT(69), (T(22)));
//G89:  __E_escaped_s_29(69) => escape_char(63).
	p(NT(69), (NT(63)));
//G90:  escaped_s(66)        => '\\' __E_escaped_s_29(69).
	p(NT(66), (T(21)+NT(69)));
//G91:  escape_char(63)      => 'a'.
	p(NT(63), (T(23)));
//G92:  escape_char(63)      => 'b'.
	p(NT(63), (T(24)));
//G93:  escape_char(63)      => 'f'.
	p(NT(63), (T(25)));
//G94:  escape_char(63)      => 'n'.
	p(NT(63), (T(26)));
//G95:  escape_char(63)      => 'r'.
	p(NT(63), (T(27)));
//G96:  escape_char(63)      => 't'.
	p(NT(63), (T(28)));
//G97:  escape_char(63)      => 'v'.
	p(NT(63), (T(29)));
//G98:  escape_char(63)      => '\\'.
	p(NT(63), (T(21)));
//G99:  escape_char(63)      => '/'.
	p(NT(63), (T(30)));
//G100: escape_char(63)      => esc_hex(70).
	p(NT(63), (NT(70)));
//G101: escape_char(63)      => esc_u4(71).
	p(NT(63), (NT(71)));
//G102: escape_char(63)      => esc_U8(72).
	p(NT(63), (NT(72)));
//G103: __E_esc_hex_30(73)   => 'x'.
	p(NT(73), (T(18)));
//G104: __E_esc_hex_30(73)   => 'X'.
	p(NT(73), (T(31)));
//G105: __E_esc_hex_31(74)   => xdigit(6).
	p(NT(74), (NT(6)));
//G106: __E_esc_hex_31(74)   => null.
	p(NT(74), (nul));
//G107: esc_hex(70)          => __E_esc_hex_30(73) xdigit(6) __E_esc_hex_31(74).
	p(NT(70), (NT(73)+NT(6)+NT(74)));
//G108: esc_u4(71)           => 'u' xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	p(NT(71), (T(32)+NT(6)+NT(6)+NT(6)+NT(6)));
//G109: esc_U8(72)           => 'U' xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	p(NT(72), (T(33)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)));
//G110: directive_name(77)   => sym(15).
	p(NT(77), (NT(15)));
//G111: __E_directive_32(76) => '@' _(9) directive_name(77) _(9).
	p(NT(76), (T(34)+NT(9)+NT(77)+NT(9)));
//G112: directive_token(75)  => __E_directive_32(76).
	p(NT(75), (NT(76)));
//G113: __E___E___E_directive_33_34_35(82) => sep(81) sym(15).
	p(NT(82), (NT(81)+NT(15)));
//G114: __E___E___E_directive_33_34_36(83) => null.
	p(NT(83), (nul));
//G115: __E___E___E_directive_33_34_36(83) => __E___E___E_directive_33_34_36(83) __E___E___E_directive_33_34_35(82).
	p(NT(83), (NT(83)+NT(82)));
//G116: __E___E_directive_33_34(80) => sep(81) sym(15) __E___E___E_directive_33_34_36(83).
	p(NT(80), (NT(81)+NT(15)+NT(83)));
//G117: directive_cmd(79)    => __E___E_directive_33_34(80).
	p(NT(79), (NT(80)));
//G118: __E_directive_33(78) => directive_cmd(79).
	p(NT(78), (NT(79)));
//G119: __E_directive_37(84) => null.
	p(NT(84), (nul));
//G120: __E_directive_37(84) => __E_directive_37(84) __E_directive_33(78).
	p(NT(84), (NT(84)+NT(78)));
//G121: __E___E_directive_38_39(87) => _(9) ';' _(9) dir_pair(86).
	p(NT(87), (NT(9)+T(35)+NT(9)+NT(86)));
//G122: __E___E_directive_38_40(88) => null.
	p(NT(88), (nul));
//G123: __E___E_directive_38_40(88) => __E___E_directive_38_40(88) __E___E_directive_38_39(87).
	p(NT(88), (NT(88)+NT(87)));
//G124: __E_directive_38(85) => __(27) dir_pair(86) __E___E_directive_38_40(88).
	p(NT(85), (NT(27)+NT(86)+NT(88)));
//G125: __E_directive_38(85) => null.
	p(NT(85), (nul));
//G126: directive(12)        => directive_token(75) __E_directive_37(84) __E_directive_38(85) _(9) '.'.
	p(NT(12), (NT(75)+NT(84)+NT(85)+NT(9)+T(5)));
//G127: sep(81)              => '-'.
	p(NT(81), (T(36)));
//G128: sep(81)              => '_'.
	p(NT(81), (T(19)));
//G129: sep(81)              => __(27).
	p(NT(81), (NT(27)));
//G130: __E_dir_pair_41(90)  => _(9) ':' _(9) dir_list(89).
	p(NT(90), (NT(9)+T(8)+NT(9)+NT(89)));
//G131: __E_dir_pair_41(90)  => null.
	p(NT(90), (nul));
//G132: dir_pair(86)         => dir_list(89) __E_dir_pair_41(90).
	p(NT(86), (NT(89)+NT(90)));
//G133: __E_dir_list_42(92)  => _(9) ',' _(9) dir_arg(91).
	p(NT(92), (NT(9)+T(37)+NT(9)+NT(91)));
//G134: __E_dir_list_43(93)  => null.
	p(NT(93), (nul));
//G135: __E_dir_list_43(93)  => __E_dir_list_43(93) __E_dir_list_42(92).
	p(NT(93), (NT(93)+NT(92)));
//G136: dir_list(89)         => dir_arg(91) __E_dir_list_43(93).
	p(NT(89), (NT(91)+NT(93)));
//G137: dir_arg(91)          => dir_alias(94).
	p(NT(91), (NT(94)));
//G138: dir_arg(91)          => tree_path(95).
	p(NT(91), (NT(95)));
//G139: dir_arg(91)          => dir_sym(96).
	p(NT(91), (NT(96)));
//G140: dir_arg(91)          => terminal_string(48).
	p(NT(91), (NT(48)));
//G141: __E___E___E_dir_arg_44_45_46(102) => pat_space(101).
	p(NT(102), (NT(101)));
//G142: __E___E___E_dir_arg_44_45_46(102) => __E___E___E_dir_arg_44_45_46(102) pat_space(101).
	p(NT(102), (NT(102)+NT(101)));
//G143: __E___E_dir_arg_44_45(100) => __E___E___E_dir_arg_44_45_46(102) pat_word(99).
	p(NT(100), (NT(102)+NT(99)));
//G144: __E___E_dir_arg_44_47(103) => __E___E_dir_arg_44_45(100).
	p(NT(103), (NT(100)));
//G145: __E___E_dir_arg_44_47(103) => __E___E_dir_arg_44_47(103) __E___E_dir_arg_44_45(100).
	p(NT(103), (NT(103)+NT(100)));
//G146: __E_dir_arg_44(98)   => pat_word(99) __E___E_dir_arg_44_47(103).
	p(NT(98), (NT(99)+NT(103)));
//G147: __N_2(121)           => __E_dir_arg_44(98).
	p(NT(121), (NT(98)));
//G148: dir_arg(91)          => treemr_pattern(97) & ~( __N_2(121) ).	 # conjunctive
	p(NT(91), (NT(97)) & ~(NT(121)));
//G149: dir_alias(94)        => dir_sym(96) __(27) 'a' 's' __(27) dir_sym(96).
	p(NT(94), (NT(96)+NT(27)+T(23)+T(38)+NT(27)+NT(96)));
//G150: pat_word(99)         => dir_sym(96).
	p(NT(99), (NT(96)));
//G151: pat_word(99)         => terminal_string(48).
	p(NT(99), (NT(48)));
//G152: __E_tree_path_48(104) => _(9) '>' _(9) dir_sym(96).
	p(NT(104), (NT(9)+T(4)+NT(9)+NT(96)));
//G153: __E_tree_path_49(105) => null.
	p(NT(105), (nul));
//G154: __E_tree_path_49(105) => __E_tree_path_49(105) __E_tree_path_48(104).
	p(NT(105), (NT(105)+NT(104)));
//G155: tree_path(95)        => dir_sym(96) _(9) '>' _(9) dir_sym(96) __E_tree_path_49(105).
	p(NT(95), (NT(96)+NT(9)+T(4)+NT(9)+NT(96)+NT(105)));
//G156: __E_dir_sym_50(106)  => alpha(3).
	p(NT(106), (NT(3)));
//G157: __E_dir_sym_50(106)  => '_'.
	p(NT(106), (T(19)));
//G158: __E_dir_sym_50(106)  => '*'.
	p(NT(106), (T(11)));
//G159: __E_dir_sym_51(107)  => alnum(2).
	p(NT(107), (NT(2)));
//G160: __E_dir_sym_51(107)  => '_'.
	p(NT(107), (T(19)));
//G161: __E_dir_sym_51(107)  => '*'.
	p(NT(107), (T(11)));
//G162: __E_dir_sym_52(108)  => null.
	p(NT(108), (nul));
//G163: __E_dir_sym_52(108)  => __E_dir_sym_52(108) __E_dir_sym_51(107).
	p(NT(108), (NT(108)+NT(107)));
//G164: dir_sym(96)          => __E_dir_sym_50(106) __E_dir_sym_52(108).
	p(NT(96), (NT(106)+NT(108)));
//G165: __E___E_treemr_pattern_53_54(111) => null.
	p(NT(111), (nul));
//G166: __E___E_treemr_pattern_53_54(111) => __E___E_treemr_pattern_53_54(111) pat_space(101).
	p(NT(111), (NT(111)+NT(101)));
//G167: __E_treemr_pattern_53(110) => __E___E_treemr_pattern_53_54(111) pat_unit(109).
	p(NT(110), (NT(111)+NT(109)));
//G168: __E_treemr_pattern_55(112) => null.
	p(NT(112), (nul));
//G169: __E_treemr_pattern_55(112) => __E_treemr_pattern_55(112) __E_treemr_pattern_53(110).
	p(NT(112), (NT(112)+NT(110)));
//G170: treemr_pattern(97)   => pat_unit(109) __E_treemr_pattern_55(112).
	p(NT(97), (NT(109)+NT(112)));
//G171: pat_unit(109)        => terminal_string(48).
	p(NT(109), (NT(48)));
//G172: pat_unit(109)        => terminal_char(47).
	p(NT(109), (NT(47)));
//G173: pat_unit(109)        => pat_char(113).
	p(NT(109), (NT(113)));
//G174: __E_pat_char_56(114) => space(4).
	p(NT(114), (NT(4)));
//G175: __E_pat_char_56(114) => ','.
	p(NT(114), (T(37)));
//G176: __E_pat_char_56(114) => '.'.
	p(NT(114), (T(5)));
//G177: __E_pat_char_56(114) => ':'.
	p(NT(114), (T(8)));
//G178: __E_pat_char_56(114) => ';'.
	p(NT(114), (T(35)));
//G179: __E_pat_char_56(114) => '#'.
	p(NT(114), (T(39)));
//G180: __E_pat_char_56(114) => '"'.
	p(NT(114), (T(22)));
//G181: __E_pat_char_56(114) => '\''.
	p(NT(114), (T(20)));
//G182: __N_3(122)           => __E_pat_char_56(114).
	p(NT(122), (NT(114)));
//G183: pat_char(113)        => printable(5) & ~( __N_3(122) ).	 # conjunctive
	p(NT(113), (NT(5)) & ~(NT(122)));
//G184: pat_space(101)       => ' '.
	p(NT(101), (T(40)));
//G185: pat_space(101)       => '\t'.
	p(NT(101), (T(41)));
//G186: _(9)                 => __(27).
	p(NT(9), (NT(27)));
//G187: _(9)                 => null.
	p(NT(9), (nul));
//G188: __(27)               => space(4).
	p(NT(27), (NT(4)));
//G189: __(27)               => comment(115).
	p(NT(27), (NT(115)));
//G190: __(27)               => __(27) space(4).
	p(NT(27), (NT(27)+NT(4)));
//G191: __(27)               => __(27) comment(115).
	p(NT(27), (NT(27)+NT(115)));
//G192: __E_comment_57(116)  => printable(5).
	p(NT(116), (NT(5)));
//G193: __E_comment_57(116)  => '\t'.
	p(NT(116), (T(41)));
//G194: __E_comment_58(117)  => null.
	p(NT(117), (nul));
//G195: __E_comment_58(117)  => __E_comment_58(117) __E_comment_57(116).
	p(NT(117), (NT(117)+NT(116)));
//G196: __E_comment_59(118)  => '\r'.
	p(NT(118), (T(42)));
//G197: __E_comment_59(118)  => '\n'.
	p(NT(118), (T(43)));
//G198: __E_comment_59(118)  => eof(1).
	p(NT(118), (NT(1)));
//G199: comment(115)         => '#' __E_comment_58(117) __E_comment_59(118).
	p(NT(115), (T(39)+NT(117)+NT(118)));
	#undef T
	#undef NT
	return p;
	}();
	return p;
}
#else
idni::prods<char_type, terminal_type>& productions();
#endif

inline ::idni::grammar<char_type, terminal_type>& grammar() {
	static ::idni::grammar<char_type, terminal_type> v(nts(),
		productions(), start_symbol(), char_classes(),
		grammar_options());
	return v;
}

} // namespace tgf_parser_data

struct tgf_parser_nonterminals {
	enum nonterminal {
		nul, eof, alnum, alpha, space, printable, xdigit, start, __E_start_0, _, 
		statement, __E_start_1, directive, production, start_statement, sym, __E_production_2, production_guard, alternation, conjunction, 
		__E_alternation_3, __E_alternation_4, concatenation, __E_conjunction_5, __E_conjunction_6, factor, __E_concatenation_7, __, __E_concatenation_8, shorthand_rule, 
		__E_factor_9, optional, __E_factor_10, term, repeat, __E_factor_11, none_or_repeat, __E_factor_12, neg, __E_factor_13, 
		group, __E_term_14, optional_group, __E_term_15, repeat_group, __E_term_16, terminal, terminal_char, terminal_string, terminal_hex, 
		terminal_range, hex_bytes, __E_terminal_hex_17, __E___E_terminal_hex_17_18, __E___E_terminal_hex_17_19, __E_sym_20, __E_sym_21, __E_sym_22, __E_terminal_char_23, unescaped_c, 
		escaped_c, __E_unescaped_c_24, __E_escaped_c_25, escape_char, __E_terminal_string_26, unescaped_s, escaped_s, __E_terminal_string_27, __E_unescaped_s_28, __E_escaped_s_29, 
		esc_hex, esc_u4, esc_U8, __E_esc_hex_30, __E_esc_hex_31, directive_token, __E_directive_32, directive_name, __E_directive_33, directive_cmd, 
		__E___E_directive_33_34, sep, __E___E___E_directive_33_34_35, __E___E___E_directive_33_34_36, __E_directive_37, __E_directive_38, dir_pair, __E___E_directive_38_39, __E___E_directive_38_40, dir_list, 
		__E_dir_pair_41, dir_arg, __E_dir_list_42, __E_dir_list_43, dir_alias, tree_path, dir_sym, treemr_pattern, __E_dir_arg_44, pat_word, 
		__E___E_dir_arg_44_45, pat_space, __E___E___E_dir_arg_44_45_46, __E___E_dir_arg_44_47, __E_tree_path_48, __E_tree_path_49, __E_dir_sym_50, __E_dir_sym_51, __E_dir_sym_52, pat_unit, 
		__E_treemr_pattern_53, __E___E_treemr_pattern_53_54, __E_treemr_pattern_55, pat_char, __E_pat_char_56, comment, __E_comment_57, __E_comment_58, __E_comment_59, __N_0, 
		__N_1, __N_2, __N_3, 
	};
};

#ifdef _MSC_VER
// the base parser puts its chart indexes on a cache line, so the padding is wanted
#	pragma warning(push)
#	pragma warning(disable : 4324)
#endif
struct tgf_parser : public idni::parser<char, char32_t>, public tgf_parser_nonterminals {
	static tgf_parser& instance() {
		static tgf_parser inst;
		return inst;
	}
	tgf_parser() : idni::parser<char_type, terminal_type>(
		tgf_parser_data::grammar(),
		tgf_parser_data::make_parser_options()) {}
	size_t id(const std::basic_string<char_type>& name) {
		return tgf_parser_data::nts().get(name);
	}
	const std::basic_string<char_type>& name(size_t id) {
		return tgf_parser_data::nts().get(id);
	}
	symbol_type literal(const nonterminal& nt) {
		return symbol_type(nt, &tgf_parser_data::nts());
	}
};
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

#endif // __TGF_PARSER_H__
