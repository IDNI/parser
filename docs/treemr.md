[back to index](../README.md#overview-of-types)

# treemr

```
#include "format/treemr/treemr.h"
namespace idni::treemr;
```

treemr (tree match and replace) matches a text pattern against a parse tree. It gives three operations:

| Operation | Question | Calls |
|---|---|---|
| match | Does the root itself match the pattern? | `match` |
| search | Does the pattern match at a node below the root? | `search`, `search_all`, `search_each` |
| replace | Change each match into a new node | `replace`, `replace_if`, `replace_until`, `replace_fixpoint`, `trim`, `trim_top` |

A pattern compiles into a `compiled_pattern`, which does not depend on a tree type. A `matcher` runs it on a tree through a `node_adapter`.

The `@highlight` directive of TGF takes treemr patterns. See [`syntax_highlighting`](syntax_highlighting.md).

The file `src/format/treemr/README.md` gives more examples and the full rules of the anchors and of the ambiguity modes.


## The pattern language

A pattern is a sequence of slots. Each slot matches one or more consecutive sibling nodes. An edge goes down into the children of a node.

### Atoms

| Syntax | Matches |
|---|---|
| `name` | a nonterminal node with the name `name` |
| `%` | any node |
| `'c'` | a node with the terminal text `c` |
| `"str"` | a node with the terminal text `str`, or consecutive terminal leaves with this text |
| `( ... )` | a capture group |
| `( a \| b )` | an alternation in a capture group |

A literal allows the escapes `\a \b \f \n \r \t \v \\ \/ \xHH \uHHHH \UHHHHHHHH`, `\'` in a character literal and `\"` in a string literal.

### Quantifiers

| Quantifier | Meaning |
|---|---|
| `*` | zero or more |
| `+` | one or more |
| `?` | zero or one |

A quantifier is greedy.

### Edges

| Edge | Meaning |
|---|---|
| `a > s` | the sequence `s` matches the direct children of `a` |
| `a >> s` | the sequence `s` matches somewhere below `a`, at any depth |

The sequence after an edge takes the rest of the sequence. So `row > cell ',' cell` means that `cell ',' cell` are all children of `row`. Use parentheses to stop the edge: `(row > cell) ',' cell`.

The sequence after an edge can start at any child, unless an anchor fixes it.

### Anchors

| Anchor | Place | Meaning |
|---|---|---|
| `^` | the first slot of a sequence | the sequence starts at the first child |
| `$` | the last slot of a sequence | the sequence ends at the last child |
| `/` | before the whole pattern | the match root is the root of the searched tree |
| `!` | after an atom | the matched node has no children |

A `^` at the top level of a pattern is a compile error. An atom with `!` and an edge is a compile error.

### Captures

Each `( ... )` is a capture group. The groups have numbers from 1, in the order of their opening parenthesis. Number 0 is the match root. A capture keeps the first node that it matched and the end of its nodes. An optional group with no match keeps `nullptr`.

`#` starts a comment to the end of the line. Two slots need a space or a comment between them, for example `row > cell ',' cell`. Around an edge, inside a parenthesis and around `|`, a space is optional, for example `row>(',')`.

The grammar of the pattern language is `src/format/treemr/treemr.tgf`.


## compile

```
diagnostics::result<compiled_pattern> compile(std::string_view pattern);
```

Compiles `pattern`. A syntax error gives the error `parse_error`, and no exception. The function is not thread safe, because the parser of the pattern language is one object for the process.


## matcher_for

```
template <typename C, typename T>
auto matcher_for(const nonterminals<C, T>& nts, std::string_view pattern)
	-> diagnostics::result<matcher<pnode_type<C, T>>>;
template <typename C, typename T>
auto matcher_for(const nonterminals<C, T>& nts, compiled_pattern pat)
	-> matcher<pnode_type<C, T>>;
template <nt_source P>
auto matcher_for(const P& p, std::string_view pattern);
template <nt_source P>
auto matcher_for(const P& p, compiled_pattern pat);
```

Makes a matcher for the parse trees of a parser. The matcher keeps a reference to `nts`, so `nts` must live as long as the matcher.

The `nt_source` forms take an object with its own nonterminals. Each parser that the `tgf` tool generates is such an object:

```
auto m = matcher_for(my_parser::instance(), "row > cell ',' cell");
```

With the generator option `--treemr true`, a generated parser also has the member `matcher(pattern)`.


## match_result

```
struct match_result {
	tref  root = nullptr;
	trefs captures;
	trefs capture_ends;
	tref operator[](size_t i) const;
	size_t size() const;
	explicit operator bool() const;
	template <typename NodeT>
	trefs capture_nodes(size_t i) const;
};
```

- `root` is the matched node, or `nullptr` for no match.
- `captures[i - 1]` is the first node of capture `i`.
- `capture_ends[i - 1]` is the sibling after the last node of capture `i`, or `nullptr` at the end of the child list.
- `operator[](0)` gives `root`, and `operator[](i)` gives `captures[i - 1]`.
- `size` gives 0 for no match, else `1 + captures.size()`.
- `capture_nodes(i)` gives all nodes of capture `i`.


## match

```
bool match(tref root, ambig_mode mode = ambig_mode::FORBID) const;
bool match(tref root, match_result& m, ambig_mode mode = ambig_mode::FORBID) const;
```

Is `true` when `root` itself is the match root. The second form also fills `m`.


## search, search_all and search_each

```
bool search(tref root, ambig_mode mode = ambig_mode::FORBID) const;
bool search(tref root, match_result& m, ambig_mode mode = ambig_mode::FORBID) const;
std::vector<match_result> search_all(tref root, ambig_mode mode = ambig_mode::FORBID) const;
std::vector<match_result> search_each(tref root, ambig_mode mode = ambig_mode::FORBID) const;
```

`search` is `true` when the pattern matches at a node of the tree below `root`, or at `root`.

`search_all` gives the first match of each match root.

`search_each` gives one match for each node that capture 1 can bind at a match root. For example, `row > (',')` on the text `1,2,3` gives one match with `search_all`, and two matches with `search_each`. A pattern with no capture gives the same matches as `search_all`.


## replace

```
using replace_fn = std::function<tref(const match_result&)>;
using query_fn = std::function<bool(tref)>;

tref replace(tref root, replace_fn fn, ambig_mode mode = ambig_mode::FORBID) const;
tref replace_if(tref root, replace_fn fn, query_fn query,
	ambig_mode mode = ambig_mode::FORBID) const;
tref replace_until(tref root, replace_fn fn, query_fn query,
	ambig_mode mode = ambig_mode::FORBID) const;
```

`replace` tests each node as a match root, children before parents, and calls `fn` for each match. It returns the root of a new tree. The old tree does not change.

`fn` returns one of these:

- the matched node, for no change,
- `nullptr`, to delete the matched node,
- another node, to put in the place of the matched node.

A parent sees the new children. Equal subtrees share one call of `fn`, so `fn` must be a pure function.

`replace_if` does not change a subtree whose root does not satisfy `query`. `replace_until` does not change a subtree whose root satisfies `query`.


## trim and trim_top

```
tref trim(tref root, ambig_mode mode = ambig_mode::FORBID) const;
tref trim_top(tref root, ambig_mode mode = ambig_mode::FORBID) const;
```

`trim` deletes each match at each depth. It deletes an inner match first, and then it tests the parent again.

`trim_top` deletes only a match with no matched node above it. It does not test the nodes below a deleted node.


## replace_fixpoint

```
static constexpr size_t default_max_fixpoint_iters = 1000;

diagnostics::result<tref> replace_fixpoint(tref root, replace_fn fn,
	ambig_mode mode = ambig_mode::FORBID,
	size_t max_iters = default_max_fixpoint_iters) const;
```

Runs `replace` again until a pass changes nothing. After `max_iters` passes with a change, the result is an error. `max_iters` 0 means no limit.


## ambig_mode

```
enum class ambig_mode : uint8_t { FORBID, ANY, UNIQUE, ALL };
```

An `__AMB__` node holds the alternative parses of one span. The mode tells how a pattern treats such a node:

| Mode | A match that crosses an `__AMB__` node |
|---|---|
| `FORBID` | is refused. The match root, its parent and its subtree must hold no `__AMB__` node. |
| `ANY` | needs at least one alternative that matches |
| `UNIQUE` | needs exactly one alternative that matches |
| `ALL` | needs all alternatives to match |

With `ALL`, a capture that differs over the alternatives becomes a new `__AMB__` node with the span `{0, 0}`. This node is not part of the forest.


## node_adapter

```
struct node_adapter {
	std::function<bool(tref, std::string_view)> is_nt_fn;
	std::function<bool(tref, std::string_view)> is_terminal_fn;
	std::function<tref(std::string_view nt, const trefs& children)> make_node_fn;
	std::function<std::optional<std::string>(tref)> terminal_leaf_text_fn;
};

template <typename C = char, typename T = C>
node_adapter parse_node_adapter(const nonterminals<C, T>& nts);
```

A `matcher<NodeT>` asks the adapter about the nodes:

- `is_nt_fn` tells if a node is the nonterminal with a name.
- `is_terminal_fn` tells if a node has a terminal text. With no function, a literal of a pattern does not match.
- `make_node_fn` makes a node for a capture of `ALL`. With no function, `ALL` keeps the capture of the first alternative.
- `terminal_leaf_text_fn` gives the text of a terminal leaf.

`parse_node_adapter` makes an adapter for a parse tree, and `matcher_for` uses it. For another tree type, make the adapter and the matcher:

```
auto m = matcher<my_node>(std::move(compiled), std::move(adapter));
```

`lcrs_tree<T>` in `utility/tree.h` has eight of these operations as members: `match`, `search`, `search_all`, `replace`, `replace_if`, `replace_until`, `trim` and `trim_top`. For example, `t.search(m)` and `t.replace(m, fn)`. It has no `search_each` and no `replace_fixpoint`.


## Example

```
#include <iostream>
#include "format/treemr/treemr.h"

using namespace idni;
using namespace idni::treemr;

int main() {
	nonterminals<char> nts;
	auto g = tgf<char>::from_string(nts,
		"@use char class digit."
		"start => row. row => cell (',' cell)*. cell => digit+.");
	if (!g.has_value()) return 1;
	parser<char> p(g.value());
	auto res = p.parse("12,34,5", 7);
	if (!res.found) return 1;
	tref root = res.get_shaped_tree2();

	auto m = matcher_for<char, char>(nts, "row > (cell)");
	if (!m.has_value()) return 1;
	std::cout << m.value().search(root) << ' '
		<< m.value().search_all(root).size() << ' '
		<< m.value().search_each(root).size() << '\n';
}
```

The program prints:

```
1 1 3
```
