// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__IRI_H__
#define __IDNI__PARSER__FORMAT__IRI_H__

#include <cstdint>
#include <cassert>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "../../utility/bidi_class.h"
#include "../../utility/characters.h"
#include "../../utility/diagnostics.h"
#include "../../utility/tree.h"
#include "../../utility/utf8_offsets.h"
#include "../../parser_strings.h"
#include "iri_parser.generated.h"

namespace idni::format::iri {

/// True when the whole of @p text is the rule iri of RFC 3987: an IRI with a
/// scheme. The bidi rules are no part of this check, see bidi_ok. It uses the
/// shared IRI parser, so only one thread may call it at a time.
bool is_iri(std::string_view text);

/// True when the whole of @p text is the rule iri_reference of RFC 3987: an
/// IRI or a relative reference. The same thread rule applies as for is_iri.
bool is_iri_reference(std::string_view text);

/// Converts an LEIRI to an IRI reference, as XML Base section 3.1 asks. Each
/// character that RFC 3987 section 2.2 does not allow outside a query, such as
/// a space, becomes percent triplets of its UTF-8 bytes. A '%' stays as it is.
std::string leiri_to_iri(std::string_view text);

/// True when @p text is an IRI and each byte of it is ASCII, so the text is
/// a URI of RFC 3986. A percent triplet is syntax, so its octets need not
/// form UTF-8. The same thread rule applies as for is_iri.
bool is_uri(std::string_view text);

/// Checks the bidi rules of RFC 3987 section 4.2 on each component of @p text
/// one by one, and gives one error for each failed rule (docs/iri.md). The
/// same thread rule applies as for is_iri.
diagnostics::result<void> bidi_ok(std::string_view text);

/// Kind of the host when host is present.
enum class host_kind { ip_literal, ipv4, reg_name };

/// Views into the @p text passed to parse_uri; the caller keeps that text
/// alive. An absent optional part and an empty view are different.
struct uri_parts {
	std::string_view scheme;
	std::optional<std::string_view> authority; // absent without "//"
	std::optional<std::string_view> userinfo;  // absent without '@'
	std::optional<std::string_view> host;       // present with authority, can be empty
	std::optional<host_kind> kind;              // present with a host
	std::optional<std::string_view> port;       // absent without ':', empty for "host:"
	std::string_view path;                      // can be empty
	std::optional<std::string_view> query;      // absent without '?'
	std::optional<std::string_view> fragment;   // absent without '#'
};

/// Reads the parts of @p text when it is a URI of RFC 3986. Each view points
/// into @p text; the caller keeps @p text alive. The same thread rule applies
/// as for is_iri.
diagnostics::result<uri_parts> parse_uri(std::string_view text);

/// Reads the port of @p parts as a number from 0 to 65535. It gives no value
/// when the port is absent. An empty port or a value above 65535 is an error
/// with the port text in label::value. Leading zeros are allowed.
diagnostics::result<std::optional<std::uint16_t>> uri_port(
	const uri_parts& parts);

/// Removes complete "." and ".." path segments by RFC 3986 section 5.2.4.
std::string remove_dot_segments(std::string_view path);

/// Resolves @p reference against @p base by RFC 3986 section 5.2. @p base must
/// be an IRI with a scheme, and @p reference an IRI reference. The same thread
/// rule applies as for is_iri.
diagnostics::result<std::string> resolve(std::string_view base,
	std::string_view reference);

/// The components of a base IRI that a resolution by RFC 3986 section 5.2.2
/// reads. A base fragment has no effect, so it is not here.
struct base_components {
	std::string scheme;
	std::optional<std::string> authority;
	std::string path;
	std::optional<std::string> query;
};

/// The result of a resolution as text, and as the components for the next
/// resolution against it, so a chain of bases parses each base once.
struct resolution {
	std::string text;
	base_components components;
};

/// Reads the components of @p base, an IRI with a scheme. The same thread
/// rule applies as for is_iri.
diagnostics::result<base_components> parse_base(std::string_view base);

/// Resolves @p reference against the components of a base, as resolve()
/// does. Only @p reference is parsed.
diagnostics::result<resolution> resolve(const base_components& base,
	std::string_view reference);

/// The bound of the resolve cache of a base_chain: the count of entries and
/// the length of a reference that the cache keeps.
struct base_chain_cache_bound {
	std::size_t entries = 4096;
	std::size_t reference_length = 256;
};

/// The base IRI of a reader, as a chain of bases by RFC 3986 section 5.2.
/// The resolve cache is on by default and resolve() writes it, so use one
/// thread per object. The thread rule of is_iri also applies.
class base_chain {
public:
	using cache_bound = base_chain_cache_bound;

	base_chain() = default;
	// A copy starts with an empty cache, so a scope that copies the chain of
	// its parent and calls set() copies no entries.
	base_chain(const base_chain& other);
	base_chain& operator=(const base_chain& other);
	base_chain(base_chain&&) = default;
	base_chain& operator=(base_chain&&) = default;

	/// With no base, @p iri must be an IRI with a scheme. With a base, @p iri
	/// resolves against the current base, and the result is the new base.
	diagnostics::result<void> set(std::string_view iri);
	/// With no base, it gives @p ref when @p ref is an IRI reference. With a
	/// base, it gives @p ref resolved against the base.
	diagnostics::result<std::string> resolve(std::string_view ref) const;
	/// The text of the current base, empty with no base.
	const std::string& text() const;
	bool empty() const;

	void enable_cache(cache_bound bound = {});
	void disable_cache();
	bool cache_enabled() const;
	std::size_t cache_size() const;

private:
	struct text_hash {
		using is_transparent = void;
		std::size_t operator()(std::string_view s) const {
			return std::hash<std::string_view>{}(s);
		}
	};
	using cache_map = std::unordered_map<std::string, std::string,
		text_hash, std::equal_to<>>;

	diagnostics::result<std::string> resolve_uncached(
		std::string_view ref) const;

	std::string text_;
	std::optional<base_components> components_;
	// On by default: a read of RDF/XML repeats its references. The const
	// resolve() writes the cache, so use one thread per object.
	std::optional<cache_bound> bound_ = cache_bound{};
	mutable cache_map cache_;
};

namespace detail {

// RFC 3987 section 4.1: an IRI holds no literal bidi format character.
inline bool has_bidi_format(std::string_view text) {
	for (size_t i = 0; i + 2 < text.size(); ++i) {
		if (static_cast<unsigned char>(text[i]) != 0xE2
			|| static_cast<unsigned char>(text[i + 1]) != 0x80) continue;
		const auto c = static_cast<unsigned char>(text[i + 2]);
		if (c == 0x8E || c == 0x8F || (c >= 0xAA && c <= 0xAE)) return true;
	}
	return false;
}

inline constexpr std::string_view not_iri = "not an IRI";
inline constexpr std::string_view bidi_mixed =
	"a component mixes right-to-left and left-to-right characters";
inline constexpr std::string_view bidi_start =
	"a right-to-left component does not start with a right-to-left character";
inline constexpr std::string_view bidi_end =
	"a right-to-left component does not end with a right-to-left character";
inline constexpr std::string_view port_empty = "a port is empty";
inline constexpr std::string_view port_non_digit =
	"a port is not decimal digits";
inline constexpr std::string_view port_too_big = "a port is above 65535";

// One component of RFC 3987 section 4.2, with the name of its rule.
struct bidi_component {
	std::string_view name;
	std::u32string text;
};

// The parse of the whole @p text from the rule iri. @p visit gets the parse
// tree while the result lives. The walkers skip the helper nodes, so the tree
// needs no shaping, which costs about a third of a parse.
template <typename F>
bool parse_iri(std::string_view text, F&& visit) {
	if (has_bidi_format(text)) return false;
	auto& p = iri_parser::instance();
	iri_parser::parse_options po;
	po.start = iri_parser::iri;
	po.max_length = 0;
	auto r = p.parse(text.data(), text.size(), po);
	if (!r.found) return false;
	visit(r.get_tree2());
	return true;
}

// The parse of @p text from the rule iri_reference. @p visit gets the parse
// tree while the result lives, as for parse_iri.
template <typename F>
bool parse_iri_reference(std::string_view text, F&& visit) {
	if (has_bidi_format(text)) return false;
	auto& p = iri_parser::instance();
	iri_parser::parse_options po;
	po.start = iri_parser::iri_reference;
	po.max_length = 0;
	auto r = p.parse(text.data(), text.size(), po);
	if (!r.found) return false;
	visit(r.get_tree2());
	return true;
}

inline std::string_view bidi_component_name(size_t nt) {
	switch (nt) {
	case iri_parser::iuserinfo: return "iuserinfo";
	case iri_parser::ireg_name: return "ireg_name";
	case iri_parser::isegment: return "isegment";
	case iri_parser::isegment_nz: return "isegment_nz";
	case iri_parser::isegment_nz_nc: return "isegment_nz_nc";
	case iri_parser::iquery: return "iquery";
	case iri_parser::ifragment: return "ifragment";
	default: return {};
	}
}

// The components of the parse tree @p root, in source order.
inline std::vector<bidi_component> bidi_components(tref root) {
	using pnode = iri_parser::pnode;
	std::vector<bidi_component> out;
	auto visit = [&out](tref n) {
		const auto& t = iri_parser::tree::get(n);
		if (!t.is_nt()) return true;
		const std::string_view name = bidi_component_name(t.get_nt());
		if (name.empty()) return true;
		std::u32string text;
		auto collect = [&text](tref m) {
			const auto& u = iri_parser::tree::get(m);
			if (u.is_t() && !u.value.first.is_null())
				text.push_back(u.value.first.t());
			return true;
		};
		pre_order<pnode>(n).visit(collect);
		if (!t.is(iri_parser::ireg_name)) {
			out.push_back({ name, std::move(text) });
			return false;
		}
		// each label of a host name is one component
		size_t from = 0;
		for (size_t dot; (dot = text.find(U'.', from)) != text.npos;
			from = dot + 1)
				out.push_back({ name, text.substr(from, dot - from) });
		out.push_back({ name, text.substr(from) });
		return false;
	};
	pre_order<pnode>(root).visit(visit);
	return out;
}

inline bool is_rtl(char32_t cp) {
	using charclasses::unicode::bidi_class;
	const bidi_class c = charclasses::unicode::bidi_class_of(cp);
	return c == bidi_class::R || c == bidi_class::AL;
}

// A substring of @p text for one parse node. Node spans count decoded code
// points; the slice is the matching UTF-8 byte range in @p text.
inline std::optional<std::string_view> text_slice(std::string_view text,
	const utf8_offsets& offsets, tref n)
{
	if (!n) return std::nullopt;
	const auto& loc = iri_parser::tree::get(n).value.second;
	auto span = offsets.byte_span(loc[0], loc[1]);
	if (!span) return std::nullopt;
	return text.substr(span->first, span->second - span->first);
}

// Fills uri_parts from the parse tree of one iri parse of @p text.
inline uri_parts uri_parts_from_tree(tref root, std::string_view text) {
	using pnode = iri_parser::pnode;
	uri_parts out;
	tref scheme_n = nullptr, iauth_n = nullptr, iuser_n = nullptr;
	tref ihost_n = nullptr, port_n = nullptr, path_n = nullptr;
	tref iquery_n = nullptr, ifrag_n = nullptr;
	// Only iauthority holds a component that the walk reads, so the walk
	// skips the subtree of each other component.
	auto visit = [&](tref n) {
		const auto& t = iri_parser::tree::get(n);
		if (!t.is_nt()) return false;
		switch (t.get_nt()) {
		case iri_parser::scheme:
			if (!scheme_n) scheme_n = n;
			return false;
		case iri_parser::iauthority:
			if (!iauth_n) iauth_n = n;
			return true;
		case iri_parser::iuserinfo:
			if (!iuser_n) iuser_n = n;
			return false;
		case iri_parser::ihost:
			if (!ihost_n) ihost_n = n;
			return false;
		case iri_parser::port:
			if (!port_n) port_n = n;
			return false;
		case iri_parser::ipath_abempty:
		case iri_parser::ipath_absolute:
		case iri_parser::ipath_noscheme:
		case iri_parser::ipath_rootless:
		case iri_parser::ipath_empty:
			if (!path_n) path_n = n;
			return false;
		case iri_parser::iquery:
			if (!iquery_n) iquery_n = n;
			return false;
		case iri_parser::ifragment:
			if (!ifrag_n) ifrag_n = n;
			return false;
		default:
			return true;
		}
	};
	pre_order<pnode>(root).visit(visit);
	const utf8_offsets offsets(text);
	auto require_slice = [&](tref n) -> std::string_view {
		assert(n);
		const auto s = text_slice(text, offsets, n);
		assert(s.has_value());
		if (!s.has_value()) return {};
		return *s;
	};
	if (scheme_n) out.scheme = require_slice(scheme_n);
	if (iauth_n) {
		out.authority = require_slice(iauth_n);
		if (iuser_n) out.userinfo = require_slice(iuser_n);
		if (ihost_n) {
			out.host = require_slice(ihost_n);
			const auto& ht = iri_parser::tree::get(ihost_n);
			if (tref c = ht.first()) {
				const auto& ct = iri_parser::tree::get(c);
				if (ct.is(iri_parser::ip_literal))
					out.kind = host_kind::ip_literal;
				else if (ct.is(iri_parser::ipv4address))
					out.kind = host_kind::ipv4;
				else if (ct.is(iri_parser::ireg_name))
					out.kind = host_kind::reg_name;
			}
		}
		if (port_n) out.port = require_slice(port_n);
	}
	if (path_n) out.path = require_slice(path_n);
	if (iquery_n) out.query = require_slice(iquery_n);
	if (ifrag_n) out.fragment = require_slice(ifrag_n);
	return out;
}

} // namespace detail

inline bool is_iri(std::string_view text) {
	if (detail::has_bidi_format(text)) return false;
	iri_parser::parse_options po;
	po.start = iri_parser::iri;
	return iri_parser::instance().matches(text.data(), text.size(), po);
}

inline bool is_iri_reference(std::string_view text) {
	if (detail::has_bidi_format(text)) return false;
	iri_parser::parse_options po;
	po.start = iri_parser::iri_reference;
	return iri_parser::instance().matches(text.data(), text.size(), po);
}

namespace detail {

// unreserved, reserved and '%' of RFC 3986 section 2, and ucschar of RFC 3987
// section 2.2. The private-use characters are legal in a query only.
inline bool iri_keeps(char32_t c) {
	if (c < 0x80)
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
			|| (c >= '0' && c <= '9')
			|| std::u32string_view(U"-._~:/?#[]@!$&'()*+,;=%").find(c)
				!= std::u32string_view::npos;
	if ((c >= 0xA0 && c <= 0xD7FF) || (c >= 0xF900 && c <= 0xFDCF)
			|| (c >= 0xFDF0 && c <= 0xFFEF))
		return true;
	if (c >= 0xE1000 && c <= 0xEFFFD) return true;
	return c >= 0x10000 && c < 0xE0000 && (c & 0xFFFF) <= 0xFFFD;
}

} // namespace detail

inline std::string leiri_to_iri(std::string_view text) {
	static constexpr char hex[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(text.size());
	for (const char32_t c : to_u32string(std::string(text))) {
		const std::string bytes = to_std_string(std::u32string(1, c));
		if (detail::iri_keeps(c)) {
			out += bytes;
			continue;
		}
		for (const char b : bytes) {
			const auto u = static_cast<unsigned char>(b);
			out += '%';
			out += hex[u >> 4];
			out += hex[u & 0xF];
		}
	}
	return out;
}

inline bool is_uri(std::string_view text) {
	for (char c : text)
		if (static_cast<unsigned char>(c) >= 0x80) return false;
	return is_iri(text);
}

inline diagnostics::result<void> bidi_ok(std::string_view text) {
	using label = parser_strings::label;
	using charclasses::unicode::bidi_class;
	diagnostics::result<void> r;
	std::vector<detail::bidi_component> comps;
	if (!detail::parse_iri(text, [&comps](tref root) {
		comps = detail::bidi_components(root); }))
			return r.with_error(diagnostics::code::invalid_argument,
				detail::not_iri, { { label::value, text } });
	bool failed = false;
	for (const auto& c : comps) {
		bool rtl = false, ltr = false;
		for (char32_t cp : c.text) {
			if (detail::is_rtl(cp)) rtl = true;
			else if (charclasses::unicode::bidi_class_of(cp)
				== bidi_class::L) ltr = true;
		}
		if (!rtl) continue;
		auto fail = [&](std::string_view msg, std::string_view rule) {
			failed = true;
			r.error(diagnostics::code::invalid_argument, msg,
				{ { label::rule, rule }, { label::component, c.name },
				  { label::value, to_std_string(c.text) } });
		};
		if (ltr) fail(detail::bidi_mixed, "mixed");
		if (!detail::is_rtl(c.text.front())) fail(detail::bidi_start, "start");
		if (!detail::is_rtl(c.text.back())) fail(detail::bidi_end, "end");
	}
	if (failed) return r;
	return r.with_value();
}

inline diagnostics::result<uri_parts> parse_uri(std::string_view text) {
	using label = parser_strings::label;
	diagnostics::result<uri_parts> r;
	for (char c : text)
		if (static_cast<unsigned char>(c) >= 0x80)
			return r.with_error(diagnostics::code::invalid_argument,
				detail::not_iri, { { label::value, text } });
	if (!detail::parse_iri(text, [&r, text](tref root) {
		r = r.with_value(detail::uri_parts_from_tree(root, text));
	}))
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_iri, { { label::value, text } });
	return r;
}

inline diagnostics::result<std::optional<std::uint16_t>> uri_port(
	const uri_parts& parts)
{
	using label = parser_strings::label;
	diagnostics::result<std::optional<std::uint16_t>> r;
	if (!parts.port.has_value()) return r.with_value(std::nullopt);
	const std::string_view p = *parts.port;
	if (p.empty())
		return r.with_error(diagnostics::code::invalid_argument,
			detail::port_empty, { { label::value, p } });
	std::uint32_t v = 0;
	for (char c : p) {
		if (c < '0' || c > '9')
			return r.with_error(diagnostics::code::invalid_argument,
				detail::port_non_digit, { { label::value, p } });
		v = v * 10u + static_cast<std::uint32_t>(c - '0');
		if (v > 65535u)
			return r.with_error(diagnostics::code::invalid_argument,
				detail::port_too_big, { { label::value, p } });
	}
	return r.with_value(static_cast<std::uint16_t>(v));
}

inline std::string remove_dot_segments(std::string_view path) {
	std::string output;
	std::string_view in = path;
	auto pop_last_segment = [&output]() {
		const size_t slash = output.rfind('/');
		if (slash == std::string::npos) output.clear();
		else output.erase(slash);
	};
	while (!in.empty()) {
		if (in.size() >= 3 && in.compare(0, 3, "../") == 0) {
			in.remove_prefix(3);
			continue;
		}
		if (in.size() >= 2 && in.compare(0, 2, "./") == 0) {
			in.remove_prefix(2);
			continue;
		}
		if (in.size() >= 3 && in.compare(0, 3, "/./") == 0) {
			in.remove_prefix(2);
			continue;
		}
		if (in.size() >= 2 && in.compare(0, 2, "/.") == 0
			&& (in.size() == 2 || in[2] == '/')) {
			in = "/";
			continue;
		}
		if (in.size() >= 4 && in.compare(0, 4, "/../") == 0) {
			in.remove_prefix(3);
			pop_last_segment();
			continue;
		}
		if (in.size() >= 3 && in.compare(0, 3, "/..") == 0
			&& (in.size() == 3 || in[3] == '/')) {
			in = "/";
			pop_last_segment();
			continue;
		}
		if (in == "." || in == "..") {
			in = {};
			continue;
		}
		const size_t start = in[0] == '/' ? 1 : 0;
		const size_t slash = in.find('/', start);
		if (slash == std::string_view::npos) {
			output.append(in);
			in = {};
		} else {
			output.append(in.substr(0, slash));
			in.remove_prefix(slash);
		}
	}
	return output;
}

namespace detail {

inline std::string merge_paths(const base_components& base,
	std::string_view ref_path)
{
	if (base.authority.has_value() && base.path.empty())
		return std::string("/") + std::string(ref_path);
	const std::string_view bp = base.path;
	const size_t slash = bp.rfind('/');
	if (slash == std::string_view::npos) return std::string(ref_path);
	return std::string(bp.substr(0, slash + 1)) + std::string(ref_path);
}

inline std::string recompose_iri(std::string_view scheme,
	const std::optional<std::string>& authority, std::string_view path,
	const std::optional<std::string>& query,
	const std::optional<std::string>& fragment)
{
	std::string out;
	if (!scheme.empty()) {
		out.append(scheme);
		out.push_back(':');
	}
	if (authority.has_value()) {
		out.append("//");
		out.append(*authority);
	}
	out.append(path);
	if (query.has_value()) {
		out.push_back('?');
		out.append(*query);
	}
	if (fragment.has_value()) {
		out.push_back('#');
		out.append(*fragment);
	}
	return out;
}

} // namespace detail

inline diagnostics::result<base_components> parse_base(std::string_view base) {
	using label = parser_strings::label;
	diagnostics::result<base_components> r;
	uri_parts p;
	if (!detail::parse_iri(base, [&](tref root) {
		p = detail::uri_parts_from_tree(root, base);
	}))
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_iri, { { label::value, base } });
	// parse_iri uses rule iri, which always has a scheme; guard a bad walker.
	if (p.scheme.empty())
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_iri, { { label::value, base } });
	base_components c;
	c.scheme = std::string(p.scheme);
	if (p.authority.has_value()) c.authority = std::string(*p.authority);
	c.path = std::string(p.path);
	if (p.query.has_value()) c.query = std::string(*p.query);
	return std::move(r).with_value(std::move(c));
}

inline diagnostics::result<resolution> resolve(const base_components& base,
	std::string_view reference)
{
	using label = parser_strings::label;
	diagnostics::result<resolution> r;
	uri_parts ref_p;
	if (!detail::parse_iri_reference(reference, [&](tref root) {
		ref_p = detail::uri_parts_from_tree(root, reference);
	}))
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_iri, { { label::value, reference } });
	base_components t;
	std::optional<std::string> t_frag;
	if (!ref_p.scheme.empty()) {
		t.scheme = std::string(ref_p.scheme);
		if (ref_p.authority.has_value())
			t.authority = std::string(*ref_p.authority);
		t.path = remove_dot_segments(ref_p.path);
		if (ref_p.query.has_value())
			t.query = std::string(*ref_p.query);
	} else {
		t.scheme = base.scheme;
		if (ref_p.authority.has_value()) {
			t.authority = std::string(*ref_p.authority);
			t.path = remove_dot_segments(ref_p.path);
			if (ref_p.query.has_value())
				t.query = std::string(*ref_p.query);
		} else {
			t.authority = base.authority;
			if (ref_p.path.empty()) {
				t.path = base.path;
				if (ref_p.query.has_value())
					t.query = std::string(*ref_p.query);
				else t.query = base.query;
			} else {
				if (ref_p.path.front() == '/')
					t.path = remove_dot_segments(ref_p.path);
				else
					t.path = remove_dot_segments(
						detail::merge_paths(base, ref_p.path));
				if (ref_p.query.has_value())
					t.query = std::string(*ref_p.query);
			}
		}
	}
	if (ref_p.fragment.has_value())
		t_frag = std::string(*ref_p.fragment);
	resolution out;
	out.text = detail::recompose_iri(t.scheme, t.authority, t.path, t.query,
		t_frag);
	out.components = std::move(t);
	return std::move(r).with_value(std::move(out));
}

inline diagnostics::result<std::string> resolve(std::string_view base,
	std::string_view reference)
{
	diagnostics::result<std::string> r;
	auto b = parse_base(base);
	if (!b.has_value()) {
		r.append(std::move(b).report());
		return r;
	}
	auto x = resolve(b.value(), reference);
	if (!x.has_value()) {
		r.append(std::move(x).report());
		return r;
	}
	return std::move(r).with_value(std::move(x.value().text));
}

inline diagnostics::result<void> base_chain::set(std::string_view iri) {
	diagnostics::result<void> r;
	std::optional<base_components> parsed;
	if (!components_) {
		auto c = parse_base(iri);
		if (!c.has_value()) {
			r.append(std::move(c).report());
			return r;
		}
		parsed = std::move(c).value();
	}
	// RFC 3986 section 5.2.2 removes the dot segments of an absolute
	// reference too, so a first base resolves against itself.
	auto x = ::idni::format::iri::resolve(
		parsed ? *parsed : *components_, iri);
	if (!x.has_value()) {
		r.append(std::move(x).report());
		return r;
	}
	components_ = std::move(x.value().components);
	text_ = std::move(x.value().text);
	cache_.clear();
	return std::move(r).with_value();
}

inline diagnostics::result<std::string> base_chain::resolve(
	std::string_view ref) const
{
	if (!bound_) return resolve_uncached(ref);
	if (auto it = cache_.find(ref); it != cache_.end())
		return diagnostics::result<std::string>(it->second);
	auto x = resolve_uncached(ref);
	if (x.has_value() && cache_.size() < bound_->entries
			&& ref.size() <= bound_->reference_length)
		cache_.emplace(std::string(ref), x.value());
	return x;
}

inline diagnostics::result<std::string> base_chain::resolve_uncached(
	std::string_view ref) const
{
	using label = parser_strings::label;
	diagnostics::result<std::string> r;
	if (components_) {
		auto x = ::idni::format::iri::resolve(*components_, ref);
		if (!x.has_value()) {
			r.append(std::move(x).report());
			return r;
		}
		return std::move(r).with_value(std::move(x.value().text));
	}
	if (!is_iri_reference(ref))
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_iri, { { label::value, ref } });
	return std::move(r).with_value(std::string(ref));
}

inline const std::string& base_chain::text() const { return text_; }

inline bool base_chain::empty() const { return !components_; }

inline base_chain::base_chain(const base_chain& other)
	: text_(other.text_), components_(other.components_),
	  bound_(other.bound_) {}

inline base_chain& base_chain::operator=(const base_chain& other) {
	text_ = other.text_;
	components_ = other.components_;
	bound_ = other.bound_;
	cache_.clear();
	return *this;
}

inline void base_chain::enable_cache(cache_bound bound) {
	bound_ = bound;
	cache_.clear();
}

inline void base_chain::disable_cache() {
	bound_.reset();
	cache_ = {};
}

inline bool base_chain::cache_enabled() const { return bound_.has_value(); }

inline std::size_t base_chain::cache_size() const { return cache_.size(); }

} // namespace idni::format::iri

#endif // __IDNI__PARSER__FORMAT__IRI_H__
