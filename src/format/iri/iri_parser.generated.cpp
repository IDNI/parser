// This file is generated from a file src/format/iri/iri.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
// The grammar table is data here, so it is compiled once, not per TU.
//
#include "prod_table.h"

namespace iri_parser_data {

#ifndef TAU_PARSER_BUILD_HEADER_ONLY
namespace {

const std::uint32_t cells[] = {
//G0:   __E_iri_0(4)         => '?' iquery(5).
	4, 0, 1,  0, 2, 5, 20,
//G1:   __E_iri_0(4)         => null.
	4, 0, 1,  0, 1, 2,
//G2:   __E_iri_1(6)         => '#' ifragment(7).
	6, 0, 1,  0, 2, 9, 28,
//G3:   __E_iri_1(6)         => null.
	6, 0, 1,  0, 1, 2,
//G4:   iri(1)               => scheme(2) ':' ihier_part(3) __E_iri_0(4) __E_iri_1(6).
	1, 0, 1,  0, 5, 8, 13, 12, 16, 24,
//G5:   ihier_part(3)        => '/' '/' iauthority(8) ipath_abempty(9).
	3, 0, 1,  0, 4, 17, 17, 32, 36,
//G6:   ihier_part(3)        => ipath_absolute(10).
	3, 0, 1,  0, 1, 40,
//G7:   ihier_part(3)        => ipath_rootless(11).
	3, 0, 1,  0, 1, 44,
//G8:   ihier_part(3)        => ipath_empty(12).
	3, 0, 1,  0, 1, 48,
//G9:   iri_reference(13)    => iri(1).
	13, 0, 1,  0, 1, 4,
//G10:  iri_reference(13)    => irelative_ref(14).
	13, 0, 1,  0, 1, 56,
//G11:  __E_absolute_iri_2(16) => '?' iquery(5).
	16, 0, 1,  0, 2, 5, 20,
//G12:  __E_absolute_iri_2(16) => null.
	16, 0, 1,  0, 1, 2,
//G13:  absolute_iri(15)     => scheme(2) ':' ihier_part(3) __E_absolute_iri_2(16).
	15, 0, 1,  0, 4, 8, 13, 12, 64,
//G14:  __E_irelative_ref_3(18) => '?' iquery(5).
	18, 0, 1,  0, 2, 5, 20,
//G15:  __E_irelative_ref_3(18) => null.
	18, 0, 1,  0, 1, 2,
//G16:  __E_irelative_ref_4(19) => '#' ifragment(7).
	19, 0, 1,  0, 2, 9, 28,
//G17:  __E_irelative_ref_4(19) => null.
	19, 0, 1,  0, 1, 2,
//G18:  irelative_ref(14)    => irelative_part(17) __E_irelative_ref_3(18) __E_irelative_ref_4(19).
	14, 0, 1,  0, 3, 68, 72, 76,
//G19:  irelative_part(17)   => '/' '/' iauthority(8) ipath_abempty(9).
	17, 0, 1,  0, 4, 17, 17, 32, 36,
//G20:  irelative_part(17)   => ipath_absolute(10).
	17, 0, 1,  0, 1, 40,
//G21:  irelative_part(17)   => ipath_noscheme(20).
	17, 0, 1,  0, 1, 80,
//G22:  irelative_part(17)   => ipath_empty(12).
	17, 0, 1,  0, 1, 48,
//G23:  __E_iauthority_5(21) => iuserinfo(22) '@'.
	21, 0, 1,  0, 2, 88, 21,
//G24:  __E_iauthority_5(21) => null.
	21, 0, 1,  0, 1, 2,
//G25:  __E_iauthority_6(24) => ':' port(25).
	24, 0, 1,  0, 2, 13, 100,
//G26:  __E_iauthority_6(24) => null.
	24, 0, 1,  0, 1, 2,
//G27:  iauthority(8)        => __E_iauthority_5(21) ihost(23) __E_iauthority_6(24).
	8, 0, 1,  0, 3, 84, 92, 96,
//G28:  __E_iuserinfo_7(26)  => iunreserved(27).
	26, 0, 1,  0, 1, 108,
//G29:  __E_iuserinfo_7(26)  => pct_encoded(28).
	26, 0, 1,  0, 1, 112,
//G30:  __E_iuserinfo_7(26)  => sub_delims(29).
	26, 0, 1,  0, 1, 116,
//G31:  __E_iuserinfo_7(26)  => ':'.
	26, 0, 1,  0, 1, 13,
//G32:  __E_iuserinfo_8(30)  => null.
	30, 0, 1,  0, 1, 2,
//G33:  __E_iuserinfo_8(30)  => __E_iuserinfo_8(30) __E_iuserinfo_7(26).
	30, 0, 1,  0, 2, 120, 104,
//G34:  iuserinfo(22)        => __E_iuserinfo_8(30).
	22, 0, 1,  0, 1, 120,
//G35:  ihost(23)            => ip_literal(31).
	23, 0, 1,  0, 1, 124,
//G36:  ihost(23)            => ipv4address(32).
	23, 0, 1,  0, 1, 128,
//G37:  ihost(23)            => ireg_name(33).
	23, 0, 1,  0, 1, 132,
//G38:  __E_ireg_name_9(34)  => iunreserved(27).
	34, 0, 1,  0, 1, 108,
//G39:  __E_ireg_name_9(34)  => pct_encoded(28).
	34, 0, 1,  0, 1, 112,
//G40:  __E_ireg_name_9(34)  => sub_delims(29).
	34, 0, 1,  0, 1, 116,
//G41:  __E_ireg_name_10(35) => null.
	35, 0, 1,  0, 1, 2,
//G42:  __E_ireg_name_10(35) => __E_ireg_name_10(35) __E_ireg_name_9(34).
	35, 0, 1,  0, 2, 140, 136,
//G43:  ireg_name(33)        => __E_ireg_name_10(35).
	33, 0, 1,  0, 1, 140,
//G44:  ipath(36)            => ipath_abempty(9).
	36, 0, 1,  0, 1, 36,
//G45:  ipath(36)            => ipath_absolute(10).
	36, 0, 1,  0, 1, 40,
//G46:  ipath(36)            => ipath_noscheme(20).
	36, 0, 1,  0, 1, 80,
//G47:  ipath(36)            => ipath_rootless(11).
	36, 0, 1,  0, 1, 44,
//G48:  ipath(36)            => ipath_empty(12).
	36, 0, 1,  0, 1, 48,
//G49:  __E_ipath_abempty_11(37) => '/' isegment(38).
	37, 0, 1,  0, 2, 17, 152,
//G50:  __E_ipath_abempty_12(39) => null.
	39, 0, 1,  0, 1, 2,
//G51:  __E_ipath_abempty_12(39) => __E_ipath_abempty_12(39) __E_ipath_abempty_11(37).
	39, 0, 1,  0, 2, 156, 148,
//G52:  ipath_abempty(9)     => __E_ipath_abempty_12(39).
	9, 0, 1,  0, 1, 156,
//G53:  __E___E_ipath_absolute_13_14(42) => '/' isegment(38).
	42, 0, 1,  0, 2, 17, 152,
//G54:  __E___E_ipath_absolute_13_15(43) => null.
	43, 0, 1,  0, 1, 2,
//G55:  __E___E_ipath_absolute_13_15(43) => __E___E_ipath_absolute_13_15(43) __E___E_ipath_absolute_13_14(42).
	43, 0, 1,  0, 2, 172, 168,
//G56:  __E_ipath_absolute_13(40) => isegment_nz(41) __E___E_ipath_absolute_13_15(43).
	40, 0, 1,  0, 2, 164, 172,
//G57:  __E_ipath_absolute_13(40) => null.
	40, 0, 1,  0, 1, 2,
//G58:  ipath_absolute(10)   => '/' __E_ipath_absolute_13(40).
	10, 0, 1,  0, 2, 17, 160,
//G59:  __E_ipath_noscheme_16(45) => '/' isegment(38).
	45, 0, 1,  0, 2, 17, 152,
//G60:  __E_ipath_noscheme_17(46) => null.
	46, 0, 1,  0, 1, 2,
//G61:  __E_ipath_noscheme_17(46) => __E_ipath_noscheme_17(46) __E_ipath_noscheme_16(45).
	46, 0, 1,  0, 2, 184, 180,
//G62:  ipath_noscheme(20)   => isegment_nz_nc(44) __E_ipath_noscheme_17(46).
	20, 0, 1,  0, 2, 176, 184,
//G63:  __E_ipath_rootless_18(47) => '/' isegment(38).
	47, 0, 1,  0, 2, 17, 152,
//G64:  __E_ipath_rootless_19(48) => null.
	48, 0, 1,  0, 1, 2,
//G65:  __E_ipath_rootless_19(48) => __E_ipath_rootless_19(48) __E_ipath_rootless_18(47).
	48, 0, 1,  0, 2, 192, 188,
//G66:  ipath_rootless(11)   => isegment_nz(41) __E_ipath_rootless_19(48).
	11, 0, 1,  0, 2, 164, 192,
//G67:  ipath_empty(12)      => null.
	12, 0, 1,  0, 1, 2,
//G68:  __E_isegment_20(50)  => null.
	50, 0, 1,  0, 1, 2,
//G69:  __E_isegment_20(50)  => __E_isegment_20(50) ipchar(49).
	50, 0, 1,  0, 2, 200, 196,
//G70:  isegment(38)         => __E_isegment_20(50).
	38, 0, 1,  0, 1, 200,
//G71:  __E_isegment_nz_21(51) => ipchar(49).
	51, 0, 1,  0, 1, 196,
//G72:  __E_isegment_nz_21(51) => __E_isegment_nz_21(51) ipchar(49).
	51, 0, 1,  0, 2, 204, 196,
//G73:  isegment_nz(41)      => __E_isegment_nz_21(51).
	41, 0, 1,  0, 1, 204,
//G74:  __E_isegment_nz_nc_22(52) => iunreserved(27).
	52, 0, 1,  0, 1, 108,
//G75:  __E_isegment_nz_nc_22(52) => pct_encoded(28).
	52, 0, 1,  0, 1, 112,
//G76:  __E_isegment_nz_nc_22(52) => sub_delims(29).
	52, 0, 1,  0, 1, 116,
//G77:  __E_isegment_nz_nc_22(52) => '@'.
	52, 0, 1,  0, 1, 21,
//G78:  __E_isegment_nz_nc_23(53) => __E_isegment_nz_nc_22(52).
	53, 0, 1,  0, 1, 208,
//G79:  __E_isegment_nz_nc_23(53) => __E_isegment_nz_nc_23(53) __E_isegment_nz_nc_22(52).
	53, 0, 1,  0, 2, 212, 208,
//G80:  isegment_nz_nc(44)   => __E_isegment_nz_nc_23(53).
	44, 0, 1,  0, 1, 212,
//G81:  ipchar(49)           => iunreserved(27).
	49, 0, 1,  0, 1, 108,
//G82:  ipchar(49)           => pct_encoded(28).
	49, 0, 1,  0, 1, 112,
//G83:  ipchar(49)           => sub_delims(29).
	49, 0, 1,  0, 1, 116,
//G84:  ipchar(49)           => ':'.
	49, 0, 1,  0, 1, 13,
//G85:  ipchar(49)           => '@'.
	49, 0, 1,  0, 1, 21,
//G86:  __E_iquery_24(54)    => ipchar(49).
	54, 0, 1,  0, 1, 196,
//G87:  __E_iquery_24(54)    => iprivate(55).
	54, 0, 1,  0, 1, 220,
//G88:  __E_iquery_24(54)    => '/'.
	54, 0, 1,  0, 1, 17,
//G89:  __E_iquery_24(54)    => '?'.
	54, 0, 1,  0, 1, 5,
//G90:  __E_iquery_25(56)    => null.
	56, 0, 1,  0, 1, 2,
//G91:  __E_iquery_25(56)    => __E_iquery_25(56) __E_iquery_24(54).
	56, 0, 1,  0, 2, 224, 216,
//G92:  iquery(5)            => __E_iquery_25(56).
	5, 0, 1,  0, 1, 224,
//G93:  __E_ifragment_26(57) => ipchar(49).
	57, 0, 1,  0, 1, 196,
//G94:  __E_ifragment_26(57) => '/'.
	57, 0, 1,  0, 1, 17,
//G95:  __E_ifragment_26(57) => '?'.
	57, 0, 1,  0, 1, 5,
//G96:  __E_ifragment_27(58) => null.
	58, 0, 1,  0, 1, 2,
//G97:  __E_ifragment_27(58) => __E_ifragment_27(58) __E_ifragment_26(57).
	58, 0, 1,  0, 2, 232, 228,
//G98:  ifragment(7)         => __E_ifragment_27(58).
	7, 0, 1,  0, 1, 232,
//G99:  iunreserved(27)      => alpha(59).
	27, 0, 1,  0, 1, 236,
//G100: iunreserved(27)      => digit(60).
	27, 0, 1,  0, 1, 240,
//G101: iunreserved(27)      => '-'.
	27, 0, 1,  0, 1, 25,
//G102: iunreserved(27)      => '.'.
	27, 0, 1,  0, 1, 29,
//G103: iunreserved(27)      => '_'.
	27, 0, 1,  0, 1, 33,
//G104: iunreserved(27)      => '~'.
	27, 0, 1,  0, 1, 37,
//G105: iunreserved(27)      => ucschar(61).
	27, 0, 1,  0, 1, 244,
//G106: ucschar(61)          => __E_range_00A0_D7FF(62).
	61, 0, 1,  0, 1, 248,
//G107: ucschar(61)          => __E_range_F900_FDCF(63).
	61, 0, 1,  0, 1, 252,
//G108: ucschar(61)          => __E_range_FDF0_FFEF(64).
	61, 0, 1,  0, 1, 256,
//G109: ucschar(61)          => __E_range_10000_1FFFD(65).
	61, 0, 1,  0, 1, 260,
//G110: ucschar(61)          => __E_range_20000_2FFFD(66).
	61, 0, 1,  0, 1, 264,
//G111: ucschar(61)          => __E_range_30000_3FFFD(67).
	61, 0, 1,  0, 1, 268,
//G112: ucschar(61)          => __E_range_40000_4FFFD(68).
	61, 0, 1,  0, 1, 272,
//G113: ucschar(61)          => __E_range_50000_5FFFD(69).
	61, 0, 1,  0, 1, 276,
//G114: ucschar(61)          => __E_range_60000_6FFFD(70).
	61, 0, 1,  0, 1, 280,
//G115: ucschar(61)          => __E_range_70000_7FFFD(71).
	61, 0, 1,  0, 1, 284,
//G116: ucschar(61)          => __E_range_80000_8FFFD(72).
	61, 0, 1,  0, 1, 288,
//G117: ucschar(61)          => __E_range_90000_9FFFD(73).
	61, 0, 1,  0, 1, 292,
//G118: ucschar(61)          => __E_range_A0000_AFFFD(74).
	61, 0, 1,  0, 1, 296,
//G119: ucschar(61)          => __E_range_B0000_BFFFD(75).
	61, 0, 1,  0, 1, 300,
//G120: ucschar(61)          => __E_range_C0000_CFFFD(76).
	61, 0, 1,  0, 1, 304,
//G121: ucschar(61)          => __E_range_D0000_DFFFD(77).
	61, 0, 1,  0, 1, 308,
//G122: ucschar(61)          => __E_range_E1000_EFFFD(78).
	61, 0, 1,  0, 1, 312,
//G123: iprivate(55)         => __E_range_E000_F8FF(79).
	55, 0, 1,  0, 1, 316,
//G124: iprivate(55)         => __E_range_F0000_FFFFD(80).
	55, 0, 1,  0, 1, 320,
//G125: iprivate(55)         => __E_range_100000_10FFFD(81).
	55, 0, 1,  0, 1, 324,
//G126: __E_scheme_28(82)    => alpha(59).
	82, 0, 1,  0, 1, 236,
//G127: __E_scheme_28(82)    => digit(60).
	82, 0, 1,  0, 1, 240,
//G128: __E_scheme_28(82)    => '+'.
	82, 0, 1,  0, 1, 41,
//G129: __E_scheme_28(82)    => '-'.
	82, 0, 1,  0, 1, 25,
//G130: __E_scheme_28(82)    => '.'.
	82, 0, 1,  0, 1, 29,
//G131: __E_scheme_29(83)    => null.
	83, 0, 1,  0, 1, 2,
//G132: __E_scheme_29(83)    => __E_scheme_29(83) __E_scheme_28(82).
	83, 0, 1,  0, 2, 332, 328,
//G133: scheme(2)            => alpha(59) __E_scheme_29(83).
	2, 0, 1,  0, 2, 236, 332,
//G134: __E_port_30(84)      => null.
	84, 0, 1,  0, 1, 2,
//G135: __E_port_30(84)      => __E_port_30(84) digit(60).
	84, 0, 1,  0, 2, 336, 240,
//G136: port(25)             => __E_port_30(84).
	25, 0, 1,  0, 1, 336,
//G137: __E_ip_literal_31(85) => ipv6address(86).
	85, 0, 1,  0, 1, 344,
//G138: __E_ip_literal_31(85) => ipvfuture(87).
	85, 0, 1,  0, 1, 348,
//G139: ip_literal(31)       => '[' __E_ip_literal_31(85) ']'.
	31, 0, 1,  0, 3, 45, 340, 49,
//G140: __E_ipvfuture_32(88) => 'v'.
	88, 0, 1,  0, 1, 53,
//G141: __E_ipvfuture_32(88) => 'V'.
	88, 0, 1,  0, 1, 57,
//G142: __E_ipvfuture_33(90) => hexdig(89).
	90, 0, 1,  0, 1, 356,
//G143: __E_ipvfuture_33(90) => __E_ipvfuture_33(90) hexdig(89).
	90, 0, 1,  0, 2, 360, 356,
//G144: __E_ipvfuture_34(91) => unreserved(92).
	91, 0, 1,  0, 1, 368,
//G145: __E_ipvfuture_34(91) => sub_delims(29).
	91, 0, 1,  0, 1, 116,
//G146: __E_ipvfuture_34(91) => ':'.
	91, 0, 1,  0, 1, 13,
//G147: __E_ipvfuture_35(93) => __E_ipvfuture_34(91).
	93, 0, 1,  0, 1, 364,
//G148: __E_ipvfuture_35(93) => __E_ipvfuture_35(93) __E_ipvfuture_34(91).
	93, 0, 1,  0, 2, 372, 364,
//G149: ipvfuture(87)        => __E_ipvfuture_32(88) __E_ipvfuture_33(90) '.' __E_ipvfuture_35(93).
	87, 0, 1,  0, 4, 352, 360, 29, 372,
//G150: ipv6address(86)      => h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) ls32(95).
	86, 0, 1,  0, 7, 376, 376, 376, 376, 376, 376, 380,
//G151: ipv6address(86)      => ':' ':' h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) ls32(95).
	86, 0, 1,  0, 8, 13, 13, 376, 376, 376, 376, 376, 380,
//G152: __E_ipv6address_36(96) => h16(97).
	96, 0, 1,  0, 1, 388,
//G153: __E_ipv6address_36(96) => null.
	96, 0, 1,  0, 1, 2,
//G154: ipv6address(86)      => __E_ipv6address_36(96) ':' ':' h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) ls32(95).
	86, 0, 1,  0, 8, 384, 13, 13, 376, 376, 376, 376, 380,
//G155: __E_ipv6address_37(98) => h16_colon_upto_1(99) h16(97).
	98, 0, 1,  0, 2, 396, 388,
//G156: __E_ipv6address_37(98) => null.
	98, 0, 1,  0, 1, 2,
//G157: ipv6address(86)      => __E_ipv6address_37(98) ':' ':' h16_colon(94) h16_colon(94) h16_colon(94) ls32(95).
	86, 0, 1,  0, 7, 392, 13, 13, 376, 376, 376, 380,
//G158: __E_ipv6address_38(100) => h16_colon_upto_2(101) h16(97).
	100, 0, 1,  0, 2, 404, 388,
//G159: __E_ipv6address_38(100) => null.
	100, 0, 1,  0, 1, 2,
//G160: ipv6address(86)      => __E_ipv6address_38(100) ':' ':' h16_colon(94) h16_colon(94) ls32(95).
	86, 0, 1,  0, 6, 400, 13, 13, 376, 376, 380,
//G161: __E_ipv6address_39(102) => h16_colon_upto_3(103) h16(97).
	102, 0, 1,  0, 2, 412, 388,
//G162: __E_ipv6address_39(102) => null.
	102, 0, 1,  0, 1, 2,
//G163: ipv6address(86)      => __E_ipv6address_39(102) ':' ':' h16_colon(94) ls32(95).
	86, 0, 1,  0, 5, 408, 13, 13, 376, 380,
//G164: __E_ipv6address_40(104) => h16_colon_upto_4(105) h16(97).
	104, 0, 1,  0, 2, 420, 388,
//G165: __E_ipv6address_40(104) => null.
	104, 0, 1,  0, 1, 2,
//G166: ipv6address(86)      => __E_ipv6address_40(104) ':' ':' ls32(95).
	86, 0, 1,  0, 4, 416, 13, 13, 380,
//G167: __E_ipv6address_41(106) => h16_colon_upto_5(107) h16(97).
	106, 0, 1,  0, 2, 428, 388,
//G168: __E_ipv6address_41(106) => null.
	106, 0, 1,  0, 1, 2,
//G169: ipv6address(86)      => __E_ipv6address_41(106) ':' ':' h16(97).
	86, 0, 1,  0, 4, 424, 13, 13, 388,
//G170: __E_ipv6address_42(108) => h16_colon_upto_6(109) h16(97).
	108, 0, 1,  0, 2, 436, 388,
//G171: __E_ipv6address_42(108) => null.
	108, 0, 1,  0, 1, 2,
//G172: ipv6address(86)      => __E_ipv6address_42(108) ':' ':'.
	86, 0, 1,  0, 3, 432, 13, 13,
//G173: h16_colon(94)        => h16(97) ':'.
	94, 0, 1,  0, 2, 388, 13,
//G174: __E_h16_colon_upto_1_43(110) => h16_colon(94).
	110, 0, 1,  0, 1, 376,
//G175: __E_h16_colon_upto_1_43(110) => null.
	110, 0, 1,  0, 1, 2,
//G176: h16_colon_upto_1(99) => __E_h16_colon_upto_1_43(110).
	99, 0, 1,  0, 1, 440,
//G177: __E_h16_colon_upto_2_44(111) => h16_colon(94) h16_colon_upto_1(99).
	111, 0, 1,  0, 2, 376, 396,
//G178: __E_h16_colon_upto_2_44(111) => null.
	111, 0, 1,  0, 1, 2,
//G179: h16_colon_upto_2(101) => __E_h16_colon_upto_2_44(111).
	101, 0, 1,  0, 1, 444,
//G180: __E_h16_colon_upto_3_45(112) => h16_colon(94) h16_colon_upto_2(101).
	112, 0, 1,  0, 2, 376, 404,
//G181: __E_h16_colon_upto_3_45(112) => null.
	112, 0, 1,  0, 1, 2,
//G182: h16_colon_upto_3(103) => __E_h16_colon_upto_3_45(112).
	103, 0, 1,  0, 1, 448,
//G183: __E_h16_colon_upto_4_46(113) => h16_colon(94) h16_colon_upto_3(103).
	113, 0, 1,  0, 2, 376, 412,
//G184: __E_h16_colon_upto_4_46(113) => null.
	113, 0, 1,  0, 1, 2,
//G185: h16_colon_upto_4(105) => __E_h16_colon_upto_4_46(113).
	105, 0, 1,  0, 1, 452,
//G186: __E_h16_colon_upto_5_47(114) => h16_colon(94) h16_colon_upto_4(105).
	114, 0, 1,  0, 2, 376, 420,
//G187: __E_h16_colon_upto_5_47(114) => null.
	114, 0, 1,  0, 1, 2,
//G188: h16_colon_upto_5(107) => __E_h16_colon_upto_5_47(114).
	107, 0, 1,  0, 1, 456,
//G189: __E_h16_colon_upto_6_48(115) => h16_colon(94) h16_colon_upto_5(107).
	115, 0, 1,  0, 2, 376, 428,
//G190: __E_h16_colon_upto_6_48(115) => null.
	115, 0, 1,  0, 1, 2,
//G191: h16_colon_upto_6(109) => __E_h16_colon_upto_6_48(115).
	109, 0, 1,  0, 1, 460,
//G192: __E___E___E_h16_49_50_51(118) => hexdig(89).
	118, 0, 1,  0, 1, 356,
//G193: __E___E___E_h16_49_50_51(118) => null.
	118, 0, 1,  0, 1, 2,
//G194: __E___E_h16_49_50(117) => hexdig(89) __E___E___E_h16_49_50_51(118).
	117, 0, 1,  0, 2, 356, 472,
//G195: __E___E_h16_49_50(117) => null.
	117, 0, 1,  0, 1, 2,
//G196: __E_h16_49(116)      => hexdig(89) __E___E_h16_49_50(117).
	116, 0, 1,  0, 2, 356, 468,
//G197: __E_h16_49(116)      => null.
	116, 0, 1,  0, 1, 2,
//G198: h16(97)              => hexdig(89) __E_h16_49(116).
	97, 0, 1,  0, 2, 356, 464,
//G199: ls32(95)             => h16(97) ':' h16(97).
	95, 0, 1,  0, 3, 388, 13, 388,
//G200: ls32(95)             => ipv4address(32).
	95, 0, 1,  0, 1, 128,
//G201: ipv4address(32)      => dec_octet(119) '.' dec_octet(119) '.' dec_octet(119) '.' dec_octet(119).
	32, 0, 1,  0, 7, 476, 29, 476, 29, 476, 29, 476,
//G202: dec_octet(119)       => digit(60).
	119, 0, 1,  0, 1, 240,
//G203: dec_octet(119)       => __E_range_0031_0039(120) digit(60).
	119, 0, 1,  0, 2, 480, 240,
//G204: dec_octet(119)       => '1' digit(60) digit(60).
	119, 0, 1,  0, 3, 61, 240, 240,
//G205: dec_octet(119)       => '2' __E_range_0030_0034(121) digit(60).
	119, 0, 1,  0, 3, 65, 484, 240,
//G206: dec_octet(119)       => '2' '5' __E_range_0030_0035(122).
	119, 0, 1,  0, 3, 65, 69, 488,
//G207: pct_encoded(28)      => '%' hexdig(89) hexdig(89).
	28, 0, 1,  0, 3, 73, 356, 356,
//G208: unreserved(92)       => alpha(59).
	92, 0, 1,  0, 1, 236,
//G209: unreserved(92)       => digit(60).
	92, 0, 1,  0, 1, 240,
//G210: unreserved(92)       => '-'.
	92, 0, 1,  0, 1, 25,
//G211: unreserved(92)       => '.'.
	92, 0, 1,  0, 1, 29,
//G212: unreserved(92)       => '_'.
	92, 0, 1,  0, 1, 33,
//G213: unreserved(92)       => '~'.
	92, 0, 1,  0, 1, 37,
//G214: reserved(123)        => gen_delims(124).
	123, 0, 1,  0, 1, 496,
//G215: reserved(123)        => sub_delims(29).
	123, 0, 1,  0, 1, 116,
//G216: gen_delims(124)      => ':'.
	124, 0, 1,  0, 1, 13,
//G217: gen_delims(124)      => '/'.
	124, 0, 1,  0, 1, 17,
//G218: gen_delims(124)      => '?'.
	124, 0, 1,  0, 1, 5,
//G219: gen_delims(124)      => '#'.
	124, 0, 1,  0, 1, 9,
//G220: gen_delims(124)      => '['.
	124, 0, 1,  0, 1, 45,
//G221: gen_delims(124)      => ']'.
	124, 0, 1,  0, 1, 49,
//G222: gen_delims(124)      => '@'.
	124, 0, 1,  0, 1, 21,
//G223: sub_delims(29)       => '!'.
	29, 0, 1,  0, 1, 77,
//G224: sub_delims(29)       => '$'.
	29, 0, 1,  0, 1, 81,
//G225: sub_delims(29)       => '&'.
	29, 0, 1,  0, 1, 85,
//G226: sub_delims(29)       => '\''.
	29, 0, 1,  0, 1, 89,
//G227: sub_delims(29)       => '('.
	29, 0, 1,  0, 1, 93,
//G228: sub_delims(29)       => ')'.
	29, 0, 1,  0, 1, 97,
//G229: sub_delims(29)       => '*'.
	29, 0, 1,  0, 1, 101,
//G230: sub_delims(29)       => '+'.
	29, 0, 1,  0, 1, 41,
//G231: sub_delims(29)       => ','.
	29, 0, 1,  0, 1, 105,
//G232: sub_delims(29)       => ';'.
	29, 0, 1,  0, 1, 109,
//G233: sub_delims(29)       => '='.
	29, 0, 1,  0, 1, 113,
//G234: alpha(59)            => __E_range_0061_007A(125).
	59, 0, 1,  0, 1, 500,
//G235: alpha(59)            => __E_range_0041_005A(126).
	59, 0, 1,  0, 1, 504,
//G236: digit(60)            => __E_range_0030_0039(127).
	60, 0, 1,  0, 1, 508,
//G237: hexdig(89)           => digit(60).
	89, 0, 1,  0, 1, 240,
//G238: hexdig(89)           => __E_range_0061_0066(128).
	89, 0, 1,  0, 1, 512,
//G239: hexdig(89)           => __E_range_0041_0046(129).
	89, 0, 1,  0, 1, 516,
};

constexpr ::idni::prod_table table{ cells, 1568, nullptr, 0 };

} // namespace

const ::idni::prod_table& productions_table();
const ::idni::prod_table& productions_table() { return table; }
#endif

} // namespace iri_parser_data
