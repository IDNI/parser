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
