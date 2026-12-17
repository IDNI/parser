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
	"optional_group", "__E_term_19", "repeat_group", "__E_term_20", "terminal", "terminal_char", "__E_terminal_21", "icase", "terminal_string", "__E_terminal_22", 
	"terminal_hex", "terminal_range", "hex_bytes", "__E_terminal_hex_23", "__E___E_terminal_hex_23_24", "__E___E_terminal_hex_23_25", "__E_sym_26", "__E_sym_27", "__E_sym_28", "__E_sym_29", 
	"__E___E_sym_29_30", "__E___E_sym_29_31", "__E___E_sym_29_32", "__E_sym_33", "__E_terminal_char_34", "unescaped_c", "escaped_c", "__E_unescaped_c_35", "__E_escaped_c_36", "escape_char", 
	"__E_terminal_string_37", "unescaped_s", "escaped_s", "__E_terminal_string_38", "__E_unescaped_s_39", "__E_escaped_s_40", "esc_hex", "esc_u4", "esc_U8", "__E_esc_hex_41", 
	"__E_esc_hex_42", "directive_token", "__E_directive_43", "directive_name", "__E_directive_44", "directive_cmd", "__E___E_directive_44_45", "sep", "__E___E___E_directive_44_45_46", "__E___E___E_directive_44_45_47", 
	"__E_directive_48", "__E_directive_49", "dir_pair", "__E___E_directive_49_50", "__E___E_directive_49_51", "dir_list", "__E_dir_pair_52", "dir_arg", "__E_dir_list_53", "__E_dir_list_54", 
	"use_file", "dir_alias", "tree_path", "dir_sym", "treemr_pattern", "__E_dir_arg_55", "pat_word", "__E___E_dir_arg_55_56", "pat_space", "__E___E___E_dir_arg_55_56_57", 
	"__E___E_dir_arg_55_58", "__E_use_file_59", "__E___E_use_file_59_60", "use_as", "use_with", "__E_use_file_61", "__E_tree_path_62", "__E_tree_path_63", "__E_dir_sym_64", "__E_dir_sym_65", 
	"__E_dir_sym_66", "__E_dir_sym_67", "__E___E_dir_sym_67_68", "__E___E_dir_sym_67_69", "__E___E_dir_sym_67_70", "__E_dir_sym_71", "pat_unit", "__E_treemr_pattern_72", "__E___E_treemr_pattern_72_73", "__E_treemr_pattern_74", 
	"pat_char", "__E_pat_char_75", "comment", "__E_comment_76", "__E_comment_77", "__E_comment_78", "__N_0", "__N_1", "__N_2", "__N_3", 
	"__AMB__", 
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
	U'/', U'i', U'0', U'x', U'_', U'\'', U'\\', U'"', U'a', U'b', 
	U'f', U'n', U'r', U't', U'v', U'X', U'u', U'U', U'@', U';', 
	U'-', U',', U's', U'w', U'h', U'#', U' ', U'\t', U'\r', U'\n', 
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
			9, 27, 97
		},
		.trim_terminals = true,
		.dont_trim_terminals_of = {
			15, 60, 62, 75, 76, 81, 82, 113
		},
		.to_inline = {
			{ 79 },
			{ 86 },
			{ 87 },
			{ 88 }
		},
		.inline_char_classes = true
	},
	.highlights = {
		{ "type", { "directive_name", "directive_token", "directive_cmd" } },
		{ "operator", { "alternation", "conjunction", "optional", "repeat", "none_or_repeat", "neg", "not_ahead", "ahead", "not_behind", "behind", "tree_path", "production > (\"=>\")" } },
		{ "string", { "terminal_string", "terminal_char", "icase" } },
		{ "comment", { "comment" } },
		{ "number", { "escaped_s", "escaped_c", "terminal_hex" } },
		{ "keyword", { "dir_sym", "dir_alias > (\"as\")", "use_as > (\"as\")", "use_with > (\"with\")" } },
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
//G62:  __E_terminal_21(56)  => icase(57).
	p(NT(56), (NT(57)));
//G63:  __E_terminal_21(56)  => null.
	p(NT(56), (nul));
//G64:  terminal(54)         => terminal_char(55) __E_terminal_21(56).
	p(NT(54), (NT(55)+NT(56)));
//G65:  __E_terminal_22(59)  => icase(57).
	p(NT(59), (NT(57)));
//G66:  __E_terminal_22(59)  => null.
	p(NT(59), (nul));
//G67:  terminal(54)         => terminal_string(58) __E_terminal_22(59).
	p(NT(54), (NT(58)+NT(59)));
//G68:  terminal(54)         => terminal_hex(60).
	p(NT(54), (NT(60)));
//G69:  terminal(54)         => terminal_range(61).
	p(NT(54), (NT(61)));
//G70:  icase(57)            => '/' 'i'.
	p(NT(57), (T(19)+T(20)));
//G71:  terminal_range(61)   => terminal_char(55) '.' '.' terminal_char(55).
	p(NT(61), (NT(55)+T(5)+T(5)+NT(55)));
//G72:  __E_terminal_hex_23(63) => xdigit(6).
	p(NT(63), (NT(6)));
//G73:  __E___E_terminal_hex_23_24(64) => xdigit(6) xdigit(6).
	p(NT(64), (NT(6)+NT(6)));
//G74:  __E___E_terminal_hex_23_25(65) => __E___E_terminal_hex_23_24(64).
	p(NT(65), (NT(64)));
//G75:  __E___E_terminal_hex_23_25(65) => __E___E_terminal_hex_23_25(65) __E___E_terminal_hex_23_24(64).
	p(NT(65), (NT(65)+NT(64)));
//G76:  __E_terminal_hex_23(63) => __E___E_terminal_hex_23_25(65).
	p(NT(63), (NT(65)));
//G77:  hex_bytes(62)        => __E_terminal_hex_23(63).
	p(NT(62), (NT(63)));
//G78:  terminal_hex(60)     => '0' 'x' hex_bytes(62).
	p(NT(60), (T(21)+T(22)+NT(62)));
//G79:  __E_sym_26(66)       => alpha(3).
	p(NT(66), (NT(3)));
//G80:  __E_sym_26(66)       => '_'.
	p(NT(66), (T(23)));
//G81:  __E_sym_27(67)       => alnum(2).
	p(NT(67), (NT(2)));
//G82:  __E_sym_27(67)       => '_'.
	p(NT(67), (T(23)));
//G83:  __E_sym_28(68)       => null.
	p(NT(68), (nul));
//G84:  __E_sym_28(68)       => __E_sym_28(68) __E_sym_27(67).
	p(NT(68), (NT(68)+NT(67)));
//G85:  __E___E_sym_29_30(70) => alpha(3).
	p(NT(70), (NT(3)));
//G86:  __E___E_sym_29_30(70) => '_'.
	p(NT(70), (T(23)));
//G87:  __E___E_sym_29_31(71) => alnum(2).
	p(NT(71), (NT(2)));
//G88:  __E___E_sym_29_31(71) => '_'.
	p(NT(71), (T(23)));
//G89:  __E___E_sym_29_32(72) => null.
	p(NT(72), (nul));
//G90:  __E___E_sym_29_32(72) => __E___E_sym_29_32(72) __E___E_sym_29_31(71).
	p(NT(72), (NT(72)+NT(71)));
//G91:  __E_sym_29(69)       => ':' ':' __E___E_sym_29_30(70) __E___E_sym_29_32(72).
	p(NT(69), (T(8)+T(8)+NT(70)+NT(72)));
//G92:  __E_sym_33(73)       => null.
	p(NT(73), (nul));
//G93:  __E_sym_33(73)       => __E_sym_33(73) __E_sym_29(69).
	p(NT(73), (NT(73)+NT(69)));
//G94:  sym(15)              => __E_sym_26(66) __E_sym_28(68) __E_sym_33(73).
	p(NT(15), (NT(66)+NT(68)+NT(73)));
//G95:  __E_terminal_char_34(74) => unescaped_c(75).
	p(NT(74), (NT(75)));
//G96:  __E_terminal_char_34(74) => escaped_c(76).
	p(NT(74), (NT(76)));
//G97:  terminal_char(55)    => '\'' __E_terminal_char_34(74) '\''.
	p(NT(55), (T(24)+NT(74)+T(24)));
//G98:  __E_unescaped_c_35(77) => '\''.
	p(NT(77), (T(24)));
//G99:  __E_unescaped_c_35(77) => '\\'.
	p(NT(77), (T(25)));
//G100: __N_0(146)           => __E_unescaped_c_35(77).
	p(NT(146), (NT(77)));
//G101: unescaped_c(75)      => printable(5) & ~( __N_0(146) ).	 # conjunctive
	p(NT(75), (NT(5)) & ~(NT(146)));
//G102: __E_escaped_c_36(78) => '\''.
	p(NT(78), (T(24)));
//G103: __E_escaped_c_36(78) => escape_char(79).
	p(NT(78), (NT(79)));
//G104: escaped_c(76)        => '\\' __E_escaped_c_36(78).
	p(NT(76), (T(25)+NT(78)));
//G105: __E_terminal_string_37(80) => unescaped_s(81).
	p(NT(80), (NT(81)));
//G106: __E_terminal_string_37(80) => escaped_s(82).
	p(NT(80), (NT(82)));
//G107: __E_terminal_string_38(83) => null.
	p(NT(83), (nul));
//G108: __E_terminal_string_38(83) => __E_terminal_string_38(83) __E_terminal_string_37(80).
	p(NT(83), (NT(83)+NT(80)));
//G109: terminal_string(58)  => '"' __E_terminal_string_38(83) '"'.
	p(NT(58), (T(26)+NT(83)+T(26)));
//G110: __E_unescaped_s_39(84) => '"'.
	p(NT(84), (T(26)));
//G111: __E_unescaped_s_39(84) => '\\'.
	p(NT(84), (T(25)));
//G112: __N_1(147)           => __E_unescaped_s_39(84).
	p(NT(147), (NT(84)));
//G113: unescaped_s(81)      => printable(5) & ~( __N_1(147) ).	 # conjunctive
	p(NT(81), (NT(5)) & ~(NT(147)));
//G114: __E_escaped_s_40(85) => '"'.
	p(NT(85), (T(26)));
//G115: __E_escaped_s_40(85) => escape_char(79).
	p(NT(85), (NT(79)));
//G116: escaped_s(82)        => '\\' __E_escaped_s_40(85).
	p(NT(82), (T(25)+NT(85)));
//G117: escape_char(79)      => 'a'.
	p(NT(79), (T(27)));
//G118: escape_char(79)      => 'b'.
	p(NT(79), (T(28)));
//G119: escape_char(79)      => 'f'.
	p(NT(79), (T(29)));
//G120: escape_char(79)      => 'n'.
	p(NT(79), (T(30)));
//G121: escape_char(79)      => 'r'.
	p(NT(79), (T(31)));
//G122: escape_char(79)      => 't'.
	p(NT(79), (T(32)));
//G123: escape_char(79)      => 'v'.
	p(NT(79), (T(33)));
//G124: escape_char(79)      => '\\'.
	p(NT(79), (T(25)));
//G125: escape_char(79)      => '/'.
	p(NT(79), (T(19)));
//G126: escape_char(79)      => esc_hex(86).
	p(NT(79), (NT(86)));
//G127: escape_char(79)      => esc_u4(87).
	p(NT(79), (NT(87)));
//G128: escape_char(79)      => esc_U8(88).
	p(NT(79), (NT(88)));
//G129: __E_esc_hex_41(89)   => 'x'.
	p(NT(89), (T(22)));
//G130: __E_esc_hex_41(89)   => 'X'.
	p(NT(89), (T(34)));
//G131: __E_esc_hex_42(90)   => xdigit(6).
	p(NT(90), (NT(6)));
//G132: __E_esc_hex_42(90)   => null.
	p(NT(90), (nul));
//G133: esc_hex(86)          => __E_esc_hex_41(89) xdigit(6) __E_esc_hex_42(90).
	p(NT(86), (NT(89)+NT(6)+NT(90)));
//G134: esc_u4(87)           => 'u' xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	p(NT(87), (T(35)+NT(6)+NT(6)+NT(6)+NT(6)));
//G135: esc_U8(88)           => 'U' xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	p(NT(88), (T(36)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)+NT(6)));
//G136: directive_name(93)   => sym(15).
	p(NT(93), (NT(15)));
//G137: __E_directive_43(92) => '@' _(9) directive_name(93) _(9).
	p(NT(92), (T(37)+NT(9)+NT(93)+NT(9)));
//G138: directive_token(91)  => __E_directive_43(92).
	p(NT(91), (NT(92)));
//G139: __E___E___E_directive_44_45_46(98) => sep(97) sym(15).
	p(NT(98), (NT(97)+NT(15)));
//G140: __E___E___E_directive_44_45_47(99) => null.
	p(NT(99), (nul));
//G141: __E___E___E_directive_44_45_47(99) => __E___E___E_directive_44_45_47(99) __E___E___E_directive_44_45_46(98).
	p(NT(99), (NT(99)+NT(98)));
//G142: __E___E_directive_44_45(96) => sep(97) sym(15) __E___E___E_directive_44_45_47(99).
	p(NT(96), (NT(97)+NT(15)+NT(99)));
//G143: directive_cmd(95)    => __E___E_directive_44_45(96).
	p(NT(95), (NT(96)));
//G144: __E_directive_44(94) => directive_cmd(95).
	p(NT(94), (NT(95)));
//G145: __E_directive_48(100) => null.
	p(NT(100), (nul));
//G146: __E_directive_48(100) => __E_directive_48(100) __E_directive_44(94).
	p(NT(100), (NT(100)+NT(94)));
//G147: __E___E_directive_49_50(103) => _(9) ';' _(9) dir_pair(102).
	p(NT(103), (NT(9)+T(38)+NT(9)+NT(102)));
//G148: __E___E_directive_49_51(104) => null.
	p(NT(104), (nul));
//G149: __E___E_directive_49_51(104) => __E___E_directive_49_51(104) __E___E_directive_49_50(103).
	p(NT(104), (NT(104)+NT(103)));
//G150: __E_directive_49(101) => __(27) dir_pair(102) __E___E_directive_49_51(104).
	p(NT(101), (NT(27)+NT(102)+NT(104)));
//G151: __E_directive_49(101) => null.
	p(NT(101), (nul));
//G152: directive(12)        => directive_token(91) __E_directive_48(100) __E_directive_49(101) _(9) '.'.
	p(NT(12), (NT(91)+NT(100)+NT(101)+NT(9)+T(5)));
//G153: sep(97)              => '-'.
	p(NT(97), (T(39)));
//G154: sep(97)              => '_'.
	p(NT(97), (T(23)));
//G155: sep(97)              => __(27).
	p(NT(97), (NT(27)));
//G156: __E_dir_pair_52(106) => _(9) ':' _(9) dir_list(105).
	p(NT(106), (NT(9)+T(8)+NT(9)+NT(105)));
//G157: __E_dir_pair_52(106) => null.
	p(NT(106), (nul));
//G158: dir_pair(102)        => dir_list(105) __E_dir_pair_52(106).
	p(NT(102), (NT(105)+NT(106)));
//G159: __E_dir_list_53(108) => _(9) ',' _(9) dir_arg(107).
	p(NT(108), (NT(9)+T(40)+NT(9)+NT(107)));
//G160: __E_dir_list_54(109) => null.
	p(NT(109), (nul));
//G161: __E_dir_list_54(109) => __E_dir_list_54(109) __E_dir_list_53(108).
	p(NT(109), (NT(109)+NT(108)));
//G162: dir_list(105)        => dir_arg(107) __E_dir_list_54(109).
	p(NT(105), (NT(107)+NT(109)));
//G163: dir_arg(107)         => use_file(110).
	p(NT(107), (NT(110)));
//G164: dir_arg(107)         => dir_alias(111).
	p(NT(107), (NT(111)));
//G165: dir_arg(107)         => tree_path(112).
	p(NT(107), (NT(112)));
//G166: dir_arg(107)         => dir_sym(113).
	p(NT(107), (NT(113)));
//G167: dir_arg(107)         => terminal_string(58).
	p(NT(107), (NT(58)));
//G168: __E___E___E_dir_arg_55_56_57(119) => pat_space(118).
	p(NT(119), (NT(118)));
//G169: __E___E___E_dir_arg_55_56_57(119) => __E___E___E_dir_arg_55_56_57(119) pat_space(118).
	p(NT(119), (NT(119)+NT(118)));
//G170: __E___E_dir_arg_55_56(117) => __E___E___E_dir_arg_55_56_57(119) pat_word(116).
	p(NT(117), (NT(119)+NT(116)));
//G171: __E___E_dir_arg_55_58(120) => __E___E_dir_arg_55_56(117).
	p(NT(120), (NT(117)));
//G172: __E___E_dir_arg_55_58(120) => __E___E_dir_arg_55_58(120) __E___E_dir_arg_55_56(117).
	p(NT(120), (NT(120)+NT(117)));
//G173: __E_dir_arg_55(115)  => pat_word(116) __E___E_dir_arg_55_58(120).
	p(NT(115), (NT(116)+NT(120)));
//G174: __N_2(148)           => __E_dir_arg_55(115).
	p(NT(148), (NT(115)));
//G175: dir_arg(107)         => treemr_pattern(114) & ~( __N_2(148) ).	 # conjunctive
	p(NT(107), (NT(114)) & ~(NT(148)));
//G176: __E___E_use_file_59_60(122) => use_as(123).
	p(NT(122), (NT(123)));
//G177: __E___E_use_file_59_60(122) => use_with(124).
	p(NT(122), (NT(124)));
//G178: __E_use_file_59(121) => __(27) __E___E_use_file_59_60(122).
	p(NT(121), (NT(27)+NT(122)));
//G179: __E_use_file_61(125) => __E_use_file_59(121).
	p(NT(125), (NT(121)));
//G180: __E_use_file_61(125) => __E_use_file_61(125) __E_use_file_59(121).
	p(NT(125), (NT(125)+NT(121)));
//G181: use_file(110)        => terminal_string(58) __E_use_file_61(125).
	p(NT(110), (NT(58)+NT(125)));
//G182: use_as(123)          => 'a' 's' __(27) dir_sym(113).
	p(NT(123), (T(27)+T(41)+NT(27)+NT(113)));
//G183: use_with(124)        => 'w' 'i' 't' 'h' __(27) dir_alias(111).
	p(NT(124), (T(42)+T(20)+T(32)+T(43)+NT(27)+NT(111)));
//G184: dir_alias(111)       => dir_sym(113) __(27) 'a' 's' __(27) dir_sym(113).
	p(NT(111), (NT(113)+NT(27)+T(27)+T(41)+NT(27)+NT(113)));
//G185: pat_word(116)        => dir_sym(113).
	p(NT(116), (NT(113)));
//G186: pat_word(116)        => terminal_string(58).
	p(NT(116), (NT(58)));
//G187: __E_tree_path_62(126) => _(9) '>' _(9) dir_sym(113).
	p(NT(126), (NT(9)+T(4)+NT(9)+NT(113)));
//G188: __E_tree_path_63(127) => null.
	p(NT(127), (nul));
//G189: __E_tree_path_63(127) => __E_tree_path_63(127) __E_tree_path_62(126).
	p(NT(127), (NT(127)+NT(126)));
//G190: tree_path(112)       => dir_sym(113) _(9) '>' _(9) dir_sym(113) __E_tree_path_63(127).
	p(NT(112), (NT(113)+NT(9)+T(4)+NT(9)+NT(113)+NT(127)));
//G191: __E_dir_sym_64(128)  => alpha(3).
	p(NT(128), (NT(3)));
//G192: __E_dir_sym_64(128)  => '_'.
	p(NT(128), (T(23)));
//G193: __E_dir_sym_64(128)  => '*'.
	p(NT(128), (T(11)));
//G194: __E_dir_sym_65(129)  => alnum(2).
	p(NT(129), (NT(2)));
//G195: __E_dir_sym_65(129)  => '_'.
	p(NT(129), (T(23)));
//G196: __E_dir_sym_65(129)  => '*'.
	p(NT(129), (T(11)));
//G197: __E_dir_sym_66(130)  => null.
	p(NT(130), (nul));
//G198: __E_dir_sym_66(130)  => __E_dir_sym_66(130) __E_dir_sym_65(129).
	p(NT(130), (NT(130)+NT(129)));
//G199: __E___E_dir_sym_67_68(132) => alpha(3).
	p(NT(132), (NT(3)));
//G200: __E___E_dir_sym_67_68(132) => '_'.
	p(NT(132), (T(23)));
//G201: __E___E_dir_sym_67_69(133) => alnum(2).
	p(NT(133), (NT(2)));
//G202: __E___E_dir_sym_67_69(133) => '_'.
	p(NT(133), (T(23)));
//G203: __E___E_dir_sym_67_70(134) => null.
	p(NT(134), (nul));
//G204: __E___E_dir_sym_67_70(134) => __E___E_dir_sym_67_70(134) __E___E_dir_sym_67_69(133).
	p(NT(134), (NT(134)+NT(133)));
//G205: __E_dir_sym_67(131)  => ':' ':' __E___E_dir_sym_67_68(132) __E___E_dir_sym_67_70(134).
	p(NT(131), (T(8)+T(8)+NT(132)+NT(134)));
//G206: __E_dir_sym_71(135)  => null.
	p(NT(135), (nul));
//G207: __E_dir_sym_71(135)  => __E_dir_sym_71(135) __E_dir_sym_67(131).
	p(NT(135), (NT(135)+NT(131)));
//G208: dir_sym(113)         => __E_dir_sym_64(128) __E_dir_sym_66(130) __E_dir_sym_71(135).
	p(NT(113), (NT(128)+NT(130)+NT(135)));
//G209: __E___E_treemr_pattern_72_73(138) => null.
	p(NT(138), (nul));
//G210: __E___E_treemr_pattern_72_73(138) => __E___E_treemr_pattern_72_73(138) pat_space(118).
	p(NT(138), (NT(138)+NT(118)));
//G211: __E_treemr_pattern_72(137) => __E___E_treemr_pattern_72_73(138) pat_unit(136).
	p(NT(137), (NT(138)+NT(136)));
//G212: __E_treemr_pattern_74(139) => null.
	p(NT(139), (nul));
//G213: __E_treemr_pattern_74(139) => __E_treemr_pattern_74(139) __E_treemr_pattern_72(137).
	p(NT(139), (NT(139)+NT(137)));
//G214: treemr_pattern(114)  => pat_unit(136) __E_treemr_pattern_74(139).
	p(NT(114), (NT(136)+NT(139)));
//G215: pat_unit(136)        => terminal_string(58).
	p(NT(136), (NT(58)));
//G216: pat_unit(136)        => terminal_char(55).
	p(NT(136), (NT(55)));
//G217: pat_unit(136)        => pat_char(140).
	p(NT(136), (NT(140)));
//G218: __E_pat_char_75(141) => space(4).
	p(NT(141), (NT(4)));
//G219: __E_pat_char_75(141) => ','.
	p(NT(141), (T(40)));
//G220: __E_pat_char_75(141) => '.'.
	p(NT(141), (T(5)));
//G221: __E_pat_char_75(141) => ':'.
	p(NT(141), (T(8)));
//G222: __E_pat_char_75(141) => ';'.
	p(NT(141), (T(38)));
//G223: __E_pat_char_75(141) => '#'.
	p(NT(141), (T(44)));
//G224: __E_pat_char_75(141) => '"'.
	p(NT(141), (T(26)));
//G225: __E_pat_char_75(141) => '\''.
	p(NT(141), (T(24)));
//G226: __N_3(149)           => __E_pat_char_75(141).
	p(NT(149), (NT(141)));
//G227: pat_char(140)        => printable(5) & ~( __N_3(149) ).	 # conjunctive
	p(NT(140), (NT(5)) & ~(NT(149)));
//G228: pat_space(118)       => ' '.
	p(NT(118), (T(45)));
//G229: pat_space(118)       => '\t'.
	p(NT(118), (T(46)));
//G230: _(9)                 => __(27).
	p(NT(9), (NT(27)));
//G231: _(9)                 => null.
	p(NT(9), (nul));
//G232: __(27)               => space(4).
	p(NT(27), (NT(4)));
//G233: __(27)               => comment(142).
	p(NT(27), (NT(142)));
//G234: __(27)               => __(27) space(4).
	p(NT(27), (NT(27)+NT(4)));
//G235: __(27)               => __(27) comment(142).
	p(NT(27), (NT(27)+NT(142)));
//G236: __E_comment_76(143)  => printable(5).
	p(NT(143), (NT(5)));
//G237: __E_comment_76(143)  => '\t'.
	p(NT(143), (T(46)));
//G238: __E_comment_77(144)  => null.
	p(NT(144), (nul));
//G239: __E_comment_77(144)  => __E_comment_77(144) __E_comment_76(143).
	p(NT(144), (NT(144)+NT(143)));
//G240: __E_comment_78(145)  => '\r'.
	p(NT(145), (T(47)));
//G241: __E_comment_78(145)  => '\n'.
	p(NT(145), (T(48)));
//G242: __E_comment_78(145)  => eof(1).
	p(NT(145), (NT(1)));
//G243: comment(142)         => '#' __E_comment_77(144) __E_comment_78(145).
	p(NT(142), (T(44)+NT(144)+NT(145)));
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

} // namespace tgf_parser_data

struct tgf_parser_nonterminals {
	enum nonterminal {
		nul, eof, alnum, alpha, space, printable, xdigit, start, __E_start_0, _, 
		statement, __E_start_1, directive, production, start_statement, sym, __E_production_2, production_guard, alternation, conjunction, 
		__E_alternation_3, __E_alternation_4, concatenation, __E_conjunction_5, __E_conjunction_6, factor, __E_concatenation_7, __, __E_concatenation_8, shorthand_rule, 
		__E_factor_9, optional, __E_factor_10, term, repeat, __E_factor_11, none_or_repeat, __E_factor_12, neg, __E_factor_13, 
		not_ahead, __E_factor_14, ahead, __E_factor_15, not_behind, __E_factor_16, behind, __E_factor_17, group, __E_term_18, 
		optional_group, __E_term_19, repeat_group, __E_term_20, terminal, terminal_char, __E_terminal_21, icase, terminal_string, __E_terminal_22, 
		terminal_hex, terminal_range, hex_bytes, __E_terminal_hex_23, __E___E_terminal_hex_23_24, __E___E_terminal_hex_23_25, __E_sym_26, __E_sym_27, __E_sym_28, __E_sym_29, 
		__E___E_sym_29_30, __E___E_sym_29_31, __E___E_sym_29_32, __E_sym_33, __E_terminal_char_34, unescaped_c, escaped_c, __E_unescaped_c_35, __E_escaped_c_36, escape_char, 
		__E_terminal_string_37, unescaped_s, escaped_s, __E_terminal_string_38, __E_unescaped_s_39, __E_escaped_s_40, esc_hex, esc_u4, esc_U8, __E_esc_hex_41, 
		__E_esc_hex_42, directive_token, __E_directive_43, directive_name, __E_directive_44, directive_cmd, __E___E_directive_44_45, sep, __E___E___E_directive_44_45_46, __E___E___E_directive_44_45_47, 
		__E_directive_48, __E_directive_49, dir_pair, __E___E_directive_49_50, __E___E_directive_49_51, dir_list, __E_dir_pair_52, dir_arg, __E_dir_list_53, __E_dir_list_54, 
		use_file, dir_alias, tree_path, dir_sym, treemr_pattern, __E_dir_arg_55, pat_word, __E___E_dir_arg_55_56, pat_space, __E___E___E_dir_arg_55_56_57, 
		__E___E_dir_arg_55_58, __E_use_file_59, __E___E_use_file_59_60, use_as, use_with, __E_use_file_61, __E_tree_path_62, __E_tree_path_63, __E_dir_sym_64, __E_dir_sym_65, 
		__E_dir_sym_66, __E_dir_sym_67, __E___E_dir_sym_67_68, __E___E_dir_sym_67_69, __E___E_dir_sym_67_70, __E_dir_sym_71, pat_unit, __E_treemr_pattern_72, __E___E_treemr_pattern_72_73, __E_treemr_pattern_74, 
		pat_char, __E_pat_char_75, comment, __E_comment_76, __E_comment_77, __E_comment_78, __N_0, __N_1, __N_2, __N_3, 
		__AMB__, 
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
	// each thread owns its grammar, because a parse writes into it
	static tgf_parser& thread_instance() {
		[[maybe_unused]] thread_local const bool checked =
			(assert(::idni::thread_use_ok()), true);
		thread_local tgf_parser inst(
			tgf_parser_data::make_thread_grammar());
		return inst;
	}
	tgf_parser() : idni::parser<char_type, terminal_type>(
		tgf_parser_data::grammar(),
		tgf_parser_data::make_parser_options()) {}
	explicit tgf_parser(std::shared_ptr<
		::idni::grammar<char_type, terminal_type>> g)
		: idni::parser<char_type, terminal_type>(std::move(g),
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
