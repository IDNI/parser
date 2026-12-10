// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__IRI_PUNYCODE_H__
#define __IDNI__PARSER__FORMAT__IRI_PUNYCODE_H__

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "../../utility/diagnostics.h"
#include "../../parser_strings.h"

// The code follows the sample code of RFC 3492 appendix C, under the license
// of its author. NOTICE.txt holds that license and the notice of the RFC.

/// Punycode of RFC 3492 with the parameters of its section 5. The functions
/// work on one label without the ACE prefix "xn--".
namespace idni::format::iri::punycode {

/// The ASCII form of @p label, with lower case digits. A value that is no
/// Unicode scalar value is code::invalid_argument. A delta above 32 bits is
/// code::out_of_range, as RFC 3492 section 6.4 says.
diagnostics::result<std::string> encode(std::u32string_view label);

/// The code points of the ASCII form @p text, with digits of either case.
/// A bad byte or a result that is no Unicode scalar value is
/// code::invalid_argument. A value above 32 bits is code::out_of_range.
diagnostics::result<std::u32string> decode(std::string_view text);

namespace detail {

inline constexpr uint32_t base = 36;
inline constexpr uint32_t tmin = 1;
inline constexpr uint32_t tmax = 26;
inline constexpr uint32_t skew = 38;
inline constexpr uint32_t damp = 700;
inline constexpr uint32_t initial_bias = 72;
inline constexpr uint32_t initial_n = 128;
inline constexpr char delimiter = '-';
inline constexpr uint32_t max_value = std::numeric_limits<uint32_t>::max();

inline constexpr std::string_view overflow = "punycode overflow";
inline constexpr std::string_view not_scalar =
	"punycode value is not a Unicode scalar value";
inline constexpr std::string_view bad_digit = "punycode digit is not valid";
inline constexpr std::string_view cut_number = "punycode number has no end";
inline constexpr std::string_view not_basic =
	"punycode basic part has a non-ASCII byte";

inline bool is_scalar(uint32_t cp) {
	return cp <= 0x10FFFF && (cp < 0xD800 || cp > 0xDFFF);
}

inline uint32_t adapt(uint32_t delta, uint32_t points, bool first) {
	delta = first ? delta / damp : delta / 2;
	delta += delta / points;
	uint32_t k = 0;
	while (delta > ((base - tmin) * tmax) / 2) {
		delta /= base - tmin;
		k += base;
	}
	return k + (base - tmin + 1) * delta / (delta + skew);
}

inline uint32_t threshold(uint32_t k, uint32_t bias) {
	if (k <= bias) return tmin;
	if (k >= bias + tmax) return tmax;
	return k - bias;
}

inline char digit_char(uint32_t d) {
	return static_cast<char>(d < 26 ? 'a' + d : '0' + (d - 26));
}

// The value of a digit, or base for a byte that is no digit.
inline uint32_t digit_value(char c) {
	if (c >= '0' && c <= '9') return static_cast<uint32_t>(c - '0') + 26;
	if (c >= 'A' && c <= 'Z') return static_cast<uint32_t>(c - 'A');
	if (c >= 'a' && c <= 'z') return static_cast<uint32_t>(c - 'a');
	return base;
}

} // namespace detail

inline diagnostics::result<std::string> encode(std::u32string_view label) {
	using lbl = parser_strings::label;
	using namespace detail;
	diagnostics::result<std::string> r;
	std::string out;
	for (size_t i = 0; i < label.size(); ++i) {
		const uint32_t cp = static_cast<uint32_t>(label[i]);
		if (!is_scalar(cp))
			return r.with_error(diagnostics::code::invalid_argument,
				not_scalar, { { lbl::index, i }, { lbl::value, cp } });
		if (cp < initial_n) out.push_back(static_cast<char>(cp));
	}
	if (label.size() > max_value)
		return r.with_error(diagnostics::code::out_of_range, overflow,
			{ { lbl::index, label.size() } });
	const uint32_t basic = static_cast<uint32_t>(out.size());
	const uint32_t total = static_cast<uint32_t>(label.size());
	if (basic > 0) out.push_back(delimiter);
	uint32_t n = initial_n, delta = 0, bias = initial_bias, h = basic;
	while (h < total) {
		uint32_t m = max_value;
		for (char32_t c : label)
			if (static_cast<uint32_t>(c) >= n && static_cast<uint32_t>(c) < m)
				m = static_cast<uint32_t>(c);
		if (m - n > (max_value - delta) / (h + 1))
			return r.with_error(diagnostics::code::out_of_range, overflow,
				{ { lbl::value, m } });
		delta += (m - n) * (h + 1);
		n = m;
		for (char32_t ch : label) {
			const uint32_t c = static_cast<uint32_t>(ch);
			if (c < n && ++delta == 0)
				return r.with_error(diagnostics::code::out_of_range,
					overflow, { { lbl::value, c } });
			if (c != n) continue;
			uint32_t q = delta;
			for (uint32_t k = base;; k += base) {
				const uint32_t t = threshold(k, bias);
				if (q < t) break;
				out.push_back(digit_char(t + (q - t) % (base - t)));
				q = (q - t) / (base - t);
			}
			out.push_back(digit_char(q));
			bias = adapt(delta, h + 1, h == basic);
			delta = 0;
			++h;
		}
		if (++delta == 0)
			return r.with_error(diagnostics::code::out_of_range, overflow,
				{ { lbl::value, n } });
		++n;
	}
	return r.with_value(std::move(out));
}

inline diagnostics::result<std::u32string> decode(std::string_view text) {
	using lbl = parser_strings::label;
	using namespace detail;
	diagnostics::result<std::u32string> r;
	auto fail = [&](diagnostics::code c, std::string_view msg, size_t at) {
		return r.with_error(c, msg,
			{ { lbl::offset, at }, { lbl::value, text } });
	};
	const size_t last = text.rfind(delimiter);
	const size_t basic = last == std::string_view::npos ? 0 : last;
	std::u32string out;
	for (size_t p = 0; p < basic; ++p) {
		if (static_cast<unsigned char>(text[p]) >= 0x80)
			return fail(diagnostics::code::invalid_argument, not_basic, p);
		out.push_back(static_cast<char32_t>(text[p]));
	}
	if (text.size() > max_value)
		return fail(diagnostics::code::out_of_range, overflow, 0);
	uint32_t n = initial_n, i = 0, bias = initial_bias;
	// RFC 3492 section 6.2 skips the delimiter only after a basic code point.
	size_t p = basic > 0 ? last + 1 : 0;
	while (p < text.size()) {
		const uint32_t old_i = i;
		uint32_t w = 1;
		for (uint32_t k = base;; k += base) {
			if (p >= text.size())
				return fail(diagnostics::code::invalid_argument,
					cut_number, p);
			const uint32_t d = digit_value(text[p]);
			if (d >= base)
				return fail(diagnostics::code::invalid_argument,
					bad_digit, p);
			if (d > (max_value - i) / w)
				return fail(diagnostics::code::out_of_range, overflow, p);
			++p;
			i += d * w;
			const uint32_t t = threshold(k, bias);
			if (d < t) break;
			if (w > max_value / (base - t))
				return fail(diagnostics::code::out_of_range, overflow, p);
			w *= base - t;
		}
		const uint32_t points = static_cast<uint32_t>(out.size()) + 1;
		bias = adapt(i - old_i, points, old_i == 0);
		if (i / points > max_value - n)
			return fail(diagnostics::code::out_of_range, overflow, p);
		n += i / points;
		i %= points;
		if (!is_scalar(n))
			return fail(diagnostics::code::invalid_argument, not_scalar, p);
		out.insert(out.begin() + static_cast<std::ptrdiff_t>(i),
			static_cast<char32_t>(n));
		++i;
	}
	return r.with_value(std::move(out));
}

} // namespace idni::format::iri::punycode

#endif // __IDNI__PARSER__FORMAT__IRI_PUNYCODE_H__
