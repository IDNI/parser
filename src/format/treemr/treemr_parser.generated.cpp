// This file is generated from a file src/format/treemr/treemr.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
// The grammar table is data here, so it is compiled once, not per TU.
//
#include "prod_table.h"

namespace treemr_parser_data {

#ifndef TAU_PARSER_BUILD_HEADER_ONLY
namespace {

const std::uint32_t cells[] = {
//G0:   start(7)             => _(8) pattern(9) _(8).
	7, 0, 1,  0, 3, 32, 36, 32,
//G1:   __E_pattern_0(10)    => root_anchor(11) _(8).
	10, 0, 1,  0, 2, 44, 32,
//G2:   __E_pattern_0(10)    => null.
	10, 0, 1,  0, 1, 2,
//G3:   pattern(9)           => __E_pattern_0(10) sib_seq(12).
	9, 0, 1,  0, 2, 40, 48,
//G4:   root_anchor(11)      => '/'.
	11, 0, 1,  0, 1, 5,
//G5:   sib_seq(12)          => slot_chain(13).
	12, 0, 1,  0, 1, 52,
//G6:   __E_slot_chain_1(15) => __(16) edge_slot(17).
	15, 0, 1,  0, 2, 64, 68,
//G7:   __E_slot_chain_1(15) => null.
	15, 0, 1,  0, 1, 2,
//G8:   slot_chain(13)       => simple_slots(14) __E_slot_chain_1(15).
	13, 0, 1,  0, 2, 56, 60,
//G9:   slot_chain(13)       => edge_slot(17).
	13, 0, 1,  0, 1, 68,
//G10:  __E_simple_slots_2(19) => __(16) simple_slot(18).
	19, 0, 1,  0, 2, 64, 72,
//G11:  __E_simple_slots_3(20) => null.
	20, 0, 1,  0, 1, 2,
//G12:  __E_simple_slots_3(20) => __E_simple_slots_3(20) __E_simple_slots_2(19).
	20, 0, 1,  0, 2, 80, 76,
//G13:  simple_slots(14)     => simple_slot(18) __E_simple_slots_3(20).
	14, 0, 1,  0, 2, 72, 80,
//G14:  simple_slot(18)      => left_anchor(21).
	18, 0, 1,  0, 1, 84,
//G15:  simple_slot(18)      => right_anchor(22).
	18, 0, 1,  0, 1, 88,
//G16:  __E_simple_slot_4(24) => _(8) leaf_anchor(25).
	24, 0, 1,  0, 2, 32, 100,
//G17:  __E_simple_slot_4(24) => null.
	24, 0, 1,  0, 1, 2,
//G18:  __E_simple_slot_5(26) => _(8) quantifier(27).
	26, 0, 1,  0, 2, 32, 108,
//G19:  __E_simple_slot_5(26) => null.
	26, 0, 1,  0, 1, 2,
//G20:  simple_slot(18)      => atom(23) __E_simple_slot_4(24) __E_simple_slot_5(26).
	18, 0, 1,  0, 3, 92, 96, 104,
//G21:  left_anchor(21)      => '^'.
	21, 0, 1,  0, 1, 9,
//G22:  right_anchor(22)     => '$'.
	22, 0, 1,  0, 1, 13,
//G23:  leaf_anchor(25)      => '!'.
	25, 0, 1,  0, 1, 17,
//G24:  quantifier(27)       => star(28).
	27, 0, 1,  0, 1, 112,
//G25:  quantifier(27)       => plus(29).
	27, 0, 1,  0, 1, 116,
//G26:  quantifier(27)       => opt(30).
	27, 0, 1,  0, 1, 120,
//G27:  star(28)             => '*'.
	28, 0, 1,  0, 1, 21,
//G28:  plus(29)             => '+'.
	29, 0, 1,  0, 1, 25,
//G29:  opt(30)              => '?'.
	30, 0, 1,  0, 1, 29,
//G30:  __E_edge_slot_6(31)  => _(8) leaf_anchor(25).
	31, 0, 1,  0, 2, 32, 100,
//G31:  __E_edge_slot_6(31)  => null.
	31, 0, 1,  0, 1, 2,
//G32:  __E_edge_slot_7(32)  => _(8) quantifier(27).
	32, 0, 1,  0, 2, 32, 108,
//G33:  __E_edge_slot_7(32)  => null.
	32, 0, 1,  0, 1, 2,
//G34:  edge_slot(17)        => atom(23) __E_edge_slot_6(31) __E_edge_slot_7(32) _(8) edge(33) _(8) sib_seq(12).
	17, 0, 1,  0, 7, 92, 124, 128, 32, 132, 32, 48,
//G35:  atom(23)             => name(34).
	23, 0, 1,  0, 1, 136,
//G36:  atom(23)             => wildcard(35).
	23, 0, 1,  0, 1, 140,
//G37:  atom(23)             => terminal(36).
	23, 0, 1,  0, 1, 144,
//G38:  atom(23)             => capture(37).
	23, 0, 1,  0, 1, 148,
//G39:  wildcard(35)         => '%'.
	35, 0, 1,  0, 1, 33,
//G40:  capture(37)          => '(' _(8) alt_seq(38) _(8) ')'.
	37, 0, 1,  0, 5, 37, 32, 152, 32, 41,
//G41:  __E_alt_seq_8(39)    => _(8) '|' _(8) sib_seq(12).
	39, 0, 1,  0, 4, 32, 45, 32, 48,
//G42:  __E_alt_seq_9(40)    => null.
	40, 0, 1,  0, 1, 2,
//G43:  __E_alt_seq_9(40)    => __E_alt_seq_9(40) __E_alt_seq_8(39).
	40, 0, 1,  0, 2, 160, 156,
//G44:  alt_seq(38)          => sib_seq(12) __E_alt_seq_9(40).
	38, 0, 1,  0, 2, 48, 160,
//G45:  edge(33)             => descendant_edge(41).
	33, 0, 1,  0, 1, 164,
//G46:  edge(33)             => direct_edge(42).
	33, 0, 1,  0, 1, 168,
//G47:  descendant_edge(41)  => '>' '>'.
	41, 0, 1,  0, 2, 49, 49,
//G48:  direct_edge(42)      => '>'.
	42, 0, 1,  0, 1, 49,
//G49:  __E_name_10(43)      => alpha(2).
	43, 0, 1,  0, 1, 8,
//G50:  __E_name_10(43)      => '_'.
	43, 0, 1,  0, 1, 53,
//G51:  __E_name_11(44)      => alnum(3).
	44, 0, 1,  0, 1, 12,
//G52:  __E_name_11(44)      => '_'.
	44, 0, 1,  0, 1, 53,
//G53:  __E_name_12(45)      => null.
	45, 0, 1,  0, 1, 2,
//G54:  __E_name_12(45)      => __E_name_12(45) __E_name_11(44).
	45, 0, 1,  0, 2, 180, 176,
//G55:  name(34)             => __E_name_10(43) __E_name_12(45).
	34, 0, 1,  0, 2, 172, 180,
//G56:  terminal(36)         => char_lit(46).
	36, 0, 1,  0, 1, 184,
//G57:  terminal(36)         => str_lit(47).
	36, 0, 1,  0, 1, 188,
//G58:  char_lit(46)         => '\'' char_lit_char(48) '\''.
	46, 0, 1,  0, 3, 57, 192, 57,
//G59:  char_lit_char(48)    => unescaped_c(49).
	48, 0, 1,  0, 1, 196,
//G60:  char_lit_char(48)    => escaped_c(50).
	48, 0, 1,  0, 1, 200,
//G61:  __E_unescaped_c_13(51) => space(4).
	51, 0, 1,  0, 1, 16,
//G62:  __E_unescaped_c_13(51) => printable(5).
	51, 0, 1,  0, 1, 20,
//G63:  __E_unescaped_c_14(52) => '\''.
	52, 0, 1,  0, 1, 57,
//G64:  __E_unescaped_c_14(52) => '\\'.
	52, 0, 1,  0, 1, 61,
//G65:  __N_0(72)            => __E_unescaped_c_14(52).
	72, 0, 1,  0, 1, 208,
//G66:  unescaped_c(49)      => __E_unescaped_c_13(51) & ~( __N_0(72) ).	 # conjunctive
	49, 0, 2,  0, 1, 204,  1, 1, 288,
//G67:  __E_escaped_c_15(53) => '\''.
	53, 0, 1,  0, 1, 57,
//G68:  __E_escaped_c_15(53) => escape_char(54).
	53, 0, 1,  0, 1, 216,
//G69:  escaped_c(50)        => '\\' __E_escaped_c_15(53).
	50, 0, 1,  0, 2, 61, 212,
//G70:  __E_str_lit_16(56)   => null.
	56, 0, 1,  0, 1, 2,
//G71:  __E_str_lit_16(56)   => __E_str_lit_16(56) str_lit_char(55).
	56, 0, 1,  0, 2, 224, 220,
//G72:  str_lit(47)          => '"' __E_str_lit_16(56) '"'.
	47, 0, 1,  0, 3, 65, 224, 65,
//G73:  str_lit_char(55)     => unescaped_s(57).
	55, 0, 1,  0, 1, 228,
//G74:  str_lit_char(55)     => escaped_s(58).
	55, 0, 1,  0, 1, 232,
//G75:  __E_unescaped_s_17(59) => space(4).
	59, 0, 1,  0, 1, 16,
//G76:  __E_unescaped_s_17(59) => printable(5).
	59, 0, 1,  0, 1, 20,
//G77:  __E_unescaped_s_18(60) => '"'.
	60, 0, 1,  0, 1, 65,
//G78:  __E_unescaped_s_18(60) => '\\'.
	60, 0, 1,  0, 1, 61,
//G79:  __N_1(73)            => __E_unescaped_s_18(60).
	73, 0, 1,  0, 1, 240,
//G80:  unescaped_s(57)      => __E_unescaped_s_17(59) & ~( __N_1(73) ).	 # conjunctive
	57, 0, 2,  0, 1, 236,  1, 1, 292,
//G81:  __E_escaped_s_19(61) => '"'.
	61, 0, 1,  0, 1, 65,
//G82:  __E_escaped_s_19(61) => escape_char(54).
	61, 0, 1,  0, 1, 216,
//G83:  escaped_s(58)        => '\\' __E_escaped_s_19(61).
	58, 0, 1,  0, 2, 61, 244,
//G84:  escape_char(54)      => 'a'.
	54, 0, 1,  0, 1, 69,
//G85:  escape_char(54)      => 'b'.
	54, 0, 1,  0, 1, 73,
//G86:  escape_char(54)      => 'f'.
	54, 0, 1,  0, 1, 77,
//G87:  escape_char(54)      => 'n'.
	54, 0, 1,  0, 1, 81,
//G88:  escape_char(54)      => 'r'.
	54, 0, 1,  0, 1, 85,
//G89:  escape_char(54)      => 't'.
	54, 0, 1,  0, 1, 89,
//G90:  escape_char(54)      => 'v'.
	54, 0, 1,  0, 1, 93,
//G91:  escape_char(54)      => '\\'.
	54, 0, 1,  0, 1, 61,
//G92:  escape_char(54)      => '/'.
	54, 0, 1,  0, 1, 5,
//G93:  escape_char(54)      => esc_hex(62).
	54, 0, 1,  0, 1, 248,
//G94:  escape_char(54)      => esc_u4(63).
	54, 0, 1,  0, 1, 252,
//G95:  escape_char(54)      => esc_U8(64).
	54, 0, 1,  0, 1, 256,
//G96:  __E_esc_hex_20(65)   => 'x'.
	65, 0, 1,  0, 1, 97,
//G97:  __E_esc_hex_20(65)   => 'X'.
	65, 0, 1,  0, 1, 101,
//G98:  esc_hex(62)          => __E_esc_hex_20(65) xdigit(6) xdigit(6).
	62, 0, 1,  0, 3, 260, 24, 24,
//G99:  esc_u4(63)           => 'u' xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	63, 0, 1,  0, 5, 105, 24, 24, 24, 24,
//G100: esc_U8(64)           => 'U' xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6) xdigit(6).
	64, 0, 1,  0, 9, 109, 24, 24, 24, 24, 24, 24, 24, 24,
//G101: __E___21(66)         => __(16).
	66, 0, 1,  0, 1, 64,
//G102: __E___21(66)         => null.
	66, 0, 1,  0, 1, 2,
//G103: _(8)                 => __E___21(66).
	8, 0, 1,  0, 1, 264,
//G104: __E____22(67)        => space(4).
	67, 0, 1,  0, 1, 16,
//G105: __E____22(67)        => comment(68).
	67, 0, 1,  0, 1, 272,
//G106: __(16)               => __E____22(67) _(8).
	16, 0, 1,  0, 2, 268, 32,
//G107: __E_comment_23(69)   => printable(5).
	69, 0, 1,  0, 1, 20,
//G108: __E_comment_23(69)   => '\t'.
	69, 0, 1,  0, 1, 113,
//G109: __E_comment_24(70)   => null.
	70, 0, 1,  0, 1, 2,
//G110: __E_comment_24(70)   => __E_comment_24(70) __E_comment_23(69).
	70, 0, 1,  0, 2, 280, 276,
//G111: __E_comment_25(71)   => '\r'.
	71, 0, 1,  0, 1, 117,
//G112: __E_comment_25(71)   => '\n'.
	71, 0, 1,  0, 1, 121,
//G113: __E_comment_25(71)   => eof(1).
	71, 0, 1,  0, 1, 4,
//G114: comment(68)          => '#' __E_comment_24(70) __E_comment_25(71).
	68, 0, 1,  0, 3, 125, 280, 284,
};

constexpr ::idni::prod_table table{ cells, 754, nullptr, 0 };

} // namespace

const ::idni::prod_table& productions_table();
const ::idni::prod_table& productions_table() { return table; }
#endif

} // namespace treemr_parser_data
