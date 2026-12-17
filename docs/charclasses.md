[back to index](../README.md#classes-and-structs)

# charclasses

The library gives character class functions like the functions of `<cctype>`.
All functions are in the namespace `idni::charclasses`.
To use them without the rest of the library, include only `charclasses.h`.

Each function is a template on the character type `C`.
`C` is `char`, `char32_t` or another integral type.
Another integral type, such as `unsigned int`, converts to `char32_t` and
gets the `char32_t` answer.

There are two sets of the twelve character class functions.
The plain set is in `idni::charclasses`.
The Unicode set has the same names and is in `idni::charclasses::unicode`.
```
template <typename C> bool isalnum(C c);
template <typename C> bool isalpha(C c);
template <typename C> bool isblank(C c);
template <typename C> bool iscntrl(C c);
template <typename C> bool isdigit(C c);
template <typename C> bool isgraph(C c);
template <typename C> bool islower(C c);
template <typename C> bool isprint(C c);
template <typename C> bool ispunct(C c);
template <typename C> bool isspace(C c);
template <typename C> bool isupper(C c);
template <typename C> bool isxdigit(C c);
```

Three more functions work for each character type:
```
template <typename C> bool iseof(C c);   // c is the invalid value of a 32-bit type: always false for char
template <typename C> bool isany(C c);   // !iseof(c)
template <typename C> bool isascii(C c); // c <= 0x7F
```

The parser matches `eof` only at the end of the input, by position. `any`
never matches there. A byte 0xFF in a `char` input is input, and `any`
matches it.

## Plain classes

The plain classes give the answer of `<cctype>` in the C locale.

- The `char` functions call the `<cctype>` function of the same name.
  They cast the character to `unsigned char` before the call.
- The `char32_t` functions give the same answer for ASCII.
  A code point above U+007F is in no plain class.
  For example, `isdigit<char32_t>` is false for the code point U+0663.

## Unicode classes

The Unicode classes in `idni::charclasses::unicode` use real Unicode classes.

- The `char` functions give the same answer as the plain `char` functions.
- The `char32_t` functions read one bit from a lookup table in
  `unicode/<version>/charclasses_unicode.generated.h`.
  A code point above U+10FFFF has no class, so each function returns false.
  The end of file value is above U+10FFFF, so it also has no class.

The table uses these Unicode properties:

| function | Unicode property |
|---|---|
| `isalpha` | Alphabetic |
| `isupper` | Uppercase |
| `islower` | Lowercase |
| `isdigit` | General Category Nd, all decimal digits and not only 0 to 9 |
| `isxdigit` | `isdigit`, A to F, a to f, and the fullwidth A to F and a to f |
| `isalnum` | `isalpha` or `isdigit` |
| `isspace` | White_Space |
| `isblank` | U+0009 (TAB) or General Category Zs |
| `iscntrl` | General Category Cc |
| `ispunct` | General Category P, and the ASCII symbols that `<cctype>` counts |
| `isgraph` | Not `iscntrl`, not `isspace`, not U+0000, and not in the categories Cn, Cs, Cf, Zl or Zp |
| `isprint` | `isgraph` or General Category Zs |

For ASCII, the table gives the same result as `<cctype>` in the C locale.
The ASCII symbols in `ispunct` are ``$ + < = > ^ ` | ~``.
TAB is blank, but it is not printable.

The Unicode set has two more functions for identifiers, as in UAX #31.
They have no plain function:
```
template <typename C> bool isxid_start(C c);    // XID_Start
template <typename C> bool isxid_continue(C c); // XID_Continue
```

- The `char32_t` functions read the properties of the same names from
  `DerivedCoreProperties.txt`, through `is_xid_start` and `is_xid_continue`
  of `unicode_properties.h`.
- The `char` functions give the `char32_t` answer for ASCII, and false
  above U+007F. So `A` to `Z` and `a` to `z` start an identifier, and the
  digits and `_` continue it.

## Unicode properties

`src/utility/unicode_properties.h` gives more properties of one code point,
in the namespace `idni::charclasses::unicode`.
Each function takes a `char32_t`.
A value above U+10FFFF has no property.

| function | result |
|---|---|
| `decimal_digit_value(cp)` | The value 0 to 9 when Numeric_Type is Decimal, else no value |
| `has_digit_value(cp)` | True when Numeric_Type is Decimal or Digit, for example U+00B2 |
| `is_letter(cp)` | True for the General Category Lu, Ll, Lt, Lm or Lo. A mark is no letter |
| `has_numeric_value(cp)` | True when Numeric_Type is Decimal, Digit or Numeric, for example U+00BD |
| `is_cased(cp)` | True for the property Cased |
| `is_case_ignorable(cp)` | True for the property Case_Ignorable |
| `is_xid_start(cp)` | True for the property XID_Start. U+005F and U+037A have no XID_Start |
| `is_xid_continue(cp)` | True for the property XID_Continue, for example U+005F or U+00B7 |
| `is_mark(cp)` | True for the General Category Mn, Mc or Me, for example U+0300 or U+0903 |
| `to_lower(cp)` | The simple lowercase mapping, or `cp` |
| `to_lower_full(cp, out)` | Appends the unconditional full lowercase mapping to `out`, else the simple one |
| `to_lower_full(text, out)` | Appends the full lowercase mapping of each code point of `text` to `out`, with the Final_Sigma rule |
| `to_upper(cp)` | The simple uppercase mapping, or `cp` |
| `to_upper_full(cp, out)` | Appends the unconditional full uppercase mapping to `out`, else the simple one. U+00DF gives `SS` |
| `to_upper_full(text, out)` | Appends the full uppercase mapping of each code point of `text` to `out` |

## Bidi class

`src/utility/bidi_class.h` gives the Bidi_Class of one code point,
in the namespace `idni::charclasses::unicode`.
The values come from `extracted/DerivedBidiClass.txt`.

| name | result |
|---|---|
| `bidi_class` | An `enum class` of the 23 classes of UAX #9, in the order of its table 4: `L`, `R`, `AL`, `EN`, `ES`, `ET`, `AN`, `CS`, `NSM`, `BN`, `B`, `S`, `WS`, `ON`, `LRE`, `LRO`, `RLE`, `RLO`, `PDF`, `LRI`, `RLI`, `FSI`, `PDI` |
| `bidi_class_of(cp)` | The class of `cp` |

A code point without a data line gets the class of its `@missing` line.
For example, U+05FF is unassigned, and the Hebrew block gives it `R`.
A value above U+10FFFF gets the default of the whole range, `L`.

```
using namespace idni::charclasses::unicode;
bidi_class_of(U'a') == bidi_class::L;
bidi_class_of(0x05D0) == bidi_class::R;
```

## Joining type

`src/utility/joining_type.h` gives the Joining_Type of one code point,
in the namespace `idni::charclasses::unicode`.
The values come from `extracted/DerivedJoiningType.txt`.
The CheckJoiners rule of UTS #46 uses them.

| name | result |
|---|---|
| `joining_type` | An `enum class` of the 6 types, in the order of `PropertyValueAliases.txt`: `C`, `D`, `L`, `R`, `T`, `U` |
| `joining_type_of(cp)` | The type of `cp` |

A code point without a data line and a value above U+10FFFF get `U` (Non_Joining).

```
using namespace idni::charclasses::unicode;
joining_type_of(0x0628) == joining_type::D;
joining_type_of(0x200D) == joining_type::C;
```

## IDNA mapping

`src/utility/idna_mapping.h` gives the line of one code point in the
`IdnaMappingTable.txt` of UTS #46, in the namespace `idni::charclasses::unicode`.

| name | result |
|---|---|
| `idna_status` | An `enum class` of the 5 status values: `valid`, `mapped`, `deviation`, `disallowed`, `ignored` |
| `idna_mapping` | A struct with the `status` and the `mapping` as a `std::u32string_view` |
| `idna_mapping_of(cp)` | The status and the mapping of `cp` |

The mapping is empty for the status `valid`, `disallowed` and `ignored`.
The deviation code points U+200C and U+200D also have an empty mapping.
A value above U+10FFFF is `disallowed`.

```
using namespace idni::charclasses::unicode;
idna_mapping_of(U'A').mapping == U"a";
idna_mapping_of(0x00DF).status == idna_status::deviation;
```

The section [Python string classes](#python-string-classes) uses these functions for the rules of the Python `str` methods.
The one code point form of `to_lower_full` has no mapping that needs the
context. The text form has the one rule of the full mapping that needs
the context and no language: U+03A3 gives U+03C2 at the end of a word.
The rules for one language, such as Turkish or Lithuanian, are not here.
No uppercase mapping needs the context, so both forms of `to_upper_full`
give the same mapping for each code point.

The parser build option `TAU_PARSER_UNICODE_VERSION` selects one Unicode
table set for all classes and properties. The allowed values are `17.0.0`
(default) and `16.0.0`.

<a id="python-string-classes"></a>
## Python string classes

`src/utility/python_charclasses.h` gives the character classes of the CPython `str` methods,
in the namespace `idni::charclasses::python`.
Each class function takes one `char32_t` and returns `true` when the Python method returns `True` for a string of that one code point.
A value above U+10FFFF is in no class.
The functions use the tables of the Unicode properties.
`unicode::decimal_digit_value` gives the value of the digits that Python `int()` reads.

| function | Python method | result |
|---|---|---|
| `isdecimal(c)` | `str.isdecimal` | True when Numeric_Type is Decimal |
| `isdigit(c)` | `str.isdigit` | True when Numeric_Type is Decimal or Digit, for example U+00B2 |
| `isnumeric(c)` | `str.isnumeric` | True when Numeric_Type is Decimal, Digit or Numeric, for example U+00BD |
| `isalpha(c)` | `str.isalpha` | True for the General Category Lu, Ll, Lt, Lm or Lo |
| `isalnum(c)` | `str.isalnum` | `isalpha` or `isnumeric` |
| `isspace(c)` | `str.isspace` | True for White_Space and for the Bidi_Class WS, B and S |
| `isprintable(c)` | `str.isprintable` | True for U+0020, and for no General Category Cc, Cf, Cs, Co, Cn, Zl, Zp or Zs |
| `lower(s, out)` | `str.lower` | Appends the full lowercase mapping of `s` to `out`, with the Final_Sigma rule |
| `upper(s, out)` | `str.upper` | Appends the full uppercase mapping of `s` to `out` |
| `lower(text)` | `str.lower` | The lowercase of the UTF-8 `text` as a `result<std::string>`. Invalid UTF-8 gives `code::invalid_utf8` with the byte offset in the label `offset` |
| `upper(text)` | `str.upper` | The uppercase of the UTF-8 `text` as a `result<std::string>`, with the same error as `lower(text)` |

## Names in a grammar

A grammar names a plain class with its short name, for example `digit`.
It names a Unicode class with the prefix `unicode_`, for example
`unicode_digit`.
See [character class functions](char_class_fns.md) for the full list.

## Unicode tables

The Unicode classes read the tables in
`src/utility/unicode/<version>/charclasses_unicode.generated.h`, and the
Unicode properties read the tables in
`src/utility/unicode/<version>/unicode_properties.generated.h`.
The selected `<version>` is the value of `TAU_PARSER_UNICODE_VERSION`.
The Bidi_Class reads the tables in
`src/utility/unicode/<version>/bidi_class.generated.h`.
The NFC normalization reads the tables in
`src/utility/unicode/<version>/normalization.generated.h`.
The Joining_Type reads the tables in
`src/utility/unicode/<version>/joining_type.generated.h`, and the IDNA
mapping reads the tables in
`src/utility/unicode/<version>/idna_mapping.generated.h`.
The script `tools/unicode/gen_charclasses.py` writes the headers from the
Unicode Character Database into `src/utility/unicode/<version>/`.
It also copies `NormalizationTest.txt` and `IdnaTestV2.txt` into
`tests/fixtures/unicode/<version>/`.
When `LICENSE-UNICODE.txt` is missing there, the script downloads it.
Do not edit the headers by hand.
Change the script and run it again.

To write the headers again, run this command from the parser root:
```
python3 tools/unicode/gen_charclasses.py
```

The script downloads `UnicodeData.txt`, `DerivedCoreProperties.txt`,
`PropList.txt`, `SpecialCasing.txt`, `extracted/DerivedNumericType.txt`,
`extracted/DerivedBidiClass.txt`, `extracted/DerivedCombiningClass.txt`,
`extracted/DerivedJoiningType.txt`, `DerivedNormalizationProps.txt`,
`NormalizationTest.txt` and `ReadMe.txt` of the selected version into
`~/.cache/idni-ucd/<version>/`.
It downloads `IdnaMappingTable.txt` and `IdnaTestV2.txt` of the same version into the subfolder `idna`.
Unicode 17.0.0 and later keep these files in `Public/<version>/idna/`.
Older versions keep them in `Public/idna/<version>/`.
The script stops with an error when a file is missing.
It also stops when the version in one of these files is not the version that
the script asks for.
`UnicodeData.txt` has no version line, so `ReadMe.txt` gives its version.
The `@missing` lines of `DerivedBidiClass.txt` and `DerivedJoiningType.txt` are comments.
The script reads them first and uses them as the defaults of their ranges.
A data line has priority over a default.
It needs Python 3 and no other package.

Arguments:
- `--unicode-version <version>` downloads the files of a different Unicode version.
- `--cache-dir <dir>` keeps the downloaded files in a different folder.
- `--ucd-dir <dir>` reads the files from a local folder and downloads none of them.
  The folder keeps the `Derived*.txt` files of the UCD folder `extracted` in its subfolder `extracted`.
  It keeps `IdnaMappingTable.txt` and `IdnaTestV2.txt` in its subfolder `idna`.
- `--output <file>` writes the header of the classes to a different file.
- `--properties-output <file>` writes the header of the properties to a different file.
- `--bidi-output <file>` writes the header of the Bidi_Class to a different file.
- `--normalization-output <file>` writes the header of the normalization tables to a different file.
- `--joining-output <file>` writes the header of the Joining_Type to a different file.
- `--idna-output <file>` writes the header of the IDNA mapping to a different file.
- `--selftest` checks the tables against the data files and the ASCII `<cctype>` classes.
  It checks the Bidi_Class of each assigned code point against `UnicodeData.txt`.
  It writes no file.
