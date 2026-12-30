#!/bin/sh
# Checks that tgf repl, with both fronts, gives one error and exit code 1
# for a piped input that ends inside an open statement. A cross build gives
# its emulator (wine) before tgf.

if [ $# -lt 2 ]; then
	echo "Usage: tgf_repl_pipe_open_statement.sh <grammar> [<emulator>] <tgf>" >&2
	exit 2
fi
grammar="$1"
shift
STATUS=0
message="The input ends inside an incomplete statement"
home="$(mktemp -d)" || exit 2
trap 'rm -rf "$home"' EXIT
# macOS has no timeout, there the limit of ctest ends a hang
bound="$(command -v timeout > /dev/null && echo "timeout 10")"

for option in "" --legacy-repl; do
	front="${option:-ftxui}"
	out="$(cd "$home" && printf 'version\np "a\n' | HOME="$home" $bound \
		"$@" "$grammar" repl -c false $option 2>&1)"
	code=$?
	if [ "$code" -ne 1 ]; then
		echo "FAIL ($front): exit code $code, not 1" >&2
		STATUS=1
	fi
	if [ "$(printf '%s\n' "$out" | grep -cF "$message")" -ne 1 ]; then
		echo "FAIL ($front): not one error '$message'" >&2
		STATUS=1
	fi
	if ! printf '%s\n' "$out" | grep -qF "TGF version"; then
		echo "FAIL ($front): the statement before did not run" >&2
		STATUS=1
	fi
	printf '%s\n' "$out" >&2
done

[ "$STATUS" -eq 0 ] && echo "PASS: tgf_repl_pipe_open_statement"
exit "$STATUS"
