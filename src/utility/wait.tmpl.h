// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__WAIT_TMPL_H__
#define __IDNI__PARSER__UTILITY__WAIT_TMPL_H__

#include "wait.h"

#include <cstdint>

#ifdef __EMSCRIPTEN__
#	include <algorithm>
#	include <limits>
#	include <emscripten/emscripten.h>
#else
#	include <thread>
#endif

#include "../parser_strings.h"

namespace idni {

inline diagnostics::result<void> wait_for(std::chrono::milliseconds time,
	std::chrono::milliseconds limit)
{
	using label = parser_strings::label;
	using messages = parser_strings::messages;
	diagnostics::result<void> r;
	if (time < std::chrono::milliseconds::zero() || time > limit)
		return r.with_error(diagnostics::code::out_of_range,
			messages::wait_out_of_range,
			{ { label::value, int64_t(time.count()) },
			  { label::limit, int64_t(limit.count()) } });
#ifdef __EMSCRIPTEN__
	// the setting is known only at link time, and emscripten_sleep aborts
	// without it
	if (emscripten_has_asyncify() == 0)
		return r.with_error(diagnostics::code::unsupported_operation,
			messages::wait_unsupported);
#endif
	// A sleep can wake up a part of a millisecond early, so the wait sleeps
	// again until the steady clock reaches the deadline.
	using clock = std::chrono::steady_clock;
	const auto deadline = clock::now() + time;
#ifdef __EMSCRIPTEN__
	constexpr int64_t step = std::numeric_limits<unsigned>::max();
	auto left = time;
	do {
		const int64_t now = std::min<int64_t>(left.count(), step);
		emscripten_sleep(static_cast<unsigned>(now));
		left = std::chrono::ceil<std::chrono::milliseconds>(
			deadline - clock::now());
	} while (left > std::chrono::milliseconds::zero());
#else
	std::this_thread::sleep_for(time);
	for (auto now = clock::now(); now < deadline; now = clock::now())
		std::this_thread::sleep_for(deadline - now);
#endif
	return r;
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__WAIT_TMPL_H__
