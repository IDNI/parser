// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__LINE_READER_H__
#define __IDNI__PARSER__NET__LINE_READER_H__

#include <cstddef>
#include <utility>

namespace idni {

/// Split @p data into lines. A line over @p limit is reported once through
/// @p on_too_long, then its tail is dropped up to the next newline, so the
/// kept bytes stay bounded by the limit. After each call of @p on_line or
/// @p on_too_long, a true @p stop ends the split. The result is the count
/// of the used bytes, and the caller keeps the rest for a later call.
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
		if (limit != 0 && line.size() >= limit) {
			line.clear();
			dropping = true;
			on_too_long();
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
