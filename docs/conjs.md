[back to index](../README.md#classes-and-structs)

# conjs

```
template <typename C = char, typename T = C> class conjs;
```

`conjs` represent a conjunction of `lits` (literal sequences). If there are more `lits` in conjunction all of them has to match the input to satisfy a production rule.

Class has the same API as `std::set<lits<C, T>>`

A grammar must not make a negation depend on itself over one span. For example, `a => d & ~b. b => d & ~a.` has no single answer for an input that `d` matches. The parser decides the conjunctions of each position from the shortest span to the longest. When no order decides the groups of a span, the parse fails with an error that names the span and the nonterminals of the cycle. An input that does not reach the cycle parses. The parse options `first_sets` and `regular_scan` leave out some rules that cannot match at a position. With such an option off, a parse can reach a cycle through such a rule and fail, and the same parse with the option on can give a result. A cycle on the empty string has no answer at any position, so each parse fails with an error. `grammar::negation_cycles()` gives the cycles of the enabled productions: an error for a cycle on the empty string, and a warning for each cycle that an input can reach on a longer span. The report changes when the guards change, so the grammar load does not hold it. The `tgf` tool prints it for the variant of the command. The check follows a literal only when the other literals of its sequence can match the empty string.
