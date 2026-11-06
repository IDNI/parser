// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__XML_TREE_FROM_PARSER_TMPL_H__
#define __IDNI__PARSER__FORMAT__XML_TREE_FROM_PARSER_TMPL_H__

#include <cctype>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "xml.h"
#include "../iri/iri.h"
#include "../../utility/characters.h"

namespace idni::format::xml {

namespace detail {

inline std::string terminal_text(tref p) {
	return parse_tree::get(p).get_terminals();
}

inline std::string name_text(tref p) {
	parse_tree::traverser t(p);
	if (auto n = t | static_cast<size_t>(xml_parser::nonterminal::name); n)
		return terminal_text(n.value());
	return terminal_text(p);
}

inline size_t start_of(tref p) {
	return parse_tree::get(p).get_location()[0];
}

inline bool is_legal_xml_char(uint32_t cp) {
	if (cp == 0x9 || cp == 0xA || cp == 0xD) return true;
	if (cp >= 0x20 && cp <= 0xD7FF) return true;
	if (cp >= 0xE000 && cp <= 0xFFFD) return true;
	if (cp >= 0x10000 && cp <= 0x10FFFF) return true;
	return false;
}

inline bool name_is_xml_pi_target(std::string_view name) {
	if (name.size() != 3) return false;
	return (name[0] == 'x' || name[0] == 'X')
		&& (name[1] == 'm' || name[1] == 'M')
		&& (name[2] == 'l' || name[2] == 'L');
}

enum class white_space { text, attribute };

// Section 3.3.3 of XML 1.0 normalizes the raw characters only, so a
// character reference keeps its character.
inline void append_normalized(std::string& out, char c, white_space ws) {
	if (ws == white_space::attribute
			&& (c == '\t' || c == '\n' || c == '\r'))
		out += ' ';
	else out += c;
}

inline std::optional<uint32_t> char_ref_value(std::string_view digits) {
	const bool hex = !digits.empty() && (digits[0] == 'x' || digits[0] == 'X');
	if (hex) digits.remove_prefix(1);
	if (digits.empty()) return std::nullopt;
	uint32_t cp = 0;
	for (const char c : digits) {
		uint32_t d;
		if (c >= '0' && c <= '9') d = static_cast<uint32_t>(c - '0');
		else if (hex && c >= 'a' && c <= 'f')
			d = static_cast<uint32_t>(c - 'a' + 10);
		else if (hex && c >= 'A' && c <= 'F')
			d = static_cast<uint32_t>(c - 'A' + 10);
		else return std::nullopt;
		cp = cp * (hex ? 16 : 10) + d;
		if (cp > 0x10FFFF) return std::nullopt;
	}
	if (!is_legal_xml_char(cp)) return std::nullopt;
	return cp;
}

// Name characters of section 2.3 of XML 1.0.
inline bool is_xml_name_start(char32_t c) {
	return c == ':' || c == '_' || (c >= 'A' && c <= 'Z')
		|| (c >= 'a' && c <= 'z') || (c >= 0xC0 && c <= 0xD6)
		|| (c >= 0xD8 && c <= 0xF6) || (c >= 0xF8 && c <= 0x2FF)
		|| (c >= 0x370 && c <= 0x37D) || (c >= 0x37F && c <= 0x1FFF)
		|| (c >= 0x200C && c <= 0x200D) || (c >= 0x2070 && c <= 0x218F)
		|| (c >= 0x2C00 && c <= 0x2FEF) || (c >= 0x3001 && c <= 0xD7FF)
		|| (c >= 0xF900 && c <= 0xFDCF) || (c >= 0xFDF0 && c <= 0xFFFD)
		|| (c >= 0x10000 && c <= 0xEFFFF);
}

inline bool is_xml_name_char(char32_t c) {
	return is_xml_name_start(c) || c == '-' || c == '.'
		|| (c >= '0' && c <= '9') || c == 0xB7
		|| (c >= 0x300 && c <= 0x36F) || (c >= 0x203F && c <= 0x2040);
}

// True when @p body (the text between '&' and ';') is a name, "#" and
// decimal digits, or "#x" and hexadecimal digits.
inline bool is_reference_body(std::string_view body) {
	if (body.empty()) return false;
	if (body[0] == '#') {
		const bool hex = body.size() > 1 && body[1] == 'x';
		const std::string_view d = body.substr(hex ? 2 : 1);
		if (d.empty()) return false;
		for (const char c : d)
			if (!(c >= '0' && c <= '9') && !(hex && ((c >= 'a' && c <= 'f')
					|| (c >= 'A' && c <= 'F'))))
				return false;
		return true;
	}
	const std::u32string n = to_u32string(std::string(body));
	if (n.empty() || !is_xml_name_start(n[0])) return false;
	for (const char32_t c : n) if (!is_xml_name_char(c)) return false;
	return true;
}

inline std::optional<char> predefined_entity(std::string_view name) {
	if (name == "lt") return '<';
	if (name == "gt") return '>';
	if (name == "amp") return '&';
	if (name == "apos") return '\'';
	if (name == "quot") return '"';
	return std::nullopt;
}

// The replacement text of an internal entity (section 4.5 of XML 1.0):
// character references expanded, entity references kept.
struct entity {
	std::string name;
	std::string replacement;
	bool has_lt = false;
	bool has_cdata_end = false;
	bool bad_reference = false;
	bool markup_body = false;
};

struct string_hash {
	using is_transparent = void;
	size_t operator()(std::string_view s) const {
		return std::hash<std::string_view>{}(s);
	}
};

// The internal entities of one document and the state of their expansion.
struct entity_table {
	std::vector<entity> entities;
	std::unordered_map<std::string, size_t, string_hash, std::equal_to<>>
		index;
	std::vector<bool> active;
	// Code point of the reference that activated each entity (cycle errors).
	std::vector<size_t> ref_at;
	// Bytes of replacement text that the references include, for the whole
	// document. An entity with an empty replacement text adds nothing, but
	// the text that names it counts, so the work stays bounded.
	size_t included = 0;
	size_t limit = 0;
	bool external_subset = false;
	bool standalone = false;
	// Parsed markup replacement trees, one slot per entity index.
	std::vector<tref> markup_roots;
	// The result of each entity stays valid over searches, because all
	// declarations come before the content.
	enum class reach : unsigned char { unknown, plain, markup };
	std::vector<reach> markup_reach;

	// The rule "Entity Declared" of section 4.1. The reader reads no
	// external subset, so without standalone="yes" a name can be declared
	// there.
	bool must_declare() const { return !external_subset || standalone; }
};

// @p base is the code point offset of the first character of @p literal.
inline diagnostics::result<entity> make_entity(std::string name,
	std::string_view literal, const source_map& source, size_t base)
{
	diagnostics::result<entity> R;
	entity e;
	e.name = std::move(name);
	e.replacement.reserve(literal.size());
	for (size_t i = 0; i < literal.size();) {
		const size_t semi = literal[i] == '&' && i + 1 < literal.size()
				&& literal[i + 1] == '#'
			? literal.find(';', i) : std::string_view::npos;
		if (semi == std::string_view::npos) {
			e.replacement += literal[i++];
			continue;
		}
		const auto cp = char_ref_value(literal.substr(i + 2, semi - i - 2));
		if (!cp) {
			const auto pa = source.pos(
				base + count_code_points(literal.substr(0, i)));
			return R.with_error(code::parse_error,
				parser_strings::messages::xml_invalid_char_ref,
				{ pa[0], pa[1], pa[2], { label::name, e.name } });
		}
		e.replacement += to_std_string(std::u32string(1,
			static_cast<char32_t>(*cp)));
		i = semi + 1;
	}
	const std::string_view t = e.replacement;
	e.has_lt = t.find('<') != std::string_view::npos;
	// The content parser checks a text with markup in its parsed context.
	if (e.has_lt) return std::move(R).with_value(std::move(e));
	e.has_cdata_end = t.find("]]>") != std::string_view::npos;
	for (size_t i = t.find('&'); i != std::string_view::npos && !e.bad_reference;
			i = t.find('&', i + 1)) {
		const size_t semi = t.find(';', i);
		e.bad_reference = semi == std::string_view::npos
			|| !is_reference_body(t.substr(i + 1, semi - i - 1));
	}
	return std::move(R).with_value(std::move(e));
}

// @p base is the code point offset of the first character of @p raw. The
// expansion uses one stack of frames: each frame reads one replacement text.
inline diagnostics::result<std::string> expand_xml_refs(
	std::string_view raw, const source_map& source, size_t base,
	white_space ws, entity_table& table)
{
	struct frame {
		std::string_view text;
		size_t i;
		size_t entity;
	};
	constexpr size_t document = SIZE_MAX;
	diagnostics::result<std::string> R;
	std::string out;
	out.reserve(raw.size());
	std::vector<frame> stack{ { raw, 0, document } };
	size_t outer = 0;
	auto at_outer = [&] {
		return source.pos(base + count_code_points(raw.substr(0, outer)));
	};
	auto fail = [&](code c, std::string_view msg, std::string_view name,
		size_t limit = 0)
	{
		for (const frame& f : stack)
			if (f.entity != document) table.active[f.entity] = false;
		const auto pa = at_outer();
		const size_t depth = stack.size() - 1;
		if (limit != 0)
			return R.with_error(c, msg, { pa[0], pa[1], pa[2],
				{ label::name, name }, { label::depth, depth },
				{ label::limit, limit } });
		return R.with_error(c, msg, { pa[0], pa[1], pa[2],
			{ label::name, name }, { label::depth, depth } });
	};
	while (!stack.empty()) {
		frame& f = stack.back();
		if (f.i == f.text.size()) {
			if (f.entity != document) table.active[f.entity] = false;
			stack.pop_back();
			continue;
		}
		if (f.text[f.i] != '&') {
			append_normalized(out, f.text[f.i++], ws);
			continue;
		}
		const size_t semi = f.text.find(';', f.i + 1);
		if (semi == std::string_view::npos) {
			out += f.text[f.i++];
			continue;
		}
		if (stack.size() == 1) outer = f.i;
		const std::string_view ent = f.text.substr(f.i + 1, semi - f.i - 1);
		const std::string_view in = f.entity == document
			? std::string_view{} : table.entities[f.entity].name;
		f.i = semi + 1;
		if (const auto c = predefined_entity(ent); c) {
			out += *c;
			continue;
		}
		if (!ent.empty() && ent[0] == '#') {
			const auto cp = char_ref_value(ent.substr(1));
			if (!cp) return fail(code::parse_error,
				parser_strings::messages::xml_invalid_char_ref, in);
			out += to_std_string(std::u32string(1,
				static_cast<char32_t>(*cp)));
			continue;
		}
		const auto it = table.index.find(ent);
		if (it == table.index.end()) {
			if (table.must_declare()) return fail(code::not_found,
				parser_strings::messages::xml_undeclared_entity, ent);
			const auto pa = at_outer();
			R.report().warning(parser_strings::messages::xml_undeclared_entity,
				{ pa[0], pa[1], pa[2], { label::name, ent } });
			out += '&';
			out.append(ent);
			out += ';';
			continue;
		}
		const size_t e = it->second;
		const entity& en = table.entities[e];
		if (table.active[e]) {
			const auto pa = source.pos(table.ref_at[e]);
			const size_t depth = stack.size() - 1;
			return R.with_error(code::parse_error,
				parser_strings::messages::xml_entity_cycle,
				{ pa[0], pa[1], pa[2],
					{ label::name, ent }, { label::depth, depth } });
		}
		if (en.has_lt && ws == white_space::attribute)
			return fail(code::parse_error,
				parser_strings::messages::xml_lt_in_attribute_entity, ent);
		if (en.has_lt && !en.markup_body) return fail(code::parse_error,
			parser_strings::messages::xml_entity_markup, ent);
		if (ws == white_space::text && en.has_cdata_end)
			return fail(code::parse_error,
				parser_strings::messages::xml_cdata_end_in_text, ent);
		if (en.bad_reference) return fail(code::parse_error,
			parser_strings::messages::xml_entity_bad_reference, ent);
		table.included += en.replacement.size();
		if (table.limit != 0 && table.included > table.limit)
			return fail(code::out_of_range,
				parser_strings::messages::xml_entity_expansion_too_long, ent,
				table.limit);
		table.ref_at[e] = base + count_code_points(raw.substr(0, outer));
		table.active[e] = true;
		stack.push_back({ en.replacement, 0, e });
	}
	return std::move(R).with_value(std::move(out));
}

inline constexpr std::string_view xml_namespace =
	"http://www.w3.org/XML/1998/namespace";
inline constexpr std::string_view xmlns_namespace =
	"http://www.w3.org/2000/xmlns/";
inline constexpr size_t no_iri = SIZE_MAX;

// Section 4 of Namespaces in XML: no colon, or one colon between a prefix and
// a local part that starts as a name starts.
inline bool is_qname(std::string_view n) {
	const size_t c = n.find(':');
	if (c == std::string_view::npos) return true;
	if (c == 0 || c + 1 == n.size()) return false;
	if (n.find(':', c + 1) != std::string_view::npos) return false;
	const std::u32string local = to_u32string(std::string(n.substr(c + 1)));
	return !local.empty() && is_xml_name_start(local[0]);
}

inline std::string_view qname_prefix(std::string_view n) {
	const size_t c = n.find(':');
	return c == std::string_view::npos ? std::string_view{} : n.substr(0, c);
}

inline std::string_view qname_local(std::string_view n) {
	const size_t c = n.find(':');
	return c == std::string_view::npos ? n : n.substr(c + 1);
}

// The namespace bindings and the base IRIs of the open elements. Each element
// adds only its own declarations and removes them at its end, so no element
// copies the scope (section 6.1 of Namespaces in XML).
struct name_scope {
	struct frame {
		std::string qname;
		std::vector<std::string> bound;
		size_t base = no_iri;  // index in bases
		size_t language = no_iri;  // index in iris
		trefs attrs;
		tref info = nullptr;
	};
	// A base IRI, and its components when it is absolute, so a child
	// resolves against it with no new parse.
	struct base_entry {
		std::string text;
		std::optional<iri::base_components> components;
	};
	std::vector<frame> frames;
	std::unordered_map<std::string, std::vector<size_t>, string_hash,
		std::equal_to<>> bindings;
	std::vector<std::string> iris;
	std::unordered_map<std::string, size_t, string_hash, std::equal_to<>>
		iri_index;
	std::vector<base_entry> bases;
	size_t document_base = no_iri;
	size_t base_bytes = 0;
	size_t base_limit = 0;

	size_t intern(std::string_view iri) {
		if (auto it = iri_index.find(iri); it != iri_index.end())
			return it->second;
		iris.emplace_back(iri);
		iri_index.emplace(iris.back(), iris.size() - 1);
		return iris.size() - 1;
	}
	// The binding in scope, or no_iri. "" is the default namespace.
	size_t lookup(std::string_view prefix) const {
		const auto it = bindings.find(prefix);
		return it == bindings.end() || it->second.empty() ? no_iri
			: it->second.back();
	}
	void bind(frame& f, std::string_view prefix, size_t iri) {
		auto it = bindings.find(prefix);
		if (it == bindings.end())
			it = bindings.emplace(std::string(prefix),
				std::vector<size_t>{}).first;
		it->second.push_back(iri);
		f.bound.emplace_back(prefix);
	}
	size_t parent_base() const {
		return frames.empty() ? document_base : frames.back().base;
	}
	size_t parent_language() const {
		return frames.empty() ? no_iri : frames.back().language;
	}
	void close() {
		for (const std::string& p : frames.back().bound)
			bindings.find(p)->second.pop_back();
		frames.pop_back();
	}
};

inline bool has_adjacent_hyphens(std::string_view s) {
	return s.find("--") != std::string_view::npos;
}

inline std::string char_data_raw(tref p) {
	std::string raw = terminal_text(p);
	if (!raw.empty()) return raw;
	for (tref c : (parse_tree::traverser(p)
			|| static_cast<size_t>(xml_parser::nonterminal::char_data_char)
			|| static_cast<size_t>(xml_parser::nonterminal::reference))
			.values())
		raw += terminal_text(c);
	return raw;
}

inline diagnostics::result<std::string> char_data_text(tref p,
	const source_map& source, entity_table& table)
{
	const std::string raw = char_data_raw(p);
	if (const size_t at = raw.find("]]>"); at != std::string::npos) {
		const auto pa = source.pos(start_of(p)
			+ count_code_points(std::string_view(raw).substr(0, at)));
		return diagnostics::result<std::string>().with_error(
			code::parse_error,
			parser_strings::messages::xml_cdata_end_in_text,
			{ pa[0], pa[1], pa[2] });
	}
	return expand_xml_refs(raw, source, start_of(p), white_space::text,
		table);
}

inline diagnostics::result<std::string> att_value_text(tref p,
	const source_map& source, entity_table& table)
{
	std::string raw;
	if (auto dq = parse_tree::traverser(p)
			| static_cast<size_t>(xml_parser::nonterminal::att_value_dq);
			dq)
		raw = terminal_text(dq.value());
	else if (auto sq = parse_tree::traverser(p)
			| static_cast<size_t>(xml_parser::nonterminal::att_value_sq);
			sq)
		raw = terminal_text(sq.value());
	else
		raw = terminal_text(p);
	// The value starts after its opening quote.
	return expand_xml_refs(raw, source, start_of(p) + 1,
		white_space::attribute, table);
}

inline bool encoding_is_utf8(std::string_view enc) {
	if (enc.size() != 5) return false;
	auto same = [](char a, char b) {
		return std::tolower(static_cast<unsigned char>(a))
			== std::tolower(static_cast<unsigned char>(b));
	};
	return same(enc[0], 'u') && same(enc[1], 't') && same(enc[2], 'f')
		&& enc[3] == '-' && same(enc[4], '8');
}

inline tref map_content_item(tref p,
		const subtree_unordered_map<xml_parser::pnode, tref>& built)
{
	std::vector<tref> stack;
	stack.push_back(p);
	while (!stack.empty()) {
		const tref node = stack.back();
		stack.pop_back();
		const parse_tree& pt = parse_tree::get(node);
		if (pt.is_nt()) {
			const size_t id = pt.get_nt();
			if (id == static_cast<size_t>(xml_parser::element)
					|| id == static_cast<size_t>(xml_parser::cdsect)
					|| id == static_cast<size_t>(xml_parser::comment)
					|| id == static_cast<size_t>(xml_parser::pi)) {
				if (auto it = built.find(node); it != built.end())
					return it->second;
			}
		}
		std::vector<tref> ch;
		for (tref c : pt.children()) ch.push_back(c);
		for (auto it = ch.rbegin(); it != ch.rend(); ++it)
			stack.push_back(*it);
	}
	return nullptr;
}

inline void push_char_data_built(tref c,
		const subtree_unordered_map<xml_parser::pnode, tref>& built,
		const std::unordered_map<tref, trefs>& split, trefs& kids)
{
	if (auto s = split.find(c); s != split.end()) {
		for (tref n : s->second) kids.push_back(n);
		return;
	}
	if (auto it = built.find(c); it != built.end() && it->second)
		kids.push_back(it->second);
}

inline void push_char_data_opt(tref opt, trefs& kids,
		const subtree_unordered_map<xml_parser::pnode, tref>& built,
		const std::unordered_map<tref, trefs>& split)
{
	for (tref c : parse_tree::get(opt).children()) {
		if (!parse_tree::get(c).is(
				static_cast<size_t>(xml_parser::nonterminal::char_data)))
			continue;
		push_char_data_built(c, built, split, kids);
	}
}

inline void append_content_children(tref content, trefs& kids,
		const subtree_unordered_map<xml_parser::pnode, tref>& built,
		const std::unordered_map<tref, trefs>& split)
{
	for (tref c : parse_tree::get(content).children()) {
		const parse_tree& ct = parse_tree::get(c);
		if (ct.is(static_cast<size_t>(xml_parser::nonterminal::char_data_opt)))
			push_char_data_opt(c, kids, built, split);
		else if (ct.is(static_cast<size_t>(
				xml_parser::nonterminal::content_item)))
			if (tref v = map_content_item(c, built); v) kids.push_back(v);
	}
}

inline void append_prolog_parts(tref prolog,
		const subtree_unordered_map<xml_parser::pnode, tref>& built,
		trefs& parts, bool keep_comments)
{
	std::vector<tref> stack;
	stack.push_back(prolog);
	while (!stack.empty()) {
		const tref node = stack.back();
		stack.pop_back();
		const parse_tree& pt = parse_tree::get(node);
		if (pt.is_nt()) {
			const size_t id = pt.get_nt();
			if (id == static_cast<size_t>(xml_parser::xml_decl)
					|| id == static_cast<size_t>(xml_parser::doctype)) {
				if (auto it = built.find(node); it != built.end()
						&& it->second != nullptr)
					parts.push_back(it->second);
				continue;
			}
			if (keep_comments
					&& (id == static_cast<size_t>(xml_parser::comment)
						|| id == static_cast<size_t>(xml_parser::pi))) {
				if (auto it = built.find(node); it != built.end()
						&& it->second != nullptr)
					parts.push_back(it->second);
				continue;
			}
		}
		std::vector<tref> ch;
		for (tref c : pt.children()) ch.push_back(c);
		for (auto it = ch.rbegin(); it != ch.rend(); ++it)
			stack.push_back(*it);
	}
}

#include "xml_entity_markup.tmpl.h"

} // namespace detail

inline diagnostics::result<tref> tree::from_parse(const parse_tree& t,
	const detail::source_map& source, const read_options& o)
{
	using pnode = xml_parser::pnode;
	diagnostics::result<tref> R;
	subtree_unordered_map<pnode, tref> m;
	std::unordered_map<tref, trefs> split_char_data;
	detail::entity_table entities;
	entities.limit = o.max_entity_expansion;
	detail::name_scope scope;
	scope.base_limit = o.max_base_bytes;
	bool failed = false;
	detail::xml_read_ctx xctx{ R, entities, scope, source, o, &m,
		&split_char_data, SIZE_MAX, {}, {} };
	// The report of an expansion can hold warnings, so it joins R also on
	// success.
	auto expanded = [&](diagnostics::result<std::string>&& r)
		-> std::optional<std::string>
	{
		std::optional<std::string> v;
		if (r.has_value()) v = std::move(r.value());
		R.append(std::move(r).report());
		return v;
	};
	auto mapped = [&](tref p) -> tref {
		auto it = xctx.built->find(p);
		return it == xctx.built->end() ? nullptr : it->second;
	};
	auto err_pos = [&](code c, std::string_view msg, size_t at) {
		const auto pa = source.pos(at);
		R.error(c, msg, { pa[0], pa[1], pa[2] });
	};
	auto nt = [](xml_parser::nonterminal n) {
		return static_cast<size_t>(n);
	};
	auto transform_node = [&](tref p) {
		const parse_tree& pt = parse_tree::get(p);
		if (!pt.is_nt()) return true;
		tref x = nullptr;
		switch (pt.get_nt()) {
		case xml_parser::cdsect: {
			if (auto b = parse_tree::traverser(p) | nt(xml_parser::cdata_body); b)
				x = build_cdata(detail::terminal_text(b.value()));
			else x = build_cdata({});
			break;
		}
		case xml_parser::comment: {
			std::string body;
			if (auto b = parse_tree::traverser(p) | nt(xml_parser::comment_body);
					b)
				body = detail::terminal_text(b.value());
			if (detail::has_adjacent_hyphens(body)) {
				err_pos(code::parse_error,
					parser_strings::messages::xml_invalid_comment,
					detail::start_of(p));
				return false;
			}
			if (o.keep_comments) x = build_comment(body);
			break;
		}
		case xml_parser::pi: {
			std::string target;
			if (auto tg = parse_tree::traverser(p) | nt(xml_parser::pi_target);
					tg)
				target = detail::name_text(tg.value());
			if (target.find(':') != std::string::npos) {
				const auto tg = parse_tree::traverser(p) | nt(xml_parser::pi_target);
				err_pos(code::parse_error,
					parser_strings::messages::xml_name_not_qname,
					detail::start_of(tg ? tg.value() : p));
				return false;
			}
			if (detail::name_is_xml_pi_target(target)) {
				err_pos(code::parse_error,
					parser_strings::messages::xml_pi_target_xml,
					detail::start_of(p));
				return false;
			}
			if (o.keep_comments) {
				tref data = nullptr;
				if (auto d = parse_tree::traverser(p) | nt(xml_parser::pi_data);
						d)
					data = build_text(detail::terminal_text(d.value()));
				x = build_pi(target, data);
			}
			break;
		}
		case xml_parser::entity_decl: {
			const std::string en = detail::name_text(p);
			if (en.find(':') != std::string::npos) {
				const auto n = parse_tree::traverser(p)
					| nt(xml_parser::nonterminal::name);
				err_pos(code::parse_error,
					parser_strings::messages::xml_name_not_qname,
					detail::start_of(n ? n.value() : p));
				return false;
			}
			// Section 4.2: the first declaration of an entity is binding.
			if (entities.index.contains(en)) {
				const auto pa = source.pos(detail::start_of(p));
				R.report().warning(
					parser_strings::messages::xml_duplicate_entity,
					{ pa[0], pa[1], pa[2], { label::name, en } });
				break;
			}
			const auto def = parse_tree::traverser(p) | nt(xml_parser::entity_def);
			auto ev = def | nt(xml_parser::entity_value_dq);
			if (!ev) ev = def | nt(xml_parser::entity_value_sq);
			std::string value;
			size_t value_at = 0;
			if (ev) {
				value = detail::terminal_text(ev.value());
				value_at = detail::start_of(ev.value());
			}
			auto e = detail::make_entity(en, value, source, value_at);
			if (!e.has_value()) {
				R.append(std::move(e).report());
				return false;
			}
			detail::entity ent = std::move(e.value());
			const tref markup = ent.has_lt
				? detail::parse_entity_markup(ent.replacement) : nullptr;
			ent.markup_body = markup != nullptr;
			entities.index.emplace(en, entities.entities.size());
			entities.entities.push_back(std::move(ent));
			entities.markup_roots.push_back(markup);
			entities.active.push_back(false);
			entities.ref_at.push_back(SIZE_MAX);
			x = get(node(xml_parser::entity_decl, 0, en), build_text(value));
			break;
		}
		case xml_parser::doctype: {
			trefs decls;
			for (tref c : (parse_tree::traverser(p)
					| nt(xml_parser::int_subset)
					|| nt(xml_parser::int_subset_decl)
					|| nt(xml_parser::entity_decl)).values())
				if (tref d = mapped(c); d) decls.push_back(d);
			if (parse_tree::traverser(p) | nt(xml_parser::ext_id))
				entities.external_subset = true;
			x = get(node(xml_parser::doctype, 0, detail::name_text(p)), decls);
			break;
		}
		case xml_parser::xml_decl: {
			if (auto sd = parse_tree::traverser(p) | nt(xml_parser::sd)
					| nt(xml_parser::sd_value); sd)
				entities.standalone = detail::terminal_text(sd.value()) == "yes";
			if (auto en = parse_tree::traverser(p) | nt(xml_parser::encoding)
					| nt(xml_parser::enc_name); en
					&& !detail::encoding_is_utf8(
						detail::terminal_text(en.value()))) {
				err_pos(code::parse_error,
					parser_strings::messages::xml_encoding_not_utf8,
					detail::start_of(en.value()));
				return false;
			}
			std::string version;
			if (auto v = parse_tree::traverser(p) | nt(xml_parser::version_info)
					| nt(xml_parser::version_num); v)
				version = detail::terminal_text(v.value());
			x = get(node(xml_parser::xml_decl, 0, version));
			break;
		}
		case xml_parser::element: {
			if (scope.frames.empty()) return true;
			detail::name_scope::frame& f = scope.frames.back();
			trefs kids;
			kids.reserve(1 + f.attrs.size());
			kids.push_back(f.info);
			kids.insert(kids.end(), f.attrs.begin(), f.attrs.end());
			if (auto ct = parse_tree::traverser(p) | nt(xml_parser::content); ct)
				detail::append_content_children(ct.value(), kids,
					*xctx.built, *xctx.split);
			x = build_element(f.qname, kids);
			scope.close();
			break;
		}
		case xml_parser::start:
			if (auto d = parse_tree::traverser(p)
					| nt(xml_parser::document); d)
				if (tref v = mapped(d.value()); v != nullptr)
					x = v;
			break;
		case xml_parser::document: {
			trefs parts;
			if (auto pr = parse_tree::traverser(p) | nt(xml_parser::prolog); pr)
				detail::append_prolog_parts(pr.value(), m, parts,
					o.keep_comments);
			if (auto el = parse_tree::traverser(p) | nt(xml_parser::element); el) {
				if (tref v = mapped(el.value()); v) parts.push_back(v);
			}
			if (o.keep_comments)
				for (tref c : (parse_tree::traverser(p)
						|| nt(xml_parser::misc)).values()) {
					std::vector<tref> stack;
					stack.push_back(c);
					while (!stack.empty()) {
						const tref node = stack.back();
						stack.pop_back();
						const parse_tree& mc = parse_tree::get(node);
						if (mc.is(nt(xml_parser::comment))
								|| mc.is(nt(xml_parser::pi))) {
							if (tref v = mapped(node); v)
								parts.push_back(v);
							continue;
						}
						for (tref ch : mc.children()) stack.push_back(ch);
					}
				}
			x = build_document(parts);
			break;
		}
		default: return true;
		}
		if (x != nullptr) xctx.built->emplace(p, x);
		return true;
	};
	xctx.transform_node = transform_node;
	auto transform = [&](tref p) {
		const parse_tree& pt = parse_tree::get(p);
		if (!pt.is_nt() || !pt.is(nt(xml_parser::char_data)))
			return transform_node(p);
		auto nodes = detail::expand_content(p, xctx);
		R.append(std::move(nodes).report());
		if (!nodes.has_value()) return false;
		if (nodes->size() == 1) m.emplace(p, nodes->front());
		else split_char_data.emplace(p, std::move(*nodes));
		return true;
	};
	// An element with its attributes opens a scope before its content.
	auto open_element = [&](tref p) -> bool {
		// Elements from entity markup open scopes too, so this is the real
		// depth.
		if (o.max_depth != 0 && scope.frames.size() + 1 > o.max_depth) {
			const size_t at = xctx.ref_cp != SIZE_MAX ? xctx.ref_cp
				: detail::start_of(p);
			const auto pa = source.pos(at);
			R.error(code::out_of_range,
				parser_strings::messages::xml_too_deep,
				{ pa[0], pa[1], pa[2],
					{ label::depth, scope.frames.size() + 1 },
					{ label::limit, o.max_depth } });
			return false;
		}
		const auto et = parse_tree::traverser(p) | nt(xml_parser::empty_tag);
		const bool empty = et.has_value();
		const auto tg = empty ? et : parse_tree::traverser(p) | nt(xml_parser::tag);
		if (!tg) return true;
		const tref tag = tg.value();
		const auto name_node = parse_tree::traverser(tag)
			| nt(xml_parser::nonterminal::name);
		const std::string qname = detail::name_text(tag);
		const size_t name_at = detail::start_of(name_node ? name_node.value() : tag);
		if (!empty) {
			auto eg = parse_tree::traverser(p) | nt(xml_parser::end_tag);
			if (eg && qname != detail::name_text(eg.value())) {
				err_pos(code::parse_error,
					parser_strings::messages::xml_mismatched_tag,
					detail::start_of(eg.value()));
				return false;
			}
		}
		struct source_attr {
			std::string qname, value;
			size_t name_at, value_at;
		};
		std::vector<source_attr> attrs;
		std::unordered_set<std::string> seen;
		for (tref a : (parse_tree::traverser(tag)
				|| nt(xml_parser::attr)).values()) {
			std::string an = detail::name_text(a);
			const auto n = parse_tree::traverser(a)
				| nt(xml_parser::nonterminal::name);
			const size_t at = detail::start_of(n ? n.value() : a);
			if (!seen.insert(an).second) {
				err_pos(code::parse_error,
					parser_strings::messages::xml_duplicate_attribute, at);
				return false;
			}
			auto av = parse_tree::traverser(a) | nt(xml_parser::att_value);
			if (!av) continue;
			auto val = expanded(
				detail::att_value_text(av.value(), source, entities));
			if (!val) return false;
			attrs.push_back({ std::move(an), std::move(*val), at,
				detail::start_of(av.value()) + 1 });
		}
		auto name_error = [&](std::string_view msg, size_t at,
			std::string_view name, code c = code::parse_error)
		{
			const auto pa = source.pos(at);
			R.error(c, msg, { pa[0], pa[1], pa[2], { label::name, name } });
			return false;
		};
		detail::name_scope::frame f;
		f.qname = qname;
		for (const source_attr& a : attrs) {
			if (!detail::is_qname(a.qname)) return name_error(
				parser_strings::messages::xml_name_not_qname, a.name_at, a.qname);
			const bool is_default = a.qname == "xmlns";
			if (!is_default && detail::qname_prefix(a.qname) != "xmlns") continue;
			const std::string_view bound = is_default ? std::string_view{}
				: detail::qname_local(a.qname);
			// Section 3, "Reserved Prefixes and Namespace Names".
			if (bound == "xmlns" || (bound == "xml") != (a.value == detail::xml_namespace)
					|| a.value == detail::xmlns_namespace)
				return name_error(parser_strings::messages::xml_reserved_namespace,
					a.name_at, bound);
			if (!is_default && a.value.empty()) return name_error(
				parser_strings::messages::xml_empty_prefix_binding, a.name_at, bound);
			scope.bind(f, bound, a.value.empty() ? detail::no_iri
				: scope.intern(a.value));
		}
		if (!detail::is_qname(qname)) return name_error(
			parser_strings::messages::xml_name_not_qname, name_at, qname);
		const std::string_view pre = detail::qname_prefix(qname);
		size_t ns = detail::no_iri;
		if (pre == "xmlns") return name_error(
			parser_strings::messages::xml_reserved_namespace, name_at, pre);
		if (pre == "xml") ns = scope.intern(detail::xml_namespace);
		else {
			ns = scope.lookup(pre);
			if (!pre.empty() && ns == detail::no_iri) return name_error(
				parser_strings::messages::xml_unbound_prefix, name_at, pre,
				code::not_found);
		}
		// Section 6.3: one expanded name for each attribute of an element.
		std::unordered_set<std::string> expanded_names;
		for (const source_attr& a : attrs) {
			const std::string_view ap = detail::qname_prefix(a.qname);
			size_t ans = detail::no_iri;
			if (a.qname == "xmlns" || ap == "xmlns")
				ans = scope.intern(detail::xmlns_namespace);
			else if (ap == "xml") ans = scope.intern(detail::xml_namespace);
			else if (!ap.empty()) {
				ans = scope.lookup(ap);
				if (ans == detail::no_iri) return name_error(
					parser_strings::messages::xml_unbound_prefix, a.name_at, ap,
					code::not_found);
			}
			tref info = nullptr;
			if (ans != detail::no_iri) {
				std::string key = std::to_string(ans);
				key += ' ';
				key += detail::qname_local(a.qname);
				if (!expanded_names.insert(std::move(key)).second)
					return name_error(parser_strings::messages::
						xml_duplicate_expanded_attribute, a.name_at, a.qname);
				info = build_name_info(scope.iris[ans], std::nullopt);
			}
			f.attrs.push_back(build_attr(a.qname, build_text(a.value), info));
		}
		// XML Base section 4.2: the base of the parent, or xml:base resolved
		// against it.
		f.base = scope.parent_base();
		for (const source_attr& a : attrs) {
			if (a.qname != "xml:base") continue;
			const std::string v = iri::leiri_to_iri(a.value);
			// The report of the IRI library follows the error of the reader.
			auto invalid = [&](diagnostics::report* cause = nullptr) {
				const auto pa = source.pos(a.value_at);
				R.error(code::parse_error,
					parser_strings::messages::xml_invalid_base,
					{ pa[0], pa[1], pa[2], { label::value, a.value } });
				if (cause != nullptr) R.append(std::move(*cause));
				return false;
			};
			if (!iri::is_iri_reference(v)) return invalid();
			detail::name_scope::base_entry b;
			const auto* parent = f.base == detail::no_iri ? nullptr
				: &scope.bases[f.base];
			if (parent != nullptr && parent->components) {
				auto r = iri::resolve(*parent->components, v);
				if (!r.has_value()) return invalid(&r.report());
				b.text = std::move(r.value().text);
				b.components = std::move(r.value().components);
			} else if (iri::is_iri(v)) {
				auto c = iri::parse_base(v);
				if (!c.has_value()) return invalid(&c.report());
				// RFC 3986 section 5.2.2 removes the dot segments of an
				// absolute reference too, so it resolves against itself.
				auto r = iri::resolve(c.value(), v);
				if (!r.has_value()) return invalid(&r.report());
				b.text = std::move(r.value().text);
				b.components = std::move(r.value().components);
			} else {
				const auto pa = source.pos(a.value_at);
				R.report().warning(parser_strings::messages::xml_relative_base,
					{ pa[0], pa[1], pa[2], { label::value, a.value } });
				b.text = v;
			}
			scope.base_bytes += b.text.size();
			if (scope.base_limit != 0 && scope.base_bytes > scope.base_limit) {
				const auto pa = source.pos(a.value_at);
				R.error(code::out_of_range,
					parser_strings::messages::xml_base_too_long,
					{ pa[0], pa[1], pa[2], { label::limit, scope.base_limit } });
				return false;
			}
			scope.bases.push_back(std::move(b));
			f.base = scope.bases.size() - 1;
		}
		// XML 1.0 section 2.12: xml:lang applies to the content, and an
		// empty value means no language.
		f.language = scope.parent_language();
		for (const source_attr& a : attrs)
			if (a.qname == "xml:lang")
				f.language = a.value.empty() ? detail::no_iri
					: scope.intern(a.value);
		f.info = build_name_info(
			ns == detail::no_iri ? std::string_view{}
				: std::string_view(scope.iris[ns]),
			f.base == detail::no_iri ? std::optional<std::string_view>{}
				: std::optional<std::string_view>(scope.bases[f.base].text),
			f.language == detail::no_iri ? std::optional<std::string_view>{}
				: std::optional<std::string_view>(scope.iris[f.language]));
		scope.frames.push_back(std::move(f));
		return true;
	};
	xctx.open_element = open_element;
	if (!o.base_iri.empty()) {
		auto c = iri::parse_base(o.base_iri);
		if (!c.has_value()) {
			const auto pa = source.pos(0);
			R.error(code::parse_error,
				parser_strings::messages::xml_invalid_base,
				{ pa[0], pa[1], pa[2], { label::value, o.base_iri } });
			R.append(std::move(c).report());
			return R;
		}
		scope.bases.push_back({ o.base_iri, std::move(c.value()) });
		scope.document_base = 0;
	}
	auto enter = [&](tref p) {
		if (failed) return false;
		const parse_tree& pt = parse_tree::get(p);
		if (pt.is_nt() && pt.is(nt(xml_parser::element)) && !open_element(p))
			failed = true;
		return !failed;
	};
	auto all = [](tref) { return true; };
	auto up = [&](tref p) {
		if (!failed && !transform(p)) failed = true;
	};
	pre_order<pnode>(t.get()).search(enter, all, up);
	if (R.has_error()) return R;
	tref root = mapped(t.get());
	if (root == nullptr) {
		const auto pa = source.pos(0);
		return R.with_error(code::parse_error,
			parser_strings::messages::xml_no_document, { pa[0], pa[1], pa[2] });
	}
	return std::move(R).with_value(root);
}

} // namespace idni::format::xml

#endif // __IDNI__PARSER__FORMAT__XML_TREE_FROM_PARSER_TMPL_H__
