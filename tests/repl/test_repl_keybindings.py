#!/usr/bin/env python3
"""Test key bindings in the TGF REPL (legacy and FTXUI modes).

Verification reads the rendered terminal screen via pyte (reusing
ReplTester from test_repl_ftxui), so it stays correct under FTXUI's
differential redraw - where killed text is erased in place and the
surviving text is never re-emitted on the byte stream.

Usage:
  ./test_repl_keybindings.py <tgf_binary> <grammar_file>
"""

import os
import sys
import time
import argparse
import tempfile

from test_repl_ftxui import ReplTester
from test_repl_ftxui_drain import long_grammar_path_in

# tau.tgf is large; allow a generous initial load before the prompt appears.
LOAD_TIMEOUT = 180


class KeyTester:
    """Drives one REPL session and reads its buffer via the pyte screen."""

    def __init__(self, tgf_bin, grammar_file, ftxui, cols=120, cwd=None):
        """With @p cwd, the prompt shows the full path of the grammar."""
        self.ftxui = ftxui
        options = {"timeout": LOAD_TIMEOUT, "legacy": not ftxui,
                   "cols": cols}
        if cwd is None:
            self.t = ReplTester.in_temp_dir(tgf_bin, grammar_file, **options)
        else:
            self.t = ReplTester(os.path.abspath(tgf_bin), grammar_file,
                                cwd=cwd, **options)

    def ready(self):
        return self.t.wait_ready(timeout=LOAD_TIMEOUT)

    def clear(self):
        """Empty the input buffer without evaluating it."""
        self.t.send_ctrl("e")          # cursor to end
        self.t.send_text("\x7f" * 40)  # backspace the whole line
        self.t._stabilize(0.25)

    def buffer(self):
        """Current input line as shown on screen (prompt + typed text)."""
        self.t._stabilize(0.3)
        return self.t.get_input_line()

    def left(self, n):
        for _ in range(n):
            self.t.child.send(b"\x1b[D")

    def close(self):
        self.t.close()


def run_tests(tgf_bin, grammar_file, ftxui, cwd=None):
    kt = KeyTester(tgf_bin, grammar_file, ftxui, cwd=cwd)
    if not kt.ready():
        print("error: REPL did not show prompt", file=sys.stderr)
        kt.close()
        return 0, 1

    passed = 0
    failed = 0
    mode = "FTXUI" if ftxui else "legacy"
    if cwd is not None:
        mode += ", long path"

    def test(name, fn):
        nonlocal passed, failed
        kt.clear()
        ok, msg = fn()
        print(f"  {'PASS' if ok else 'FAIL'} [{mode}] {name}: {msg}")
        if ok:
            passed += 1
        else:
            failed += 1

    # --- Ctrl+A (Home) ---
    def ctrl_home():
        kt.t.send_text("abc")
        kt.t.send_ctrl("a")
        kt.t.send_text("X")
        line = kt.buffer()
        if "Xabc" not in line:
            return False, f"expected Xabc, got {line!r}"
        return True, "Xabc"

    # --- Ctrl+E (End) ---
    def ctrl_end():
        kt.t.send_text("abc")
        kt.t.send_ctrl("a")
        kt.t.send_ctrl("e")
        kt.t.send_text("X")
        line = kt.buffer()
        if "abcX" not in line:
            return False, f"expected abcX, got {line!r}"
        return True, "abcX"

    # --- keys on a character of two bytes ---
    def two_bytes():
        kt.t.send_text("aéb")
        kt.left(1)
        kt.t.send_text("\x7fX")
        line = kt.buffer()
        if not line.endswith("tgf> aXb"):
            return False, f"Backspace: expected aXb, got {line!r}"
        kt.clear()
        kt.t.send_text("aéb")
        kt.left(2)
        kt.t.send_text("X")
        line = kt.buffer()
        if not line.endswith("tgf> aXéb"):
            return False, f"left: expected aXéb, got {line!r}"
        kt.t.send_text("\x1b[3~")     # Delete
        line = kt.buffer()
        if not line.endswith("tgf> aXb"):
            return False, f"Delete: expected aXb, got {line!r}"
        kt.t.send_ctrl("a")
        kt.t.send_text("é\x1b[CY")    # right, over the a
        line = kt.buffer()
        if not line.endswith("tgf> éaYXb"):
            return False, f"right: expected éaYXb, got {line!r}"
        return True, "éaYXb"

    # --- Ctrl+K (kill to end) - FTXUI only ---
    def ctrl_kill():
        if not ftxui:
            return True, "skipped (FTXUI only)"
        kt.t.send_text("hello world")
        kt.left(5)                     # cursor before "world"
        kt.t.send_ctrl("k")
        line = kt.buffer()
        if "hello" not in line or "world" in line:
            return False, f"expected 'hello ', got {line!r}"
        return True, "hello "

    # --- Ctrl+U (kill to start) - FTXUI only ---
    def ctrl_kill_start():
        if not ftxui:
            return True, "skipped (FTXUI only)"
        kt.t.send_text("hello world")
        kt.left(5)                     # cursor before "world"
        kt.t.send_ctrl("u")
        line = kt.buffer()
        if "world" not in line or "hello" in line:
            return False, f"expected 'world', got {line!r}"
        return True, "world"

    # --- Ctrl+W (delete word) - FTXUI only ---
    def ctrl_word():
        if not ftxui:
            return True, "skipped (FTXUI only)"
        kt.t.send_text("hello world")
        kt.t.send_ctrl("w")
        line = kt.buffer()
        if "hello" not in line or "world" in line:
            return False, f"expected 'hello ', got {line!r}"
        return True, "hello "

    # --- the whole input stays visible while it grows - FTXUI only ---
    def input_visible():
        if not ftxui:
            return True, "skipped (the input wraps)"
        typed = ""
        for part in ("A", "BCDEFGH", "IJKLMNOPQRS", "TUVWXYZ0123456789"):
            kt.t.send_text(part)
            typed += part
            line = kt.buffer()
            if not line.endswith("tgf> " + typed):
                return False, f"expected {typed!r}, got {line!r}"
        return True, f"{len(typed)} characters"

    print(f"Key binding tests [{mode}]:")
    test("Ctrl+A (home)", ctrl_home)
    test("Ctrl+E (end)", ctrl_end)
    test("a character of two bytes", two_bytes)
    test("Ctrl+K (kill to end)", ctrl_kill)
    test("Ctrl+U (kill to start)", ctrl_kill_start)
    test("Ctrl+W (delete word)", ctrl_word)
    test("the input stays visible", input_visible)

    kt.close()
    return passed, failed


# The prompt '[ "tau.tgf" start ] tgf> ' fills 25 of the 28 columns, so the
# input wraps and Ctrl+A goes back to a row with a larger column.
WRAP_COLS = 28
WRAP_PROMPT = '[ "tau.tgf" start ] tgf> '


def run_wrap_tests(tgf_bin, grammar_file, cols=WRAP_COLS):
    """Legacy editor: keys on an input line that wraps. With 20 columns
    the prompt itself takes two rows."""
    kt = KeyTester(tgf_bin, grammar_file, ftxui=False, cols=cols)
    if not kt.ready():
        print("error: REPL did not show prompt", file=sys.stderr)
        kt.close()
        return 0, 1

    def state():
        """The input line over its rows, and the cursor row and column."""
        kt.buffer()
        # a row keeps its last space, which can be a part of the prompt
        rows = kt.t.screen.display
        top = max(i for i, r in enumerate(rows)
                  if r.startswith(WRAP_PROMPT[:cols]))
        line = "".join(rows[top:]).rstrip()
        cur = kt.t.screen.cursor
        return line, cur.y - top, cur.x

    passed = failed = 0

    def check(name, got, want):
        nonlocal passed, failed
        ok = got == want
        print(f"  {'PASS' if ok else 'FAIL'} [legacy wrap] {name}: "
              f"{'' if ok else f'expected {want!r}, '}got {got!r}")
        if ok:
            passed += 1
        else:
            failed += 1

    print(f"Key binding tests [legacy wrap, {cols} columns]:")
    kt.t.send_text("abcdef")
    kt.t.send_ctrl("a")
    kt.t.send_text("X")
    home = len(WRAP_PROMPT) + 1
    check("Ctrl+A on a wrapped line", state(),
          (WRAP_PROMPT + "Xabcdef", home // cols, home % cols))
    kt.t.send_ctrl("e")
    kt.t.send_text("Y")
    end = len(WRAP_PROMPT) + len("XabcdefY")
    check("Ctrl+E on a wrapped line", state(),
          (WRAP_PROMPT + "XabcdefY", end // cols, end % cols))
    # one column for the two bytes
    kt.t.send_text("é")
    end += 1
    check("a character of two bytes on a wrapped line", state(),
          (WRAP_PROMPT + "XabcdefYé", end // cols, end % cols))

    kt.close()
    return passed, failed


def main():
    p = argparse.ArgumentParser(description="Test key bindings in TGF REPL")
    p.add_argument("tgf_bin")
    p.add_argument("grammar")
    args = p.parse_args()

    passed, failed = 0, 0
    for ftxui in (False, True):
        pp, ff = run_tests(args.tgf_bin, args.grammar, ftxui=ftxui)
        passed += pp
        failed += ff
    with tempfile.TemporaryDirectory(prefix="tgf-repl-") as root:
        path = long_grammar_path_in(root, args.grammar)
        pp, ff = run_tests(args.tgf_bin, path, ftxui=True, cwd=root)
        passed += pp
        failed += ff
    for cols in (WRAP_COLS, 20):
        pp, ff = run_wrap_tests(args.tgf_bin, args.grammar, cols)
        passed += pp
        failed += ff

    print(f"\nKey bindings total: {passed} passed, {failed} failed")
    sys.exit(0 if failed == 0 else 1)


if __name__ == "__main__":
    main()
