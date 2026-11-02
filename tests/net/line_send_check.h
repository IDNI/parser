// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__NET__LINE_SEND_CHECK_H__
#define __IDNI__PARSER__TESTS__NET__LINE_SEND_CHECK_H__

#include <cstddef>
#include <cstdint>

#include "net/line_transport.h"
#include "parser_strings.h"

// Checks the refusal of a line with a CR, an LF or a NUL at @p at.
inline void check_line_refused(const idni::diagnostics::result<void>& r,
	size_t at)
{
	using namespace idni;
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_code()
		== diagnostics::code::invalid_argument);
	CHECK(r.report().first_error_message()
		== parser_strings::messages::net_line_has_line_end);
	CHECK(r.report().error_attr(parser_strings::label::offset)
		== static_cast<int64_t>(at));
}

// Checks the error of a send on a connection that is gone.
inline void check_connection_lost(const idni::diagnostics::result<void>& r) {
	using namespace idni;
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == diagnostics::code::io_error);
	CHECK(r.report().first_error_message()
		== parser_strings::messages::net_connection_lost);
}

#endif // __IDNI__PARSER__TESTS__NET__LINE_SEND_CHECK_H__
