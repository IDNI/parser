// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__LINE_READER_H__
#define __IDNI__PARSER__NET__LINE_READER_H__

#include <cstddef>
#include <utility>

#include "utility/line_break.h"

namespace idni {

/// Split @p data into lines. A line over @p limit goes once to @p on_too_long
/// with its first @p limit bytes, and its tail is dropped. A true @p stop ends
/// the split. It gives the count of used bytes. The caller keeps the rest.
template <typename String, typename OnLine, typename OnTooLong, typename Stop>
inline size_t feed_lines(String& line, bool& dropping, size_t limit,
	const char* data, size_t n, OnLine on_line, OnTooLong on_too_long,
	Stop stop)
{
	for (size_t i = 0; i != n; ++i) {
		char c = data[i];
		if (dropping) {
			if (c == '\n') dropping = false;
			continue;
		}
		if (c == '\n') {
			on_line(line);
			line.clear();
			if (stop()) return i + 1;
			continue;
		}
		if (limit != 0 && !line_byte_fits(line.size(), limit, c)) {
			// A CR at the limit with no LF after it is a lone CR, so
			// on_too_long gets the first limit bytes.
			if (line.size() > limit) line.pop_back();
			dropping = true;
			on_too_long(line);
			line.clear();
			if (stop()) return i + 1;
			continue;
		}
		line.push_back(c);
	}
	return n;
}

template <typename String, typename OnLine, typename OnTooLong>
inline void feed_lines(String& line, bool& dropping, size_t limit,
	const char* data, size_t n, OnLine on_line, OnTooLong on_too_long)
{
	feed_lines(line, dropping, limit, data, n, std::move(on_line),
		std::move(on_too_long), [] { return false; });
}

} // namespace idni

#endif // __IDNI__PARSER__NET__LINE_READER_H__
