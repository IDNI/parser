// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__UNICODE_NORMALIZATION_TMPL_H__
#define __IDNI__PARSER__UTILITY__UNICODE_NORMALIZATION_TMPL_H__

#include "unicode_normalization.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "characters.h"
#include "secret_bytes.h"
#include "../parser_strings.h"

namespace idni::charclasses::unicode {

inline uint8_t combining_class(char32_t cp) {
	if (cp > 0x10FFFF) return 0;
	return tables::ccc_stage2[static_cast<size_t>(
		tables::ccc_stage1[cp >> 8]) * 256 + (cp & 0xFF)];
}

namespace detail {

inline constexpr char32_t hangul_s_base = 0xAC00;
inline constexpr char32_t hangul_l_base = 0x1100;
inline constexpr char32_t hangul_v_base = 0x1161;
inline constexpr char32_t hangul_t_base = 0x11A7;
inline constexpr char32_t hangul_l_count = 19;
inline constexpr char32_t hangul_v_count = 21;
inline constexpr char32_t hangul_t_count = 28;
inline constexpr char32_t hangul_n_count = hangul_v_count * hangul_t_count;
inline constexpr char32_t hangul_s_count = hangul_l_count * hangul_n_count;

inline bool hangul_syllable(char32_t cp) {
	return cp >= hangul_s_base && cp < hangul_s_base + hangul_s_count;
}

inline size_t canonical_decompose(char32_t cp, char32_t (&out)[4]) {
	if (hangul_syllable(cp)) {
		const char32_t sindex = cp - hangul_s_base;
		out[0] = hangul_l_base + sindex / hangul_n_count;
		out[1] = hangul_v_base
			+ (sindex % hangul_n_count) / hangul_t_count;
		out[2] = hangul_t_base + sindex % hangul_t_count;
		return out[2] == hangul_t_base ? 2 : 3;
	}
	const size_t index = tables::decomp_stage2[static_cast<size_t>(
		tables::decomp_stage1[cp >> 8]) * 256 + (cp & 0xFF)];
	if (index == 0) {
		out[0] = cp;
		return 1;
	}
	const uint32_t* row = tables::decomp_full + (index - 1) * 6;
	const size_t len = row[1];
	for (size_t i = 0; i < len; ++i)
		out[i] = static_cast<char32_t>(row[2 + i]);
	return len;
}

inline std::optional<char32_t> hangul_compose(char32_t l, char32_t v,
		char32_t t = 0) {
	if (l < hangul_l_base || l >= hangul_l_base + hangul_l_count
			|| v < hangul_v_base || v >= hangul_v_base + hangul_v_count)
		return std::nullopt;
	if (t != 0) {
		if (t <= hangul_t_base || t >= hangul_t_base + hangul_t_count)
			return std::nullopt;
		return hangul_s_base + ((l - hangul_l_base) * hangul_v_count
			+ (v - hangul_v_base)) * hangul_t_count + (t - hangul_t_base);
	}
	return hangul_s_base + (l - hangul_l_base) * hangul_n_count
		+ (v - hangul_v_base) * hangul_t_count;
}

inline std::optional<char32_t> table_compose(char32_t a, char32_t b) {
	constexpr size_t n = sizeof(tables::compose_triples) / (3 * sizeof(uint32_t));
	size_t lo = 0, hi = n;
	while (lo < hi) {
		const size_t mid = lo + (hi - lo) / 2;
		const uint32_t* t = tables::compose_triples + mid * 3;
		if (t[0] < static_cast<uint32_t>(a)
				|| (t[0] == static_cast<uint32_t>(a)
					&& t[1] < static_cast<uint32_t>(b))) {
			lo = mid + 1;
			continue;
		}
		hi = mid;
	}
	if (lo >= n) return std::nullopt;
	const uint32_t* t = tables::compose_triples + lo * 3;
	if (t[0] == static_cast<uint32_t>(a) && t[1] == static_cast<uint32_t>(b))
		return static_cast<char32_t>(t[2]);
	return std::nullopt;
}

inline std::optional<char32_t> compose_pair(char32_t a, char32_t b) {
	if (a >= hangul_l_base && a < hangul_l_base + hangul_l_count
			&& b >= hangul_v_base && b < hangul_v_base + hangul_v_count) {
		if (auto r = hangul_compose(a, b)) return r;
	}
	if (hangul_syllable(a) && b > hangul_t_base
			&& b < hangul_t_base + hangul_t_count) {
		const char32_t sindex = a - hangul_s_base;
		if (sindex % hangul_t_count == 0) {
			const char32_t l = hangul_l_base + sindex / hangul_n_count;
			const char32_t v = hangul_v_base
				+ (sindex % hangul_n_count) / hangul_t_count;
			if (auto r = hangul_compose(l, v, b)) return r;
		}
	}
	return table_compose(a, b);
}

// The allocator wipes storage before each release, including reallocation.
template <typename T>
struct nfc_allocator {
	using value_type = T;
	nfc_allocator() = default;
	template <typename U>
	nfc_allocator(const nfc_allocator<U>&) noexcept {}

	T* allocate(size_t n) { return std::allocator<T>{}.allocate(n); }
	void deallocate(T* p, size_t n) noexcept {
		wipe(reinterpret_cast<std::byte*>(p), n * sizeof(T));
		std::allocator<T>{}.deallocate(p, n);
	}
	template <typename U>
	bool operator==(const nfc_allocator<U>&) const noexcept { return true; }
};

using nfc_segment = std::vector<char32_t, nfc_allocator<char32_t>>;

struct nfc_counts {
	size_t next[256]{};
	~nfc_counts() {
		wipe(reinterpret_cast<std::byte*>(next), sizeof(next));
	}
};

inline void canonical_order(nfc_segment& seq, nfc_segment& scratch) {
	for (size_t first = 0; first < seq.size(); ) {
		while (first < seq.size() && combining_class(seq[first]) == 0)
			++first;
		size_t last = first;
		while (last < seq.size() && combining_class(seq[last]) != 0)
			++last;
		if (last - first > 1) {
			nfc_counts counts;
			for (size_t i = first; i < last; ++i)
				++counts.next[combining_class(seq[i])];
			size_t offset = 0;
			for (auto& count : counts.next) {
				const size_t length = count;
				count = offset;
				offset += length;
			}
			scratch.resize(last - first);
			// Preserve the input order of marks with equal classes.
			for (size_t i = first; i < last; ++i)
				scratch[counts.next[combining_class(seq[i])]++] = seq[i];
			for (size_t i = first; i < last; ++i)
				seq[i] = scratch[i - first];
			wipe(reinterpret_cast<std::byte*>(scratch.data()),
				scratch.size() * sizeof(char32_t));
			scratch.clear();
		}
		first = last;
	}
}

inline void canonical_compose(nfc_segment& seq) {
	if (seq.empty() || combining_class(seq[0]) != 0) return;
	size_t written = 1;
	uint8_t last_cc = 0;
	for (size_t i = 1; i < seq.size(); ++i) {
		const char32_t cp = seq[i];
		const uint8_t cc = combining_class(cp);
		if (last_cc == 0 || last_cc < cc) {
			if (auto composite = compose_pair(seq[0], cp)) {
				seq[0] = *composite;
				continue;
			}
		}
		seq[written++] = cp;
		last_cc = cc;
	}
	seq.resize(written);
}

struct nfc_scratch {
	char32_t decoded = 0;
	char32_t decomposition[4]{};
	utf8char encoded[4]{};
	~nfc_scratch() {
		wipe(reinterpret_cast<std::byte*>(&decoded), sizeof(decoded));
		wipe(reinterpret_cast<std::byte*>(decomposition), sizeof(decomposition));
		wipe(reinterpret_cast<std::byte*>(encoded), sizeof(encoded));
	}
};

inline diagnostics::result<void> normalize_utf8_to_nfc(
		std::string_view in, auto&& emit_byte) {
	using label = parser_strings::label;
	diagnostics::result<void> r;
	nfc_scratch scratch;
	nfc_segment segment;
	nfc_segment ordering;
	size_t segment_high_water = 0;
	const auto* p = reinterpret_cast<const utf8char*>(in.data());
	// Check the complete input before any output.
	for (size_t i = 0; i < in.size(); ) {
		const size_t n = peek_codepoint(p + i, in.size() - i, scratch.decoded);
		if (n == 0 || n == static_cast<size_t>(-1))
			return r.with_error(diagnostics::code::invalid_utf8,
				parser_strings::messages::escape_invalid_utf8,
				{ { label::offset, i } });
		i += n;
	}
	const auto finish = [&] {
		canonical_order(segment, ordering);
		if (segment_high_water < segment.size())
			segment_high_water = segment.size();
		canonical_compose(segment);
	};
	const auto emit_segment = [&] {
		for (char32_t cp : segment) {
			const size_t n = emit_codepoint(cp, scratch.encoded);
			for (size_t k = 0; k < n; ++k)
				emit_byte(static_cast<char>(scratch.encoded[k]));
		}
		wipe(reinterpret_cast<std::byte*>(segment.data()),
			segment_high_water * sizeof(char32_t));
		segment_high_water = 0;
		segment.clear();
	};
	for (size_t i = 0; i < in.size(); ) {
		i += peek_codepoint(p + i, in.size() - i, scratch.decoded);
		const size_t n = canonical_decompose(scratch.decoded, scratch.decomposition);
		for (size_t k = 0; k < n; ++k) {
			const char32_t cp = scratch.decomposition[k];
			// Keep the segment while the next starter can compose with it.
			if (combining_class(cp) == 0 && !segment.empty()) {
				finish();
				if (segment.size() == 1) {
					if (auto composite = compose_pair(segment[0], cp)) {
						segment[0] = *composite;
						continue;
					}
				}
				emit_segment();
			}
			if (segment_high_water < segment.size() + 1)
				segment_high_water = segment.size() + 1;
			segment.push_back(cp);
		}
	}
	finish();
	emit_segment();
	return r;
}

} // namespace detail

template <typename Out>
	requires requires(Out&& o, char c) { o(c); }
inline diagnostics::result<void> to_nfc(std::string_view in, Out&& out) {
	return detail::normalize_utf8_to_nfc(in, [&](char c) { out(c); });
}

inline diagnostics::result<std::string> to_nfc(std::string_view in) {
	diagnostics::result<std::string> r;
	std::string text;
	auto append = [&](char c) { text.push_back(c); };
	if (!r.merge_ok(to_nfc(in, append))) return r;
	return r.with_value(std::move(text));
}

} // namespace idni::charclasses::unicode

#endif // __IDNI__PARSER__UTILITY__UNICODE_NORMALIZATION_TMPL_H__
