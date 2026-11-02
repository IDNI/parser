// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__HEX_H__
#define __IDNI__PARSER__UTILITY__HEX_H__

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace idni {

inline constexpr std::string_view hex_digits = "0123456789abcdef";
inline constexpr std::string_view hex_digits_upper = "0123456789ABCDEF";

/// Appends two lowercase hex digits for each byte of @p bytes to @p out.
/// @p out is a container with push_back(char), for example std::string or
/// secret_bytes_sink, so a secret needs no std::string on the way.
template <typename Out>
void append_hex(Out& out, std::span<const std::byte> bytes) {
	for (const std::byte b : bytes) {
		const auto v = std::to_integer<size_t>(b);
		out.push_back(hex_digits[v >> 4]);
		out.push_back(hex_digits[v & 0xF]);
	}
}

/// Appends the lowest @p width hex digits of @p v to @p out, the high digit
/// first. A width above 16 gives leading zeros.
template <typename Out>
void append_hex(Out& out, uint64_t v, size_t width, bool upper = false) {
	const std::string_view digits = upper ? hex_digits_upper : hex_digits;
	for (size_t i = width; i-- != 0;)
		out.push_back(i < 16 ? digits[(v >> (4 * i)) & 0xF] : '0');
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__HEX_H__
