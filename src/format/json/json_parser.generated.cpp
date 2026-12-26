// This file is generated from a file src/format/json/json.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
// The grammar table is data here, so it is compiled once, not per TU.
//
#include "prod_table.h"

namespace json_parser_data {

#ifndef TAU_PARSER_BUILD_HEADER_ONLY
namespace {

const std::uint32_t cells[] = {
//G0:   start(6)             => _(7) value(8) _(7).
	6, 0, 1,  0, 3, 28, 32, 28,
//G1:   __E_wire_line_0(10)  => _(7) value(8).
	10, 0, 1,  0, 2, 28, 32,
//G2:   __E_wire_line_0(10)  => null.
	10, 0, 1,  0, 1, 2,
//G3:   wire_line(9)         => __E_wire_line_0(10) _(7).
	9, 0, 1,  0, 2, 40, 28,
//G4:   __E____1(12)         => ' '.
	12, 0, 1,  0, 1, 5,
//G5:   __E____1(12)         => '\t'.
	12, 0, 1,  0, 1, 9,
//G6:   __E____1(12)         => '\r'.
	12, 0, 1,  0, 1, 13,
//G7:   __E____1(12)         => '\n'.
	12, 0, 1,  0, 1, 17,
//G8:   __(11)               => __E____1(12) _(7).
	11, 0, 1,  0, 2, 48, 28,
//G9:   __E___2(13)          => __(11).
	13, 0, 1,  0, 1, 44,
//G10:  __E___2(13)          => null.
	13, 0, 1,  0, 1, 2,
//G11:  _(7)                 => __E___2(13).
	7, 0, 1,  0, 1, 52,
//G12:  value(8)             => true_sym(14).
	8, 0, 1,  0, 1, 56,
//G13:  value(8)             => false_sym(15).
	8, 0, 1,  0, 1, 60,
//G14:  value(8)             => null_sym(16).
	8, 0, 1,  0, 1, 64,
//G15:  value(8)             => number(17).
	8, 0, 1,  0, 1, 68,
//G16:  value(8)             => q_str(18).
	8, 0, 1,  0, 1, 72,
//G17:  value(8)             => arr(19).
	8, 0, 1,  0, 1, 76,
//G18:  value(8)             => object(20).
	8, 0, 1,  0, 1, 80,
//G19:  value(8)             => nonfinite(21).	 # guarded: nonfinite
	8, 1, 1,  0, 1, 84,
//G20:  true_sym(14)         => 't' 'r' 'u' 'e'.
	14, 0, 1,  0, 4, 21, 25, 29, 33,
//G21:  false_sym(15)        => 'f' 'a' 'l' 's' 'e'.
	15, 0, 1,  0, 5, 37, 41, 45, 49, 33,
//G22:  null_sym(16)         => 'n' 'u' 'l' 'l'.
	16, 0, 1,  0, 4, 53, 29, 45, 45,
//G23:  nonfinite(21)        => 'N' 'a' 'N'.
	21, 0, 1,  0, 3, 57, 41, 57,
//G24:  nonfinite(21)        => 'I' 'n' 'f' 'i' 'n' 'i' 't' 'y'.
	21, 0, 1,  0, 8, 61, 53, 37, 65, 53, 65, 21, 69,
//G25:  nonfinite(21)        => '-' 'I' 'n' 'f' 'i' 'n' 'i' 't' 'y'.
	21, 0, 1,  0, 9, 73, 61, 53, 37, 65, 53, 65, 21, 69,
//G26:  __E_number_3(22)     => '-'.
	22, 0, 1,  0, 1, 73,
//G27:  __E_number_3(22)     => null.
	22, 0, 1,  0, 1, 2,
//G28:  __E_number_4(25)     => fractional(24).
	25, 0, 1,  0, 1, 96,
//G29:  __E_number_4(25)     => null.
	25, 0, 1,  0, 1, 2,
//G30:  __E_number_5(27)     => exponent(26).
	27, 0, 1,  0, 1, 104,
//G31:  __E_number_5(27)     => null.
	27, 0, 1,  0, 1, 2,
//G32:  number(17)           => __E_number_3(22) integral(23) __E_number_4(25) __E_number_5(27).
	17, 0, 1,  0, 4, 88, 92, 100, 108,
//G33:  zero(28)             => '0'.
	28, 0, 1,  0, 1, 77,
//G34:  __N_0(55)            => zero(28).
	55, 0, 1,  0, 1, 112,
//G35:  nonzerodigit(29)     => digit(1) & ascii(3) & ~( __N_0(55) ).	 # conjunctive
	29, 0, 3,  0, 1, 4,  0, 1, 12,  1, 1, 220,
//G36:  __E_nzintegral_6(32) => null.
	32, 0, 1,  0, 1, 2,
//G37:  __E_nzintegral_6(32) => __E_nzintegral_6(32) ascii_digit(31).
	32, 0, 1,  0, 2, 128, 124,
//G38:  nzintegral(30)       => nonzerodigit(29) __E_nzintegral_6(32).
	30, 0, 1,  0, 2, 116, 128,
//G39:  integral(23)         => '0'.
	23, 0, 1,  0, 1, 77,
//G40:  integral(23)         => nzintegral(30).
	23, 0, 1,  0, 1, 120,
//G41:  __E_fractional_7(33) => ascii_digit(31).
	33, 0, 1,  0, 1, 124,
//G42:  __E_fractional_7(33) => __E_fractional_7(33) ascii_digit(31).
	33, 0, 1,  0, 2, 132, 124,
//G43:  fractional(24)       => '.' __E_fractional_7(33).
	24, 0, 1,  0, 2, 81, 132,
//G44:  __E_exponent_8(34)   => 'e'.
	34, 0, 1,  0, 1, 33,
//G45:  __E_exponent_8(34)   => 'E'.
	34, 0, 1,  0, 1, 85,
//G46:  __E_exponent_9(35)   => '+'.
	35, 0, 1,  0, 1, 89,
//G47:  __E_exponent_9(35)   => '-'.
	35, 0, 1,  0, 1, 73,
//G48:  __E_exponent_9(35)   => null.
	35, 0, 1,  0, 1, 2,
//G49:  __E_exponent_10(36)  => ascii_digit(31).
	36, 0, 1,  0, 1, 124,
//G50:  __E_exponent_10(36)  => __E_exponent_10(36) ascii_digit(31).
	36, 0, 1,  0, 2, 144, 124,
//G51:  exponent(26)         => __E_exponent_8(34) __E_exponent_9(35) __E_exponent_10(36).
	26, 0, 1,  0, 3, 136, 140, 144,
//G52:  ascii_digit(31)      => digit(1) & ascii(3).	 # conjunctive
	31, 0, 2,  0, 1, 4,  0, 1, 12,
//G53:  __E_q_str_11(38)     => unescaped(39).
	38, 0, 1,  0, 1, 156,
//G54:  __E_q_str_11(38)     => escaped(40).
	38, 0, 1,  0, 1, 160,
//G55:  __E_q_str_12(41)     => null.
	41, 0, 1,  0, 1, 2,
//G56:  __E_q_str_12(41)     => __E_q_str_12(41) __E_q_str_11(38).
	41, 0, 1,  0, 2, 164, 152,
//G57:  str(37)              => __E_q_str_12(41).
	37, 0, 1,  0, 1, 164,
//G58:  q_str(18)            => '"' str(37) '"'.
	18, 0, 1,  0, 3, 93, 148, 93,
//G59:  __E_unescaped_13(42) => '"'.
	42, 0, 1,  0, 1, 93,
//G60:  __E_unescaped_13(42) => '\\'.
	42, 0, 1,  0, 1, 97,
//G61:  __N_1(56)            => '\x7f'.
	56, 0, 1,  0, 1, 101,
//G62:  __E_unescaped_13(42) => cntrl(5) & ascii(3) & ~( __N_1(56) ).	 # conjunctive
	42, 0, 3,  0, 1, 20,  0, 1, 12,  1, 1, 224,
//G63:  __N_2(57)            => __E_unescaped_13(42).
	57, 0, 1,  0, 1, 168,
//G64:  unescaped(39)        => any(2) & ~( __N_2(57) ).	 # conjunctive
	39, 0, 2,  0, 1, 8,  1, 1, 228,
//G65:  esc(43)              => '\\'.
	43, 0, 1,  0, 1, 97,
//G66:  __E_escaped_14(44)   => '"'.
	44, 0, 1,  0, 1, 93,
//G67:  __E_escaped_14(44)   => '\\'.
	44, 0, 1,  0, 1, 97,
//G68:  __E_escaped_14(44)   => '/'.
	44, 0, 1,  0, 1, 105,
//G69:  __E_escaped_14(44)   => 'b'.
	44, 0, 1,  0, 1, 109,
//G70:  __E_escaped_14(44)   => 'f'.
	44, 0, 1,  0, 1, 37,
//G71:  __E_escaped_14(44)   => 'n'.
	44, 0, 1,  0, 1, 53,
//G72:  __E_escaped_14(44)   => 'r'.
	44, 0, 1,  0, 1, 25,
//G73:  __E_escaped_14(44)   => 't'.
	44, 0, 1,  0, 1, 21,
//G74:  __E_escaped_14(44)   => uni_cp(45).
	44, 0, 1,  0, 1, 180,
//G75:  escaped(40)          => esc(43) __E_escaped_14(44).
	40, 0, 1,  0, 2, 172, 176,
//G76:  uni_cp(45)           => 'u' ascii_xdigit(46) ascii_xdigit(46) ascii_xdigit(46) ascii_xdigit(46).
	45, 0, 1,  0, 5, 29, 184, 184, 184, 184,
//G77:  ascii_xdigit(46)     => xdigit(4) & ascii(3).	 # conjunctive
	46, 0, 2,  0, 1, 16,  0, 1, 12,
//G78:  __E_arr_15(47)       => values(48) _(7).
	47, 0, 1,  0, 2, 192, 28,
//G79:  __E_arr_15(47)       => null.
	47, 0, 1,  0, 1, 2,
//G80:  arr(19)              => '[' _(7) __E_arr_15(47) ']'.
	19, 0, 1,  0, 4, 113, 28, 188, 117,
//G81:  __E_values_16(49)    => _(7) ',' _(7) value(8).
	49, 0, 1,  0, 4, 28, 121, 28, 32,
//G82:  __E_values_17(50)    => null.
	50, 0, 1,  0, 1, 2,
//G83:  __E_values_17(50)    => __E_values_17(50) __E_values_16(49).
	50, 0, 1,  0, 2, 200, 196,
//G84:  values(48)           => value(8) __E_values_17(50).
	48, 0, 1,  0, 2, 32, 200,
//G85:  __E___E_object_18_19(53) => _(7) ',' _(7) object_pair(52).
	53, 0, 1,  0, 4, 28, 121, 28, 208,
//G86:  __E___E_object_18_20(54) => null.
	54, 0, 1,  0, 1, 2,
//G87:  __E___E_object_18_20(54) => __E___E_object_18_20(54) __E___E_object_18_19(53).
	54, 0, 1,  0, 2, 216, 212,
//G88:  __E_object_18(51)    => object_pair(52) __E___E_object_18_20(54) _(7).
	51, 0, 1,  0, 3, 208, 216, 28,
//G89:  __E_object_18(51)    => null.
	51, 0, 1,  0, 1, 2,
//G90:  object(20)           => '{' _(7) __E_object_18(51) '}'.
	20, 0, 1,  0, 4, 125, 28, 204, 129,
//G91:  object_pair(52)      => q_str(18) _(7) ':' _(7) value(8).
	52, 0, 1,  0, 5, 72, 28, 133, 28, 32,
};

const char* const guards[] = {
	"nonfinite"
};

constexpr ::idni::prod_table table{ cells, 645,
	guards, 1 };

} // namespace

const ::idni::prod_table& productions_table();
const ::idni::prod_table& productions_table() { return table; }
#endif

} // namespace json_parser_data
