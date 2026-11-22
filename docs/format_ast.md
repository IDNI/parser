# format AST views

`tgf grammar.tgf gen --ast` writes `NAME_ast.generated.h` beside the parser header `NAME.generated.h`.
`NAME` is the name of the parser, by default the base name of the grammar file with `_parser`.
The header has the namespace `NAME_ast`, inside the namespace of `--namespace` when it is set.
In C++, set `parser_gen_options::ast` to `true` for `generate_parser_cpp()`.

The header includes only the parser header. It does not need the header of `--builders`.
`gen` writes its files in this order: the parser header, the builder header, the AST header, the companion source.

The generator reads the rule descriptions of the grammar. See [tgf](tgf.md).
`generate_parser_cpp_from_string()`, `generate_parser_cpp_from_file()` and `tgf gen` set the load option `describe-rules` for their load.
A grammar without rule descriptions, for example a grammar made in C++ code, gives the error `ast_need_rule_descriptions`, and the generator writes no file.

## views

Each rule and each label of the TGF text gets one view type, `RULE_view`.
A helper rule of the lowering has no description, so it gets no view.
A rule with no description, for example a `@dynamic` rule, is read through `node_view`.

A view holds one `tref` of the shaped tree. It does not own the tree.
Keep a handle of the root, for example `tree::geth(root)`, while you use the views.

| Member | Result |
|---|---|
| `static from(tref t)` | `diagnostics::result<RULE_view>`. An error `ast_ambiguity_node` when `t` is an ambiguity node, and `ast_wrong_kind` when `t` is null or has another kind |
| `ref()` | the `tref` of the view |
| `explicit operator bool()` | true when the view has a node |
| `terminals()` | the retained terminals of the node, as UTF-8 text |

`from()` is the only way to make a view from a raw `tref`. The accessors make the views of the children.
A view accepts the shaped tree of the default shaping and guards of the grammar, for example `r.get_shaped_tree2()`.

```
auto r = json_ast_parser::instance().parse(text.data(), text.size());
const tref root = r.get_shaped_tree2();
const auto keep = json_ast_parser::tree::geth(root);
auto start = json_ast_parser_ast::start_view::from(root);
if (start.has_value()) {
	auto o = start.value().value().as_object();
	if (o.has_value() && o.value().contains("name")) { /* ... */ }
}
```

## accessors

The generator projects each rule through the shaping of the grammar: the trim, the inline of nodes and paths, and the trim of terminals.
The class `shaping_projection<C, T>` in `shaping_projection.h` does this projection. The [tree printer](tree_printer.md) uses the same class.
The trim of terminals runs after the inline steps. So for `@trim all terminals` and `@trim children terminals`, the node that holds a terminal after the inline steps counts.
A trimmed child is absent. An inlined child gives its own children in its place.
A path inline `a > b` gives the node `b` in the place of `a`, when each tree of `a` has a child `b`.
Then the view `a_view` reads the node `b`: its `from()` accepts the kind `b`, and an accessor of a parent gives `a_view`.
A path that matches only in some trees gives the warning `ast_conditional_path`, and the view of the parent has no accessor.
A path that matches in no tree does not count, and the next path with the same start counts.
The accessors then count the children of each kind.

| Children of one kind | Accessor |
|---|---|
| exactly one | `KIND_view KIND()` |
| zero or one | `std::optional<KIND_view> KIND()` |
| always `n`, with `n` > 1 | `KIND_0()` to `KIND_<n-1>()`, by position |
| any count, at one place of the rule | `std::vector<KIND_view> KIND()`, in source order |
| one field each, in one repeat or optional | `std::vector<std::tuple<...>>` or `std::optional<std::tuple<...>>`, named `A_B()` |
| a rule whose alternatives each hold one rule node | `is_KIND()` and `as_KIND()`, with a `diagnostics::result` |
| a rule whose alternatives hold fixed fields, with another sequence of kinds in each alternative | `alt_N()` for the alternative `N`, from 0 |

A label is a rule, so its accessor has the name of the label.

An optional or a repeat of terminals only, for example `'-'?`, gets `bool optional_N()` or `std::size_t repeat_N()`, numbered in the rule from 0.
It needs one alternative in the rule, and a character that occurs once in the form and in no other kept terminal of the rule.
The accessor counts the terminal children with that character.
Else, or when the shaping removes a terminal of the form, the generator gives the warning `ast_unrecoverable_literal`.
A character class child gives its text: `std::string`, `std::optional<std::string>` or `std::vector<std::string>`.

A kind with more than one place in a rule and a variable count has no bounds in the shaped tree.
The generator gives the warning `ast_unrecoverable_field` for it, and the view has no accessor for that kind.

`alt_N()` needs alternatives with no optional, no repeat and no inner alternative after the shaping.
Each alternative needs another sequence of kinds of its rule children, so the kinds of the children tell the alternative.
`alt_N()` gives `std::optional<KIND_view>` for one field, `std::optional<std::tuple<...>>` for more fields, and `bool` for no field.
It has a value only when the kinds of the rule children are the kinds of the alternative `N`, in this order.
The accessors of the single kinds stay. A kind that an `alt_N()` reads gets no warning `ast_unrecoverable_field`.

The view follows all alternatives of a rule, also the alternatives of each guard.
The generator also plans the rule with the alternatives that have no guard, and then with these alternatives and the alternatives of one guard, for each guard of the grammar.
Such a plan is covered when the plan of all alternatives reads each node that its accessors read.
Examples are a subset of the choices, `std::optional` for a field that occurs exactly once, and a vector for any count of a kind.
When the plan of all alternatives does not cover one of these plans, the generator gives the warning `ast_guard_layouts`, and the view of the rule has no accessor.
A rule that inlines itself or a rule with no description gives the warning `ast_lost_inline`, and its view has no accessor.

A generated name never hides another name, and it never holds `__`. A C++ keyword, a member of the view (`ref`, `from`, `terminals`, `text`, `size`, `at`, `items`, `entries`, `find`, `contains`, `keyed_`), a view type, `tref` or a part of the namespace gets a suffix `_0`, `_1` and so on.
C++ reserves a name with `__` or with a leading `_`, so such a rule gets the base name `rule_ID`.

## detection

The generator finds three shapes in the descriptions. It ignores a trimmed child that holds only space, tab, CR or LF.
A trimmed child with other text stops the detection.

A list has one of these bodies. `I` is one rule, `P` is a fixed nonempty terminal text, `L` and `R` are `[` `]`, `{` `}` or `(` `)`.

```
I*
I+
I (P I)*
[I (P I)*]
L [I (P I)*] R
L [S] R        where S => I (P I)*
```

A list view gets `std::vector<I_view> items()`, `std::size_t size()` and `std::optional<I_view> at(std::size_t i)`.

A map is a list whose item rule has exactly two required fields, a key `K` and a value `V`, and fixed punctuation between them.
The key must have a string shape, or be the body of a string.
A map view gets `entries()`, a vector of `std::pair<K_view, V_view>` in source order.
It keeps each duplicate key. `find(key)` gives the value of the first entry with that key text, and `contains(key)` tells if one exists.

A string has the body `D B D`, with the same one-character quote `D` at both ends.
`B` is a repeat of character text, or a rule or a label of such a repeat.
`D` is `"`, `'` or `` ` ``. Another delimiter makes no string.
A string view gets `text()`, the body without the quotes. The body rule also gets `text()`.
When the shaping removes a part of the body text, the generator gives the warning `ast_lost_string_body`.
The view then has no accessor, and the rule is no map key.
A shaping that removes a quote makes no string. The view then has no `text()` and no warning.
See the list below.
The text keeps its escapes. A decoder needs the directive `@api`, see below.

In `src/format/json/json.tgf`, `object` is a map of `object_pair`, `arr` is a list of `value` through `values`, and `q_str` is a string with the body `str`.

## shaping steps that remove text or a literal

`S` is the string rule or the rule of a literal form. `B` is the body of a string.

- `@trim B`, or the trim of a node in the body: the string loses its text.
- `@trim children` or `@trim children terminals` of `B` or of a node in it: the string loses its text.
- The same steps at `S` remove the quotes, so `S` is no string. At a literal rule, they remove the literal.
- `@trim all terminals`: it removes the quotes and each literal, except below a node of `except children of`.
- `@trim all terminals except children of S`: the string loses the text of each node below `S`.
- A path inline that can match at `B` or at a node in the body: the string loses its text.
- A path inline at `S` that matches in each tree and ends below the body: the string loses its text.
- A path inline at a literal rule that matches in each tree: the view reads the path end, and the literal is lost.
- `@trim` of an inlined node in a literal form: the form holds nothing, and no warning comes.

A trim or a node inline of `S` or of its parent, and a path inline at the parent, keep the text.
A path inline at `S` that matches only in some trees keeps the text. The parent then gives `ast_conditional_path`.

## the @api overrides

The directive `@api` gives a rule its shape. See [the TGF format](tau_grammar_format.md).
An override replaces the shape that the generator finds, and the accessors of that shape.
It does not change the parser, the shaping or the guards. The view reads the same shaped tree.

| Directive | Accessors of the view |
|---|---|
| `@api r.` | no view. A view that reads `r` is an error |
| `@api r :raw.` | only `from()`, `ref()` and `terminals()` |
| `@api r :string.` | `text()` |
| `@api r :string, decode=text.` | `text()`, and `as_string()` with the same text |
| `@api r :string, decode=json.` | `text()`, and `as_string()` with the JSON escapes decoded |
| `@api r :number, type=double.` | `as_double()` |
| `@api r :bool_true.` and `@api r :bool_false.` | `as_bool()`, true or false |
| `@api r :null.` | `is_null()`, always true |
| `@api r :list, element=e.` | `items()`, `size()` and `at(i)` of the fields `e` |
| `@api r :map, key=k, value=v.` | `entries()`, `find(key)` and `contains(key)` |

`as_string()` and `as_double()` give a `diagnostics::result`.
The profile `json` uses the escapes of `escapes::json`. A bad escape, for example a lone surrogate, gives the error of the decoder.
`as_double()` reads the whole text of the node. Other text gives `ast_not_a_number`.
A number above the largest double gives `ast_number_range`. A number below the smallest double, for example `1e-400`, reads as 0, as `format::json::parse_number()` reads it.

The items of a list or a map are at one of these places:
- the items of a list that the detection finds,
- the fields `e` of the rule at one place,
- the same two places in a field of the rule that occurs at most once and at one place.

A map item is a rule with the field `k` once and the field `v` once.
The key `k` must have `text()`: a string or a string body, with no `@api` shape other than `string`.
When the key has a decode profile, `find(key)` and `contains(key)` compare the decoded text.
`duplicates=keep`, or no option, keeps each entry. `duplicates=last` gives one entry for each key, at the place of its first entry, with the value of its last entry.
With `duplicates=last` or with a decoded key, the private member `keyed_()` decodes each key one time. `entries()` and `find()` use it.

The generator refuses an override that does not fit the rule. Each refusal is an error with the code `invalid_argument`, the label `target` and the label `option`.
The generator then writes no file.
An override of a directive `@api` in the TGF text also gives the labels `line` and `col` of that directive.
An entry of the option `api`, for example from the command line or from JSON, has no place, so its error has no `line` and no `col`.
The place is no part of the option text.

| Error | Option | Cause |
|---|---|---|
| `api_shape_mismatch` | the shape | `string` on a rule that is no string or string body, a shape on a rule with no description, or a list or a map on a rule with a lost inline or a conditional path |
| `api_shape_mismatch` | `decode` | `decode=json` on a string with another quote than `"` |
| `api_no_node` | the shape | the shaping trims or inlines the node of the rule |
| `api_text_removed` | the shape | the shaping removes the body of a string, or a part of the text of a number |
| `api_text_removed` | `key` | the shaping removes the body of the key |
| `api_no_field` | `element`, `key` or `value` | no place of the items holds the field |
| `api_not_unique` | `element` or `key` | the field has more than one place, or two places of items hold the key and the value |
| `api_bad_role` | `key` or `value` | the key or the value does not occur exactly once in the item, or the key has no `text()` |
| `api_excluded_needed` | none, the label `rule` names the view | a view reads a rule that `@api r.` excludes |

The load refuses an unknown shape, an unknown option, an option twice, a missing option, a bad value and an unknown decode profile, `api_unknown_profile`.

## the JSON policy

`src/format/json/json_ast_policy.h` gives the values of the views of a JSON grammar, as `format::json::tree::get()` reads them with the default read options.
A generated AST header does not include `json.h`. Only a file that includes the policy header depends on it.

| Function | Result |
|---|---|
| `ast_policy::number(v)` | the double of the terminals of the number view `v`, read by `format::json::parse_number()`. A zero has no sign. A text out of the range of a double gives `json_invalid_number` |
| `ast_policy::text(v)` | the text of the string view `v`, with the escape profile `json` decoded |

Add these lines to the JSON grammar, so a string decodes its escapes and an object keeps the last value of a repeated key:

```
@api object :map, key=q_str, value=value, duplicates=last.
@api arr :list, element=value.
@api q_str :string, decode=json.
@api number :number, type=double.
@api true_sym :bool_true.
@api false_sym :bool_false.
@api null_sym :null.
```

With these lines and the policy, the views give the values of `format::json::tree::get()`: each kind, each string, each key, each number as a double, the order of the entries and of the items, and a repeated key at its first place with its last value.
A lone surrogate escape and a number out of the range of a double give an error on both paths.
The views do not give the exact integers of the JSON tree. A number view keeps the text of the number, and the policy gives only its double.
The test `doctest_format_ast_json` builds `json_ast_api.tgf` from `src/format/json/json.tgf` and these lines, and compares the two paths.

## limits

- The views read a tree. They do not change it, and they do not print a text.
- Without an `@api` shape, numbers, Booleans and null have no value accessor.
- The views know only the start rule of the grammar. A parse with another start, `parse_options::start`, has a root of that rule.
  When that rule is inlined and has a path inline that matches in each tree, the root has the kind of the path end, and the view of the rule refuses it.
  Read such a root with the view of the path end.
  When the path matches only in some trees, the root has the kind of the rule in some trees and the kind of the path end in the others.
  Try the view of the rule first, and then the view of the path end.
