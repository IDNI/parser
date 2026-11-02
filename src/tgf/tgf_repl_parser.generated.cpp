// This file is generated from a file src/tgf/tgf_repl.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
// The grammar table is data here, so it is compiled once, not per TU.
//
#include "prod_table.h"

namespace tgf_repl_parser_data {

#ifndef TAU_PARSER_BUILD_HEADER_ONLY
namespace {

const std::uint32_t cells[] = {
//G0:   __E___E_start_0_1(11) => _(8) '.' _(8) statement(10).
	11, 0, 1,  0, 4, 32, 5, 32, 40,
//G1:   __E___E_start_0_2(12) => null.
	12, 0, 1,  0, 1, 2,
//G2:   __E___E_start_0_2(12) => __E___E_start_0_2(12) __E___E_start_0_1(11).
	12, 0, 1,  0, 2, 48, 44,
//G3:   __E_start_0(9)       => statement(10) __E___E_start_0_2(12) _(8).
	9, 0, 1,  0, 3, 40, 48, 32,
//G4:   __E_start_0(9)       => null.
	9, 0, 1,  0, 1, 2,
//G5:   start(7)             => _(8) __E_start_0(9).
	7, 0, 1,  0, 2, 32, 36,
//G6:   statement(10)        => grammar_cmd(13).
	10, 0, 1,  0, 1, 52,
//G7:   statement(10)        => igrammar_cmd(14).
	10, 0, 1,  0, 1, 56,
//G8:   statement(10)        => unreachable_cmd(15).
	10, 0, 1,  0, 1, 60,
//G9:   statement(10)        => reload_cmd(16).
	10, 0, 1,  0, 1, 64,
//G10:  statement(10)        => load_cmd(17).
	10, 0, 1,  0, 1, 68,
//G11:  statement(10)        => start_cmd(18).
	10, 0, 1,  0, 1, 72,
//G12:  statement(10)        => help_cmd(19).
	10, 0, 1,  0, 1, 76,
//G13:  statement(10)        => version_cmd(20).
	10, 0, 1,  0, 1, 80,
//G14:  statement(10)        => license_cmd(21).
	10, 0, 1,  0, 1, 84,
//G15:  statement(10)        => quit_cmd(22).
	10, 0, 1,  0, 1, 88,
//G16:  statement(10)        => clear_cmd(23).
	10, 0, 1,  0, 1, 92,
//G17:  statement(10)        => get_cmd(24).
	10, 0, 1,  0, 1, 96,
//G18:  statement(10)        => set_cmd(25).
	10, 0, 1,  0, 1, 100,
//G19:  statement(10)        => toggle_cmd(26).
	10, 0, 1,  0, 1, 104,
//G20:  statement(10)        => enable_cmd(27).
	10, 0, 1,  0, 1, 108,
//G21:  statement(10)        => disable_cmd(28).
	10, 0, 1,  0, 1, 112,
//G22:  statement(10)        => add_cmd(29).
	10, 0, 1,  0, 1, 116,
//G23:  statement(10)        => del_cmd(30).
	10, 0, 1,  0, 1, 120,
//G24:  statement(10)        => parse_file_cmd(31).
	10, 0, 1,  0, 1, 124,
//G25:  statement(10)        => parse_cmd(32).
	10, 0, 1,  0, 1, 128,
//G26:  __E_parse_cmd_3(34)  => 'p'.
	34, 0, 1,  0, 1, 9,
//G27:  __E_parse_cmd_3(34)  => 'p' 'a' 'r' 's' 'e'.
	34, 0, 1,  0, 5, 9, 13, 17, 21, 25,
//G28:  parse_sym(33)        => __E_parse_cmd_3(34).
	33, 0, 1,  0, 1, 136,
//G29:  parse_cmd(32)        => parse_sym(33) __(35) parse_input(36).
	32, 0, 1,  0, 3, 132, 140, 144,
//G30:  __E_parse_file_cmd_4(38) => 'f'.
	38, 0, 1,  0, 1, 29,
//G31:  __E_parse_file_cmd_4(38) => 'p' 'f'.
	38, 0, 1,  0, 2, 9, 29,
//G32:  __E_parse_file_cmd_4(38) => 'p' 'a' 'r' 's' 'e' ' ' 'f' 'i' 'l' 'e'.
	38, 0, 1,  0, 10, 9, 13, 17, 21, 25, 33, 29, 37, 41, 25,
//G33:  __E_parse_file_cmd_4(38) => 'p' 'a' 'r' 's' 'e' '_' 'f' 'i' 'l' 'e'.
	38, 0, 1,  0, 10, 9, 13, 17, 21, 25, 45, 29, 37, 41, 25,
//G34:  parse_file_sym(37)   => __E_parse_file_cmd_4(38).
	37, 0, 1,  0, 1, 152,
//G35:  parse_file_cmd(31)   => parse_file_sym(37) __(35) filename(39).
	31, 0, 1,  0, 3, 148, 140, 156,
//G36:  __E_grammar_cmd_5(41) => 'g'.
	41, 0, 1,  0, 1, 49,
//G37:  __E_grammar_cmd_5(41) => 'g' 'r' 'a' 'm' 'm' 'a' 'r'.
	41, 0, 1,  0, 7, 49, 17, 13, 53, 53, 13, 17,
//G38:  grammar_sym(40)      => __E_grammar_cmd_5(41).
	40, 0, 1,  0, 1, 164,
//G39:  grammar_cmd(13)      => grammar_sym(40).
	13, 0, 1,  0, 1, 160,
//G40:  __E_igrammar_cmd_6(43) => 'i'.
	43, 0, 1,  0, 1, 37,
//G41:  __E_igrammar_cmd_6(43) => 'i' 'g'.
	43, 0, 1,  0, 2, 37, 49,
//G42:  __E_igrammar_cmd_6(43) => 'i' 'n' 't' 'e' 'r' 'n' 'a' 'l' '-' 'g' 'r' 'a' 'm' 'm' 'a' 'r'.
	43, 0, 1,  0, 16, 37, 57, 61, 25, 17, 57, 13, 41, 65, 49, 17, 13, 53, 53, 13, 17,
//G43:  __E_igrammar_cmd_6(43) => 'i' 'g' 'r' 'a' 'm' 'm' 'a' 'r'.
	43, 0, 1,  0, 8, 37, 49, 17, 13, 53, 53, 13, 17,
//G44:  igrammar_sym(42)     => __E_igrammar_cmd_6(43).
	42, 0, 1,  0, 1, 172,
//G45:  __E_igrammar_cmd_7(44) => __(35) symbol(45).
	44, 0, 1,  0, 2, 140, 180,
//G46:  __E_igrammar_cmd_7(44) => null.
	44, 0, 1,  0, 1, 2,
//G47:  igrammar_cmd(14)     => igrammar_sym(42) __E_igrammar_cmd_7(44).
	14, 0, 1,  0, 2, 168, 176,
//G48:  __E_start_cmd_8(47)  => 's'.
	47, 0, 1,  0, 1, 21,
//G49:  __E_start_cmd_8(47)  => 's' 't' 'a' 'r' 't'.
	47, 0, 1,  0, 5, 21, 61, 13, 17, 61,
//G50:  start_sym(46)        => __E_start_cmd_8(47).
	46, 0, 1,  0, 1, 188,
//G51:  __E_start_cmd_9(48)  => __(35) symbol(45).
	48, 0, 1,  0, 2, 140, 180,
//G52:  __E_start_cmd_9(48)  => null.
	48, 0, 1,  0, 1, 2,
//G53:  start_cmd(18)        => start_sym(46) __E_start_cmd_9(48).
	18, 0, 1,  0, 2, 184, 192,
//G54:  __E_unreachable_cmd_10(50) => 'u'.
	50, 0, 1,  0, 1, 69,
//G55:  __E_unreachable_cmd_10(50) => 'u' 'n' 'r' 'e' 'a' 'c' 'h' 'a' 'b' 'l' 'e'.
	50, 0, 1,  0, 11, 69, 57, 17, 25, 13, 73, 77, 13, 81, 41, 25,
//G56:  unreachable_sym(49)  => __E_unreachable_cmd_10(50).
	49, 0, 1,  0, 1, 200,
//G57:  __E_unreachable_cmd_11(51) => __(35) symbol(45).
	51, 0, 1,  0, 2, 140, 180,
//G58:  __E_unreachable_cmd_11(51) => null.
	51, 0, 1,  0, 1, 2,
//G59:  unreachable_cmd(15)  => unreachable_sym(49) __E_unreachable_cmd_11(51).
	15, 0, 1,  0, 2, 196, 204,
//G60:  __E_reload_cmd_12(53) => 'r'.
	53, 0, 1,  0, 1, 17,
//G61:  __E_reload_cmd_12(53) => 'r' 'e' 'l' 'o' 'a' 'd'.
	53, 0, 1,  0, 6, 17, 25, 41, 85, 13, 89,
//G62:  reload_sym(52)       => __E_reload_cmd_12(53).
	52, 0, 1,  0, 1, 212,
//G63:  reload_cmd(16)       => reload_sym(52).
	16, 0, 1,  0, 1, 208,
//G64:  __E_load_cmd_13(55)  => 'l'.
	55, 0, 1,  0, 1, 41,
//G65:  __E_load_cmd_13(55)  => 'l' 'o' 'a' 'd'.
	55, 0, 1,  0, 4, 41, 85, 13, 89,
//G66:  load_sym(54)         => __E_load_cmd_13(55).
	54, 0, 1,  0, 1, 220,
//G67:  load_cmd(17)         => load_sym(54) __(35) filename(39).
	17, 0, 1,  0, 3, 216, 140, 156,
//G68:  __E_help_cmd_14(57)  => 'h'.
	57, 0, 1,  0, 1, 77,
//G69:  __E_help_cmd_14(57)  => 'h' 'e' 'l' 'p'.
	57, 0, 1,  0, 4, 77, 25, 41, 9,
//G70:  help_sym(56)         => __E_help_cmd_14(57).
	56, 0, 1,  0, 1, 228,
//G71:  __E_help_cmd_15(58)  => __(35) help_arg(59).
	58, 0, 1,  0, 2, 140, 236,
//G72:  __E_help_cmd_15(58)  => null.
	58, 0, 1,  0, 1, 2,
//G73:  help_cmd(19)         => help_sym(56) __E_help_cmd_15(58).
	19, 0, 1,  0, 2, 224, 232,
//G74:  __E_version_cmd_16(61) => 'v'.
	61, 0, 1,  0, 1, 93,
//G75:  __E_version_cmd_16(61) => 'v' 'e' 'r' 's' 'i' 'o' 'n'.
	61, 0, 1,  0, 7, 93, 25, 17, 21, 37, 85, 57,
//G76:  version_sym(60)      => __E_version_cmd_16(61).
	60, 0, 1,  0, 1, 244,
//G77:  version_cmd(20)      => version_sym(60).
	20, 0, 1,  0, 1, 240,
//G78:  __E_license_cmd_17(63) => 'L'.
	63, 0, 1,  0, 1, 97,
//G79:  __E_license_cmd_17(63) => 'l' 'i' 'c' 'e' 'n' 's' 'e'.
	63, 0, 1,  0, 7, 41, 37, 73, 25, 57, 21, 25,
//G80:  license_sym(62)      => __E_license_cmd_17(63).
	62, 0, 1,  0, 1, 252,
//G81:  license_cmd(21)      => license_sym(62).
	21, 0, 1,  0, 1, 248,
//G82:  __E_quit_cmd_18(65)  => 'q'.
	65, 0, 1,  0, 1, 101,
//G83:  __E_quit_cmd_18(65)  => 'q' 'u' 'i' 't'.
	65, 0, 1,  0, 4, 101, 69, 37, 61,
//G84:  __E_quit_cmd_18(65)  => 'e'.
	65, 0, 1,  0, 1, 25,
//G85:  __E_quit_cmd_18(65)  => 'e' 'x' 'i' 't'.
	65, 0, 1,  0, 4, 25, 105, 37, 61,
//G86:  quit_sym(64)         => __E_quit_cmd_18(65).
	64, 0, 1,  0, 1, 260,
//G87:  quit_cmd(22)         => quit_sym(64).
	22, 0, 1,  0, 1, 256,
//G88:  __E_clear_cmd_19(67) => 'c' 'l' 's'.
	67, 0, 1,  0, 3, 73, 41, 21,
//G89:  __E_clear_cmd_19(67) => 'c' 'l' 'e' 'a' 'r'.
	67, 0, 1,  0, 5, 73, 41, 25, 13, 17,
//G90:  clear_sym(66)        => __E_clear_cmd_19(67).
	66, 0, 1,  0, 1, 268,
//G91:  clear_cmd(23)        => clear_sym(66).
	23, 0, 1,  0, 1, 264,
//G92:  get_sym(68)          => 'g' 'e' 't'.
	68, 0, 1,  0, 3, 49, 25, 61,
//G93:  __E_get_cmd_20(69)   => __(35) option_name(70).
	69, 0, 1,  0, 2, 140, 280,
//G94:  __E_get_cmd_20(69)   => null.
	69, 0, 1,  0, 1, 2,
//G95:  get_cmd(24)          => get_sym(68) __E_get_cmd_20(69).
	24, 0, 1,  0, 2, 272, 276,
//G96:  set_sym(71)          => 's' 'e' 't'.
	71, 0, 1,  0, 3, 21, 25, 61,
//G97:  __E_set_cmd_21(72)   => _(8) '=' _(8).
	72, 0, 1,  0, 3, 32, 109, 32,
//G98:  __E_set_cmd_21(72)   => __(35).
	72, 0, 1,  0, 1, 140,
//G99:  __E_set_cmd_22(73)   => option_value(74).
	73, 0, 1,  0, 1, 296,
//G100: __E_set_cmd_22(73)   => null.
	73, 0, 1,  0, 1, 2,
//G101: set_cmd(25)          => set_sym(71) __(35) option_name(70) __E_set_cmd_21(72) __E_set_cmd_22(73).
	25, 0, 1,  0, 5, 284, 140, 280, 288, 292,
//G102: add_sym(75)          => 'a' 'd' 'd'.
	75, 0, 1,  0, 3, 13, 89, 89,
//G103: add_cmd(29)          => add_sym(75) __(35) option_name(70) __(35) option_value(74).
	29, 0, 1,  0, 5, 300, 140, 280, 140, 296,
//G104: __E_del_cmd_23(77)   => 'd' 'e' 'l'.
	77, 0, 1,  0, 3, 89, 25, 41,
//G105: __E_del_cmd_23(77)   => 'd' 'e' 'l' 'e' 't' 'e'.
	77, 0, 1,  0, 6, 89, 25, 41, 25, 61, 25,
//G106: __E_del_cmd_23(77)   => 'r' 'm'.
	77, 0, 1,  0, 2, 17, 53,
//G107: __E_del_cmd_23(77)   => 'r' 'e' 'm'.
	77, 0, 1,  0, 3, 17, 25, 53,
//G108: __E_del_cmd_23(77)   => 'r' 'e' 'm' 'o' 'v' 'e'.
	77, 0, 1,  0, 6, 17, 25, 53, 85, 93, 25,
//G109: del_sym(76)          => __E_del_cmd_23(77).
	76, 0, 1,  0, 1, 308,
//G110: del_cmd(30)          => del_sym(76) __(35) option_name(70) __(35) option_value(74).
	30, 0, 1,  0, 5, 304, 140, 280, 140, 296,
//G111: __E_toggle_cmd_24(79) => 't' 'o' 'g'.
	79, 0, 1,  0, 3, 61, 85, 49,
//G112: __E_toggle_cmd_24(79) => 't' 'o' 'g' 'g' 'l' 'e'.
	79, 0, 1,  0, 6, 61, 85, 49, 49, 41, 25,
//G113: toggle_sym(78)       => __E_toggle_cmd_24(79).
	78, 0, 1,  0, 1, 316,
//G114: toggle_cmd(26)       => toggle_sym(78) __(35) option_name(70).
	26, 0, 1,  0, 3, 312, 140, 280,
//G115: __E_enable_cmd_25(81) => 'e' 'n'.
	81, 0, 1,  0, 2, 25, 57,
//G116: __E_enable_cmd_25(81) => 'e' 'n' 'a' 'b' 'l' 'e'.
	81, 0, 1,  0, 6, 25, 57, 13, 81, 41, 25,
//G117: enable_sym(80)       => __E_enable_cmd_25(81).
	80, 0, 1,  0, 1, 324,
//G118: enable_cmd(27)       => enable_sym(80) __(35) option_name(70).
	27, 0, 1,  0, 3, 320, 140, 280,
//G119: __E_disable_cmd_26(83) => 'd' 'i' 's'.
	83, 0, 1,  0, 3, 89, 37, 21,
//G120: __E_disable_cmd_26(83) => 'd' 'i' 's' 'a' 'b' 'l' 'e'.
	83, 0, 1,  0, 7, 89, 37, 21, 13, 81, 41, 25,
//G121: disable_sym(82)      => __E_disable_cmd_26(83).
	82, 0, 1,  0, 1, 332,
//G122: disable_cmd(28)      => disable_sym(82) __(35) option_name(70).
	28, 0, 1,  0, 3, 328, 140, 280,
//G123: parse_input(36)      => quoted_string(84).
	36, 0, 1,  0, 1, 336,
//G124: __L_parse_input_27(85) => !>'"'.
	85, 0, 1,  4, 1, 113,
//G125: __E_parse_input_28(87) => printable(5).
	87, 0, 1,  0, 1, 20,
//G126: __E_parse_input_28(87) => '\t'.
	87, 0, 1,  0, 1, 117,
//G127: __E_parse_input_29(88) => __E_parse_input_28(87).
	88, 0, 1,  0, 1, 348,
//G128: __E_parse_input_29(88) => __E_parse_input_29(88) __E_parse_input_28(87).
	88, 0, 1,  0, 2, 352, 348,
//G129: parse_input_char_seq(86) => __E_parse_input_29(88).
	86, 0, 1,  0, 1, 352,
//G130: parse_input(36)      => !>'"'(85) parse_input_char_seq(86).
	36, 0, 1,  0, 2, 340, 344,
//G131: help_arg(59)         => grammar_sym(40).
	59, 0, 1,  0, 1, 160,
//G132: help_arg(59)         => igrammar_sym(42).
	59, 0, 1,  0, 1, 168,
//G133: help_arg(59)         => unreachable_sym(49).
	59, 0, 1,  0, 1, 196,
//G134: help_arg(59)         => start_sym(46).
	59, 0, 1,  0, 1, 184,
//G135: help_arg(59)         => parse_sym(33).
	59, 0, 1,  0, 1, 132,
//G136: help_arg(59)         => parse_file_sym(37).
	59, 0, 1,  0, 1, 148,
//G137: help_arg(59)         => load_sym(54).
	59, 0, 1,  0, 1, 216,
//G138: help_arg(59)         => reload_sym(52).
	59, 0, 1,  0, 1, 208,
//G139: help_arg(59)         => clear_sym(66).
	59, 0, 1,  0, 1, 264,
//G140: help_arg(59)         => help_sym(56).
	59, 0, 1,  0, 1, 224,
//G141: help_arg(59)         => quit_sym(64).
	59, 0, 1,  0, 1, 256,
//G142: help_arg(59)         => version_sym(60).
	59, 0, 1,  0, 1, 240,
//G143: help_arg(59)         => license_sym(62).
	59, 0, 1,  0, 1, 248,
//G144: help_arg(59)         => get_sym(68).
	59, 0, 1,  0, 1, 272,
//G145: help_arg(59)         => set_sym(71).
	59, 0, 1,  0, 1, 284,
//G146: help_arg(59)         => add_sym(75).
	59, 0, 1,  0, 1, 300,
//G147: help_arg(59)         => del_sym(76).
	59, 0, 1,  0, 1, 304,
//G148: help_arg(59)         => toggle_sym(78).
	59, 0, 1,  0, 1, 312,
//G149: help_arg(59)         => enable_sym(80).
	59, 0, 1,  0, 1, 320,
//G150: help_arg(59)         => disable_sym(82).
	59, 0, 1,  0, 1, 328,
//G151: __E_option_name_30(89) => alpha(3).
	89, 0, 1,  0, 1, 12,
//G152: __E_option_name_30(89) => '_'.
	89, 0, 1,  0, 1, 45,
//G153: __E_option_name_31(90) => alnum(2).
	90, 0, 1,  0, 1, 8,
//G154: __E_option_name_31(90) => '_'.
	90, 0, 1,  0, 1, 45,
//G155: __E_option_name_31(90) => '-'.
	90, 0, 1,  0, 1, 65,
//G156: __E_option_name_32(91) => null.
	91, 0, 1,  0, 1, 2,
//G157: __E_option_name_32(91) => __E_option_name_32(91) __E_option_name_31(90).
	91, 0, 1,  0, 2, 364, 360,
//G158: option_name(70)      => __E_option_name_30(89) __E_option_name_32(91).
	70, 0, 1,  0, 2, 356, 364,
//G159: __E_option_value_33(93) => __(35) option_word(92).
	93, 0, 1,  0, 2, 140, 368,
//G160: __E_option_value_34(94) => null.
	94, 0, 1,  0, 1, 2,
//G161: __E_option_value_34(94) => __E_option_value_34(94) __E_option_value_33(93).
	94, 0, 1,  0, 2, 376, 372,
//G162: option_value(74)     => option_word(92) __E_option_value_34(94).
	74, 0, 1,  0, 2, 368, 376,
//G163: __E_option_word_35(95) => quoted_string(84).
	95, 0, 1,  0, 1, 336,
//G164: __E_option_word_35(95) => option_char(96).
	95, 0, 1,  0, 1, 384,
//G165: __E_option_word_36(97) => __E_option_word_35(95).
	97, 0, 1,  0, 1, 380,
//G166: __E_option_word_36(97) => __E_option_word_36(97) __E_option_word_35(95).
	97, 0, 1,  0, 2, 388, 380,
//G167: option_word(92)      => __E_option_word_36(97).
	92, 0, 1,  0, 1, 388,
//G168: __E_option_char_37(98) => space(4).
	98, 0, 1,  0, 1, 16,
//G169: __E_option_char_37(98) => '.'.
	98, 0, 1,  0, 1, 5,
//G170: __E_option_char_37(98) => '='.
	98, 0, 1,  0, 1, 109,
//G171: __E_option_char_37(98) => '#'.
	98, 0, 1,  0, 1, 121,
//G172: __E_option_char_37(98) => '"'.
	98, 0, 1,  0, 1, 113,
//G173: __N_0(121)           => __E_option_char_37(98).
	121, 0, 1,  0, 1, 392,
//G174: option_char(96)      => printable(5) & ~( __N_0(121) ).	 # conjunctive
	96, 0, 2,  0, 1, 20,  1, 1, 484,
//G175: __E_symbol_38(99)    => alpha(3).
	99, 0, 1,  0, 1, 12,
//G176: __E_symbol_38(99)    => '_'.
	99, 0, 1,  0, 1, 45,
//G177: __E_symbol_39(100)   => alnum(2).
	100, 0, 1,  0, 1, 8,
//G178: __E_symbol_39(100)   => '_'.
	100, 0, 1,  0, 1, 45,
//G179: __E_symbol_40(101)   => null.
	101, 0, 1,  0, 1, 2,
//G180: __E_symbol_40(101)   => __E_symbol_40(101) __E_symbol_39(100).
	101, 0, 1,  0, 2, 404, 400,
//G181: symbol(45)           => __E_symbol_38(99) __E_symbol_40(101).
	45, 0, 1,  0, 2, 396, 404,
//G182: filename(39)         => quoted_string(84).
	39, 0, 1,  0, 1, 336,
//G183: __E_quoted_string_41(103) => null.
	103, 0, 1,  0, 1, 2,
//G184: __E_quoted_string_41(103) => __E_quoted_string_41(103) quoted_string_char(102).
	103, 0, 1,  0, 2, 412, 408,
//G185: quoted_string(84)    => '"' __E_quoted_string_41(103) '"'.
	84, 0, 1,  0, 3, 113, 412, 113,
//G186: quoted_string_char(102) => unescaped_s(104).
	102, 0, 1,  0, 1, 416,
//G187: quoted_string_char(102) => escaped_s(105).
	102, 0, 1,  0, 1, 420,
//G188: __E_unescaped_s_42(106) => space(4).
	106, 0, 1,  0, 1, 16,
//G189: __E_unescaped_s_42(106) => printable(5).
	106, 0, 1,  0, 1, 20,
//G190: __E_unescaped_s_43(107) => '"'.
	107, 0, 1,  0, 1, 113,
//G191: __E_unescaped_s_43(107) => '\\'.
	107, 0, 1,  0, 1, 125,
//G192: __N_1(122)           => __E_unescaped_s_43(107).
	122, 0, 1,  0, 1, 428,
//G193: unescaped_s(104)     => __E_unescaped_s_42(106) & ~( __N_1(122) ).	 # conjunctive
	104, 0, 2,  0, 1, 424,  1, 1, 488,
//G194: __E_escaped_s_44(108) => '"'.
	108, 0, 1,  0, 1, 113,
//G195: __E_escaped_s_44(108) => escape_char(109).
	108, 0, 1,  0, 1, 436,
//G196: escaped_s(105)       => '\\' __E_escaped_s_44(108).
	105, 0, 1,  0, 2, 125, 432,
//G197: escape_char(109)     => 'a'.
	109, 0, 1,  0, 1, 13,
//G198: escape_char(109)     => 'b'.
	109, 0, 1,  0, 1, 81,
//G199: escape_char(109)     => 'f'.
	109, 0, 1,  0, 1, 29,
//G200: escape_char(109)     => 'n'.
	109, 0, 1,  0, 1, 57,
//G201: escape_char(109)     => 'r'.
	109, 0, 1,  0, 1, 17,
//G202: escape_char(109)     => 't'.
	109, 0, 1,  0, 1, 61,
//G203: escape_char(109)     => 'v'.
	109, 0, 1,  0, 1, 93,
//G204: escape_char(109)     => '\\'.
	109, 0, 1,  0, 1, 125,
//G205: escape_char(109)     => '/'.
	109, 0, 1,  0, 1, 129,
//G206: escape_char(109)     => esc_hex(110).
	109, 0, 1,  0, 1, 440,
//G207: escape_char(109)     => esc_u4(111).
	109, 0, 1,  0, 1, 444,
//G208: escape_char(109)     => esc_U8(112).
	109, 0, 1,  0, 1, 448,
//G209: __E_esc_hex_45(113)  => 'x'.
	113, 0, 1,  0, 1, 105,
//G210: __E_esc_hex_45(113)  => 'X'.
	113, 0, 1,  0, 1, 133,
//G211: __E_esc_hex_46(114)  => xdigit(6).
	114, 0, 1,  0, 1, 24,
//G212: __E_esc_hex_46(114)  => null.
	114, 0, 1,  0, 1, 2,
//G213: esc_hex(110)         => __E_esc_hex_45(113) xdigit(6) __E_esc_hex_46(114).
	110, 0, 1,  0, 3, 452, 24, 456,
//G214: esc_u4(111)          => 'u' xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	111, 0, 1,  0, 5, 69, 24, 24, 24, 24,
//G215: esc_U8(112)          => 'U' xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	112, 0, 1,  0, 9, 137, 24, 24, 24, 24, 24, 24, 24, 24,
//G216: __E___47(115)        => __(35).
	115, 0, 1,  0, 1, 140,
//G217: __E___47(115)        => null.
	115, 0, 1,  0, 1, 2,
//G218: _(8)                 => __E___47(115).
	8, 0, 1,  0, 1, 460,
//G219: __E____48(116)       => space(4).
	116, 0, 1,  0, 1, 16,
//G220: __E____48(116)       => comment(117).
	116, 0, 1,  0, 1, 468,
//G221: __(35)               => __E____48(116) _(8).
	35, 0, 1,  0, 2, 464, 32,
//G222: __E_comment_49(118)  => printable(5).
	118, 0, 1,  0, 1, 20,
//G223: __E_comment_49(118)  => '\t'.
	118, 0, 1,  0, 1, 117,
//G224: __E_comment_50(119)  => null.
	119, 0, 1,  0, 1, 2,
//G225: __E_comment_50(119)  => __E_comment_50(119) __E_comment_49(118).
	119, 0, 1,  0, 2, 476, 472,
//G226: __E_comment_51(120)  => '\r'.
	120, 0, 1,  0, 1, 141,
//G227: __E_comment_51(120)  => '\n'.
	120, 0, 1,  0, 1, 145,
//G228: __E_comment_51(120)  => eof(1).
	120, 0, 1,  0, 1, 4,
//G229: comment(117)         => '#' __E_comment_50(119) __E_comment_51(120).
	117, 0, 1,  0, 3, 121, 476, 480,
};

constexpr ::idni::prod_table table{ cells, 1604, nullptr, 0 };

} // namespace

const ::idni::prod_table& productions_table();
const ::idni::prod_table& productions_table() { return table; }
#endif

} // namespace tgf_repl_parser_data
