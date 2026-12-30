[back to index](../README.md#classes-and-structs)

# tgf

```
template <typename C = char, typename T = C> struct tgf;
```

The simplest way to create a grammar is to use Tau Grammar Format which is an EBNF-like language for describing grammars.

Library implements a TGF parser which parses TGF from a string or from a file and it transforms the parsed forest into a `grammar` which can be used by a `parser`.

## functions

```
static idni::diagnostics::result<grammar<C, T>>
from_string(const std::basic_string<C>& s)
```

```
static idni::diagnostics::result<grammar<C, T>>
from_file(const std::string& filename)
```

`from_file` reads the file through the file layer, `fs::read`.
A load error of a file grammar names the file in the label `path`.
A syntax error and an error at a place in the text also give `line` and `col`.
A file that does not open gives an `io_error` with its absolute path in `path` and the given name in `name`.

`@use "PATH".` loads another grammar file, see [@use](tau_grammar_format.md#use).
`@use "PATH" as x.` puts the rules of that file under the prefix `x`, for example `x::word`.
A source bundle load and `tgf gen` give the same names as the file load.
A file loader reads each used file through the file layer.
A string loader reads no file, so its `@use "PATH"` gives the error `Imported source is missing`.
`from_string(nts, text, sources)` takes a source bundle: a map from the logical name of each used file to its text.
A logical name is the path of the used file from the folder of the main text, in the normal form of `fs::lexically_normal`.
The load reads no file. A used file with no text in the map gives `Imported source is missing`.
`from_file(nts, filename, measure, &loaded)` gives the texts that the load read in `loaded`, so a later load from them reads no file.
`collect_file(filename)` gives the same texts and builds no grammar. It reads the used files with the rules of `from_file`, so a cycle, a missing file and a syntax error give the same errors.
`tgf_sources<C>` in `format/tgf/tgf_sources.h` holds `collect_file`, `source_bundle` and the walk of the used files. It has its own object in the library, so a program that calls `tgf_sources<char>::collect_file` links no grammar loader.
Each error of a used file names that file in `path`.

`generate_parser_cpp_from_file(filename, opt)` of `src/tgf/parser_gen.h` generates a parser from a grammar file and its used files.
`generate_parser_cpp_from_string(filename, text, sources, opt)` generates a parser from a main text and a source bundle. It reads no file.
`tgf <tgf file> gen` generates the parser from the texts of the grammar load. It does not read a used file again.
The generated header holds the rules of each used file, so the generated parser reads no grammar file.
`gen --depfile FILE` writes a depfile in Make syntax: the first generated file depends on the main file and on each used file. The depfile names the files that the load read, also through a folder link. A build tool such as Ninja then runs `gen` again when a used file changes. With CMake 3.28.3 and Ninja, a `#` or a `$` in the path of a used file makes `gen` run in each build, with the same result. `add_tgf_specialization_for` has the same limit. CMake 4.4.2 does not have it.
`from_file(nts, filename, measure, &loaded)` also gives in `loaded.identities` the file of each text by its logical name. The main text has an empty name.
`gen --source-data FILE` writes the texts of the main file and of each used file as C++ data. A specialized binary embeds this data, so its `gen` gets the used texts and reads no file.

`from_string` and `from_file` create the nonterminal symbol table. The grammar owns it.
`grammar::nts_ptr()` returns the owning handle. A saved copy of the handle
keeps the table alive after the grammar is gone.

Each function has two more overloads. The first parameter selects the table:

- `nonterminals<C, T>&` uses the caller's table. The grammar does not own
  it, and `nts_ptr()` returns a handle that owns nothing.
- `std::shared_ptr<nonterminals<C, T>>` shares the table with the caller. A
  null pointer makes the grammar create and own a table.

Usage:
```
grammar g = diagnostics::exit_on_fail(tgf<char>::from_string(
		"greeting => \"hi\" | \"hello\"."));
parser p(g);
auto r = p.parse("hi");    // r.found == true
     r = p.parse("hello"); // r.found == true
     r = p.parse("table"); // r.found == false
```

The presplit loaders `from_string_presplit` and `from_file_presplit` split the text into statements first.
A `.` ends a statement. The two dots of a range, `'a'..'z'`, do not end it.
A load with an error, also a bad range, gives no grammar.
They read each `@escape` of the text before the first statement, so the escape profile is the same as in `from_string`.

An unproductive nonterminal gives a warning by default. Set `unproductive-error`
in the current options repository to make it an error. The load then gives no grammar.
The option applies to all string, file, and presplit loaders.

```cpp
idni::options_repository repo;
idni::options_scope scope(repo);
repo.declare(idni::grammar_option_set());
repo.set("unproductive-error", true);
auto r = idni::tgf<char>::from_string("start => missing.");
// r.has_error() is true, and the error names missing.
```

The `tgf` tool accepts `--unproductive-error` on commands that load a grammar.
For example, `tgf x.tgf gen --unproductive-error` exits with an error for a missing rule.
A consumer can use `generate_parser(x.tgf TGF_ARGS --unproductive-error)` to stop its build on that error.
There is no grammar directive for this option.
Names from `@dynamic` and invalid classes from `@use` give no unproductive warning or error.
An invalid class keeps its own load error.

Set `describe-rules` in the current options repository to keep a description of each rule of the TGF text.
The option has the owner `load` and defaults to `false`. It applies to all string, file, and presplit loaders.
`grammar::descriptions()` gives the descriptions, or null when the load did not keep them.
The value maps the id of each nonterminal to its `rule_description` (`src/grammar_description.h`).
A description holds the alternatives of all statements of the rule, in source order.
Each alternative holds its elements in the form of the TGF text, its production guard, and a flag for a conjunction.
A sequence of two or more factors has no element for a factor that loads as `null`. The parse gives such a factor no child.

| TGF | element |
|---|---|
| `name`, `null` | `symbol` |
| `'a'`, `"abc"`, a hex terminal, `"abc"/i` | `terminal`, with the decoded characters as written |
| `'a'..'z'` | `symbol`, with the nonterminal of the range class |
| `X?`, `[ ... ]` | `optional` |
| `X+`, `{ ... }` | `repeat` with `min` 1 |
| `X*` | `repeat` with `min` 0 |
| `( ... )` | `group` |
| a lookahead or a lookbehind | `lookahead` |
| `~X` | `negation` |
| `factor :name` | `symbol` with `label` true |

A label is a rule of its own, with its own description.
An optional, a repeat, a lookahead or a negation of a group takes the alternatives of the group as its body.
An alternative with a conjunction keeps the elements of its first conjunct that is not a negation.
The helper rules of the load, for example `__E_start_0`, have no description.
The options `--builders`, `--ast` and `--printer` of `tgf gen` set `describe-rules` for their load.
`--printer` writes the descriptions into the generated header as C++ data.

```cpp
idni::options_repository repo;
idni::options_scope scope(repo);
repo.declare(idni::grammar_option_set());
repo.set("describe-rules", true);
auto r = idni::tgf<char>::from_string("start => (start 'x'):more | 'x'.");
// r.value().descriptions() has the rules start and more.
```

A grammar with `char32_t` terminals takes a range of any Unicode code points.
A grammar with `char` terminals takes a range of bytes up to 0xFF, for example `'\x80'..'\xBF'`. Each end is one byte.
See [terminals](tau_grammar_format.md#terminals).

The suffix `/i` after a string or a character terminal matches each ASCII letter in both cases:
```
grammar g = diagnostics::exit_on_fail(tgf<char>::from_string(
		"start => \"select\"/i."));
parser p(g);
auto r = p.parse("SELECT"); // r.found == true
     r = p.parse("sElEcT"); // r.found == true
     r = p.parse("selec");  // r.found == false
```
A non-ASCII letter keeps its case, and a range takes no suffix.
A literal with `/i` and no ASCII letter, for example `'_'/i`, is a plain literal. The printers show it with no suffix.
`'x'/i` can be the argument of a lookahead. `"select"/i` cannot, because it matches more than one character.
See [terminals](tau_grammar_format.md#terminals).

## special keywords

### `null` — epsilon (the empty production)

`null` is a built-in TGF keyword that denotes epsilon. Use it on the
right-hand side of a rule when the production may match the empty input.
It is **not** a nonterminal — do not write a `null => ...` rule of your
own; doing so shadows the keyword.

```
# matches either no value at all (empty cell) or the literal "x"
cell => null | "x".
```

This is how the CSV grammar (`src/format/csv.tgf`) models an empty cell:

```
nullvalue => null.
```

If you need to match the *literal three-character string* `null` (as JSON
does), spell it as a string literal:

```
null_sym => "null".
```
