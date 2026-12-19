// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__REQUEST_BUDGET_H__
#define __IDNI__PARSER__NET__REQUEST_BUDGET_H__

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <utility>

#include "../utility/diagnostics.h"
#include "../parser_strings.h"

namespace idni {

/// The requests that one client can send: a budget of @p capacity requests
/// that gets @p refill_per_second requests back each second, up to the
/// capacity. docs/request_budget.md gives the clock and the limits.
template <typename Clock = std::chrono::steady_clock>
class request_budget {
	static_assert(Clock::is_steady, "a request budget needs a steady clock");
public:
	using clock_type = Clock;
	using duration = typename Clock::duration;

	request_budget(double capacity, double refill_per_second,
		Clock clock = {})
		: capacity_(capacity), refill_(refill_per_second),
		  clock_(std::move(clock)), allowance_(capacity),
		  last_(clock_.now()) {}

	double capacity() const { return capacity_; }
	double refill_per_second() const { return refill_; }

	/// The requests that the client can send now. It can be below zero
	/// after spend().
	double allowance() { return refill(), allowance_; }

	/// The time until the allowance is one request, or zero when it is.
	duration wait_time() {
		refill();
		if (allowance_ >= whole) return duration::zero();
		using period = typename duration::period;
		using rep = typename duration::rep;
		const double ticks = std::ceil((1.0 - allowance_) / refill_
			* static_cast<double>(period::den)
			/ static_cast<double>(period::num));
		// a tick count at 2^digits does not fit rep, and its cast is
		// undefined
		if (!(ticks < std::ldexp(1.0, std::numeric_limits<rep>::digits)))
			return duration::max();
		return duration(static_cast<rep>(ticks));
	}

	/// Spends one request when the allowance has one, else false.
	bool try_spend() {
		refill();
		if (allowance_ < whole) return false;
		allowance_ = std::max(0.0, allowance_ - 1.0);
		return true;
	}

	/// Spends one request. With less than one request, the allowance goes
	/// below one, and wait_time() counts the requests the client owes.
	void spend() { refill(), allowance_ -= 1.0; }

private:
	// a wait of wait_time() can end a rounding error short of one request
	static constexpr double whole = 1.0 - 1e-9;

	void refill() {
		const auto now = clock_.now();
		if (now <= last_) return;
		const double seconds =
			std::chrono::duration<double>(now - last_).count();
		allowance_ = std::min(capacity_, allowance_ + seconds * refill_);
		last_ = now;
	}

	double capacity_;
	double refill_;
	Clock clock_;
	double allowance_;
	typename Clock::time_point last_;
};

/// A request budget for numbers that the caller does not know. A bad
/// capacity or refill gives code::invalid_argument with the number in
/// label::value. docs/request_budget.md gives the limits.
template <typename Clock = std::chrono::steady_clock>
diagnostics::result<request_budget<Clock>> make_request_budget(
	double capacity, double refill_per_second, Clock clock = {})
{
	using label = parser_strings::label;
	using messages = parser_strings::messages;
	diagnostics::result<request_budget<Clock>> r;
	if (!std::isfinite(capacity) || !(capacity >= 1.0))
		r.error(diagnostics::code::invalid_argument,
			messages::budget_capacity, { { label::value, capacity } });
	if (!std::isfinite(refill_per_second) || !(refill_per_second > 0.0))
		r.error(diagnostics::code::invalid_argument,
			messages::budget_refill,
			{ { label::value, refill_per_second } });
	if (r.has_error()) return r;
	return r.with_value(request_budget<Clock>(capacity, refill_per_second,
		std::move(clock)));
}

} // namespace idni

#endif // __IDNI__PARSER__NET__REQUEST_BUDGET_H__
