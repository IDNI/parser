[back to index](../README.md#tgf-tool)

# tgf tool

This library provides a command line tool `tgf` which takes a TGF file and allows to do several things:
- run tgf parser REPL UI
- generate a parser in C++
- run a parser for a given input string
- display information about a grammar

Usage:
```
tgf <tgf file> [ <global options> ] [ <command> [ <command options> ] ]
```

Global options (apply to any command):

```
        --help             -h      detailed information about options
        --license          -L      print license and exit
        --version          -v      print version and exit
```

where command can be one of:
```
repl       runs REPL UI (this is a default command if no command provided)
gen        generate a parser code
parse      parse an input string, file or stdin, exit with 1 when it does not parse
highlight  print the highlight tokens of an input, one JSON line for each token, or the input in colors with --colors
grammar    show information about grammar
test       run tester (requires a .tgf.test file)
regular    show the regular nonterminals, the reasons of the others and the longest-end proof
```

Options for `repl` command:
```
tgf <tgf file> [ repl ] [ <options> ]
        --auto-disambiguate
                                   enables auto-disambiguation (default: true)
        --char-classes             character classes, an entry is a class, class as name or range as name
        --colors           -c      use terminal colors (default: true)
        --conjunct-prefix          rewrite a positive conjunct with a free tail or a free head (default: true)
        --derive-char-classes
                                   scan rules that match one character as character classes (default: true)
        --dont-trim-terminals-of
                                   nonterminals whose terminals are kept
        --dynamic                  default values for a @dynamic nonterminal, each entry written as name=value
        --enabled-productions
                           -G      comma-separated enabled productions
        --error-verbosity  -v      parse error verbosity: basic, detailed, root-cause (default: detailed)
        --evaluate         -e      run a REPL command and quit
        --grammar          -g      print the grammar (default: false)
        --help             -h      detailed information about options (default: false)
        --highlight                highlight types, each entry written as type: nonterminal
        --highlight-auto           highlight by name and content heuristics (default: false)
        --highlight-variant
                                   the head rule and the treemr pattern of the variant of a text
        --init-stdin               read one init line before the first hello, used by tgf serve (default: false)
        --inline                   tree paths to inline, each written as a > b
        --inline-char-classes
                                   inline character classes (default: false)
        --json             -J      print and read JSON (default: false)
        --legacy-repl      -X      use the legacy terminal REPL (default: false)
        --measure          -m      measure parse time and counters, turns every measure flag on (default: false)
        --negation-prefix          test a negation with a free tail once for each start (default: true)
        --nodisambig-list          nonterminals whose ambiguity is kept
        --print-ambiguity  -a      print ambiguous nodes (default: true)
        --print-graphs     -p      print the parsed graph (default: true)
        --print-tml-facts          print the forest as TML facts (default: false)
        --print-tml-rules          print the forest as TML rules (default: false)
        --regular                  nonterminals that must be regular
        --regular-except           regular nonterminals that the DFA scan skips
        --regular-longest-end
                                   give only the longest end of a scan that the grammar proves (default: true)
        --regular-scan             scan the regular nonterminals with their DFA (default: true)
        --session                  session id of a tgf serve session
        --start            -s      starting literal (default: start)
        --stop-on-error            stop a text at its first failed statement (default: false)
        --trim                     nonterminals to trim from the tree
        --trim-children            nonterminals whose children are trimmed
        --trim-children-terminals
                                   nonterminals whose children and terminals are trimmed
        --trim-terminals           trim all terminals (default: false)
        --unproductive-error
                                   make an unproductive nonterminal a grammar load error (default: false)
        --variant                  the selected profile of enabled productions
        --variants                 profiles of enabled productions, each entry written as name=guard
```

Options for `gen` command:
```
tgf <tgf file> gen [ <options> ]
        --ast                      write a header with a typed read view for each rule (default: false)
        --auto-disambiguate
                           -a      enables auto-disambiguation (default: true)
        --builders                 write a header with a make_ function for each rule (default: false)
        --char-classes             character classes, an entry is a class, class as name or range as name
        --char-type        -C      input character type: char or an alias of char (default: char)
        --conjunct-prefix          rewrite a positive conjunct with a free tail or a free head (default: true)
        --decoder          -d      decoder function
        --depfile                  write the grammar files as a depfile of the parser
        --derive-char-classes
                                   scan rules that match one character as character classes (default: true)
        --dont-trim-terminals-of
                                   nonterminals whose terminals are kept
        --dynamic          -D      default values for a @dynamic nonterminal, each entry written as name=value
        --enabled-productions
                           -G      comma-separated enabled productions
        --encoder          -e      encoder function
        --header-only      -H      keep the parser in a single header (default: true)
        --help             -h      detailed information about options (default: false)
        --highlight                highlight types, each entry written as type: nonterminal
        --highlight-auto           highlight by name and content heuristics (default: false)
        --highlight-variant
                                   the head rule and the treemr pattern of the variant of a text
        --inline                   tree paths to inline, each written as a > b
        --inline-char-classes
                                   inline character classes (default: false)
        --json             -J      print and read JSON (default: false)
        --name             -n      name of the generated parser struct
        --namespace        -N      namespace for the generated parser
        --negation-prefix          test a negation with a free tail once for each start (default: true)
        --nodisambig-list  -A      nonterminals whose ambiguity is kept
        --output           -o      output file for the parser
        --output-dir       -O      output directory
        --printer                  write a header with a printer of the shaped trees (default: false)
        --regular                  nonterminals that must be regular
        --regular-except           regular nonterminals that the DFA scan skips
        --regular-scan             scan the regular nonterminals with their DFA (default: true)
        --source-data              write the grammar texts as C++ data for a specialized binary
        --start            -s      starting literal (default: start)
        --terminal-type    -T      terminal character type: char, char32_t, bool or an alias (default: char)
        --treemr                   add a matcher() member built on idni::treemr::matcher_for (default: false)
        --trim                     nonterminals to trim from the tree
        --trim-children            nonterminals whose children are trimmed
        --trim-children-terminals
                                   nonterminals whose children and terminals are trimmed
        --trim-terminals           trim all terminals (default: false)
        --unproductive-error
                                   make an unproductive nonterminal a grammar load error (default: false)
        --utf8             -U      shorthand: --char-type char --terminal-type char32_t with utf8 recoders, wins over the two options (default: false)
        --variant                  the selected profile of enabled productions
        --variants                 profiles of enabled productions, each entry written as name=guard
```
For more information about decoder and encoder functions see [recoders](recoders.md)

`--output` is the header file. `gen` uses an absolute path as it is and puts a relative path in the output directory.
`--output-dir` is the folder of each other written file. The default is the folder of the grammar file.

A rule with the name of a member of the parser struct `<name>`, for example `tree` or `name`, is reached through `<name>_nonterminals`, for example `treemr_parser_nonterminals::name`.
A rule with the name of a C macro, for example `EOF`, `NULL` or `errno`, or of a GNU keyword such as `typeof` gives a header that does not compile.

`gen` loads the grammar with the terminal type of the generated parser.
With `--terminal-type char32_t` or `--utf8`, this type is `char32_t`.
A parser with `char32_t` terminals reads UTF-8 in both cases, because its options start from `default_parser_options()`.
`--utf8` also names the UTF-8 decoder and encoder in the header. It wins over `--terminal-type` and `--char-type`.
A range above U+007F, for example `'\u00E0'..'\u00FF'`, needs `char32_t` terminals.
With `--terminal-type bool`, the parser reads bits, and `gen` loads the grammar with `char` terminals.
The grammar writes the bit 0 as `'\x00'` and the bit 1 as `'\x01'`. Give a decoder with `--decoder`.

`--terminal-type` and `--char-type` also take the name of an alias, for example `my::letter` for `char`.
`gen` writes the name into the header, so declare the alias before the include of the header.
`gen` does not know the type of an alias, so it loads the grammar with `char` terminals. For a range above U+007F, give `char32_t` itself.

`gen` gives an error for an empty type and for a type when a parse with it does not compile:
- For `--terminal-type`: each fundamental type other than `char`, `char32_t` and `bool`, for example `wchar_t`, `char8_t`, `unsigned char` or `int`.
- For `--char-type`: each fundamental type other than `char`, for example `char32_t`.
- For both options: a `const` or `volatile` fundamental type, `std::byte` and the integer types of `std` with a fixed width, for example `std::uint8_t`.

By default, `gen` loads the grammar with `char` terminals.
Then a range holds bytes, for example `'\x80'..'\xBF'`, and each end is one byte.

With `--builders`, `gen` also writes `NAME_builders.generated.h`, with a function `make_NAME()` for each rule.
See [generated builders](tree_builders.md#generated-builders).

With `--ast`, `gen` also writes `NAME_ast.generated.h`, with a typed read view for each rule.
See [format AST views](format_ast.md).

With `--printer`, `gen` also writes `NAME_printer.generated.h`, with the rule descriptions of the grammar and a printer of its shaped trees.
See [generated printer](tree_printer.md#generated-printer).


Options for `parse` command:
```
tgf <tgf file> parse [ <options> ]
        --auto-disambiguate
                                   enables auto-disambiguation (default: true)
        --build-shaping            apply the trim of the grammar shaping during the tree build (default: false)
        --char-classes             character classes, an entry is a class, class as name or range as name
        --colors           -c      use terminal colors (default: true)
        --conjunct-prefix          rewrite a positive conjunct with a free tail or a free head (default: true)
        --derive-char-classes
                           -d      scan rules that match one character as character classes (default: true)
        --dont-trim-terminals-of
                                   nonterminals whose terminals are kept
        --dynamic                  default values for a @dynamic nonterminal, each entry written as name=value
        --enabled-productions
                           -G      comma-separated enabled productions
        --error-verbosity  -v      parse error verbosity: basic, detailed, root-cause (default: detailed)
        --first-sets               skip predictions with a first-character set that cannot match (default: true)
        --grammar          -g      print the grammar (default: false)
        --help             -h      detailed information about options (default: false)
        --highlight                highlight types, each entry written as type: nonterminal
        --highlight-auto           highlight by name and content heuristics (default: false)
        --highlight-variant
                                   the head rule and the treemr pattern of the variant of a text
        --inline                   tree paths to inline, each written as a > b
        --inline-char-classes
                                   inline character classes (default: false)
        --input            -i      parse input from a file or STDIN if -
        --input-expression -e      parse input from a provided string
        --json             -J      print and read JSON (default: false)
        --lr0-check                with lr0-states, also run the item engine and compare (default: false)
        --lr0-states               recognize with LR(0) states and build the tree from them (default: true)
        --measure          -m      measure parse time and counters, turns every measure flag on (default: false)
        --negation-prefix          test a negation with a free tail once for each start (default: true)
        --nodisambig-list          nonterminals whose ambiguity is kept
        --print-ambiguity  -a      print ambiguous nodes (default: true)
        --print-graphs     -p      print the parsed graph (default: true)
        --print-input      -I      print the input (default: false)
        --print-terminals  -t      print the parsed terminals (default: true)
        --print-tml-facts          print the forest as TML facts (default: false)
        --print-tml-rules          print the forest as TML rules (default: false)
        --regular                  nonterminals that must be regular
        --regular-end-filter
                                   advance past a scanned end only when the next character fits (default: true)
        --regular-except           regular nonterminals that the DFA scan skips
        --regular-longest-end
                                   give only the longest end of a scan that the grammar proves (default: true)
        --regular-scan             scan the regular nonterminals with their DFA (default: true)
        --regular-span-direct
                                   build the tree of a scanned span from its rules with their DFA (default: true)
        --regular-span-direct-check
                                   with regular-span-direct, also parse each span and compare (default: false)
        --start            -s      starting literal (default: start)
        --stop-at-dead             stop a failed parse at the first position where no item is alive, so a stream keeps the rest of its input. For a stream or a decoded input, input length then gives the read position (default: true)
        --tree-path        -P      parse tree path: bintree or forest (default: bintree)
        --trim                     nonterminals to trim from the tree
        --trim-children            nonterminals whose children are trimmed
        --trim-children-terminals
                                   nonterminals whose children and terminals are trimmed
        --trim-terminals           trim all terminals (default: false)
        --unproductive-error
                                   make an unproductive nonterminal a grammar load error (default: false)
        --variant                  the selected profile of enabled productions
        --variants                 profiles of enabled productions, each entry written as name=guard
```

`parse -e` and `repl -e` take their value as typed: the tool does not trim it and does not read quotes or escapes in it.

`parse` exits with `1` when the input does not parse or when no grammar is loaded. Else it exits with `0`. This is the same for `-e`, `-i <file>`, `-i -` (stdin) and `--json`, and for a specialized binary.

## highlight

`highlight` prints the highlight tokens of an input for an editor. It reads the input as `parse` does: `-i <file>`, `-i -` (stdin) or `-e <text>`. It takes every grammar option, also `--highlight` and `--highlight-auto`. It uses the parser of the loaded grammar and compiles no second grammar, so a specialized binary runs it too: `json_grammar highlight -e '[1]'`.

The output has one JSON line for each token, in the order of the input. `start` and `end` are byte offsets, and `end` is not part of the token. `line` counts from 0, and `col` counts the bytes from the start of the line. `type` is a name of the legend: `keyword`, `operator`, `string`, `comment`, `number`, `type`, `variable` or `delimiter`. A token never spans a line end.

```
$ tgf src/format/json/json.tgf highlight -e '{"é":1}'
{"start":0,"end":1,"line":0,"col":0,"type":"type"}
{"start":1,"end":5,"line":0,"col":1,"type":"string"}
{"start":5,"end":6,"line":0,"col":5,"type":"type"}
{"start":6,"end":7,"line":0,"col":6,"type":"number"}
{"start":7,"end":8,"line":0,"col":7,"type":"type"}
```

The option `colors` has the default `false` on this command, so the command prints the JSON lines. With `--colors`, the command prints the input with one terminal color for each type.

An input that does not parse gives the tokens of the parsed part, then the tokens of a fallback that reads the rest by its characters, as the VS Code extension does. The command then exits with `0`, because an editor shows a file while it changes. A grammar that does not load gives the error and exit code `1`.

### The variant of the head of a text

A grammar with `@variants` can take the variant of a text from the head of the text. The directive `@highlight variant` names a head rule and a treemr pattern:

```
@highlight variant: <head rule>, <treemr pattern>.
```

The command parses the text from the head rule first. Then it runs the pattern on the tree of the head. The text of the last capture of the first match is the variant name. The command gives the tokens of the whole text under that variant.

The same value comes from the option `--highlight-variant "<head rule>, <treemr pattern>"`, or from `set_option("highlight-variant", "<head rule>, <treemr pattern>")` of the JS module.

An example grammar. `v1` and `v2` parse the same words, but with another token type:

```
@use char class alpha, alnum, space, any.
@variants v1: g1; v2: g2.
@variant v1.
@highlight keyword: word_a; string: word_b.
@highlight variant: head, directive > (key > "variant") % (value).
start     => _ [ directive _ ] item (_ item)* _.
head      => _ [ directive ] [ rest ].
rest      => any+ & ~('@' any*).
directive => '@' key ' ' value '.'.
key       => "variant" | "other".
value     => alnum+.
item[g1]  => word_a.
item[g2]  => word_b.
word_a    => alpha+.
word_b    => alpha+.
_         => space*.
```

With this grammar, `abc` is a `keyword`. The text `@variant v2.` and then `abc` on the next line gives this last token:

```
{"start":13,"end":16,"line":1,"col":0,"type":"string"}
```

The rules:

- The last valid `@highlight variant` line wins. A bad line gives a warning and keeps the earlier value.
- A head rule that the grammar does not define gives a warning, and the grammar has no head rule. A rule with no production is not defined. This is also true for `--highlight-variant` and `set_option`.
- The head rule parses the whole text, so its last part takes the rest of the text. In the example, `rest` does this.
- The head rule must not use guarded productions. The head parse runs under the variant of the last text, so a guard in the head rule changes the result.
- The default variant is a named variant: the variant of `@variant`, the first profile of `@variants`, `--variant` or `set_option("variant", ...)`. A text with no match of the pattern goes back to the default variant. A head that does not parse also gives the default variant, with no warning.
- An unknown variant name gives the warning `The grammar defines no such variant` and the tokens of the default variant. The command prints the warning to stderr and exits with `0`. The JS module gives the warning through `text_diagnostics()` after each `get_tokens()`. `diagnostics()` keeps the diagnostics of the grammar.
- When a head rule is set, the highlighter selects the variant of the grammar that it uses. With the parser of a host, it changes the variant of the grammar of the host. So a host selects its default variant before it builds the highlighter. A grammar with no head rule keeps the variant that the host selects.

The editor plugins described in `editors/fresh/README.md` and `editors/vim/README.md` (Vim 9 and Neovim) run this command and color the tokens.

Options for `grammar` command:
```
tgf <tgf file> grammar [ <options> ]
        --auto-disambiguate
                                   enables auto-disambiguation (default: true)
        --char-class-report
                           -C      print the derived character class report (default: false)
        --char-classes             character classes, an entry is a class, class as name or range as name
        --colors           -c      use terminal colors (default: true)
        --conjunct-prefix          rewrite a positive conjunct with a free tail or a free head (default: true)
        --derive-char-classes
                                   scan rules that match one character as character classes (default: true)
        --dont-trim-terminals-of
                                   nonterminals whose terminals are kept
        --dynamic                  default values for a @dynamic nonterminal, each entry written as name=value
        --enabled-productions
                           -G      comma-separated enabled productions
        --grammar          -g      print the grammar (default: true)
        --help             -h      detailed information about options (default: false)
        --highlight                highlight types, each entry written as type: nonterminal
        --highlight-auto           highlight by name and content heuristics (default: false)
        --highlight-variant
                                   the head rule and the treemr pattern of the variant of a text
        --inline                   tree paths to inline, each written as a > b
        --inline-char-classes
                                   inline character classes (default: false)
        --json             -J      print and read JSON (default: false)
        --measure          -m      measure parse time and counters, turns every measure flag on (default: false)
        --negation-prefix          test a negation with a free tail once for each start (default: true)
        --nodisambig-list          nonterminals whose ambiguity is kept
        --nullable         -N      report nullable recursive productions (default: false)
        --regular                  nonterminals that must be regular
        --regular-except           regular nonterminals that the DFA scan skips
        --regular-scan             scan the regular nonterminals with their DFA (default: true)
        --start            -s      starting literal (default: start)
        --trim                     nonterminals to trim from the tree
        --trim-children            nonterminals whose children are trimmed
        --trim-children-terminals
                                   nonterminals whose children and terminals are trimmed
        --trim-terminals           trim all terminals (default: false)
        --unproductive-error
                                   make an unproductive nonterminal a grammar load error (default: false)
        --variant                  the selected profile of enabled productions
        --variants                 profiles of enabled productions, each entry written as name=guard
```

Options for `test` command:
```
tgf <tgf file> test [ <options> ]
        --auto-disambiguate
                                   enables auto-disambiguation (default: true)
        --char-classes             character classes, an entry is a class, class as name or range as name
        --conjunct-prefix          rewrite a positive conjunct with a free tail or a free head (default: true)
        --derive-char-classes
                                   scan rules that match one character as character classes (default: true)
        --dont-trim-terminals-of
                                   nonterminals whose terminals are kept
        --dynamic                  default values for a @dynamic nonterminal, each entry written as name=value
        --enabled-productions
                           -G      comma-separated enabled productions
        --help             -h      detailed information about options (default: false)
        --highlight                highlight types, each entry written as type: nonterminal
        --highlight-auto           highlight by name and content heuristics (default: false)
        --highlight-variant
                                   the head rule and the treemr pattern of the variant of a text
        --inline                   tree paths to inline, each written as a > b
        --inline-char-classes
                                   inline character classes (default: false)
        --json             -J      print and read JSON (default: false)
        --negation-prefix          test a negation with a free tail once for each start (default: true)
        --nodisambig-list          nonterminals whose ambiguity is kept
        --regular                  nonterminals that must be regular
        --regular-except           regular nonterminals that the DFA scan skips
        --regular-scan             scan the regular nonterminals with their DFA (default: true)
        --start                    starting literal (default: start)
        --trim                     nonterminals to trim from the tree
        --trim-children            nonterminals whose children are trimmed
        --trim-children-terminals
                                   nonterminals whose children and terminals are trimmed
        --trim-terminals           trim all terminals (default: false)
        --unproductive-error
                                   make an unproductive nonterminal a grammar load error (default: false)
        --variant                  the selected profile of enabled productions
        --variants                 profiles of enabled productions, each entry written as name=guard
```

See [`TGF test files`](tgf.test.md) for the `.tgf.test` file format that this command runs.

## regular

`regular` shows the regular test of the grammar (see [`@regular`](tau_grammar_format.md#regular)). The test covers the rules that the start reaches. `--start` selects the start. A parse from another start gets its own test.

```
tgf <tgf file> regular [ <name> ... ] [ <options> ]
```

The first line gives four counts: the rules that the start reaches, the regular rules, the rules that are not regular and the regular rules that a rule that is not regular uses. With no name, the command then prints four lists:
- `predicted`: these regular rules, with the size of the expression, the DFA states, the count of references and the name.
- `not regular`: each rule that is not regular, with its reason.
- `longest end`: each regular rule whose scan gives only its longest end.
- `all ends`: each other regular rule, with the reason why its scan keeps all ends.

With names, the command prints the expression of each named rule, or its reason when it is not regular, or `not reachable` when the start does not reach it. A regular rule also gets the line `longest end` or the line `all ends` with its reason.

The scan gives only the longest end of a rule when the grammar proves that no parse from the start uses a shorter end. The proof fails when a character that continues the rule can come after a use of the rule, or when a complement can end after the rule.

Two parse options control the ends of a scan. Both are `true` by default.
- `--regular-end-filter` (command `parse`): a rule that waits for the scanned rule continues only when the next character can start the rest of that rule.
- `--regular-longest-end` (commands `parse` and `repl`): the scan of a proven rule gives only its longest end.

Set an option to `false` to compare a parse with the full Earley result.

## Negation cycles

The tool checks the negation cycles of the grammar once for each load. It uses the variant of the command, so `--variant` and `--enabled-productions` decide which productions it checks. See [conjunctions](conjs.md) for the rules of a cycle.

- A cycle over a span of the input is a warning. The warning does not change the exit code. A parse that reaches the cycle fails with an error.
- A cycle on the empty string is an error. The commands `grammar`, `parse`, `test` and `gen` print the error and stop with exit code `1`. The parser gives no answer for any input of such a grammar.

The tool prints the warnings and the errors on stderr, after the output of the command. With `--json`, they are in the `report` member of the response. For `test --json`, load warnings and errors appear in the `report` member of the final `test_summary` line. Reports with only info nodes are not included. A `load` or `reload` in the REPL or in a `tgf serve` session checks the cycles of the new grammar with the same rules.

```
$ tgf cycle.tgf grammar -g false
Negations can form a cycle on one span (name=a, b)
$ echo $?
0
$ tgf empty_cycle.tgf parse -e q
Negations form a cycle on the empty string (name=a)
$ echo $?
1
```

## tgf connect

See [tgf serve and connect](tgf_serve.md). The `--host` and `--port` options
name a plain TCP server for `connect` and accept a loopback host only. A
remote server needs a `tgfs://` or `wss://` address argument.

## REPL commands

When running `tgf` tool without any command or with command `repl` it will run REPL UI.

It provides several commands which can help to inspect, test and debug TGF grammars.

Multiple commands can be provided in a single input line if using `.` as a command separator.

### quit

`quit` or `q` exits the REPL UI.

### help

`help` or `h` displays a help message about available commands.

`help command` or `h command` displays a detailed help message for the command.

### version

`version` or `v` prints actual git commit hash id at the compile time of this tool.

### clear

`clear` or `cls` clears a terminal.

### load

`load "filepath"` or `l "filepath"` loads TGF grammar from a filepath.

Usage:
```
load "csv.tgf"
l "csv.tgf"
```

### reload

`reload` or `r` reloads the TGF file provided as an argument or the last one loaded by `load` command.

### grammar

`grammar` or `g` prints content of the loaded TGF file.

### internal-grammar

`internal-grammar` or `igrammar` or `ig` or `i` prints internal grammar loaded into the parser. It prints all reachable productions from a starting symbol set by grammar, settings or it is `start` by default. If a symbol is provided, this command prints reachable productions from the provided symbol.

Usage:
```
# print internal grammar (reachable rules from starting symbol)
internal-grammar
igrammar
ig
i

# print reachable rules from a symbol
ig expr
i number
```

### unreachable

`unreachable symbol` or `u symbol` prints all productions which are not reachable from the symbol.

Usage:
```
unreachable expr   # show rules unreachable from nonterminal expr
u number           # show rules unreachable from nonterminal number
u                  # show rules unreachable from starting symbol (start by default)
```

### start

`start` prints what is the current starting symbol.

`start symbol` - sets a new starting symbol for parsing and for other commands.

Usage:
```
start       # prints current start symbol
start expr  # sets expr as a starting symbol
```

### parse

`parse source` or `parse "source"` or `p` is a usable short for `parse`.

Runs parser with the "source" as an input.

An input that starts with `"` is a quoted string, so a `#` in the quotes is part
of the input. A `#` after the closing quote starts a comment. A quoted input
needs an escape for each `"` and `\` in it, and no text can follow the closing
quote. An input with no quote at its start ends before a `#`, because the `#`
starts a comment.

Usage:
```
parse 1+1          # runs parser with input string: 1+1
p 3*2              # runs parser with input string: 3*2
p "4*5\n3-2"       # runs parser with input string: 4*5\n3-2
```

### parse file

`parse file "filepath"` or `parse_file "filepath"` or `pf "filepath"` or `f "filepath"` runs parser with the content of the file as an input.

Usage:
```
# runs parser with file input.txt content as an input
parse file "input.txt"
parse_file "input.txt"
pf "input.txt"
f "input.txt"
```

## REPL option commands

### get

`get` prints all options and their values.

`get option` prints option and its value.

Usage:
```
get                  # get all settings
get status           # get option status and its value
get inline           # get option inline and its values
get error-verbosity  # get option error-verbosity and its values
```

### set

`set option value` or `set option = value` sets an option to contain a value.

Usage:
```
set status off
set trim white_space, comment
set inline chars, expr > block > expr
set error-verbosity = detailed
```

A load or a reload gives the other grammar options the directives of the new grammar and the command line values.
The options `unproductive-error`, `describe-rules` and `derive-char-classes` have no grammar directive.
A `set` of one of them holds for each later load and reload.

### add

`add option value` adds a value into a list option.

Usage:
```
add trim white_space.
add inline expr > block > expr.
```

### del

`del option value` deletes a value from a list option.

Usage:
```
del trim white_space
del inline expr > block > expr.
```

### toggle

`toggle option` toggles boolean option value / flips true to false and false to true.

Usage:
```
toggle status
```

### enable

`enable option` enables a boolean option value / sets value to true.

Usage:
```
enable measure
```

### disable

`disable option` disables a boolean option value / sets its value to false.

Usage:
```
disable colors
```

## REPL options

All options can be accessed by `get` and `set` commands.
A flag option can be additionally changed by `enable`, `disable` and `toggle` commands.
A list option can be additionally updated by `add` and `del` commands.

### grammar options

```
  unproductive-error        make an unproductive nonterminal a grammar load error                         flag
  describe-rules            keep a description of each rule of the TGF text in the grammar                flag
  auto-disambiguate         enables auto-disambiguation                                                   flag
  nodisambig-list           nonterminals whose ambiguity is kept                                          list
  trim-terminals            trim all terminals                                                            flag
  inline-char-classes       inline character classes                                                      flag
  derive-char-classes       scan rules that match one character as character classes                      flag
  trim                      nonterminals to trim from the tree                                            list
  trim-children             nonterminals whose children are trimmed                                       list
  trim-children-terminals   nonterminals whose children and terminals are trimmed                         list
  dont-trim-terminals-of    nonterminals whose terminals are kept                                         list
  inline                    tree paths to inline, each written as a > b                                   list
  enabled-productions       comma-separated enabled productions                                           list
  start                     starting literal                                                              text
  char-classes              character classes, an entry is a class, class as name or range as name        list
  regular                   nonterminals that must be regular                                             list
  regular-except            regular nonterminals that the DFA scan skips                                  list
  regular-scan              scan the regular nonterminals with their DFA                                  flag
  negation-prefix           test a negation with a free tail once for each start                          flag
  conjunct-prefix           rewrite a positive conjunct with a free tail or a free head                   flag
  highlight-auto            highlight by name and content heuristics                                      flag
  highlight                 highlight types, each entry written as type: nonterminal                      list
  highlight-variant         the head rule and the treemr pattern of the variant of a text                 list
  dynamic                   default values for a @dynamic nonterminal, each entry written as name=value   list
  variants                  profiles of enabled productions, each entry written as name=guard             list
  variant                   the selected profile of enabled productions                                   text
  api                       the public API of the rules, each entry written as name, or as name: shape key=value ...   list
```

### parse options

```
  first-sets                skip predictions with a first-character set that cannot match                 flag
  regular-end-filter        advance past a scanned end only when the next character fits                  flag
  regular-longest-end       give only the longest end of a scan that the grammar proves                   flag
  lr0-states                recognize with LR(0) states and build the tree from them                      flag
  lr0-check                 with lr0-states, also run the item engine and compare                         flag
  regular-span-direct       build the tree of a scanned span from its rules with their DFA                flag
  regular-span-direct-check with regular-span-direct, also parse each span and compare                    flag
  recognize-only            give only whether the input parses, with no tree and no error                 flag
  find-error                look for the error of a rejected input                                        flag
  stop-at-dead              stop a failed parse at the first position where no item is alive, so a stream keeps the rest of its input. For a stream or a decoded input, input length then gives the read position   flag
  build-shaping             apply the trim of the grammar shaping during the tree build                   flag
  gc                        enable garbage collection                                                     flag
  gc-lag                    garbage collection lag                                                        number
  max-length                maximum input length (0 = unlimited)                                          number
  measure                   measure parse time and counters, turns every measure flag on                  flag
  measure-each-pos          measure parse time at each position                                           flag
  measure-forest            measure forest building time                                                  flag
  measure-preprocess        measure forest preprocess time                                                flag
  measure-scopes            record timed scopes in the report                                             flag
  measure-counters          record parse counters and memory in the report                                flag
  debug                     print debug diagnostics                                                       flag
  error-verbosity           parse error verbosity: basic, detailed, root-cause                            text
  tree-path                 parse tree path: bintree or forest                                            text
```

With `measure-counters` on, the report also gives the scopes `conjunction attempts by head`, `conjunction failures by head` and `lr0 fallback items by head`.
Each scope names the 20 heads with the largest counts, and the count of each head.
One attempt by head is one solver call for one group of the head, also when the call gives no result yet.
The total `conjunction attempts` counts one for each start position, so the sum by head can be larger than the total.
A failure at a negation has no attempt, so the failures of a head can be larger than its attempts.

With `gc` on, a parser with a dynamic grow hook reports a syntax error from the chart that the garbage collection left.
In a grammar with a negated conjunct, the error can name the end of a negated conjunct and not the place where the positive conjunct failed.
The root-cause text can also lose the chain of a failed conjunct.

### repl options

```
  print-terminals           print the parsed terminals                                                    flag
  status                    print status after each command                                               flag
  print-ambiguity           print ambiguous nodes                                                         flag
  print-graphs              print the parsed graph                                                        flag
  print-tml-rules           print the forest as TML rules                                                 flag
  print-tml-facts           print the forest as TML facts                                                 flag
  print-input               print the input                                                               flag
```

### ui options

```
  colors                    use terminal colors                                                           flag
```
