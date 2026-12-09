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

inline static constexpr size_t nt_bits = 8;

inline const std::vector<std::string>& symbol_names() {
	static const std::vector<std::string> v{
	"", "eof", "alnum", "alpha", "space", "printable", "xdigit", "start", "__E_start_0", "_", 
	"statement", "__E_start_1", "directive", "production", "start_statement", "sym", "__E_production_2", "production_guard", "alternation", "conjunction", 
	"__E_alternation_3", "__E_alternation_4", "concatenation", "__E_conjunction_5", "__E_conjunction_6", "factor", "__E_concatenation_7", "__", "__E_concatenation_8", "shorthand_rule", 
	"__E_factor_9", "optional", "__E_factor_10", "term", "repeat", "__E_factor_11", "none_or_repeat", "__E_factor_12", "neg", "__E_factor_13", 
	"not_ahead", "__E_factor_14", "ahead", "__E_factor_15", "not_behind", "__E_factor_16", "behind", "__E_factor_17", "group", "__E_term_18", 
	"optional_group", "__E_term_19", "repeat_group", "__E_term_20", "terminal", "terminal_char", "terminal_string", "terminal_hex", "terminal_range", "hex_bytes", 
	"__E_terminal_hex_21", "__E___E_terminal_hex_21_22", "__E___E_terminal_hex_21_23", "__E_sym_24", "__E_sym_25", "__E_sym_26", "__E_terminal_char_27", "unescaped_c", "escaped_c", "__E_unescaped_c_28", 
	"__E_escaped_c_29", "escape_char", "__E_terminal_string_30", "unescaped_s", "escaped_s", "__E_terminal_string_31", "__E_unescaped_s_32", "__E_escaped_s_33", "esc_hex", "esc_u4", 
	"esc_U8", "__E_esc_hex_34", "__E_esc_hex_35", "directive_token", "__E_directive_36", "directive_name", "__E_directive_37", "directive_cmd", "__E___E_directive_37_38", "sep", 
	"__E___E___E_directive_37_38_39", "__E___E___E_directive_37_38_40", "__E_directive_41", "__E_directive_42", "dir_pair", "__E___E_directive_42_43", "__E___E_directive_42_44", "dir_list", "__E_dir_pair_45", "dir_arg", 
	"__E_dir_list_46", "__E_dir_list_47", "dir_alias", "tree_path", "dir_sym", "treemr_pattern", "__E_dir_arg_48", "pat_word", "__E___E_dir_arg_48_49", "pat_space", 
	"__E___E___E_dir_arg_48_49_50", "__E___E_dir_arg_48_51", "__E_tree_path_52", "__E_tree_path_53", "__E_dir_sym_54", "__E_dir_sym_55", "__E_dir_sym_56", "pat_unit", "__E_treemr_pattern_57", "__E___E_treemr_pattern_57_58", 
	"__E_treemr_pattern_59", "pat_char", "__E_pat_char_60", "comment", "__E_comment_61", "__E_comment_62", "__E_comment_63", "__N_0", "__N_1", "__N_2", 
	"__N_3", 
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
	U'?', U'+', U'*', U'~', U'!', U'<', U'(', U')', U'{', U'}', 
	U'0', U'x', U'_', U'\'', U'\\', U'"', U'a', U'b', U'f', U'n', 
	U'r', U't', U'v', U'/', U'X', U'u', U'U', U'@', U';', U'-', 
	U',', U's', U'#', U' ', U'\t', U'\r', U'\n', 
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
			9, 27, 89
		},
		.trim_terminals = true,
		.dont_trim_terminals_of = {
			15, 57, 59, 67, 68, 73, 74, 104
		},
		.to_inline = {
			{ 71 },
			{ 78 },
			{ 79 },
			{ 80 }
		},
		.inline_char_classes = true
	},
	.highlights = {
		{ "type", { "directive_name", "directive_token", "directive_cmd" } },
		{ "operator", { "alternation", "conjunction", "optional", "repeat", "none_or_repeat", "neg", "not_ahead", "ahead", "not_behind", "behind", "tree_path", "production > (\"=>\")" } },
		{ "string", { "terminal_string", "terminal_char" } },
		{ "comment", { "comment" } },
		{ "number", { "escaped_s", "escaped_c", "terminal_hex" } },
		{ "keyword", { "dir_sym", "dir_alias > (\"as\")" } },
		{ "variable", { "sym" } },
		{ "delimiter", { "production > ('.')", "directive > ('.')" } }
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
//G38:  __E_factor_14(41)    => '!' '>' term(33).
	p(NT(41), (T(13)+T(4)+NT(33)));
//G39:  not_ahead(40)        => __E_factor_14(41).
	p(NT(40), (NT(41)));
//G40:  factor(25)           => not_ahead(40).
	p(NT(25), (NT(40)));
//G41:  __E_factor_15(43)    => '>' term(33).
	p(NT(43), (T(4)+NT(33)));
//G42:  ahead(42)            => __E_factor_15(43).
	p(NT(42), (NT(43)));
//G43:  factor(25)           => ahead(42).
	p(NT(25), (NT(42)));
//G44:  __E_factor_16(45)    => '<' '!' term(33).
	p(NT(45), (T(14)+T(13)+NT(33)));
//G45:  not_behind(44)       => __E_factor_16(45).
	p(NT(44), (NT(45)));
//G46:  factor(25)           => not_behind(44).
	p(NT(25), (NT(44)));
//G47:  __E_factor_17(47)    => '<' term(33).
	p(NT(47), (T(14)+NT(33)));
//G48:  behind(46)           => __E_factor_17(47).
	p(NT(46), (NT(47)));
//G49:  factor(25)           => behind(46).
	p(NT(25), (NT(46)));
//G50:  factor(25)           => term(33).
	p(NT(25), (NT(33)));
//G51:  __E_term_18(49)      => '(' _(9) alternation(18) _(9) ')'.
	p(NT(49), (T(15)+NT(9)+NT(18)+NT(9)+T(16)));
//G52:  group(48)            => __E_term_18(49).
	p(NT(48), (NT(49)));
//G53:  term(33)             => group(48).
	p(NT(33), (NT(48)));
//G54:  __E_term_19(51)      => '[' _(9) alternation(18) _(9) ']'.
	p(NT(51), (T(1)+NT(9)+NT(18)+NT(9)+T(2)));
//G55:  optional_group(50)   => __E_term_19(51).
	p(NT(50), (NT(51)));
//G56:  term(33)             => optional_group(50).
	p(NT(33), (NT(50)));
//G57:  __E_term_20(53)      => '{' _(9) alternation(18) _(9) '}'.
	p(NT(53), (T(17)+NT(9)+NT(18)+NT(9)+T(18)));
//G58:  repeat_group(52)     => __E_term_20(53).
	p(NT(52), (NT(53)));
//G59:  term(33)             => repeat_group(52).
	p(NT(33), (NT(52)));
//G60:  term(33)             => terminal(54).
	p(NT(33), (NT(54)));
//G61:  term(33)             => sym(15).
	p(NT(33), (NT(15)));
//G62:  terminal(54)         => terminal_char(55).
	p(NT(54), (NT(55)));
//G63:  terminal(54)         => terminal_string(56).
	p(NT(54), (NT(56)));
//G64:  terminal(54)         => terminal_hex(57).
	p(NT(54), (NT(57)));
//G65:  terminal(54)         => terminal_range(58).
	p(NT(54), (NT(58)));
//G66:  terminal_range(58)   => terminal_char(55) '.' '.' terminal_char(55).
	p(NT(58), (NT(55)+T(5)+T(5)+NT(55)));
//G67:  __E_terminal_hex_21(60) => xdigit(6).
	p(NT(60), (NT(6)));
//G68:  __E___E_terminal_hex_21_22(61) => xdigit(6) xdigit(6).
	p(NT(61), (NT(6)+NT(6)));
//G69:  __E___E_terminal_hex_21_23(62) => __E___E_terminal_hex_21_22(61).
	p(NT(62), (NT(61)));
//G70:  __E___E_terminal_hex_21_23(62) => __E___E_terminal_hex_21_23(62) __E___E_terminal_hex_21_22(61).
	p(NT(62), (NT(62)+NT(61)));
//G71:  __E_terminal_hex_21(60) => __E___E_terminal_hex_21_23(62).
	p(NT(60), (NT(62)));
//G72:  hex_bytes(59)        => __E_terminal_hex_21(60).
	p(NT(59), (NT(60)));
//G73:  terminal_hex(57)     => '0' 'x' hex_bytes(59).
	p(NT(57), (T(19)+T(20)+NT(59)));
//G74:  __E_sym_24(63)       => alpha(3).
	p(NT(63), (NT(3)));
//G75:  __E_sym_24(63)       => '_'.
	p(NT(63), (T(21)));
//G76:  __E_sym_25(64)       => alnum(2).
	p(NT(64), (NT(2)));
//G77:  __E_sym_25(64)       => '_'.
	p(NT(64), (T(21)));
//G78:  __E_sym_26(65)       => null.
	p(NT(65), (nul));
//G79:  __E_sym_26(65)       => __E_sym_26(65) __E_sym_25(64).
	p(NT(65), (NT(65)+NT(64)));
//G80:  sym(15)              => __E_sym_24(63) __E_sym_26(65).
	p(NT(15), (NT(63)+NT(65)));
//G81:  __E_terminal_char_27(66) => unescaped_c(67).
	p(NT(66), (NT(67)));
//G82:  __E_terminal_char_27(66) => escaped_c(68).
	p(NT(66), (NT(68)));
//G83:  terminal_char(55)    => '\'' __E_terminal_char_27(66) '\''.
	p(NT(55), (T(22)+NT(66)+T(22)));
//G84:  __E_unescaped_c_28(69) => '\''.
	p(NT(69), (T(22)));
//G85:  __E_unescaped_c_28(69) => '\\'.
	p(NT(69), (T(23)));
//G86:  __N_0(127)           => __E_unescaped_c_28(69).
	p(NT(127), (NT(69)));
//G87:  unescaped_c(67)      => printable(5) & ~( __N_0(127) ).	 # conjunctive
	p(NT(67), (NT(5)) & ~(NT(127)));
//G88:  __E_escaped_c_29(70) => '\''.
	p(NT(70), (T(22)));
//G89:  __E_escaped_c_29(70) => escape_char(71).
	p(NT(70), (NT(71)));
//G90:  escaped_c(68)        => '\\' __E_escaped_c_29(70).
	p(NT(68), (T(23)+NT(70)));
//G91:  __E_terminal_string_30(72) => unescaped_s(73).
	p(NT(72), (NT(73)));
//G92:  __E_terminal_string_30(72) => escaped_s(74).
	p(NT(72), (NT(74)));
//G93:  __E_terminal_string_31(75) => null.
	p(NT(75), (nul));
//G94:  __E_terminal_string_31(75) => __E_terminal_string_31(75) __E_terminal_string_30(72).
	p(NT(75), (NT(75)+NT(72)));
//G95:  terminal_string(56)  => '"' __E_terminal_string_31(75) '"'.
	p(NT(56), (T(24)+NT(75)+T(24)));
//G96:  __E_unescaped_s_32(76) => '"'.
	p(NT(76), (T(24)));
//G97:  __E_unescaped_s_32(76) => '\\'.
	p(NT(76), (T(23)));
//G98:  __N_1(128)           => __E_unescaped_s_32(76).
	p(NT(128), (NT(76)));
//G99:  unescaped_s(73)      => printable(5) & ~( __N_1(128) ).	 # conjunctive
	p(NT(73), (NT(5)) & ~(NT(128)));
//G100: __E_escaped_s_33(77) => '"'.
	p(NT(77), (T(24)));
//G101: __E_escaped_s_33(77) => escape_char(71).
	p(NT(77), (NT(71)));
//G102: escaped_s(74)        => '\\' __E_escaped_s_33(77).
	p(NT(74), (T(23)+NT(77)));
//G103: escape_char(71)      => 'a'.
	p(NT(71), (T(25)));
//G104: escape_char(71)      => 'b'.
	p(NT(71), (T(26)));
//G105: escape_char(71)      => 'f'.
	p(NT(71), (T(27)));
//G106: escape_char(71)      => 'n'.
	p(NT(71), (T(28)));
//G107: escape_char(71)      => 'r'.
	p(NT(71), (T(29)));
//G108: escape_char(71)      => 't'.
	p(NT(71), (T(30)));
//G109: escape_char(71)      => 'v'.
	p(NT(71), (T(31)));
//G110: escape_char(71)      => '\\'.
	p(NT(71), (T(23)));
//G111: escape_char(71)      => '/'.
	p(NT(71), (T(32)));
//G112: escape_char(71)      => esc_hex(78).
	p(NT(71), (NT(78)));
//G113: escape_char(71)      => esc_u4(79).
	p(NT(71), (NT(79)));
//G114: escape_char(71)      => esc_U8(80).
	p(NT(71), (NT(80)));
//G115: __E_esc_hex_34(81)   => 'x'.
	p(NT(81), (T(20)));
//G116: __E_esc_hex_34(81)   => 'X'.
	p(NT(81), (T(33)));
//G117: __E_esc_hex_35(82)   => xdigit(6).
	p(NT(82), (NT(6)));
//G118: __E_esc_hex_35(82)   => null.
	p(NT(82), (nul));
//G119: esc_hex(78)          => __E_esc_hex_34(81) xdigit(6) __E_esc_hex_35(82).
	p(NT(78), (NT(81)+NT(6)+NT(82)));
//G120: esc_u4(79)           => 'u' xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	p(NT(79), (T(34)+NT(6)+NT(6)+NT(6)+NT(6)));
//G121: esc_U8(80)           => 'U' xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	p(NT(80), (T(35)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)));
//G122: directive_name(85)   => sym(15).
	p(NT(85), (NT(15)));
//G123: __E_directive_36(84) => '@' _(9) directive_name(85) _(9).
	p(NT(84), (T(36)+NT(9)+NT(85)+NT(9)));
//G124: directive_token(83)  => __E_directive_36(84).
	p(NT(83), (NT(84)));
//G125: __E___E___E_directive_37_38_39(90) => sep(89) sym(15).
	p(NT(90), (NT(89)+NT(15)));
//G126: __E___E___E_directive_37_38_40(91) => null.
	p(NT(91), (nul));
//G127: __E___E___E_directive_37_38_40(91) => __E___E___E_directive_37_38_40(91) __E___E___E_directive_37_38_39(90).
	p(NT(91), (NT(91)+NT(90)));
//G128: __E___E_directive_37_38(88) => sep(89) sym(15) __E___E___E_directive_37_38_40(91).
	p(NT(88), (NT(89)+NT(15)+NT(91)));
//G129: directive_cmd(87)    => __E___E_directive_37_38(88).
	p(NT(87), (NT(88)));
//G130: __E_directive_37(86) => directive_cmd(87).
	p(NT(86), (NT(87)));
//G131: __E_directive_41(92) => null.
	p(NT(92), (nul));
//G132: __E_directive_41(92) => __E_directive_41(92) __E_directive_37(86).
	p(NT(92), (NT(92)+NT(86)));
//G133: __E___E_directive_42_43(95) => _(9) ';' _(9) dir_pair(94).
	p(NT(95), (NT(9)+T(37)+NT(9)+NT(94)));
//G134: __E___E_directive_42_44(96) => null.
	p(NT(96), (nul));
//G135: __E___E_directive_42_44(96) => __E___E_directive_42_44(96) __E___E_directive_42_43(95).
	p(NT(96), (NT(96)+NT(95)));
//G136: __E_directive_42(93) => __(27) dir_pair(94) __E___E_directive_42_44(96).
	p(NT(93), (NT(27)+NT(94)+NT(96)));
//G137: __E_directive_42(93) => null.
	p(NT(93), (nul));
//G138: directive(12)        => directive_token(83) __E_directive_41(92) __E_directive_42(93) _(9) '.'.
	p(NT(12), (NT(83)+NT(92)+NT(93)+NT(9)+T(5)));
//G139: sep(89)              => '-'.
	p(NT(89), (T(38)));
//G140: sep(89)              => '_'.
	p(NT(89), (T(21)));
//G141: sep(89)              => __(27).
	p(NT(89), (NT(27)));
//G142: __E_dir_pair_45(98)  => _(9) ':' _(9) dir_list(97).
	p(NT(98), (NT(9)+T(8)+NT(9)+NT(97)));
//G143: __E_dir_pair_45(98)  => null.
	p(NT(98), (nul));
//G144: dir_pair(94)         => dir_list(97) __E_dir_pair_45(98).
	p(NT(94), (NT(97)+NT(98)));
//G145: __E_dir_list_46(100) => _(9) ',' _(9) dir_arg(99).
	p(NT(100), (NT(9)+T(39)+NT(9)+NT(99)));
//G146: __E_dir_list_47(101) => null.
	p(NT(101), (nul));
//G147: __E_dir_list_47(101) => __E_dir_list_47(101) __E_dir_list_46(100).
	p(NT(101), (NT(101)+NT(100)));
//G148: dir_list(97)         => dir_arg(99) __E_dir_list_47(101).
	p(NT(97), (NT(99)+NT(101)));
//G149: dir_arg(99)          => dir_alias(102).
	p(NT(99), (NT(102)));
//G150: dir_arg(99)          => tree_path(103).
	p(NT(99), (NT(103)));
//G151: dir_arg(99)          => dir_sym(104).
	p(NT(99), (NT(104)));
//G152: dir_arg(99)          => terminal_string(56).
	p(NT(99), (NT(56)));
//G153: __E___E___E_dir_arg_48_49_50(110) => pat_space(109).
	p(NT(110), (NT(109)));
//G154: __E___E___E_dir_arg_48_49_50(110) => __E___E___E_dir_arg_48_49_50(110) pat_space(109).
	p(NT(110), (NT(110)+NT(109)));
//G155: __E___E_dir_arg_48_49(108) => __E___E___E_dir_arg_48_49_50(110) pat_word(107).
	p(NT(108), (NT(110)+NT(107)));
//G156: __E___E_dir_arg_48_51(111) => __E___E_dir_arg_48_49(108).
	p(NT(111), (NT(108)));
//G157: __E___E_dir_arg_48_51(111) => __E___E_dir_arg_48_51(111) __E___E_dir_arg_48_49(108).
	p(NT(111), (NT(111)+NT(108)));
//G158: __E_dir_arg_48(106)  => pat_word(107) __E___E_dir_arg_48_51(111).
	p(NT(106), (NT(107)+NT(111)));
//G159: __N_2(129)           => __E_dir_arg_48(106).
	p(NT(129), (NT(106)));
//G160: dir_arg(99)          => treemr_pattern(105) & ~( __N_2(129) ).	 # conjunctive
	p(NT(99), (NT(105)) & ~(NT(129)));
//G161: dir_alias(102)       => dir_sym(104) __(27) 'a' 's' __(27) dir_sym(104).
	p(NT(102), (NT(104)+NT(27)+T(25)+T(40)+NT(27)+NT(104)));
//G162: pat_word(107)        => dir_sym(104).
	p(NT(107), (NT(104)));
//G163: pat_word(107)        => terminal_string(56).
	p(NT(107), (NT(56)));
//G164: __E_tree_path_52(112) => _(9) '>' _(9) dir_sym(104).
	p(NT(112), (NT(9)+T(4)+NT(9)+NT(104)));
//G165: __E_tree_path_53(113) => null.
	p(NT(113), (nul));
//G166: __E_tree_path_53(113) => __E_tree_path_53(113) __E_tree_path_52(112).
	p(NT(113), (NT(113)+NT(112)));
//G167: tree_path(103)       => dir_sym(104) _(9) '>' _(9) dir_sym(104) __E_tree_path_53(113).
	p(NT(103), (NT(104)+NT(9)+T(4)+NT(9)+NT(104)+NT(113)));
//G168: __E_dir_sym_54(114)  => alpha(3).
	p(NT(114), (NT(3)));
//G169: __E_dir_sym_54(114)  => '_'.
	p(NT(114), (T(21)));
//G170: __E_dir_sym_54(114)  => '*'.
	p(NT(114), (T(11)));
//G171: __E_dir_sym_55(115)  => alnum(2).
	p(NT(115), (NT(2)));
//G172: __E_dir_sym_55(115)  => '_'.
	p(NT(115), (T(21)));
//G173: __E_dir_sym_55(115)  => '*'.
	p(NT(115), (T(11)));
//G174: __E_dir_sym_56(116)  => null.
	p(NT(116), (nul));
//G175: __E_dir_sym_56(116)  => __E_dir_sym_56(116) __E_dir_sym_55(115).
	p(NT(116), (NT(116)+NT(115)));
//G176: dir_sym(104)         => __E_dir_sym_54(114) __E_dir_sym_56(116).
	p(NT(104), (NT(114)+NT(116)));
//G177: __E___E_treemr_pattern_57_58(119) => null.
	p(NT(119), (nul));
//G178: __E___E_treemr_pattern_57_58(119) => __E___E_treemr_pattern_57_58(119) pat_space(109).
	p(NT(119), (NT(119)+NT(109)));
//G179: __E_treemr_pattern_57(118) => __E___E_treemr_pattern_57_58(119) pat_unit(117).
	p(NT(118), (NT(119)+NT(117)));
//G180: __E_treemr_pattern_59(120) => null.
	p(NT(120), (nul));
//G181: __E_treemr_pattern_59(120) => __E_treemr_pattern_59(120) __E_treemr_pattern_57(118).
	p(NT(120), (NT(120)+NT(118)));
//G182: treemr_pattern(105)  => pat_unit(117) __E_treemr_pattern_59(120).
	p(NT(105), (NT(117)+NT(120)));
//G183: pat_unit(117)        => terminal_string(56).
	p(NT(117), (NT(56)));
//G184: pat_unit(117)        => terminal_char(55).
	p(NT(117), (NT(55)));
//G185: pat_unit(117)        => pat_char(121).
	p(NT(117), (NT(121)));
//G186: __E_pat_char_60(122) => space(4).
	p(NT(122), (NT(4)));
//G187: __E_pat_char_60(122) => ','.
	p(NT(122), (T(39)));
//G188: __E_pat_char_60(122) => '.'.
	p(NT(122), (T(5)));
//G189: __E_pat_char_60(122) => ':'.
	p(NT(122), (T(8)));
//G190: __E_pat_char_60(122) => ';'.
	p(NT(122), (T(37)));
//G191: __E_pat_char_60(122) => '#'.
	p(NT(122), (T(41)));
//G192: __E_pat_char_60(122) => '"'.
	p(NT(122), (T(24)));
//G193: __E_pat_char_60(122) => '\''.
	p(NT(122), (T(22)));
//G194: __N_3(130)           => __E_pat_char_60(122).
	p(NT(130), (NT(122)));
//G195: pat_char(121)        => printable(5) & ~( __N_3(130) ).	 # conjunctive
	p(NT(121), (NT(5)) & ~(NT(130)));
//G196: pat_space(109)       => ' '.
	p(NT(109), (T(42)));
//G197: pat_space(109)       => '\t'.
	p(NT(109), (T(43)));
//G198: _(9)                 => __(27).
	p(NT(9), (NT(27)));
//G199: _(9)                 => null.
	p(NT(9), (nul));
//G200: __(27)               => space(4).
	p(NT(27), (NT(4)));
//G201: __(27)               => comment(123).
	p(NT(27), (NT(123)));
//G202: __(27)               => __(27) space(4).
	p(NT(27), (NT(27)+NT(4)));
//G203: __(27)               => __(27) comment(123).
	p(NT(27), (NT(27)+NT(123)));
//G204: __E_comment_61(124)  => printable(5).
	p(NT(124), (NT(5)));
//G205: __E_comment_61(124)  => '\t'.
	p(NT(124), (T(43)));
//G206: __E_comment_62(125)  => null.
	p(NT(125), (nul));
//G207: __E_comment_62(125)  => __E_comment_62(125) __E_comment_61(124).
	p(NT(125), (NT(125)+NT(124)));
//G208: __E_comment_63(126)  => '\r'.
	p(NT(126), (T(44)));
//G209: __E_comment_63(126)  => '\n'.
	p(NT(126), (T(45)));
//G210: __E_comment_63(126)  => eof(1).
	p(NT(126), (NT(1)));
//G211: comment(123)         => '#' __E_comment_62(125) __E_comment_63(126).
	p(NT(123), (T(41)+NT(125)+NT(126)));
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
		not_ahead, __E_factor_14, ahead, __E_factor_15, not_behind, __E_factor_16, behind, __E_factor_17, group, __E_term_18, 
		optional_group, __E_term_19, repeat_group, __E_term_20, terminal, terminal_char, terminal_string, terminal_hex, terminal_range, hex_bytes, 
		__E_terminal_hex_21, __E___E_terminal_hex_21_22, __E___E_terminal_hex_21_23, __E_sym_24, __E_sym_25, __E_sym_26, __E_terminal_char_27, unescaped_c, escaped_c, __E_unescaped_c_28, 
		__E_escaped_c_29, escape_char, __E_terminal_string_30, unescaped_s, escaped_s, __E_terminal_string_31, __E_unescaped_s_32, __E_escaped_s_33, esc_hex, esc_u4, 
		esc_U8, __E_esc_hex_34, __E_esc_hex_35, directive_token, __E_directive_36, directive_name, __E_directive_37, directive_cmd, __E___E_directive_37_38, sep, 
		__E___E___E_directive_37_38_39, __E___E___E_directive_37_38_40, __E_directive_41, __E_directive_42, dir_pair, __E___E_directive_42_43, __E___E_directive_42_44, dir_list, __E_dir_pair_45, dir_arg, 
		__E_dir_list_46, __E_dir_list_47, dir_alias, tree_path, dir_sym, treemr_pattern, __E_dir_arg_48, pat_word, __E___E_dir_arg_48_49, pat_space, 
		__E___E___E_dir_arg_48_49_50, __E___E_dir_arg_48_51, __E_tree_path_52, __E_tree_path_53, __E_dir_sym_54, __E_dir_sym_55, __E_dir_sym_56, pat_unit, __E_treemr_pattern_57, __E___E_treemr_pattern_57_58, 
		__E_treemr_pattern_59, pat_char, __E_pat_char_60, comment, __E_comment_61, __E_comment_62, __E_comment_63, __N_0, __N_1, __N_2, 
		__N_3, 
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
	// not safe for a grammar with dynamic grow: all objects share the grammar
	static tgf_parser& thread_instance() {
		[[maybe_unused]] thread_local const bool checked =
			(assert(::idni::thread_use_ok()), true);
		thread_local tgf_parser inst;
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
