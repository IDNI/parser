[back to index](../README.md#classes-and-structs-usable-for-building-command-line-interfaces)

# repl

```
#include "utility/repl.h"
#include "utility/repl_ftxui.h"
namespace idni;
```

`repl<evaluator_t>` is the terminal front. `repl_ftxui<evaluator_t>` is the FTXUI front. Both fronts have the same API. They must also have the same key bindings, the same history behavior and file format, the same multiline continuation and the same fallback to a pipe. In pipe mode, an LF, a CR or a CR LF ends a statement line. The end of the input also ends the last line, so a last line with no line end runs. When the input ends inside an incomplete statement, `run()` gives the error `input_ends_in_statement` and no value. The error holds no text of the statement. In a pipe, the terminal front also ends the input at Ctrl-C (byte 3) and Ctrl-D (byte 4). It then runs no text that stands before the byte with no line end, and gives the same error for it. `ask_secret()` of both fronts reads one line with the line rules of `read_secret()`. [secrets.md](secrets.md) gives these rules.


## The evaluator

`evaluator_t` is a class with these members:

- `idni::diagnostics::result<int> eval(const std::string&)`. It runs the own evaluation logic of the program. A status code is always a value: 0 for normal operation, 1 when the REPL must exit, 2 when the input is incomplete. A result with no value means that the command failed. A result with an error report also failed, also when it has a value. A pipe front stops at the error report and returns it. When a result with no value has no error, the report gets the error `statement_failed`. An interactive front prints the report.
- Optional: `void print_report(const diagnostics::report&) const`. It prints the report of a failed command. Without it, the report goes to stderr.
- A member `repl_front* front = nullptr`, or a pointer back to the front: `repl<evaluator_t>* r = 0` for `repl`, `repl_ftxui<evaluator_t>* r_ftx` for `repl_ftxui`. When the member is private, declare the front a friend, for example `friend struct repl<evaluator_t>;`.
- Optional, for `repl_ftxui`: `repl_key_action on_repl_key(const std::string& key)`. The front calls it for each key before the normal editing. The key is `"enter"`, `"ctrl-c"`, `"escape"` or the character. With it, a program can ask a question with one key.


## The FTXUI front

The prompt gets shorter when the prompt and the widest input line do not fit into the terminal width together. The folders of a path in quotes go first, then the start of its file name, and `...` stands in their place. Then the start of the prompt goes. The last word of the prompt stays, but it takes at most half of the terminal width. An input that is still too wide scrolls with the cursor. The continuation prompt follows the same limit. Enter leaves each row of the input above the output, with the same short prompt. A key that comes after a resize and before the next frame waits for that frame, so Enter prints the rows at the new size. The output of an evaluation that ends in that time waits for the frame too. A byte of a prompt that is no valid UTF-8 shows as U+FFFD. The questions of `ask_secret()` and `ask_yes_no()` have their own dialog, so their text does not get shorter in this way. The terminal front keeps the full prompt and continues a long line on the next row.

An interactive evaluation runs on a worker thread, so the FTXUI loop can show the progress and the live output. The keys typed during an evaluation go to the input line after it, in their order. A secret dialog drops them, and it also drops each key that came before its end and that is no part of the secret. In pipe mode, the evaluation runs on the thread of the caller.

A signal that ends a dialog, for example SIGTERM, also ends the loop of the REPL. When the loop ends during an evaluation, the command gets a stop request, and each later question gives `answer_cancelled`. The REPL ends when the command ends.

On POSIX, a SIGHUP ends the loop in the same way. After the loop gives the terminal back in its mode from before the start, the front restores the old action of SIGHUP and raises the signal again. The default action then ends the process by SIGHUP. A handler of the program gets the signal at that time. An ignored SIGHUP stays ignored.

The end of the loop waits for the running command. A second SIGHUP in that time ends the wait. The front writes the end of the screen (style reset, line wrap on, cursor on, the cursor shape that the terminal reported), gives the terminal its old mode, restores the old action and raises the signal at once. Two SIGHUPs give the handler of the program one signal. Nobody at a closed terminal can send a second SIGHUP. So when the terminal is gone and the command does not end within two seconds, the front restores the old action and raises the signal during the wait. The patch cmake/ftxui-signal-exit.patch keeps the reported shape where a signal handler can read it. With an FTXUI package that has no such patch, the front writes the default shape of the terminal.
