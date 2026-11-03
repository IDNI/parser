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

// @p base is the code point offset of the first character of @p raw.
inline diagnostics::result<std::string> expand_xml_refs(
	std::string_view raw, const source_map& source, size_t base,
	white_space ws)
{
	diagnostics::result<std::string> R;
	std::string out;
	out.reserve(raw.size());
	for (size_t i = 0; i < raw.size();) {
		if (raw[i] != '&') { append_normalized(out, raw[i++], ws); continue; }
		const size_t semi = raw.find(';', i + 1);
		if (semi == std::string_view::npos) {
			out += raw[i++];
			continue;
		}
		const std::string_view ent = raw.substr(i + 1, semi - i - 1);
		if (ent == "lt") out += '<';
		else if (ent == "gt") out += '>';
		else if (ent == "amp") out += '&';
		else if (ent == "apos") out += '\'';
		else if (ent == "quot") out += '"';
		else if (!ent.empty() && ent[0] == '#') {
			const auto cp = char_ref_value(ent.substr(1));
			if (!cp) {
				const auto pa = source.pos(
					base + count_code_points(raw.substr(0, i)));
				return R.with_error(code::parse_error,
					parser_strings::messages::xml_invalid_char_ref,
					{ pa[0], pa[1], pa[2] });
			}
			out += to_std_string(std::u32string(1,
				static_cast<char32_t>(*cp)));
		} else {
			out += '&';
			out.append(ent);
			out += ';';
		}
		i = semi + 1;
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
	const source_map& source)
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
	return expand_xml_refs(raw, source, start_of(p), white_space::text);
}

inline diagnostics::result<std::string> att_value_text(tref p,
	const source_map& source)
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
		white_space::attribute);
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
	std::unordered_set<std::string> entity_names;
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
			auto tx = detail::char_data_text(p, source);
			if (!tx.has_value()) {
				R.append(std::move(tx).report());
				return false;
			}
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
			if (!entity_names.insert(en).second) {
				err_pos(code::parse_error,
					parser_strings::messages::xml_duplicate_entity,
					detail::start_of(p));
				return false;
			}
			const auto def = parse_tree::traverser(p) | nt(xml_parser::entity_def);
			std::string value;
			if (auto ev = def | nt(xml_parser::entity_value_dq); ev)
				value = detail::terminal_text(ev.value());
			else if (auto ev = def | nt(xml_parser::entity_value_sq); ev)
				value = detail::terminal_text(ev.value());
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
			x = get(node(xml_parser::doctype, 0, detail::name_text(p)), decls);
			break;
		}
		case xml_parser::xml_decl: {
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
				auto val = detail::att_value_text(av.value(), source);
				if (!val.has_value()) {
					R.append(std::move(val).report());
					return false;
				}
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
