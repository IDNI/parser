// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__TEXT_POSITION_H__
#define __IDNI__PARSER__UTILITY__TEXT_POSITION_H__

#include <algorithm>
#include <cstddef>
#include <type_traits>
#include <vector>

namespace idni {

/// The line and the column of a position, both from 1, and the position
/// where that line starts. The column counts the units of the text.
struct text_position {
	std::size_t line = 1;
	std::size_t col = 1;
	std::size_t line_start = 0;
};

/// The start of each line of the first @p size units, where @p at gives
/// the unit at a position. A line starts after each '\n', so the '\r' of
/// a "\r\n" end stays on the line before.
template <typename At>
std::vector<std::size_t> line_starts(At&& at, std::size_t size) {
	std::vector<std::size_t> starts{ 0 };
	for (std::size_t i = 0; i != size; ++i) {
		using unit = std::remove_cvref_t<decltype(at(i))>;
		if (at(i) == static_cast<unit>('\n')) starts.push_back(i + 1);
	}
	return starts;
}

/// The position of @p pos in a text whose line starts are @p starts.
inline text_position position_in(const std::vector<std::size_t>& starts,
	std::size_t pos)
{
	const auto it = std::upper_bound(starts.begin(), starts.end(), pos);
	const std::size_t line = static_cast<std::size_t>(it - starts.begin());
	const std::size_t start = starts[line - 1];
	return { line, pos - start + 1, start };
}

/// The position of @p pos, from the units before it only.
template <typename At>
text_position position_at(At&& at, std::size_t pos) {
	return position_in(line_starts(at, pos), pos);
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__TEXT_POSITION_H__
