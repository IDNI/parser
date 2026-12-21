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
	} exp_prod_t;
```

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

`INFO_BASIC` level prints just the first line (without lines containing what was expected)
