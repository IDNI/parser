[back to index](../README.md#classes-and-structs)

# request_budget

```
#include "net/request_budget.h"
namespace idni;
```

`request_budget` counts the requests that one client can send. It has a capacity of requests and gets a number of requests back each second, up to the capacity. Networks call this method a token bucket. The allowance is the number of requests that the client can send now.

The header needs only the core library. It includes no Boost and no socket header, so a program uses it without `tauparser_net`.

```
template <typename Clock = std::chrono::steady_clock>
class request_budget {
public:
	request_budget(double capacity, double refill_per_second, Clock clock = {});
	double capacity() const;
	double refill_per_second() const;
	double allowance();
	typename Clock::duration wait_time();
	bool try_spend();
	void spend();
};

template <typename Clock = std::chrono::steady_clock>
diagnostics::result<request_budget<Clock>> make_request_budget(
	double capacity, double refill_per_second, Clock clock = {});
```

| Member | Result |
|---|---|
| `allowance()` | the requests that the client can send now |
| `wait_time()` | the time until the allowance is one request, or zero |
| `try_spend()` | spends one request and gives `true`, or gives `false` when the allowance is below one |
| `spend()` | spends one request, also below one; `wait_time()` then counts the requests that the client owes |

The budget starts full. A refill never goes above the capacity. A clock that goes back adds no requests.

`Clock` must be steady. The budget calls `clock.now()` on its own copy of the clock. A test gives a clock type with `is_steady = true` and a `now()` that the test moves, so the test needs no real wait.

The capacity is at least 1, because a smaller budget can never hold one whole request. The refill is above zero. Use the constructor for numbers that the program knows. Use `make_request_budget` for numbers from a configuration. A capacity that is not a finite number of at least 1, or a refill that is not a finite number above zero, gives the code `invalid_argument`, with the number in `label::value`.

A client waits before each send. `wait_for` of [wait](wait.md) also waits in the browser.

```
auto budget = idni::request_budget<>(10, 5);
auto t = std::chrono::ceil<std::chrono::milliseconds>(budget.wait_time());
if (auto w = idni::wait_for(t, std::chrono::seconds(10)); !w.has_value())
    return w;
budget.spend();
```

A server can check each request of a client with `try_spend()`, and refuse a request when it gives `false`.
