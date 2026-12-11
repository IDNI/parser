// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

#include "net/request_budget.h"
#include "parser_strings.h"

using namespace std::chrono_literals;
using idni::make_request_budget;
using idni::request_budget;
using idni::diagnostics::code;

namespace {

// A clock that moves only when the test moves it. The copies in a budget
// share its time.
struct test_clock {
	using rep = int64_t;
	using period = std::nano;
	using duration = std::chrono::nanoseconds;
	using time_point = std::chrono::time_point<test_clock>;
	static constexpr bool is_steady = true;

	std::shared_ptr<duration> t = std::make_shared<duration>(0);
	time_point now() const { return time_point(*t); }
	void move(duration d) const { *t += d; }
};

using budget = request_budget<test_clock>;

// The double in label::value of the first error node, or NaN.
double error_number(const idni::diagnostics::report& rep) {
	auto i = rep.first_error_index();
	if (!i) return std::numeric_limits<double>::quiet_NaN();
	const auto& n = rep.nodes()[*i];
	for (size_t k = n.attr_off; k != n.attr_off + n.attr_cnt; ++k) {
		const auto& a = rep.attrs()[k];
		if (a.key == idni::parser_strings::label::value
			&& a.kind == idni::diagnostics::attr_kind::f64)
				return std::bit_cast<double>(a.value);
	}
	return std::numeric_limits<double>::quiet_NaN();
}

} // namespace

TEST_SUITE("request_budget") {

TEST_CASE("a budget starts full") {
	budget b(10, 5, test_clock{});
	CHECK(b.allowance() == 10);
	CHECK(b.wait_time() == 0ns);
	CHECK(b.capacity() == 10);
	CHECK(b.refill_per_second() == 5);
}

TEST_CASE("10 requests with 5 back each second") {
	test_clock c;
	budget b(10, 5, c);
	for (int i = 0; i != 10; ++i) CHECK(b.try_spend());
	CHECK_FALSE(b.try_spend());
	CHECK(b.allowance() == 0);
	CHECK(b.wait_time() == 200ms);
	c.move(100ms);
	CHECK(b.wait_time() == 100ms);
	CHECK_FALSE(b.try_spend());
	c.move(100ms);
	CHECK(b.wait_time() == 0ns);
	CHECK(b.try_spend());
	CHECK_FALSE(b.try_spend());
}

TEST_CASE("2 requests with 0.5 back each second") {
	test_clock c;
	budget b(2, 0.5, c);
	CHECK(b.try_spend());
	CHECK(b.try_spend());
	CHECK_FALSE(b.try_spend());
	CHECK(b.wait_time() == 2s);
	c.move(1s);
	CHECK(b.allowance() == doctest::Approx(0.5));
	CHECK(b.wait_time() == 1s);
	c.move(1s);
	CHECK(b.try_spend());
}

TEST_CASE("a refill never goes above the capacity") {
	test_clock c;
	budget b(10, 5, c);
	CHECK(b.try_spend());
	c.move(1h);
	CHECK(b.allowance() == 10);
}

TEST_CASE("try_spend at zero keeps the allowance") {
	test_clock c;
	budget b(1, 1, c);
	CHECK(b.try_spend());
	CHECK_FALSE(b.try_spend());
	CHECK_FALSE(b.try_spend());
	CHECK(b.allowance() == 0);
}

TEST_CASE("a clock that goes back adds nothing") {
	test_clock c;
	budget b(10, 5, c);
	for (int i = 0; i != 10; ++i) CHECK(b.try_spend());
	c.move(-5s);
	CHECK(b.allowance() == 0);
	// the time back to the last read is no new time
	c.move(5s);
	CHECK(b.allowance() == 0);
	c.move(1s);
	CHECK(b.allowance() == 5);
}

TEST_CASE("spend goes below one, and the wait counts the debt") {
	test_clock c;
	budget b(1, 5, c);
	b.spend();
	b.spend();
	CHECK(b.allowance() == -1);
	CHECK(b.wait_time() == 400ms);
	c.move(400ms);
	CHECK(b.try_spend());
}

TEST_CASE("a wait of wait_time is enough for one request") {
	test_clock c;
	budget b(1, 3, c);
	for (int i = 0; i != 20; ++i) {
		CAPTURE(i);
		if (!b.try_spend()) {
			c.move(b.wait_time());
			CHECK(b.try_spend());
		}
	}
}

TEST_CASE("wait_time gives the maximum for a tiny refill and a large debt") {
	test_clock c;
	budget tiny(10, 1e-300, c);
	for (int i = 0; i != 10; ++i) CHECK(tiny.try_spend());
	CHECK(tiny.wait_time() == budget::duration::max());
	budget deep(1, 1e-300, c);
	deep.spend();
	for (int i = 0; i != 500; ++i) deep.spend();
	CHECK(deep.wait_time() == budget::duration::max());
}

TEST_CASE("wait_time near the tick limit gives a positive wait") {
	// 2^63 ns in seconds: a wait a few ulps below it rounds up to 2^63
	// ticks, which int64_t cannot hold
	const double limit = std::ldexp(1.0, 63) / 1e9;
	double seconds = limit;
	for (int i = 0; i != 8; ++i) {
		seconds = std::nextafter(seconds, 0.0);
		CAPTURE(seconds);
		test_clock c;
		budget b(1, 1.0 / seconds, c);
		b.spend();
		CHECK(b.wait_time() > budget::duration::zero());
	}
}

TEST_CASE("make_request_budget gives a budget for good numbers") {
	auto r = make_request_budget(10, 5, test_clock{});
	REQUIRE(r.has_value());
	CHECK(r->allowance() == 10);
	auto s = make_request_budget(2, 0.5);
	REQUIRE(s.has_value());
	CHECK(s->try_spend());
}

TEST_CASE("make_request_budget refuses a capacity below one request") {
	for (double v : { 0.5, 0.999 }) {
		CAPTURE(v);
		auto r = make_request_budget(v, 5, test_clock{});
		CHECK_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == code::invalid_argument);
		CHECK(r.report().first_error_message()
			== idni::parser_strings::messages::budget_capacity);
		CHECK(error_number(r.report()) == v);
	}
	test_clock c;
	auto one = make_request_budget(1, 0.5, c);
	REQUIRE(one.has_value());
	CHECK(one->try_spend());
	CHECK_FALSE(one->try_spend());
	c.move(2s);
	CHECK(one->try_spend());
}

TEST_CASE("make_request_budget refuses a number that is not above zero") {
	const double nan = std::numeric_limits<double>::quiet_NaN();
	const double inf = std::numeric_limits<double>::infinity();
	for (double v : { 0.0, -1.0, nan, inf, -inf }) {
		CAPTURE(v);
		auto c = make_request_budget(v, 5, test_clock{});
		CHECK_FALSE(c.has_value());
		CHECK(c.report().first_error_code() == code::invalid_argument);
		CHECK(c.report().first_error_message()
			== idni::parser_strings::messages::budget_capacity);
		auto f = make_request_budget(10, v, test_clock{});
		CHECK_FALSE(f.has_value());
		CHECK(f.report().first_error_message()
			== idni::parser_strings::messages::budget_refill);
	}
	auto both = make_request_budget(0, 0, test_clock{});
	CHECK_FALSE(both.has_value());
	size_t errors = 0;
	for (const auto& n : both.report().nodes())
		if (idni::diagnostics::is_error(n.tag)) ++errors;
	CHECK(errors == 2);
}

}
