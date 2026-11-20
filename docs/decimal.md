[back to index](../README.md#functions)

# decimal

```
#include "utility/decimal.h"
namespace idni;
```

These functions read decimal integer text. The caller gives the limits of the value. Every call returns a `diagnostics::result<T>`. An error names the broken rule in `label::rule` and the text in `label::value`. A text longer than 32 characters is cut at 32 characters, followed by `...`.


## check_decimal_text

```
diagnostics::result<void> check_decimal_text(std::string_view text, bool sign,
	decimal_form form = decimal_form::canonical);
```

Checks the syntax of `text`. The text can have any length. A canonical text has the digits `0` to `9` and no leading zero. When `sign` is true, a `-` can come first. A `+`, a space and any other character are errors.

An error has the code `invalid_argument` and one of these rules from `parser_strings::decimal_rule`:

| Rule | Text |
|---|---|
| `empty` | no digit, for example `""` or `"-"` |
| `not_digit` | a character that is not a digit, for example `"1a"`, `"+1"`, or `"-1"` when `sign` is false |
| `leading_zero` | a `0` before another digit, for example `"007"` or `"-01"` |
| `negative_zero` | `"-0"` |

The value of the rule in `label::rule` is the text of the constant, for example `"leading zero"`.

### The XSD form

`decimal_form::xsd` reads the lexical form of `xsd:integer` in XSD 1.1, section 3.4.13.1. The pattern is `[\-+]?[0-9]+`. One `+` or `-` can come first, also when `sign` is false. Leading zeros are permitted. `"+007"`, `"-0"` and `"-000"` are valid. A space and a second sign are errors, for example `" 1"` or `"+-1"`. The rules `leading_zero` and `negative_zero` do not apply to this form.

The default form is `decimal_form::canonical`.


## parse_decimal

```
template <std::integral T>
	requires (!std::is_same_v<T, bool>)
diagnostics::result<T> parse_decimal(std::string_view text, T lowest, T highest,
	decimal_form form = decimal_form::canonical);
```

Reads the value of `text` as a `T` from `lowest` to `highest`. The text has the syntax of `check_decimal_text` in the form `form`. In the canonical form, a signed `T` permits the sign and an unsigned `T` does not permit it. In the XSD form, each `T` permits the sign. A `-` before zero digits gives the value 0. A `-` before a value above zero gives `below_lowest` for an unsigned `T`. Leading zeros do not count for the length, so `"000255"` reads as 255 for a `uint8_t`.

| Error | Code | Rule |
|---|---|---|
| a syntax error | `invalid_argument` | the rule of `check_decimal_text` |
| a value below `lowest` | `out_of_range` | `below_lowest` |
| a value above `highest` | `out_of_range` | `above_highest` |
| `lowest` above `highest` | `invalid_argument` | no rule |

A value that does not fit `T` is also below the lowest value or above the highest value.

```
diagnostics::result<void> r;
auto port = r.merge_take(idni::parse_decimal<uint16_t>(text, 1, 65535));
if (!port) return r;
```

The JSON tree uses the same rules. `format::json::tree::build_integer` refuses a text that `check_decimal_text(text, true)` refuses, with its own message.

The option codec does not use these functions. A numeric option accepts a leading zero, for example `007`.
