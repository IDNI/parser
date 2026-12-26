// This file is generated from a file src/format/iri/iri.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
#ifndef __IRI_PARSER_H__
#define __IRI_PARSER_H__

#include "parser.h"
#include "recoders.h"

namespace iri_parser_data {

using char_type     = char;
using terminal_type = char32_t;

inline static constexpr size_t nt_bits = 8;

inline const std::vector<std::string>& symbol_names() {
	static const std::vector<std::string> v{
	"", "iri", "scheme", "ihier_part", "__E_iri_0", "iquery", "__E_iri_1", "ifragment", "iauthority", "ipath_abempty", 
	"ipath_absolute", "ipath_rootless", "ipath_empty", "iri_reference", "irelative_ref", "absolute_iri", "__E_absolute_iri_2", "irelative_part", "__E_irelative_ref_3", "__E_irelative_ref_4", 
	"ipath_noscheme", "__E_iauthority_5", "iuserinfo", "ihost", "__E_iauthority_6", "port", "__E_iuserinfo_7", "iunreserved", "pct_encoded", "sub_delims", 
	"__E_iuserinfo_8", "ip_literal", "ipv4address", "ireg_name", "__E_ireg_name_9", "__E_ireg_name_10", "ipath", "__E_ipath_abempty_11", "isegment", "__E_ipath_abempty_12", 
	"__E_ipath_absolute_13", "isegment_nz", "__E___E_ipath_absolute_13_14", "__E___E_ipath_absolute_13_15", "isegment_nz_nc", "__E_ipath_noscheme_16", "__E_ipath_noscheme_17", "__E_ipath_rootless_18", "__E_ipath_rootless_19", "ipchar", 
	"__E_isegment_20", "__E_isegment_nz_21", "__E_isegment_nz_nc_22", "__E_isegment_nz_nc_23", "__E_iquery_24", "iprivate", "__E_iquery_25", "__E_ifragment_26", "__E_ifragment_27", "alpha", 
	"digit", "ucschar", "__E_range_00A0_D7FF", "__E_range_F900_FDCF", "__E_range_FDF0_FFEF", "__E_range_10000_1FFFD", "__E_range_20000_2FFFD", "__E_range_30000_3FFFD", "__E_range_40000_4FFFD", "__E_range_50000_5FFFD", 
	"__E_range_60000_6FFFD", "__E_range_70000_7FFFD", "__E_range_80000_8FFFD", "__E_range_90000_9FFFD", "__E_range_A0000_AFFFD", "__E_range_B0000_BFFFD", "__E_range_C0000_CFFFD", "__E_range_D0000_DFFFD", "__E_range_E1000_EFFFD", "__E_range_E000_F8FF", 
	"__E_range_F0000_FFFFD", "__E_range_100000_10FFFD", "__E_scheme_28", "__E_scheme_29", "__E_port_30", "__E_ip_literal_31", "ipv6address", "ipvfuture", "__E_ipvfuture_32", "hexdig", 
	"__E_ipvfuture_33", "__E_ipvfuture_34", "unreserved", "__E_ipvfuture_35", "h16_colon", "ls32", "__E_ipv6address_36", "h16", "__E_ipv6address_37", "h16_colon_upto_1", 
	"__E_ipv6address_38", "h16_colon_upto_2", "__E_ipv6address_39", "h16_colon_upto_3", "__E_ipv6address_40", "h16_colon_upto_4", "__E_ipv6address_41", "h16_colon_upto_5", "__E_ipv6address_42", "h16_colon_upto_6", 
	"__E_h16_colon_upto_1_43", "__E_h16_colon_upto_2_44", "__E_h16_colon_upto_3_45", "__E_h16_colon_upto_4_46", "__E_h16_colon_upto_5_47", "__E_h16_colon_upto_6_48", "__E_h16_49", "__E___E_h16_49_50", "__E___E___E_h16_49_50_51", "dec_octet", 
	"__E_range_0031_0039", "__E_range_0030_0034", "__E_range_0030_0035", "reserved", "gen_delims", "__E_range_0061_007A", "__E_range_0041_005A", "__E_range_0030_0039", "__E_range_0061_0066", "__E_range_0041_0046", 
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
	U'\0', U'?', U'#', U':', U'/', U'@', U'-', U'.', U'_', 
	U'~', U'+', U'[', U']', U'v', U'V', U'1', U'2', U'5', U'%', 
	U'!', U'$', U'&', U'\'', U'(', U')', U'*', U',', U';', U'=', 
};
	return v;
}

inline ::idni::char_class_fns<terminal_type>& char_classes() {
	static ::idni::char_class_fns<terminal_type> v = [] {
	auto cc = ::idni::predefined_char_classes<char_type,
		terminal_type>({
	}, nts());
	cc.range(62, static_cast<terminal_type>(0xa0), static_cast<terminal_type>(0xd7ff));
	cc.range(63, static_cast<terminal_type>(0xf900), static_cast<terminal_type>(0xfdcf));
	cc.range(64, static_cast<terminal_type>(0xfdf0), static_cast<terminal_type>(0xffef));
	cc.range(65, static_cast<terminal_type>(0x10000), static_cast<terminal_type>(0x1fffd));
	cc.range(66, static_cast<terminal_type>(0x20000), static_cast<terminal_type>(0x2fffd));
	cc.range(67, static_cast<terminal_type>(0x30000), static_cast<terminal_type>(0x3fffd));
	cc.range(68, static_cast<terminal_type>(0x40000), static_cast<terminal_type>(0x4fffd));
	cc.range(69, static_cast<terminal_type>(0x50000), static_cast<terminal_type>(0x5fffd));
	cc.range(70, static_cast<terminal_type>(0x60000), static_cast<terminal_type>(0x6fffd));
	cc.range(71, static_cast<terminal_type>(0x70000), static_cast<terminal_type>(0x7fffd));
	cc.range(72, static_cast<terminal_type>(0x80000), static_cast<terminal_type>(0x8fffd));
	cc.range(73, static_cast<terminal_type>(0x90000), static_cast<terminal_type>(0x9fffd));
	cc.range(74, static_cast<terminal_type>(0xa0000), static_cast<terminal_type>(0xafffd));
	cc.range(75, static_cast<terminal_type>(0xb0000), static_cast<terminal_type>(0xbfffd));
	cc.range(76, static_cast<terminal_type>(0xc0000), static_cast<terminal_type>(0xcfffd));
	cc.range(77, static_cast<terminal_type>(0xd0000), static_cast<terminal_type>(0xdfffd));
	cc.range(78, static_cast<terminal_type>(0xe1000), static_cast<terminal_type>(0xefffd));
	cc.range(79, static_cast<terminal_type>(0xe000), static_cast<terminal_type>(0xf8ff));
	cc.range(80, static_cast<terminal_type>(0xf0000), static_cast<terminal_type>(0xffffd));
	cc.range(81, static_cast<terminal_type>(0x100000), static_cast<terminal_type>(0x10fffd));
	cc.range(120, static_cast<terminal_type>(0x31), static_cast<terminal_type>(0x39));
	cc.range(121, static_cast<terminal_type>(0x30), static_cast<terminal_type>(0x34));
	cc.range(122, static_cast<terminal_type>(0x30), static_cast<terminal_type>(0x35));
	cc.range(125, static_cast<terminal_type>(0x61), static_cast<terminal_type>(0x7a));
	cc.range(126, static_cast<terminal_type>(0x41), static_cast<terminal_type>(0x5a));
	cc.range(127, static_cast<terminal_type>(0x30), static_cast<terminal_type>(0x39));
	cc.range(128, static_cast<terminal_type>(0x61), static_cast<terminal_type>(0x66));
	cc.range(129, static_cast<terminal_type>(0x41), static_cast<terminal_type>(0x46));
	return cc;
	}();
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
		.trim_terminals = false,
		.to_inline = {
			{ 59 },
			{ 60 },
			{ 89 },
			{ 94 },
			{ 99 },
			{ 101 },
			{ 103 },
			{ 105 },
			{ 107 },
			{ 109 }
		},
		.inline_char_classes = false
	},
	.highlights = {
		{ "type", { "scheme" } },
		{ "variable", { "ihost", "port" } },
		{ "string", { "ipath_abempty", "ipath_absolute", "ipath_noscheme", "ipath_rootless" } },
		{ "number", { "ipv4address", "ipv6address", "ipvfuture" } }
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
	static ::idni::prods<char_type, terminal_type> v{ nts()(13) };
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
//G0:   __E_iri_0(4)         => '?' iquery(5).
	p(NT(4), (T(1)+NT(5)));
//G1:   __E_iri_0(4)         => null.
	p(NT(4), (nul));
//G2:   __E_iri_1(6)         => '#' ifragment(7).
	p(NT(6), (T(2)+NT(7)));
//G3:   __E_iri_1(6)         => null.
	p(NT(6), (nul));
//G4:   iri(1)               => scheme(2) ':' ihier_part(3) __E_iri_0(4) __E_iri_1(6).
	p(NT(1), (NT(2)+T(3)+NT(3)+NT(4)+NT(6)));
//G5:   ihier_part(3)        => '/' '/' iauthority(8) ipath_abempty(9).
	p(NT(3), (T(4)+T(4)+NT(8)+NT(9)));
//G6:   ihier_part(3)        => ipath_absolute(10).
	p(NT(3), (NT(10)));
//G7:   ihier_part(3)        => ipath_rootless(11).
	p(NT(3), (NT(11)));
//G8:   ihier_part(3)        => ipath_empty(12).
	p(NT(3), (NT(12)));
//G9:   iri_reference(13)    => iri(1).
	p(NT(13), (NT(1)));
//G10:  iri_reference(13)    => irelative_ref(14).
	p(NT(13), (NT(14)));
//G11:  __E_absolute_iri_2(16) => '?' iquery(5).
	p(NT(16), (T(1)+NT(5)));
//G12:  __E_absolute_iri_2(16) => null.
	p(NT(16), (nul));
//G13:  absolute_iri(15)     => scheme(2) ':' ihier_part(3) __E_absolute_iri_2(16).
	p(NT(15), (NT(2)+T(3)+NT(3)+NT(16)));
//G14:  __E_irelative_ref_3(18) => '?' iquery(5).
	p(NT(18), (T(1)+NT(5)));
//G15:  __E_irelative_ref_3(18) => null.
	p(NT(18), (nul));
//G16:  __E_irelative_ref_4(19) => '#' ifragment(7).
	p(NT(19), (T(2)+NT(7)));
//G17:  __E_irelative_ref_4(19) => null.
	p(NT(19), (nul));
//G18:  irelative_ref(14)    => irelative_part(17) __E_irelative_ref_3(18) __E_irelative_ref_4(19).
	p(NT(14), (NT(17)+NT(18)+NT(19)));
//G19:  irelative_part(17)   => '/' '/' iauthority(8) ipath_abempty(9).
	p(NT(17), (T(4)+T(4)+NT(8)+NT(9)));
//G20:  irelative_part(17)   => ipath_absolute(10).
	p(NT(17), (NT(10)));
//G21:  irelative_part(17)   => ipath_noscheme(20).
	p(NT(17), (NT(20)));
//G22:  irelative_part(17)   => ipath_empty(12).
	p(NT(17), (NT(12)));
//G23:  __E_iauthority_5(21) => iuserinfo(22) '@'.
	p(NT(21), (NT(22)+T(5)));
//G24:  __E_iauthority_5(21) => null.
	p(NT(21), (nul));
//G25:  __E_iauthority_6(24) => ':' port(25).
	p(NT(24), (T(3)+NT(25)));
//G26:  __E_iauthority_6(24) => null.
	p(NT(24), (nul));
//G27:  iauthority(8)        => __E_iauthority_5(21) ihost(23) __E_iauthority_6(24).
	p(NT(8), (NT(21)+NT(23)+NT(24)));
//G28:  __E_iuserinfo_7(26)  => iunreserved(27).
	p(NT(26), (NT(27)));
//G29:  __E_iuserinfo_7(26)  => pct_encoded(28).
	p(NT(26), (NT(28)));
//G30:  __E_iuserinfo_7(26)  => sub_delims(29).
	p(NT(26), (NT(29)));
//G31:  __E_iuserinfo_7(26)  => ':'.
	p(NT(26), (T(3)));
//G32:  __E_iuserinfo_8(30)  => null.
	p(NT(30), (nul));
//G33:  __E_iuserinfo_8(30)  => __E_iuserinfo_8(30) __E_iuserinfo_7(26).
	p(NT(30), (NT(30)+NT(26)));
//G34:  iuserinfo(22)        => __E_iuserinfo_8(30).
	p(NT(22), (NT(30)));
//G35:  ihost(23)            => ip_literal(31).
	p(NT(23), (NT(31)));
//G36:  ihost(23)            => ipv4address(32).
	p(NT(23), (NT(32)));
//G37:  ihost(23)            => ireg_name(33).
	p(NT(23), (NT(33)));
//G38:  __E_ireg_name_9(34)  => iunreserved(27).
	p(NT(34), (NT(27)));
//G39:  __E_ireg_name_9(34)  => pct_encoded(28).
	p(NT(34), (NT(28)));
//G40:  __E_ireg_name_9(34)  => sub_delims(29).
	p(NT(34), (NT(29)));
//G41:  __E_ireg_name_10(35) => null.
	p(NT(35), (nul));
//G42:  __E_ireg_name_10(35) => __E_ireg_name_10(35) __E_ireg_name_9(34).
	p(NT(35), (NT(35)+NT(34)));
//G43:  ireg_name(33)        => __E_ireg_name_10(35).
	p(NT(33), (NT(35)));
//G44:  ipath(36)            => ipath_abempty(9).
	p(NT(36), (NT(9)));
//G45:  ipath(36)            => ipath_absolute(10).
	p(NT(36), (NT(10)));
//G46:  ipath(36)            => ipath_noscheme(20).
	p(NT(36), (NT(20)));
//G47:  ipath(36)            => ipath_rootless(11).
	p(NT(36), (NT(11)));
//G48:  ipath(36)            => ipath_empty(12).
	p(NT(36), (NT(12)));
//G49:  __E_ipath_abempty_11(37) => '/' isegment(38).
	p(NT(37), (T(4)+NT(38)));
//G50:  __E_ipath_abempty_12(39) => null.
	p(NT(39), (nul));
//G51:  __E_ipath_abempty_12(39) => __E_ipath_abempty_12(39) __E_ipath_abempty_11(37).
	p(NT(39), (NT(39)+NT(37)));
//G52:  ipath_abempty(9)     => __E_ipath_abempty_12(39).
	p(NT(9), (NT(39)));
//G53:  __E___E_ipath_absolute_13_14(42) => '/' isegment(38).
	p(NT(42), (T(4)+NT(38)));
//G54:  __E___E_ipath_absolute_13_15(43) => null.
	p(NT(43), (nul));
//G55:  __E___E_ipath_absolute_13_15(43) => __E___E_ipath_absolute_13_15(43) __E___E_ipath_absolute_13_14(42).
	p(NT(43), (NT(43)+NT(42)));
//G56:  __E_ipath_absolute_13(40) => isegment_nz(41) __E___E_ipath_absolute_13_15(43).
	p(NT(40), (NT(41)+NT(43)));
//G57:  __E_ipath_absolute_13(40) => null.
	p(NT(40), (nul));
//G58:  ipath_absolute(10)   => '/' __E_ipath_absolute_13(40).
	p(NT(10), (T(4)+NT(40)));
//G59:  __E_ipath_noscheme_16(45) => '/' isegment(38).
	p(NT(45), (T(4)+NT(38)));
//G60:  __E_ipath_noscheme_17(46) => null.
	p(NT(46), (nul));
//G61:  __E_ipath_noscheme_17(46) => __E_ipath_noscheme_17(46) __E_ipath_noscheme_16(45).
	p(NT(46), (NT(46)+NT(45)));
//G62:  ipath_noscheme(20)   => isegment_nz_nc(44) __E_ipath_noscheme_17(46).
	p(NT(20), (NT(44)+NT(46)));
//G63:  __E_ipath_rootless_18(47) => '/' isegment(38).
	p(NT(47), (T(4)+NT(38)));
//G64:  __E_ipath_rootless_19(48) => null.
	p(NT(48), (nul));
//G65:  __E_ipath_rootless_19(48) => __E_ipath_rootless_19(48) __E_ipath_rootless_18(47).
	p(NT(48), (NT(48)+NT(47)));
//G66:  ipath_rootless(11)   => isegment_nz(41) __E_ipath_rootless_19(48).
	p(NT(11), (NT(41)+NT(48)));
//G67:  ipath_empty(12)      => null.
	p(NT(12), (nul));
//G68:  __E_isegment_20(50)  => null.
	p(NT(50), (nul));
//G69:  __E_isegment_20(50)  => __E_isegment_20(50) ipchar(49).
	p(NT(50), (NT(50)+NT(49)));
//G70:  isegment(38)         => __E_isegment_20(50).
	p(NT(38), (NT(50)));
//G71:  __E_isegment_nz_21(51) => ipchar(49).
	p(NT(51), (NT(49)));
//G72:  __E_isegment_nz_21(51) => __E_isegment_nz_21(51) ipchar(49).
	p(NT(51), (NT(51)+NT(49)));
//G73:  isegment_nz(41)      => __E_isegment_nz_21(51).
	p(NT(41), (NT(51)));
//G74:  __E_isegment_nz_nc_22(52) => iunreserved(27).
	p(NT(52), (NT(27)));
//G75:  __E_isegment_nz_nc_22(52) => pct_encoded(28).
	p(NT(52), (NT(28)));
//G76:  __E_isegment_nz_nc_22(52) => sub_delims(29).
	p(NT(52), (NT(29)));
//G77:  __E_isegment_nz_nc_22(52) => '@'.
	p(NT(52), (T(5)));
//G78:  __E_isegment_nz_nc_23(53) => __E_isegment_nz_nc_22(52).
	p(NT(53), (NT(52)));
//G79:  __E_isegment_nz_nc_23(53) => __E_isegment_nz_nc_23(53) __E_isegment_nz_nc_22(52).
	p(NT(53), (NT(53)+NT(52)));
//G80:  isegment_nz_nc(44)   => __E_isegment_nz_nc_23(53).
	p(NT(44), (NT(53)));
//G81:  ipchar(49)           => iunreserved(27).
	p(NT(49), (NT(27)));
//G82:  ipchar(49)           => pct_encoded(28).
	p(NT(49), (NT(28)));
//G83:  ipchar(49)           => sub_delims(29).
	p(NT(49), (NT(29)));
//G84:  ipchar(49)           => ':'.
	p(NT(49), (T(3)));
//G85:  ipchar(49)           => '@'.
	p(NT(49), (T(5)));
//G86:  __E_iquery_24(54)    => ipchar(49).
	p(NT(54), (NT(49)));
//G87:  __E_iquery_24(54)    => iprivate(55).
	p(NT(54), (NT(55)));
//G88:  __E_iquery_24(54)    => '/'.
	p(NT(54), (T(4)));
//G89:  __E_iquery_24(54)    => '?'.
	p(NT(54), (T(1)));
//G90:  __E_iquery_25(56)    => null.
	p(NT(56), (nul));
//G91:  __E_iquery_25(56)    => __E_iquery_25(56) __E_iquery_24(54).
	p(NT(56), (NT(56)+NT(54)));
//G92:  iquery(5)            => __E_iquery_25(56).
	p(NT(5), (NT(56)));
//G93:  __E_ifragment_26(57) => ipchar(49).
	p(NT(57), (NT(49)));
//G94:  __E_ifragment_26(57) => '/'.
	p(NT(57), (T(4)));
//G95:  __E_ifragment_26(57) => '?'.
	p(NT(57), (T(1)));
//G96:  __E_ifragment_27(58) => null.
	p(NT(58), (nul));
//G97:  __E_ifragment_27(58) => __E_ifragment_27(58) __E_ifragment_26(57).
	p(NT(58), (NT(58)+NT(57)));
//G98:  ifragment(7)         => __E_ifragment_27(58).
	p(NT(7), (NT(58)));
//G99:  iunreserved(27)      => alpha(59).
	p(NT(27), (NT(59)));
//G100: iunreserved(27)      => digit(60).
	p(NT(27), (NT(60)));
//G101: iunreserved(27)      => '-'.
	p(NT(27), (T(6)));
//G102: iunreserved(27)      => '.'.
	p(NT(27), (T(7)));
//G103: iunreserved(27)      => '_'.
	p(NT(27), (T(8)));
//G104: iunreserved(27)      => '~'.
	p(NT(27), (T(9)));
//G105: iunreserved(27)      => ucschar(61).
	p(NT(27), (NT(61)));
//G106: ucschar(61)          => __E_range_00A0_D7FF(62).
	p(NT(61), (NT(62)));
//G107: ucschar(61)          => __E_range_F900_FDCF(63).
	p(NT(61), (NT(63)));
//G108: ucschar(61)          => __E_range_FDF0_FFEF(64).
	p(NT(61), (NT(64)));
//G109: ucschar(61)          => __E_range_10000_1FFFD(65).
	p(NT(61), (NT(65)));
//G110: ucschar(61)          => __E_range_20000_2FFFD(66).
	p(NT(61), (NT(66)));
//G111: ucschar(61)          => __E_range_30000_3FFFD(67).
	p(NT(61), (NT(67)));
//G112: ucschar(61)          => __E_range_40000_4FFFD(68).
	p(NT(61), (NT(68)));
//G113: ucschar(61)          => __E_range_50000_5FFFD(69).
	p(NT(61), (NT(69)));
//G114: ucschar(61)          => __E_range_60000_6FFFD(70).
	p(NT(61), (NT(70)));
//G115: ucschar(61)          => __E_range_70000_7FFFD(71).
	p(NT(61), (NT(71)));
//G116: ucschar(61)          => __E_range_80000_8FFFD(72).
	p(NT(61), (NT(72)));
//G117: ucschar(61)          => __E_range_90000_9FFFD(73).
	p(NT(61), (NT(73)));
//G118: ucschar(61)          => __E_range_A0000_AFFFD(74).
	p(NT(61), (NT(74)));
//G119: ucschar(61)          => __E_range_B0000_BFFFD(75).
	p(NT(61), (NT(75)));
//G120: ucschar(61)          => __E_range_C0000_CFFFD(76).
	p(NT(61), (NT(76)));
//G121: ucschar(61)          => __E_range_D0000_DFFFD(77).
	p(NT(61), (NT(77)));
//G122: ucschar(61)          => __E_range_E1000_EFFFD(78).
	p(NT(61), (NT(78)));
//G123: iprivate(55)         => __E_range_E000_F8FF(79).
	p(NT(55), (NT(79)));
//G124: iprivate(55)         => __E_range_F0000_FFFFD(80).
	p(NT(55), (NT(80)));
//G125: iprivate(55)         => __E_range_100000_10FFFD(81).
	p(NT(55), (NT(81)));
//G126: __E_scheme_28(82)    => alpha(59).
	p(NT(82), (NT(59)));
//G127: __E_scheme_28(82)    => digit(60).
	p(NT(82), (NT(60)));
//G128: __E_scheme_28(82)    => '+'.
	p(NT(82), (T(10)));
//G129: __E_scheme_28(82)    => '-'.
	p(NT(82), (T(6)));
//G130: __E_scheme_28(82)    => '.'.
	p(NT(82), (T(7)));
//G131: __E_scheme_29(83)    => null.
	p(NT(83), (nul));
//G132: __E_scheme_29(83)    => __E_scheme_29(83) __E_scheme_28(82).
	p(NT(83), (NT(83)+NT(82)));
//G133: scheme(2)            => alpha(59) __E_scheme_29(83).
	p(NT(2), (NT(59)+NT(83)));
//G134: __E_port_30(84)      => null.
	p(NT(84), (nul));
//G135: __E_port_30(84)      => __E_port_30(84) digit(60).
	p(NT(84), (NT(84)+NT(60)));
//G136: port(25)             => __E_port_30(84).
	p(NT(25), (NT(84)));
//G137: __E_ip_literal_31(85) => ipv6address(86).
	p(NT(85), (NT(86)));
//G138: __E_ip_literal_31(85) => ipvfuture(87).
	p(NT(85), (NT(87)));
//G139: ip_literal(31)       => '[' __E_ip_literal_31(85) ']'.
	p(NT(31), (T(11)+NT(85)+T(12)));
//G140: __E_ipvfuture_32(88) => 'v'.
	p(NT(88), (T(13)));
//G141: __E_ipvfuture_32(88) => 'V'.
	p(NT(88), (T(14)));
//G142: __E_ipvfuture_33(90) => hexdig(89).
	p(NT(90), (NT(89)));
//G143: __E_ipvfuture_33(90) => __E_ipvfuture_33(90) hexdig(89).
	p(NT(90), (NT(90)+NT(89)));
//G144: __E_ipvfuture_34(91) => unreserved(92).
	p(NT(91), (NT(92)));
//G145: __E_ipvfuture_34(91) => sub_delims(29).
	p(NT(91), (NT(29)));
//G146: __E_ipvfuture_34(91) => ':'.
	p(NT(91), (T(3)));
//G147: __E_ipvfuture_35(93) => __E_ipvfuture_34(91).
	p(NT(93), (NT(91)));
//G148: __E_ipvfuture_35(93) => __E_ipvfuture_35(93) __E_ipvfuture_34(91).
	p(NT(93), (NT(93)+NT(91)));
//G149: ipvfuture(87)        => __E_ipvfuture_32(88) __E_ipvfuture_33(90) '.' __E_ipvfuture_35(93).
	p(NT(87), (NT(88)+NT(90)+T(7)+NT(93)));
//G150: ipv6address(86)      => h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) ls32(95).
	p(NT(86), (NT(94)+NT(94)+NT(94)+NT(94)+NT(94)+NT(94)+NT(95)));
//G151: ipv6address(86)      => ':' ':' h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) ls32(95).
	p(NT(86), (T(3)+T(3)+NT(94)+NT(94)+NT(94)+NT(94)+NT(94)+NT(95)));
//G152: __E_ipv6address_36(96) => h16(97).
	p(NT(96), (NT(97)));
//G153: __E_ipv6address_36(96) => null.
	p(NT(96), (nul));
//G154: ipv6address(86)      => __E_ipv6address_36(96) ':' ':' h16_colon(94) h16_colon(94) h16_colon(94) h16_colon(94) ls32(95).
	p(NT(86), (NT(96)+T(3)+T(3)+NT(94)+NT(94)+NT(94)+NT(94)+NT(95)));
//G155: __E_ipv6address_37(98) => h16_colon_upto_1(99) h16(97).
	p(NT(98), (NT(99)+NT(97)));
//G156: __E_ipv6address_37(98) => null.
	p(NT(98), (nul));
//G157: ipv6address(86)      => __E_ipv6address_37(98) ':' ':' h16_colon(94) h16_colon(94) h16_colon(94) ls32(95).
	p(NT(86), (NT(98)+T(3)+T(3)+NT(94)+NT(94)+NT(94)+NT(95)));
//G158: __E_ipv6address_38(100) => h16_colon_upto_2(101) h16(97).
	p(NT(100), (NT(101)+NT(97)));
//G159: __E_ipv6address_38(100) => null.
	p(NT(100), (nul));
//G160: ipv6address(86)      => __E_ipv6address_38(100) ':' ':' h16_colon(94) h16_colon(94) ls32(95).
	p(NT(86), (NT(100)+T(3)+T(3)+NT(94)+NT(94)+NT(95)));
//G161: __E_ipv6address_39(102) => h16_colon_upto_3(103) h16(97).
	p(NT(102), (NT(103)+NT(97)));
//G162: __E_ipv6address_39(102) => null.
	p(NT(102), (nul));
//G163: ipv6address(86)      => __E_ipv6address_39(102) ':' ':' h16_colon(94) ls32(95).
	p(NT(86), (NT(102)+T(3)+T(3)+NT(94)+NT(95)));
//G164: __E_ipv6address_40(104) => h16_colon_upto_4(105) h16(97).
	p(NT(104), (NT(105)+NT(97)));
//G165: __E_ipv6address_40(104) => null.
	p(NT(104), (nul));
//G166: ipv6address(86)      => __E_ipv6address_40(104) ':' ':' ls32(95).
	p(NT(86), (NT(104)+T(3)+T(3)+NT(95)));
//G167: __E_ipv6address_41(106) => h16_colon_upto_5(107) h16(97).
	p(NT(106), (NT(107)+NT(97)));
//G168: __E_ipv6address_41(106) => null.
	p(NT(106), (nul));
//G169: ipv6address(86)      => __E_ipv6address_41(106) ':' ':' h16(97).
	p(NT(86), (NT(106)+T(3)+T(3)+NT(97)));
//G170: __E_ipv6address_42(108) => h16_colon_upto_6(109) h16(97).
	p(NT(108), (NT(109)+NT(97)));
//G171: __E_ipv6address_42(108) => null.
	p(NT(108), (nul));
//G172: ipv6address(86)      => __E_ipv6address_42(108) ':' ':'.
	p(NT(86), (NT(108)+T(3)+T(3)));
//G173: h16_colon(94)        => h16(97) ':'.
	p(NT(94), (NT(97)+T(3)));
//G174: __E_h16_colon_upto_1_43(110) => h16_colon(94).
	p(NT(110), (NT(94)));
//G175: __E_h16_colon_upto_1_43(110) => null.
	p(NT(110), (nul));
//G176: h16_colon_upto_1(99) => __E_h16_colon_upto_1_43(110).
	p(NT(99), (NT(110)));
//G177: __E_h16_colon_upto_2_44(111) => h16_colon(94) h16_colon_upto_1(99).
	p(NT(111), (NT(94)+NT(99)));
//G178: __E_h16_colon_upto_2_44(111) => null.
	p(NT(111), (nul));
//G179: h16_colon_upto_2(101) => __E_h16_colon_upto_2_44(111).
	p(NT(101), (NT(111)));
//G180: __E_h16_colon_upto_3_45(112) => h16_colon(94) h16_colon_upto_2(101).
	p(NT(112), (NT(94)+NT(101)));
//G181: __E_h16_colon_upto_3_45(112) => null.
	p(NT(112), (nul));
//G182: h16_colon_upto_3(103) => __E_h16_colon_upto_3_45(112).
	p(NT(103), (NT(112)));
//G183: __E_h16_colon_upto_4_46(113) => h16_colon(94) h16_colon_upto_3(103).
	p(NT(113), (NT(94)+NT(103)));
//G184: __E_h16_colon_upto_4_46(113) => null.
	p(NT(113), (nul));
//G185: h16_colon_upto_4(105) => __E_h16_colon_upto_4_46(113).
	p(NT(105), (NT(113)));
//G186: __E_h16_colon_upto_5_47(114) => h16_colon(94) h16_colon_upto_4(105).
	p(NT(114), (NT(94)+NT(105)));
//G187: __E_h16_colon_upto_5_47(114) => null.
	p(NT(114), (nul));
//G188: h16_colon_upto_5(107) => __E_h16_colon_upto_5_47(114).
	p(NT(107), (NT(114)));
//G189: __E_h16_colon_upto_6_48(115) => h16_colon(94) h16_colon_upto_5(107).
	p(NT(115), (NT(94)+NT(107)));
//G190: __E_h16_colon_upto_6_48(115) => null.
	p(NT(115), (nul));
//G191: h16_colon_upto_6(109) => __E_h16_colon_upto_6_48(115).
	p(NT(109), (NT(115)));
//G192: __E___E___E_h16_49_50_51(118) => hexdig(89).
	p(NT(118), (NT(89)));
//G193: __E___E___E_h16_49_50_51(118) => null.
	p(NT(118), (nul));
//G194: __E___E_h16_49_50(117) => hexdig(89) __E___E___E_h16_49_50_51(118).
	p(NT(117), (NT(89)+NT(118)));
//G195: __E___E_h16_49_50(117) => null.
	p(NT(117), (nul));
//G196: __E_h16_49(116)      => hexdig(89) __E___E_h16_49_50(117).
	p(NT(116), (NT(89)+NT(117)));
//G197: __E_h16_49(116)      => null.
	p(NT(116), (nul));
//G198: h16(97)              => hexdig(89) __E_h16_49(116).
	p(NT(97), (NT(89)+NT(116)));
//G199: ls32(95)             => h16(97) ':' h16(97).
	p(NT(95), (NT(97)+T(3)+NT(97)));
//G200: ls32(95)             => ipv4address(32).
	p(NT(95), (NT(32)));
//G201: ipv4address(32)      => dec_octet(119) '.' dec_octet(119) '.' dec_octet(119) '.' dec_octet(119).
	p(NT(32), (NT(119)+T(7)+NT(119)+T(7)+NT(119)+T(7)+NT(119)));
//G202: dec_octet(119)       => digit(60).
	p(NT(119), (NT(60)));
//G203: dec_octet(119)       => __E_range_0031_0039(120) digit(60).
	p(NT(119), (NT(120)+NT(60)));
//G204: dec_octet(119)       => '1' digit(60) digit(60).
	p(NT(119), (T(15)+NT(60)+NT(60)));
//G205: dec_octet(119)       => '2' __E_range_0030_0034(121) digit(60).
	p(NT(119), (T(16)+NT(121)+NT(60)));
//G206: dec_octet(119)       => '2' '5' __E_range_0030_0035(122).
	p(NT(119), (T(16)+T(17)+NT(122)));
//G207: pct_encoded(28)      => '%' hexdig(89) hexdig(89).
	p(NT(28), (T(18)+NT(89)+NT(89)));
//G208: unreserved(92)       => alpha(59).
	p(NT(92), (NT(59)));
//G209: unreserved(92)       => digit(60).
	p(NT(92), (NT(60)));
//G210: unreserved(92)       => '-'.
	p(NT(92), (T(6)));
//G211: unreserved(92)       => '.'.
	p(NT(92), (T(7)));
//G212: unreserved(92)       => '_'.
	p(NT(92), (T(8)));
//G213: unreserved(92)       => '~'.
	p(NT(92), (T(9)));
//G214: reserved(123)        => gen_delims(124).
	p(NT(123), (NT(124)));
//G215: reserved(123)        => sub_delims(29).
	p(NT(123), (NT(29)));
//G216: gen_delims(124)      => ':'.
	p(NT(124), (T(3)));
//G217: gen_delims(124)      => '/'.
	p(NT(124), (T(4)));
//G218: gen_delims(124)      => '?'.
	p(NT(124), (T(1)));
//G219: gen_delims(124)      => '#'.
	p(NT(124), (T(2)));
//G220: gen_delims(124)      => '['.
	p(NT(124), (T(11)));
//G221: gen_delims(124)      => ']'.
	p(NT(124), (T(12)));
//G222: gen_delims(124)      => '@'.
	p(NT(124), (T(5)));
//G223: sub_delims(29)       => '!'.
	p(NT(29), (T(19)));
//G224: sub_delims(29)       => '$'.
	p(NT(29), (T(20)));
//G225: sub_delims(29)       => '&'.
	p(NT(29), (T(21)));
//G226: sub_delims(29)       => '\''.
	p(NT(29), (T(22)));
//G227: sub_delims(29)       => '('.
	p(NT(29), (T(23)));
//G228: sub_delims(29)       => ')'.
	p(NT(29), (T(24)));
//G229: sub_delims(29)       => '*'.
	p(NT(29), (T(25)));
//G230: sub_delims(29)       => '+'.
	p(NT(29), (T(10)));
//G231: sub_delims(29)       => ','.
	p(NT(29), (T(26)));
//G232: sub_delims(29)       => ';'.
	p(NT(29), (T(27)));
//G233: sub_delims(29)       => '='.
	p(NT(29), (T(28)));
//G234: alpha(59)            => __E_range_0061_007A(125).
	p(NT(59), (NT(125)));
//G235: alpha(59)            => __E_range_0041_005A(126).
	p(NT(59), (NT(126)));
//G236: digit(60)            => __E_range_0030_0039(127).
	p(NT(60), (NT(127)));
//G237: hexdig(89)           => digit(60).
	p(NT(89), (NT(60)));
//G238: hexdig(89)           => __E_range_0061_0066(128).
	p(NT(89), (NT(128)));
//G239: hexdig(89)           => __E_range_0041_0046(129).
	p(NT(89), (NT(129)));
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

} // namespace iri_parser_data

struct iri_parser_nonterminals {
	enum nonterminal {
		nul, iri, scheme, ihier_part, __E_iri_0, iquery, __E_iri_1, ifragment, iauthority, ipath_abempty, 
		ipath_absolute, ipath_rootless, ipath_empty, iri_reference, irelative_ref, absolute_iri, __E_absolute_iri_2, irelative_part, __E_irelative_ref_3, __E_irelative_ref_4, 
		ipath_noscheme, __E_iauthority_5, iuserinfo, ihost, __E_iauthority_6, port, __E_iuserinfo_7, iunreserved, pct_encoded, sub_delims, 
		__E_iuserinfo_8, ip_literal, ipv4address, ireg_name, __E_ireg_name_9, __E_ireg_name_10, ipath, __E_ipath_abempty_11, isegment, __E_ipath_abempty_12, 
		__E_ipath_absolute_13, isegment_nz, __E___E_ipath_absolute_13_14, __E___E_ipath_absolute_13_15, isegment_nz_nc, __E_ipath_noscheme_16, __E_ipath_noscheme_17, __E_ipath_rootless_18, __E_ipath_rootless_19, ipchar, 
		__E_isegment_20, __E_isegment_nz_21, __E_isegment_nz_nc_22, __E_isegment_nz_nc_23, __E_iquery_24, iprivate, __E_iquery_25, __E_ifragment_26, __E_ifragment_27, alpha, 
		digit, ucschar, __E_range_00A0_D7FF, __E_range_F900_FDCF, __E_range_FDF0_FFEF, __E_range_10000_1FFFD, __E_range_20000_2FFFD, __E_range_30000_3FFFD, __E_range_40000_4FFFD, __E_range_50000_5FFFD, 
		__E_range_60000_6FFFD, __E_range_70000_7FFFD, __E_range_80000_8FFFD, __E_range_90000_9FFFD, __E_range_A0000_AFFFD, __E_range_B0000_BFFFD, __E_range_C0000_CFFFD, __E_range_D0000_DFFFD, __E_range_E1000_EFFFD, __E_range_E000_F8FF, 
		__E_range_F0000_FFFFD, __E_range_100000_10FFFD, __E_scheme_28, __E_scheme_29, __E_port_30, __E_ip_literal_31, ipv6address, ipvfuture, __E_ipvfuture_32, hexdig, 
		__E_ipvfuture_33, __E_ipvfuture_34, unreserved, __E_ipvfuture_35, h16_colon, ls32, __E_ipv6address_36, h16, __E_ipv6address_37, h16_colon_upto_1, 
		__E_ipv6address_38, h16_colon_upto_2, __E_ipv6address_39, h16_colon_upto_3, __E_ipv6address_40, h16_colon_upto_4, __E_ipv6address_41, h16_colon_upto_5, __E_ipv6address_42, h16_colon_upto_6, 
		__E_h16_colon_upto_1_43, __E_h16_colon_upto_2_44, __E_h16_colon_upto_3_45, __E_h16_colon_upto_4_46, __E_h16_colon_upto_5_47, __E_h16_colon_upto_6_48, __E_h16_49, __E___E_h16_49_50, __E___E___E_h16_49_50_51, dec_octet, 
		__E_range_0031_0039, __E_range_0030_0034, __E_range_0030_0035, reserved, gen_delims, __E_range_0061_007A, __E_range_0041_005A, __E_range_0030_0039, __E_range_0061_0066, __E_range_0041_0046, 
		__AMB__, 
	};
};

#ifdef _MSC_VER
// the base parser puts its chart indexes on a cache line, so the padding is wanted
#	pragma warning(push)
#	pragma warning(disable : 4324)
#endif
struct iri_parser : public idni::parser<char, char32_t>, public iri_parser_nonterminals {
	static iri_parser& instance() {
		static iri_parser inst;
		return inst;
	}
	// each thread owns its grammar, because a parse writes into it
	static iri_parser& thread_instance() {
		[[maybe_unused]] thread_local const bool checked =
			(assert(::idni::thread_use_ok()), true);
		thread_local iri_parser inst(
			iri_parser_data::make_thread_grammar());
		return inst;
	}
	iri_parser() : idni::parser<char_type, terminal_type>(
		iri_parser_data::grammar(),
		iri_parser_data::make_parser_options()) {}
	explicit iri_parser(std::shared_ptr<
		::idni::grammar<char_type, terminal_type>> g)
		: idni::parser<char_type, terminal_type>(std::move(g),
		iri_parser_data::make_parser_options()) {}
	size_t id(const std::basic_string<char_type>& name) {
		return iri_parser_data::nts().get(name);
	}
	const std::basic_string<char_type>& name(size_t id) {
		return iri_parser_data::nts().get(id);
	}
	symbol_type literal(const nonterminal& nt) {
		return symbol_type(nt, &iri_parser_data::nts());
	}
};
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

#endif // __IRI_PARSER_H__
