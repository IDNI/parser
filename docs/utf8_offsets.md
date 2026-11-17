[back to index](../README.md#functions)

# utf8_offsets

```
#include "utility/utf8_offsets.h"
namespace idni;
```

`utf8_offsets` gives the byte offset of each code point position of a UTF-8 text. The constructor reads the text one time. A lookup reads the stored offsets only, so it does not read the text again.

A parser with the decoder `utf8_to_u32_conv` (see [recoders](recoders.md)) counts its positions in code points. Use `utf8_offsets` to get the bytes of a parse node from its position span.

The positions are the positions of `utf8_to_u32_conv`. The lead byte gives the length of a sequence, and only continuation bytes follow it. So a bad byte, or a cut sequence, is one position.

The object does not keep the text. It keeps one `size_t` for each position, and one more for the end.


## Constructor

```
explicit utf8_offsets(std::string_view text);
```

Reads `text` and stores the byte offset of each position.


## size

```
size_t size() const;
```

Returns the count of code point positions.


## byte_of

```
std::optional<size_t> byte_of(size_t pos) const;
```

Returns the byte offset of position `pos`. `byte_of(size())` returns the length of the text. A larger `pos` returns `std::nullopt`.


## byte_span

```
std::optional<std::pair<size_t, size_t>> byte_span(size_t from, size_t to) const;
```

Returns the bytes `[first, second)` of the positions `[from, to)`. When `from > to` or `to > size()`, it returns `std::nullopt`.


## Example

```
#include "utility/utf8_offsets.h"

const std::string text = "caf\xC3\xA9 bar";  // "café bar"
const idni::utf8_offsets offsets(text);
// offsets.size() == 8
// *offsets.byte_of(4) == 5, the byte after "é"
if (auto s = offsets.byte_span(5, 8)) {
	std::string_view word(text.data() + s->first, s->second - s->first);
	// word == "bar"
}
```
