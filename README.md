# The Tau Parsing Library

[Install the TGF extension for VS Code or Cursor](editors/vscode/README.md).

The Tau parsing library is a fast parsing tool for industrial use, and its team maintains it continuously. This C++ library parses any Context Free Grammar (CFG) and all Boolean grammars. It also generates a parser for such a grammar.
Give the Tau Parsing Library a grammar and an input string. It gives you a representation of all possible parse trees. It needs no more information, no configuration and no callbacks. Other CFG parsers usually need these from you.


**Generate a parser in 3 easy steps**:

First, define the grammar using the Tau Grammar Format (TGF), which is very similar to EBNF.

	@use char classes space, digit.  # introduce space and digit native productions

	start => _ expr _.

	expr  =>  ( '(' _ expr _ ')'  ):group
		| ( expr _ '-' _ expr ):sub
		| ( expr _ '+' _ expr ):add
		| ( expr _ '/' _ expr ):div
		| ( expr _ '*' _ expr ):mul
		| ( '+' _ expr        ):pos
		| ( '-' _ expr        ):neg
		| ( digit+            ):number.

	_     => space*.                 # optional white space of any length


Second, translate your TGF file into a parser header file with the TGF command line utility. This needs only one command.

	tgf basic_arithmetic.tgf gen


Finally, include the parser header file in your C++ program and initialize your parser object. The parser object then parses any valid input string of your grammar. It returns a parse forest or a syntax error.

	#include "basic_arithmetic_parser.generated.h"

	int main() {

		std::string input = "-12*5"; // input expression

		// run parser and get a parse result
		basic_arithmetic_parser::result r = basic_arithmetic_parser::instance()
						.parse(input.c_str(), input.size());

		// check if any successfully parsed tree was found
		if (!r.found) {
			std::cerr << r.parse_error << std::endl;
			return 1;
		}

		// get the parse tree from the result and print it to stdout
		r.get_tree()->to_print(std::cout);

		return 0;
	}


Above program prints:

	start(3)[0, 5]
		_(4)[0, 0]
		expr(5)[0, 5]
			mul(12)[0, 5]
				expr(5)[0, 3]
					neg(18)[0, 3]
						'-'[0, 1]
						_(4)[1, 1]
						expr(5)[1, 3]
							number(20)[1, 3]
								digit(2)[1, 2]
									'1'[1, 2]
								digit(2)[2, 3]
									'2'[2, 3]
				_(4)[3, 3]
				'*'[3, 4]
				_(4)[4, 4]
				expr(5)[4, 5]
					number(20)[4, 5]
						digit(2)[4, 5]
							'5'[4, 5]
		_(4)[5, 5]



## Features

- Boolean grammars.
- [C++ API](docs/programatic_grammar.md).
- [TGF](docs/tgf.md) - Tau Grammar Format for describing grammars in an EBNF-like format.
- Earley based parser with garbage collection. It produces a parse forest that holds all the parsed trees in a compressed form.

- Forest traversal API with callbacks. It extracts trees and graphs to handle transformations and ambiguity.
- `tgf` tool to test the grammar of a TGF file. It also generates the C++ code of a parser for a TGF file.
- [Syntax highlighting](docs/syntax_highlighting.md) of a text with the tokens that the `@highlight` directives of its grammar give. The [`highlight` command](docs/tgf_tool.md#highlight) of the `tgf` tool prints these tokens.
- [treemr](docs/treemr.md) - a tree matcher: a pattern language to match and replace nodes of a parse tree.
- Editor extensions that highlight the grammar: [VS Code](editors/vscode/README.md), [Vim and Neovim](editors/vim/README.md) and [Fresh](editors/fresh/README.md).
- Predefined or custom classes of characters defined by a function (`<cctype>`-like functions).
- Optional [recoding](docs/recoders.md) of an input string into another type. Use it for lexing, for a new encoding or for access to binary data.
- [own UTF-8 support](docs/utf8.md).
- [IRI grammar](docs/iri.md) - a generated parser of IRIs (RFC 3987) and URIs (RFC 3986).



## How to use

To build the library, the `tgf` tool requires CMake and a compiler supporting C++23 with GNU extensions (`-std=gnu++23`).
Then, for Windows with Mingw-w64, use the script `w64-debug.sh` or `w64-release.sh`. For Linux, the scripts `debug.sh` and `release.sh` compile all source files. After a successful compile, the artifacts are in the folders `build-Debug` and `build-Release`.

For a Linux arm64 build use `./dev preset release-arm64`, a cross build from x86 with clang and qemu. The native presets (`release`, `debug`, `devel`) build for arm64 on an arm host. The deb and rpm packages name the arch of the target, so a native arm64 build packages `arm64`/`aarch64`.


### TGF tool

This library comes with the CLI executable `tgf`. It shows, tests and debugs grammars in TGF. It also generates C++ code from a TGF grammar, for use in a C++ project.

The page [`TGF tool`](docs/tgf_tool.md) gives more information about this CLI.

The `test` command runs a `.tgf.test` file. Page [`TGF test files`](docs/tgf.test.md) describes this file format.

TGF is an EBNF-based format to describe grammars. The page [`Tau Grammar Format`](docs/tau_grammar_format.md) describes this format.

## Tutorials

### CSV parser

Quickly learn how to use this library in a beginner tutorial for a CSV parser.

Part 1 shows a very simple parser with all that is required.
Each following part expands the previous one.
Read comments since they are always related to a new or a changed code.

- [part 1](examples/csv_parser1/main.cpp) - minimal parser for positive integers
- [part 2](examples/csv_parser2/main.cpp) - using predefined character classes
- [part 3](examples/csv_parser3/main.cpp) - refactoring parser into its components
- [part 4](examples/csv_parser4/main.cpp) - also parse negative integers
- [part 5](examples/csv_parser5/main.cpp) - parse strings and nulls
- [part 6](examples/csv_parser6/main.cpp) - parsing comma separated values
- [part 7](examples/csv_parser7/main.cpp) - parsing new line separated rows
- [part 8](examples/csv_parser8/main.cpp) - replacing the programmatically created grammar with a grammar in TGF
- [part 9](examples/csv_parser9/main.cpp) - using EBNF syntax in TGF
- [part 10](examples/csv_parser10/main.cpp), [csv.tgf](examples/csv_parser10/csv.tgf)
- using tgf tool to generate a parser from a TGF file

### JSON parser

[An example](examples/json_parser/main.cpp) of a complete JSON parser. It reads a JSON element from a file and traverses the resulting tree. Then it writes a string of the original JSON data.

## API

### Basic terminology

The following terminology is standard:

**Literal** is either a terminal or a non-terminal.

A **terminal** literal is a fixed single character (from the chosen alphabet).

A **non-terminal** literal represents a syntactic category or a placeholder. A sequence of terminals and/or non-terminals can replace it. Non-terminal literals define the structure of the language.

A **production rule** consists of two parts: a left-hand side (LHS) and a right-hand side (RHS). The left-hand side contains a single non-terminal symbol, and the right-hand side contains a sequence of terminals and non-terminals. The production rule tells that the non-terminal on the left-hand side can become the sequence of symbols on the right-hand side.

**Grammar** is a formal system that defines a set of strings (a language). It consists of terminals, non-terminals, production rules and a starting symbol (which is a non-terminal).

**Conjunctive Grammar** is a grammar that allows conjunctions of literal sequences in production rules. The conjunction acts as a logical "AND" operation. The whole rule matches only when all the conjuncted literal sequences match.

**Boolean Grammar** is a conjunctive grammar that also allows the negation of literal sequences. Negation acts as a logical "NOT" operation. When the negated literal sequence matches, the whole rule fails.

**DNF** or **Disjunctive Normal form** is a specific form to write logical formulas, Boolean expressions or, in our case, production rules. In DNF, a logical formula is a disjunction (OR) of one or more conjunctions (AND) of literals.

**EBNF** or **Extended Backus–Naur form** is a family of metasyntax notations. Each of them can express a context-free grammar.

**TGF** or **Tau Grammar Format** is an EBNF based format to describe grammars which are usable by this library. TGF understands EBNF-like syntax (+, *, [] and {}) so it is easier to define repetition or optionality.

### Namespace

The library uses an `idni` namespace for its declarations.

For simplicity, all examples in library documentation expect declaration `using namespace idni;`.

### Templates

Most structures of this library are templates. They support arbitrary alphabets (terminals) and make the concept of "string" general. Their usual declaration is:

`template <typename C = char, typename T = C> ...` where
- `C` is the input type of the input data (usually characters).
- `T` is the type of terminals.

The fully supported and tested types are `char` and `char32_t` (including Unicode). But you can give the parser encoder and decoder functions. They convert input elements of any type into terminals of any other type.

If `T` differs from `C`, give decoder and encoder functions in `parser::options`. `parser` uses these decoders to convert input data into terminals and back. See [recoders](docs/recoders.md) for more information.

<a name="overview-of-types"></a>

### Classes and structs

Click on a type name in this list to see the detailed documentation of its API:
- [`nonterminals`](docs/nonterminals.md) - id map of non-terminals to their names
- [`lit`](docs/lit.md), [`lits`](docs/lits.md), [`conjs`](docs/conjs.md), [`disjs`](docs/disjs.md), [`prod`](docs/prod.md) and [`prods`](docs/prods.md) - basic building blocks to create a grammar programmatically. `prods` represents a grammar. Its production rules are disjunctions of conjunctions of sequences of literals.
- [`char_class_fn`, `char_class_fns`](docs/char_class_fns.md) - Character class function is an alternative way to create a production rule. It is a function returning true if a terminal character is a member of a character class. It can be custom, or one of the predefined cctype-like functions (isalnum, isdigit...). `char_class_fns` is a container for such functions.
- [`shaping_options`](docs/shaping_options.md) - options for shaping a parsed tree
- [`grammar::options`](docs/grammar_options.md) - options for grammar
- [`grammar`](docs/grammar.md) - represents a grammar created from production rules `prods` and character class functions `char_class_fns`.
- [`parser::options`](docs/parser_options.md) - plain struct of options changing behavior of the parser
- [`options_repository`](docs/options.md) - one catalog of declared options. The command line, the environment, a REPL or an api read and write them by name
- [options quick start](docs/options_quickstart.md) - the steps to declare, bind, parse and print options. A table helps to switch from `cli`
- [threads](docs/threads.md) - a parser object for each thread, `tree-lock` and the gc pause rule. These are for JSON reads on more than one thread
- [`parser`](docs/parser.md) - uses a `grammar` for parsing an input and produces a `result`
- [`parser::result`](docs/parser_result.md) - result of parsing containing the parsed forest
- [`parser::error`](docs/parser_error.md) - detailed information about a parse error
- [`parser::input`](docs/parser_input.md) - wrapper for an input data pointer, an input stream or a file. It gives an API to access it from a parser or a decoder
- [`parser::pnode`](docs/parser_pnode.md) - the forest node of the parser
- [`forest`](docs/forest.md) - a parse result that holds all the parsed trees. It traverses the trees, and it extracts trees or graphs.
- [`forest::graph`](docs/forest_graph.md) - a graph extracted from a forest
- [`forest::tree`](docs/forest_tree.md) - a tree extracted from a graph
- [`syntax_highlighting`](docs/syntax_highlighting.md) - the highlight tokens of a text, with the token types of the `@highlight` directives of its grammar
- [`treemr`](docs/treemr.md) - tree matcher: a pattern language to match, search and replace nodes of a parse tree
- [`tree_builder`](docs/tree_builders.md) - builds an interned tree from the bottom up, with node values
- [format AST views](docs/format_ast.md) - typed read views of a shaped tree, generated with `tgf gen --ast`
- [`tree_printer`](docs/tree_printer.md) - writes a shaped tree as a text of its grammar
- [`tgf`](docs/tgf.md) - Tau Grammar Format parser - reads a grammar in TGF format from a string or a file. An alternative way to describe a grammar instead of creating it programmatically.
- [`measure`](docs/measure.md) - simple struct for measuring time
- [`idni::fs`](docs/filesystem.md) - portable file layer, with `temp_file` for an RAII temporary file and `memory_map` for a memory-mapped file
- [line server](docs/line_server.md) - the rules of the raw lines of `line_server_options`
- [line address](docs/line_address.md) - the address forms that a line client reads
- [Secrets](docs/secrets.md) - `secret_bytes` and the limits of the secret protection
- [Random bytes](docs/secrets.md#random-bytes) - `os_random_bytes`, `random_source` and `random_secret`
- [Hex output](docs/secrets.md#hex-output) - `append_hex` for a string or a secret
- [`request_budget`](docs/request_budget.md) - the requests that one client can send now, with a capacity and a refill each second
- [line net](docs/line_net.md) - the local socket and the named pipe of `tauparser_net`, the check of the server user and the pipe name rule

### Classes and structs usable for building command line interfaces

- [repl](docs/repl.md) - gives a terminal REPL UI. It supports only Linux now
- [`repl_client_evaluator_base`](docs/repl_client_evaluator.md) - the evaluator of a REPL client that runs its statements on a REPL server
- term_colors - gives terminal color escape codes

### Functions

The functions of this library cover several areas

- [predefined character class functions](docs/charclasses.md) - cctype-like predefined character class functions
- [recoders](docs/recoders.md) - decoder and encoder for UTF-8 in `char` <-> Unicode in `char32_t`
- [UTF-8](docs/utf8.md) - UTF-8 and Unicode support
- [escapes](docs/escapes.md) - decode and encode the escapes of a quoted text with the profile of a format
- [`utf8_offsets`](docs/utf8_offsets.md) - the byte offset of each code point position in a UTF-8 text
- [decimal](docs/decimal.md) - read decimal integer text with the limits of the caller
- [wait](docs/wait.md) - wait for at least a time, in a native program and in the browser
- [devhelpers](docs/devhelpers.md) - helper forest transformations to various formats (TML facts, TML rules, DOT) useful when developing a parser
