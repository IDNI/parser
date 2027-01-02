# tgf JSON API

`tgf <grammar> repl --json` turns the TGF REPL into a request and
response API on stdin and stdout. One JSON object goes on each line.
`tgf <grammar> parse --json`, `grammar --json` and `gen --json` run one
command and print one response. `tgf connect --json` runs the same request
loop in a session of `tgf serve`. `tgf test --json` and `tgf serve --json`
write JSON lines of their own.

Each message ends with one `\n`, on every platform. A request line may
end with `\r\n`, and CR counts as whitespace wherever the JSON reader
takes whitespace. A request line is limited to 16 MiB; a longer line is
answered with an error response, its tail is dropped up to the next
newline, and the loop goes on.

The client never parses text that a human reads. Every response is one
line, compact JSON, with no ANSI color codes. Every response carries
`state`, the current grammar file, start symbol and character class
nonterminals:
`{"grammar":"g.tgf","start":"start","char_classes":[7,9]}`. An `eval`
response carries it once, on the top object. `char_classes` lists the
nonterminal ids that the local printer colors as character classes; a
client colors a name in the list with the character class color and the
rest with the nonterminal color. The list is empty with no grammar. The
exception is an answer the server builds itself: a server error such as
an unknown session or a line over the limit, and the answer to
`end-session`. Those carry no `state`.

Two JSON Schema files describe this API:
`src/format/tgf_api.json/tgf_api.schema.json` covers every request and
response, and `src/format/json/report.schema.json` covers the report
tree. The parse tree uses `src/format/ast.json/ast.schema.json`.

## Request forms

Two forms reach the same command handlers.

The `eval` form takes REPL text:

    {"id":1,"cmd":"eval","src":"set trim a, b . get trim"}

The `src` text is TGF source, so a path in a `parse file` or `load`
command takes TGF string escapes: one `\` is written `\\`. The
structured form takes the path as a plain JSON string and needs no
escape.

A structured form names the command and its fields:

    {"id":2,"cmd":"set","option":"trim","value":["a","b"]}
    {"id":3,"cmd":"parse","input":"1+2"}
    {"id":4,"cmd":"load","name":"g.tgf","source":"start => 'a'."}
    {"id":5,"cmd":"hello"}

`load` takes either `file`, the path of a grammar file, or `name` and
`source`, where `name` is a label and `source` is the grammar text.
The grammar text is TGF with JSON string escapes. A range of code points
is `'a'..'z'`. An escape in the TGF text needs its `\` doubled:

    {"id":6,"cmd":"load","name":"r.tgf","source":"start => '\\u00E0'..'\\u00FF'."}

A reversed range such as `'z'..'a'` gives a response with the status
`error` and the report.

A `load` with `source` can also take `sources`: an object from the
logical name of each used file to its text. A logical name is the path of
the used file from the folder of the main text, as an `@use "PATH"` of the
main text or of another used file gives it:

    {"id":7,"cmd":"load","name":"g.tgf","source":"@use \"lib/d.tgf\".\nstart => d.","sources":{"lib/d.tgf":"d => '0'..'9'."}}

The server reads no file for such a load. A used file with no member in
`sources` gives the error `Imported source is missing` with its name.
A member that is not a string is `Invalid field type`. A name that is
empty, that starts with `/` or `\`, that starts with a drive such as
`C:`, or that holds a NUL byte is `A source name must be relative, not
empty and with no NUL byte`. The request size limit, `--max-line` of
`tgf serve`, counts the whole line, so it counts `sources` too.
A reload of such a grammar loads the kept texts again.

`hello` asks for a fresh `hello` object.

`id` is optional and is echoed in the response. A structured request
becomes canonical REPL text and runs through the same path as `eval`,
except `load` with `source` and `hello`, which the front end answers
directly. `parse`, `parse_file` and `load` with `file` also make no REPL
text: the evaluator gets the `input` or the `file` as it is. So a `#`, a
quote, a backslash or a line end in it stays data, and `#` does not start
a comment.

Structured fields:

| cmd | fields |
|---|---|
| `parse` | `input` (string) |
| `parse_file` | `file` (string) |
| `load` | `file` (string), or `name` and `source` (strings) |
| `start`, `igrammar`, `unreachable` | `symbol` (string, optional) |
| `help` | `command` (string, optional) |
| `get` | `option` (string, optional) |
| `set` | `option`, and `value` (bool, number, string or string array) or `text` (string) |
| `toggle`, `enable`, `disable` | `option` |
| `add`, `del` | `option`, and `value` (string array) or `text` (string) |
| `grammar`, `reload`, `version`, `license`, `quit`, `clear`, `hello` | none |

The name of a command is the name of its nonterminal in
`src/tgf/tgf_repl.tgf` without `_cmd`, for example `parse_file` for
`parse_file_cmd`. A `help` argument is a command name too. The REPL
accepts each command name as a word, and also its other words, for
example `parse file` and `pf`. A request with another name is an unknown
command.

`set`, `add` and `del` take the value as JSON in `value`, or as the
REPL writes it in `text`, for example `"a > b"` for `inline`. A request
has one of the two fields. An empty array for `set` clears a list option.
Every option name is checked against the session options, every symbol
against `[A-Za-z_][A-Za-z0-9_]*`, and every `help` argument against the
command names. The repository checks the value of the option.

## Response shape

In the examples, `...` marks a part that the example cuts: a value, or more members or items.

At start the server writes one `hello` line:

    {"hello":{"protocol":1,"version":"...","grammar":"g.tgf",
      "fixed_grammar":false,"start":"start","options":{...},
      "report":{...}},
     "state":{"grammar":"g.tgf","start":"start","char_classes":[7]}}

`options` holds the values of the session options: the options of the
owners `grammar`, `load`, `parse`, `repl` and `ui`. An option of the tool, for
example `port` or `json`, is not in it, and a request that names one is
an error. The `@` directives of the grammar file are grammar options, so
`options` holds them too, see below. `report` holds the diagnostic
report of the grammar load. When the evaluator has a session id (set by
`--session <id>`), `hello` also carries `session`, the id a client uses
to attach again. The request `{"cmd":"hello"}` answers with a fresh
`hello` object in the same shape, with the request `id`, `cmd` and
`status` echoed:

    {"id":5,"cmd":"hello","status":"ok","hello":{...},
     "state":{"grammar":"g.tgf","start":"start","char_classes":[7]}}

An `eval` response carries one entry per statement:

    {"id":1,"status":"ok","results":[
      {"cmd":"set","status":"ok","result":{...},"report":{...}},
      {"cmd":"get","status":"ok","result":{...},"report":{...}}],
     "state":{"grammar":"g.tgf","start":"start","char_classes":[7]},
     "report":{...}}

A structured request carries one result:

    {"id":2,"cmd":"set","status":"ok","result":{...},
     "state":{"grammar":"g.tgf","start":"start","char_classes":[7]},
     "report":{...}}

An error before a command runs (invalid JSON, missing `cmd`, a missing or
wrongly typed field, an unknown command, a failed check) has no `result`:

    {"id":null,"status":"error",
     "state":{"grammar":"g.tgf","start":"start","char_classes":[7]},
     "report":{...}}

`status` is one of `ok`, `error`, `incomplete` and `quit`. `incomplete`
means the request text ends inside a command; the client sends the full
text again. `quit` means the loop stops after the response.

The top `status` of an `eval` response is `quit` when a statement has
`quit`, and the loop stops. Else it is `error` when a statement has
`error`. Else it is `ok`. A request text that ends inside a command
gives the top `status` `incomplete` and no entries.

## The report

A report is a nested tree. Each node carries its `children`, not a
parent index; `children` is absent when a node has none.

    {"nodes":[{"tag":32771,"message":"Time.","key":"parse","value":120,
      "attrs":[{"key":"name","value":"tok"}],"children":[...]}]}

A text attribute holds a JSON string, and a number attribute holds a JSON
number. A double that is an infinity or a NaN is `null`. `message` is the code name and is present in API output. An info
message with the value 0 has no `value`, and a missing `value` is 0.

## Command data

| Command | `result` data |
|---|---|
| `parse`, `parse_file` | `{"input"?,"ambiguous"?,"terminals"?,"tml_rules"?,"tml_facts"?,"tree"?}` |
| `grammar` | `{"file":"...","source":"..."}` |
| `igrammar` | `{"start":"...","productions":["..."],"production_ids":[{...}]}` |
| `start` | `{"start":"..." or null,"changed":true}` |
| `unreachable` | `{"symbol":"...","productions":["..."],"production_ids":[{...}]}` |
| `load`, `reload` | `{"grammar":"...","loaded":true}` |
| `help` | `{"command":"...","text":"..."}` |
| `version` | `{"version":"..."}` |
| `license` | `{"license":"..."}` |
| `quit` | `{}` with status `quit` |
| `clear` | `{}` |
| `get` | `{"options":{"name":value,...}}` or `{"option":"name","value":v}` |
| `set`, `toggle`, `enable`, `disable`, `add`, `del` | same as `get` for that option |

An option value is a bool for a flag, a number for a numeric option, a
string for a text option, and an array of strings for a list option. An
entry of `inline` is a tree path, written `a > b`. `error-verbosity` is
`basic`, `detailed` or `root-cause`, and `tree-path` is `bintree` or
`forest`. Option names are the names of the command line.
`derive-char-classes` is a flag: true scans one-character rules as
character classes. `start` is the start symbol; `set start foo`
does the same as the `start foo` command. The default of `start` is
`start`.

`input` is present when `print-input` is on. `terminals` is present
when `print-terminals` is on. `tml_rules` and `tml_facts` carry text when
their option is on. `tree` is present when `print-graphs` is on.

`source` of `grammar` is the exact content of the grammar file, byte for
byte, on every platform.

`ambiguous` is present when `print-ambiguity` is on:

    {"ambiguous":{"trees":2,"nodes":[
      {"symbol":"A","id":5,"range":[0,1],
       "alternatives":[{"children":[<ast node>,...]},
                       {"children":[<ast node>,...]}]}]}}

`trees` is the number of parse trees, the count the text prints as
`# n trees:`. It is an exact integer. A count of 2^64 - 1 or more shows
as 18446744073709551615, the largest `size_t` value. `symbol`, `id` and
`range` name the ambiguous nonterminal.
Each alternative holds its child AST nodes, in the text's order.
The nodes, the alternatives and the children of each `__AMB__` node in
a child AST node follow the order of `pnode::content_less`. So each
process gives the same JSON for the same grammar and text.

### `production_ids`

Every `productions` array is paired with a `production_ids` array, one
entry per string, in the same order. The strings stay as they are; the
ids carry what the text shows as `sym(5)` and `G0`:

    {"index":0,"head":2,"body":[[3]],"guard":null,
     "conjunctive":false,"prefix_test":false,"suffix_test":false}

- `index`: the production index, the `G0` of the text.
- `head`: the nonterminal id of the head.
- `body`: one array for each conjunct. Each array holds one entry per
  literal: the nonterminal id, or `null` for a terminal.
- `guard`: the guard name, or `null`. The text shows it as
  `# guarded: name`.
- `conjunctive`: true when the production has more than one conjunct.
  The text shows it as `# conjunctive`.
- `prefix_test`: true when a conjunct of the production is a prefix
  test, or when the load split a conjunct of the production into a
  prefix test. The text shows it as `# prefix test`.
- `suffix_test`: true when a conjunct of the production is a suffix
  test, a positive conjunct with a free head. The text shows it as
  `# suffix test`.

The arrays appear on `igrammar`, `unreachable`,
`grammar --json` and the `internal_grammar` of
`parse --json --grammar`.

### Directives

Each `@` directive of the grammar file writes a grammar option, so
`options` holds what the file says. A later `set` changes the value.

    {"start":"start","char-classes":["digit","alpha as letter"],
     "enabled-productions":["comma","crlf","no_header"],
     "trim":["DQUOTE","SEP"],"inline":["TEXTDATA","a > b"],
     "inline-char-classes":true,"nodisambig-list":["expr","term"],
     "highlight":["string: escaped"],"highlight-auto":false,
     "dynamic":["name=","tok=a","tok=b"],
     "variants":["rfc4180=comma","rfc4180=crlf","rfc4180=no_header"],
     "variant":"rfc4180"}

- `char-classes`: an entry `class` or `class as name` for each class of
  `@use char classes`. A range class has the entry `U+0061..U+007A as name`.
- `start`: the symbol of `@start`, else `start`.
- `enabled-productions`: the guard names that are on. `@enable` adds a
  name and `@disable` removes it.
- `highlight`: an entry `type: pattern` for each pattern of `@highlight`.
- `highlight-auto`: true for `@highlight auto`.
- `highlight-variant`: the head rule and the treemr pattern of
  `@highlight variant: rule, pattern.`, or no entry. A list option. The
  section "The variant of the head of a text" of `tgf_tool.md` gives
  the rules.
- `dynamic`: an entry `name=value` for each value of `@dynamic`. A name
  with no value has the entry `name=`.
- `variants`: an entry `name=guard` for each guard of a
  `@variants name: g1, g2.` profile. A list option.
- `variant`: the name of `@variant name.`, else the first profile of
  the file, or empty. A text option. A
  write of `variant` sets `enabled-productions` to the guards of the
  profile. A write of `enabled-productions` keeps `variant` when that
  profile has the same guards. Else it sets `variant` to the first
  profile in name order with the same guards, or to empty.
- `api`: an entry for each `@api` directive, `name` or
  `name: shape key=value ...`. A list option. The section `@api` of
  `tau_grammar_format.md` gives the shapes and their options.

## The tree

The `tree` value is one AST JSON node, the bare root node.

    {"symbol":"expr","id":5,"range":[0,3],"children":[
      {"symbol":"digit","id":7,"range":[0,1],"children":[
        {"symbol":"","range":[0,1],"text":"1"}]}]}

A node field:

- `symbol`: the nonterminal name. The only required field. A terminal
  leaf has `""`; a TGF name is never empty.
- `id`: the nonterminal number, an integer. Present only on a
  nonterminal node; a terminal leaf has none. The text tree shows it as
  `symbol(5)`.
- `range`: `[start, end]` offsets. For a UTF-8 grammar the unit is one
  code point, not a byte.
- `children`: absent when the node has none.
- `text`: only on a terminal leaf. It holds the terminal characters. A
  nonterminal leaf has no `text`.
- `data` and `data_type`: occur together; `data` indexes the `pools` of a
  tau document. tau uses `pools`; tgf uses `text`.

A null node is skipped. The schema is
`src/format/ast.json/ast.schema.json`.

## One-shot CLI forms

- `repl --json` runs the request loop.
- `repl --json --session <id>` sets the session id that the `hello`
  line reports.
- `repl --json --init-stdin` reads one init line before the `hello`
  line. The line is `{"init":{"grammar":{"name":...,"source":...,
  "sources":{...}}|null, "start":...,"options":{...}}}`. `sources` is
  optional and holds the texts of the used files, as in `load`. The loop applies the options of the
  owner `load` first, then the grammar from `name` and `source`, then
  the start symbol and the other option values. Then it writes its
  first `hello` with them. A bad init line puts its
  errors in the `report` of that `hello`, and the child goes on with
  what it could apply. `grammar` is `null` with no grammar and absent
  for a built-in grammar, which the child keeps. This form exists for
  the Windows child of `tgf serve`; a POSIX session child is forked and
  needs no init line.
- `repl --json --evaluate "<src>"` prints one `eval` response and exits.
  No `hello` line.
- `parse --json`, `grammar --json` and `gen --json` print one response
  `{"cmd":...,"status":...,"result":...,"state":{...},"report":...}` and
  exit. No `hello` line and no `id`.
- `parse --json --grammar` adds the internal grammar under
  `internal_grammar`, in the shape of the `igrammar` command.
- `parse --json --measure` writes no text and adds the bintree totals
  under `bintree_totals` as numbers. The node store gives these fields:
  - `entries`: the nodes in the store.
  - `buckets`: the buckets of the index of the store.
  - `load_factor`: the entries for each bucket of the index.
  - `chunks`: the chunks of the arena of the store.
  - `capacity`: the entry slots in all chunks.
  - `free`: the slots on the free list.

  Before the first node, `chunks`, `capacity` and `free` are `0`.
  The totals also have `top_hash_groups`
  (`[{"size":n,"triples":n}]`). The largest hash group gives only its
  counts and no sample node, because a node of the store can belong to
  a grammar that is freed. A 64-bit hash, such as `largest_group_hash`,
  is a string, because a JSON number cannot hold it exactly.
- `grammar --json` data is
  `{"start":"...","productions":["..."],"production_ids":[{...}],
  "nullable":[{"symbol":...,"id":...,"index":...,"production":...}]}`.
  Without `--nullable` the `nullable` key is absent.
- `gen --json` data is `{"files":["..."]}`, the paths it wrote.

The exit code is `1` when the status is `error`, else `0`.

## Test, connect and serve

- `test --json <file>...` writes one line per test item,
  `{"test_case":{"file":...,"matcher":...,"input":...,"passed":true,
  "message":"OK"}}`, and one summary line at the end,
  `{"test_summary":{"files":1,"passed":12,"failed":0,"ok":true}}`.
  `message` is the text that the runner prints without `--json`: `OK`,
  `OK (negated)` or the `FAIL` reason. `ok` is false when a test fails
  or when a test file cannot be read or parsed. Errors of the tool report
  go under `report` in the summary. The exit code does not change.
- `connect --json` reads requests on stdin and writes the answers of the
  session on stdout, in the shapes of this document. The first line is
  the `hello` line of the session. With a grammar file, the answer of
  its `load` follows. A `load` or `parse_file` request with `file` reads
  the file on the client and sends its text. A line that is no JSON goes
  to the session unchanged. The client refuses a line that it cannot send,
  for example a line with a line end or a NUL byte inside, and writes a
  local error line,
  `{"id":...,"status":"error","state":{...},"report":{...}}`. The `id` is
  the id of the request, or `null` when the client cannot read it. The
  loop then reads the next line. `connect` uses the shared client
  evaluator, see [repl_client_evaluator_base](repl_client_evaluator.md).
- `serve --json` writes `{"listening":{"kind":"tcp","port":<port>}}`
  first, with `"secure":true` under `--tls`, then one line per server
  event: `{"t":...,"dir":"event","event":...,"session":...}`, with
  `exit` on `child-exit` and `count` on `dropped-buffer-lines`. The
  events `tls-handshake-failed` and `tls-handshake-timeout` have `kind`
  and no `session`.
- `serve --json --debug-sessions` also writes each session log line:
  `{"t":...,"dir":"in"|"out"|"stderr","line":...,"session":...}`.

The schema defines these lines as `test_case_line`, `test_summary_line`,
`listening_line`, `event_line` and `debug_line`.

## No grammar

`tgf`, `tgf repl` and `tgf repl --json` start with an empty grammar
when no file is given. `hello.grammar`, `state.grammar`, `hello.start`
and `state.start` are `null` and `state.char_classes` is an empty list.
The other hello fields stay. Once a start
symbol is set, `hello.start`, `state.start`, the `start` option and the
`start` command give it, also with no grammar.

Commands that need productions report the error
`no grammar loaded, use load`: `parse`, `parse_file`,
`igrammar`, `unreachable`, `grammar` and `reload`. `load`
installs a grammar. `get`, `set`, `toggle`, `enable`, `disable`, `add`,
`del`, `help`, `version`, `license`, `quit` and `clear` work as
usual. `set start foo` stores the start symbol, and the later `load`
uses it.

The one-shot `tgf parse`, `tgf grammar` and `tgf gen` with no grammar
report the same error and exit 1. With `--json` they print one error
response.

## Server sessions

`tgf serve` runs each session with the evaluator option `no_server_paths`,
because a client must not name a path that the server reads. The session
protocol, the server answers, the limits and the session logs are in
`docs/tgf_serve.md`.

## Example

    $ tgf tests/fixtures/tiny.tgf repl --json
    {"hello":{"protocol":1,...},"state":{"grammar":"tests/fixtures/tiny.tgf","start":"start","char_classes":[7]}}
    {"id":1,"cmd":"set","option":"trim","value":["a","b"]}
    {"id":1,"cmd":"set","status":"ok","result":{"option":"trim","value":["a","b"]},"state":{...},"report":{"nodes":[]}}
    {"id":2,"cmd":"parse","input":"123"}
    {"id":2,"cmd":"parse","status":"ok","result":{"ambiguous":{"trees":1,"nodes":[]},"terminals":"123","tree":{"symbol":"start",...}},"state":{...},"report":{"nodes":[]}}
    {"id":3,"cmd":"quit"}
    {"id":3,"cmd":"quit","status":"quit","result":{},"state":{...},"report":{"nodes":[]}}
