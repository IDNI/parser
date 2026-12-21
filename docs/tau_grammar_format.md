[back to index](../README.md#tgf---tau-grammar-form)

# Tau Grammar Format

TGF is a format for describing grammars. This library also provides a [`tgf`](tgf.md) parser, [`tgf tool`](tgf_tool.md) CLI for viewing, testing and debugging TGF grammars and generating C++ parsers.

## TGF syntax

TGF uses statements ending with a dot `.`

A grammar file is UTF-8 text. A comment, a string terminal and a character terminal can hold any printable Unicode character. A grammar with `char32_t` terminals matches each code point of such a terminal. A grammar with `char` terminals matches its UTF-8 bytes. An invalid UTF-8 byte in a grammar file gives the error `invalid_utf8`. But a presplit load does not read the text after the last dot that ends a statement. A `\u` or `\U` escape gives one code point to a `char32_t` grammar and its UTF-8 bytes to a `char` grammar. A `\x` escape gives one byte value.

Statement can be either a production rule or it can be a directive.


### production rules

Left side is a nonterminal name. Right side are literals to match with an input to satisfy the rule.

Examples:
```
binary_digit => '0'.
binary_digit => '1'.
number       => binary_digit+.
expression   => number op number.
expression   => number.
op           => '&'.
op           => '|'.
```

### terminals

Put a terminal character in apostrophes: `'t'`, `'0'`, `'$'`.
```
dot      => '.'.
new_line => '\n'.
```

Put a sequence of terminal characters in double quotes: `"Hi"`, `"function"`, `"DEFINE"`.

```
kw_function => "function".
```
is equivalent to:
```
kw_function => 'f' 'u' 'n' 'c' 't' 'i' 'o' 'n'.
```

Put two terminal characters with `..` between them for a range of code points: `'a'..'z'`.
The range takes each code point from the first end to the second end, both included.
```
lower    => 'a'..'z'.
hex      => '0'..'9' | 'A'..'F' | 'a'..'f'.
emoji    => '\U0001F600'..'\U0001F64F'.
```
An end is one character. It can be a raw character or an escape such as `'\x41'`, `'\u00E0'` or `'\U0001F600'`.
A range is a character class with the name `__E_range_<lo>_<hi>`, for example `__E_range_0061_007A`.
Shaping inlines this node, so the parse tree shows only the terminal.
The grammar option `char-classes` gets the entry `U+0061..U+007A as __E_range_0061_007A`.

A grammar with `char` terminals has a range of bytes. Each end is one byte, as a single terminal of the same text gives it.
Write a byte above 0x7F with a `\x` escape: `'\x80'..'\xBF'`.
A raw character above U+007F, for example `'é'`, and an escape such as `'\u00E9'` give two or more UTF-8 bytes, so they are no end.
A range with an end above 0x7F has a byte name and a byte entry: `__E_range_x80_xBF` and `0x80..0xBF as __E_range_x80_xBF`.
A range with both ends at or below 0x7F keeps the `U+` name and entry.
This grammar takes each UTF-8 sequence of RFC 3629 with `char` terminals:
```
utf8_tail => '\x80'..'\xBF'.
utf8_1    => '\x00'..'\x7F'.
utf8_2    => '\xC2'..'\xDF' utf8_tail.
utf8_3    => '\xE0' '\xA0'..'\xBF' utf8_tail
           | '\xE1'..'\xEC' utf8_tail utf8_tail
           | '\xED' '\x80'..'\x9F' utf8_tail
           | '\xEE'..'\xEF' utf8_tail utf8_tail.
utf8_4    => '\xF0' '\x90'..'\xBF' utf8_tail utf8_tail
           | '\xF1'..'\xF3' utf8_tail utf8_tail utf8_tail
           | '\xF4' '\x80'..'\x8F' utf8_tail utf8_tail.
utf8_char => utf8_1 | utf8_2 | utf8_3 | utf8_4.
```
In a grammar with `char32_t` terminals, `'\x80'` is the code point U+0080.
The `tgf` tool uses `char32_t` terminals in `parse` and `repl`, and in `gen` with `--utf8`. `gen` with no `--utf8` makes a parser with `char` terminals.

These are errors, and the load gives no grammar. Each error names the range in the label `value`, and its line and its column.
- The first end is above the second end.
- An end is not one Unicode scalar value, for example `'\uD800'`.
- A grammar with `char` terminals has an end that is not one byte, for example `'é'` or `'\u00E9'`.
  Each such end is one error. The label `from` gives a bad first end, and the label `to` gives a bad second end.

Put the suffix `/i` directly after a string or a character terminal, with no space, to match each ASCII letter in both cases.
```
select_kw => "select"/i !>word_char.
a_or_b    => 'a'/i | 'b'/i.
```
`"select"/i` matches `select`, `SELECT`, `Select` and `sElEcT`. `'a'/i` matches `a` and `A`.
Only the ASCII letters `A` to `Z` and `a` to `z` change. Each other character matches only itself, also a non-ASCII letter: `"é"/i` does not match `É`.
A range takes no suffix: `'a'..'z'/i` is an error.
`'a'/i` matches one character. So it can be the argument of a lookahead or a lookbehind: `x => 'x' !>'a'/i.`.
`"select"/i` matches more than one character. So it can be the argument of a lookahead only: `x => 'x' !>"select"/i.`.
A literal with `/i` and no ASCII letter, for example `'_'/i` or `"12"/i`, is a plain literal. The printers show it with no suffix.
The loader makes a rule only for a literal with at least one ASCII letter: `__E_icase_a` for `'a'/i`, and `__E_icase_0073_0065_006C_0065_0063_0074` for `"select"/i`, with the code point of each character in its lower case.
Shaping inlines these rules, so the parse tree shows only the terminals. The grammar printers show the source form, for example `"select"/i`.

### null

Null terminal has a special keyword `null`. It means that a production rule can be satisfied if the match is empty, ie. the parsed item can have 0 length.

With null and recursion we can say that a `program` consists of `statements` and `statements` can be empty (`null`) or any number of statements (`statements` are repeated after a `statement` but again they can be `null`).
```
program    => statements.
statements => statement statements.
statements => null.
```

`null` cannot be part of a literal sequence. It represents the whole body (right) part of the rule. Following rules make no sense:
```
wrong_usage0 => expression null.
wrong_usage1 => null keyword.
wrong_usage2 => identifier null variable.
```


### disjunction

If a non-terminal has multiple production rules it can be written as a single rule with disjunction. Character `|` is used:

```
statement  => rule.
statement  => directive.
statements => statement statements.
statements => null.
```
is equivalent to:
```
statement  => rule | directive.
statements => statement statements | null.
```

### conjunction

When using conjunction `&` between literal sequences it is required that both literal sequences match the input to satisfy the rule.

In this example an input must match both `alnum` and `alpha` to satisfy `letter`:
```
letter => alnum & alpha.
```

### negation

Negation of a literal sequence `~` makes the literal sequence to satisfy its rule only if it does not match the input. If it matches, it does not satisfy the rule.

Following example shows that `identifier` is satisfied if an input matches `chars` but not `keyword`. If an input matches a `keyword`, it is not an `identifier`.
```
identifier => chars & ~keyword.
```

A negation is a conjunct of a production. A negation inside a sequence, as in `a => 'b' ~'c'.`, has no span of its own, so the grammar load gives an error. Put the negation into its own production or group, as in `a => 'b' c. c => d & ~'c'.`.

The positive conjunct of a production gives the span that its negations check. A production with negations only, as in `a => ~b & ~c.`, has no such span. The grammar load gives an error for it.

A production of the start rule of a parse is the one exception, because its span is the whole input. A start production with negations only, as in `start => ~b & ~c.`, accepts each input that neither `b` nor `c` matches. The grammar load gives a warning for it.

The exception holds only when no production uses the start rule, because a use gives the start a span that is shorter than the input. So `start => ~b | '(' start ')'.` is an error. A parse with another start rule, for example with the option `--start`, applies the same rule to its own start. A production with negations only that this start reaches is an error of the parse.

A negation must not depend on itself over one span of the input, as in `a => d & ~b. b => d & ~a.`. If an input reaches such a cycle, the parse fails. Its error names the span and the nonterminals of the cycle.

### lookahead and lookbehind

A lookahead checks the text after the current position. A lookbehind checks one character before the current position. Both match no character.

| Form | Matches when |
|---|---|
| `>X` | the next character is in `X` |
| `!>X` | the next character is not in `X`, or the input ends |
| `<X` | the previous character is in `X` |
| `<!X` | the previous character is not in `X`, or the input starts here |

At the end of the input, `!>X` matches and `>X` does not match. At the start of the input, `<!X` matches and `<X` does not match.

The argument `X` of a lookbehind must match exactly one character. It can be a terminal character, a range, a character class, a rule that matches one character, or a group of these:
```
type_kw    => "const" !>word_char.
word_char  => alnum | '_'.
num_end    => digit+ !>(alpha | '_' | '.').
after_word => ident <word_char '('.
hex_end    => xdigit+ !>'g'..'z'.
```
The terminal `'\x00'` is a normal argument. `>'\x00'` does not match at the end of the input, and `<'\x00'` does not match at the start.

The argument of a lookahead can be one of these forms, or a regular rule that can match more than one character.
A string of more than one character is such a rule.

#### a lookahead with a regular rule

`>R` matches when a prefix of the text after the current position matches the rule `R`.
`!>R` matches when no prefix of that text matches `R`. It also matches at the end of the input.
In SPARQL, `<?a&&?b>` is one IRI. So the operator `<` must not match where an IRI starts:
```
rel_lt   => '<' !>iri_rest.
iriref   => '<' iri_rest.
iri_rest => iri_char* '>'.
```
With this guard, `?x<?a&&?b>?y` is a syntax error. `?x<?y` and `?x < ?a && ?b > ?y` parse.

The parser checks `R` with the DFA of its regular expression, also when the option `regular-scan` is off.
The parser runs the DFA at each position where an item reaches the guard.
The DFA stops at the first match of `R`, or at the first character that no match of `R` can hold.
The parser keeps the result of each rule and position.
A rule that can match a long span, for example `any* '>'`, can read to the end of the input at each position. Give such a rule a character that ends it.
A grammar with no lookahead of this kind keeps its speed.

A rule that holds a lookahead of this kind is not regular. So the DFA scan does not read that rule.

These arguments are not valid:
- `null`, `eof`, a nullable rule, a `@dynamic` rule, or a lookahead,
- a rule of a lookahead that is not regular, for example a rule with a self-embedding,
- a rule of a lookbehind that can match more than one character, or a string of more than one character,
- a rule of a lookahead that uses a rule with negations only.

The guards decide the productions of a rule, so the check uses the enabled productions.
The grammar load checks the guards of the file, also after `@enable` and `@variant`. A load with an argument that is not valid gives an error.
A later change of the guards, for example with `productions_enable()`, can make an argument not valid.
Then a parse that reaches this lookahead fails. Its report has an internal error that names the lookahead and the reason.

A word boundary between two parts needs no space when one side of the boundary is not a word character:
```
pair => left __ right | left <!word_char right | left <word_char !>word_char right.
```

Put a lookahead or a lookbehind into a sequence. In a conjunction `A & B`, each conjunct covers the same span, so a conjunct that is only a lookahead matches only an empty span. A negation `~` of a lookahead is an error. A lookahead under `[ ]`, `?`, `*` or `+` always matches, so the grammar load gives a warning.

The parse tree has no node for a lookahead or a lookbehind.

### EBNF syntax

TGF supports `{ }` for repeated occurrences, `[ ]` for optional occurance, and `( )` for grouping alternations. Further there are postfix operators `*` (alternative to `[{ }]`), `+` (alternative to `{ }`) and `?` (alternative to `[ ]`).

#### ( )

Parenthesis `( )` are used to group literals into an element where we can apply `*` or `+` postfix operators. Since this grouping creates a temporary production rule for souch a group, it is also possible to use disjunction/conjunction and negation insied the group.

```
program    => (directive | declaration | definition | call)*.
bin_number => ('0' | '1')+.
```
Non-EBNF equivalent:
```
program    => statements.
statements => statement statements | null.
statement  => directive | declaration | definition | call.
bin_number => bin_digit bin_digits.
bin_digits => bin_digit bin_digits | null.
bin_digit  => '0' | '1'.
```


#### [ ] or ?

Literals surrounded with `[ ]` or a literal or group `(...)` followed by `?` are considered optional. They can occur but they do not have to.

End of line `eol` can be just `\n` or it can be `\r\n`:
```
eol              => ['\r'] '\n'.
eol              => '\r'? '\n'.
```
Symbol for disambiguation can be "disambig", "auto-disambig", "disambiguation", "autodisambiguation":
```
sep              => '-' | '_' | space | null.
disambig_symbol  => ["auto" '-'?] "disambig" "uation"?.
```
Non-EBNF equivalent:
```
eol              => '\r' '\n' | '\n'.
disambig_symbol  => disambig_prefix "disambig" disambig_postfix.
disambig_prefix  => "auto" sep | null.
sep              => '-' | null.
disambig_postfix => "uation" | null.
```

#### { } or +

Literals surrounded with `{ }` or a literal or group `(...)` followed by `+` means it can be repeated.

```
white_space => { space }.
digits      => digit+.
bin_digits  => ('0' | '1')+.
```
Non-EBNF equivalent:
```
white_space     => space | white_space space.
digits          => digit digits_rest.
digits_rest     => digit digits_rest | null.
bin_digit       => '0' | '1'.
bin_digits      => bin_digit bin_digits_rest.
bin_digits_rest => bin_digit bin_digits_rest | null.
```

#### [{ }] or *

Literals surrounded with `[{ }]` or a literal or group `(...)`  followed by `*` can occur any times or does not have to occur.

For example a `white_space` can be any number of `space` or nothing
```
optional_white_space => [{ space }].
# or alternatively
optional_white_space => space*.
```

Non-EBNF equivalent:
```
@use char class space.
white_space => space | white_space space | null.
```

### shorthand rules

Shorthand rules are a way to write rules in a more compact way.

Using syntax `:symbol_name` after a factor of a rule creates a new rule `symbol_name => factor.` and uses the symbol_name in the rule instead of the factor.

Usage:
```
bf_cb_args1    => __ bf:bf_cb_arg.

term           => ('(' _ alternation _ ')'):group
                | ('[' _ alternation _ ']'):optional_group
                | ('{' _ alternation _ '}'):repeat_group
                |                           terminal
                |                           sym.
```
is equivalent to:
```
bf_cb_args1    => __ bf_cb_arg.
bf_cb_arg      => bf.

term           => group | optional_group | repeat_group | terminal | sym.
group          => '(' _ alternation _ ')'.
optional_group => '[' _ alternation _ ']'.
repeat_group   => '{' _ alternation _ '}'.

```

### directives

#### `@use`

This directive loads the rules of another grammar file, or predefined character classes.

`@use "PATH".` loads the rules of the TGF file at `PATH` into the grammar.
The grammar is the same as the joined text, with the text of the file at the place of the directive.
```
@use "lib/digits.tgf".
start => digit+ | word.
word  => 'a'..'z'+.
```

- A relative `PATH` starts at the folder of the file that holds the directive.
- `PATH` is a string with the escapes of a directive argument. The `@escape` of the file does not change it.
- The directive takes exactly one nonempty string. A list, an alias or another argument is an error.
  Each `@use` that does not start with the word `char` is this form, so `@use file "PATH".` is an error too.
- A rule head in two files joins the productions of both files as more alternatives.
  To keep the rules of a file apart, give the file a prefix with `as` (see below).
- A file that a chain of imports loads two times loads one time. Two paths of one file, also through a symbolic link, are the same file.
- An import of a file that is in the active chain of imports is an error. The label `chain` gives each file with the place of its import.
- A file that does not open is an error. It gives the resolved path in `path`, the written path in `name`, and the file, the line and the column of the directive in `from`, `line` and `col`.
- An error in a used file gives that file in `path`, with the line and the column in that file.
  The name is the path of the used file from the name of the file of its directive.
  When this path gives another file, for example through a folder link and `..`, the name is the resolved path of the file that the load read.
- A text load, for example `from_string`, reads no file. There, `@use "PATH"` gives the error `Imported source is missing`.
- A parser that `tgf gen` generates holds the rules of each used file. The generated parser reads no grammar file.

The directives of a used file act on the joined grammar, except these:
- `@escape` acts only in its own file.
- `@start` and `@variant` act only in the main file.
- The first `@variants` profile of a used file is not the default profile.

`@use "PATH" as x.` puts each rule of the file under the prefix `x`.
The rule `word` of the file is `x::word` in the grammar that uses the file.
```
@use "lib/digits.tgf" as d.
start => d::digit+.
```

`@use "PATH" as x with RULE as NAME, ....` gives the rules of the list a plain name.
The rule has only this name, also in the parse tree.
The other rules of the file keep the prefix.
```
@use "lib/expr.tgf" as e with start as expr, _ as ws.
start => expr (ws ';' ws expr)*.
```

- Inside the used file, its rules use their own plain names. The load adds the prefix.
  The rule names of `@trim`, `@inline`, `@regular`, `@ambiguous`, `@dynamic`, `@highlight` and `@api` of the file get the prefix too.
  A name with `*` stays as it is.
  A name in a body or in a directive names a rule when its name with the prefixes, for example `x::space`, is a rule head or a label of the load.
  This is true also when a file of the load enables a char class with this name.
  For example, `('x'):space` makes `space` a rule of the file.
  When `a.tgf` and `b.tgf` are both used `as x`, and `b.tgf` has the head `space`, a body `space` of `a.tgf` names `x::space`.
  Another name in a body or in a directive is a char class name when a `@use char class` of any file of the load gives it, before or after the rule.
  A rule head always gets the prefix, also a head with the name of a char class.
  A tree path and a treemr pattern of `@highlight` keep their names.
- `x::name` can stand in the body of a rule and in a directive, for example `@trim x::ws.`
  In a prefixed file, such a name gets the prefix of the file in front too.
  A rule head or a label with `::` is an error at its place.
- Nested uses join the prefixes. When `a.tgf` holds `@use "b.tgf" as y.` and the main file has `@use "a.tgf" as x.`, the rule `word` of `b.tgf` is `x::y::word`.
- One file with two prefixes loads two times, as two copies of its rules. One file with the same prefix loads one time.
- Two different files with the same prefix and a rule head with the same name are an error at the place of the second `@use`. The two rules do not join.
  A used file with no `as` inside a prefixed file is part of that file, so its heads join the heads of that file.
- A second `@use` of one file with the same prefix needs the same `with` list as the first `@use`.
  The first `@use` gives the names of the rules, so another list is an error at the place of the second directive.
  Each rule of the file also needs the same name after the `with` lists of the files that use it. For example, two files used `as x` both use `c.tgf as z with w as w2`. When only the first of them is used `with w2 as W`, the second `@use` of `c.tgf` is an error.
- `with` comes only after `as x`. Another order, a second `as` or `with`, a name in the list two times, or a name with `*` or `::` is an error at the place of the directive.
- A name of the `with` list that names no rule of the used file is an error at its place in the list.
- A plain name of the `with` list that is also a rule head of the grammar that uses the file is an error at its place in the list. The two rules do not join.
  An outer `with` list that gives the two rules one name does not hide this error.
- A quoted path with `as` in a directive other than `@use "PATH"` is an error at the place of the path.
- A reference `x::name` to a rule that does not exist is an unproductive nonterminal, as each other unknown rule.
- A parser that `tgf gen` generates writes `::` as `__` in the C++ name of a rule, for example `x__word`.
  When another rule already has this C++ name, the generator adds a suffix and gives a warning.
  The builder of `x::word` is `make_x__word`. The AST and printer functions of a rule with `::` have the name `rule_<id>`. A `with` name gives a readable name.

`@use char class` and `@use char classes` take a comma separated list of predefined character class function names.
It writes the grammar option `char-classes`, with one entry `class` or `class as name` for each class.

Usable names are the same names usable in `predefined_character_classes()` (see [character class functions](char_class_fns.md) for more information).

It can be one of: `alnum`, `alpha`, `blank`, `cntrl`, `digit`, `graph`, `lower`, `printable`, `punct`, `space`, `upper`, `xdigit`, `eof`, `any` or `ascii`.
These plain classes answer as `<cctype>` in the C locale, also for `char32_t` terminals.

For Unicode classes, use the same names with the prefix `unicode_`: `unicode_alnum`, `unicode_alpha`, `unicode_blank`, `unicode_cntrl`, `unicode_digit`, `unicode_graph`, `unicode_lower`, `unicode_printable`, `unicode_punct`, `unicode_space`, `unicode_upper` or `unicode_xdigit`.
For `char32_t` terminals they use the Unicode tables (see [charclasses](charclasses.md)).

For identifiers, `unicode_xid_start` and `unicode_xid_continue` match the code points with the properties XID_Start and XID_Continue.
They have no plain class. For `char` terminals they match only ASCII.
```
@use char class unicode_xid_start, unicode_xid_continue.
identifier => unicode_xid_start unicode_xid_continue*.
```

Usage:
```
@use char class space.
@use char classes alpha, digit, space.
```

`<class> as <name>` renames a class in the grammar.
The new name is the only name of the class in that grammar.
```
@use char classes alpha as letter, digit.
word => letter+.
```

The new name can be the name of a predefined class.
All renames of a grammar apply at the same time, so two classes can swap their names.
The left side of `as` is always a predefined class.
```
@use char classes digit as d, alpha as digit.
```
Here `digit` is the class `alpha`, and `d` is the class `digit`.

These are errors at grammar load:
- A rule uses the old name of a renamed class, for example `alpha` after `alpha as letter`.
- The old name occurs again in the list, for example `alpha as letter, alpha` or `alpha as a, alpha as b`.
- Two classes get the same name, for example `digit, alpha as digit`.
- One class occurs two times in the list, for example `digit, digit`.

Each error names the class name.
A rule that uses this name gets no other warning.
The generated parser, `@inline char classes`, the syntax highlighting and the `tgf` tool use only the new name.
The generated parser gives the renames to `predefined_char_classes` as a map, see [character class functions](char_class_fns.md).
The syntax highlighting reads the name in the grammar.
So `digit as num` does not show as a number.

A rename gives a Unicode class a short name:
```
@use char classes unicode_printable as printable, digit as ascii_digit, unicode_digit as digit.
comment => '#' printable* '\n'.
```
Here `digit` is the Unicode class and `ascii_digit` is the `<cctype>` class.

#### `@start`

Start directives tells parser what is the starting symbol. Allows to pick another symbol as a starting one instead of a default `start`.
It writes the grammar option `start`. The default of the option is `start`.

Usage:
```
@start S.
S => S S | S | '1'.
```

#### `@disable`

Disable directive can disable a grammar option.

Currently, only `auto_disambiguate` is available for disabling.
`@disable disambiguation` writes the grammar option `auto-disambiguate`. `@disable x` removes the guard `x` from the grammar option `enabled-productions`, and `@enable x` adds it.

Usage:
```
@disable disambiguation.
```


#### `@enable`

Enable directive enables a guarded production or a grammar option.

A production with a guard has the guard name in brackets after its head, for example `item[g1] => word.`. The parser uses this production only when its guard is enabled.
`@enable x` adds the guard `x` to the grammar option `enabled-productions`. `@enable disambiguation` writes the grammar option `auto-disambiguate`.
It accepts a comma separated list. The keyword `productions` before the list has no effect, so `@enable productions x.` is equal to `@enable x.`.

A grammar with `@variants` takes its guards from the selected profile. Then the `@enable` lines do not change the guards. See [`@variants` and `@variant`](#variants-and-variant).

Usage:
```
@enable g1.
start    => item.
item[g1] => 'a'.
item[g2] => 'b'.
```


#### `@ambiguous`

Accepts a comma separated list of symbols which are not disambiguated according to production rule order of grammar appearance.
It writes the grammar option `nodisambig-list`.

`@ambiguous symbol1, symbol2.`


#### `@dynamic`

A `@dynamic` nonterminal takes its alternatives from the host program at run time, not from the grammar file. Each alternative is a plain terminal string.
The directive writes the grammar option `dynamic`, with one entry `name=value` for each value, or `name=` for a name with no value.

A `defaults` clause after the nonterminal name sets initial values. `,` separates the values inside one `defaults` clause. `;` separates several `@dynamic` declarations on one line. A value is a symbol or a quoted string, and a quoted string may hold an escape.
A default value has one character or more. An empty value, for example `""`, is a load error.

A `@dynamic` nonterminal with no values matches nothing. This is not an error and produces no warning.

Add values at run time with `grammar::add_dynamic` (see [grammar methods](grammar.md#methods)).

A cast like `(u8[4])x` is ambiguous with an indexed variable unless the grammar lists every type name in advance. `@dynamic type_name.` removes that requirement. The parser accepts the cast only for a type name the host adds later.

Usage:
```
@dynamic type_name.
@dynamic ba_type defaults sbf, tau.
@dynamic ba_type defaults tau, sbf; a.
@dynamic ba_type defaults "a b", sbf.
```


#### `@variants` and `@variant`

A variant is a named profile of production guards.
`@variants <name>: <guard>, <guard>, ...; <name>: <guard>, ... .` defines one profile per pair. It writes the grammar option `variants`, with one entry `name=guard` for each guard.
`@variant <name>.` selects a profile. It writes the grammar option `variant`, and the guards of the profile become the grammar option `enabled-productions`.

A name is one symbol, and it may hold `_`. The first profile of the file is the default, unless `@variant` selects another one. A second `@variants` adds profiles. A second definition of a name is a load error, and so is a pair without a colon or without a guard. Two profiles may have the same guards. A selection of a name that no profile has is an error, and the guards do not change.

A later write of `enabled-productions` keeps `variant` when the selected profile has the same guards. Else it sets `variant` to the first profile in name order with the same guards, or to empty when no profile has them.
The selected or default profile sets the guards after the `@enable` and `@disable` lines of the file, whatever their order.
A generated parser keeps the profiles and the selected name in its grammar options, so a host can select a profile by name.

Usage:
```
@variants rfc4180: comma, crlf, no_header;
	tab_lf: tab, lf, no_header.
@variant tab_lf.
```

The `tgf` tool selects a variant with `--variant <name>` and with the REPL command `set variant <name>`.

#### `@inline`

Inlining is a parsed tree shaping action which takes a node and replaces it with children or with a child from its subtree.
It writes the grammar options `inline` and `inline-char-classes`.

It accepts comma separated arguments which can be one of:
- single symbol name which is to be replaced with all of its children
- keyword `char classes` to inline all char class functions
- treepath: in a format `symbol > child_symbol > grand_child_symbol` denoting a path in a tree which has to match to replace `symbol` with a `grand_child_symbol`

Usage:
```
@inline char classes, chars, src, expr > block > expr.
```


#### `@trim`

Trim is a parsed tree shaping action which removes a node and its subtree from the parsed tree.
The root of the parsed tree is never removed, also when `@trim` names it.
It writes the grammar option `trim`.

Usage:
```
@trim white_space, comment.
```


#### `@trim children`

Trim children removes children and its subtrees from a node.
It writes the grammar option `trim-children`.

Usage:
```
@trim children if_kw, then_kw, else_kw.
```


#### `@trim all terminals`

This directive removes all terminals from the parsed tree.
It writes the grammar option `trim-terminals`. The names after `except children of` go to the grammar option `dont-trim-terminals-of`.

Usage:
```
@trim all terminals.
```


#### `@trim children terminals`

This directive removes terminal children from the nonterminals in a comma separated list.
It writes the grammar option `trim-children-terminals`.

Usage:
```
@trim children terminals statement, directive.
```


#### `@regular`

A regular nonterminal has rules that a finite automaton can match. The parser scans each regular nonterminal with its automaton (DFA) and gives the ends of the match to Earley. The parse start, a character class and a rule with complements only stay with Earley. A rule also goes to Earley when its scan reaches a state that accepts every continuation.

A rule is not regular when it embeds itself in the middle of a sequence, or when it is recursive through `&` or `~`. More than one recursive reference in one sequence, and left and right recursion in one cycle, also make a rule not regular. A `@dynamic` rule, a lookaround over more than one character, recursion inside a lookaround and a reference to a rule that is not regular also make a rule not regular.

The directive has three forms:
- `@regular a, b.` writes the grammar option `regular`. The load fails when a named nonterminal is not regular. The error gives the reason.
- `@regular except a, b.` writes the grammar option `regular-except`. The scan skips the named nonterminals, and Earley parses them.
- `@regular off.` sets the grammar option `regular-scan` to `false`. Then the parser scans no nonterminal.

Usage:
```
@regular identifier, number.
@regular except comment.
@regular off.
```

The `tgf` command `regular` shows the result of the test for a grammar (see [tgf tool](tgf_tool.md#regular)).


#### `@escape`

This directive selects the escape profile of the terminals of the file.
The profile decodes each escape in a string terminal, in a character terminal and in each end of a range.
It does not change the escapes of a directive argument, and it does not change a terminal such as `0x41`.
With no `@escape`, the profile is `tgf`.

| Name | Allowed escapes |
|---|---|
| `tgf` | `\a \b \f \n \r \t \v \\ \/`, the quote of the terminal, `\xH`, `\xHH`, `\uHHHH`, `\UHHHHHHHH` |
| `json` | `\b \f \n \r \t \\ \/`, the quote of the terminal, `\uHHHH` with UTF-16 surrogate pairs (RFC 8259) |
| `c_like` | the same escapes as `tgf` |
| `csv` | no backslash escape |

The quote of a string terminal is `\"`, and the quote of a character terminal is `\'`.
An escape that the profile does not allow is an error, and the load gives no grammar.
A name that is not in the table is an error.
The C++ API of the profiles is in [escapes](escapes.md).

The whole file uses one profile, and the last `@escape` of the file wins. The place of `@escape` in the file does not change the result.
A file that `@use "PATH"` loads starts with the profile `tgf`. The `@escape` of one file does not change the profile of another file.
This is the same for the whole-file loaders and the presplit loaders.

Usage:
```
@escape json.
line_end => "\r\n" | '\n'.
smile    => "\uD83D\uDE00".
```


#### `@highlight`

Highlight directive gives the token types of the syntax highlighting. See [`syntax_highlighting`](syntax_highlighting.md) and the `highlight` command of the [`tgf` tool](tgf_tool.md#highlight).

`@highlight <type>: <arg>, <arg>; <type>: <arg> .` gives each argument the token type before it. `;` separates the pairs.
It writes the grammar option `highlight`, with one entry `type: arg` for each argument.

The type is one of `keyword`, `operator`, `string`, `comment`, `number`, `type`, `variable` or `delimiter`. Another type gives a warning, and the pair has no effect.

An argument can be one of these forms:
- a nonterminal name. The name can hold the wildcard `*`, for example `*_kw`. A name with no `*` that the grammar does not define is an unproductive nonterminal.
  A name of a used file has its prefix, for example `x::word`.
- a treemr pattern, for example `production > ("=>")`. A pattern with a capture gives the type to the nodes of the capture. A pattern with no capture gives the type to the match root. See [treemr](treemr.md).
- a tree path such as `a > b`, which is also a treemr pattern.

A treemr pattern of `@highlight` gets the type before a nonterminal name does.
A pattern cannot hold a comma outside a quoted literal, because `pat_char` of `src/format/tgf/tgf.tgf` excludes `','`.

`@highlight auto.` turns on the name and content heuristics of the highlighter. It writes the grammar option `highlight-auto`.

`@highlight variant: <head rule>, <treemr pattern>.` gives the variant of a text from the head of the text. It writes the grammar option `highlight-variant`. The last valid line wins. A line without a head rule or without a pattern gives a warning. A head rule that the grammar does not define gives a warning. The part "The variant of the head of a text" of the [`highlight` command](tgf_tool.md#the-variant-of-the-head-of-a-text) gives the rules.

Usage:
```
@use char class alpha, space.
@highlight
	keyword  : *_kw;
	variable : name;
	operator : assign > ('=');
	delimiter: stmt > (';').
start  => _ (stmt _)*.
stmt   => let_kw __ assign _ ';'.
assign => name _ '=' _ name.
let_kw => "let".
name   => alpha+.
_      => space*.
__     => space+.
```

With this grammar, `tgf <file> highlight -e 'let a = b;'` prints:
```
{"start":0,"end":3,"line":0,"col":0,"type":"keyword"}
{"start":4,"end":5,"line":0,"col":4,"type":"variable"}
{"start":6,"end":7,"line":0,"col":6,"type":"operator"}
{"start":8,"end":9,"line":0,"col":8,"type":"variable"}
{"start":9,"end":10,"line":0,"col":9,"type":"delimiter"}
```


#### `@regular`

Regular directive controls the regular rules of the grammar. A rule is regular when a regular expression can describe it. The parser can scan a regular rule with the DFA of its regular expression, in place of an Earley parse of the rule.

The directive has three forms:
- `@regular a, b.` requires that the rules `a` and `b` are regular. It writes the grammar option `regular`. A rule that is not regular gives the load error `A nonterminal of @regular is not regular`, with the reason. A rule that the start symbol does not reach is not regular.
- `@regular except a, b.` keeps the DFA scan away from the rules `a` and `b`. The parser parses them with Earley. It writes the grammar option `regular-except`.
- `@regular off.` turns off the DFA scan for the whole grammar. It writes the grammar option `regular-scan`. The default of this option is on.

The DFA scan does not change the parse tree. A lookahead with a regular rule uses the DFA also when the scan is off. See [a lookahead with a regular rule](#a-lookahead-with-a-regular-rule).

Usage:
```
@use char class alpha, alnum, digit, space.
@regular number, ident.
@regular except comment.
start   => _ (item _)*.
item    => number | ident | comment.
number  => digit+.
ident   => alpha alnum*.
comment => '#' alnum*.
_       => space*.
```

A rule with a self-embedding is not regular. This grammar gives a load error:
```
@regular p.
start => p.
p     => '(' p ')' | 'x'.
```
```
A nonterminal of @regular is not regular (name=p value=self-embedding: p in the middle of a rule of p)
```

#### `@api`

This directive sets the public API of one rule for the generated AST views.
It writes the grammar option `api`, with one entry for each directive.
It does not change the parser, the shaping or the guards.
`tgf gen --ast` reads it. See [format AST views](format_ast.md) for the accessors of each shape and for the errors of the generator.

`@api <name>.` removes the rule from the public API. The entry is `name`.
`@api <name> :<shape>, <key>=<value>, ... .` gives the rule a shape and its options. The entry is `name: shape key=value ...`, with the options in key order.

| Shape | Options |
|---|---|
| `map` | `key=<rule>` and `value=<rule>`, both needed. `duplicates=keep` or `duplicates=last` is optional |
| `list` | `element=<rule>`, needed |
| `string` | `decode=text` or `decode=json`, optional |
| `number` | `type=double`, needed |
| `bool_true`, `bool_false`, `null`, `raw` | no option |

The name must be a rule of the grammar or a `@dynamic` name. The load checks it after all the rules, also in a presplit load.
One directive names one rule. A second directive for the same rule is an error.
An unknown shape, an unknown option, an option given twice, a missing option and a bad value are errors.
Each error has the code `invalid_argument`, the label `target`, the label `option` when the error names an option, and the line and the column of the directive.
An error fails the load.

Usage:
```
@api internal.
@api object :map, key=q_str, value=value, duplicates=last.
@api arr :list, element=value.
@api q_str :string, decode=json.
@api number :number, type=double.
@api true_sym :bool_true.
```
