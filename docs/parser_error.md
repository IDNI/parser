[back to index](../README.md#classes-and-structs)

# parser::error

`prser<C, T>::error` is a structure returned by parser's method `parser<C, T>::get_error()`.

Call this if your input wasn't parsed successfully and you want to know more details about the error.

## attributes

### int_t loc

`loc` is a location of the error

### size_t line

`line` of the error, from 1. A line starts after each `\n`, so the `\r` of a `\r\n` end stays on the line
before.

### size_t col

`col` is a column of the error, from 1. It counts the terminals from the start of the line.

### std::vector<T> ctxt

Closest matching context, from the start of the line of the error. It shows a NUL as `\0` and a byte 0xFF as
`\xff`.

### T unexp

Terminal which was scanned in a place where it was not expected.

### std::vector<exp_prod_t> expv

List of expected tokens and respective productions. Is a vector of `exp_prod_t` structs.

```
	typedef struct _exp_prod {
		std::string exp;
		std::string prod_nt;
		std::string prod_body;
		// back track information to higher derivations
		std::vector<_exp_prod> bktrk;
		// an earlier line has the same item from another origin
		// (same_item), and also the same items in bktrk (same_chain)
		bool same_item = false, same_chain = false;
	} exp_prod_t;
```

`expv` holds one line for each item of the error position, also for each origin of the same item. The flags
are set only in the lines of `expv`, not in `bktrk`. `to_str` reads them as the part "example" says.

### bool quoted

`quoted` is false when the parse ran with the parse option `quote_input` false (see [parser](parser.md)). Then `ctxt` holds one zero, each terminal of `unexp` is zero and `expv` is empty. `to_str` gives only the place for each `info_lvl`, for example `Syntax Error at 1:3 (3)`.

## methods

### std::string to_str(info_lvl lvl);

This method produces a string containing human readable information about the error.

There are three `info_lvl`'s of details you can obtain:
```
	enum info_lvl {
		INFO_BASIC,
		INFO_DETAILED,
		INFO_ROOT_CAUSE
	};
```
Default is `INFO_DETAILED`.


## example

See [basic arithmetic calculator](../examples/basic_arithmetic/main.cpp) example.

With `INFO_DETAILED` we get the following error for entering `"1-"` as an input

```
Syntax Error: Unexpected end of file at 1:3 (3): 1-\xff
...expecting space due to (ws => • space ws [2,2])
...expecting '(' due to (expr => • '(' ws expr ws ')' [2,2])
...expecting '+' due to (pos => • '+' ws expr [2,2])
...expecting '-' due to (neg => • '-' ws expr [2,2])
...expecting digit due to (integer => • digit integer1 [2,2])
```

For input `"5@2"` we get
```
Syntax Error: Unexpected '@' at 1:2 (2): 5@
...expecting space due to (ws => • space ws [1,1])
...expecting '*' due to (mul => expr ws • '*' ws expr [0,1])
...expecting '/' due to (div => expr ws • '/' ws expr [0,1])
...expecting '+' due to (add => expr ws • '+' ws expr [0,1])
...expecting '-' due to (sub => expr ws • '-' ws expr [0,1])
...expecting digit due to (integer1 => • digit integer1 [1,1])
```

The lines come in the order of their items: the position, the production and
the origin. So each parse mode gives the same text.

An item can wait at the same dot from many origins. An ambiguous rule such as
`e => e '|' e` does this, but a prefix that two rules share is enough. Each
level merges only the lines that differ in their origins and in nothing else
that the level shows. The line of the first origin stands for the others.
- `INFO_DETAILED` shows no chain, so it shows one line for each item. For
  example, `e => e '|' e` gives one line `e => e • '|' e [0,n]` and no line
  for the origins after 0.
- `INFO_ROOT_CAUSE` shows the chain of each line (`bktrk`). It shows one line
  for each item and each chain of items. So two origins of an item whose
  chains go through other rules give two lines.
- `INFO_BASIC` shows no line of `expv`.

`INFO_BASIC` level prints just the first line (without lines containing what was expected)
