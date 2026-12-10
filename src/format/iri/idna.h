// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__IRI_IDNA_H__
#define __IDNI__PARSER__FORMAT__IRI_IDNA_H__

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "../../utility/bidi_class.h"
#include "../../utility/characters.h"
#include "../../utility/diagnostics.h"
#include "../../utility/idna_mapping.h"
#include "../../utility/joining_type.h"
#include "../../utility/unicode_normalization.h"
#include "../../utility/unicode_properties.h"
#include "../../parser_strings.h"
#include "punycode.h"

/// The domain name processing of UTS #46 with the profile of the WHATWG URL
/// standard: nontransitional, CheckBidi and CheckJoiners on, CheckHyphens,
/// UseSTD3ASCIIRules and VerifyDnsLength off, IgnoreInvalidPunycode off.
namespace idni::format::iri::idna {

/// ToUnicode of UTS #46 section 4.3 for the UTF-8 @p domain. Each failed
/// check is one error with the UTS #46 code in the label rule, and the
/// Unicode form of the whole domain in the label value.
diagnostics::result<std::string> to_unicode(std::string_view domain);

/// ToASCII of UTS #46 section 4.2 for the UTF-8 @p domain, with the errors
/// of to_unicode. Each label with a non-ASCII code point gets "xn--".
diagnostics::result<std::string> to_ascii(std::string_view domain);

namespace detail {

inline constexpr std::string_view ace_prefix = "xn--";
inline constexpr char32_t zwnj = 0x200C;
inline constexpr char32_t zwj = 0x200D;
inline constexpr uint8_t virama = 9;

inline constexpr std::string_view xn_non_ascii =
	"an xn-- label has a non-ASCII code point";
inline constexpr std::string_view xn_bad_punycode =
	"an xn-- label has no valid punycode";
inline constexpr std::string_view xn_not_canonical =
	"an xn-- label is not the punycode of its result";
inline constexpr std::string_view xn_empty_or_ascii =
	"an xn-- label gives an empty or an ASCII label";
inline constexpr std::string_view label_not_nfc = "a label is not in NFC";
inline constexpr std::string_view label_xn_prefix =
	"a label starts with xn--";
inline constexpr std::string_view label_full_stop =
	"a label has a full stop";
inline constexpr std::string_view label_mark_start =
	"a label starts with a combining mark";
inline constexpr std::string_view label_status =
	"a label has a code point that is not valid";
inline constexpr std::string_view joiner_zwnj =
	"a ZERO WIDTH NON-JOINER breaks the ContextJ rule";
inline constexpr std::string_view joiner_zwj =
	"a ZERO WIDTH JOINER breaks the ContextJ rule";
inline constexpr std::string_view bidi_rule =
	"a label breaks a bidi rule of RFC 5893 section 2";
inline constexpr std::string_view punycode_failed =
	"a label has no punycode form";

struct label_error {
	std::string_view rule;
	std::string_view message;
	size_t label;
};

struct processed {
	std::vector<std::u32string> labels;
	std::vector<label_error> errors;
};

inline std::u32string nfc(const std::u32string& text) {
	auto r = charclasses::unicode::to_nfc(to_std_string(text));
	// A text of Unicode scalar values is valid UTF-8, so no error comes.
	return r.has_value() ? to_u32string(r.value()) : text;
}

inline bool is_ascii(std::u32string_view label) {
	for (char32_t cp : label) if (cp > 0x7F) return false;
	return true;
}

inline bool starts_with_ace(std::u32string_view label) {
	return label.size() >= 4 && label[0] == U'x' && label[1] == U'n'
		&& label[2] == U'-' && label[3] == U'-';
}

// ContextJ of RFC 5892 appendix A.1 and A.2.
inline void check_joiners(const std::u32string& label, size_t index,
	std::vector<label_error>& errors)
{
	using charclasses::unicode::combining_class;
	using charclasses::unicode::joining_type;
	using charclasses::unicode::joining_type_of;
	for (size_t i = 0; i < label.size(); ++i) {
		if (label[i] != zwnj && label[i] != zwj) continue;
		if (i > 0 && combining_class(label[i - 1]) == virama) continue;
		if (label[i] == zwj) {
			errors.push_back({ "C2", joiner_zwj, index });
			continue;
		}
		bool before = false, after = false;
		for (size_t j = i; j-- > 0; ) {
			const joining_type t = joining_type_of(label[j]);
			if (t == joining_type::T) continue;
			before = t == joining_type::L || t == joining_type::D;
			break;
		}
		for (size_t j = i + 1; j < label.size(); ++j) {
			const joining_type t = joining_type_of(label[j]);
			if (t == joining_type::T) continue;
			after = t == joining_type::R || t == joining_type::D;
			break;
		}
		if (!before || !after)
			errors.push_back({ "C1", joiner_zwnj, index });
	}
}

inline bool has_rtl(std::u32string_view label) {
	using charclasses::unicode::bidi_class;
	for (char32_t cp : label) {
		const bidi_class c = charclasses::unicode::bidi_class_of(cp);
		if (c == bidi_class::R || c == bidi_class::AL || c == bidi_class::AN)
			return true;
	}
	return false;
}

// The six rules of RFC 5893 section 2 for a non-empty label.
inline void check_bidi(std::u32string_view label, size_t index,
	std::vector<label_error>& errors)
{
	using charclasses::unicode::bidi_class;
	using charclasses::unicode::bidi_class_of;
	using bc = bidi_class;
	auto in = [](bc c, std::initializer_list<bc> set) {
		for (bc s : set) if (c == s) return true;
		return false;
	};
	const bc first = bidi_class_of(label.front());
	if (!in(first, { bc::L, bc::R, bc::AL }))
		errors.push_back({ "B1", bidi_rule, index });
	size_t end = label.size();
	while (end > 0 && bidi_class_of(label[end - 1]) == bc::NSM) --end;
	const bc last = end > 0 ? bidi_class_of(label[end - 1]) : bc::NSM;
	if (in(first, { bc::R, bc::AL })) {
		bool en = false, an = false;
		for (char32_t cp : label) {
			const bc c = bidi_class_of(cp);
			if (!in(c, { bc::R, bc::AL, bc::AN, bc::EN, bc::ES, bc::CS,
				bc::ET, bc::ON, bc::BN, bc::NSM }))
			{
				errors.push_back({ "B2", bidi_rule, index });
				break;
			}
			en = en || c == bc::EN;
			an = an || c == bc::AN;
		}
		if (!in(last, { bc::R, bc::AL, bc::EN, bc::AN }))
			errors.push_back({ "B3", bidi_rule, index });
		if (en && an) errors.push_back({ "B4", bidi_rule, index });
		return;
	}
	for (char32_t cp : label)
		if (!in(bidi_class_of(cp), { bc::L, bc::EN, bc::ES, bc::CS, bc::ET,
			bc::ON, bc::BN, bc::NSM }))
		{
			errors.push_back({ "B5", bidi_rule, index });
			break;
		}
	if (!in(last, { bc::L, bc::EN }))
		errors.push_back({ "B6", bidi_rule, index });
}

// The validity criteria of UTS #46 section 4.1 for a non-empty label,
// except CheckBidi, which needs all labels.
inline void check_label(const std::u32string& label, size_t index,
	std::vector<label_error>& errors)
{
	using charclasses::unicode::idna_status;
	if (nfc(label) != label)
		errors.push_back({ "V1", label_not_nfc, index });
	if (starts_with_ace(label))
		errors.push_back({ "V4", label_xn_prefix, index });
	if (label.find(U'.') != std::u32string::npos)
		errors.push_back({ "V5", label_full_stop, index });
	if (charclasses::unicode::is_mark(label.front()))
		errors.push_back({ "V6", label_mark_start, index });
	for (char32_t cp : label) {
		const idna_status s = charclasses::unicode::idna_mapping_of(cp).status;
		if (s != idna_status::valid && s != idna_status::deviation) {
			errors.push_back({ "V7", label_status, index });
			break;
		}
	}
	check_joiners(label, index, errors);
}

// The Convert step of UTS #46 section 4 for a label that starts with
// "xn--". It gives the message of its error, or an empty view.
inline std::string_view convert_ace_label(std::u32string& label) {
	if (!is_ascii(label)) return xn_non_ascii;
	const std::string ascii = to_std_string(label.substr(4));
	auto decoded = punycode::decode(ascii);
	if (!decoded.has_value()) return xn_bad_punycode;
	// RFC 3492 decodes the digits of either case to the same label.
	auto again = punycode::encode(decoded.value());
	if (!again.has_value() || again.value() != ascii)
		return xn_not_canonical;
	label = std::move(decoded.value());
	if (label.empty() || is_ascii(label)) return xn_empty_or_ascii;
	return {};
}

// The steps Map, Normalize, Break and Convert/Validate of UTS #46 section 4.
inline processed process(std::u32string_view domain) {
	using charclasses::unicode::idna_status;
	std::u32string mapped;
	for (char32_t cp : domain) {
		const auto m = charclasses::unicode::idna_mapping_of(cp);
		if (m.status == idna_status::ignored) continue;
		if (m.status == idna_status::mapped) mapped += m.mapping;
		else mapped.push_back(cp);
	}
	const std::u32string text = nfc(mapped);
	processed out;
	for (size_t start = 0;;) {
		const size_t dot = text.find(U'.', start);
		out.labels.emplace_back(text.substr(start, dot == std::u32string::npos
			? std::u32string::npos : dot - start));
		if (dot == std::u32string::npos) break;
		start = dot + 1;
	}
	for (size_t i = 0; i < out.labels.size(); ++i) {
		std::u32string& label = out.labels[i];
		if (starts_with_ace(label)) {
			const std::string_view error = convert_ace_label(label);
			if (!error.empty()) {
				out.errors.push_back({ "P4", error, i });
				if (error != xn_empty_or_ascii) continue;
			}
		}
		if (!label.empty()) check_label(label, i, out.errors);
	}
	bool bidi_domain = false;
	for (const auto& label : out.labels)
		bidi_domain = bidi_domain || has_rtl(label);
	if (bidi_domain)
		for (size_t i = 0; i < out.labels.size(); ++i)
			if (!out.labels[i].empty())
				check_bidi(out.labels[i], i, out.errors);
	return out;
}

inline std::string join(const std::vector<std::u32string>& labels) {
	std::u32string text;
	for (size_t i = 0; i < labels.size(); ++i) {
		if (i > 0) text.push_back(U'.');
		text += labels[i];
	}
	return to_std_string(text);
}

// The code points of the UTF-8 @p text, or code::invalid_utf8.
inline diagnostics::result<std::u32string> decode_utf8(std::string_view text) {
	using label = parser_strings::label;
	diagnostics::result<std::u32string> r;
	std::u32string out;
	const auto* p = reinterpret_cast<const utf8char*>(text.data());
	for (size_t i = 0; i < text.size(); ) {
		char32_t cp;
		const size_t n = peek_codepoint(p + i, text.size() - i, cp);
		if (n == 0 || n == static_cast<size_t>(-1))
			return r.with_error(diagnostics::code::invalid_utf8,
				parser_strings::messages::escape_invalid_utf8,
				{ { label::offset, i } });
		out.push_back(cp);
		i += n;
	}
	return r.with_value(std::move(out));
}

template <typename T>
diagnostics::result<T> processing_errors(const processed& p) {
	using label = parser_strings::label;
	diagnostics::result<T> r;
	const std::string unicode = join(p.labels);
	for (const auto& e : p.errors) {
		const std::string text = to_std_string(p.labels[e.label]);
		r.error(diagnostics::code::invalid_argument, e.message,
			{ { label::rule, e.rule }, { label::index, e.label },
			  { label::component, text }, { label::value, unicode } });
	}
	return r;
}

} // namespace detail

inline diagnostics::result<std::string> to_unicode(std::string_view domain) {
	diagnostics::result<std::string> r;
	auto cps = r.merge_take(detail::decode_utf8(domain));
	if (!cps) return r;
	const detail::processed p = detail::process(*cps);
	if (!p.errors.empty())
		return detail::processing_errors<std::string>(p);
	return r.with_value(detail::join(p.labels));
}

inline diagnostics::result<std::string> to_ascii(std::string_view domain) {
	using label = parser_strings::label;
	diagnostics::result<std::string> r;
	auto cps = r.merge_take(detail::decode_utf8(domain));
	if (!cps) return r;
	const detail::processed p = detail::process(*cps);
	if (!p.errors.empty())
		return detail::processing_errors<std::string>(p);
	std::string out;
	for (size_t i = 0; i < p.labels.size(); ++i) {
		if (i > 0) out.push_back('.');
		if (detail::is_ascii(p.labels[i])) {
			out += to_std_string(p.labels[i]);
			continue;
		}
		auto encoded = punycode::encode(p.labels[i]);
		if (!encoded.has_value())
			return r.with_error(diagnostics::code::invalid_argument,
				detail::punycode_failed,
				{ { label::rule, std::string_view("A3") },
				  { label::index, i } });
		out += detail::ace_prefix;
		out += encoded.value();
	}
	return r.with_value(std::move(out));
}

} // namespace idni::format::iri::idna

#endif // __IDNI__PARSER__FORMAT__IRI_IDNA_H__
