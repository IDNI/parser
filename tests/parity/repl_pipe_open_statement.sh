#!/bin/sh
# Checks the end of a piped input in both fronts, FTXUI and plain. An open
# statement gives one error and exit code 1. A last line with no line end
# runs. A cross build gives its emulator (wine) before the fixture.

if [ $# -lt 1 ]; then
	echo "Usage: repl_pipe_open_statement.sh [<emulator>] <repl_ftxui_async_fixture>" >&2
	exit 2
fi
STATUS=0
message="The input ends inside an incomplete statement"
work="$(mktemp -d)" || exit 2
trap 'rm -rf "$work"' EXIT
# macOS has no timeout, there the limit of ctest ends a hang
bound="$(command -v timeout > /dev/null && echo "timeout 10")"

fail() {
	echo "FAIL ($name): $1" >&2
	STATUS=1
}

# check <name> <input> <exit code> <count of errors> <evaluated lines>
# <count of prompts> <command>...
check() {
	name="$1" input="$2" want_code="$3" want_errors="$4" want_ran="$5"
	want_prompts="$6"
	shift 6
	printf "$input" | $bound "$@" > "$work/out" 2> "$work/err.raw"
	code=$?
	tr -d '\r' < "$work/err.raw" > "$work/err"
	tr -d '\r' < "$work/out" > "$work/text"
	ran="$(grep '^evaluated: ' "$work/text" | tr '\n' ' ')"
	errors="$(cat "$work/text" "$work/err" | grep -cF "$message")"
	prompts="$(grep -oF -e 'test> ' -e '...> ' "$work/text" | wc -l)"
	[ "$code" -eq "$want_code" ] || fail "exit code $code, not $want_code"
	[ "$errors" -eq "$want_errors" ] || fail "$errors errors, not $want_errors"
	[ "$ran" = "$want_ran" ] || fail "ran '$ran', not '$want_ran'"
	[ "$prompts" -eq "$want_prompts" ] \
		|| fail "$prompts prompts, not $want_prompts"
	if [ "$want_errors" -ne 0 ]; then
		if grep -vxF "$message" "$work/err" | grep -qE 'incomplete|abc'; then
			fail "the error holds text of the statement"
		fi
		# the error starts in its own row on a terminal
		[ -z "$(tail -c 1 "$work/out")" ] || fail "no line feed at the end"
	fi
	cat "$work/text" "$work/err" >&2
}

both() {
	check "ftxui, $@"
	check "plain, $@" --plain
}

both "open statement" 'a\nincomplete\n' 1 1 "evaluated: a " 3 "$@"
both "open statement, no line end" 'a\nincomplete' 1 1 "evaluated: a " 3 "$@"
both "open second line" 'incomplete\nstill incomplete\n' 1 1 "" 3 "$@"
both "complete over two lines" 'incomplete\nmore\n' 0 0 \
	"evaluated: incomplete " 3 "$@"
both "complete, no line end" 'incomplete\nmore' 0 0 \
	"evaluated: incomplete " 3 "$@"
both "last line, no line end" 'a\nb' 0 0 "evaluated: a evaluated: b " 3 "$@"
both "quit, no line end" 'a\nquit' 0 0 "evaluated: a " 2 "$@"
both "no input" '' 0 0 "" 1 "$@"

# the plain front ends the input at byte 3 and at byte 4
check "plain, byte 3 in a started statement" 'incomplete\n\003more\n' 1 1 \
	"" 2 "$@" --plain
check "plain, byte 4 in a started statement" 'incomplete\n\004more\n' 1 1 \
	"" 2 "$@" --plain
check "plain, byte 3 in an open first line" 'abc\003\n' 1 1 "" 1 "$@" --plain
check "plain, byte 3 with nothing started" 'a\n\003b\n' 0 0 \
	"evaluated: a " 2 "$@" --plain
# Home moves the cursor, so the line feed of eval() is not the last byte
check "plain, cursor in an open statement" 'incomplete\033[H\n' 1 1 \
	"" 3 "$@" --plain

[ "$STATUS" -eq 0 ] && echo "PASS: repl_pipe_open_statement"
exit "$STATUS"
