// This file is generated from a file src/format/tgf/tgf.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
// The grammar table is data here, so it is compiled once, not per TU.
//
#include "prod_table.h"

namespace tgf_parser_data {

#ifndef TAU_PARSER_BUILD_HEADER_ONLY
namespace {

const std::uint32_t cells[] = {
//G0:   __E_start_0(8)       => _(9) statement(10).
	8, 0, 1,  0, 2, 36, 40,
//G1:   __E_start_1(11)      => null.
	11, 0, 1,  0, 1, 2,
//G2:   __E_start_1(11)      => __E_start_1(11) __E_start_0(8).
	11, 0, 1,  0, 2, 44, 32,
//G3:   start(7)             => __E_start_1(11) _(9).
	7, 0, 1,  0, 2, 44, 36,
//G4:   statement(10)        => directive(12).
	10, 0, 1,  0, 1, 48,
//G5:   statement(10)        => production(13).
	10, 0, 1,  0, 1, 52,
//G6:   start_statement(14)  => _(9) statement(10) _(9).
	14, 0, 1,  0, 3, 36, 40, 36,
//G7:   production_guard(17) => sym(15).
	17, 0, 1,  0, 1, 60,
//G8:   __E_production_2(16) => _(9) '[' _(9) production_guard(17) _(9) ']'.
	16, 0, 1,  0, 6, 36, 5, 36, 68, 36, 9,
//G9:   __E_production_2(16) => null.
	16, 0, 1,  0, 1, 2,
//G10:  production(13)       => sym(15) __E_production_2(16) _(9) '=' '>' _(9) alternation(18) _(9) '.'.
	13, 0, 1,  0, 9, 60, 64, 36, 13, 17, 36, 72, 36, 21,
//G11:  __E_alternation_3(20) => _(9) '|' _(9) conjunction(19).
	20, 0, 1,  0, 4, 36, 25, 36, 76,
//G12:  __E_alternation_4(21) => null.
	21, 0, 1,  0, 1, 2,
//G13:  __E_alternation_4(21) => __E_alternation_4(21) __E_alternation_3(20).
	21, 0, 1,  0, 2, 84, 80,
//G14:  alternation(18)      => conjunction(19) __E_alternation_4(21).
	18, 0, 1,  0, 2, 76, 84,
//G15:  __E_conjunction_5(23) => _(9) '&' _(9) concatenation(22).
	23, 0, 1,  0, 4, 36, 29, 36, 88,
//G16:  __E_conjunction_6(24) => null.
	24, 0, 1,  0, 1, 2,
//G17:  __E_conjunction_6(24) => __E_conjunction_6(24) __E_conjunction_5(23).
	24, 0, 1,  0, 2, 96, 92,
//G18:  conjunction(19)      => concatenation(22) __E_conjunction_6(24).
	19, 0, 1,  0, 2, 88, 96,
//G19:  __E_concatenation_7(26) => __(27) factor(25).
	26, 0, 1,  0, 2, 108, 100,
//G20:  __E_concatenation_8(28) => null.
	28, 0, 1,  0, 1, 2,
//G21:  __E_concatenation_8(28) => __E_concatenation_8(28) __E_concatenation_7(26).
	28, 0, 1,  0, 2, 112, 104,
//G22:  concatenation(22)    => factor(25) __E_concatenation_8(28).
	22, 0, 1,  0, 2, 100, 112,
//G23:  __E_factor_9(30)     => factor(25) _(9) ':' sym(15).
	30, 0, 1,  0, 4, 100, 36, 33, 60,
//G24:  shorthand_rule(29)   => __E_factor_9(30).
	29, 0, 1,  0, 1, 120,
//G25:  factor(25)           => shorthand_rule(29).
	25, 0, 1,  0, 1, 116,
//G26:  __E_factor_10(32)    => term(33) '?'.
	32, 0, 1,  0, 2, 132, 37,
//G27:  optional(31)         => __E_factor_10(32).
	31, 0, 1,  0, 1, 128,
//G28:  factor(25)           => optional(31).
	25, 0, 1,  0, 1, 124,
//G29:  __E_factor_11(35)    => term(33) '+'.
	35, 0, 1,  0, 2, 132, 41,
//G30:  repeat(34)           => __E_factor_11(35).
	34, 0, 1,  0, 1, 140,
//G31:  factor(25)           => repeat(34).
	25, 0, 1,  0, 1, 136,
//G32:  __E_factor_12(37)    => term(33) '*'.
	37, 0, 1,  0, 2, 132, 45,
//G33:  none_or_repeat(36)   => __E_factor_12(37).
	36, 0, 1,  0, 1, 148,
//G34:  factor(25)           => none_or_repeat(36).
	25, 0, 1,  0, 1, 144,
//G35:  __E_factor_13(39)    => '~' term(33).
	39, 0, 1,  0, 2, 49, 132,
//G36:  neg(38)              => __E_factor_13(39).
	38, 0, 1,  0, 1, 156,
//G37:  factor(25)           => neg(38).
	25, 0, 1,  0, 1, 152,
//G38:  __E_factor_14(41)    => '!' '>' term(33).
	41, 0, 1,  0, 3, 53, 17, 132,
//G39:  not_ahead(40)        => __E_factor_14(41).
	40, 0, 1,  0, 1, 164,
//G40:  factor(25)           => not_ahead(40).
	25, 0, 1,  0, 1, 160,
//G41:  __E_factor_15(43)    => '>' term(33).
	43, 0, 1,  0, 2, 17, 132,
//G42:  ahead(42)            => __E_factor_15(43).
	42, 0, 1,  0, 1, 172,
//G43:  factor(25)           => ahead(42).
	25, 0, 1,  0, 1, 168,
//G44:  __E_factor_16(45)    => '<' '!' term(33).
	45, 0, 1,  0, 3, 57, 53, 132,
//G45:  not_behind(44)       => __E_factor_16(45).
	44, 0, 1,  0, 1, 180,
//G46:  factor(25)           => not_behind(44).
	25, 0, 1,  0, 1, 176,
//G47:  __E_factor_17(47)    => '<' term(33).
	47, 0, 1,  0, 2, 57, 132,
//G48:  behind(46)           => __E_factor_17(47).
	46, 0, 1,  0, 1, 188,
//G49:  factor(25)           => behind(46).
	25, 0, 1,  0, 1, 184,
//G50:  factor(25)           => term(33).
	25, 0, 1,  0, 1, 132,
//G51:  __E_term_18(49)      => '(' _(9) alternation(18) _(9) ')'.
	49, 0, 1,  0, 5, 61, 36, 72, 36, 65,
//G52:  group(48)            => __E_term_18(49).
	48, 0, 1,  0, 1, 196,
//G53:  term(33)             => group(48).
	33, 0, 1,  0, 1, 192,
//G54:  __E_term_19(51)      => '[' _(9) alternation(18) _(9) ']'.
	51, 0, 1,  0, 5, 5, 36, 72, 36, 9,
//G55:  optional_group(50)   => __E_term_19(51).
	50, 0, 1,  0, 1, 204,
//G56:  term(33)             => optional_group(50).
	33, 0, 1,  0, 1, 200,
//G57:  __E_term_20(53)      => '{' _(9) alternation(18) _(9) '}'.
	53, 0, 1,  0, 5, 69, 36, 72, 36, 73,
//G58:  repeat_group(52)     => __E_term_20(53).
	52, 0, 1,  0, 1, 212,
//G59:  term(33)             => repeat_group(52).
	33, 0, 1,  0, 1, 208,
//G60:  term(33)             => terminal(54).
	33, 0, 1,  0, 1, 216,
//G61:  term(33)             => sym(15).
	33, 0, 1,  0, 1, 60,
//G62:  __E_terminal_21(56)  => icase(57).
	56, 0, 1,  0, 1, 228,
//G63:  __E_terminal_21(56)  => null.
	56, 0, 1,  0, 1, 2,
//G64:  terminal(54)         => terminal_char(55) __E_terminal_21(56).
	54, 0, 1,  0, 2, 220, 224,
//G65:  __E_terminal_22(59)  => icase(57).
	59, 0, 1,  0, 1, 228,
//G66:  __E_terminal_22(59)  => null.
	59, 0, 1,  0, 1, 2,
//G67:  terminal(54)         => terminal_string(58) __E_terminal_22(59).
	54, 0, 1,  0, 2, 232, 236,
//G68:  terminal(54)         => terminal_hex(60).
	54, 0, 1,  0, 1, 240,
//G69:  terminal(54)         => terminal_range(61).
	54, 0, 1,  0, 1, 244,
//G70:  icase(57)            => '/' 'i'.
	57, 0, 1,  0, 2, 77, 81,
//G71:  terminal_range(61)   => terminal_char(55) '.' '.' terminal_char(55).
	61, 0, 1,  0, 4, 220, 21, 21, 220,
//G72:  __E_terminal_hex_23(63) => xdigit(6).
	63, 0, 1,  0, 1, 24,
//G73:  __E___E_terminal_hex_23_24(64) => xdigit(6) xdigit(6).
	64, 0, 1,  0, 2, 24, 24,
//G74:  __E___E_terminal_hex_23_25(65) => __E___E_terminal_hex_23_24(64).
	65, 0, 1,  0, 1, 256,
//G75:  __E___E_terminal_hex_23_25(65) => __E___E_terminal_hex_23_25(65) __E___E_terminal_hex_23_24(64).
	65, 0, 1,  0, 2, 260, 256,
//G76:  __E_terminal_hex_23(63) => __E___E_terminal_hex_23_25(65).
	63, 0, 1,  0, 1, 260,
//G77:  hex_bytes(62)        => __E_terminal_hex_23(63).
	62, 0, 1,  0, 1, 252,
//G78:  terminal_hex(60)     => '0' 'x' hex_bytes(62).
	60, 0, 1,  0, 3, 85, 89, 248,
//G79:  __E_sym_26(66)       => alpha(3).
	66, 0, 1,  0, 1, 12,
//G80:  __E_sym_26(66)       => '_'.
	66, 0, 1,  0, 1, 93,
//G81:  __E_sym_27(67)       => alnum(2).
	67, 0, 1,  0, 1, 8,
//G82:  __E_sym_27(67)       => '_'.
	67, 0, 1,  0, 1, 93,
//G83:  __E_sym_28(68)       => null.
	68, 0, 1,  0, 1, 2,
//G84:  __E_sym_28(68)       => __E_sym_28(68) __E_sym_27(67).
	68, 0, 1,  0, 2, 272, 268,
//G85:  sym(15)              => __E_sym_26(66) __E_sym_28(68).
	15, 0, 1,  0, 2, 264, 272,
//G86:  __E_terminal_char_29(69) => unescaped_c(70).
	69, 0, 1,  0, 1, 280,
//G87:  __E_terminal_char_29(69) => escaped_c(71).
	69, 0, 1,  0, 1, 284,
//G88:  terminal_char(55)    => '\'' __E_terminal_char_29(69) '\''.
	55, 0, 1,  0, 3, 97, 276, 97,
//G89:  __E_unescaped_c_30(72) => '\''.
	72, 0, 1,  0, 1, 97,
//G90:  __E_unescaped_c_30(72) => '\\'.
	72, 0, 1,  0, 1, 101,
//G91:  __N_0(130)           => __E_unescaped_c_30(72).
	130, 0, 1,  0, 1, 288,
//G92:  unescaped_c(70)      => printable(5) & ~( __N_0(130) ).	 # conjunctive
	70, 0, 2,  0, 1, 20,  1, 1, 520,
//G93:  __E_escaped_c_31(73) => '\''.
	73, 0, 1,  0, 1, 97,
//G94:  __E_escaped_c_31(73) => escape_char(74).
	73, 0, 1,  0, 1, 296,
//G95:  escaped_c(71)        => '\\' __E_escaped_c_31(73).
	71, 0, 1,  0, 2, 101, 292,
//G96:  __E_terminal_string_32(75) => unescaped_s(76).
	75, 0, 1,  0, 1, 304,
//G97:  __E_terminal_string_32(75) => escaped_s(77).
	75, 0, 1,  0, 1, 308,
//G98:  __E_terminal_string_33(78) => null.
	78, 0, 1,  0, 1, 2,
//G99:  __E_terminal_string_33(78) => __E_terminal_string_33(78) __E_terminal_string_32(75).
	78, 0, 1,  0, 2, 312, 300,
//G100: terminal_string(58)  => '"' __E_terminal_string_33(78) '"'.
	58, 0, 1,  0, 3, 105, 312, 105,
//G101: __E_unescaped_s_34(79) => '"'.
	79, 0, 1,  0, 1, 105,
//G102: __E_unescaped_s_34(79) => '\\'.
	79, 0, 1,  0, 1, 101,
//G103: __N_1(131)           => __E_unescaped_s_34(79).
	131, 0, 1,  0, 1, 316,
//G104: unescaped_s(76)      => printable(5) & ~( __N_1(131) ).	 # conjunctive
	76, 0, 2,  0, 1, 20,  1, 1, 524,
//G105: __E_escaped_s_35(80) => '"'.
	80, 0, 1,  0, 1, 105,
//G106: __E_escaped_s_35(80) => escape_char(74).
	80, 0, 1,  0, 1, 296,
//G107: escaped_s(77)        => '\\' __E_escaped_s_35(80).
	77, 0, 1,  0, 2, 101, 320,
//G108: escape_char(74)      => 'a'.
	74, 0, 1,  0, 1, 109,
//G109: escape_char(74)      => 'b'.
	74, 0, 1,  0, 1, 113,
//G110: escape_char(74)      => 'f'.
	74, 0, 1,  0, 1, 117,
//G111: escape_char(74)      => 'n'.
	74, 0, 1,  0, 1, 121,
//G112: escape_char(74)      => 'r'.
	74, 0, 1,  0, 1, 125,
//G113: escape_char(74)      => 't'.
	74, 0, 1,  0, 1, 129,
//G114: escape_char(74)      => 'v'.
	74, 0, 1,  0, 1, 133,
//G115: escape_char(74)      => '\\'.
	74, 0, 1,  0, 1, 101,
//G116: escape_char(74)      => '/'.
	74, 0, 1,  0, 1, 77,
//G117: escape_char(74)      => esc_hex(81).
	74, 0, 1,  0, 1, 324,
//G118: escape_char(74)      => esc_u4(82).
	74, 0, 1,  0, 1, 328,
//G119: escape_char(74)      => esc_U8(83).
	74, 0, 1,  0, 1, 332,
//G120: __E_esc_hex_36(84)   => 'x'.
	84, 0, 1,  0, 1, 89,
//G121: __E_esc_hex_36(84)   => 'X'.
	84, 0, 1,  0, 1, 137,
//G122: __E_esc_hex_37(85)   => xdigit(6).
	85, 0, 1,  0, 1, 24,
//G123: __E_esc_hex_37(85)   => null.
	85, 0, 1,  0, 1, 2,
//G124: esc_hex(81)          => __E_esc_hex_36(84) xdigit(6) __E_esc_hex_37(85).
	81, 0, 1,  0, 3, 336, 24, 340,
//G125: esc_u4(82)           => 'u' xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	82, 0, 1,  0, 5, 141, 24, 24, 24, 24,
//G126: esc_U8(83)           => 'U' xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	83, 0, 1,  0, 9, 145, 24, 24, 24, 24, 24, 24, 24, 24,
//G127: directive_name(88)   => sym(15).
	88, 0, 1,  0, 1, 60,
//G128: __E_directive_38(87) => '@' _(9) directive_name(88) _(9).
	87, 0, 1,  0, 4, 149, 36, 352, 36,
//G129: directive_token(86)  => __E_directive_38(87).
	86, 0, 1,  0, 1, 348,
//G130: __E___E___E_directive_39_40_41(93) => sep(92) sym(15).
	93, 0, 1,  0, 2, 368, 60,
//G131: __E___E___E_directive_39_40_42(94) => null.
	94, 0, 1,  0, 1, 2,
//G132: __E___E___E_directive_39_40_42(94) => __E___E___E_directive_39_40_42(94) __E___E___E_directive_39_40_41(93).
	94, 0, 1,  0, 2, 376, 372,
//G133: __E___E_directive_39_40(91) => sep(92) sym(15) __E___E___E_directive_39_40_42(94).
	91, 0, 1,  0, 3, 368, 60, 376,
//G134: directive_cmd(90)    => __E___E_directive_39_40(91).
	90, 0, 1,  0, 1, 364,
//G135: __E_directive_39(89) => directive_cmd(90).
	89, 0, 1,  0, 1, 360,
//G136: __E_directive_43(95) => null.
	95, 0, 1,  0, 1, 2,
//G137: __E_directive_43(95) => __E_directive_43(95) __E_directive_39(89).
	95, 0, 1,  0, 2, 380, 356,
//G138: __E___E_directive_44_45(98) => _(9) ';' _(9) dir_pair(97).
	98, 0, 1,  0, 4, 36, 153, 36, 388,
//G139: __E___E_directive_44_46(99) => null.
	99, 0, 1,  0, 1, 2,
//G140: __E___E_directive_44_46(99) => __E___E_directive_44_46(99) __E___E_directive_44_45(98).
	99, 0, 1,  0, 2, 396, 392,
//G141: __E_directive_44(96) => __(27) dir_pair(97) __E___E_directive_44_46(99).
	96, 0, 1,  0, 3, 108, 388, 396,
//G142: __E_directive_44(96) => null.
	96, 0, 1,  0, 1, 2,
//G143: directive(12)        => directive_token(86) __E_directive_43(95) __E_directive_44(96) _(9) '.'.
	12, 0, 1,  0, 5, 344, 380, 384, 36, 21,
//G144: sep(92)              => '-'.
	92, 0, 1,  0, 1, 157,
//G145: sep(92)              => '_'.
	92, 0, 1,  0, 1, 93,
//G146: sep(92)              => __(27).
	92, 0, 1,  0, 1, 108,
//G147: __E_dir_pair_47(101) => _(9) ':' _(9) dir_list(100).
	101, 0, 1,  0, 4, 36, 33, 36, 400,
//G148: __E_dir_pair_47(101) => null.
	101, 0, 1,  0, 1, 2,
//G149: dir_pair(97)         => dir_list(100) __E_dir_pair_47(101).
	97, 0, 1,  0, 2, 400, 404,
//G150: __E_dir_list_48(103) => _(9) ',' _(9) dir_arg(102).
	103, 0, 1,  0, 4, 36, 161, 36, 408,
//G151: __E_dir_list_49(104) => null.
	104, 0, 1,  0, 1, 2,
//G152: __E_dir_list_49(104) => __E_dir_list_49(104) __E_dir_list_48(103).
	104, 0, 1,  0, 2, 416, 412,
//G153: dir_list(100)        => dir_arg(102) __E_dir_list_49(104).
	100, 0, 1,  0, 2, 408, 416,
//G154: dir_arg(102)         => dir_alias(105).
	102, 0, 1,  0, 1, 420,
//G155: dir_arg(102)         => tree_path(106).
	102, 0, 1,  0, 1, 424,
//G156: dir_arg(102)         => dir_sym(107).
	102, 0, 1,  0, 1, 428,
//G157: dir_arg(102)         => terminal_string(58).
	102, 0, 1,  0, 1, 232,
//G158: __E___E___E_dir_arg_50_51_52(113) => pat_space(112).
	113, 0, 1,  0, 1, 448,
//G159: __E___E___E_dir_arg_50_51_52(113) => __E___E___E_dir_arg_50_51_52(113) pat_space(112).
	113, 0, 1,  0, 2, 452, 448,
//G160: __E___E_dir_arg_50_51(111) => __E___E___E_dir_arg_50_51_52(113) pat_word(110).
	111, 0, 1,  0, 2, 452, 440,
//G161: __E___E_dir_arg_50_53(114) => __E___E_dir_arg_50_51(111).
	114, 0, 1,  0, 1, 444,
//G162: __E___E_dir_arg_50_53(114) => __E___E_dir_arg_50_53(114) __E___E_dir_arg_50_51(111).
	114, 0, 1,  0, 2, 456, 444,
//G163: __E_dir_arg_50(109)  => pat_word(110) __E___E_dir_arg_50_53(114).
	109, 0, 1,  0, 2, 440, 456,
//G164: __N_2(132)           => __E_dir_arg_50(109).
	132, 0, 1,  0, 1, 436,
//G165: dir_arg(102)         => treemr_pattern(108) & ~( __N_2(132) ).	 # conjunctive
	102, 0, 2,  0, 1, 432,  1, 1, 528,
//G166: dir_alias(105)       => dir_sym(107) __(27) 'a' 's' __(27) dir_sym(107).
	105, 0, 1,  0, 6, 428, 108, 109, 165, 108, 428,
//G167: pat_word(110)        => dir_sym(107).
	110, 0, 1,  0, 1, 428,
//G168: pat_word(110)        => terminal_string(58).
	110, 0, 1,  0, 1, 232,
//G169: __E_tree_path_54(115) => _(9) '>' _(9) dir_sym(107).
	115, 0, 1,  0, 4, 36, 17, 36, 428,
//G170: __E_tree_path_55(116) => null.
	116, 0, 1,  0, 1, 2,
//G171: __E_tree_path_55(116) => __E_tree_path_55(116) __E_tree_path_54(115).
	116, 0, 1,  0, 2, 464, 460,
//G172: tree_path(106)       => dir_sym(107) _(9) '>' _(9) dir_sym(107) __E_tree_path_55(116).
	106, 0, 1,  0, 6, 428, 36, 17, 36, 428, 464,
//G173: __E_dir_sym_56(117)  => alpha(3).
	117, 0, 1,  0, 1, 12,
//G174: __E_dir_sym_56(117)  => '_'.
	117, 0, 1,  0, 1, 93,
//G175: __E_dir_sym_56(117)  => '*'.
	117, 0, 1,  0, 1, 45,
//G176: __E_dir_sym_57(118)  => alnum(2).
	118, 0, 1,  0, 1, 8,
//G177: __E_dir_sym_57(118)  => '_'.
	118, 0, 1,  0, 1, 93,
//G178: __E_dir_sym_57(118)  => '*'.
	118, 0, 1,  0, 1, 45,
//G179: __E_dir_sym_58(119)  => null.
	119, 0, 1,  0, 1, 2,
//G180: __E_dir_sym_58(119)  => __E_dir_sym_58(119) __E_dir_sym_57(118).
	119, 0, 1,  0, 2, 476, 472,
//G181: dir_sym(107)         => __E_dir_sym_56(117) __E_dir_sym_58(119).
	107, 0, 1,  0, 2, 468, 476,
//G182: __E___E_treemr_pattern_59_60(122) => null.
	122, 0, 1,  0, 1, 2,
//G183: __E___E_treemr_pattern_59_60(122) => __E___E_treemr_pattern_59_60(122) pat_space(112).
	122, 0, 1,  0, 2, 488, 448,
//G184: __E_treemr_pattern_59(121) => __E___E_treemr_pattern_59_60(122) pat_unit(120).
	121, 0, 1,  0, 2, 488, 480,
//G185: __E_treemr_pattern_61(123) => null.
	123, 0, 1,  0, 1, 2,
//G186: __E_treemr_pattern_61(123) => __E_treemr_pattern_61(123) __E_treemr_pattern_59(121).
	123, 0, 1,  0, 2, 492, 484,
//G187: treemr_pattern(108)  => pat_unit(120) __E_treemr_pattern_61(123).
	108, 0, 1,  0, 2, 480, 492,
//G188: pat_unit(120)        => terminal_string(58).
	120, 0, 1,  0, 1, 232,
//G189: pat_unit(120)        => terminal_char(55).
	120, 0, 1,  0, 1, 220,
//G190: pat_unit(120)        => pat_char(124).
	120, 0, 1,  0, 1, 496,
//G191: __E_pat_char_62(125) => space(4).
	125, 0, 1,  0, 1, 16,
//G192: __E_pat_char_62(125) => ','.
	125, 0, 1,  0, 1, 161,
//G193: __E_pat_char_62(125) => '.'.
	125, 0, 1,  0, 1, 21,
//G194: __E_pat_char_62(125) => ':'.
	125, 0, 1,  0, 1, 33,
//G195: __E_pat_char_62(125) => ';'.
	125, 0, 1,  0, 1, 153,
//G196: __E_pat_char_62(125) => '#'.
	125, 0, 1,  0, 1, 169,
//G197: __E_pat_char_62(125) => '"'.
	125, 0, 1,  0, 1, 105,
//G198: __E_pat_char_62(125) => '\''.
	125, 0, 1,  0, 1, 97,
//G199: __N_3(133)           => __E_pat_char_62(125).
	133, 0, 1,  0, 1, 500,
//G200: pat_char(124)        => printable(5) & ~( __N_3(133) ).	 # conjunctive
	124, 0, 2,  0, 1, 20,  1, 1, 532,
//G201: pat_space(112)       => ' '.
	112, 0, 1,  0, 1, 173,
//G202: pat_space(112)       => '\t'.
	112, 0, 1,  0, 1, 177,
//G203: _(9)                 => __(27).
	9, 0, 1,  0, 1, 108,
//G204: _(9)                 => null.
	9, 0, 1,  0, 1, 2,
//G205: __(27)               => space(4).
	27, 0, 1,  0, 1, 16,
//G206: __(27)               => comment(126).
	27, 0, 1,  0, 1, 504,
//G207: __(27)               => __(27) space(4).
	27, 0, 1,  0, 2, 108, 16,
//G208: __(27)               => __(27) comment(126).
	27, 0, 1,  0, 2, 108, 504,
//G209: __E_comment_63(127)  => printable(5).
	127, 0, 1,  0, 1, 20,
//G210: __E_comment_63(127)  => '\t'.
	127, 0, 1,  0, 1, 177,
//G211: __E_comment_64(128)  => null.
	128, 0, 1,  0, 1, 2,
//G212: __E_comment_64(128)  => __E_comment_64(128) __E_comment_63(127).
	128, 0, 1,  0, 2, 512, 508,
//G213: __E_comment_65(129)  => '\r'.
	129, 0, 1,  0, 1, 181,
//G214: __E_comment_65(129)  => '\n'.
	129, 0, 1,  0, 1, 185,
//G215: __E_comment_65(129)  => eof(1).
	129, 0, 1,  0, 1, 4,
//G216: comment(126)         => '#' __E_comment_64(128) __E_comment_65(129).
	126, 0, 1,  0, 3, 169, 512, 516,
};

constexpr ::idni::prod_table table{ cells, 1459, nullptr, 0 };

} // namespace

const ::idni::prod_table& productions_table();
const ::idni::prod_table& productions_table() { return table; }
#endif

} // namespace tgf_parser_data
