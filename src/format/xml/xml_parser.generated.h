// This file is generated from a file src/format/xml/xml.tgf by
//       https://github.com/IDNI/parser/src/tgf
//
#ifndef __XML_PARSER_H__
#define __XML_PARSER_H__

#include "parser.h"
#include "recoders.h"

namespace xml_parser_data {

using char_type     = char;
using terminal_type = char32_t;

inline static constexpr size_t nt_bits = 8;

inline const std::vector<std::string>& symbol_names() {
	static const std::vector<std::string> v{
	"", "digit", "xdigit", "alpha", "start", "document", "prolog", "element", "misc", "__E_document_0", 
	"xml_decl", "__E_prolog_1", "__E_prolog_2", "__E_prolog_3", "doctype", "__E___E_prolog_3_4", "__E_prolog_5", "comment", "pi", "s", 
	"__E_s_6", "__E_s_7", "__E_s_8", "__L_s_9", "version_info", "__E_xml_decl_10", "encoding", "__E_xml_decl_11", "__E_xml_decl_12", "sd", 
	"__E_xml_decl_13", "__E_xml_decl_14", "xml_name", "__E_xml_name_15", "__E_xml_name_16", "__E_xml_name_17", "eq", "__E_version_info_18", "version_num", "__E_encoding_19", 
	"enc_name", "__E_enc_name_20", "__E_enc_name_21", "__E_sd_22", "sd_value", "__E_version_num_23", "__E_range_0030_0039", "__E_version_num_24", "__E_eq_25", "__E_eq_26", 
	"__L_doctype_27", "name", "ext_id", "__E_doctype_28", "__E_doctype_29", "__E_doctype_30", "int_subset", "__E___E_doctype_30_31", "__E_doctype_32", "system_literal", 
	"pub_literal", "pubid_char", "__E_pub_literal_33", "pubid_char_sq", "__E_pub_literal_34", "system_char_dq", "__E_system_literal_35", "system_char_sq", "__E_system_literal_36", "__E_pubid_char_sq_37", 
	"xml_char", "__E_system_char_dq_38", "__E_system_char_sq_39", "__E_int_subset_40", "__E_int_subset_41", "int_subset_decl", "__E___E_int_subset_41_42", "__E_int_subset_43", "entity_decl", "entity_def", 
	"__E_entity_decl_44", "entity_value_dq", "entity_value_sq", "entity_char_dq", "__E_entity_value_dq_45", "entity_char_sq", "__E_entity_value_sq_46", "__E_entity_char_dq_47", "__E___E_entity_char_dq_47_48", "reference", 
	"__E_entity_char_sq_49", "__E___E_entity_char_sq_49_50", "empty_tag", "tag", "content", "end_tag", "attr", "__E_empty_tag_51", "__E_empty_tag_52", "__E_tag_53", 
	"__E_tag_54", "__E_end_tag_55", "char_data_opt", "__E_content_56", "content_item", "__E_content_57", "char_data", "cdsect", "att_value", "att_value_dq", 
	"att_value_sq", "att_char_dq", "__E_att_value_dq_58", "att_char_sq", "__E_att_value_sq_59", "__E_att_char_dq_60", "__E___E_att_char_dq_60_61", "__E_att_char_sq_62", "__E___E_att_char_sq_62_63", "entity_ref", 
	"char_ref", "__E_char_ref_64", "__E_char_ref_65", "char_data_char", "__E_char_data_66", "__E_char_data_char_67", "__E___E_char_data_char_67_68", "cdata_body", "cdata_part", "__E_cdata_body_69", 
	"cdata_tail", "__E_cdata_part_70", "__E___E_cdata_part_70_71", "__L_cdata_part_72", "__E_cdata_part_73", "__E_cdata_part_74", "__L_cdata_part_75", "__E_cdata_tail_76", "comment_body", "comment_char", 
	"__E_comment_body_77", "__E_comment_char_78", "__E___E_comment_char_78_79", "__L_comment_char_80", "__L_comment_char_81", "pi_target", "__E_pi_82", "pi_data", "__E_pi_83", "pi_char", 
	"__E_pi_data_84", "__E_pi_char_85", "__E___E_pi_char_85_86", "__L_pi_char_87", "name_start", "name_char", "__E_name_88", "__E_range_00C0_00D6", "__E_range_00D8_00F6", "__E_range_00F8_02FF", 
	"__E_range_0370_037D", "__E_range_037F_1FFF", "__E_range_200C_200D", "__E_range_2070_218F", "__E_range_2C00_2FEF", "__E_range_3001_D7FF", "__E_range_F900_FDCF", "__E_range_FDF0_FFFD", "__E_range_10000_EFFFF", "__E_range_0300_036F", 
	"__E_range_203F_2040", "__E_range_0020_D7FF", "__E_range_E000_FFFD", "__E_range_10000_10FFFF", "__N_0", "__N_1", "__N_2", "__N_3", "__N_4", "__N_5", 
	"__N_6", "__N_7", "__N_8", "__N_9", "__N_10", "__N_11", "__AMB__", 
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
	U'\0', U' ', U'\t', U'\r', U'\n', U'<', U'?', U'x', U'm', 
	U'l', U'>', U'X', U'M', U'L', U'"', U'\'', U'v', U'e', U'r', 
	U's', U'i', U'o', U'n', U'c', U'd', U'g', U'.', U'_', U'-', 
	U't', U'a', U'y', U'1', U'=', U'!', U'D', U'O', U'C', U'T', 
	U'Y', U'P', U'E', U'S', U'U', U'B', U'I', U'(', U')', U'+', 
	U',', U'/', U':', U';', U'*', U'#', U'@', U'$', U'%', U'[', 
	U']', U'N', U'&', U'A', U'\xB7', 
};
	return v;
}

inline ::idni::char_class_fns<terminal_type>& char_classes() {
	static ::idni::char_class_fns<terminal_type> v = [] {
	auto cc = ::idni::predefined_char_classes<char_type,
		terminal_type>({
		"digit",
		"xdigit",
		"alpha",
	}, nts());
	cc.range(46, static_cast<terminal_type>(0x30), static_cast<terminal_type>(0x39));
	cc.range(157, static_cast<terminal_type>(0xc0), static_cast<terminal_type>(0xd6));
	cc.range(158, static_cast<terminal_type>(0xd8), static_cast<terminal_type>(0xf6));
	cc.range(159, static_cast<terminal_type>(0xf8), static_cast<terminal_type>(0x2ff));
	cc.range(160, static_cast<terminal_type>(0x370), static_cast<terminal_type>(0x37d));
	cc.range(161, static_cast<terminal_type>(0x37f), static_cast<terminal_type>(0x1fff));
	cc.range(162, static_cast<terminal_type>(0x200c), static_cast<terminal_type>(0x200d));
	cc.range(163, static_cast<terminal_type>(0x2070), static_cast<terminal_type>(0x218f));
	cc.range(164, static_cast<terminal_type>(0x2c00), static_cast<terminal_type>(0x2fef));
	cc.range(165, static_cast<terminal_type>(0x3001), static_cast<terminal_type>(0xd7ff));
	cc.range(166, static_cast<terminal_type>(0xf900), static_cast<terminal_type>(0xfdcf));
	cc.range(167, static_cast<terminal_type>(0xfdf0), static_cast<terminal_type>(0xfffd));
	cc.range(168, static_cast<terminal_type>(0x10000), static_cast<terminal_type>(0xeffff));
	cc.range(169, static_cast<terminal_type>(0x300), static_cast<terminal_type>(0x36f));
	cc.range(170, static_cast<terminal_type>(0x203f), static_cast<terminal_type>(0x2040));
	cc.range(171, static_cast<terminal_type>(0x20), static_cast<terminal_type>(0xd7ff));
	cc.range(172, static_cast<terminal_type>(0xe000), static_cast<terminal_type>(0xfffd));
	cc.range(173, static_cast<terminal_type>(0x10000), static_cast<terminal_type>(0x10ffff));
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
		.to_trim = {
			19
		},
		.trim_terminals = false,
		.to_inline = {
			{ 32 },
			{ 61 },
			{ 63 },
			{ 65 },
			{ 67 },
			{ 70 },
			{ 83 },
			{ 85 },
			{ 111 },
			{ 113 },
			{ 123 },
			{ 139 },
			{ 149 },
			{ 154 },
			{ 155 }
		},
		.inline_char_classes = true
	},
	.highlights = {
		{ "keyword", { "xml_decl", "doctype", "entity_decl", "empty_tag", "tag", "end_tag" } },
		{ "string", { "att_value", "entity_value_dq", "entity_value_sq", "char_data", "cdata_body", "comment_body" } },
		{ "type", { "element", "document", "reference", "cdsect", "comment", "pi" } }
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
	static ::idni::prods<char_type, terminal_type> v{ nts()(4) };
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
//G0:   start(4)             => document(5).
	p(NT(4), (NT(5)));
//G1:   __E_document_0(9)    => null.
	p(NT(9), (nul));
//G2:   __E_document_0(9)    => __E_document_0(9) misc(8).
	p(NT(9), (NT(9)+NT(8)));
//G3:   document(5)          => prolog(6) element(7) __E_document_0(9).
	p(NT(5), (NT(6)+NT(7)+NT(9)));
//G4:   __E_prolog_1(11)     => xml_decl(10).
	p(NT(11), (NT(10)));
//G5:   __E_prolog_1(11)     => null.
	p(NT(11), (nul));
//G6:   __E_prolog_2(12)     => null.
	p(NT(12), (nul));
//G7:   __E_prolog_2(12)     => __E_prolog_2(12) misc(8).
	p(NT(12), (NT(12)+NT(8)));
//G8:   __E___E_prolog_3_4(15) => null.
	p(NT(15), (nul));
//G9:   __E___E_prolog_3_4(15) => __E___E_prolog_3_4(15) misc(8).
	p(NT(15), (NT(15)+NT(8)));
//G10:  __E_prolog_3(13)     => doctype(14) __E___E_prolog_3_4(15).
	p(NT(13), (NT(14)+NT(15)));
//G11:  __E_prolog_5(16)     => __E_prolog_3(13).
	p(NT(16), (NT(13)));
//G12:  __E_prolog_5(16)     => null.
	p(NT(16), (nul));
//G13:  prolog(6)            => __E_prolog_1(11) __E_prolog_2(12) __E_prolog_5(16).
	p(NT(6), (NT(11)+NT(12)+NT(16)));
//G14:  misc(8)              => comment(17).
	p(NT(8), (NT(17)));
//G15:  misc(8)              => pi(18).
	p(NT(8), (NT(18)));
//G16:  misc(8)              => s(19).
	p(NT(8), (NT(19)));
//G17:  __E_s_6(20)          => ' '.
	p(NT(20), (T(1)));
//G18:  __E_s_6(20)          => '\t'.
	p(NT(20), (T(2)));
//G19:  __E_s_6(20)          => '\r'.
	p(NT(20), (T(3)));
//G20:  __E_s_6(20)          => '\n'.
	p(NT(20), (T(4)));
//G21:  __E_s_7(21)          => __E_s_6(20).
	p(NT(21), (NT(20)));
//G22:  __E_s_7(21)          => __E_s_7(21) __E_s_6(20).
	p(NT(21), (NT(21)+NT(20)));
//G23:  __E_s_8(22)          => ' '.
	p(NT(22), (T(1)));
//G24:  __E_s_8(22)          => '\t'.
	p(NT(22), (T(2)));
//G25:  __E_s_8(22)          => '\r'.
	p(NT(22), (T(3)));
//G26:  __E_s_8(22)          => '\n'.
	p(NT(22), (T(4)));
//G27:  __L_s_9(23)          => !>__E_s_8(22).
	p(NT(23), idni::not_ahead((NT(22))));
//G28:  s(19)                => __E_s_7(21) !>(' ' | '\t' | '\r' | '\n')(23).
	p(NT(19), (NT(21)+NT(23)));
//G29:  __E_xml_decl_10(25)  => s(19) encoding(26).
	p(NT(25), (NT(19)+NT(26)));
//G30:  __E_xml_decl_11(27)  => __E_xml_decl_10(25).
	p(NT(27), (NT(25)));
//G31:  __E_xml_decl_11(27)  => null.
	p(NT(27), (nul));
//G32:  __E_xml_decl_12(28)  => s(19) sd(29).
	p(NT(28), (NT(19)+NT(29)));
//G33:  __E_xml_decl_13(30)  => __E_xml_decl_12(28).
	p(NT(30), (NT(28)));
//G34:  __E_xml_decl_13(30)  => null.
	p(NT(30), (nul));
//G35:  __E_xml_decl_14(31)  => s(19).
	p(NT(31), (NT(19)));
//G36:  __E_xml_decl_14(31)  => null.
	p(NT(31), (nul));
//G37:  xml_decl(10)         => '<' '?' 'x' 'm' 'l' version_info(24) __E_xml_decl_11(27) __E_xml_decl_13(30) __E_xml_decl_14(31) '?' '>'.
	p(NT(10), (T(5)+T(6)+T(7)+T(8)+T(9)+NT(24)+NT(27)+NT(30)+NT(31)+T(6)+T(10)));
//G38:  __E_xml_name_15(33)  => 'X'.
	p(NT(33), (T(11)));
//G39:  __E_xml_name_15(33)  => 'x'.
	p(NT(33), (T(7)));
//G40:  __E_xml_name_16(34)  => 'M'.
	p(NT(34), (T(12)));
//G41:  __E_xml_name_16(34)  => 'm'.
	p(NT(34), (T(8)));
//G42:  __E_xml_name_17(35)  => 'L'.
	p(NT(35), (T(13)));
//G43:  __E_xml_name_17(35)  => 'l'.
	p(NT(35), (T(9)));
//G44:  xml_name(32)         => __E_xml_name_15(33) __E_xml_name_16(34) __E_xml_name_17(35).
	p(NT(32), (NT(33)+NT(34)+NT(35)));
//G45:  __E_version_info_18(37) => '"' version_num(38) '"'.
	p(NT(37), (T(14)+NT(38)+T(14)));
//G46:  __E_version_info_18(37) => '\'' version_num(38) '\''.
	p(NT(37), (T(15)+NT(38)+T(15)));
//G47:  version_info(24)     => s(19) 'v' 'e' 'r' 's' 'i' 'o' 'n' eq(36) __E_version_info_18(37).
	p(NT(24), (NT(19)+T(16)+T(17)+T(18)+T(19)+T(20)+T(21)+T(22)+NT(36)+NT(37)));
//G48:  __E_encoding_19(39)  => '"' enc_name(40) '"'.
	p(NT(39), (T(14)+NT(40)+T(14)));
//G49:  __E_encoding_19(39)  => '\'' enc_name(40) '\''.
	p(NT(39), (T(15)+NT(40)+T(15)));
//G50:  encoding(26)         => 'e' 'n' 'c' 'o' 'd' 'i' 'n' 'g' eq(36) __E_encoding_19(39).
	p(NT(26), (T(17)+T(22)+T(23)+T(21)+T(24)+T(20)+T(22)+T(25)+NT(36)+NT(39)));
//G51:  __E_enc_name_20(41)  => alpha(3).
	p(NT(41), (NT(3)));
//G52:  __E_enc_name_20(41)  => digit(1).
	p(NT(41), (NT(1)));
//G53:  __E_enc_name_20(41)  => '.'.
	p(NT(41), (T(26)));
//G54:  __E_enc_name_20(41)  => '_'.
	p(NT(41), (T(27)));
//G55:  __E_enc_name_20(41)  => '-'.
	p(NT(41), (T(28)));
//G56:  __E_enc_name_21(42)  => null.
	p(NT(42), (nul));
//G57:  __E_enc_name_21(42)  => __E_enc_name_21(42) __E_enc_name_20(41).
	p(NT(42), (NT(42)+NT(41)));
//G58:  enc_name(40)         => alpha(3) __E_enc_name_21(42).
	p(NT(40), (NT(3)+NT(42)));
//G59:  __E_sd_22(43)        => '"' sd_value(44) '"'.
	p(NT(43), (T(14)+NT(44)+T(14)));
//G60:  __E_sd_22(43)        => '\'' sd_value(44) '\''.
	p(NT(43), (T(15)+NT(44)+T(15)));
//G61:  sd(29)               => 's' 't' 'a' 'n' 'd' 'a' 'l' 'o' 'n' 'e' eq(36) __E_sd_22(43).
	p(NT(29), (T(19)+T(29)+T(30)+T(22)+T(24)+T(30)+T(9)+T(21)+T(22)+T(17)+NT(36)+NT(43)));
//G62:  sd_value(44)         => 'y' 'e' 's'.
	p(NT(44), (T(31)+T(17)+T(19)));
//G63:  sd_value(44)         => 'n' 'o'.
	p(NT(44), (T(22)+T(21)));
//G64:  __E_version_num_23(45) => __E_range_0030_0039(46).
	p(NT(45), (NT(46)));
//G65:  __E_version_num_24(47) => __E_version_num_23(45).
	p(NT(47), (NT(45)));
//G66:  __E_version_num_24(47) => __E_version_num_24(47) __E_version_num_23(45).
	p(NT(47), (NT(47)+NT(45)));
//G67:  version_num(38)      => '1' '.' __E_version_num_24(47).
	p(NT(38), (T(32)+T(26)+NT(47)));
//G68:  __E_eq_25(48)        => s(19).
	p(NT(48), (NT(19)));
//G69:  __E_eq_25(48)        => null.
	p(NT(48), (nul));
//G70:  __E_eq_26(49)        => s(19).
	p(NT(49), (NT(19)));
//G71:  __E_eq_26(49)        => null.
	p(NT(49), (nul));
//G72:  eq(36)               => __E_eq_25(48) '=' __E_eq_26(49).
	p(NT(36), (NT(48)+T(33)+NT(49)));
//G73:  __L_doctype_27(50)   => !>'-'.
	p(NT(50), idni::not_ahead((T(28))));
//G74:  __E_doctype_28(53)   => ext_id(52).
	p(NT(53), (NT(52)));
//G75:  __E_doctype_28(53)   => null.
	p(NT(53), (nul));
//G76:  __E_doctype_29(54)   => s(19).
	p(NT(54), (NT(19)));
//G77:  __E_doctype_29(54)   => null.
	p(NT(54), (nul));
//G78:  __E___E_doctype_30_31(57) => s(19).
	p(NT(57), (NT(19)));
//G79:  __E___E_doctype_30_31(57) => null.
	p(NT(57), (nul));
//G80:  __E_doctype_30(55)   => int_subset(56) __E___E_doctype_30_31(57).
	p(NT(55), (NT(56)+NT(57)));
//G81:  __E_doctype_32(58)   => __E_doctype_30(55).
	p(NT(58), (NT(55)));
//G82:  __E_doctype_32(58)   => null.
	p(NT(58), (nul));
//G83:  doctype(14)          => '<' '!' !>'-'(50) 'D' 'O' 'C' 'T' 'Y' 'P' 'E' s(19) name(51) __E_doctype_28(53) __E_doctype_29(54) __E_doctype_32(58) '>'.
	p(NT(14), (T(5)+T(34)+NT(50)+T(35)+T(36)+T(37)+T(38)+T(39)+T(40)+T(41)+NT(19)+NT(51)+NT(53)+NT(54)+NT(58)+T(10)));
//G84:  ext_id(52)           => s(19) 'S' 'Y' 'S' 'T' 'E' 'M' s(19) system_literal(59).
	p(NT(52), (NT(19)+T(42)+T(39)+T(42)+T(38)+T(41)+T(12)+NT(19)+NT(59)));
//G85:  ext_id(52)           => s(19) 'P' 'U' 'B' 'L' 'I' 'C' s(19) pub_literal(60) s(19) system_literal(59).
	p(NT(52), (NT(19)+T(40)+T(43)+T(44)+T(13)+T(45)+T(37)+NT(19)+NT(60)+NT(19)+NT(59)));
//G86:  __E_pub_literal_33(62) => null.
	p(NT(62), (nul));
//G87:  __E_pub_literal_33(62) => __E_pub_literal_33(62) pubid_char(61).
	p(NT(62), (NT(62)+NT(61)));
//G88:  pub_literal(60)      => '"' __E_pub_literal_33(62) '"'.
	p(NT(60), (T(14)+NT(62)+T(14)));
//G89:  __E_pub_literal_34(64) => null.
	p(NT(64), (nul));
//G90:  __E_pub_literal_34(64) => __E_pub_literal_34(64) pubid_char_sq(63).
	p(NT(64), (NT(64)+NT(63)));
//G91:  pub_literal(60)      => '\'' __E_pub_literal_34(64) '\''.
	p(NT(60), (T(15)+NT(64)+T(15)));
//G92:  __E_system_literal_35(66) => null.
	p(NT(66), (nul));
//G93:  __E_system_literal_35(66) => __E_system_literal_35(66) system_char_dq(65).
	p(NT(66), (NT(66)+NT(65)));
//G94:  system_literal(59)   => '"' __E_system_literal_35(66) '"'.
	p(NT(59), (T(14)+NT(66)+T(14)));
//G95:  __E_system_literal_36(68) => null.
	p(NT(68), (nul));
//G96:  __E_system_literal_36(68) => __E_system_literal_36(68) system_char_sq(67).
	p(NT(68), (NT(68)+NT(67)));
//G97:  system_literal(59)   => '\'' __E_system_literal_36(68) '\''.
	p(NT(59), (T(15)+NT(68)+T(15)));
//G98:  pubid_char(61)       => ' '.
	p(NT(61), (T(1)));
//G99:  pubid_char(61)       => '\r'.
	p(NT(61), (T(3)));
//G100: pubid_char(61)       => '\n'.
	p(NT(61), (T(4)));
//G101: pubid_char(61)       => alpha(3).
	p(NT(61), (NT(3)));
//G102: pubid_char(61)       => digit(1).
	p(NT(61), (NT(1)));
//G103: pubid_char(61)       => '-'.
	p(NT(61), (T(28)));
//G104: pubid_char(61)       => '\''.
	p(NT(61), (T(15)));
//G105: pubid_char(61)       => '('.
	p(NT(61), (T(46)));
//G106: pubid_char(61)       => ')'.
	p(NT(61), (T(47)));
//G107: pubid_char(61)       => '+'.
	p(NT(61), (T(48)));
//G108: pubid_char(61)       => ','.
	p(NT(61), (T(49)));
//G109: pubid_char(61)       => '.'.
	p(NT(61), (T(26)));
//G110: pubid_char(61)       => '/'.
	p(NT(61), (T(50)));
//G111: pubid_char(61)       => ':'.
	p(NT(61), (T(51)));
//G112: pubid_char(61)       => '='.
	p(NT(61), (T(33)));
//G113: pubid_char(61)       => '?'.
	p(NT(61), (T(6)));
//G114: pubid_char(61)       => ';'.
	p(NT(61), (T(52)));
//G115: pubid_char(61)       => '!'.
	p(NT(61), (T(34)));
//G116: pubid_char(61)       => '*'.
	p(NT(61), (T(53)));
//G117: pubid_char(61)       => '#'.
	p(NT(61), (T(54)));
//G118: pubid_char(61)       => '@'.
	p(NT(61), (T(55)));
//G119: pubid_char(61)       => '$'.
	p(NT(61), (T(56)));
//G120: pubid_char(61)       => '_'.
	p(NT(61), (T(27)));
//G121: pubid_char(61)       => '%'.
	p(NT(61), (T(57)));
//G122: __E_pubid_char_sq_37(69) => '\''.
	p(NT(69), (T(15)));
//G123: __N_0(174)           => __E_pubid_char_sq_37(69).
	p(NT(174), (NT(69)));
//G124: pubid_char_sq(63)    => pubid_char(61) & ~( __N_0(174) ).	 # conjunctive
	p(NT(63), (NT(61)) & ~(NT(174)));
//G125: __E_system_char_dq_38(71) => '"'.
	p(NT(71), (T(14)));
//G126: __N_1(175)           => __E_system_char_dq_38(71).
	p(NT(175), (NT(71)));
//G127: system_char_dq(65)   => xml_char(70) & ~( __N_1(175) ).	 # conjunctive
	p(NT(65), (NT(70)) & ~(NT(175)));
//G128: __E_system_char_sq_39(72) => '\''.
	p(NT(72), (T(15)));
//G129: __N_2(176)           => __E_system_char_sq_39(72).
	p(NT(176), (NT(72)));
//G130: system_char_sq(67)   => xml_char(70) & ~( __N_2(176) ).	 # conjunctive
	p(NT(67), (NT(70)) & ~(NT(176)));
//G131: __E_int_subset_40(73) => s(19).
	p(NT(73), (NT(19)));
//G132: __E_int_subset_40(73) => null.
	p(NT(73), (nul));
//G133: __E___E_int_subset_41_42(76) => s(19).
	p(NT(76), (NT(19)));
//G134: __E___E_int_subset_41_42(76) => null.
	p(NT(76), (nul));
//G135: __E_int_subset_41(74) => int_subset_decl(75) __E___E_int_subset_41_42(76).
	p(NT(74), (NT(75)+NT(76)));
//G136: __E_int_subset_43(77) => null.
	p(NT(77), (nul));
//G137: __E_int_subset_43(77) => __E_int_subset_43(77) __E_int_subset_41(74).
	p(NT(77), (NT(77)+NT(74)));
//G138: int_subset(56)       => '[' __E_int_subset_40(73) __E_int_subset_43(77) ']'.
	p(NT(56), (T(58)+NT(73)+NT(77)+T(59)));
//G139: int_subset_decl(75)  => comment(17).
	p(NT(75), (NT(17)));
//G140: int_subset_decl(75)  => pi(18).
	p(NT(75), (NT(18)));
//G141: int_subset_decl(75)  => entity_decl(78).
	p(NT(75), (NT(78)));
//G142: __E_entity_decl_44(80) => s(19).
	p(NT(80), (NT(19)));
//G143: __E_entity_decl_44(80) => null.
	p(NT(80), (nul));
//G144: entity_decl(78)      => '<' '!' 'E' 'N' 'T' 'I' 'T' 'Y' s(19) name(51) s(19) entity_def(79) __E_entity_decl_44(80) '>'.
	p(NT(78), (T(5)+T(34)+T(41)+T(60)+T(38)+T(45)+T(38)+T(39)+NT(19)+NT(51)+NT(19)+NT(79)+NT(80)+T(10)));
//G145: entity_def(79)       => '"' entity_value_dq(81) '"'.
	p(NT(79), (T(14)+NT(81)+T(14)));
//G146: entity_def(79)       => '\'' entity_value_sq(82) '\''.
	p(NT(79), (T(15)+NT(82)+T(15)));
//G147: __E_entity_value_dq_45(84) => null.
	p(NT(84), (nul));
//G148: __E_entity_value_dq_45(84) => __E_entity_value_dq_45(84) entity_char_dq(83).
	p(NT(84), (NT(84)+NT(83)));
//G149: entity_value_dq(81)  => __E_entity_value_dq_45(84).
	p(NT(81), (NT(84)));
//G150: __E_entity_value_sq_46(86) => null.
	p(NT(86), (nul));
//G151: __E_entity_value_sq_46(86) => __E_entity_value_sq_46(86) entity_char_sq(85).
	p(NT(86), (NT(86)+NT(85)));
//G152: entity_value_sq(82)  => __E_entity_value_sq_46(86).
	p(NT(82), (NT(86)));
//G153: __E___E_entity_char_dq_47_48(88) => '&'.
	p(NT(88), (T(61)));
//G154: __E___E_entity_char_dq_47_48(88) => '"'.
	p(NT(88), (T(14)));
//G155: __E___E_entity_char_dq_47_48(88) => '%'.
	p(NT(88), (T(57)));
//G156: __N_3(177)           => __E___E_entity_char_dq_47_48(88).
	p(NT(177), (NT(88)));
//G157: __E_entity_char_dq_47(87) => xml_char(70) & ~( __N_3(177) ).	 # conjunctive
	p(NT(87), (NT(70)) & ~(NT(177)));
//G158: entity_char_dq(83)   => __E_entity_char_dq_47(87).
	p(NT(83), (NT(87)));
//G159: entity_char_dq(83)   => reference(89).
	p(NT(83), (NT(89)));
//G160: __E___E_entity_char_sq_49_50(91) => '&'.
	p(NT(91), (T(61)));
//G161: __E___E_entity_char_sq_49_50(91) => '\''.
	p(NT(91), (T(15)));
//G162: __E___E_entity_char_sq_49_50(91) => '%'.
	p(NT(91), (T(57)));
//G163: __N_4(178)           => __E___E_entity_char_sq_49_50(91).
	p(NT(178), (NT(91)));
//G164: __E_entity_char_sq_49(90) => xml_char(70) & ~( __N_4(178) ).	 # conjunctive
	p(NT(90), (NT(70)) & ~(NT(178)));
//G165: entity_char_sq(85)   => __E_entity_char_sq_49(90).
	p(NT(85), (NT(90)));
//G166: entity_char_sq(85)   => reference(89).
	p(NT(85), (NT(89)));
//G167: element(7)           => empty_tag(92).
	p(NT(7), (NT(92)));
//G168: element(7)           => tag(93) content(94) end_tag(95).
	p(NT(7), (NT(93)+NT(94)+NT(95)));
//G169: __E_empty_tag_51(97) => null.
	p(NT(97), (nul));
//G170: __E_empty_tag_51(97) => __E_empty_tag_51(97) attr(96).
	p(NT(97), (NT(97)+NT(96)));
//G171: __E_empty_tag_52(98) => s(19).
	p(NT(98), (NT(19)));
//G172: __E_empty_tag_52(98) => null.
	p(NT(98), (nul));
//G173: empty_tag(92)        => '<' name(51) __E_empty_tag_51(97) __E_empty_tag_52(98) '/' '>'.
	p(NT(92), (T(5)+NT(51)+NT(97)+NT(98)+T(50)+T(10)));
//G174: __E_tag_53(99)       => null.
	p(NT(99), (nul));
//G175: __E_tag_53(99)       => __E_tag_53(99) attr(96).
	p(NT(99), (NT(99)+NT(96)));
//G176: __E_tag_54(100)      => s(19).
	p(NT(100), (NT(19)));
//G177: __E_tag_54(100)      => null.
	p(NT(100), (nul));
//G178: tag(93)              => '<' name(51) __E_tag_53(99) __E_tag_54(100) '>'.
	p(NT(93), (T(5)+NT(51)+NT(99)+NT(100)+T(10)));
//G179: __E_end_tag_55(101)  => s(19).
	p(NT(101), (NT(19)));
//G180: __E_end_tag_55(101)  => null.
	p(NT(101), (nul));
//G181: end_tag(95)          => '<' '/' name(51) __E_end_tag_55(101) '>'.
	p(NT(95), (T(5)+T(50)+NT(51)+NT(101)+T(10)));
//G182: __E_content_56(103)  => content_item(104) char_data_opt(102).
	p(NT(103), (NT(104)+NT(102)));
//G183: __E_content_57(105)  => null.
	p(NT(105), (nul));
//G184: __E_content_57(105)  => __E_content_57(105) __E_content_56(103).
	p(NT(105), (NT(105)+NT(103)));
//G185: content(94)          => char_data_opt(102) __E_content_57(105).
	p(NT(94), (NT(102)+NT(105)));
//G186: char_data_opt(102)   => null.
	p(NT(102), (nul));
//G187: char_data_opt(102)   => char_data(106).
	p(NT(102), (NT(106)));
//G188: content_item(104)    => element(7).
	p(NT(104), (NT(7)));
//G189: content_item(104)    => cdsect(107).
	p(NT(104), (NT(107)));
//G190: content_item(104)    => pi(18).
	p(NT(104), (NT(18)));
//G191: content_item(104)    => comment(17).
	p(NT(104), (NT(17)));
//G192: attr(96)             => s(19) name(51) eq(36) att_value(108).
	p(NT(96), (NT(19)+NT(51)+NT(36)+NT(108)));
//G193: att_value(108)       => '"' att_value_dq(109) '"'.
	p(NT(108), (T(14)+NT(109)+T(14)));
//G194: att_value(108)       => '\'' att_value_sq(110) '\''.
	p(NT(108), (T(15)+NT(110)+T(15)));
//G195: __E_att_value_dq_58(112) => null.
	p(NT(112), (nul));
//G196: __E_att_value_dq_58(112) => __E_att_value_dq_58(112) att_char_dq(111).
	p(NT(112), (NT(112)+NT(111)));
//G197: att_value_dq(109)    => __E_att_value_dq_58(112).
	p(NT(109), (NT(112)));
//G198: __E_att_value_sq_59(114) => null.
	p(NT(114), (nul));
//G199: __E_att_value_sq_59(114) => __E_att_value_sq_59(114) att_char_sq(113).
	p(NT(114), (NT(114)+NT(113)));
//G200: att_value_sq(110)    => __E_att_value_sq_59(114).
	p(NT(110), (NT(114)));
//G201: __E___E_att_char_dq_60_61(116) => '<'.
	p(NT(116), (T(5)));
//G202: __E___E_att_char_dq_60_61(116) => '&'.
	p(NT(116), (T(61)));
//G203: __E___E_att_char_dq_60_61(116) => '"'.
	p(NT(116), (T(14)));
//G204: __N_5(179)           => __E___E_att_char_dq_60_61(116).
	p(NT(179), (NT(116)));
//G205: __E_att_char_dq_60(115) => xml_char(70) & ~( __N_5(179) ).	 # conjunctive
	p(NT(115), (NT(70)) & ~(NT(179)));
//G206: att_char_dq(111)     => __E_att_char_dq_60(115).
	p(NT(111), (NT(115)));
//G207: att_char_dq(111)     => reference(89).
	p(NT(111), (NT(89)));
//G208: __E___E_att_char_sq_62_63(118) => '<'.
	p(NT(118), (T(5)));
//G209: __E___E_att_char_sq_62_63(118) => '&'.
	p(NT(118), (T(61)));
//G210: __E___E_att_char_sq_62_63(118) => '\''.
	p(NT(118), (T(15)));
//G211: __N_6(180)           => __E___E_att_char_sq_62_63(118).
	p(NT(180), (NT(118)));
//G212: __E_att_char_sq_62(117) => xml_char(70) & ~( __N_6(180) ).	 # conjunctive
	p(NT(117), (NT(70)) & ~(NT(180)));
//G213: att_char_sq(113)     => __E_att_char_sq_62(117).
	p(NT(113), (NT(117)));
//G214: att_char_sq(113)     => reference(89).
	p(NT(113), (NT(89)));
//G215: reference(89)        => entity_ref(119).
	p(NT(89), (NT(119)));
//G216: reference(89)        => char_ref(120).
	p(NT(89), (NT(120)));
//G217: entity_ref(119)      => '&' name(51) ';'.
	p(NT(119), (T(61)+NT(51)+T(52)));
//G218: __E_char_ref_64(121) => digit(1).
	p(NT(121), (NT(1)));
//G219: __E_char_ref_64(121) => __E_char_ref_64(121) digit(1).
	p(NT(121), (NT(121)+NT(1)));
//G220: char_ref(120)        => '&' '#' __E_char_ref_64(121) ';'.
	p(NT(120), (T(61)+T(54)+NT(121)+T(52)));
//G221: __E_char_ref_65(122) => xdigit(2).
	p(NT(122), (NT(2)));
//G222: __E_char_ref_65(122) => __E_char_ref_65(122) xdigit(2).
	p(NT(122), (NT(122)+NT(2)));
//G223: char_ref(120)        => '&' '#' 'x' __E_char_ref_65(122) ';'.
	p(NT(120), (T(61)+T(54)+T(7)+NT(122)+T(52)));
//G224: __E_char_data_66(124) => char_data_char(123).
	p(NT(124), (NT(123)));
//G225: __E_char_data_66(124) => __E_char_data_66(124) char_data_char(123).
	p(NT(124), (NT(124)+NT(123)));
//G226: char_data(106)       => __E_char_data_66(124).
	p(NT(106), (NT(124)));
//G227: __E___E_char_data_char_67_68(126) => '<'.
	p(NT(126), (T(5)));
//G228: __E___E_char_data_char_67_68(126) => '&'.
	p(NT(126), (T(61)));
//G229: __N_7(181)           => __E___E_char_data_char_67_68(126).
	p(NT(181), (NT(126)));
//G230: __E_char_data_char_67(125) => ~( __N_7(181) ) & xml_char(70).	 # conjunctive
	p(NT(125), ~(NT(181)) & (NT(70)));
//G231: char_data_char(123)  => __E_char_data_char_67(125).
	p(NT(123), (NT(125)));
//G232: char_data_char(123)  => reference(89).
	p(NT(123), (NT(89)));
//G233: cdsect(107)          => '<' '!' '[' 'C' 'D' 'A' 'T' 'A' '[' cdata_body(127) ']' ']' '>'.
	p(NT(107), (T(5)+T(34)+T(58)+T(37)+T(35)+T(62)+T(38)+T(62)+T(58)+NT(127)+T(59)+T(59)+T(10)));
//G234: __E_cdata_body_69(129) => null.
	p(NT(129), (nul));
//G235: __E_cdata_body_69(129) => __E_cdata_body_69(129) cdata_part(128).
	p(NT(129), (NT(129)+NT(128)));
//G236: cdata_body(127)      => __E_cdata_body_69(129) cdata_tail(130).
	p(NT(127), (NT(129)+NT(130)));
//G237: __E___E_cdata_part_70_71(132) => ']'.
	p(NT(132), (T(59)));
//G238: __N_8(182)           => __E___E_cdata_part_70_71(132).
	p(NT(182), (NT(132)));
//G239: __E_cdata_part_70(131) => ~( __N_8(182) ) & xml_char(70).	 # conjunctive
	p(NT(131), ~(NT(182)) & (NT(70)));
//G240: cdata_part(128)      => __E_cdata_part_70(131).
	p(NT(128), (NT(131)));
//G241: __L_cdata_part_72(133) => !>']'.
	p(NT(133), idni::not_ahead((T(59))));
//G242: cdata_part(128)      => ']' !>']'(133).
	p(NT(128), (T(59)+NT(133)));
//G243: __E_cdata_part_73(134) => ']'.
	p(NT(134), (T(59)));
//G244: __E_cdata_part_73(134) => __E_cdata_part_73(134) ']'.
	p(NT(134), (NT(134)+T(59)));
//G245: __E_cdata_part_74(135) => ']'.
	p(NT(135), (T(59)));
//G246: __E_cdata_part_74(135) => '>'.
	p(NT(135), (T(10)));
//G247: __L_cdata_part_75(136) => !>__E_cdata_part_74(135).
	p(NT(136), idni::not_ahead((NT(135))));
//G248: cdata_part(128)      => ']' __E_cdata_part_73(134) !>(']' | '>')(136).
	p(NT(128), (T(59)+NT(134)+NT(136)));
//G249: __E_cdata_tail_76(137) => null.
	p(NT(137), (nul));
//G250: __E_cdata_tail_76(137) => __E_cdata_tail_76(137) ']'.
	p(NT(137), (NT(137)+T(59)));
//G251: cdata_tail(130)      => __E_cdata_tail_76(137).
	p(NT(130), (NT(137)));
//G252: comment(17)          => '<' '!' '-' '-' comment_body(138) '-' '-' '>'.
	p(NT(17), (T(5)+T(34)+T(28)+T(28)+NT(138)+T(28)+T(28)+T(10)));
//G253: __E_comment_body_77(140) => null.
	p(NT(140), (nul));
//G254: __E_comment_body_77(140) => __E_comment_body_77(140) comment_char(139).
	p(NT(140), (NT(140)+NT(139)));
//G255: comment_body(138)    => __E_comment_body_77(140).
	p(NT(138), (NT(140)));
//G256: __E___E_comment_char_78_79(142) => '-'.
	p(NT(142), (T(28)));
//G257: __N_9(183)           => __E___E_comment_char_78_79(142).
	p(NT(183), (NT(142)));
//G258: __E_comment_char_78(141) => ~( __N_9(183) ) & xml_char(70).	 # conjunctive
	p(NT(141), ~(NT(183)) & (NT(70)));
//G259: comment_char(139)    => __E_comment_char_78(141).
	p(NT(139), (NT(141)));
//G260: __L_comment_char_80(143) => !>'-'.
	p(NT(143), idni::not_ahead((T(28))));
//G261: comment_char(139)    => '-' !>'-'(143).
	p(NT(139), (T(28)+NT(143)));
//G262: __L_comment_char_81(144) => !>'>'.
	p(NT(144), idni::not_ahead((T(10))));
//G263: comment_char(139)    => '-' '-' !>'>'(144).
	p(NT(139), (T(28)+T(28)+NT(144)));
//G264: __E_pi_82(146)       => s(19) pi_data(147).
	p(NT(146), (NT(19)+NT(147)));
//G265: __E_pi_83(148)       => __E_pi_82(146).
	p(NT(148), (NT(146)));
//G266: __E_pi_83(148)       => null.
	p(NT(148), (nul));
//G267: pi(18)               => '<' '?' pi_target(145) __E_pi_83(148) '?' '>'.
	p(NT(18), (T(5)+T(6)+NT(145)+NT(148)+T(6)+T(10)));
//G268: __N_10(184)          => xml_name(32).
	p(NT(184), (NT(32)));
//G269: pi_target(145)       => name(51) & ~( __N_10(184) ).	 # conjunctive
	p(NT(145), (NT(51)) & ~(NT(184)));
//G270: __E_pi_data_84(150)  => null.
	p(NT(150), (nul));
//G271: __E_pi_data_84(150)  => __E_pi_data_84(150) pi_char(149).
	p(NT(150), (NT(150)+NT(149)));
//G272: pi_data(147)         => __E_pi_data_84(150).
	p(NT(147), (NT(150)));
//G273: __E___E_pi_char_85_86(152) => '?'.
	p(NT(152), (T(6)));
//G274: __N_11(185)          => __E___E_pi_char_85_86(152).
	p(NT(185), (NT(152)));
//G275: __E_pi_char_85(151)  => ~( __N_11(185) ) & xml_char(70).	 # conjunctive
	p(NT(151), ~(NT(185)) & (NT(70)));
//G276: pi_char(149)         => __E_pi_char_85(151).
	p(NT(149), (NT(151)));
//G277: __L_pi_char_87(153)  => !>'>'.
	p(NT(153), idni::not_ahead((T(10))));
//G278: pi_char(149)         => '?' !>'>'(153).
	p(NT(149), (T(6)+NT(153)));
//G279: __E_name_88(156)     => null.
	p(NT(156), (nul));
//G280: __E_name_88(156)     => __E_name_88(156) name_char(155).
	p(NT(156), (NT(156)+NT(155)));
//G281: name(51)             => name_start(154) __E_name_88(156).
	p(NT(51), (NT(154)+NT(156)));
//G282: name_start(154)      => ':'.
	p(NT(154), (T(51)));
//G283: name_start(154)      => '_'.
	p(NT(154), (T(27)));
//G284: name_start(154)      => alpha(3).
	p(NT(154), (NT(3)));
//G285: name_start(154)      => __E_range_00C0_00D6(157).
	p(NT(154), (NT(157)));
//G286: name_start(154)      => __E_range_00D8_00F6(158).
	p(NT(154), (NT(158)));
//G287: name_start(154)      => __E_range_00F8_02FF(159).
	p(NT(154), (NT(159)));
//G288: name_start(154)      => __E_range_0370_037D(160).
	p(NT(154), (NT(160)));
//G289: name_start(154)      => __E_range_037F_1FFF(161).
	p(NT(154), (NT(161)));
//G290: name_start(154)      => __E_range_200C_200D(162).
	p(NT(154), (NT(162)));
//G291: name_start(154)      => __E_range_2070_218F(163).
	p(NT(154), (NT(163)));
//G292: name_start(154)      => __E_range_2C00_2FEF(164).
	p(NT(154), (NT(164)));
//G293: name_start(154)      => __E_range_3001_D7FF(165).
	p(NT(154), (NT(165)));
//G294: name_start(154)      => __E_range_F900_FDCF(166).
	p(NT(154), (NT(166)));
//G295: name_start(154)      => __E_range_FDF0_FFFD(167).
	p(NT(154), (NT(167)));
//G296: name_start(154)      => __E_range_10000_EFFFF(168).
	p(NT(154), (NT(168)));
//G297: name_char(155)       => name_start(154).
	p(NT(155), (NT(154)));
//G298: name_char(155)       => digit(1).
	p(NT(155), (NT(1)));
//G299: name_char(155)       => '-'.
	p(NT(155), (T(28)));
//G300: name_char(155)       => '.'.
	p(NT(155), (T(26)));
//G301: name_char(155)       => '\u00B7'.
	p(NT(155), (T(63)));
//G302: name_char(155)       => __E_range_0300_036F(169).
	p(NT(155), (NT(169)));
//G303: name_char(155)       => __E_range_203F_2040(170).
	p(NT(155), (NT(170)));
//G304: xml_char(70)         => '\t'.
	p(NT(70), (T(2)));
//G305: xml_char(70)         => '\n'.
	p(NT(70), (T(4)));
//G306: xml_char(70)         => '\r'.
	p(NT(70), (T(3)));
//G307: xml_char(70)         => __E_range_0020_D7FF(171).
	p(NT(70), (NT(171)));
//G308: xml_char(70)         => __E_range_E000_FFFD(172).
	p(NT(70), (NT(172)));
//G309: xml_char(70)         => __E_range_10000_10FFFF(173).
	p(NT(70), (NT(173)));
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

} // namespace xml_parser_data

struct xml_parser_nonterminals {
	enum nonterminal {
		nul, digit, xdigit, alpha, start, document, prolog, element, misc, __E_document_0, 
		xml_decl, __E_prolog_1, __E_prolog_2, __E_prolog_3, doctype, __E___E_prolog_3_4, __E_prolog_5, comment, pi, s, 
		__E_s_6, __E_s_7, __E_s_8, __L_s_9, version_info, __E_xml_decl_10, encoding, __E_xml_decl_11, __E_xml_decl_12, sd, 
		__E_xml_decl_13, __E_xml_decl_14, xml_name, __E_xml_name_15, __E_xml_name_16, __E_xml_name_17, eq, __E_version_info_18, version_num, __E_encoding_19, 
		enc_name, __E_enc_name_20, __E_enc_name_21, __E_sd_22, sd_value, __E_version_num_23, __E_range_0030_0039, __E_version_num_24, __E_eq_25, __E_eq_26, 
		__L_doctype_27, name, ext_id, __E_doctype_28, __E_doctype_29, __E_doctype_30, int_subset, __E___E_doctype_30_31, __E_doctype_32, system_literal, 
		pub_literal, pubid_char, __E_pub_literal_33, pubid_char_sq, __E_pub_literal_34, system_char_dq, __E_system_literal_35, system_char_sq, __E_system_literal_36, __E_pubid_char_sq_37, 
		xml_char, __E_system_char_dq_38, __E_system_char_sq_39, __E_int_subset_40, __E_int_subset_41, int_subset_decl, __E___E_int_subset_41_42, __E_int_subset_43, entity_decl, entity_def, 
		__E_entity_decl_44, entity_value_dq, entity_value_sq, entity_char_dq, __E_entity_value_dq_45, entity_char_sq, __E_entity_value_sq_46, __E_entity_char_dq_47, __E___E_entity_char_dq_47_48, reference, 
		__E_entity_char_sq_49, __E___E_entity_char_sq_49_50, empty_tag, tag, content, end_tag, attr, __E_empty_tag_51, __E_empty_tag_52, __E_tag_53, 
		__E_tag_54, __E_end_tag_55, char_data_opt, __E_content_56, content_item, __E_content_57, char_data, cdsect, att_value, att_value_dq, 
		att_value_sq, att_char_dq, __E_att_value_dq_58, att_char_sq, __E_att_value_sq_59, __E_att_char_dq_60, __E___E_att_char_dq_60_61, __E_att_char_sq_62, __E___E_att_char_sq_62_63, entity_ref, 
		char_ref, __E_char_ref_64, __E_char_ref_65, char_data_char, __E_char_data_66, __E_char_data_char_67, __E___E_char_data_char_67_68, cdata_body, cdata_part, __E_cdata_body_69, 
		cdata_tail, __E_cdata_part_70, __E___E_cdata_part_70_71, __L_cdata_part_72, __E_cdata_part_73, __E_cdata_part_74, __L_cdata_part_75, __E_cdata_tail_76, comment_body, comment_char, 
		__E_comment_body_77, __E_comment_char_78, __E___E_comment_char_78_79, __L_comment_char_80, __L_comment_char_81, pi_target, __E_pi_82, pi_data, __E_pi_83, pi_char, 
		__E_pi_data_84, __E_pi_char_85, __E___E_pi_char_85_86, __L_pi_char_87, name_start, name_char, __E_name_88, __E_range_00C0_00D6, __E_range_00D8_00F6, __E_range_00F8_02FF, 
		__E_range_0370_037D, __E_range_037F_1FFF, __E_range_200C_200D, __E_range_2070_218F, __E_range_2C00_2FEF, __E_range_3001_D7FF, __E_range_F900_FDCF, __E_range_FDF0_FFFD, __E_range_10000_EFFFF, __E_range_0300_036F, 
		__E_range_203F_2040, __E_range_0020_D7FF, __E_range_E000_FFFD, __E_range_10000_10FFFF, __N_0, __N_1, __N_2, __N_3, __N_4, __N_5, 
		__N_6, __N_7, __N_8, __N_9, __N_10, __N_11, __AMB__, 
	};
};

#ifdef _MSC_VER
// the base parser puts its chart indexes on a cache line, so the padding is wanted
#	pragma warning(push)
#	pragma warning(disable : 4324)
#endif
struct xml_parser : public idni::parser<char, char32_t>, public xml_parser_nonterminals {
	static xml_parser& instance() {
		static xml_parser inst;
		return inst;
	}
	// each thread owns its grammar, because a parse writes into it
	static xml_parser& thread_instance() {
		[[maybe_unused]] thread_local const bool checked =
			(assert(::idni::thread_use_ok()), true);
		thread_local xml_parser inst(
			xml_parser_data::make_thread_grammar());
		return inst;
	}
	xml_parser() : idni::parser<char_type, terminal_type>(
		xml_parser_data::grammar(),
		xml_parser_data::make_parser_options()) {}
	explicit xml_parser(std::shared_ptr<
		::idni::grammar<char_type, terminal_type>> g)
		: idni::parser<char_type, terminal_type>(std::move(g),
		xml_parser_data::make_parser_options()) {}
	size_t id(const std::basic_string<char_type>& name) {
		return xml_parser_data::nts().get(name);
	}
	const std::basic_string<char_type>& name(size_t id) {
		return xml_parser_data::nts().get(id);
	}
	symbol_type literal(const nonterminal& nt) {
		return symbol_type(nt, &xml_parser_data::nts());
	}
};
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

#endif // __XML_PARSER_H__
