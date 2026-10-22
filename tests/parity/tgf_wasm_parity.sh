#!/bin/sh
# Compare the native tgf output with the tgf.js WASM output for a grammar
# file and a set of REPL commands. Returns 0 if the outputs match, else
# non-zero. tgf.js must be built first (./dev preset release-wasm).

# Usage: tgf_wasm_parity.sh <tgf_binary> <grammar_file> <node> [<node arg>...]
#   -- [<cmd>...]

set -e

TGF_BIN="$1"
GRAMMAR="$2"
shift 2
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

# "$@" becomes the node command, tgf_wasm_parity.js, the grammar and the
# commands. CMDS keeps the commands, one a line, for the native run.
CMDS=""
n=$#
sep=""
for a in "$@"; do
	if [ -z "$sep" ] && [ "$a" = "--" ]; then
		sep=1
		set -- "$@" "$SCRIPT_DIR/tgf_wasm_parity.js" "$GRAMMAR"
	else
		set -- "$@" "$a"
		if [ -n "$sep" ]; then
			CMDS="$CMDS$a
"
		fi
	fi
done
shift "$n"
if [ -z "$sep" ]; then
	echo "Usage: tgf_wasm_parity.sh <tgf_binary> <grammar_file> <node> [<node arg>...] -- [<cmd>...]" >&2
	exit 2
fi
if [ -z "$CMDS" ]; then
	CMDS="grammar
p x = 0 || y = 1
p x = 2
quit
"
	set -- "$@" "grammar" "p x = 0 || y = 1" "p x = 2" "quit"
fi

TMPDIR="${TMPDIR:-/tmp}"
NATIVE_OUT="$TMPDIR/tgf_wasm_parity_native.$$.txt"
WASM_OUT="$TMPDIR/tgf_wasm_parity_wasm.$$.txt"
cleanup() { rm -f "$NATIVE_OUT" "$WASM_OUT"; }
trap cleanup EXIT

# --- Native tgf (pipe mode) ------------------------------------------------
printf '%s' "$CMDS" | "$TGF_BIN" "$GRAMMAR" repl -X 2>&1 | sed 's/\x1b\[[0-9;]*m//g' > "$NATIVE_OUT" || true

# --- WASM tgf.js ------------------------------------------------------------
"$@" > "$WASM_OUT" 2>/dev/null || {
	echo "WASM parity test: tgf.js failed" >&2
	cat "$WASM_OUT" >&2
	exit 1
}

# --- Compare ----------------------------------------------------------------
normalize() {
	sed 's/\x1b\[[0-9;]*m//g' "$1" \
		| sed '/^\[.*\] tgf>.*$/d' \
		| sed '/^=== .* ===$/d' \
		| sed '/^Unproductive nonterminal/d' \
		| sed '/^Syntax Error:/d' \
		| sed '/^\.\.\.expecting/d' \
		| sed 's/[0-9.]* \(µs\|ms\)//g' \
		| sed 's/[[:space:]]*$//' \
		| grep -v '^$' || true
}

NATIVE_NORM="$TMPDIR/tgf_wasm_parity_native_norm.$$.txt"
WASM_NORM="$TMPDIR/tgf_wasm_parity_wasm_norm.$$.txt"
normalize "$NATIVE_OUT" > "$NATIVE_NORM"
normalize "$WASM_OUT" > "$WASM_NORM"

if diff -q "$NATIVE_NORM" "$WASM_NORM" >/dev/null 2>&1; then
	echo "PASS: tgf_wasm_parity ($GRAMMAR)"
	exit 0
else
	echo "FAIL: tgf_wasm_parity ($GRAMMAR) - outputs differ" >&2
	echo "--- native ($NATIVE_OUT) -----------------------------------" >&2
	cat "$NATIVE_OUT" >&2
	echo "--- wasm ($WASM_OUT) ---------------------------------------" >&2
	cat "$WASM_OUT" >&2
	echo "--- diff ---------------------------------------------------" >&2
	diff "$NATIVE_NORM" "$WASM_NORM" >&2 || true
	exit 1
fi
