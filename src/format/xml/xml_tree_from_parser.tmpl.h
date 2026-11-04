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
	// Bytes of replacement text that the references include, for the whole
	// document. An entity with an empty replacement text adds nothing, but
	// the text that names it counts, so the work stays bounded.
	size_t included = 0;
	size_t limit = 0;
	bool external_subset = false;
	bool standalone = false;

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
		if (table.active[e]) return fail(code::parse_error,
			parser_strings::messages::xml_entity_cycle, ent);
		if (en.has_lt) return fail(code::parse_error,
			ws == white_space::attribute
				? parser_strings::messages::xml_lt_in_attribute_entity
				: parser_strings::messages::xml_entity_markup, ent);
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
		table.active[e] = true;
		stack.push_back({ en.replacement, 0, e });
	}
	return std::move(R).with_value(std::move(out));
}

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

inline void push_char_data_opt(tref opt, trefs& kids,
		const subtree_unordered_map<xml_parser::pnode, tref>& built)
{
	for (tref c : parse_tree::get(opt).children()) {
		if (!parse_tree::get(c).is(
				static_cast<size_t>(xml_parser::nonterminal::char_data)))
			continue;
		if (auto it = built.find(c); it != built.end() && it->second)
			kids.push_back(it->second);
	}
}

inline void append_content_children(tref content, trefs& kids,
		const subtree_unordered_map<xml_parser::pnode, tref>& built)
{
	for (tref c : parse_tree::get(content).children()) {
		const parse_tree& ct = parse_tree::get(c);
		if (ct.is(static_cast<size_t>(xml_parser::nonterminal::char_data_opt)))
			push_char_data_opt(c, kids, built);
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

} // namespace detail

inline diagnostics::result<tref> tree::from_parse(const parse_tree& t,
	const detail::source_map& source, const read_options& o)
{
	using pnode = xml_parser::pnode;
	diagnostics::result<tref> R;
	subtree_unordered_map<pnode, tref> m;
	std::unordered_map<tref, size_t> depth;
	detail::entity_table entities;
	entities.limit = o.max_entity_expansion;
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
		auto it = m.find(p);
		return it == m.end() ? nullptr : it->second;
	};
	auto nest = [&](tref parse_node, tref x, const trefs& ch) {
		if (o.max_depth == 0) return true;
		size_t d = 0;
		for (tref c : ch)
			if (get(c).is(xml_parser::element)) {
				if (auto it = depth.find(c); it != depth.end())
					d = std::max(d, it->second);
			}
		if (++d > o.max_depth) {
			const auto pa = source.pos(detail::start_of(parse_node));
			R.error(code::out_of_range,
				parser_strings::messages::xml_too_deep,
				{ pa[0], pa[1], pa[2], { label::depth, d },
					{ label::limit, o.max_depth } });
			return false;
		}
		depth.emplace(x, d);
		return true;
	};
	auto err_pos = [&](code c, std::string_view msg, size_t at) {
		const auto pa = source.pos(at);
		R.error(c, msg, { pa[0], pa[1], pa[2] });
	};
	auto nt = [](xml_parser::nonterminal n) {
		return static_cast<size_t>(n);
	};
	auto transform = [&](tref p) {
		const parse_tree& pt = parse_tree::get(p);
		if (!pt.is_nt()) return true;
		tref x = nullptr;
		switch (pt.get_nt()) {
		case xml_parser::char_data: {
			const auto tx = expanded(
				detail::char_data_text(p, source, entities));
			if (!tx) return false;
			x = build_text(*tx);
			break;
		}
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
			entities.index.emplace(en, entities.entities.size());
			entities.entities.push_back(std::move(e.value()));
			entities.active.push_back(false);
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
		case xml_parser::empty_tag:
		case xml_parser::element: {
			tref tag = nullptr;
			bool empty = false;
			if (pt.is(xml_parser::empty_tag)) {
				tag = p;
				empty = true;
			} else if (auto et = parse_tree::traverser(p)
					| nt(xml_parser::empty_tag); et) {
				tag = et.value();
				empty = true;
			} else if (auto tg = parse_tree::traverser(p)
					| nt(xml_parser::tag); tg) {
				tag = tg.value();
			} else
				return true;
			if (!empty) {
				auto eg = parse_tree::traverser(p) | nt(xml_parser::end_tag);
				if (!eg) return true;
				tref end = eg.value();
				if (detail::name_text(tag) != detail::name_text(end)) {
					err_pos(code::parse_error,
						parser_strings::messages::xml_mismatched_tag,
						detail::start_of(end));
					return false;
				}
			}
			trefs kids;
			std::unordered_set<std::string> seen;
			for (tref a : (parse_tree::traverser(tag)
					|| nt(xml_parser::attr)).values()) {
				const std::string an = detail::name_text(a);
				if (!seen.insert(an).second) {
					const auto n = parse_tree::traverser(a)
						| nt(xml_parser::nonterminal::name);
					err_pos(code::parse_error,
						parser_strings::messages::xml_duplicate_attribute,
						detail::start_of(n ? n.value() : a));
					return false;
				}
				auto av = parse_tree::traverser(a) | nt(xml_parser::att_value);
				if (!av) continue;
				const auto val = expanded(
					detail::att_value_text(av.value(), source, entities));
				if (!val) return false;
				kids.push_back(build_attr(an, build_text(*val)));
			}
			if (!empty) {
				if (auto ct = parse_tree::traverser(p)
						| nt(xml_parser::content); ct)
					detail::append_content_children(ct.value(), kids, m);
			}
			x = build_element(detail::name_text(tag), kids);
			if (!nest(p, x, kids)) return false;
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
		if (x != nullptr) m.emplace(p, x);
		return true;
	};
	post_order<pnode>(t.get()).search_unique(transform);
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
