[back to index](../README.md#functions)

# escapes

```
#include "utility/escapes.h"
namespace idni::escapes;
```

The escape functions decode the escapes in the body of a quoted text, and encode a text into such a body. A `profile` gives the escape rules of one format, for example TGF, JSON, CSV or C.

The body is the text between the quotes, with no quotes. The functions read and write UTF-8.

The directive `@escape` of a TGF file selects one of these profiles for the terminals of the file. See [`@escape`](tau_grammar_format.md#escape).


## profile

```
struct profile {
	char delim = '"';
	char prefix = '\\';
	std::string_view escape_chars = "abfnrtv/";
	lenient_mode lenient = lenient_mode::off;
	hex_x_mode  hex_x  = hex_x_mode::off;
	hex_u4_mode hex_u4 = hex_u4_mode::off;
	bool hex_U8 = false;
	bool octal  = false;
	bool ascii_only = false;
	bool wtf8_surrogates = false;
	bool escape_delete = true;
};
```

| Field | Meaning |
|---|---|
| `delim` | The quote of the text. An escape of the quote gives the quote. |
| `prefix` | The character that starts an escape. `'\0'` means no escape. When `prefix` is equal to `delim`, a doubled quote is the only escape, as in CSV. |
| `escape_chars` | The letters after `prefix` that the profile allows. A control letter gives its control code: `a b e f n r t v`. The letter `e` gives U+001B. Each other letter gives itself, for example `/`. |
| `lenient` | The result of an escape that the profile does not know. |
| `hex_x` | The form of `\x`. |
| `hex_u4` | The form of `\uHHHH`. |
| `hex_U8` | `true` allows `\UHHHHHHHH`. |
| `octal` | `true` allows `\o`, `\oo` and `\ooo` with octal digits. |
| `ascii_only` | `true` makes an encode write each code point from U+0080 up as an escape. A code point up to U+FFFF gets `\uHHHH`. Above U+FFFF, a profile with `hex_U8` and no `hex_u4_mode::utf16` gets `\UHHHHHHHH`. Each other profile gets a UTF-16 pair of `\uHHHH`. |
| `wtf8_surrogates` | With `hex_u4_mode::utf16`, `true` decodes a lone surrogate escape into the three bytes of its code point (WTF-8). An encode writes such three bytes as `\uHHHH`. |
| `escape_delete` | `true` makes an encode write U+007F as an escape. `false` writes it raw. |

An escape of `prefix` always gives `prefix`, for example `\\` gives `\`.

```
enum class hex_x_mode { off, lax, fixed, greedy };
```

- `off`: no `\x` escape.
- `lax`: `\xH` or `\xHH`, one or two hex digits.
- `fixed`: `\xHH`, two hex digits.
- `greedy`: `\x` and all hex digits after it, as in C. A value above `0xFF` is an error.

```
enum class hex_u4_mode { off, scalar, utf16 };
```

- `off`: no `\u` escape.
- `scalar`: `\uHHHH` is one Unicode scalar value. A surrogate is an error.
- `utf16`: a high surrogate escape must have a low surrogate escape after it. The pair gives one code point, as in JSON.

```
enum class lenient_mode { off, drop, keep };
```

- `off`: an unknown escape `\c` is an error, as in C.
- `drop`: `\c` gives `c`, as in JavaScript.
- `keep`: `\c` gives `\c`, as in PHP, Perl and Ruby.


## Built-in profiles

| Profile | Quote | Escapes |
|---|---|---|
| `tgf_string` | `"` | `\a \b \f \n \r \t \v \\ \/ \"`, `\xH`, `\xHH`, `\uHHHH`, `\UHHHHHHHH` |
| `tgf_char` | `'` | the same escapes as `tgf_string`, with `\'` for the quote |
| `json` | `"` | `\b \f \n \r \t \\ \/ \"`, `\uHHHH` with UTF-16 pairs (RFC 8259) |
| `json_ascii` | `"` | the escapes of `json`. An encode writes each code point from U+0080 up as `\uHHHH`. |
| `json_wtf8` | `"` | the escapes of `json`, with `wtf8_surrogates` |
| `csv` | `"` | `""` gives `"`. No backslash escape. |
| `c_like` | `"` | `\a \b \f \n \r \t \v \\ \' \" \? \/`, greedy `\x`, `\uHHHH`, `\UHHHHHHHH`, octal |

No built-in profile is lenient.

The syntax of a TGF terminal allows only the escapes of `tgf_string`. So a TGF file with `@escape c_like` gets the escapes of `tgf_string`, and not the octal escapes.


## Results

```
using u32decoded = diagnostics::result<std::u32string>;
using decoded    = diagnostics::result<std::string>;
```

A decode gives a [`diagnostics::result`](diagnostics.md). A bad escape gives an error with the byte offset of the escape in the label `loc`, and the result has no value.


## decode

```
decoded decode(std::string_view body, const profile& p);
```

Decodes the escapes of `body` with the profile `p`. The result holds bytes. A code point escape gives its UTF-8 bytes. A `\x` or an octal escape gives one byte.


## u32decode

```
u32decoded u32decode(std::string_view body, const profile& p);
```

Decodes the escapes of `body` into code points. A `\x` or an octal escape gives one code point with the value of the escape. A byte of `body` that is not valid UTF-8 is an error.


## encode

```
std::string encode(std::string_view bytes, const profile& p);
std::string encode(std::u32string_view cps, const profile& p);
```

Writes a body that `decode` with the same profile reads back to the same text. The functions escape the quote, the prefix, each control code below U+0020 and U+007F.

A control code with a letter in `escape_chars` gets that letter, for example `\n`. Another control code gets the first form that the profile allows: an octal escape for `c_like`, then `\xHH`, `\uHHHH`, `\UHHHHHHHH` or an octal escape. A profile with no such form writes the control code raw.

With `ascii_only` or `wtf8_surrogates`, the byte form reads the UTF-8 first. A byte that is not valid UTF-8 stays as it is.


## utf8encode

```
decoded utf8encode(std::string_view utf8, const profile& p);
```

Encodes the code points of the UTF-8 text `utf8`, as `encode` does. A byte that is not valid UTF-8 stays as it is, and the result gets a warning with its offset.


## next_code_point

```
std::optional<char32_t> next_code_point(std::string_view text, size_t& at) noexcept;
```

Reads the code point of the UTF-8 or WTF-8 `text` at the byte offset `at`. On a success, `at` moves after the code point. A byte that starts no code point, and the end of the text, give `std::nullopt`, and `at` does not change.


## peek_wtf8_surrogate and wtf8_surrogate_offset

```
size_t peek_wtf8_surrogate(const utf8char* s, size_t n, char32_t& cp);
size_t wtf8_surrogate_offset(std::string_view bytes);
```

`peek_wtf8_surrogate` returns 3 when the `n` bytes at `s` start with the three bytes of a surrogate code point, and writes the code point into `cp`. Else it returns 0. UTF-8 refuses these bytes, but WTF-8 allows them.

`wtf8_surrogate_offset` returns the offset of the first such three bytes in `bytes`, or `std::string_view::npos`.


## Example

```
#include <cassert>
#include "utility/escapes.h"

using namespace idni::escapes;

int main() {
	auto a = decode("a\\tb\\u00e9", tgf_string);
	assert(a.has_value() && a.value() == "a\tb\xC3\xA9");

	auto b = decode("\\uD83D\\uDE00", json);
	assert(b.has_value() && b.value() == "\xF0\x9F\x98\x80");

	auto c = decode("\\a", json);
	assert(!c.has_value());

	assert(encode(std::string_view("say \"hi\"\n"), json)
		== "say \\\"hi\\\"\\n");
	assert(encode(std::string_view("a\"b"), csv) == "a\"\"b");
}
```
