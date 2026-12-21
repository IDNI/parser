[back to index](../README.md#classes-and-structs)

# parser

## constructor

```
parser(grammar<C, T>& g, const options& o = {});
```

Instantiates a new parser with a given grammar `g` and options `o`.

```
parser parser_with_default_options(g); // g is a grammar created before

parser<>::options o;
o.binarize = true;
parser<> parser_with_binarization(g, o);
```

## methods

### parser<C, T>::result parse(..., parse_options po);

Depending on your input source there are several parse methods available:

```
parser<C, T>::result parse(const C* data, size_t size, parse_options po);
```
```
parser<C, T>::result parse(std::basic_istream<C>& is, parse_options po);
```
```
parser<C, T>::result parse(const std::string& filename, parse_options po);
```
```
parser<C, T>::result parse(int filedescriptor, parse_options po); // WIN32 only
```

`parse` accepts an input `data` pointer with its `size`, an input stream `is`, a `filename` or a windows `filedescriptor`.

Another argument is `parser::parse_options` and it's optional.
- `size` length of the data
- `max_length` to specify a maximum length of the parsed input or 0 if not limiting (defaults to 0)
- `eof`, ie end of file character (defaults to `std::char_traits<C>::eof()`). The input ends at its last character. A character value here also ends it at that character
- `recognize_only` gives only `found` (defaults to false). The parse builds no tree and no forest, and it does not look for the error. The result has no tree, no error and no syntax error in its report. The named option is `recognize-only`. Use it when a caller needs only the answer, or use `matches` below
- `find_error` looks for the error of a rejected input (defaults to true). With `false`, a rejected input gives `found == false`, an empty error and no syntax error in its report, as `recognize_only` gives them. An accepted input gives the same tree or forest as with `true`. The named option is `find-error`. Use it when a caller reads the trees of an accept but no error of a reject
- `quote_input` quotes the input at a syntax error (defaults to true). With `false`, the error names only the place, for example `Syntax Error at 1:14 (14)`, or `Syntax Error: Unexpected end of file at 2:1 (9)`. The error then holds no byte of the input: `ctxt` holds one zero, each terminal of `unexp` is zero, `unexp_display` and `expv` are empty, and `quoted` is false. The text and the attributes in the report of the parse name only the place. A debug parse (`debug`) prints only the start symbol. It prints no input, no grammar and no item lines, because the grammar keeps the characters of its classes and the dynamic values of earlier parses. A presplit TGF load (`from_string_presplit`, `from_file_presplit`) gives the option to each parse of its statements and its used files. The option does not change the tree of an accept, an error of the grammar build, or a message of a hook or of the caller. It is a guard for a mistake, for example a password that a user types into the wrong field. It makes no parse of a secret safe: the input buffers, the parse tree and the chart still hold the bytes. Never give a secret to the parser (see [secrets](secrets.md))

`parse` method call returns `parse<C, T>::result`

```
parser p(g); // g is a grammar created before

// parse data from a data pointer
auto r1 = p.parse("1+2/1", 5);

// parse up to 5 characters from a file (by provided file descriptor)
auto r2 = p.parse("input.txt");

// parse up to 10 characters from an input stream
// terminating if an end of line reached
auto r3 = p.parse(is, { .max_length = 10, .eof = '\n' });
```

### static tref shape(tref t, const shaping_options& opts, const symbol_type& amb = {}, diagnostics::report* rep = nullptr);

Applies the shape steps of a parse result to the tree `t`: the trim, the inline of nodes, the inline of tree paths and the trim of terminals.
It needs no parse result, so it also shapes a built tree, for example a tree of the [generated builders](tree_builders.md#generated-builders).
The children of a node with the literal `amb` stay. A non null `rep` gets one measure scope for each step.


### bool found();

`found` method returns true if the last `parse` method call matched a starting literal production rule. This means that the parsed input was parsed fully and successfully and there exists at least one tree with a root being the starting literal. If this method returns false use `parser<C, T>::get_error()` to obtain more information.

```
auto f = p.parse("3/3"); // p is a parser created before
if (p.found()) std::out << "input parsed successfuly\n";
else std::cerr << "parse error\n";
```

### parser<C, T>::error get_error();

Returns `parser<C, T>::error` object containing information about a parsing error if any happened, ie. `found()` call returned `false`.

```
auto f = p.parse("3/"); // p is a parser created before
if (!p.found()) std::cerr << "parse error: " << p.get_error().to_str() << '\n';
```

### bool matches(const C* data, size_t size, parse_options po);

`matches` is true when the whole input parses from `po.start`. It gives the same answer as `parse(...).found`, but it builds no tree and gives no error. A parse with `recognize-only` skips the span parses of the tree build. A span parse checks a span that the DFA of its regular rule accepted, so it fails only on an internal error of the parser.

- When the start rule has a DFA match (see `regular_match` below) and `po.regular_scan` is true, `matches` runs only the DFA of the start rule. It decodes the input with the codec of the parser, as a parse does.
- Else `matches` runs a parse with `recognize_only`.

```
parser<char, char32_t>::parse_options po;
po.start = g.nt("iri").n(); // g is the grammar of p
bool ok = p.matches(text.data(), text.size(), po);
```

### regular_match_result regular_match(input& in, size_t nt, size_t start, regular_stop stop, const lit<C, T>& from);

`regular_match` walks the DFA of the regular rule `nt` over the terminals of `in`, from the terminal position `start`. It runs no parse. `from` is the start of the regular test, as in `grammar::regular(from)`. Use the start of the parse, or `g.nt(nt)` for a rule alone.

`stop` selects the end of the walk:

- `regular_stop::whole_input` gives a match only when it ends at the end of the input.
- `regular_stop::first_end` gives the shortest match. Use it for a lookahead.

The result has two fields:

- `scanned` is false when the rule has no DFA match. Then the caller must parse. A rule has no DFA match when the grammar option `regular-scan` is off, when the parser grows the grammar (`dynamic_grow_nts`), when the rule is a class or is in `regular-except`, when the rule is not regular, or when the rule uses a complement that the DFA scan gives to Earley.
- `end` is the terminal position where the match ends, or none when no match exists.

```
parser<char>::input in(text.data(), text.size());
auto m = p.regular_match(in, id, 0, parser<char>::regular_stop::first_end,
	g.nt(id));
if (m.scanned && m.end) std::cout << "id ends at " << *m.end << '\n';
```
