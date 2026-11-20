[back to index](../README.md#classes-and-structs)

# tree_builder\<Tree>

`tree_builder<Tree>` builds a tree from the bottom up. It is in `utility/tree.h`.
`Tree` is `lcrs_tree<T>` or a tree type derived from it, for example `parser<C, T>::tree`.

A builder holds an ordered list of children, `trefs children`.
It uses `Tree::get(value, children)` to make each node, so the nodes are interned as with a direct `get()` call.

## operators

| Expression | Result |
|---|---|
| `tree_builder<Tree>()` | an empty builder |
| `tree_builder<Tree>(t)` | a builder with the one child `t` |
| `tree_builder<Tree>({ a, b })` | a builder with the children `a` and `b` |
| `b \| v` | a builder with one node: the value `v` with the children of `b` |
| `(b1, b2)` | a builder with the children of `b1`, then the children of `b2` |
| `tref(b)` | the one node of `b`. It gives `nullptr` when `b` does not hold exactly one node |

`b | v` takes a node value of the tree type, not a nonterminal id.
`size()` gives the number of children. `empty()` is true when there is none.

`|` binds tighter than `,`. Thus `a, b | v` wraps only `b`, and `(a, b) | v` wraps both.
In an argument list or a braced list, the comma is a separator and not the operator.

## examples

```cpp
using tb = tree_builder<lcrs_tree<char>>;
tref t = (tb(b), tb(c)) | 'a';          // a(b c)
tref leaf = tb() | 'a';                 // a
tref nested = tb({ b, c }) | 'x' | 'y'; // y(x(b c))
```

A parser tree takes `pnode` values. Each value carries its literal and its span:

```cpp
using P = parser<char>;
using pbuilder = tree_builder<P::tree>;
tref e = (pbuilder(one) | int_node, pbuilder(plus), pbuilder(two) | int_node)
	| add_node | expr_node;
```

Here `int_node`, `add_node` and `expr_node` are `P::pnode` values.

# generated builders

`tgf grammar.tgf gen --builders` writes `NAME_builders.generated.h` beside the parser header `NAME.generated.h`.
`NAME` is the name of the parser, by default the base name of the grammar file with `_parser`.
The header has the namespace `NAME_builders`, inside the namespace of `--namespace` when it is set.
In C++, set `parser_gen_options::builders` to `true` for `generate_parser_cpp()`.

The generator reads the rule descriptions of the grammar. See [tgf](tgf.md).
`generate_parser_cpp_from_string()`, `generate_parser_cpp_from_file()` and `tgf gen` set the load option `describe-rules` for their load.
A grammar without rule descriptions, for example a grammar made in C++ code, gives an error, and the generator writes no file.

## functions

The header has one function `make_NAME()` for each rule of the TGF text and for each label.
A function returns the node of its rule, with `tref` children, or `nullptr` for a wrong argument.
A helper rule of the load, for example `__E_list_0`, gets no function.
A function adds the children of an optional, a repeat or a group directly to its node.
So a built tree has no helper node, as a shaped parse tree.

The parameters of an alternative come from its elements:

| Element | Parameter |
|---|---|
| terminal | none. The function makes one leaf for each character |
| rule or label | `tref` |
| character class or range | `terminal_type`, the character. The function makes the class node with one leaf |
| `null`, lookahead | none |
| optional, with a body of no parameter | `bool` |
| optional, with a body of one parameter `P` | `std::optional<P>` |
| optional, with a body of more parameters | `std::optional<std::tuple<P...>>` |
| repeat, with a body of no parameter | `std::size_t`, the count |
| repeat, with a body of one parameter `P` | `std::vector<P>` |
| repeat, with a body of more parameters | `std::vector<std::tuple<P...>>` |
| group of one alternative | the parameters of the alternative, in place |
| group of alternatives that each hold one rule | one `tref`. The function checks its nonterminal |

A repeat with the least count 1 and no item gives `nullptr`. A debug build stops at an assert.

A parameter of a rule or a class has the name of its symbol. Another parameter has the name `p` with its index.
Two parameters of one symbol get the index, for example `a_0` and `a_1`.
A name that the header uses, a C++ keyword or the name of another parameter gets a suffix such as `_0`.
For example, `clash => ch_ 'x'.` gives `make_clash(tref ch__0)`, because the body uses `ch_`.

These forms give a warning and no function:

| Form | Result |
|---|---|
| a negation or a conjunction in an alternative | no function for the alternative |
| a group of alternatives of other forms | no function for the rule. Give the group a label |
| a `@dynamic` rule | no function |

## overloads

Each alternative of a rule gives one overload of `make_NAME()`.
The alternatives that each hold one rule give one overload with one `tref`, which checks the nonterminal of its argument.
Two overloads with the same parameters get a first tag parameter `alt<K>`, where `K` is the index of the alternative.
`bool`, `std::size_t` and `terminal_type` count as the same parameter, because they convert into each other.
A call with a tag reads `make_op(alt<1>{})`.

## shaped()

`shaped(root)` applies the shaping of the grammar to a complete tree: `@trim`, `@inline` and a path inline.
Apply it to the root only. A path inline needs the ancestors of a node.
It uses `parser::shape()`, the shape steps of a parse result.

```cpp
namespace eb = builders_expr_parser_builders;
tref n = eb::make_factor(eb::make_number({ '4', '2' }));
tref root = eb::make_start(eb::make_expr(eb::make_term(n)));
std::string text = builders_expr_parser::tree::get(root).get_terminals(); // "42"
tref tree = eb::shaped(root); // the shaped tree of a parse of "42"
```

## limits

A built tree has spans `{ 0, 0 }`.
A trimmed rule, for example whitespace, needs its node as an argument, because the text of the tree has no other source.
`shaped()` then removes the node, as for a parse.
