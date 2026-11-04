// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__XML_TREE_TMPL_H__
#define __IDNI__PARSER__FORMAT__XML_TREE_TMPL_H__

#include <cstddef>

#include "xml.h"

namespace idni::format::xml {

inline node::node(type nt, uint64_t data, std::string str)
	: nt(nt), data(data), str(std::move(str)), hash(hashit()) {}

inline const std::string& node::name(size_t nt) {
	return xml_parser_data::nts().get(nt);
}

inline const std::string& node::name() const { return name(nt); }

inline size_t node::get_nt() const { return static_cast<size_t>(nt); }

inline uint64_t node::hashit() const {
	std::uint64_t seed = 0;
	hash_combine(seed, static_cast<size_t>(nt), data, str);
	return seed;
}

inline std::weak_ordering node::operator<=>(const node& that) const {
	if (auto c = hash <=> that.hash; c != 0) return c;
	if (auto c = nt <=> that.nt; c != 0) return c;
	if (auto c = data <=> that.data; c != 0) return c;
	return str.compare(that.str) <=> 0;
}

inline bool node::operator==(const node& that) const {
	return hash == that.hash && nt == that.nt && data == that.data
		&& str == that.str;
}

inline tref tree::get() const { return base_t::get(); }

inline const tree& tree::get(const tref id) {
	return static_cast<const tree&>(base_t::get(id));
}

inline const tree& tree::get(const htref& h) {
	return static_cast<const tree&>(base_t::get(h));
}

inline htref tree::geth(tref id) { return base_t::geth(id); }

inline tref tree::get(const node& v) { return base_t::get(v); }

inline tref tree::get(const node& v, tref ch) { return base_t::get(v, ch); }

inline tref tree::get(const node& v, const trefs& ch, tref r) {
	return base_t::get(v, ch, r);
}

inline tref tree::get(type nt, const trefs& ch, tref r) {
	return get(node(nt), ch, r);
}

inline tref_range<node> tree::children() const { return base_t::children(); }

inline const tree& tree::child_tree(size_t n) const {
	return get(base_t::child(n));
}

inline bool tree::is(size_t nt) const { return value.get_nt() == nt; }

inline tree::type tree::get_type() const {
	return static_cast<type>(value.nt);
}

inline std::ostream& tree::print_tree(std::ostream& os, size_t s) const {
	return base_t::print(os, s);
}

inline bool is(tref n, size_t nt) {
	return n != nullptr && tree::get(n).is(nt);
}

namespace detail {

inline constexpr uint64_t name_info_has_base = 1;
inline constexpr uint64_t name_info_has_language = 2;

inline tref name_info(tref n) {
	const tree& t = tree::get(n);
	tref c = t.left_child();
	if (t.is(xml_parser::attr) && c != nullptr) c = tree::get(c).right_sibling();
	return is(c, xml_parser::nonterminal::name) ? c : nullptr;
}

} // namespace detail

inline std::string_view prefix(tref n) {
	const std::string& q = tree::get(n).get_string();
	const size_t c = q.find(':');
	return c == std::string::npos ? std::string_view{}
		: std::string_view(q).substr(0, c);
}

inline std::string_view local_name(tref n) {
	const std::string& q = tree::get(n).get_string();
	const size_t c = q.find(':');
	return c == std::string::npos ? std::string_view(q)
		: std::string_view(q).substr(c + 1);
}

inline std::string_view namespace_iri(tref n) {
	const tref i = detail::name_info(n);
	return i == nullptr ? std::string_view{}
		: std::string_view(tree::get(i).get_string());
}

inline std::optional<std::string_view> base_iri(tref element) {
	const tref i = detail::name_info(element);
	if (i == nullptr
			|| !(tree::get(i).value.data & detail::name_info_has_base))
		return std::nullopt;
	return std::string_view(
		tree::get(tree::get(i).left_child()).get_string());
}

inline std::optional<std::string_view> language(tref element) {
	const tref i = detail::name_info(element);
	if (i == nullptr) return std::nullopt;
	const tree& t = tree::get(i);
	if (!(t.value.data & detail::name_info_has_language)) return std::nullopt;
	tref c = t.left_child();
	if (t.value.data & detail::name_info_has_base) c = tree::get(c).right_sibling();
	return std::string_view(tree::get(c).get_string());
}

template <typename F> void for_each_attribute(tref element, F&& f) {
	for (tref c : tree::get(element).children())
		if (is(c, xml_parser::attr)) f(c);
}

template <typename F> void for_each_content(tref element, F&& f) {
	for (tref c : tree::get(element).children())
		if (!is(c, xml_parser::attr) && !is(c, xml_parser::nonterminal::name))
			f(c);
}

inline std::ostream& operator<<(std::ostream& os, const node& n) {
	return os << n.name() << (n.str.empty() ? "" : " \"" + n.str + "\"");
}

} // namespace idni::format::xml

#endif // __IDNI__PARSER__FORMAT__XML_TREE_TMPL_H__
