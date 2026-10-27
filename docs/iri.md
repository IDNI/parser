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
