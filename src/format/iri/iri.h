// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__IRI_H__
#define __IDNI__PARSER__FORMAT__IRI_H__

#include <algorithm>
#include <cstdint>
#include <cassert>
#include <cstddef>
#include <functional>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "../../utility/bidi_class.h"
#include "../../utility/characters.h"
#include "../../utility/diagnostics.h"
#include "../../utility/tree.h"
#include "../../utility/unicode_normalization.h"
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
	std::optional<std::string> fragment;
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

/// An IRI reference of RFC 3987. A setter keeps the value when its grammar
/// check fails, so a value is always an IRI reference. The setters check no
/// bidi rule, see bidi_ok. The thread rule of is_iri applies.
class value {
public:
	value() = default;

	std::optional<std::string_view> scheme() const;
	std::optional<std::string> authority() const;
	std::optional<std::string_view> userinfo() const;
	std::optional<std::string_view> host() const;
	std::optional<host_kind> kind() const;
	std::optional<std::string_view> port() const;
	/// The port as a number, with the errors of uri_port.
	diagnostics::result<std::optional<std::uint16_t>> port_number() const;
	std::string_view path() const;
	std::optional<std::string_view> query() const;
	std::optional<std::string_view> fragment() const;
	bool is_absolute() const;

	diagnostics::result<void> set_scheme(std::string_view s);
	diagnostics::result<void> clear_scheme();
	diagnostics::result<void> set_authority(std::string_view a);
	diagnostics::result<void> clear_authority();
	diagnostics::result<void> set_userinfo(std::string_view u);
	void clear_userinfo();
	/// With no authority, it makes an authority with only the host.
	diagnostics::result<void> set_host(std::string_view h);
	diagnostics::result<void> set_port(std::string_view p);
	diagnostics::result<void> set_port(std::uint16_t p);
	void clear_port();
	diagnostics::result<void> set_path(std::string_view p);
	diagnostics::result<void> set_query(std::string_view q);
	void clear_query();
	diagnostics::result<void> set_fragment(std::string_view f);
	void clear_fragment();

	/// Resolves @p ref against this value by RFC 3986 section 5.2. This value
	/// must have a scheme, as a base of parse_base.
	diagnostics::result<value> resolve(std::string_view ref) const;
	diagnostics::result<value> relativize(const value& target) const;

	bool operator==(const value&) const = default;

private:
	struct authority_parts {
		std::optional<std::string> userinfo; // absent without '@'
		std::string host;                    // can be empty
		std::optional<std::string> port;     // absent without ':'
		host_kind kind = host_kind::reg_name;
		bool operator==(const authority_parts&) const = default;
	};
	friend diagnostics::result<value> parse(std::string_view text);
	friend diagnostics::result<value> parse_absolute(std::string_view text);

	static value from_parts(const uri_parts& p);
	static diagnostics::result<authority_parts> parse_authority(
		std::string_view text);
	// Checks @p p as the path of a value with the given parts.
	static diagnostics::result<void> check_path(bool has_scheme,
		bool has_authority, std::string_view p);

	std::optional<std::string> scheme_;
	std::optional<authority_parts> authority_;
	std::string path_;
	std::optional<std::string> query_;
	std::optional<std::string> fragment_;
};

/// Reads @p text by the rule iri_reference. The thread rule of is_iri applies.
diagnostics::result<value> parse(std::string_view text);
/// Reads @p text by the rule iri, so the value has a scheme. The thread rule
/// of is_iri applies.
diagnostics::result<value> parse_absolute(std::string_view text);
/// The text of @p v by RFC 3986 section 5.3.
std::string to_string(const value& v);
std::ostream& operator<<(std::ostream& os, const value& v);
value normalize(const value& v);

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
inline constexpr std::string_view part_invalid =
	"an IRI part does not match its rule";
inline constexpr std::string_view part_needs_authority =
	"an IRI part needs an authority";
inline constexpr std::string_view host_forbidden =
	"a host has a forbidden domain code point after IDNA";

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

// RFC 3986 section 3.3: with no authority, a path cannot start with "//".
// The dot segment "/." keeps such a path, and a resolve removes it again.
inline bool needs_dot_segment(const std::optional<std::string>& authority,
	std::string_view path)
{
	return !authority.has_value() && path.size() >= 2 && path[0] == '/'
		&& path[1] == '/';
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
	if (needs_dot_segment(authority, path)) out.append("/.");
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
	// The components keep the path of the text, so a parse of the text
	// gives the same components.
	if (detail::needs_dot_segment(t.authority, t.path))
		t.path.insert(0, "/.");
	resolution out;
	out.text = detail::recompose_iri(t.scheme, t.authority, t.path, t.query,
		t_frag);
	out.components = std::move(t);
	out.fragment = std::move(t_frag);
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

namespace detail {

inline bool matches_rule(std::string_view text, size_t rule) {
	iri_parser::parse_options po;
	po.start = rule;
	return iri_parser::instance().matches(text.data(), text.size(), po);
}

template <typename T>
diagnostics::result<T> part_error(std::string_view message,
	std::string_view component, std::string_view text)
{
	using label = parser_strings::label;
	return diagnostics::result<T>().with_error(
		diagnostics::code::invalid_argument, message,
		{ { label::component, component }, { label::value, text } });
}

// Each rule of a part takes the empty text. The path rules get no empty text,
// see check_path.
inline diagnostics::result<void> check_part(std::string_view text,
	size_t rule, std::string_view component)
{
	if (!text.empty() && !matches_rule(text, rule))
		return part_error<void>(part_invalid, component, text);
	return diagnostics::result<void>().with_value();
}

} // namespace detail

inline value value::from_parts(const uri_parts& p) {
	value v;
	if (!p.scheme.empty()) v.scheme_ = std::string(p.scheme);
	if (p.authority.has_value()) {
		authority_parts a;
		if (p.userinfo) a.userinfo = std::string(*p.userinfo);
		if (p.host) a.host = std::string(*p.host);
		if (p.port) a.port = std::string(*p.port);
		if (p.kind) a.kind = *p.kind;
		v.authority_ = std::move(a);
	}
	v.path_ = std::string(p.path);
	if (p.query) v.query_ = std::string(*p.query);
	if (p.fragment) v.fragment_ = std::string(*p.fragment);
	return v;
}

inline diagnostics::result<value::authority_parts> value::parse_authority(
	std::string_view text)
{
	const std::string ref = "//" + std::string(text);
	std::optional<uri_parts> p;
	const bool found = detail::parse_iri_reference(ref, [&](tref root) {
		p = detail::uri_parts_from_tree(root, ref);
	});
	if (!found || !p || !p->authority || !p->path.empty() || p->query
			|| p->fragment)
		return detail::part_error<authority_parts>(detail::part_invalid,
			"iauthority", text);
	const value v = from_parts(*p);
	return diagnostics::result<authority_parts>(*v.authority_);
}

inline diagnostics::result<void> value::check_path(bool has_scheme,
	bool has_authority, std::string_view p)
{
	if (p.empty()) return diagnostics::result<void>().with_value();
	if (has_authority)
		return p[0] == '/'
			? detail::check_part(p, iri_parser::ipath_abempty, "ipath")
			: detail::part_error<void>(detail::part_invalid, "ipath", p);
	if (p[0] == '/')
		return p.size() >= 2 && p[1] == '/'
			? detail::part_error<void>(detail::part_invalid, "ipath", p)
			: detail::check_part(p, iri_parser::ipath_absolute, "ipath");
	return detail::check_part(p, has_scheme ? iri_parser::ipath_rootless
		: iri_parser::ipath_noscheme, "ipath");
}

inline std::optional<std::string_view> value::scheme() const {
	if (!scheme_) return std::nullopt;
	return std::string_view(*scheme_);
}

inline std::optional<std::string> value::authority() const {
	if (!authority_) return std::nullopt;
	std::string out;
	if (authority_->userinfo) {
		out.append(*authority_->userinfo);
		out.push_back('@');
	}
	out.append(authority_->host);
	if (authority_->port) {
		out.push_back(':');
		out.append(*authority_->port);
	}
	return out;
}

inline std::optional<std::string_view> value::userinfo() const {
	if (!authority_ || !authority_->userinfo) return std::nullopt;
	return std::string_view(*authority_->userinfo);
}

inline std::optional<std::string_view> value::host() const {
	if (!authority_) return std::nullopt;
	return std::string_view(authority_->host);
}

inline std::optional<host_kind> value::kind() const {
	if (!authority_) return std::nullopt;
	return authority_->kind;
}

inline std::optional<std::string_view> value::port() const {
	if (!authority_ || !authority_->port) return std::nullopt;
	return std::string_view(*authority_->port);
}

inline diagnostics::result<std::optional<std::uint16_t>>
	value::port_number() const
{
	uri_parts p;
	p.port = port();
	return uri_port(p);
}

inline std::string_view value::path() const { return path_; }

inline std::optional<std::string_view> value::query() const {
	if (!query_) return std::nullopt;
	return std::string_view(*query_);
}

inline std::optional<std::string_view> value::fragment() const {
	if (!fragment_) return std::nullopt;
	return std::string_view(*fragment_);
}

inline bool value::is_absolute() const { return scheme_.has_value(); }

inline diagnostics::result<void> value::set_scheme(std::string_view s) {
	if (s.empty() || !detail::matches_rule(s, iri_parser::scheme))
		return detail::part_error<void>(detail::part_invalid, "scheme", s);
	scheme_ = std::string(s);
	return diagnostics::result<void>().with_value();
}

inline diagnostics::result<void> value::clear_scheme() {
	auto r = check_path(false, authority_.has_value(), path_);
	if (r.has_value()) scheme_.reset();
	return r;
}

inline diagnostics::result<void> value::set_authority(std::string_view a) {
	auto parts = parse_authority(a);
	if (!parts.has_value()) {
		diagnostics::result<void> r;
		r.append(std::move(parts).report());
		return r;
	}
	auto r = check_path(scheme_.has_value(), true, path_);
	if (r.has_value()) authority_ = std::move(parts).value();
	return r;
}

inline diagnostics::result<void> value::clear_authority() {
	auto r = check_path(scheme_.has_value(), false, path_);
	if (r.has_value()) authority_.reset();
	return r;
}

inline diagnostics::result<void> value::set_userinfo(std::string_view u) {
	if (!authority_)
		return detail::part_error<void>(detail::part_needs_authority,
			"iuserinfo", u);
	auto r = detail::check_part(u, iri_parser::iuserinfo, "iuserinfo");
	if (r.has_value()) authority_->userinfo = std::string(u);
	return r;
}

inline void value::clear_userinfo() {
	if (authority_) authority_->userinfo.reset();
}

inline diagnostics::result<void> value::set_host(std::string_view h) {
	auto parts = parse_authority(h);
	if (!parts.has_value() || parts.value().userinfo || parts.value().port)
		return detail::part_error<void>(detail::part_invalid, "ihost", h);
	auto r = check_path(scheme_.has_value(), true, path_);
	if (!r.has_value()) return r;
	if (!authority_) authority_ = authority_parts{};
	authority_->host = std::move(parts.value().host);
	authority_->kind = parts.value().kind;
	return r;
}

inline diagnostics::result<void> value::set_port(std::string_view p) {
	if (!authority_)
		return detail::part_error<void>(detail::part_needs_authority,
			"port", p);
	auto r = detail::check_part(p, iri_parser::port, "port");
	if (r.has_value()) authority_->port = std::string(p);
	return r;
}

inline diagnostics::result<void> value::set_port(std::uint16_t p) {
	return set_port(std::to_string(p));
}

inline void value::clear_port() {
	if (authority_) authority_->port.reset();
}

inline diagnostics::result<void> value::set_path(std::string_view p) {
	auto r = check_path(scheme_.has_value(), authority_.has_value(), p);
	if (r.has_value()) path_ = std::string(p);
	return r;
}

inline diagnostics::result<void> value::set_query(std::string_view q) {
	auto r = detail::check_part(q, iri_parser::iquery, "iquery");
	if (r.has_value()) query_ = std::string(q);
	return r;
}

inline void value::clear_query() { query_.reset(); }

inline diagnostics::result<void> value::set_fragment(std::string_view f) {
	auto r = detail::check_part(f, iri_parser::ifragment, "ifragment");
	if (r.has_value()) fragment_ = std::string(f);
	return r;
}

inline void value::clear_fragment() { fragment_.reset(); }

inline diagnostics::result<value> value::resolve(std::string_view ref) const {
	using label = parser_strings::label;
	diagnostics::result<value> r;
	if (!scheme_)
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_iri, { { label::value, to_string(*this) } });
	base_components base;
	base.scheme = *scheme_;
	base.authority = authority();
	base.path = path_;
	base.query = query_;
	auto x = ::idni::format::iri::resolve(base, ref);
	if (!x.has_value()) {
		r.append(std::move(x).report());
		return r;
	}
	resolution& res = x.value();
	value v;
	v.scheme_ = std::move(res.components.scheme);
	if (res.components.authority) {
		auto a = parse_authority(*res.components.authority);
		assert(a.has_value());
		if (!a.has_value()) {
			r.append(std::move(a).report());
			return r;
		}
		v.authority_ = std::move(a).value();
	}
	v.path_ = std::move(res.components.path);
	v.query_ = std::move(res.components.query);
	v.fragment_ = std::move(res.fragment);
	return std::move(r).with_value(std::move(v));
}

inline diagnostics::result<value> parse(std::string_view text) {
	using label = parser_strings::label;
	diagnostics::result<value> r;
	if (!detail::parse_iri_reference(text, [&r, text](tref root) {
		r = r.with_value(value::from_parts(
			detail::uri_parts_from_tree(root, text)));
	}))
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_iri, { { label::value, text } });
	return r;
}

inline diagnostics::result<value> parse_absolute(std::string_view text) {
	using label = parser_strings::label;
	diagnostics::result<value> r;
	if (!detail::parse_iri(text, [&r, text](tref root) {
		r = r.with_value(value::from_parts(
			detail::uri_parts_from_tree(root, text)));
	}))
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_iri, { { label::value, text } });
	return r;
}

inline std::string to_string(const value& v) {
	std::optional<std::string> query, fragment;
	if (auto q = v.query()) query = std::string(*q);
	if (auto f = v.fragment()) fragment = std::string(*f);
	return detail::recompose_iri(v.scheme().value_or(std::string_view{}),
		v.authority(), v.path(), query, fragment);
}

inline std::ostream& operator<<(std::ostream& os, const value& v) {
	return os << to_string(v);
}

namespace detail {

inline bool is_unreserved(char c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
		|| (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_'
		|| c == '~';
}

inline int hex_digit(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

inline void append_triplet(std::string& out, unsigned char b) {
	constexpr std::string_view digits = "0123456789ABCDEF";
	out.push_back('%');
	out.push_back(digits[b >> 4]);
	out.push_back(digits[b & 0xF]);
}

// RFC 3986 section 6.2.2.1 and 6.2.2.2. A part of a value holds only whole
// triplets, so each '%' starts one.
inline std::string normalize_triplets(std::string_view s) {
	std::string out;
	for (size_t i = 0; i < s.size(); ++i) {
		if (s[i] != '%' || i + 2 >= s.size()) {
			out.push_back(s[i]);
			continue;
		}
		const int hi = hex_digit(s[i + 1]), lo = hex_digit(s[i + 2]);
		const char c = static_cast<char>(hi * 16 + lo);
		if (is_unreserved(c)) out.push_back(c);
		else append_triplet(out, static_cast<unsigned char>(c));
		i += 2;
	}
	return out;
}

// RFC 3986 section 2.2: gen-delims and sub-delims.
inline bool is_delimiter(char c) {
	return std::string_view(":/?#[]@!$&'()*+,;=").find(c)
		!= std::string_view::npos;
}

// NFC runs between the triplets and the delimiters, so a combining mark never
// changes a hex digit or a delimiter. An ASCII result that no part allows,
// such as '`' of U+1FEF, becomes a triplet.
inline std::string nfc_part(std::string_view s) {
	std::string out;
	auto append_nfc = [&out](std::string_view run) {
		auto r = charclasses::unicode::to_nfc(run);
		assert(r.has_value());
		if (!r.has_value()) {
			out.append(run);
			return;
		}
		for (char c : r.value()) {
			const auto b = static_cast<unsigned char>(c);
			if (b < 0x80 && !iri_keeps(b)) append_triplet(out, b);
			else out.push_back(c);
		}
	};
	size_t start = 0;
	for (size_t i = 0; i < s.size();) {
		const size_t len = s[i] == '%' ? std::min<size_t>(3, s.size() - i)
			: is_delimiter(s[i]) ? 1 : 0;
		if (len == 0) {
			++i;
			continue;
		}
		append_nfc(s.substr(start, i - start));
		out.append(s.substr(i, len));
		i += len;
		start = i;
	}
	append_nfc(s.substr(start));
	return out;
}

// The letters of a triplet stay upper case.
inline std::string lower_ascii(std::string s) {
	for (size_t i = 0; i < s.size(); ++i) {
		if (s[i] == '%') i += 2;
		else if (s[i] >= 'A' && s[i] <= 'Z') s[i] = static_cast<char>(
			s[i] - 'A' + 'a');
	}
	return s;
}

inline bool has_dot_segment(std::string_view path) {
	size_t i = 0;
	while (i <= path.size()) {
		size_t j = path.find('/', i);
		if (j == std::string_view::npos) j = path.size();
		const std::string_view seg = path.substr(i, j - i);
		if (seg == "." || seg == "..") return true;
		i = j + 1;
	}
	return false;
}

// The segments between the first and the last '/' of @p dir, a path that
// starts and ends with '/'.
inline std::vector<std::string_view> dir_segments(std::string_view dir) {
	std::vector<std::string_view> out;
	for (size_t i = 1; i < dir.size();) {
		const size_t j = dir.find('/', i);
		out.push_back(dir.substr(i, j - i));
		i = j + 1;
	}
	return out;
}

} // namespace detail

inline value normalize(const value& v) {
	auto part = [](std::string_view s) {
		return detail::nfc_part(detail::normalize_triplets(s));
	};
	auto opt_part = [&](std::optional<std::string_view> s)
		-> std::optional<std::string>
	{
		if (!s) return std::nullopt;
		return part(*s);
	};
	const std::string scheme = detail::lower_ascii(
		std::string(v.scheme().value_or(std::string_view{})));
	std::optional<std::string> authority;
	if (v.host()) {
		std::string a;
		if (auto u = v.userinfo()) a += part(*u) + "@";
		a += detail::lower_ascii(part(*v.host()));
		if (auto p = v.port()) a += ":" + std::string(*p);
		authority = std::move(a);
	}
	std::string path = part(v.path());
	// A relative reference keeps its dot segments: a resolve gives them
	// their meaning.
	if (v.is_absolute()) path = remove_dot_segments(path);
	const std::string text = detail::recompose_iri(scheme, authority, path,
		opt_part(v.query()), opt_part(v.fragment()));
	auto r = parse(text);
	assert(r.has_value());
	if (!r.has_value()) return v;
	return std::move(r).value();
}

inline diagnostics::result<value> value::relativize(const value& target) const
{
	using label = parser_strings::label;
	diagnostics::result<value> r;
	if (!scheme_ || !target.scheme_)
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_iri, { { label::value,
				to_string(scheme_ ? target : *this) } });
	auto as_value = [&](std::string ref) -> diagnostics::result<value> {
		if (target.query_) ref += "?" + *target.query_;
		if (target.fragment_) ref += "#" + *target.fragment_;
		auto x = parse(ref);
		assert(x.has_value());
		if (!x.has_value()) return diagnostics::result<value>(target);
		return x;
	};
	const auto whole = [&] { return diagnostics::result<value>(target); };
	if (*scheme_ != *target.scheme_) return whole();
	if (authority_ != target.authority_) {
		if (!target.authority_) return whole();
		return as_value("//" + *target.authority() + target.path_);
	}
	if (detail::has_dot_segment(target.path_)) return whole();
	if (target.path_ == path_) {
		if (target.query_ == query_) {
			value ref;
			ref.fragment_ = target.fragment_;
			return diagnostics::result<value>(std::move(ref));
		}
		if (target.query_) return as_value("");
	}
	// A reference with a path drops the query of the base, so it names the
	// path, also when the paths are equal.
	if (target.path_.empty()) {
		if (!target.authority_) return whole();
		return as_value("//" + *target.authority());
	}
	const bool base_root = authority_.has_value() && path_.empty();
	if (target.path_[0] != '/' || (!base_root && (path_.empty()
			|| path_[0] != '/')))
		return whole();
	const std::string_view bp = base_root ? std::string_view("/")
		: std::string_view(path_);
	const std::string_view tp = target.path_;
	// resolve() removes the dot segments after the merge with the base
	// directory, so the reference counts the segments of the result.
	const std::string bdir = remove_dot_segments(bp.substr(0,
		bp.rfind('/') + 1));
	const auto bd = detail::dir_segments(bdir);
	const auto td = detail::dir_segments(tp.substr(0, tp.rfind('/') + 1));
	size_t common = 0;
	while (common < bd.size() && common < td.size()
			&& bd[common] == td[common]) ++common;
	std::string ref;
	for (size_t k = common; k < bd.size(); ++k) ref += "../";
	for (size_t k = common; k < td.size(); ++k)
		ref += std::string(td[k]) + "/";
	ref += tp.substr(tp.rfind('/') + 1);
	// An empty reference names the base. A first segment with ':' reads as
	// a scheme, and a start with '/' reads as an absolute path.
	if (ref.empty()) ref = "./";
	else if (common == bd.size() && (ref[0] == '/'
			|| ref.substr(0, ref.find('/')).find(':') != std::string::npos))
		ref.insert(0, "./");
	return as_value(std::move(ref));
}

} // namespace idni::format::iri

#endif // __IDNI__PARSER__FORMAT__IRI_H__
