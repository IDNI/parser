// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__UTF8_OFFSETS_H__
#define __IDNI__PARSER__UTILITY__UTF8_OFFSETS_H__

#include <cstddef>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "characters.h"

namespace idni {

/// The byte offset of each code point position of a UTF-8 text, from one
/// walk of the text. A lookup reads the stored offsets only.
class utf8_offsets {
public:
	/// The walk follows the steps of utf8_to_u32_conv: the lead byte gives
	/// the length, and only continuation bytes follow it. So a position
	/// of a UTF-8 parse is a position here, also for a bad byte.
	explicit utf8_offsets(std::string_view text) {
		starts_.reserve(text.size() + 1);
		std::size_t i = 0;
		while (i < text.size()) {
			starts_.push_back(i);
			const std::size_t len = utf8_sequence_length(
				static_cast<utf8char>(text[i]));
			++i;
			for (std::size_t k = 1; k < len && i < text.size()
				&& (static_cast<unsigned char>(text[i]) & 0xC0)
					== 0x80; ++k) ++i;
		}
		starts_.push_back(text.size());
	}

	/// The count of code point positions.
	std::size_t size() const { return starts_.size() - 1; }

	/// The byte offset of position @p pos. size() gives the text length.
	std::optional<std::size_t> byte_of(std::size_t pos) const {
		if (pos >= starts_.size()) return std::nullopt;
		return starts_[pos];
	}

	/// The bytes [first, second) of the code point positions [from, to).
	std::optional<std::pair<std::size_t, std::size_t>> byte_span(
		std::size_t from, std::size_t to) const
	{
		if (from > to || to > size()) return std::nullopt;
		return std::pair{ starts_[from], starts_[to] };
	}

private:
	std::vector<std::size_t> starts_;
};

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__UTF8_OFFSETS_H__
