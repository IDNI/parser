// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__REPORT_COUNTER_H__
#define __IDNI__PARSER__TESTS__REPORT_COUNTER_H__

#include <cstddef>
#include <string>
#include <string_view>

#include "quiet_doctest.h"
#include "parser_strings.h"
#include "utility/diagnostics.h"

namespace idni::test {

// The value of the parse counter @p name in the report of a parse. The
// parser writes no node for a counter with the value 0, so a known counter
// without a node is 0. The position count is in each measured report.
inline size_t counter(const diagnostics::report& rep, std::string_view name) {
	using namespace idni::parser_strings;
	const id_t key = label_of(name);
	if (key == label::none) {
		const std::string msg = "unknown parse counter: " + std::string(name);
		FAIL(msg);
	}
	bool measured = false, found = false;
	size_t value = 0;
	for (const auto& n : rep.nodes()) {
		if (n.tag != diagnostics::code::info_count) continue;
		if (n.key == label::position_count) measured = true;
		if (n.key == key && !found)
			found = true, value = static_cast<size_t>(n.value);
	}
	if (!measured) {
		const std::string msg = "the report has no parse counters: "
			+ std::string(name);
		FAIL(msg);
	}
	return value;
}

} // namespace idni::test

#endif // __IDNI__PARSER__TESTS__REPORT_COUNTER_H__
