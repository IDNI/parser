[back to index](../README.md#classes-and-structs)

# diagnostics

```
namespace idni::diagnostics;
```

`diagnostics` is a unified reporting facility used across the parser library. It bundles diagnostic messages (errors, warnings, infos) with metrics (timed scopes, counters, memory) into a single tree-shaped `report`. `result<T>` wraps a value with a report, mimicking `std::expected`.

The whole module lives in `src/utility/diagnostics.h` (declarations) and `src/utility/diagnostics.tmpl.h` (definitions); it is included by `parser`, `tgf`, the code generator, and most utilities.

Most call sites work with `result<T>` rather than a bare `report`, so it appears first below.

## Integer parameters

Each numeric parameter below uses this template constraint:

```cpp
template <typename U = int>
    requires std::is_integral_v<U> || std::is_enum_v<U>
```

A required numeric argument has no default template type.
An enum uses its underlying integer type.
A signed value keeps its value.
An unsigned node value above `INT64_MAX` saturates to `INT64_MAX`.
A debug assertion also detects that overflow.
An attribute keeps the exact bits, and its kind is `u64` for an unsigned value above `INT64_MAX`.


## result\<T\>

```
template <typename T> struct idni::diagnostics::result;
```

Wraps a value of type `T` and a `report`. Models `std::expected`-like semantics: either a value is present (success) or it is absent and the report carries the diagnostics.

Move-only. Construction with a name resets the report root (no automatic timing).

Thread-safety: `result<T>` inherits the same constraint as the report it
embeds — see [`report` thread-safety](#thread-safety) below. Separate
`result<T>` instances are independent; a single instance is not internally
synchronized.

```
diagnostics::result<grammar<char>> r;
{
    auto _ = r.open_if(measure, "grammar load");
    auto _p = r.open_if(measure, "tgf parse");
    // ... parsing ...
    r.emplace(std::move(g));
}
return r;
```


### constructors

```
result();                                // empty
static result named(std::string_view n); // empty, report root is `n`
explicit result(T value);                // success, no diagnostics
explicit result(report rep);             // failure (or pre-populated report)
result(result&& other) noexcept;
result& operator=(result&& other) noexcept;
```

`named` only calls `report::reset(name)`. Use `open` / `open_if` for timed scopes.

`named` is a factory, not a constructor, so a text argument of a
constructor is always a value. `result<std::string>("x")`,
`result<std::string>(std::string_view)` and `result<std::string>(std::string)`
each hold a value.


### bool has_value() const;
### bool has_error() const;

Status queries. `has_error()` is `true` if the report contains any error node. `result<T>` has no conversion to `bool`: call `has_value()` for success and `value()` for a held value of type `bool`, so the two questions never collapse into one spelling.


### T& value() &;
### const T& value() const&;
### T&& value() &&;
### T& operator*() & requires !std::is_pointer_v\<T\>;
### const T& operator*() const& requires !std::is_pointer_v\<T\>;
### T&& operator*() && requires !std::is_pointer_v\<T\>;
### T* operator->() requires !std::is_pointer_v\<T\>;
### const T* operator->() const requires !std::is_pointer_v\<T\>;

Dereference observers (mirror `std::expected`; omitted for pointer `T` — call `value()` instead).

A null pointer is a legitimate value for `result<T>`. The container does not treat a null pointer as an error. A producer that treats null as an error must report that error itself. Call `has_value()` first: it tells a held null pointer apart from an absent value, which `value()` alone cannot do.

### T& emplace(T&& v);
### template \<typename... Args\> T& emplace(Args&&... args);
### template \<typename U = T\> result& operator=(U&& v);
### void clear_value();

Set the success payload in place. `emplace` / `operator=` match
`std::expected`; if the report already has an error, the new value is
silently dropped (see invariant below). In debug builds (`DBG(...)`), an
assertion fires so the misuse is loud. Prefer `emplace` at the end of a
scope; `return result<T>(std::move(x))` when the report is empty.


### report& report() &;
### const report& report() const&;
### report&& report() &&;

Access the embedded diagnostics tree. The `&&` overload moves the report out — useful for `append` or `forward_as`.


### void error(code c, std::string_view msg, U primary = 0, std::initializer_list<attr_in> extra = {});
### void error(code c, std::string_view msg, std::initializer_list<attr_in> extra);
### void warning(std::string_view msg, U primary = 0, std::initializer_list<attr_in> extra = {});
### void warning(std::string_view msg, std::initializer_list<attr_in> extra);
### void info(std::string_view msg, U primary = 0, std::initializer_list<attr_in> extra = {});
### void info(std::string_view msg, std::initializer_list<attr_in> extra);

Push a message (same names as `report::error` / `warning` / `info`). Each has a primary-form (with `U primary`) and a shorthand that takes only the attribute list. `error` enforces the *errored result carries no value* invariant.


### template \<typename U = T\> result&& with_value(U&& value);
### result&& with_error(code c, ...);
### result&& with_error(code c);

These helpers set a value or an error and return the result as an rvalue. Use
them only in a return statement. The `with_assert_check_value` and
`with_assert_check_error` variants also check `is_well_formed()` in a debug
build.


### void print(std::ostream& os) const;
### void print(const sink& s) const;
### void print(const sinks& s) const;
### void print() const;

Emit diagnostics when `nodes()` is non-empty. Unified overloads route **all bands** to one stream or sink; `print(sinks)` keeps per-band routing.


### void print_pending(std::ostream& os) const;
### void print_pending(const sink& s) const;
### void print_pending(const sinks& s) const;
### void print_pending() const;

Forward to `report::print_pending`. Print the error and warning nodes that no print wrote yet, and mark them. A later `print` skips them.


### void reprint(std::ostream& os) const;
### void reprint(const sink& s) const;
### void reprint(const sinks& s) const;
### void reprint() const;

Forward to `report::reprint`. Print every node again, also the nodes that a print already wrote.


### bool print_and_ok() const;
### bool print_and_ok(std::ostream& os) const;
### bool print_and_ok(const sink& s) const;
### bool print_and_ok(const sinks& s) const;

Same emission as `print`, then returns `has_value()`. The no-argument overload uses default routing (info → `cout`, errors/warnings → `cerr`). Boundary idiom: `if (r.print_and_ok()) { use r.value(); }`.


### scope_guard open_if(bool enable, report::key name, code tag = code::info_micros, U value = 0);
### scope_guard open_if(bool enable, std::string_view name, code tag = code::info_micros, U value = 0);
### scope_guard open(report::key name, code tag = code::info_micros, U value = 0);
### scope_guard open(std::string_view name, code tag = code::info_micros, U value = 0);

Open a child scope on this result's report.

* `open_if(enable, name, …)` — same as `open` when `enable` is `true`; returns a no-op guard otherwise (no report nodes, no timer reads). Does not skip the wrapped work. Prefer the `report::key` overload at hot paths when the name is pre-interned.
* `open(name, tag, value)` — general parent scope. `info_micros` (default) auto-times (wall-clock, `std::chrono::steady_clock`) via `scope_guard`; other tags push `value` untouched.


### template \<typename F\> auto step(bool enable, report::key name, F&& f) -> decltype(f());
### template \<typename F\> auto step(bool enable, std::string_view name, F&& f) -> decltype(f());

Same shape as [`report::step`](#reportstep) — forwards to the underlying report. Use it on `result<T>` for the common case of "run this lambda inside an optional timed scope".


### void append(report&& child);

Append a foreign `report` under whichever scope is currently open on this result.


### template \<typename U\> result& merge(result\<U\>&& child);
### template \<typename U\> result& operator\<\<(result\<U\>&& child);

Append the child's report into this one, drop its value, and enforce the value/error invariant. `operator<<` is a stream-style shorthand that returns `*this`, so merges chain: `r << child_a << child_b;`.


### template \<typename U\> std::optional\<U\> merge_take(result\<U\>&& child);

Take the child's value (if any), merge its report into this result, return the value. Replaces the manual extract-then-`merge` pattern.


### template \<typename U\> std::optional\<U\> take_or_error(result\<U\>&& child, code c, std::string_view msg);

Take and merge a child result. If the child has neither a value nor an error,
add the supplied error. An existing child error passes through unchanged.


### template \<typename F\> auto and_then(F&& f) &&;
### template \<typename F\> auto transform(F&& f) &&;
### template \<typename F\> result\<T\> or_else(F&& f) &&;
### T value_or(T fallback) &&;

`and_then` calls a fallible next step. `transform` calls an infallible value
conversion. Both preserve report order and skip the function after an error.

`or_else` runs only after an error. A successful recovery changes the old
errors to warnings before it merges the alternative report.

`value_or` returns a fallback after failure and intentionally discards the
report. Use it only where the caller explicitly owns that report loss.


### bool is_well_formed() const;

Sanity check: `has_value() || has_error()`. A well-formed result is either a value or an error — never an empty/clean result with no errors.


### std::expected comparison

| `std::expected<T,E>` | `result<T>` |
|--------------------|-------------|
| `has_value()` | same (no `operator bool`: call `has_value()` explicitly) |
| `value()`, `operator*` | same (+ `operator->` for non-pointer `T`) |
| `emplace`, `operator=(U&&)` | same |
| `error()` → `unexpected<E>` | errors live in `report()` (tree, not single `E`) |
| — | `print` / `print_and_ok`, scopes, `merge`, `merge_take` |


## free functions

### result\<T\> fail(report rep);

Builds a failed result carrying a pre-populated report.


### result\<T\> error(code c, std::string_view msg, U primary = 0, std::initializer_list<attr_in> extra = {});

Builds a failed result with a single error message.


### result\<T\> forward_as(result\<U\>&& src, T value);

Forwards `src`'s diagnostics into a new `result<T>` whose value is `value` on success or absent on failure. The value/error invariant still applies, so when `src` carries an error `value` is dropped. Used to change the value type while preserving diagnostics.


### T exit_on_fail(result\<T\>&& r, int exit_code = 1, std::ostream& os = std::cerr);

Prints diagnostics (if any) and either returns the value or calls
`std::exit(exit_code)`. Used at process boundaries (CLI entry points,
examples) where errors should terminate. All bands — including the info
band — route to `os` (default `std::cerr`).

```
nonterminals<> nts;
grammar g = diagnostics::exit_on_fail(
    tgf<>::from_file(nts, "arithmetic.tgf"));
parser p(g);
```


### result\<T\> guarded(F&& fn, code c, std::string_view message) noexcept;

Runs `fn`, which returns a `result<T>`, and returns its result. No exception leaves `guarded`. `T` can be `void`.

| `fn` throws | the result has |
|---|---|
| nothing | the result of `fn`, unchanged |
| `std::bad_alloc` | `code::out_of_memory` with the label of that code |
| another `std::exception` | `c` and `message`, with `what()` in `label::reason` |
| any other value | `c` and `message` |

The error report needs memory. When it cannot get memory, the result has no value, and its report records `code::out_of_memory` with `report::set_out_of_memory()`.

A build with no exceptions only runs `fn`, and does not use `c` and `message`.

An Emscripten build catches an exception only with `-fexceptions` or `-fwasm-exceptions`. Without one of these flags, a throw in `fn` ends the program.

```
auto r = diagnostics::guarded<wallet>([&] { return load_wallet(path); },
    code::io_error, "Cannot load the wallet");
```


## report

```
struct idni::diagnostics::report;
```

A tree of nodes. Each node carries a [`code`](#code) tag, an interned name key, an integer value, optional attributes, and a parent index. Errors, warnings, infos, timed scopes, counters, and memory readings are all stored as nodes — only the tag distinguishes them.


### constructor

```
report();
```

Creates an empty report. No root scope is pushed until `reset()` is called or a `result<T>` is reset with a name.


### void reset(std::string_view root_name = "root");
### void reset(key root);

Drops all nodes and pushes a new root scope. Dynamic strings (`intern_dynamic`) persist across `reset()` — only `clear()` drops them.


### void clear();

Drops all nodes, the interned string table, and the open-scope stack.


### key intern(const char* s);
### key intern(std::string_view s);
### key intern_dynamic(std::string_view s);
### std::string_view str(key id) const;

Interns a string and returns its `key`. `str(id)` resolves a key back to its string view. Empty strings map to `report::none` (key 0). Keys are `int_t`: positive ids resolve through `parser_strings::str`, while unknown or user labels are report-local dynamic strings with negative ids.

<a id="thread-safety"></a>
Thread-safety: separate `report` objects can be used concurrently because built-in labels are immutable and dynamic labels are report-local. A single `report` object is not internally synchronized; concurrent mutation of the same report still requires external locking.


### scope_guard open(key name, code tag = code::info_micros, U value = 0);
### scope_guard open(std::string_view name, code tag = code::info_micros, U value = 0);

Opens a parent scope. Tag-driven:

* `code::info_micros` (the default) — a wall-clock RAII timer
  (`std::chrono::steady_clock`) runs from ctor to dtor; elapsed
  microseconds become the node's value on close.
* any other tag — no timer; the caller's `value` is final unless overwritten via `set_node_value`.

Returns a `scope_guard` that pops the scope when destroyed.

```
auto _ = report_.open(keys().parsing);   // timed; parser inherits keys
auto _ = report_.open(name, code::info_kb, kilobytes); // untimed
```


### scope_guard open_if(bool enable, key name, code tag = code::info_micros, U value = 0);
### scope_guard open_if(bool enable, std::string_view name, code tag = code::info_micros, U value = 0);

Like `open(name, tag, value)` but conditional. When `enable` is `false` returns a no-op guard, so the non-measuring path has no report node allocation and no `clock()` timing.


<a id="reportstep"></a>
### auto step(bool enable, key name, F&& f) -> decltype(f());
### auto step(bool enable, std::string_view name, F&& f) -> decltype(f());

Convenience wrapper: `auto _ = open_if(enable, name); return f();`. Used at every leaf scope in the parser pipeline.

```
ret = report_.step(po.measure_scopes, keys().build_forest, [&] {
    return build_forest_impl();
});
```


### void count(key name, U v);
### void count(std::string_view name, U v);

Records a dimensionless counter as a leaf node with tag `code::info_count`.


### void kb(key name, U kilobytes);
### void kb(std::string_view name, U kilobytes);

Records a memory reading in kilobytes (`code::info_kb`). Negative values trip a debug assertion.


### void error(code c, key msg, U primary = 0, std::initializer_list<attr_in> extra = {});
### void error(code c, std::string_view msg, U primary = 0, std::initializer_list<attr_in> extra = {});
### void warning(key msg, U primary = 0, std::initializer_list<attr_in> extra = {});
### void warning(std::string_view msg, U primary = 0, std::initializer_list<attr_in> extra = {});
### void info(key msg, U primary = 0, std::initializer_list<attr_in> extra = {});
### void info(std::string_view msg, U primary = 0, std::initializer_list<attr_in> extra = {});

Push a diagnostic message. For errors, `c` must satisfy `is_error(c)` (top two bits `00`, range `0x0000`–`0x3FFF`). `primary` sets the value field of the node. `format_message` renders that field as `value=N` only when it is nonzero. A producer that knows a location attaches it as a `label::loc` attribute in `extra` instead of passing it as `primary`. That attribute then renders like any other, as `loc=N`, through `format_message`. `extra` is an optional list of `attr{key, value}` pairs.

```
r.error(code::parse_error, "unexpected token",
        {{label::loc, offset}, {label::line, line}, {label::col, col}});
```


### void append(report&& other);

Merges another report into this one under the current scope. Parent links and attribute offsets are remapped; report-local dynamic keys are copied into the destination.


### bool has_error() const;

`true` if any error node is present, or after `set_out_of_memory()`.


### void set_out_of_memory() noexcept;
### bool out_of_memory() const noexcept;

Records a failed allocation in a fixed field of the report, with no allocation. Use it when the report cannot add a node. Then `has_error()` is `true`. `first_error_code()` gives `code::out_of_memory` and `first_error_message()` gives its label, when no error node comes first. A print writes the label after the nodes, and `print_pending` writes it once. `append` and `merge` keep the field. `reset` and `clear` clear it. `demote_errors_to_warnings` turns it into a warning node. The JSON report gives it as an error node with the code and its label.


### bool empty() const noexcept;

`true` when the report has no node and no recorded out_of_memory. Use it to skip a report with nothing to print or to append. A default report allocates no memory. The exception is MSVC with iterator debug (`_ITERATOR_DEBUG_LEVEL` above 0), where each default container allocates.


### std::string format_message(size_t node_idx) const;

Formats a single message node as `"<text> (key=value ...)"` when attributes are present, or when its `value` is nonzero. Extras group in parentheses after the message, with no severity prefix. Returns empty if the node is not a message.


### void print(const sinks& s) const;
### void print(std::ostream& os) const;
### void print(const sink& s) const;
### void print() const;
### friend std::ostream& operator<<(std::ostream& os, const report& r);

Output the report.

* `print(os)` / `print(sink)` — all bands to one destination (common case).
* `print(const sinks&)` — per-band routing (errors/warnings flat, info tab-indented). Partial literals are fine; empty sinks drop their band.
* `print()` — `{ .error = &std::cerr, .warning = &std::cerr, .info = &std::cout }`.
* `idni::format::json::print(r, os, print_names = false)` — the full tree as JSON on one line, for tooling. With `print_names = true` each node carries an extra `"message"` field with the label of its `code`. `idni::format::json::tree::build_report(r, names)` gives the same tree as a JSON document.
* `operator<<` — every node on one stream, like `reprint(os)`.
* `print` marks each error and warning node it writes. A node that a print already wrote does not print again. `operator<<` prints every node again like `reprint`.


### void print_pending(const sinks& s, const term::colors& tc = TC) const;
### void print_pending(std::ostream& os, const term::colors& tc = TC) const;
### void print_pending(const sink& s, const term::colors& tc = TC) const;
### void print_pending() const;

Print the error and warning nodes that no print wrote yet, in tree order, and mark them. A later `print` skips them, and a second `print_pending` writes nothing. Info nodes are not printed, so the call is safe while scopes are open. `append` and `demote_errors_to_warnings` keep the mark.


### void reprint(const sinks& s, const term::colors& tc = TC) const;
### void reprint(std::ostream& os, const term::colors& tc = TC) const;
### void reprint(const sink& s, const term::colors& tc = TC) const;
### void reprint() const;

Print every node like `print`, also the nodes that a print already wrote. Use it to show the full report a second time.


### void set_node_value(int32_t idx, int64_t v);

Overwrite the value of a node at a known index (no-op if out of range). Used by `scope_guard` to stamp elapsed time on close.


### const std::vector<node>& nodes() const;

Direct access to the underlying node vector. Useful for custom report rendering.


## report::scope_guard

RAII handle returned by `report::open` / `report::open_if`. On destruction:

* if the scope was timed, the elapsed **wall-clock microseconds**
  (`std::chrono::steady_clock` via `measures::steady_timer`) are written
  into the node's value;
* the top of the open-scope stack is popped.

Move-constructible only — no move-assignment. The reason is LIFO:
`pop_scope` only closes the top of the scope stack, so re-binding a guard
to a different scope would mis-pop. Move-construct is enough for
returning a guard from a factory; assignment would need a stricter
contract and no caller needs it. Guards must therefore be destroyed in
LIFO order; out-of-order destruction trips a debug assertion (release
builds silently keep the outer scope as current). A default-constructed
guard is a no-op (used by `open_if` when timing is disabled and by
moved-from instances).


## sink and sinks

```
struct idni::diagnostics::sink;
struct idni::diagnostics::sinks { sink error; sink warning; sink info; };
```

A `sink` is one output slot for a single severity band. Three sinks bundle together in a `sinks` aggregate (errors, warnings, info-band) that `report::print` consumes.

### sink::sink();
### sink::sink(std::ostream* os);
### template \<typename F\> sink::sink(F&& f);
### explicit operator bool() const noexcept;
### void operator()(std::string_view line) const;

* default ctor — empty sink; lines written to it are dropped silently.
* `ostream*` ctor — each line is written to `*os` followed by `'\n'`. Passing `nullptr` yields an empty sink.
* callable ctor — any `F` that takes `std::string_view`. Lines are forwarded as-is (no trailing newline appended).
* `operator()` writes a single line to the sink.

```
// route everything to one stream
r.report().print(cerr);
// or per-band when bands must diverge:
r.report().print({ .error = &cerr, .warning = &cerr, .info = &cout });

// collect lines into a vector for testing
std::vector<std::string> lines;
diagnostics::sink collect = [&](std::string_view l) {
    lines.emplace_back(l);
};
r.report().print({ .error = collect, .warning = collect, .info = collect });

// silence info, keep errors visible
r.report().print({ .error = &cerr, .warning = &cerr, .info = {} });
```


<a id="code"></a>
## code

```
enum class idni::diagnostics::code : uint16_t;
```

The discriminator for every node:

Top two bits of the `uint16_t` value (`c & 0xC000`) encode severity:

| Prefix | Range | Meaning |
|--------|-------|---------|
| `00` | `0x0000`–`0x3FFF` | error codes (`unknown=0`, `invalid_argument`, `io_error`, `parse_error`, `runtime_error`, `unknown_char_class=17`, `invalid_utf8=20`, `out_of_memory=21`, `entropy_unavailable=22`, `stopped=25`, …) |
| `01` | `0x4000`–`0x7FFF` | warnings (`warning` = `0x4000`) |
| `10` | `0x8000`–`0xBFFF` | info and metrics (`info` = `0x8000`, `info_micros` = `0x8001` — time in µs, auto-scaled on print to µs/ms/s; `info_kb` = `0x8002`; `info_count` = `0x8003`) |
| `11` | `0xC000`–`0xFFFF` | unused — do not emit |

A parse error (`parse_error`) carries the attributes `loc`, `line` and
`col`: the terminal position, its line and its column. An `invalid_utf8`
error of a parse carries the same three, plus `byte`, the byte position of
the bad byte in the input. Other `invalid_utf8` errors need not carry them.
The error of `to_nfc()` carries `offset`.

Predicates:

```
constexpr bool is_error(code c);       // 00 band
constexpr bool is_warning(code c);     // 01 band
constexpr bool is_info(code c);        // 10 band (includes metrics)
constexpr bool is_metric(code c);      // info_micros / info_kb / info_count
```


## attr

```
enum class attr_kind : uint8_t { i64, u64, f64, text };
struct attr { int_t key = 0; attr_kind kind = attr_kind::i64; int64_t value = 0; };
```

Key-value attribute carried alongside a message node. `key` is an interned name in the same table as scope/message names. `int_t` is the project-wide signed integer type defined in [`defs.h`](../src/defs.h).

The `LABELS` macro in `parser_strings.h` declares a set of well-known labels for `key`: `loc`, `line`, `col`, `name`, and `value`. Eleven more labels exist for common diagnostic shapes: `type_name`, `path`, `size`, `exit_code`, `timeout`, `stopped`, `limit`, `expected`, `actual`, `time_point`, and `width`. `timeout` marks a step that its time limit ended, and `stopped` marks a step that a stop request ended, for example a child process. A caller may also intern an arbitrary string as a key.

Every `extra` list above takes `attr_in`, not `attr`. `attr_in` also accepts a `std::string_view` value and interns it when the report records the node, so a caller never interns a text value by hand.

Each attribute carries its own kind, so any label takes any kind of value, also a label that a caller interns at run time:

- `i64`: a signed integer, or an unsigned integer up to `INT64_MAX`.
- `u64`: an unsigned integer above `INT64_MAX`. `value` holds its bits.
- `f64`: a `double`. `value` holds its bits.
- `text`: the id of a text that the report interned. `report::append` moves the id into the table of the target report.

The constructor of `attr` and `attr_in` sets the kind from the type of the value. An integer type or an enum gives `i64` or `u64`. A `double` gives `f64`, and a `std::string_view` gives `text`. A printed attribute shows the text, the exact decimal integer, or the shortest text that reads back as the same `double`. A whole `double`, for example `2.0`, comes back from the JSON text of a report with the kind `i64`, because the JSON read makes a whole number an integer.

`error_attr(key)` gives the integer value of the first error attribute of the key. It gives no value for a text, a `double` or a `u64` attribute, because a `u64` does not fit the `int64_t` result.
`error_text_attr(key)` gives the text of the first error attribute of the key with the kind `text`. It gives no value for a number attribute. The view is valid while the report does not change.
`text_attr(node_index, key)` and `num_attr(node_index, key)` read one node, `nodes()[node_index]`, in the same way. They give no value when the node has no such attribute or the index is out of range. Use them when the node is known, for example the cause node with `label::rule`.

The size of `attr` is 16 bytes, and the type is trivially copyable.

In the JSON form of a report, a text attribute is a JSON string, an integer is a JSON integer, and a `double` is a JSON number. A `double` that is an infinity or a NaN is `null`, because JSON has no text for it. The reader takes a string as text, an integer as `i64` or `u64`, and any other number as `f64`.


## parser-specific helpers

Parser counters and scope names live in `src/parser_strings.h` under `idni::parser_strings`:

* `names` — `constexpr std::string_view` display labels (`"grammar load"`, `"parse"`, `"build forest"`, …).
* `messages` — static message texts (`cannot open file`, …). The filename travels as a `label::path` attribute, not as concatenated text.
* `keys` — immutable positive `int_t` ids for built-in labels; `parser<C,T>` privately inherits `keys`.
* `str(key)` — read-only lookup for a built-in static label.
* `counters` — plain struct of `size_t` counters (one field per `PARSER_DIAG_COUNTERS` entry); incremented in the parsing hot loop when `TAU_PARSER_MEASURE_COUNTERS` is defined.
* `flush_counters(report&, const counters&, const keys&)` — pushes every non-zero counter into the report at end of parse.
* The scopes `conjunction attempts by head`, `conjunction failures by head` and `lr0 fallback items by head` hold one count for each head nonterminal. Each scope shows the 20 heads with the largest counts. Each count has the name of its head. One attempt by head is one solver call for one group of the head, also when the call gives no result yet. The total `conjunction attempts` counts one for each start position, so the sum by head can be larger than the total. A failure at a negation has no attempt, so the failures of a head can be larger than its attempts.

Report keys are `int_t`: positive ids resolve through `parser_strings::str`, and negative ids are report-local dynamic strings (`intern_dynamic`).


## interaction with the parser

`parser<C, T>::result` carries a `report` populated automatically during parsing. Enable timing with `parse_options::measure_scopes` and counters with `measure_counters`; sub-scopes around forest/preprocess steps are further gated by `measure_forest` and `measure_preprocess`. After a parse:

```
auto r = p.parse(input);
if (!r.found) std::cerr << r.parse_error.to_str() << '\n';
r.report().print({                         // routed output
    .error = &std::cerr, .warning = &std::cerr, .info = &std::cout });
format::json::print(r.report(), std::cout); // JSON for tooling
```

See [`measure`](measure.md) for the underlying timer primitive.
