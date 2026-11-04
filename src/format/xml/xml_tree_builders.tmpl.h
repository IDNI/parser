// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__XML_TREE_BUILDERS_TMPL_H__
#define __IDNI__PARSER__FORMAT__XML_TREE_BUILDERS_TMPL_H__

#include "xml.h"

namespace idni::format::xml {

inline tref tree::build_element(std::string_view qname, const trefs& ch) {
	return get(node(xml_parser::element, 0, std::string(qname)), ch);
}

inline tref tree::build_attr(std::string_view name, tref value,
	tref name_info)
{
	if (name_info == nullptr)
		return get(node(xml_parser::attr, 0, std::string(name)), value);
	return get(node(xml_parser::attr, 0, std::string(name)),
		trefs{ value, name_info });
}

inline tref tree::build_name_info(std::string_view namespace_iri,
	const std::optional<std::string_view>& base_iri,
	const std::optional<std::string_view>& language)
{
	trefs ch;
	uint64_t flags = 0;
	if (base_iri) {
		flags |= detail::name_info_has_base;
		ch.push_back(build_text(*base_iri));
	}
	if (language) {
		flags |= detail::name_info_has_language;
		ch.push_back(build_text(*language));
	}
	return get(node(xml_parser::nonterminal::name, flags,
		std::string(namespace_iri)), ch);
}

inline tref tree::build_text(std::string_view text) {
	return get(node(xml_parser::char_data, 0, std::string(text)));
}

inline tref tree::build_cdata(std::string_view text) {
	return get(node(xml_parser::cdsect, 0, std::string(text)));
}

inline tref tree::build_comment(std::string_view text) {
	return get(node(xml_parser::comment, 0, std::string(text)));
}

inline tref tree::build_pi(std::string_view target, tref data) {
	if (data == nullptr)
		return get(node(xml_parser::pi, 0, std::string(target)));
	return get(node(xml_parser::pi, 0, std::string(target)), data);
}

inline tref tree::build_document(const trefs& ch) {
	return get(xml_parser::document, ch);
}

} // namespace idni::format::xml

#endif // __IDNI__PARSER__FORMAT__XML_TREE_BUILDERS_TMPL_H__
