// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__SECRET_TEST_H__
#define __IDNI__PARSER__TESTS__SECRET_TEST_H__

#include <string_view>
#include <utility>

#include "quiet_doctest.h"
#include "utility/secret_bytes.h"

// A secret with the bytes of @p text. The test fails when the system gives
// no pages.
inline idni::secret_bytes test_secret(std::string_view text) {
	auto r = idni::secret_bytes::copy_of(text);
	REQUIRE(r.has_value());
	return std::move(r.value());
}

#endif // __IDNI__PARSER__TESTS__SECRET_TEST_H__
