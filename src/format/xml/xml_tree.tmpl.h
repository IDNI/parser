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

inline std::ostream& operator<<(std::ostream& os, const node& n) {
	return os << n.name() << (n.str.empty() ? "" : " \"" + n.str + "\"");
}

} // namespace idni::format::xml

#endif // __IDNI__PARSER__FORMAT__XML_TREE_TMPL_H__
