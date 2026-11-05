// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__XML_H__
#define __IDNI__PARSER__FORMAT__XML_H__

#include <array>
#include <compare>
#include <cstdint>
#include <functional>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../utility/diagnostics.h"
#include "../../utility/tree.h"
#include "../../parser_strings.h"
#include "xml_parser.generated.h"
#include "xml_options.h"

namespace idni::format::xml {

using code  = idni::diagnostics::code;
using label = idni::parser_strings::label;

using parse_tree = xml_parser::tree;
using trv  = parse_tree::traverser;

struct read_options {
	bool keep_comments = false;
	size_t max_depth = 0;
	size_t max_entity_expansion = default_max_entity_expansion;
	size_t max_input = 0;
	size_t max_base_bytes = default_max_base_bytes;
	// The base IRI of the document entity, empty when it is not known.
	std::string base_iri = {};
	static read_options lenient(size_t max_depth, size_t max_entity_expansion);
};

struct node {
	using type = xml_parser::nonterminal;

	const type nt;
	const uint64_t data;
	const std::string str;
	const uint64_t hash;

	explicit node(type nt = xml_parser::document, uint64_t data = 0,
		std::string str = {});

	static const std::string& name(size_t nt);
	const std::string& name() const;
	size_t get_nt() const;
	uint64_t hashit() const;
	std::weak_ordering operator<=>(const node& that) const;
	bool operator==(const node& that) const;
};

struct document {
	tref root = nullptr;
};

namespace detail {

// A text and the offsets of the CR that the line-end normalization removed.
// Each joined offset is the offset of the LF that follows the removed CR.
struct source_map {
	std::string_view text;
	std::vector<size_t> joined_cp;
	std::vector<size_t> joined_byte;

	size_t code_point_at(size_t byte) const;
	size_t input_code_point(size_t cp) const;
	size_t input_byte(size_t byte) const;
	std::array<diagnostics::attr_in, 3> pos(size_t cp) const;
};

} // namespace detail

struct tree : public lcrs_tree<node> {
	using node_type = node;
	using base_t    = lcrs_tree<node>;
	using type      = node::type;

	tref get() const;
	static const tree& get(const tref id);
	static const tree& get(const htref& h);
	static htref geth(tref id);

	static tref get(const node& v);
	static tref get(const node& v, tref ch);
	static tref get(const node& v, const trefs& ch, tref r = nullptr);
	static tref get(type nt, const trefs& ch, tref r = nullptr);

	tref_range<node> children() const;
	const tree& child_tree(size_t n) const;
	bool is(size_t nt) const;
	type get_type() const;
	const std::string& get_string() const { return value.str; }

	static tref build_element(std::string_view qname, const trefs& ch);
	static tref build_attr(std::string_view name, tref value,
		tref name_info = nullptr);
	static tref build_name_info(std::string_view namespace_iri,
		const std::optional<std::string_view>& base_iri,
		const std::optional<std::string_view>& language = std::nullopt);
	static tref build_text(std::string_view text);
	static tref build_cdata(std::string_view text);
	static tref build_comment(std::string_view text);
	static tref build_pi(std::string_view target, tref data);
	static tref build_document(const trefs& ch);

	// @p source holds the text that the parser read.
	static diagnostics::result<tref> from_parse(const parse_tree& t,
		const detail::source_map& source, const read_options& o = {});

	static diagnostics::result<tref> get(std::string_view text,
		const read_options& o = {});

	std::ostream& print_tree(std::ostream& os, size_t s = 0) const;
};

diagnostics::result<document> read(std::string_view text,
	const read_options& o = {});

bool is(tref n, size_t nt);

// These functions hide the layout of the name parts. An element starts with a
// child `name` with its namespace IRI, base IRI and language. A namespaced
// attribute has that child after its value.
std::string_view prefix(tref n);
std::string_view local_name(tref n);
// "" when the element or the attribute is in no namespace.
std::string_view namespace_iri(tref n);
std::optional<std::string_view> base_iri(tref element);
// The inherited xml:lang of an element, none for no language.
std::optional<std::string_view> language(tref element);
template <typename F> void for_each_attribute(tref element, F&& f);
template <typename F> void for_each_content(tref element, F&& f);

struct c14n_options {
	// When true, write @p element and its descendants; else only its content.
	bool whole_element = true;
	bool with_comments = false;
	// InclusiveNamespaces PrefixList tokens, including #default when needed.
	std::vector<std::string> inclusive_prefixes;
	// An ancestor of the element; its namespace declarations seed the walk.
	tref namespace_context = nullptr;
};

// Exclusive XML Canonicalization 1.0 of an element subtree.
// Read with read_options.keep_comments to keep processing instructions.
std::string exclusive_canonical(tref element,
	const c14n_options& o = {});

} // namespace idni::format::xml

#include "xml.tmpl.h"
#include "xml_tree.tmpl.h"
#include "xml_tree_builders.tmpl.h"
#include "xml_tree_from_parser.tmpl.h"
#include "xml_c14n.tmpl.h"

#endif // __IDNI__PARSER__FORMAT__XML_H__
