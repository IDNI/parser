// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__XML_C14N_TMPL_H__
#define __IDNI__PARSER__FORMAT__XML_C14N_TMPL_H__

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include "xml.h"

namespace idni::format::xml {
namespace detail {
namespace c14n {

inline constexpr std::string_view xml_ns =
	"http://www.w3.org/XML/1998/namespace";
inline constexpr std::string_view xmlns_ns =
	"http://www.w3.org/2000/xmlns/";

using prefix_map = std::map<std::string, std::string, std::less<>>;

inline std::string_view attr_text(tref a) {
	tref v = tree::get(a).left_child();
	return v == nullptr ? std::string_view{}
		: std::string_view(tree::get(v).get_string());
}

inline bool is_xmlns_attr(tref a) {
	const std::string& q = tree::get(a).get_string();
	if (q == "xmlns") return true;
	return prefix(a) == "xmlns";
}

inline std::string xmlns_binding_prefix(tref a) {
	const std::string& q = tree::get(a).get_string();
	return q == "xmlns" ? std::string{} : std::string(local_name(a));
}

inline bool inclusive_prefix(const c14n_options& o, std::string_view p) {
	for (const std::string& x : o.inclusive_prefixes)
		if (x == p) return true;
	return false;
}

inline bool inclusive_default(const c14n_options& o) {
	return inclusive_prefix(o, "#default");
}

inline void escape_text(std::string& out, std::string_view s) {
	for (unsigned char c : s) {
		switch (c) {
		case '&': out += "&amp;"; break;
		case '<': out += "&lt;"; break;
		case '>': out += "&gt;"; break;
		case '\r': out += "&#xD;"; break;
		default: out += static_cast<char>(c);
		}
	}
}

inline void escape_attr(std::string& out, std::string_view s) {
	for (unsigned char c : s) {
		switch (c) {
		case 0x09: out += "&#x9;"; break;
		case 0x0a: out += "&#xA;"; break;
		case 0x0d: out += "&#xD;"; break;
		case '&': out += "&amp;"; break;
		case '<': out += "&lt;"; break;
		case '"': out += "&quot;"; break;
		default: out += static_cast<char>(c);
		}
	}
}

inline std::string sort_key_ns(std::string_view uri) {
	return std::string(uri);
}

inline std::string sort_key_attr(tref a) {
	std::string k = std::string(namespace_iri(a));
	k += '\0';
	k += std::string(local_name(a));
	return k;
}

struct ns_decl {
	std::string prefix;
	std::string uri;
};

inline void collect_utilized_prefixes(tref el, std::set<std::string>& used) {
	used.insert(std::string(prefix(el)));
	for_each_attribute(el, [&](tref a) {
		if (is_xmlns_attr(a)) return;
		const std::string_view p = prefix(a);
		if (!p.empty()) used.insert(std::string(p));
	});
}

inline void collect_element_ns_decls(tref el, prefix_map& on_el) {
	for_each_attribute(el, [&](tref a) {
		if (!is_xmlns_attr(a)) return;
		on_el[xmlns_binding_prefix(a)] = std::string(attr_text(a));
	});
}

inline std::string binding_uri(tref el, std::string_view pre,
	const prefix_map& on_el, const prefix_map& scope)
{
	if (auto it = on_el.find(pre); it != on_el.end()) return it->second;
	if (auto it = scope.find(std::string(pre)); it != scope.end())
		return it->second;
	if (prefix(el) == pre) return std::string(namespace_iri(el));
	std::string uri;
	for_each_attribute(el, [&](tref a) {
		if (is_xmlns_attr(a) || prefix(a) != pre) return;
		uri = std::string(namespace_iri(a));
	});
	return uri;
}

inline bool binding_in_scope(std::string_view pre, std::string_view uri,
	const prefix_map& on_el, const prefix_map& scope)
{
	if (!uri.empty()) return true;
	if (on_el.contains(std::string(pre))) return true;
	const auto it = scope.find(std::string(pre));
	return it != scope.end() && !it->second.empty();
}

inline bool have_decl(const std::vector<ns_decl>& decls, std::string_view pre) {
	for (const ns_decl& d : decls)
		if (d.prefix == pre) return true;
	return false;
}

inline bool rendered_default(const prefix_map& rendered) {
	const auto it = rendered.find("");
	return it != rendered.end() && !it->second.empty();
}

inline std::vector<ns_decl> exclusive_ns_decls(tref el,
	const prefix_map& scope, const prefix_map& rendered,
	const c14n_options& o)
{
	std::set<std::string> utilized;
	collect_utilized_prefixes(el, utilized);
	prefix_map on_el;
	collect_element_ns_decls(el, on_el);
	std::vector<ns_decl> decls;
	auto try_add = [&](std::string_view pre) {
		if (pre == "xml") return;
		const bool vis = utilized.contains(std::string(pre))
			|| inclusive_prefix(o, pre)
			|| (pre.empty() && inclusive_default(o));
		if (!vis) return;
		const std::string uri = binding_uri(el, pre, on_el, scope);
		if (!binding_in_scope(pre, uri, on_el, scope)) return;
		if (pre.empty() && uri.empty() && !rendered_default(rendered))
			return;
		const auto was = rendered.find(pre);
		if (was != rendered.end() && was->second == uri) return;
		if (have_decl(decls, pre)) return;
		decls.push_back({ std::string(pre), uri });
	};
	for (const std::string& pre : utilized) try_add(pre);
	for (const std::string& ip : o.inclusive_prefixes) {
		const std::string_view pre = ip == "#default"
			? std::string_view{} : std::string_view(ip);
		try_add(pre);
	}
	if (prefix(el).empty() && namespace_iri(el).empty()
			&& rendered_default(rendered) && !have_decl(decls, ""))
		decls.push_back({ std::string{}, std::string{} });
	std::sort(decls.begin(), decls.end(),
		[](const ns_decl& a, const ns_decl& b) { return a.prefix < b.prefix; });
	return decls;
}

inline void write_start_tag(std::string& out, tref el,
	prefix_map& scope, prefix_map& rendered, const c14n_options& o)
{
	prefix_map on_el;
	collect_element_ns_decls(el, on_el);
	for (const auto& [pre, uri] : on_el) scope[pre] = uri;
	std::vector<ns_decl> ns = exclusive_ns_decls(el, scope, rendered, o);
	out += '<';
	out += tree::get(el).get_string();
	for (const ns_decl& d : ns) {
		if (d.prefix.empty()) {
			out += " xmlns=\"";
			escape_attr(out, d.uri);
			out += '"';
		} else {
			out += " xmlns:";
			out += d.prefix;
			out += "=\"";
			escape_attr(out, d.uri);
			out += '"';
		}
		rendered[d.prefix] = d.uri;
	}
	std::vector<tref> attrs;
	for_each_attribute(el, [&](tref a) {
		if (!is_xmlns_attr(a)) attrs.push_back(a);
	});
	std::sort(attrs.begin(), attrs.end(),
		[](tref a, tref b) { return sort_key_attr(a) < sort_key_attr(b); });
	for (tref a : attrs) {
		out += ' ';
		out += tree::get(a).get_string();
		out += "=\"";
		escape_attr(out, attr_text(a));
		out += '"';
	}
	out += '>';
}

enum class walk_step { open, close };

struct walk_item {
	tref node;
	walk_step step;
	prefix_map scope_restore;
	prefix_map rendered_restore;
};

inline void append_content_nodes(tref el, std::vector<tref>& out) {
	for_each_content(el, [&](tref c) { out.push_back(c); });
}

inline bool seed_scope_from_context(tref ctx, tref el, prefix_map& scope)
{
	if (ctx == nullptr || ctx == el) return true;
	struct item {
		tref node;
		walk_step step;
		prefix_map snap;
	};
	std::vector<item> stack{ { ctx, walk_step::open, {} } };
	while (!stack.empty()) {
		item w = stack.back();
		stack.pop_back();
		if (!is(w.node, xml_parser::element)) continue;
		if (w.step == walk_step::close) {
			scope = std::move(w.snap);
			continue;
		}
		if (w.node == el) return true;
		item close_item{ w.node, walk_step::close, scope };
		prefix_map on_el;
		collect_element_ns_decls(w.node, on_el);
		for (const auto& [pre, uri] : on_el) scope[pre] = uri;
		stack.push_back(std::move(close_item));
		std::vector<tref> ch;
		append_content_nodes(w.node, ch);
		for (auto it = ch.rbegin(); it != ch.rend(); ++it) {
			if (!is(*it, xml_parser::element)) continue;
			stack.push_back({ *it, walk_step::open, {} });
		}
	}
	return false;
}

inline void write_node(std::string& out, tref n, const c14n_options& o) {
	const tree& t = tree::get(n);
	if (t.is(xml_parser::char_data) || t.is(xml_parser::cdsect))
		escape_text(out, t.get_string());
	else if (t.is(xml_parser::comment) && o.with_comments) {
		out += "<!--";
		out += t.get_string();
		out += "-->";
	} else if (t.is(xml_parser::pi)) {
		out += "<?";
		out += t.get_string();
		if (tref d = t.left_child(); d != nullptr) {
			out += ' ';
			out += tree::get(d).get_string();
		}
		out += "?>";
	}
}

inline void canonical_subtree(std::string& out, tref root,
	const c14n_options& o, prefix_map& scope, prefix_map& rendered)
{
	// An explicit stack avoids recursion depth limits on deep XML.
	std::vector<walk_item> stack;
	auto push_children = [&](tref el) {
		std::vector<tref> ch;
		append_content_nodes(el, ch);
		for (auto it = ch.rbegin(); it != ch.rend(); ++it)
			stack.push_back({ *it, walk_step::open, {}, {} });
	};
	stack.push_back({ root, walk_step::open, {}, {} });
	while (!stack.empty()) {
		walk_item w = stack.back();
		stack.pop_back();
		if (!is(w.node, xml_parser::element)) {
			write_node(out, w.node, o);
			continue;
		}
		if (w.step == walk_step::close) {
			scope = std::move(w.scope_restore);
			rendered = std::move(w.rendered_restore);
			out += '<';
			out += '/';
			out += tree::get(w.node).get_string();
			out += '>';
			continue;
		}
		walk_item close_item{ w.node, walk_step::close, scope, rendered };
		write_start_tag(out, w.node, scope, rendered, o);
		stack.push_back(std::move(close_item));
		push_children(w.node);
	}
}

} // namespace c14n
} // namespace detail

inline std::string exclusive_canonical(tref element,
	const c14n_options& o)
{
	std::string out;
	detail::c14n::prefix_map scope;
	detail::c14n::prefix_map rendered;
	if (o.namespace_context != nullptr
			&& !detail::c14n::seed_scope_from_context(
				o.namespace_context, element, scope))
		return out;
	if (o.whole_element)
		detail::c14n::canonical_subtree(out, element, o, scope, rendered);
	else {
		// The omitted element still binds prefixes for its children.
		detail::c14n::prefix_map on_el;
		detail::c14n::collect_element_ns_decls(element, on_el);
		for (const auto& [pre, uri] : on_el) scope[pre] = uri;
		std::vector<tref> ch;
		detail::c14n::append_content_nodes(element, ch);
		for (tref c : ch) {
			if (is(c, xml_parser::element))
				detail::c14n::canonical_subtree(out, c, o, scope, rendered);
			else
				detail::c14n::write_node(out, c, o);
		}
	}
	return out;
}

} // namespace idni::format::xml

#endif // __IDNI__PARSER__FORMAT__XML_C14N_TMPL_H__
