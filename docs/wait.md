[back to index](../README.md#functions)

# wait

```
#include "utility/wait.h"
namespace idni;
```

`wait_for` waits for at least a time. It works in a native program and in the browser. A sleep can wake up early, so `wait_for` sleeps again until `std::chrono::steady_clock` reaches the end of the time.

```
diagnostics::result<void> wait_for(std::chrono::milliseconds time, std::chrono::milliseconds limit);
```

The caller gives the highest time that it permits in `limit`. A `time` below zero or above `limit` gives the code `out_of_range`, with `time` in `label::value` and `limit` in `label::limit`. There is then no wait.

| Build | The wait |
|---|---|
| native | `std::this_thread::sleep_for` |
| WebAssembly linked with `-sJSPI` or `-sASYNCIFY` | `emscripten_sleep`, so the page gets its turn while the call waits |
| WebAssembly without them | no wait, the code `unsupported_operation` |

Emscripten knows the setting only at link time. A compile of the header cannot see it, so `wait_for` reads it at run time with `emscripten_has_asyncify()`. Without the setting, `emscripten_sleep` stops the program, so `wait_for` gives the error first.

Link a WebAssembly program that waits with `-sJSPI`. JSPI needs the wasm exceptions, so also compile and link with `-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0`. A call that waits under JSPI must come from `main` or from an export that JSPI wraps.

```
if (auto r = idni::wait_for(std::chrono::milliseconds(200), std::chrono::seconds(10)); !r.has_value())
    return r;
```
