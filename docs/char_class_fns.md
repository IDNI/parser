[back to index](../README.md#classes-and-structs)

# character class functions

A production rule can have many single terminals. You can give them as one function. The function takes a character and returns `true` if the character satisfies the rule.

For example, instead of a following rule:
```
digit => '0' | '1' | '2' | '3' | '4' | '5' | '6' | '7' | '8' | '9'.
```
you can create a function and pass it to the grammar when instantiated:
```
nonterminals nts;
char_class_fns cc;
prods ps, start(nts("start")), digit(nts("digit"));
ps(start, digit);
cc(nts.get("digit"), [](char c) { return (c >= '0') && (c <= '9'); });
grammar g(nts, ps, start, cc);
```

# char_class_fn

```
using char_class_fn = std::function<bool(T)>;
```

`char_class_fn` is a type used for character class functions.

Character class function takes a terminal character and returns `true` if a character is a part of a character class.

# char_class_fns

`char_class_fns` is a container for character class functions.

You give it to the constructor of a `grammar`.

## methods

### void operator()(size_t nt, const char_class_fn<T>& fn);

This operator adds a new char class function.

```
nonterminals<char> nts;
size_t binary_digit = nts("binary_digit");
char_class_fns<char> cc;
cc(binary_digit, [](char c) { return c == '0' || c == '1'; });
```

### bool is_fn(size_t nt) const;

Checks if the non-terminal with the id `nt` is a character class function.

```
cc.is_fn(binary_digit);
```

### void range(size_t nt, T lo, T hi);

This method adds the class of the terminals from `lo` to `hi`, both included.
It keeps the bounds in `ranges`. It does not check the bounds or the name.
Use `add_char_class_range()` to check them.

### bool is_range(size_t nt) const;

Checks if the non-terminal with the id `nt` is a range class.

### bool is_eof_fn(size_t nt) const;

Checks if the non-terminal with the id `nt` is the `eof` character class function.

```
cc.is_eof_fn(1);
```


## predefined character class functions

The library has common [character classes](charclasses.md). A helper function returns a `char_class_fns` container with one or more of these predefined functions.

### char_cc_fns\<T> predefined_car_classes(const std::vector\<std::string>& cc_fn_names, nonterminals<C, T>& nts);

`nts` is a reference to `nonterminals`. `cc_fn_names` is a vector of names of functions we want to use. Any of the following function names is available:

```
// { function name, predefined function used }

{ "eof",       charclasses::iseof<T>    },
{ "any",       charclasses::isany<T>    },
{ "ascii",     charclasses::isascii<T>  },
{ "alnum",     charclasses::isalnum<T>  },
{ "alpha",     charclasses::isalpha<T>  },
{ "blank",     charclasses::isblank<T>  },
{ "cntrl",     charclasses::iscntrl<T>  },
{ "digit",     charclasses::isdigit<T>  },
{ "graph",     charclasses::isgraph<T>  },
{ "lower",     charclasses::islower<T>  },
{ "printable", charclasses::isprint<T>  },
{ "punct",     charclasses::ispunct<T>  },
{ "space",     charclasses::isspace<T>  },
{ "upper",     charclasses::isupper<T>  },
{ "xdigit",    charclasses::isxdigit<T> },
{ "unicode_alnum",     charclasses::unicode::isalnum<T>  },
{ "unicode_alpha",     charclasses::unicode::isalpha<T>  },
{ "unicode_blank",     charclasses::unicode::isblank<T>  },
{ "unicode_cntrl",     charclasses::unicode::iscntrl<T>  },
{ "unicode_digit",     charclasses::unicode::isdigit<T>  },
{ "unicode_graph",     charclasses::unicode::isgraph<T>  },
{ "unicode_lower",     charclasses::unicode::islower<T>  },
{ "unicode_printable", charclasses::unicode::isprint<T>  },
{ "unicode_punct",     charclasses::unicode::ispunct<T>  },
{ "unicode_space",     charclasses::unicode::isspace<T>  },
{ "unicode_upper",     charclasses::unicode::isupper<T>  },
{ "unicode_xdigit",    charclasses::unicode::isxdigit<T> },
{ "unicode_xid_start", charclasses::unicode::isxid_start<T> },
{ "unicode_xid_continue", charclasses::unicode::isxid_continue<T> }
```

The parser matches `eof` only at the end of the input, by position. `any`
never matches there. So a class such as `any & ~ascii` never takes the end
of the input, and in a `char` grammar it takes a byte 0xFF.

A terminal 0 is a normal member of a class: a NUL byte of `char`, U+0000 of
`char32_t` or `false` of `bool`. The end of the input is never a terminal 0.

The names without a prefix are the plain classes. They answer as `<cctype>`
in the C locale, also for `char32_t`.
The names with the prefix `unicode_` are the Unicode classes.
For `char32_t` they use the Unicode tables.
For `char` they give the same answer as the plain class.
`unicode_xid_start` and `unicode_xid_continue` have no plain class. For
`char` they give the answer of `char32_t` for ASCII, and false above U+007F.

### char_cc_fns\<T> predefined_char_classes(const std::vector\<std::string>& cc_fn_names, const std::map\<std::string, std::string>& renames, nonterminals<C, T>& nts);

`renames` maps a predefined class to its new name.
The grammar then uses only the nonterminal of the new name for the class.
A renamed class loads also when `cc_fn_names` does not list it.
A class in `cc_fn_names` and in `renames` loads only under its new name.
All renames apply at the same time, so two classes can swap their names.
```
predefined_char_classes({ "space" }, { { "digit", "d" } }, nts);
predefined_char_classes({}, { { "digit", "alpha" }, { "alpha", "digit" } }, nts);
```
These are errors, and each error names the name:
- Two renames give the same new name.
- A new name is the name of a class that keeps its own name, for example `{ "digit" }` with `{ { "alpha", "digit" } }`.
- A name in `cc_fn_names` occurs two times.
- A class is not a predefined class.

`char_class_fns::renamed` keeps the source class of each renamed class, by its new name.
Only the parser generator reads it.

Example:
```
nonterminals nts;
char_cc_fns cc = predefined_char_classes({ "alpha", "digit", "space" }, nts);
prods ps;
// ... populate ps with production rules ...
grammar g(nts, ps, nts("start"), cc);
```


## code point and byte ranges

### result\<size_t> add_char_class_range(char_class_fns\<T>& cc, nonterminals\<C, T>& nts, char32_t lo, char32_t hi, const std::string& name = {});

This function adds the class of the terminal values from `lo` to `hi`, both included: code points for `char32_t`, bytes for `char`.
The value is the id of the class nonterminal.
The predicate is `lo <= c && c <= hi`, with unsigned values. So a `char` range can cross 0x7F/0x80.
The parser uses it as any other class.

An empty `name` gives the name `__E_range_<lo>_<hi>`, with each bound in hex.
For example, the range from U+0061 to U+007A has the name `__E_range_0061_007A`.
The same range gets the same name each time. Shaping inlines a node of this name.

Only `char` and `char32_t` terminals take a range.
A `char32_t` range holds code points and ends at U+10FFFF or below.
A `char` range holds bytes and ends at 0xFF or below.
A `char` range with an end above 0x7F is a byte range. Its name and its texts use `0xHH` ends.
For example, the bytes from 0x80 to 0xBF give the name `__E_range_x80_xBF`.
A `char` range at or below 0x7F keeps the `U+` texts, because there a byte and a code point are equal.
In TGF, a `char` grammar writes a byte range as `'\x80'..'\xBF'`. See [terminals](tau_grammar_format.md#terminals).

These are errors, and `cc` does not change:
- `lo` is above `hi`.
- `hi` is above the limit of the terminal type.
- `lo` or `hi` is a surrogate code point, from U+D800 to U+DFFF.
- `cc` already has a different class of the name.

```
nonterminals<char, char32_t> nts;
auto cc = predefined_char_classes<char, char32_t>({}, nts);
auto lower = add_char_class_range<char, char32_t>(cc, nts, U'a', U'z', "lower_latin");
auto emoji = add_char_class_range<char, char32_t>(cc, nts, 0x1F600, 0x1F64F);
```

`char_class_fns::ranges` keeps the bounds of each range by its nonterminal.
A range is not a derived class. The grammar keeps it when `derive-char-classes` changes.

The grammar option `char-classes` writes a range as the entry `U+0061..U+007A as lower_latin`.
It writes a byte range as the entry `0x80..0xBF as __E_range_x80_xBF`.
An entry without `as name` gets the name `__E_range_<lo>_<hi>`.
With `char` terminals, an entry has two `0xHH` ends or two `U+` ends at or below U+007F.
A `U+` end above U+007F names a code point, not a byte, so such an entry is an error.
With other terminals, an entry has `U+` ends only.
The parser generator writes the bounds of each range.
The generated parser adds each range again with `char_class_fns::range()`.

### Values above Unicode code points

For char32_t terminals, `above(nt, ranges)` gives the values a caller class accepts above U+10FFFF, excluding the invalid terminal.
Each range includes both bounds. An empty list means that the class accepts no value in this region.
Without a hint, a caller class keeps dependent rules on the item engine. The grammar checks hints against the predicate at selected bounds.
It warns about reversed ranges, bounds below U+110000, the invalid value, and a predicate that differs from its hint.
