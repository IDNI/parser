// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__IRI_IRI_IDNA_H__
#define __IDNI__PARSER__FORMAT__IRI_IRI_IDNA_H__

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "../../utility/characters.h"
#include "../../utility/diagnostics.h"
#include "../../parser_strings.h"
#include "idna.h"
#include "iri.h"

// A separate header, so a reader of iri.h does not compile the IDNA tables.
namespace idni::format::iri {

/// The URI of @p v by RFC 3987 section 3.1. A reg-name host with a non-ASCII
/// character goes through idna::to_ascii, and each other non-ASCII character
/// becomes the triplets of its UTF-8 octets. The thread rule of is_iri applies.
diagnostics::result<value> to_uri(const value& v);

/// The IRI of @p v by RFC 3987 section 3.2, with the thread rule of is_iri.
/// A host with an xn-- label goes through idna::to_unicode. Another host with a
/// decoded non-ASCII character must pass idna::to_ascii, or keeps its triplets.
diagnostics::result<value> to_iri(const value& v);

namespace detail {

// The triplets of each non-ASCII octet of @p s.
inline std::string encode_non_ascii(std::string_view s) {
	std::string out;
	for (const char c : s) {
		const auto b = static_cast<unsigned char>(c);
		if (b < 0x80) out.push_back(c);
		else append_triplet(out, b);
	}
	return out;
}

// RFC 3987 section 4.1 forbids LRM, RLM, LRE, RLE, LRO, RLO and PDF.
inline bool is_bidi_format(char32_t c) {
	return c == 0x200E || c == 0x200F || (c >= 0x202A && c <= 0x202E);
}

inline bool is_iprivate(char32_t c) {
	return (c >= 0xE000 && c <= 0xF8FF) || (c >= 0xF0000 && c <= 0xFFFFD)
		|| (c >= 0x100000 && c <= 0x10FFFD);
}

// The steps 2 to 5 of RFC 3987 section 3.2 for one part. Each triplet that
// stays gets upper case hex digits, as RFC 3986 section 6.2.2.1 prefers.
// Without @p non_ascii, each non-ASCII octet stays a triplet.
inline std::string decode_part(std::string_view s, bool query,
	bool non_ascii = true)
{
	std::string out;
	for (size_t i = 0; i < s.size();) {
		if (s[i] != '%' || i + 2 >= s.size() || hex_digit(s[i + 1]) < 0
			|| hex_digit(s[i + 2]) < 0)
		{
			out.push_back(s[i++]);
			continue;
		}
		std::string octets;
		while (i + 2 < s.size() && s[i] == '%' && hex_digit(s[i + 1]) >= 0
			&& hex_digit(s[i + 2]) >= 0)
		{
			octets.push_back(static_cast<char>(
				hex_digit(s[i + 1]) * 16 + hex_digit(s[i + 2])));
			i += 3;
		}
		const auto* p = reinterpret_cast<const utf8char*>(octets.data());
		for (size_t k = 0; k < octets.size();) {
			const auto b = static_cast<unsigned char>(octets[k]);
			if (b < 0x80) {
				if (is_unreserved(octets[k])) out.push_back(octets[k]);
				else append_triplet(out, b);
				++k;
				continue;
			}
			char32_t cp = 0;
			const size_t n = peek_codepoint(p + k, octets.size() - k, cp);
			const bool legal = n != 0 && n != static_cast<size_t>(-1);
			if (non_ascii && legal && ((iri_keeps(cp) && !is_bidi_format(cp))
				|| (query && is_iprivate(cp))))
			{
				out.append(octets, k, n);
				k += n;
				continue;
			}
			const size_t bad = legal ? n : 1;
			for (size_t j = 0; j < bad; ++j)
				append_triplet(out, static_cast<unsigned char>(octets[k + j]));
			k += bad;
		}
	}
	return out;
}

inline bool has_non_ascii(std::string_view s) {
	for (const char c : s)
		if (static_cast<unsigned char>(c) >= 0x80) return true;
	return false;
}

// The forbidden domain code points of the WHATWG URL standard.
inline bool has_forbidden_domain_code_point(std::string_view host) {
	for (const char c : host) {
		const auto b = static_cast<unsigned char>(c);
		if (b <= 0x20 || b == 0x7F || std::string_view("#%/:<>?@[\\]^|").find(c)
			!= std::string_view::npos)
			return true;
	}
	return false;
}

inline bool has_ace_label(std::string_view host) {
	for (size_t i = 0; i <= host.size();) {
		size_t dot = host.find('.', i);
		if (dot == std::string_view::npos) dot = host.size();
		const std::string label = ascii_to_lower(host.substr(i, dot - i));
		if (label.starts_with("xn--")) return true;
		i = dot + 1;
	}
	return false;
}

inline std::optional<std::string> recompose_authority(const value& v,
	std::string_view host, auto&& part)
{
	if (!v.host()) return std::nullopt;
	std::string a;
	if (auto u = v.userinfo()) a += part(*u, false) + "@";
	a += host;
	if (auto p = v.port()) a += ":" + std::string(*p);
	return a;
}

inline diagnostics::result<value> reparse(const value& v,
	std::optional<std::string> authority, auto&& part)
{
	auto opt_part = [&](std::optional<std::string_view> s, bool query)
		-> std::optional<std::string>
	{
		if (!s) return std::nullopt;
		return part(*s, query);
	};
	return parse(recompose_iri(v.scheme().value_or(std::string_view{}),
		authority, part(v.path(), false), opt_part(v.query(), true),
		opt_part(v.fragment(), false)));
}

} // namespace detail

inline diagnostics::result<value> to_uri(const value& v) {
	diagnostics::result<value> r;
	auto part = [](std::string_view s, bool) {
		return detail::encode_non_ascii(s);
	};
	std::string host(v.host().value_or(std::string_view{}));
	if (v.kind() == host_kind::reg_name && detail::has_non_ascii(host)) {
		auto ascii = r.merge_take(idna::to_ascii(
			detail::decode_part(host, false)));
		if (!ascii) return r;
		// The Map step of UTS #46 maps some code points to delimiters.
		if (detail::has_forbidden_domain_code_point(*ascii))
			return r.with_error(diagnostics::code::invalid_argument,
				detail::host_forbidden,
				{ { parser_strings::label::component, std::string_view("host") },
				  { parser_strings::label::value, std::string_view(*ascii) } });
		host = std::move(*ascii);
	}
	auto out = r.merge_take(detail::reparse(v,
		detail::recompose_authority(v, host, part), part));
	if (!out) return r;
	return r.with_value(std::move(*out));
}

inline diagnostics::result<value> to_iri(const value& v) {
	diagnostics::result<value> r;
	auto part = [](std::string_view s, bool query) {
		return detail::decode_part(s, query);
	};
	std::string host(v.host().value_or(std::string_view{}));
	if (v.kind() == host_kind::reg_name) {
		const std::string decoded = detail::decode_part(host, false);
		// to_uri must give this URI again, so a host that IDNA refuses or
		// maps to a delimiter keeps its non-ASCII triplets.
		auto converts = [](const diagnostics::result<std::string>& res) {
			return res.has_value()
				&& !detail::has_forbidden_domain_code_point(res.value());
		};
		if (detail::has_ace_label(decoded)) {
			auto unicode = idna::to_unicode(decoded);
			host = converts(unicode) ? std::move(unicode.value())
				: detail::decode_part(host, false, false);
		} else if (detail::has_non_ascii(decoded)
			&& !converts(idna::to_ascii(decoded)))
			host = detail::decode_part(host, false, false);
		else host = decoded;
	}
	auto out = r.merge_take(detail::reparse(v,
		detail::recompose_authority(v, host, part), part));
	if (!out) return r;
	return r.with_value(std::move(*out));
}

} // namespace idni::format::iri

#endif // __IDNI__PARSER__FORMAT__IRI_IRI_IDNA_H__
