[back to index](../README.md#features)

# IRI grammar

`src/format/iri/iri.tgf` is the grammar of an IRI of RFC 3987 section 2.2.
It also has the rules of RFC 3986 that RFC 3987 uses.
A URI is an IRI with only ASCII characters, so the grammar also reads a URI.

The generated parser is `iri_parser` in `src/format/iri/iri_parser.generated.h`.
The table of the grammar is in `iri_parser.generated.cpp`, which the parser library compiles.
The parser reads UTF-8 text and gives the code points to the grammar.
Malformed UTF-8 and a surrogate in the text stop the parse.

```
#include "format/iri/iri_parser.generated.h"

std::string s = "http://[::1]:80/a?b#c";
auto r = iri_parser::instance().parse(s.data(), s.size());
// r.found == true
```

The start rule is `iri_reference`, an IRI or a relative reference.
Use `parse_options.start` to start the parse at another rule, for example `iri_parser::iri`,
`iri_parser::absolute_iri`, `iri_parser::ipv6address` or `iri_parser::ipv4address`.

```
iri_parser::parse_options po;
po.start = iri_parser::ipv6address;
std::string a = "1:2::8";
iri_parser::instance().parse(a.data(), a.size(), po).found; // true
```

## The rules

- RFC 3986 takes the first alternative that matches.
  The parser does the same with auto-disambiguation and the order of the alternatives.
  For example, `http://127.0.0.1/` has the host `ipv4address`, not `ireg_name`.
  `http://0177.0.0.1/` has the host `ireg_name`.
- `ipv6address` has the nine alternatives of RFC 3986 section 3.2.2, in the RFC order.
  The grammar writes a counted repetition `6( h16 ":" )` in full,
  and a repetition `*3( h16 ":" )` as the helper rule `h16_colon_upto_3`.
- `ucschar` and `iprivate` use the code point ranges of RFC 3987, for example the range from U+00A0 to U+D7FF.
  `iprivate` is legal only in `iquery`.
- `alpha`, `digit` and `hexdig` are ASCII only.
- An empty part and an absent part are different.
  `http://h?` has an empty `iquery` node. `http://h` has no `iquery` node.
- The shaped tree keeps the nodes `h16`, `ls32`, `ipv4address` and `dec_octet`.
  The tree inlines `alpha`, `digit`, `hexdig`, `h16_colon` and the `h16_colon_upto_<n>` helpers.

## IP address bytes

`src/format/iri/iri_ip.h` reads the bytes of an IP address with the IRI parser.
It uses no system header and no network code.

```
diagnostics::result<std::array<uint8_t, 4>>  format::iri::ipv4_bytes(std::string_view text);
diagnostics::result<std::array<uint8_t, 16>> format::iri::ipv6_bytes(std::string_view text);
```

- The parse starts at `ipv4address` or `ipv6address` and must take the whole text.
- A pre-order walk over the parse tree collects each `h16` and `dec_octet` in source order.
- A dotted tail gives the last two 16-bit groups. A `::` gives the missing zero groups.
- The bytes are in network order: each 16-bit group gives its high byte first.
- The two functions use the shared IRI parser, so only one thread may call them at a time.
  `format::json` reads with a parser object for each thread, see [Threads and the tree store](threads.md).
- Each different address text adds nodes to the shared tree pool, and `iri_parser::tree::gc()` frees the nodes that no handle keeps.

| text | bytes |
|---|---|
| `127.0.0.1` | `7f 00 00 01` |
| `::1`, `0::1`, `0:0:0:0:0:0:0:1`, `::0.0.0.1` | 15 zero bytes, then `01` |
| `::ffff:127.0.0.1`, `::FFFF:7f00:1` | 10 zero bytes, then `ff ff 7f 00 00 01` |
| `::127.0.0.1` | 12 zero bytes, then `7f 00 00 01` |

A text that is not the whole rule is an error with the code `invalid_argument`.
The message is `not an IPv4 address` or `not an IPv6 address`, and the label `value` has the text.
A text longer than 15 bytes for `ipv4_bytes`, or longer than 45 bytes for `ipv6_bytes`, gets no parse.
Its error has the labels `size` and `limit`, and no label `value`.
These texts are errors:
- trailing text or a space, and an embedded NUL byte, for example `127.0.0.1\0x`;
- a short or octal IPv4 form, for example `127.1` or `0177.0.0.1`;
- brackets, for example `[::1]`;
- a zone id, for example `::1%eth0`.

## Check an IRI, a URI and the bidi rules

`src/format/iri/iri.h` has three checks on the IRI parser.

```
bool format::iri::is_iri(std::string_view text);
bool format::iri::is_uri(std::string_view text);
diagnostics::result<void> format::iri::bidi_ok(std::string_view text);
```

- `is_iri` is true when the whole text is the rule `iri`: an IRI with a scheme.
  A fragment is legal. Any scheme is legal, for example `urn:isbn:0451450523` or `x:y`.
  A relative reference, for example `//h/p`, `/p` or `p`, is no IRI.
  The empty text, malformed UTF-8, a surrogate and a NUL byte are no IRI.
  A literal bidi format character (U+200E, U+200F, U+202A to U+202E) is no IRI by RFC 3987 section 4.1, but its percent triplet is legal.
- `is_uri` is true when the text is an IRI and each byte is ASCII.
  A percent triplet is syntax, so `x:/%FF` is a URI.
  `http://résumé.example.org` is no URI, and `http://r%C3%A9sum%C3%A9.example.org` is a URI.
- `bidi_ok` checks the bidi rules of RFC 3987 section 4.2.

`is_iri` and `is_iri_reference` build no parse tree. The rules `iri` and `iri_reference` are regular, so each check
runs only the DFA of its rule with `parser::matches`.

### The bidi rules

RFC 3987 gives the bidi rules as SHOULD rules. Thus `is_iri` accepts an IRI that breaks them.
`bidi_ok` checks them separately and reports each rule that fails.

The check applies to each component alone, one by one, not to the whole IRI.
The components are `iuserinfo`, each dot-separated label of `ireg_name`, each path segment, `iquery` and `ifragment`.
For each component that holds a character of the Bidi_Class R or AL:

| rule | the component must |
|---|---|
| `mixed` | hold no character of the Bidi_Class L |
| `start` | start with an R or AL character |
| `end` | end with an R or AL character |

A digit (EN or AN) is legal only inside such a component.
For example, `http://ab.CDE123FGH.ij/` passes and `http://ab.cd.ef/GH1/` fails with `end`.
The upper case letters stand for right-to-left letters, as in RFC 3987 section 4.4.

The check does not decode a percent triplet.
Each character of the triplet counts as it is: `%` is ET, a digit is EN and a hex letter is L.
Thus `%D7%90` in a right-to-left segment breaks the `mixed` rule.

A text that is no IRI is an error with the code `invalid_argument`, the message `not an IRI` and the text in the label `value`.
Each failed rule is an error with the code `invalid_argument`.
Its labels are `rule`, `component` (the grammar name, for example `isegment`) and `value` (the text of the component).

The three functions use the shared IRI parser, so only one thread may call them at a time.
The same rule applies to `format::json`.

## Read the parts of a URI and resolve a reference

`src/format/iri/iri.h` reads the parts of a URI and its port, and resolves a reference.

```
diagnostics::result<format::iri::uri_parts> format::iri::parse_uri(std::string_view text);
diagnostics::result<std::optional<std::uint16_t>> format::iri::uri_port(
	const format::iri::uri_parts& parts);
diagnostics::result<std::string> format::iri::resolve(std::string_view base,
	std::string_view reference);
std::string format::iri::remove_dot_segments(std::string_view path);
```

- `parse_uri` reads the parts of `text` when it is a URI of RFC 3986: the whole text is the rule `iri`, and each byte is ASCII.
  A relative reference, for example `//h/p`, is no URI.
- `uri_port` reads the port of `parts` as a number from 0 to 65535.
- `resolve` resolves `reference` against `base` by RFC 3986 section 5.2, and gives the target IRI as a new string.
- `remove_dot_segments` removes complete `.` and `..` path segments by RFC 3986 section 5.2.4.

### The parts

`uri_parts` holds views into the text passed to `parse_uri`.
Each view points into that text, so the caller keeps the text alive while it uses the parts.
A view is the text as it stands: a percent triplet is not decoded.
An absent optional part and an empty view are different.

| field | type | value |
|---|---|---|
| `scheme` | `std::string_view` | the scheme |
| `authority` | `std::optional<std::string_view>` | absent without `//` |
| `userinfo` | `std::optional<std::string_view>` | absent without `@` |
| `host` | `std::optional<std::string_view>` | present with an authority, can be empty |
| `kind` | `std::optional<host_kind>` | present with a host: `ip_literal`, `ipv4` or `reg_name` |
| `port` | `std::optional<std::string_view>` | absent without `:`, empty for `host:` |
| `path` | `std::string_view` | can be empty |
| `query` | `std::optional<std::string_view>` | absent without `?` |
| `fragment` | `std::optional<std::string_view>` | absent without `#` |

```
std::string s = "https://user:pw@example.com:8443/a/b?x=1#top";
auto r = format::iri::parse_uri(s);
// r->scheme == "https", *r->userinfo == "user:pw", *r->host == "example.com"
// *r->kind == host_kind::reg_name, *r->port == "8443", r->path == "/a/b"
// *r->query == "x=1", *r->fragment == "top"
```

- `http://[::1]:80` has the kind `ip_literal`, and `http://127.0.0.1` has the kind `ipv4`.
- `file:///etc` has an empty host of the kind `reg_name`, and the path `/etc`.
- `mailto:a@b.c` has no authority, no host and no kind. Its path is `a@b.c`.
- `http://h:` has an empty port. `http://h` has no port.

A text with a byte of 0x80 or more, or a text that is not the whole rule `iri`, is an error.
Its code is `invalid_argument`, its message is `not an IRI`, and the label `value` has the text.

### The port

`uri_port` gives no value and no error when the port is absent.
Leading zeros are allowed: the port `0080` is 80.

```
std::string s = "http://h:0080";
auto r = format::iri::parse_uri(s);
auto p = format::iri::uri_port(*r);
// **p == 80
```

Each error has the code `invalid_argument`, and the label `value` has the port text.

| message | the port |
|---|---|
| `a port is empty` | is empty, for example in `http://h:` |
| `a port is not decimal digits` | has a byte other than `0` to `9`, for example `8a` |
| `a port is above 65535` | is above 65535, for example `65536` |

The grammar allows only digits in a port, so `parse_uri` gives no port with another byte.
A `uri_parts` that the caller fills can have one.

### Resolve a reference

A reference with a scheme is absolute: `resolve` keeps its parts and removes only its dot segments.
`base` must be an IRI with a scheme. A base fragment has no effect.
`reference` must be an IRI reference: an IRI or a relative reference.
Both can hold characters other than ASCII.
The result copies the text of each part as it stands: it decodes no percent triplet and changes no case.

| `reference` against `http://a/b/c/d;p?q` | result |
|---|---|
| `g` | `http://a/b/c/g` |
| `../g` | `http://a/b/g` |
| `/g` | `http://a/g` |
| `//g` | `http://g` |
| `?y` | `http://a/b/c/d;p?y` |
| `#s` | `http://a/b/c/d;p?q#s` |
| `g:h` | `g:h` |
| `http:g` | `http:g` |

```
auto r = format::iri::resolve("http://a/b/c/d;p?q", "../g");
// *r == "http://a/b/g"
```

A `base` that is not the whole rule `iri`, for example `//h/p`, is an error with `base` in the label `value`.
A `reference` that is not the whole rule `iri_reference` is an error with `reference` in the label `value`.
Each error has the code `invalid_argument` and the message `not an IRI`.

`remove_dot_segments` takes a path and gives the path with no complete `.` and `..` segments.
It reads no IRI syntax and gives no error.

```
format::iri::remove_dot_segments("/a/b/c/./../../g"); // "/a/g"
format::iri::remove_dot_segments("mid/content=5/../6"); // "mid/6"
```

`parse_uri` and `resolve` use the shared IRI parser, so only one thread may call them at a time.
`uri_port` and `remove_dot_segments` use no parser.

## The base IRI of a reader

`format::iri::base_chain` keeps the current base IRI of a reader, for example for `xml:base`, `@base` or `BASE`.
It resolves each base and each reference by RFC 3986 section 5.2, with `parse_base()` and `resolve()`.

```
diagnostics::result<void>        set(std::string_view iri);
diagnostics::result<std::string> resolve(std::string_view ref) const;
const std::string&               text() const;
bool                             empty() const;
```

- The first `set()` takes only an IRI with a scheme.
  Each later `set()` resolves the text against the current base, and the result becomes the new base.
- The first base also resolves against itself, so it loses its dot segments as a later base does.
  For example, `set("http://a/b/../c")` gives the base `http://a/c` as the first base and as a later base.
- `text()` keeps the fragment of the base. The fragment has no effect on a resolution (RFC 3986 section 5.1).
  Thus resolve a fragment such as `#id` with `resolve()`. Do not append it to `text()`.
- With no base, `resolve()` gives the reference when `is_iri_reference()` accepts it.
  With a base, `resolve()` gives the reference resolved against the base.
- A failure is an error with the code `invalid_argument`, the message `not an IRI` and the text in the label `value`.
  A failed `set()` keeps the current base.
- The class has no rule of a reader. The reader decides if a relative first base is an error, and it writes its own error text.

```
format::iri::base_chain b;
b.set("http://a/b/c/d;p?q");   // the first base
b.set("../e/");                 // the base is now http://a/b/e/
b.resolve("g").value();         // "http://a/b/e/g"
b.set("%zz");                   // an error: the base stays http://a/b/e/
```

### The resolve cache

The class keeps the resolved IRI of each reference for the current base. The cache is on by default.
`resolve()` is `const`, but it writes the cache. Thus use one object in one thread only.
The class also uses the shared IRI parser, so the thread rule of `is_iri` applies.
A read of RDF/XML repeats its references, for example `rdf:resource="#Pizza"`.
On five OWL files the cache saves about 19 percent of the instructions of a read and its resolve loop.

```
void enable_cache(base_chain::cache_bound bound = {});
void disable_cache();
bool cache_enabled() const;
std::size_t cache_size() const;
```

- `cache_bound` has two limits: `entries` (default 4096) and `reference_length` (default 256 bytes).
- A full cache adds no new entry. A reference longer than `reference_length` gets no entry.
  The result is the same with an entry and with no entry.
- A failed resolve gets no entry. The error is the same each time.
- Each `set()` that succeeds starts an empty cache.
- A copy of a `base_chain` keeps the base and the bound, but it starts with an empty cache.
  Thus a scope can copy the chain of its parent and call `set()` with no copy of the entries.
  A move keeps the entries.


## The IRI value

`format::iri::value` holds an IRI reference of RFC 3987 as its parts. It can be relative.

```
diagnostics::result<value> format::iri::parse(std::string_view text);          // rule iri_reference
diagnostics::result<value> format::iri::parse_absolute(std::string_view text); // rule iri
std::string format::iri::to_string(const value& v);
std::ostream& operator<<(std::ostream& os, const value& v);
```

- A text that is not the rule is an error with the code `invalid_argument`, the message `not an IRI` and the text in the label `value`.
- `to_string()` never fails. It gives the text by RFC 3986 section 5.3. `to_string(parse(t).value())` is `t`.
- `operator==` compares the parts as they are, with no normalization.
- An absent part and an empty part are different, as in the grammar.
  An absent part is an empty `std::optional`. An empty part is a present empty text.
  `http://h?` has an empty query, and `http://h` has no query. `http://h:` has an empty port.
- The path is always present, and it can be empty. A scheme is never empty.

### The getters

| getter | return type | rule |
|---|---|---|
| `scheme()` | `std::optional<std::string_view>` | `scheme` |
| `authority()` | `std::optional<std::string>` | `iauthority` |
| `userinfo()` | `std::optional<std::string_view>` | `iuserinfo` |
| `host()` | `std::optional<std::string_view>` | `ihost` |
| `kind()` | `std::optional<host_kind>` | `ip_literal`, `ipv4address` or `ireg_name` |
| `port()` | `std::optional<std::string_view>` | `port` |
| `port_number()` | `diagnostics::result<std::optional<std::uint16_t>>` | `port`, with the errors of `uri_port()` |
| `path()` | `std::string_view` | `ipath` |
| `query()` | `std::optional<std::string_view>` | `iquery` |
| `fragment()` | `std::optional<std::string_view>` | `ifragment` |
| `is_absolute()` | `bool` | true with a scheme |

The table "Names" below gives the RFC name of each rule.

### The setters

Each setter checks its part with the grammar. A failed setter keeps the value as it is, so a value is always an IRI reference.
The error has the code `invalid_argument`, the grammar name of the part in the label `component` and the text in the label `value`.

| setter | check |
|---|---|
| `set_scheme(s)` | rule `scheme` |
| `clear_scheme()` | the path is then a path with no scheme: no `:` in the first segment |
| `set_authority(a)` | rule `iauthority`, and the path is empty or starts with `/` |
| `clear_authority()` | the path does not start with `//` |
| `set_userinfo(u)` | rule `iuserinfo`, and an authority is present |
| `set_host(h)` | rule `ihost`. With no authority, it makes an authority with only the host |
| `set_port(p)` | rule `port`, and an authority is present. A `std::uint16_t` is also legal |
| `set_path(p)` | the path rule of the other parts, see below |
| `set_query(q)` | rule `iquery` |
| `set_fragment(f)` | rule `ifragment` |

`clear_userinfo()`, `clear_port()`, `clear_query()` and `clear_fragment()` cannot fail, so they return nothing.

The path rule of RFC 3986 section 3.3 and section 4.2:

| parts | path |
|---|---|
| an authority | `ipath_abempty`: empty, or starts with `/` |
| a scheme and no authority | `ipath_absolute`, `ipath_rootless` or `ipath_empty`: it does not start with `//` |
| no scheme and no authority | `ipath_absolute`, `ipath_noscheme` or `ipath_empty`: no `:` in the first segment |

The setters check only the grammar. They do not check the bidi rules, the same as `is_iri`.
To check the bidi rules of a value, call `bidi_ok(to_string(v))`.

`parse()`, `parse_absolute()`, `value::resolve()` and the setters use the shared IRI parser.
Thus only one thread may use them at a time, as for `is_iri`.

### Resolve against a value

```
diagnostics::result<value> value::resolve(std::string_view ref) const;
```

It resolves `ref` against the value by RFC 3986 section 5.2 with `resolve()` on components.
The value must have a scheme, as a base of `parse_base()`. Else the result is the error `not an IRI`.
`resolution` has the field `fragment`, so the result value comes from the components with no new parse of the text.

### A path that starts with `//` and no authority

With no authority, a path cannot start with `//` (RFC 3986 section 3.3).
A resolve can make such a path, for example `foo:/.//bar` against itself gives the path `//bar`.
The text `foo://bar` then reads `bar` as the authority.
Thus a resolve puts the dot segment `/.` before such a path, in the text and in the components.
`resolve("foo:/.//bar", "foo:/.//bar")` gives `foo:/.//bar`, and the components have the path `/.//bar`.
A later resolve removes the dot segment again, and puts it back.
A value never holds such a path: `set_path("//bar")` with no authority is an error.

## Normalize a value

```
value format::iri::normalize(const value& v);
```

`normalize()` does the syntax-based normalization of RFC 3986 section 6.2.2 and the NFC of RFC 3987 section 5.3.2.2.
It does no IDNA. It never fails, and the result is again a value.

| step | RFC | example |
|---|---|---|
| the scheme and the host in lower case (ASCII letters only) | RFC 3986 6.2.2.1 | `HTTP://Example.COM/` gives `http://example.com/` |
| upper case hex digits in each percent triplet | RFC 3986 6.2.2.1 | `%7b` gives `%7B` |
| the triplet of an `unreserved` character as the character | RFC 3986 6.2.2.2 | `%7Euser` gives `~user` |
| NFC of the text between the triplets and the delimiters, with `to_nfc()` | RFC 3987 5.3.2.2 | `e` and U+0301 give U+00E9 |
| the dot segments with `remove_dot_segments()` | RFC 3986 6.2.2.3 | `/a/./b/../c` gives `/a/c` |

- The steps run in this order, so a decoded triplet is part of the NFC, and a decoded `%2E` is a dot segment.
- Only ASCII letters change their case. A host such as `RÉSUMÉ.example` gives `rÉsumÉ.example`.
  A Unicode case mapping is a part of IDNA.
- The userinfo, the path, the query and the fragment keep the case of their letters.
- NFC does not cross a percent triplet or a delimiter of RFC 3986 section 2.2 (`:/?#[]@!$&'()*+,;=`).
  Each triplet and each delimiter stays as it is. Thus `%2A` and U+0301 stay `%2A` and U+0301,
  and `=` and U+0338 in a query stay `=` and U+0338. NFC of the whole text gives `%2Á` and `≠` there.
- NFC maps a few characters to ASCII that no part allows, for example U+1FEF to `` ` ``.
  Such a character becomes a percent triplet: the path `/a` and U+1FEF gives `/a%60`.
- A relative reference keeps its dot segments, because a resolve gives them their meaning.
- A path that starts with `//` and has no authority gets `/.`, as in a resolve. `x:/a/..//b` gives `x:/.//b`.
- `normalize()` does no scheme-based normalization (RFC 3986 section 6.2.3).
  Thus `http://example.com`, `http://example.com:/` and `http://example.com:80/` stay as they are.
- `normalize(normalize(v)) == normalize(v)`.

To compare two IRIs, compare their normal forms: `normalize(a) == normalize(b)`.

## Relativize a value

```
diagnostics::result<value> value::relativize(const value& target) const;
```

`relativize()` is the reverse of `value::resolve()`. It gives a reference that resolves against this value to `target`.
The rule: `resolve(base, to_string(base.relativize(t).value()))` gives `resolve(base, to_string(t))`.

- Both values must have a scheme. Else the result is the error `not an IRI`.
- The values are compared as they are. Call `normalize()` on both values first.
- The shortest form comes first: `#s` for an other fragment, `?y` for an other query, then a relative path,
  then a network-path reference such as `//g`.
- A relative path starts with `./` when it is empty, when its first segment holds `:`, or when it starts with `/`.
- The result is `target` itself for an other scheme, for a target with no authority under a base with one,
  for a path with no `/` at the start, and for a target path with a dot segment.
- A base directory with a dot segment counts its segments after `remove_dot_segments()`, as a resolve does.
  For the base `http://a/b/./c`, the target `http://a/b/g` gives `g`.

| base `http://a/b/c/d;p?q`, target | reference |
|---|---|
| `http://a/b/c/g` | `g` |
| `http://a/g` | `../../g` |
| `http://g` | `//g` |
| `http://a/b/c/d;p?y` | `?y` |
| `http://a/b/c/d;p?q#s` | `#s` |
| `http://a/b/c/d;p?q` | the empty reference |
| `http://a/b/c/d;p` | `d;p` |
| `http://a/b/c/` | `./` |
| `http://a/b/c/g:x` | `./g:x` |
| `https://a/b/c/g` | `https://a/b/c/g` |

`normalize()` and `relativize()` use the shared IRI parser, so the thread rule of `is_iri` applies.

## Punycode

`src/format/iri/punycode.h` gives the punycode of RFC 3492 for one label, without the ACE prefix `xn--`.
It uses the parameters of RFC 3492 section 5: base 36, tmin 1, tmax 26, skew 38, damp 700,
initial bias 72 and initial n 128.

```
diagnostics::result<std::string>    format::iri::punycode::encode(std::u32string_view label);
diagnostics::result<std::u32string> format::iri::punycode::decode(std::string_view text);
```

- `encode` copies the basic code points with their case. Then it writes a `-` when the label has a basic code point.
  It writes each digit as a lower case letter or a decimal digit.
- `decode` reads a digit of either case.
- An empty label gives an empty text, and an empty text gives an empty label.
- `abc-1` gives `abc-1-`, and `ihqwcrb4cv8a8dqg056pqjye` gives the 9 code points of RFC 3492 sample B.
- The two functions do not use the IRI parser, so many threads can call them at the same time.

The arithmetic uses 32 bits. A step that does not fit in 32 bits is an error, as RFC 3492 section 6.4 says.

| error | code |
|---|---|
| a value of the label that is not a Unicode scalar value (`encode`) | `invalid_argument`, with the label `index` |
| a non-ASCII byte before the last `-`, a byte that is no digit, a number without its last digit (`decode`) | `invalid_argument`, with the label `offset` |
| a decoded value that is not a Unicode scalar value, for example `999999a` (`decode`) | `invalid_argument`, with the label `offset` |
| a value that does not fit in 32 bits, for example `99999999` (`decode`) | `out_of_range` |

## IDNA processing

`src/format/iri/idna.h` gives the processing of a domain name of UTS #46 section 4.
It uses the settings of the WHATWG URL standard:

| setting | value |
|---|---|
| Transitional_Processing | off, so a deviation code point such as U+00DF stays |
| CheckBidi | on |
| CheckJoiners | on |
| CheckHyphens | off |
| UseSTD3ASCIIRules | off, so `_dmarc.example` is valid |
| VerifyDnsLength | off, so an empty label is valid |
| IgnoreInvalidPunycode | off |

```
diagnostics::result<std::string> format::iri::idna::to_unicode(std::string_view domain);
diagnostics::result<std::string> format::iri::idna::to_ascii(std::string_view domain);
```

- Both functions take and give UTF-8. Invalid UTF-8 gives `invalid_utf8` with the label `offset`.
- The steps are Map with `idna_mapping_of()`, NFC with `to_nfc()`, a break at U+002E, and the Convert/Validate step for each label.
- A label that starts with `xn--` goes through `punycode::decode`.
  Then `punycode::encode` must give the same text again.
  A result that is empty or has only ASCII code points is an error.
- CheckJoiners uses `joining_type_of()` and `combining_class()` for the rules of RFC 5892 appendix A.1 and A.2.
- CheckBidi uses `bidi_class_of()` for the six rules of RFC 5893 section 2.
  It applies only to a bidi domain name: a domain with a code point of the Bidi_Class R, AL or AN.
- `to_ascii` writes `xn--` and the punycode for each label with a non-ASCII code point.
  `Bücher.DE` gives `xn--bcher-kva.de`.
- The functions do not use the IRI parser, so many threads can call them at the same time.

Each failed check is one error with the code `invalid_argument`.
The label `rule` has the code of the check in `IdnaTestV2.txt`, for example `P4`, `V6`, `C1` or `B2`.
The label `index` has the number of the label, from 0.
The label `component` has the label, and the label `value` has the Unicode form of the whole domain.

The test `doctest_idna` runs each line of `IdnaTestV2.txt` of the selected Unicode version with these settings.
It ignores the codes of the settings that are off: `V2`, `V3`, `U1`, `A4_1`, `A4_2` and `X4_2`.

## Convert between an IRI and a URI

`src/format/iri/iri_idna.h` converts a value with the IDNA processing of the section [IDNA processing](#idna-processing).
It is a separate header, so a reader of `iri.h` does not compile the IDNA tables.

```
diagnostics::result<value> format::iri::to_uri(const value& v);
diagnostics::result<value> format::iri::to_iri(const value& v);
```

| function | RFC name | RFC section | example |
|---|---|---|---|
| `to_uri` | Mapping of IRIs to URIs | RFC 3987 3.1 | `http://résumé.example.org` gives `http://xn--rsum-bpad.example.org` |
| `to_iri` | Converting URIs to IRIs | RFC 3987 3.2 | `http://www.example.org/D%C3%BCrst` gives `http://www.example.org/Dürst` |
| `idna::to_ascii` | ToASCII | UTS #46 4.2 | `faß.de` gives `xn--fa-hia.de` |
| `idna::to_unicode` | ToUnicode | UTS #46 4.3 | `xn--fa-hia.de` gives `faß.de` |
| `punycode::encode` | encoding procedure | RFC 3492 6.3 | `bücher` gives `bcher-kva` |
| `punycode::decode` | decoding procedure | RFC 3492 6.2 | `bcher-kva` gives `bücher` |

`to_uri`:
- A reg-name host with a non-ASCII character goes through `idna::to_ascii`, as RFC 3987 section 3.1 allows for `ireg-name`.
  First the triplets of the host get the decode of `to_iri`.
  An ASCII host stays as it is, so a URI does not change.
- Each other non-ASCII character becomes the upper case triplets of its UTF-8 octets.
  A triplet and an ASCII character stay as they are.
- An IDNA error gives an error result with the errors of `idna::to_ascii`, for example the rule `C1`.
- The Map step of UTS #46 maps some code points to a URI delimiter, for example U+FF20 to `@` and U+2100 to `a/c`.
  So an IDNA result with a forbidden domain code point of the WHATWG URL standard is an error, with the message
  `a host has a forbidden domain code point after IDNA`.
  These code points are U+0000 to U+0020, U+007F, `#`, `%`, `/`, `:`, `<`, `>`, `?`, `@`, `[`, `\`, `]`, `^` and `|`.

`to_iri`:
- A triplet of an `unreserved` character becomes the character.
- A triplet of `%`, of a reserved character or of an ASCII character that a URI does not allow stays a triplet.
- A sequence of triplets that is valid UTF-8 becomes its character when the part allows it: a `ucschar`, or an `iprivate` in the query.
  The bidi formatting characters of RFC 3987 section 4.1 (U+200E, U+200F, U+202A to U+202E) stay encoded.
- Each other non-ASCII octet stays a triplet.
- Each triplet that stays gets upper case hex digits, as RFC 3986 section 6.2.2.1 prefers.
  `%2f` gives `%2F`, and `%c3` gives `%C3`.
- A reg-name host with an `xn--` label goes through `idna::to_unicode`.
  Each other reg-name host with a decoded non-ASCII character must pass `idna::to_ascii`.
  When the host does not convert, or when the result has a forbidden domain code point, the host keeps its non-ASCII triplets.
  `http://%EF%BC%8F.example/` stays, because U+FF0F maps to `/`.
  So for a host that keeps its triplets, `to_uri` gives the URI again after the triplet rules of this list.
  A host that converts comes back from `to_uri` in its IDNA ASCII form, an equal host with another text:
  `http://b%C3%BCcher.example/` gives `http://bücher.example/`, and `to_uri` of that gives `http://xn--bcher-kva.example/`.
  `http://%EF%BC%A1.example/` gives `http://Ａ.example/` (U+FF21), and `to_uri` of that gives `http://a.example/`.
  The rules for the triplets of a part also apply to that host: `%41%ef%bc%8f` gives `A%EF%BC%8F`.
- The last example of RFC 3987 section 3.2.1 keeps the label `xn--99zt52a`, because the RFC does not convert a punycode label.
  `to_iri` converts it with the profile of the section [IDNA processing](#idna-processing).
  So `http://xn--99zt52a.example.org/%e2%80%ae` gives the host U+7D0D U+8C46 and the path `%E2%80%AE`.

Both functions use the shared IRI parser, so the thread rule of `is_iri` applies.

## Names

A TGF name cannot have a `-`, so the grammar uses the RFC names in snake case.

| grammar name | RFC name |
|---|---|
| `iri` | `IRI` |
| `ihier_part` | `ihier-part` |
| `iri_reference` | `IRI-reference` |
| `absolute_iri` | `absolute-IRI` |
| `irelative_ref` | `irelative-ref` |
| `irelative_part` | `irelative-part` |
| `iauthority` | `iauthority` |
| `iuserinfo` | `iuserinfo` |
| `ihost` | `ihost` |
| `ireg_name` | `ireg-name` |
| `ipath` | `ipath` |
| `ipath_abempty` | `ipath-abempty` |
| `ipath_absolute` | `ipath-absolute` |
| `ipath_noscheme` | `ipath-noscheme` |
| `ipath_rootless` | `ipath-rootless` |
| `ipath_empty` | `ipath-empty` |
| `isegment` | `isegment` |
| `isegment_nz` | `isegment-nz` |
| `isegment_nz_nc` | `isegment-nz-nc` |
| `ipchar` | `ipchar` |
| `iquery` | `iquery` |
| `ifragment` | `ifragment` |
| `iunreserved` | `iunreserved` |
| `ucschar` | `ucschar` |
| `iprivate` | `iprivate` |
| `scheme` | `scheme` |
| `port` | `port` |
| `ip_literal` | `IP-literal` |
| `ipvfuture` | `IPvFuture` |
| `ipv6address` | `IPv6address` |
| `h16` | `h16` |
| `ls32` | `ls32` |
| `ipv4address` | `IPv4address` |
| `dec_octet` | `dec-octet` |
| `pct_encoded` | `pct-encoded` |
| `unreserved` | `unreserved` |
| `reserved` | `reserved` |
| `gen_delims` | `gen-delims` |
| `sub_delims` | `sub-delims` |
| `alpha` | `ALPHA` |
| `digit` | `DIGIT` |
| `hexdig` | `HEXDIG` |

`h16_colon` and `h16_colon_upto_1` to `h16_colon_upto_6` have no RFC name.
They write `h16 ":"` and its counted repetitions.

## Generate the parser again

The generated files are committed. After a change of `iri.tgf`, run this command from the parser root:

```
tgf src/format/iri/iri.tgf gen --name iri_parser --output-dir src/format/iri --header-only false --utf8
```

`scripts/tgf-roundtrip-self-check.sh` checks that the committed files match the grammar.
