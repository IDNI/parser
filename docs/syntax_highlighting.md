[back to index](../README.md#overview-of-types)

# syntax_highlighting

```
#include "syntax_highlighting.h"
namespace idni;
```

`syntax_highlighting` gives the highlight tokens of a text. It parses the text with a TGF grammar and gives a token type to each part of the parse tree.

The `@highlight` directives of the grammar give the token types. See [`@highlight`](tau_grammar_format.md#highlight). The `highlight` command of the [`tgf` tool](tgf_tool.md#highlight) and the editor extensions use this API.

`syntax_highlighting` is `basic_syntax_highlighting<char>`. The template parameter `T` is the terminal type of the grammar, for example `char32_t` for a grammar that reads code points. The text is always UTF-8 in a `std::string`.


## Token types

The legend has 8 token types. The index of a type in this list is the value of a token type:

| Index | Type | Terminal color |
|---|---|---|
| 0 | `keyword` | magenta |
| 1 | `operator` | yellow |
| 2 | `string` | green |
| 3 | `comment` | dark gray |
| 4 | `number` | cyan |
| 5 | `type` | blue |
| 6 | `variable` | default |
| 7 | `delimiter` | light gray |

`token_legend` holds the legend:

```
static uint32_t type_index(const std::string& name);
static uint32_t default_type();
static constexpr uint32_t no_type = 0xffffffffu;
static const std::vector<std::string>& token_type_names();
static const std::vector<std::string>& token_modifier_names();
static term::color type_color(uint32_t type);
```

- `type_index` gives the index of a type name, or `no_type`.
- `default_type` gives the index of `variable`.
- `token_modifier_names` gives `declaration`, `readonly` and `defaultLibrary`. The highlighter sets no modifier.
- `type_color` gives the terminal color of a type, and `term::DEFAULT` for `no_type`.


## How a node gets its type

1. A node that a treemr pattern of `@highlight` matches gets the type of that pattern. A pattern with a capture gives the type to each node of each capture. A pattern with no capture gives the type to the match root.
2. Else a nonterminal gets the type that `@highlight` gives to its name. A name can hold the wildcard `*`.
3. Else, with heuristics on, a nonterminal gets a type from its name and from the terminals that it produces. For example, a name that ends with `_kw` gives `keyword`. A digit class gets `number`. Each other nonterminal gets `variable`.

A terminal takes the type of the nearest nonterminal above it that has a type. A terminal with no such nonterminal gets no token. With heuristics on, each nonterminal that is not transparent has a type. So this rule applies only below a node with no type, for example a transparent node. Such a terminal gets a type from its character: one of `. , ; : ( ) [ ] { }` is a `delimiter`, and each other ASCII character that is not a letter, a digit, `_` or a space is an `operator`.

A space terminal gets no token. All terminals below a `string` node or a `comment` node take the type of that node, also a space.

The highlighter parses with no trim and no inline, so the shaping directives of the grammar do not change the tokens.

Heuristics are off by default. `@highlight auto.` turns them on in the grammar. The argument `heuristics` of the constructor overrides the grammar.


## highlight_token

```
struct highlight_token {
	size_t start;
	size_t end;
	uint32_t line;
	uint32_t col;
	uint32_t type;
};
```

A token of a text in bytes. `[start, end)` is the byte range, `line` counts from 0, and `col` counts the bytes from the start of the line. `type` is an index of the legend. A token never spans a line end.


## Constructors

```
explicit basic_syntax_highlighting(const std::string& grammar_src,
	std::optional<bool> heuristics = std::nullopt);
explicit basic_syntax_highlighting(parser_type& p,
	std::optional<bool> heuristics = std::nullopt);
```

The first constructor compiles the TGF grammar `grammar_src`. The highlighter owns the grammar and its parser.

The second constructor uses the parser `p` and its grammar, with no second compile. `p` must live as long as the highlighter. Use it with a generated parser.

`heuristics` turns the heuristics on or off. With `std::nullopt`, the grammar decides.


## good and diagnostics

```
bool good() const;
const std::string& diagnostics() const;
const std::string& text_diagnostics() const;
```

`good` is `false` when the grammar does not load. Then `diagnostics` gives the errors.

`diagnostics` gives the printed diagnostics of the grammar, for example a treemr pattern of `@highlight` that does not compile.

`text_diagnostics` gives the printed warnings of the last text of `get_tokens` or `byte_tokens`, with no colors. It is empty when the text gives no warning.


## set_option

```
diagnostics::result<void> set_option(std::string_view name, std::string_view text);
```

Sets the grammar option `name` from `text`, as `--<name> <text>` of the `tgf` tool does. Then it builds the parser again. For example, `set_option("highlight", "keyword: word")`.

A highlighter that uses the parser of the host gives an error, because the grammar of that parser keeps the options of the host.


## byte_tokens

```
diagnostics::result<std::vector<highlight_token>> byte_tokens(const std::string& src);
```

Gives the tokens of `src` in bytes, in the order of the source. The bytes between tokens have no token.

A text that does not parse gives the tokens of its parsed part. A fallback then reads the rest of the text by its characters. The result has a value in this case too.

A highlighter with no grammar gives the error `no_grammar`. A head variant that the grammar does not define gives a warning. See the head variant below.


## get_tokens

```
std::vector<uint32_t> get_tokens(const std::string& src);
```

Gives the tokens of `src` in the semantic token format of VS Code. Each token has 5 numbers:

1. the line, as the difference to the line of the token before,
2. the column in UTF-16 code units, as the difference to the column of the token before on the same line, or from the start of the line,
3. the length in UTF-16 code units,
4. the type index,
5. the modifiers, always 0.

A highlighter with no grammar, or an empty text, gives an empty vector.


## colored_text

```
std::string colored_text(const std::string& src,
	const std::vector<highlight_token>& tokens, const term::colors& tc);
```

Gives `src` with the terminal color of each token. The bytes between tokens have no color.


## The head variant of a text

A grammar with `@variants` can take its variant from the head of the text. `@highlight variant: <head rule>, <treemr pattern>.` names the head rule and the pattern. The highlighter parses the text from the head rule, and runs the pattern on that tree. The text of the last capture of the first match is the variant name.

The rules of this form are in the part "The variant of the head of a text" of the [`highlight` command](tgf_tool.md#the-variant-of-the-head-of-a-text).


## Debug calls

```
size_t nt_count() const;
std::string get_nt_name(size_t id) const;
std::string get_nt_type(size_t id) const;
static const std::vector<std::string>& get_token_types();
static const std::vector<std::string>& get_token_modifiers();
```

- `nt_count` gives the count of nonterminals of the grammar.
- `get_nt_name` gives the name of a nonterminal id.
- `get_nt_type` gives the type name of a nonterminal id, or an empty string when the nonterminal has no type.
- `get_token_types` and `get_token_modifiers` give the legend.


## Example

```
#include <iostream>
#include "syntax_highlighting.h"

int main() {
	idni::syntax_highlighting hl(R"(
		@use char class alpha, digit, space.
		@highlight keyword: word; number: num.
		start => _ (item _)*.
		item  => word | num.
		word  => alpha+.
		num   => digit+.
		_     => space*.
	)");
	if (!hl.good()) { std::cerr << hl.diagnostics(); return 1; }
	auto r = hl.byte_tokens("let 42");
	if (!r.has_value()) return 1;
	const auto& names = idni::syntax_highlighting::get_token_types();
	for (const auto& t : r.value())
		std::cout << t.start << ' ' << t.end << ' '
			<< names[t.type] << '\n';
}
```

The program prints:

```
0 3 keyword
4 6 number
```
