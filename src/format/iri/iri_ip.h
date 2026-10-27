// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__IRI_IP_H__
#define __IDNI__PARSER__FORMAT__IRI_IP_H__

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "../../utility/diagnostics.h"
#include "../../utility/tree.h"
#include "../../parser_strings.h"
#include "iri_parser.generated.h"

namespace idni::format::iri {

/// The 4 bytes of the IPv4 address @p text, the rule ipv4address of
/// RFC 3986. It uses the shared IRI parser, so only one thread may call it
/// at a time. docs/iri.md gives the errors.
diagnostics::result<std::array<uint8_t, 4>> ipv4_bytes(std::string_view text);

/// The 16 bytes of the IPv6 address @p text, the rule ipv6address of
/// RFC 3986, in network order. It uses the shared IRI parser, so only one
/// thread may call it at a time. docs/iri.md gives the errors.
diagnostics::result<std::array<uint8_t, 16>> ipv6_bytes(
	std::string_view text);

namespace detail {

inline constexpr std::string_view not_ipv4 = "not an IPv4 address";
inline constexpr std::string_view not_ipv6 = "not an IPv6 address";

// The longest texts of the rules: 255.255.255.255 and
// ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.255.
inline constexpr size_t max_ipv4_text = 15;
inline constexpr size_t max_ipv6_text = 45;

// A text longer than @p limit is no address, so it gets no parse, and the
// error names only its size.
template <typename R>
R too_long(size_t size, size_t limit, std::string_view message) {
	R r;
	return r.with_error(diagnostics::code::invalid_argument, message,
		{ { parser_strings::label::size, size },
		  { parser_strings::label::limit, limit } });
}

// One h16 group or one dec_octet of an address, with its start in the text.
struct ip_piece {
	size_t at = 0;
	bool octet = false;
	uint32_t value = 0;
};

// The pieces of the parse of @p text from @p start, in source order, or
// nothing when the whole text is not that rule.
inline bool ip_pieces(std::string_view text, size_t start,
	std::vector<ip_piece>& out)
{
	using pnode = iri_parser::pnode;
	auto& p = iri_parser::instance();
	iri_parser::parse_options po;
	po.start = start;
	auto r = p.parse(text.data(), text.size(), po);
	if (!r.found) return false;
	bool ok = true;
	auto visit = [&out, &ok](tref n) {
		const auto& t = iri_parser::tree::get(n);
		const bool h16 = t.is(iri_parser::h16);
		if (!h16 && !t.is(iri_parser::dec_octet)) return true;
		const std::string digits = t.get_terminals();
		// the grammar allows 4 hex digits or 3 decimal digits, so the
		// steps cannot overflow, and a value is checked against its limit
		uint32_t v = 0;
		for (char c : digits) {
			const uint32_t d = c >= '0' && c <= '9'
				? static_cast<uint32_t>(c - '0')
				: c >= 'a' && c <= 'f'
				? static_cast<uint32_t>(c - 'a' + 10)
				: static_cast<uint32_t>(c - 'A' + 10);
			v = v * (h16 ? 16u : 10u) + d;
		}
		if (digits.empty() || digits.size() > (h16 ? 4u : 3u)
			|| v > (h16 ? 0xFFFFu : 0xFFu)) ok = false;
		out.push_back({ t.value.second[0], !h16, v });
		return false;
	};
	pre_order<pnode>(r.get_shaped_tree2()).visit(visit);
	return ok;
}

} // namespace detail

inline diagnostics::result<std::array<uint8_t, 4>> ipv4_bytes(
	std::string_view text)
{
	using result = diagnostics::result<std::array<uint8_t, 4>>;
	if (text.size() > detail::max_ipv4_text)
		return detail::too_long<result>(text.size(),
			detail::max_ipv4_text, detail::not_ipv4);
	result r;
	std::vector<detail::ip_piece> pieces;
	if (!detail::ip_pieces(text, iri_parser::ipv4address, pieces)
		|| pieces.size() != 4)
			return r.with_error(diagnostics::code::invalid_argument,
				detail::not_ipv4, { { parser_strings::label::value,
					text } });
	std::array<uint8_t, 4> bytes{};
	for (size_t i = 0; i != 4; ++i)
		bytes[i] = static_cast<uint8_t>(pieces[i].value);
	return r.with_value(bytes);
}

inline diagnostics::result<std::array<uint8_t, 16>> ipv6_bytes(
	std::string_view text)
{
	using result = diagnostics::result<std::array<uint8_t, 16>>;
	if (text.size() > detail::max_ipv6_text)
		return detail::too_long<result>(text.size(),
			detail::max_ipv6_text, detail::not_ipv6);
	result r;
	auto fail = [&r, text] {
		return r.with_error(diagnostics::code::invalid_argument,
			detail::not_ipv6, { { parser_strings::label::value, text } });
	};
	std::vector<detail::ip_piece> pieces;
	if (!detail::ip_pieces(text, iri_parser::ipv6address, pieces))
		return fail();
	// a dotted tail of 4 octets is the last two groups
	struct word { size_t at; uint32_t value; };
	std::vector<word> words;
	for (size_t i = 0; i != pieces.size(); ++i) {
		if (!pieces[i].octet) {
			words.push_back({ pieces[i].at, pieces[i].value });
			continue;
		}
		if (i + 4 != pieces.size()) return fail();
		words.push_back({ pieces[i].at,
			(pieces[i].value << 8) | pieces[i + 1].value });
		words.push_back({ pieces[i].at,
			(pieces[i + 2].value << 8) | pieces[i + 3].value });
		break;
	}
	// a parsed ipv6address is ASCII, so a byte offset is a code point one
	const size_t gap = text.find("::");
	const bool compressed = gap != std::string_view::npos;
	if (compressed ? words.size() > 7 : words.size() != 8) return fail();
	std::array<uint16_t, 8> groups{};
	size_t before = 0;
	if (compressed) while (before != words.size()
		&& words[before].at < gap) ++before;
	for (size_t i = 0; i != before; ++i)
		groups[i] = static_cast<uint16_t>(words[i].value);
	for (size_t i = before, g = 8 - (words.size() - before);
		i != words.size(); ++i, ++g)
			groups[g] = static_cast<uint16_t>(words[i].value);
	std::array<uint8_t, 16> bytes{};
	for (size_t i = 0; i != 8; ++i) {
		bytes[2 * i] = static_cast<uint8_t>(groups[i] >> 8);
		bytes[2 * i + 1] = static_cast<uint8_t>(groups[i] & 0xFF);
	}
	return r.with_value(bytes);
}

} // namespace idni::format::iri

#endif // __IDNI__PARSER__FORMAT__IRI_IP_H__
