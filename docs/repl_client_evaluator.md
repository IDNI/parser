[back to index](../README.md#classes-and-structs-usable-for-building-command-line-interfaces)

# repl_client_evaluator_base

```
#include "utility/repl_client_evaluator_base.h"
namespace idni;
```

`repl_client_evaluator_base` is the evaluator of a REPL client. The client parses each REPL line, sends each statement to a REPL server as one JSON line, and renders the answer. It also runs a JSON loop that sends each input line to the server and writes each answer as one line. `tgf connect` uses this template.

The template uses the line transport and `line_client_open()`, so a program links `tauparser_net`:

```
target_link_libraries(my_client PRIVATE tauparser_net)
```

```
template <typename P, size_t S, typename O = repl_base_options,
	typename E = repl_evaluator_base<P, S, O>>
struct repl_client_evaluator_base : E {
	enum class opening { accept, replay, reject };

	template <typename... Args>
	explicit repl_client_evaluator_base(std::ostream& out, Args&&... args);

	bool open(const connect_options& client, std::string_view command = "new");
	int run_json(std::istream& in, std::ostream& out);
	...
};
```

| Parameter | Meaning |
|---|---|
| `P` | the REPL parser of the client |
| `S` | the nonterminal of one statement |
| `O` | the options, derived from `repl_base_options` |
| `E` | the evaluator base, `repl_evaluator_base<P, S, O>` or a type derived from it |

The constructor stores `out` for the rendered answers. It gives all other arguments to the constructor of `E`.

## A minimal client

A client overrides `render_result()` and `prompt_text()` of `repl_front_link`. This example shows a member of the server state in the prompt.

```
using my_client_base = repl_client_evaluator_base<my_repl_parser,
	my_repl_parser::statement>;

struct my_client : my_client_base {
	using my_client_base::my_client_base;
protected:
	diagnostics::result<void> render_result(const cmd_result& result,
		std::ostream& out) override
	{
		out << result.cmd << ' ' << format::json::tree::get(
			result.data->get()).to_str() << '\n';
		return {};
	}
	std::string prompt_text() const override {
		const std::string* node = format::json::string_member(
			server_state(), "node");
		return (node ? *node : std::string("-")) + "> ";
	}
};

my_client client(std::cout, repl_base_options{}, repl_history_policy{});
if (!client.open(client_options)) client.flush_report();
```

`client_options` is a `connect_options` with the target of the server.

`open()` connects to `client.target` and sends the first line, with `command` as `cmd`. The first answer must hold a `hello` object. `open()` keeps the `state` object of the answer. A later answer with a `state` object replaces it. `server_state()` gives the last state, and `prompt_text()` reads it. When `open()` fails, the error is in the report of `take_report()`.

The test file `tests/doctest_repl_client_evaluator_base.cpp` holds this example. It checks the rendered eval result and the prompt after a state change.

## The default eval request

The default `request_of()` sends the source text of each statement as one eval request:

```
{"id":1,"cmd":"eval","src":"version"}
```

The id is an integer. It starts at 1 after each `open()` and goes up by 1 for each eval request. After the largest `int64_t` it starts at 1 again. The answer is an eval answer with a `results` array. Each entry of the array becomes one `cmd_result`.

## A custom evaluator base

`E` can be a type between `repl_evaluator_base` and the client, for example the base that holds the commands and the prompt of a program. The `static_assert` of the template makes sure that `E` derives from `repl_evaluator_base<P, S, O>`. `tgf connect` uses `tgf_repl_evaluator_base` as `E`.

## Hooks

Each hook is a protected virtual function. Each hook has a default, except `render_result()`. A client also overrides `prompt_text()` of `repl_front_link`, because it has no default.

| Hook | Default | Use |
|---|---|---|
| `open_transport(client, command, first)` | calls `line_client_open()` | open another transport, for example a fake transport in a test |
| `accept_opening(response, rep)` | accepts a `hello` object; else adds the `report` of the answer and rejects | check the opening lines |
| `open_failed(rep)` | does nothing | add the diagnostics of the program to a failed open |
| `request_of(statement)` | the eval request of the statement source | build a structured request; set `eval` to false for an answer without `results` |
| `prepare_request(line, id)` | does nothing | change each request line before it goes to the server |
| `before_results(results)` | does nothing | change or remove results before they render |
| `render_result(result, out)` | none | write one result |
| `after_result(result, last)` | does nothing | write a line after each result |

`accept_opening()` gets `nullptr` for an opening line that is no JSON. It gives one of three values:

- `opening::accept` keeps the line as the hello line and ends the open.
- `opening::reject` closes the link and ends the open with an error.
- `opening::replay` reads the next line and calls `accept_opening()` again.

A hook that returns `opening::replay` must stop the loop itself. The template has no limit for the number of replay lines. The loop also stops when a read fails.

A failed result of `render_result()` makes the status of the result `error`. The template prints the report of each result before `after_result()`, except the report of the last result. The last result goes back to `eval()`, and `eval()` prints its report before `end_answer()`. With `stop_on_error`, the first failed result is the last result.

Protected helpers for a hook or for a local branch of `run_statement()`:

| Helper | Use |
|---|---|
| `exchange(line, answer)` | send one line and read one answer |
| `request(line, eval)` | send one line through `prepare_request()` and decode the answer |
| `eval_request(text)` | send one eval request for `text` |
| `next_request_id()` | the next request id |
| `server_state()` | the last state of the server |
| `transport()` | the open transport, or `nullptr` |
| `keep_state(response)` | keep the `state` object of an answer |

## The id of a request

`prepare_request()` gets each line before it goes to the server: each request of a REPL statement and each line of the JSON loop. The hook can change the line. The hook gives back the id of the request in `id`, so a local error line carries that id. The id is `null` when the hook gives no id. The default hook changes no line and gives no id.

The template keeps each request line and the source text of a parsed REPL line in a `repl_client_line`, a `std::string`. It sends each line with `send_line()`.

## The refusal of a line

The client refuses a line on its side, and the link stays open:

- `prepare_request()` gives an error.
- `send_line()` finds a CR, an LF or a NUL in the line. It sends nothing.
- In the JSON loop, an input line is longer than `repl_json_max_line`. One CR right before the newline does not count.

For a REPL statement, a refusal gives a result with the status `error`. Without `stop_on_error`, the next statement runs. The JSON loop writes one error line and reads the next input line:

```
{"id":null,"status":"error","state":{...},"report":{...}}
```

`run_json()` first writes the hello line, one time for each `open()`. The JSON loop removes one CR right before the newline of an input line. A lone CR stays in the line. It skips a line that holds only spaces, tabs and CRs. An answer that is no JSON object gives an error line with the id from `prepare_request()`, and the link stays open.

## The close

These events close the link:

- `open()` fails, or `open()` starts again.
- A send finds that the connection is gone.
- A read of an answer fails: a closed connection, a timeout, a line that is too long, or a stop of
  `line_limits::stop`. A stop gives the error `code::stopped`.
- An answer has the status `quit`.
- In the REPL, one result of an answer has the status `quit`.
- The destructor runs.

The close also clears the source text of the parsed REPL line. After a lost link, a REPL statement gives `quit`, and no later statement runs. `run_json()` gives 1 when the link is lost. It gives 0 at the end of the input or after a `quit` answer.
