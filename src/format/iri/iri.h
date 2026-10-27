// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__IRI_H__
#define __IDNI__PARSER__FORMAT__IRI_H__

#include <string>
#include <string_view>
#include <vector>

#include "../../utility/bidi_class.h"
#include "../../utility/characters.h"
#include "../../utility/diagnostics.h"
#include "../../utility/tree.h"
#include "../../parser_strings.h"
#include "iri_parser.generated.h"

namespace idni::format::iri {

/// True when the whole of @p text is the rule iri of RFC 3987: an IRI with a
/// scheme. The bidi rules are no part of this check, see bidi_ok. It uses the
/// shared IRI parser, so only one thread may call it at a time.
bool is_iri(std::string_view text);

/// True when @p text is an IRI and each byte of it is ASCII, so the text is
/// a URI of RFC 3986. A percent triplet is syntax, so its octets need not
/// form UTF-8. The same thread rule applies as for is_iri.
bool is_uri(std::string_view text);

/// Checks the bidi rules of RFC 3987 section 4.2 on each component of @p text
/// one by one, and gives one error for each failed rule (docs/iri.md). The
/// same thread rule applies as for is_iri.
diagnostics::result<void> bidi_ok(std::string_view text);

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

// One component of RFC 3987 section 4.2, with the name of its rule.
struct bidi_component {
	std::string_view name;
	std::u32string text;
};

// The parse of the whole @p text from the rule iri. @p visit gets the
// shaped tree while the result lives.
template <typename F>
bool parse_iri(std::string_view text, F&& visit) {
	if (has_bidi_format(text)) return false;
	auto& p = iri_parser::instance();
	iri_parser::parse_options po;
	po.start = iri_parser::iri;
	po.max_length = 0;
	auto r = p.parse(text.data(), text.size(), po);
	if (!r.found) return false;
	visit(r.get_shaped_tree2());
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

// The components of the shaped tree @p root, in source order.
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

} // namespace detail

inline bool is_iri(std::string_view text) {
	return detail::parse_iri(text, [](tref) {});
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

} // namespace idni::format::iri

#endif // __IDNI__PARSER__FORMAT__IRI_H__
