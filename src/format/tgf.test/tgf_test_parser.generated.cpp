// This file is generated from a file src/format/tgf.test/tgf.test.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
// The grammar table is data here, so it is compiled once, not per TU.
//
#include "prod_table.h"

namespace tgf_test_parser_data {

#ifndef TAU_PARSER_BUILD_HEADER_ONLY
namespace {

const std::uint32_t cells[] = {
//G0:   __E_start_0(10)      => entry(11) _(9).
	10, 0, 1,  0, 2, 44, 36,
//G1:   __E_start_1(12)      => null.
	12, 0, 1,  0, 1, 2,
//G2:   __E_start_1(12)      => __E_start_1(12) __E_start_0(10).
	12, 0, 1,  0, 2, 48, 40,
//G3:   start(8)             => _(9) __E_start_1(12).
	8, 0, 1,  0, 2, 36, 48,
//G4:   __E_entry_2(14)      => negate(13).
	14, 0, 1,  0, 1, 52,
//G5:   __E_entry_2(14)      => null.
	14, 0, 1,  0, 1, 2,
//G6:   __E_entry_3(15)      => words(16) __(17).
	15, 0, 1,  0, 2, 64, 68,
//G7:   __E_entry_4(18)      => __E_entry_3(15).
	18, 0, 1,  0, 1, 60,
//G8:   __E_entry_4(18)      => null.
	18, 0, 1,  0, 1, 2,
//G9:   entry(11)            => __E_entry_2(14) __E_entry_4(18) matcher(19) entry_tail(20).
	11, 0, 1,  0, 4, 56, 72, 76, 80,
//G10:  __E_entry_tail_5(23) => _(9) entry_terminator(24).
	23, 0, 1,  0, 2, 36, 96,
//G11:  __E_entry_tail_6(25) => __E_entry_tail_5(23).
	25, 0, 1,  0, 1, 92,
//G12:  __E_entry_tail_6(25) => null.
	25, 0, 1,  0, 1, 2,
//G13:  entry_tail(20)       => _(9) ':' _(9) item_list(21) _(9) nested_block(22) __E_entry_tail_6(25).
	20, 0, 1,  0, 7, 36, 5, 36, 84, 36, 88, 100,
//G14:  entry_tail(20)       => _(9) ':' _(9) item_list(21) _(9) entry_terminator(24).
	20, 0, 1,  0, 6, 36, 5, 36, 84, 36, 96,
//G15:  __E_entry_tail_7(26) => _(9) entry_terminator(24).
	26, 0, 1,  0, 2, 36, 96,
//G16:  __E_entry_tail_8(27) => __E_entry_tail_7(26).
	27, 0, 1,  0, 1, 104,
//G17:  __E_entry_tail_8(27) => null.
	27, 0, 1,  0, 1, 2,
//G18:  entry_tail(20)       => _(9) nested_block(22) __E_entry_tail_8(27).
	20, 0, 1,  0, 3, 36, 88, 108,
//G19:  entry_tail(20)       => _(9) entry_terminator(24).
	20, 0, 1,  0, 2, 36, 96,
//G20:  negate(13)           => '~' _(9).
	13, 0, 1,  0, 2, 9, 36,
//G21:  __E_nested_block_9(28) => entry(11) _(9).
	28, 0, 1,  0, 2, 44, 36,
//G22:  __E_nested_block_10(29) => null.
	29, 0, 1,  0, 1, 2,
//G23:  __E_nested_block_10(29) => __E_nested_block_10(29) __E_nested_block_9(28).
	29, 0, 1,  0, 2, 116, 112,
//G24:  nested_block(22)     => '{' _(9) __E_nested_block_10(29) '}'.
	22, 0, 1,  0, 4, 13, 36, 116, 17,
//G25:  entry_terminator(24) => '.'.
	24, 0, 1,  0, 1, 21,
//G26:  __E_item_list_11(31) => _(9) ',' _(9) item(30).
	31, 0, 1,  0, 4, 36, 25, 36, 120,
//G27:  __E_item_list_12(32) => null.
	32, 0, 1,  0, 1, 2,
//G28:  __E_item_list_12(32) => __E_item_list_12(32) __E_item_list_11(31).
	32, 0, 1,  0, 2, 128, 124,
//G29:  item_list(21)        => item(30) __E_item_list_12(32).
	21, 0, 1,  0, 2, 120, 128,
//G30:  __E_item_13(33)      => negate(13).
	33, 0, 1,  0, 1, 52,
//G31:  __E_item_13(33)      => null.
	33, 0, 1,  0, 1, 2,
//G32:  __E_item_14(35)      => __(17) words(16).
	35, 0, 1,  0, 2, 68, 64,
//G33:  __E_item_15(36)      => __E_item_14(35).
	36, 0, 1,  0, 1, 140,
//G34:  __E_item_15(36)      => null.
	36, 0, 1,  0, 1, 2,
//G35:  __E_item_16(37)      => _(9) ':' _(9) matcher(19).
	37, 0, 1,  0, 4, 36, 5, 36, 76,
//G36:  __E_item_17(38)      => __E_item_16(37).
	38, 0, 1,  0, 1, 148,
//G37:  __E_item_17(38)      => null.
	38, 0, 1,  0, 1, 2,
//G38:  item(30)             => __E_item_13(33) input(34) __E_item_15(36) __E_item_17(38).
	30, 0, 1,  0, 4, 132, 136, 144, 152,
//G39:  __E_words_18(40)     => __(17) word(39).
	40, 0, 1,  0, 2, 68, 156,
//G40:  __E_words_19(41)     => null.
	41, 0, 1,  0, 1, 2,
//G41:  __E_words_19(41)     => __E_words_19(41) __E_words_18(40).
	41, 0, 1,  0, 2, 164, 160,
//G42:  words(16)            => word(39) __E_words_19(41).
	16, 0, 1,  0, 2, 156, 164,
//G43:  __E_word_20(42)      => w_forbid(43).
	42, 0, 1,  0, 1, 172,
//G44:  __E_word_20(42)      => w_unique(44).
	42, 0, 1,  0, 1, 176,
//G45:  __E_word_20(42)      => w_all(45).
	42, 0, 1,  0, 1, 180,
//G46:  __E_word_20(42)      => w_any(46).
	42, 0, 1,  0, 1, 184,
//G47:  __E_word_20(42)      => w_raw(47).
	42, 0, 1,  0, 1, 188,
//G48:  word(39)             => '@' __E_word_20(42).
	39, 0, 1,  0, 2, 29, 168,
//G49:  w_forbid(43)         => 'f' 'o' 'r' 'b' 'i' 'd'.
	43, 0, 1,  0, 6, 33, 37, 41, 45, 49, 53,
//G50:  w_unique(44)         => 'u' 'n' 'i' 'q' 'u' 'e'.
	44, 0, 1,  0, 6, 57, 61, 49, 65, 57, 69,
//G51:  w_all(45)            => 'a' 'l' 'l'.
	45, 0, 1,  0, 3, 73, 77, 77,
//G52:  w_any(46)            => 'a' 'n' 'y'.
	46, 0, 1,  0, 3, 73, 61, 81,
//G53:  w_raw(47)            => 'r' 'a' 'w'.
	47, 0, 1,  0, 3, 41, 73, 85,
//G54:  input(34)            => quoted_string(48).
	34, 0, 1,  0, 1, 192,
//G55:  input(34)            => name(49).
	34, 0, 1,  0, 1, 196,
//G56:  __E___E_matcher_21_22(53) => null.
	53, 0, 1,  0, 1, 2,
//G57:  __E___E_matcher_21_22(53) => __E___E_matcher_21_22(53) m_space(52).
	53, 0, 1,  0, 2, 212, 208,
//G58:  __E_matcher_21(51)   => __E___E_matcher_21_22(53) m_unit(50).
	51, 0, 1,  0, 2, 212, 200,
//G59:  __E_matcher_23(54)   => null.
	54, 0, 1,  0, 1, 2,
//G60:  __E_matcher_23(54)   => __E_matcher_23(54) __E_matcher_21(51).
	54, 0, 1,  0, 2, 216, 204,
//G61:  matcher(19)          => m_unit(50) __E_matcher_23(54).
	19, 0, 1,  0, 2, 200, 216,
//G62:  m_unit(50)           => quoted_string(48).
	50, 0, 1,  0, 1, 192,
//G63:  m_unit(50)           => char_lit(55).
	50, 0, 1,  0, 1, 220,
//G64:  m_unit(50)           => m_char(56).
	50, 0, 1,  0, 1, 224,
//G65:  __E_m_char_24(57)    => ':'.
	57, 0, 1,  0, 1, 5,
//G66:  __E_m_char_24(57)    => '{'.
	57, 0, 1,  0, 1, 13,
//G67:  __E_m_char_24(57)    => '}'.
	57, 0, 1,  0, 1, 17,
//G68:  __E_m_char_24(57)    => '.'.
	57, 0, 1,  0, 1, 21,
//G69:  __E_m_char_24(57)    => ','.
	57, 0, 1,  0, 1, 25,
//G70:  __E_m_char_24(57)    => '\''.
	57, 0, 1,  0, 1, 89,
//G71:  __E_m_char_24(57)    => '"'.
	57, 0, 1,  0, 1, 93,
//G72:  __E_m_char_24(57)    => '@'.
	57, 0, 1,  0, 1, 29,
//G73:  __E_m_char_24(57)    => '#'.
	57, 0, 1,  0, 1, 97,
//G74:  __E_m_char_24(57)    => '~'.
	57, 0, 1,  0, 1, 9,
//G75:  __N_0(85)            => __E_m_char_24(57).
	85, 0, 1,  0, 1, 228,
//G76:  m_char(56)           => graph(5) & ~( __N_0(85) ).	 # conjunctive
	56, 0, 2,  0, 1, 20,  1, 1, 340,
//G77:  m_space(52)          => ' '.
	52, 0, 1,  0, 1, 101,
//G78:  m_space(52)          => '\t'.
	52, 0, 1,  0, 1, 105,
//G79:  __E_name_25(58)      => alpha(2).
	58, 0, 1,  0, 1, 8,
//G80:  __E_name_25(58)      => '_'.
	58, 0, 1,  0, 1, 109,
//G81:  __E_name_26(59)      => alnum(3).
	59, 0, 1,  0, 1, 12,
//G82:  __E_name_26(59)      => '_'.
	59, 0, 1,  0, 1, 109,
//G83:  __E_name_27(60)      => null.
	60, 0, 1,  0, 1, 2,
//G84:  __E_name_27(60)      => __E_name_27(60) __E_name_26(59).
	60, 0, 1,  0, 2, 240, 236,
//G85:  name(49)             => __E_name_25(58) __E_name_27(60).
	49, 0, 1,  0, 2, 232, 240,
//G86:  char_lit(55)         => '\'' char_lit_char(61) '\''.
	55, 0, 1,  0, 3, 89, 244, 89,
//G87:  char_lit_char(61)    => unescaped_c(62).
	61, 0, 1,  0, 1, 248,
//G88:  char_lit_char(61)    => escaped_c(63).
	61, 0, 1,  0, 1, 252,
//G89:  __E_unescaped_c_28(64) => space(4).
	64, 0, 1,  0, 1, 16,
//G90:  __E_unescaped_c_28(64) => printable(6).
	64, 0, 1,  0, 1, 24,
//G91:  __E_unescaped_c_29(65) => '\''.
	65, 0, 1,  0, 1, 89,
//G92:  __E_unescaped_c_29(65) => '\\'.
	65, 0, 1,  0, 1, 113,
//G93:  __N_1(86)            => __E_unescaped_c_29(65).
	86, 0, 1,  0, 1, 260,
//G94:  unescaped_c(62)      => __E_unescaped_c_28(64) & ~( __N_1(86) ).	 # conjunctive
	62, 0, 2,  0, 1, 256,  1, 1, 344,
//G95:  __E_escaped_c_30(66) => '\''.
	66, 0, 1,  0, 1, 89,
//G96:  __E_escaped_c_30(66) => escape_char(67).
	66, 0, 1,  0, 1, 268,
//G97:  escaped_c(63)        => '\\' __E_escaped_c_30(66).
	63, 0, 1,  0, 2, 113, 264,
//G98:  __E_quoted_string_31(69) => null.
	69, 0, 1,  0, 1, 2,
//G99:  __E_quoted_string_31(69) => __E_quoted_string_31(69) quoted_string_char(68).
	69, 0, 1,  0, 2, 276, 272,
//G100: quoted_string(48)    => '"' __E_quoted_string_31(69) '"'.
	48, 0, 1,  0, 3, 93, 276, 93,
//G101: quoted_string_char(68) => unescaped_s(70).
	68, 0, 1,  0, 1, 280,
//G102: quoted_string_char(68) => escaped_s(71).
	68, 0, 1,  0, 1, 284,
//G103: __E_unescaped_s_32(72) => space(4).
	72, 0, 1,  0, 1, 16,
//G104: __E_unescaped_s_32(72) => printable(6).
	72, 0, 1,  0, 1, 24,
//G105: __E_unescaped_s_33(73) => '"'.
	73, 0, 1,  0, 1, 93,
//G106: __E_unescaped_s_33(73) => '\\'.
	73, 0, 1,  0, 1, 113,
//G107: __N_2(87)            => __E_unescaped_s_33(73).
	87, 0, 1,  0, 1, 292,
//G108: unescaped_s(70)      => __E_unescaped_s_32(72) & ~( __N_2(87) ).	 # conjunctive
	70, 0, 2,  0, 1, 288,  1, 1, 348,
//G109: __E_escaped_s_34(74) => '"'.
	74, 0, 1,  0, 1, 93,
//G110: __E_escaped_s_34(74) => escape_char(67).
	74, 0, 1,  0, 1, 268,
//G111: escaped_s(71)        => '\\' __E_escaped_s_34(74).
	71, 0, 1,  0, 2, 113, 296,
//G112: escape_char(67)      => 'a'.
	67, 0, 1,  0, 1, 73,
//G113: escape_char(67)      => 'b'.
	67, 0, 1,  0, 1, 45,
//G114: escape_char(67)      => 'f'.
	67, 0, 1,  0, 1, 33,
//G115: escape_char(67)      => 'n'.
	67, 0, 1,  0, 1, 61,
//G116: escape_char(67)      => 'r'.
	67, 0, 1,  0, 1, 41,
//G117: escape_char(67)      => 't'.
	67, 0, 1,  0, 1, 117,
//G118: escape_char(67)      => 'v'.
	67, 0, 1,  0, 1, 121,
//G119: escape_char(67)      => '\\'.
	67, 0, 1,  0, 1, 113,
//G120: escape_char(67)      => '/'.
	67, 0, 1,  0, 1, 125,
//G121: escape_char(67)      => esc_hex(75).
	67, 0, 1,  0, 1, 300,
//G122: escape_char(67)      => esc_u4(76).
	67, 0, 1,  0, 1, 304,
//G123: escape_char(67)      => esc_U8(77).
	67, 0, 1,  0, 1, 308,
//G124: __E_esc_hex_35(78)   => 'x'.
	78, 0, 1,  0, 1, 129,
//G125: __E_esc_hex_35(78)   => 'X'.
	78, 0, 1,  0, 1, 133,
//G126: esc_hex(75)          => __E_esc_hex_35(78) xdigit(7) xdigit(7).
	75, 0, 1,  0, 3, 312, 28, 28,
//G127: esc_u4(76)           => 'u' xdigit(7) xdigit(7) xdigit(7) xdigit(7).
	76, 0, 1,  0, 5, 57, 28, 28, 28, 28,
//G128: esc_U8(77)           => 'U' xdigit(7) xdigit(7) xdigit(7) xdigit(7) xdigit(7) xdigit(7) xdigit(7) xdigit(7).
	77, 0, 1,  0, 9, 137, 28, 28, 28, 28, 28, 28, 28, 28,
//G129: __E___36(79)         => __(17).
	79, 0, 1,  0, 1, 68,
//G130: __E___36(79)         => null.
	79, 0, 1,  0, 1, 2,
//G131: _(9)                 => __E___36(79).
	9, 0, 1,  0, 1, 316,
//G132: __E____37(80)        => space(4).
	80, 0, 1,  0, 1, 16,
//G133: __E____37(80)        => comment(81).
	80, 0, 1,  0, 1, 324,
//G134: __(17)               => __E____37(80) _(9).
	17, 0, 1,  0, 2, 320, 36,
//G135: __E_comment_38(82)   => printable(6).
	82, 0, 1,  0, 1, 24,
//G136: __E_comment_38(82)   => '\t'.
	82, 0, 1,  0, 1, 105,
//G137: __E_comment_39(83)   => null.
	83, 0, 1,  0, 1, 2,
//G138: __E_comment_39(83)   => __E_comment_39(83) __E_comment_38(82).
	83, 0, 1,  0, 2, 332, 328,
//G139: __E_comment_40(84)   => '\r'.
	84, 0, 1,  0, 1, 141,
//G140: __E_comment_40(84)   => '\n'.
	84, 0, 1,  0, 1, 145,
//G141: __E_comment_40(84)   => eof(1).
	84, 0, 1,  0, 1, 4,
//G142: comment(81)          => '#' __E_comment_39(83) __E_comment_40(84).
	81, 0, 1,  0, 3, 97, 332, 336,
};

constexpr ::idni::prod_table table{ cells, 959, nullptr, 0 };

} // namespace

const ::idni::prod_table& productions_table();
const ::idni::prod_table& productions_table() { return table; }
#endif

} // namespace tgf_test_parser_data
