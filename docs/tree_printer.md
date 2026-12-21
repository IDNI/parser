[back to index](../README.md#classes-and-structs)

# tree_printer\<C, T>

`tree_printer<C, T>` writes a shaped tree as a text of its grammar. It is in `tree_printer.h`.
The parse of that text gives the same shaped tree, in the cases that the section [limits](#limits) names.

Each node writes one form of its rule.
The kept terminals come from the tree.
The text that the shaping removes comes from the rule descriptions of the grammar.

## make()

```cpp
static diagnostics::result<tree_printer> make(const grammar<C, T>& g,
	const rule_descriptions<C, T>* descs = nullptr,
	const shaping_options* sh = nullptr,
	const guard_set* guards = nullptr);
```

The printer keeps a pointer to `g`. Keep the grammar alive while you use the printer.
A null argument takes the value of the grammar:

| Argument | Null value |
|---|---|
| `descs` | the rule descriptions of `g`. See [tgf](tgf.md) and the load option `describe-rules` |
| `sh` | the shaping options of `g` |
| `guards` | the enabled guards of `g` |

`make()` projects each rule through the shaping with the same code as the [format AST views](format_ast.md).
The report of `make()` holds the warnings of the grammar. A warning does not stop the printer.

## print()

```cpp
diagnostics::result<std::string> print(tref t) const;
diagnostics::result<void> print(std::ostream& os, tref t) const;
```

`print(t)` gives the text of the shaped tree `t`. The text is UTF-8 for a wide terminal type.
`print(os, t)` writes the same text to `os`. An error writes nothing.
The printer keeps the frames of the nodes on its own stack, so a deep tree does not use the C++ stack.

## the default forms

The shaped tree does not always tell which form of the removed text the source had.
The printer then writes a fixed default form, and `make()` gives the warning `printer_lost_choice`.

In a rule with a node, the printer writes the first form that matches the children:

- the first alternative in the order of the source,
- an optional with no kept part is present,
- a repeat with no kept part has its least count.

A removed node, for example a trimmed rule, writes a default text:

- the first alternative that ends, in the order of the source,
- an optional is absent,
- a repeat has its least count.

Thus `_ => [__]` of `json.tgf` writes nothing, `__` writes one space, and `EOL[crlf] => CR LF | LF` of `csv.tgf` writes `\r\n`.

## messages

Warnings of `make()`:

| Message | Cause |
|---|---|
| `printer_lost_choice` | two forms of a rule match the same children and write other text. Give each alternative a label to keep the form in the tree |
| `printer_no_description` | a rule has no description, and the shaping can remove text below it. The printer writes only the kept children of its node |

Errors of `make()`:

| Message | Cause |
|---|---|
| `projection_need_rule_descriptions` | the grammar has no rule descriptions |
| `printer_guard_class` | the guards of the printer change a derived class that a form tests. Give the grammar the same guards |

Errors of `print()`:

| Message | Cause |
|---|---|
| `printer_no_tree` | the tree is null |
| `printer_removed_data` | the shaping removes the text of a class or of a conjunction in the form that the node needs |
| `printer_lost_inline` | the node needs the form of a rule that inlines itself or a rule with no description |
| `printer_no_match` | the children of the node match no form of its rule |
| `printer_ambiguity_node` | the tree holds an ambiguity node |

An error names the rule of the node.
A rule part that cannot print fails only the nodes that need it. Other nodes of the rule print.

## guards

A form follows the guards of the printer.
So a printer with other guards than the grammar writes the removed text of its own guards.
The kept text comes from the tree. A node whose kept text has no form with the guards of the printer gives `printer_no_match`.

The load can derive a character class from a rule of the text. The parse tree keeps the derivation of that rule.
So the printer uses the form of the rule, with the guards of the printer.
A derived class with no description has no such form. The printer then tests its terminal with the class of the grammar.
The grammar derives its classes only for its own guards.
So `make()` refuses a guard set that changes such a class, with `printer_guard_class`.

## generated printer

`tgf gen --printer` writes `NAME_printer.generated.h` in the namespace `NAME_printer`.
The header includes only the parser header and `tree_printer.h`.

```cpp
descriptions_type make_descriptions();
const idni::diagnostics::result<printer_type>& printer();
idni::diagnostics::result<std::string> print(tref t);
```

| Function | Value |
|---|---|
| `make_descriptions()` | the rule descriptions of the grammar as C++ data. They are equal to the descriptions of a TGF load with `describe-rules` |
| `printer()` | one printer for the program, with its own grammar and the guards of the grammar. The first call makes it, also when two threads call it |
| `print(t)` | the text of the shaped tree `t` from `printer()`, or the report of `printer()` when it has an error |

A grammar with no rule descriptions, for example a grammar in C++ code, gives the error `printer_need_rule_descriptions`, and the generator writes no file.

For other guards, give the descriptions to a new printer:

```cpp
auto g = json_parser_data::make_grammar();
g->set_variant("nonfinite");
const auto descs = json_parser_printer::make_descriptions();
auto pr = json_parser_printer::printer_type::make(*g, &descs);
```

## limits

- A default text can join two kept nodes. The round trip then holds only when the grammar separates them.
  For example, `start => id _ id.` with `@trim _.` prints the tree of `ab c` as `abc`, which parses to another tree.
- A built tree can print a text that parses to another tree.
  For example, the IRI tree `ihost(ireg_name("1.2.3.4"))` prints `1.2.3.4`, and the parse of that text gives `ipv4address`.
  A tree from a parse does not have this problem, because the parse picks the tree of its text.
- The printer adds no parentheses and knows no precedence and no associativity. No annotation of the grammar gives them.
- A derived class with no description prints only when its derivation is a terminal. Else `print()` gives `printer_no_match`.
- A wide terminal type has too many code points to test each one.
  The class test of `printer_lost_choice` is exact for a class with known code ranges: a range class, a predefined class, or a derived class of such classes.
  Two classes overlap when one of them has no known code ranges. So the warning can come with no lost choice.
