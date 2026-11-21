// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__LINE_BREAK_H__
#define __IDNI__PARSER__UTILITY__LINE_BREAK_H__

#include <cstddef>
#include <optional>
#include <string_view>

namespace idni {

/// The offset of the first CR, LF or NUL byte of @p line, or nullopt.
inline std::optional<std::size_t> line_break_offset(std::string_view line) {
	const std::size_t i =
		line.find_first_of(std::string_view("\r\n\0", 3));
	if (i == std::string_view::npos) return std::nullopt;
	return i;
}

/// True when byte @p c can join a line of @p size bytes under @p limit.
/// One CR more can join a full line, because a CR LF end is no line byte.
inline bool line_byte_fits(std::size_t size, std::size_t limit, char c)
	noexcept
{
	return size < limit || (size == limit && c == '\r');
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__LINE_BREAK_H__
