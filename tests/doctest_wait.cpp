// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The wasm build runs this suite twice: linked with -sJSPI, and without it
// with TAU_TEST_WAIT_NO_ASYNC, where a wait is not supported.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <chrono>

#include "utility/wait.h"
#include "parser_strings.h"

using namespace std::chrono_literals;
using idni::wait_for;
using idni::diagnostics::code;
using label = idni::parser_strings::label;
using steady = std::chrono::steady_clock;

TEST_SUITE("wait") {

TEST_CASE("a time below zero is an error and does not wait") {
	auto r = wait_for(-1ms, 1s);
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::out_of_range);
	CHECK(r.report().error_attr(label::value) == -1);
	CHECK(r.report().error_attr(label::limit) == 1000);
}

TEST_CASE("a time above the limit is an error and does not wait") {
	const auto start = steady::now();
	auto r = wait_for(2s, 1s);
	CHECK(steady::now() - start < 1s);
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::out_of_range);
	CHECK(r.report().error_attr(label::value) == 2000);
	CHECK(r.report().error_attr(label::limit) == 1000);
}

#ifndef TAU_TEST_WAIT_NO_ASYNC

TEST_CASE("a short wait") {
	const auto start = steady::now();
	auto r = wait_for(20ms, 1s);
	CHECK(r.has_value());
	CHECK(steady::now() - start >= 20ms);
}

TEST_CASE("a wait of the limit itself") {
	CHECK(wait_for(5ms, 5ms).has_value());
}

TEST_CASE("a zero wait") {
	CHECK(wait_for(0ms, 0ms).has_value());
}

#else

TEST_CASE("a build without JSPI or ASYNCIFY does not wait") {
	const auto start = steady::now();
	auto r = wait_for(500ms, 1s);
	CHECK(steady::now() - start < 500ms);
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::unsupported_operation);
}

#endif

}
