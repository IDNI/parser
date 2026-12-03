#!/bin/sh
# Checks that a pipe front, FTXUI and plain, stops at the first error
# report, prints that error once and exits with 1. A cross build gives
# its emulator (wine) before the fixture. Exit 0 when both fronts stop.

if [ $# -lt 1 ]; then
	echo "Usage: repl_pipe_stop_on_error.sh [<emulator>] <repl_ftxui_async_fixture>" >&2
	exit 2
fi
STATUS=0
message="the statement fail failed"

check() {
	front="$1"
	shift
	out="$(printf 'a\nfail\nb\nquit\n' | "$@" 2>&1 | tr -d '\r')"
	code="$(printf 'a\nfail\nb\nquit\n' | "$@" > /dev/null 2>&1; echo $?)"
	for line in "evaluated: a" "failed: fail"; do
		if ! printf '%s\n' "$out" | grep -qF "$line"; then
			echo "FAIL ($front): no line '$line'" >&2
			STATUS=1
		fi
	done
	if [ "$(printf '%s\n' "$out" | grep -cF "$message")" -ne 1 ]; then
		echo "FAIL ($front): not one error '$message'" >&2
		STATUS=1
	fi
	if printf '%s\n' "$out" | grep -qF "evaluated: b"; then
		echo "FAIL ($front): a statement after the failed one ran" >&2
		STATUS=1
	fi
	if [ "$code" -ne 1 ]; then
		echo "FAIL ($front): exit code $code, not 1" >&2
		STATUS=1
	fi
	printf '%s\n' "$out" >&2
}

check ftxui "$@"
check plain "$@" --plain

if [ "$STATUS" -eq 0 ]; then
	echo "PASS: repl_pipe_stop_on_error"
fi
exit "$STATUS"
