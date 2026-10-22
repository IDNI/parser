#!/usr/bin/env python3
"""Exercise asynchronous evaluation in the FTXUI REPL."""

import argparse
import os
import sys
import time

import pexpect

from test_repl_ftxui import ReplTester


def wait_for(tester, predicate, timeout=10.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        tester._drain()
        if predicate(tester.render()):
            return True
        time.sleep(0.02)
    return False


def fail(message, tester):
    print(message, file=sys.stderr)
    print("\n".join(tester.render()), file=sys.stderr)
    raise SystemExit(1)


def prompt_below_answer(lines):
    rows = [i for i, line in enumerate(lines) if "answer: yes" in line]
    return bool(rows) and rows[-1] + 1 < len(lines) \
        and lines[rows[-1] + 1].startswith("test>")


def check_prompt_below_answer(tester):
    """The dialog keeps the text above it, and the prompt comes back on
    the row below the answer, as on a terminal with no alternate screen."""
    lines = tester.render()
    rows = [i for i, line in enumerate(lines) if "answer: yes" in line]
    if not rows:
        fail("the answer of the dialog is not on the screen", tester)
    row = rows[-1]
    if row == 0 or not lines[row - 1].rstrip().endswith("test> ask"):
        fail("the text above the dialog is gone", tester)
    if row + 1 >= len(lines) or not lines[row + 1].startswith("test>"):
        fail("the prompt is not on the row below the answer", tester)


def input_line(lines):
    rows = [line.rstrip() for line in lines if line.strip()]
    return rows[-1] if rows else ""


def check_plain_stop(fixture_bin):
    """Ctrl-C stops a loop of the plain REPL, which goes on."""
    child = pexpect.spawn(fixture_bin, ["--plain"], timeout=10,
        dimensions=(24, 80))
    try:
        child.expect_exact(b"test> ")
        child.sendline(b"loop")
        child.expect_exact(b"loop start, stop: no")
        child.expect_exact(b"loop step 1")
        child.sendcontrol("c")
        child.expect_exact(b"loop stopped", timeout=3)
        child.expect_exact(b"test> ")
        child.sendline(b"check")
        child.expect_exact(b"stop: no")
        child.sendline(b"quit")
        child.expect_exact(b"Quit.")
        child.expect(pexpect.EOF)
    except (pexpect.TIMEOUT, pexpect.EOF) as error:
        print("plain REPL: " + type(error).__name__, file=sys.stderr)
        print(child.before.decode(errors="replace"), file=sys.stderr)
        raise SystemExit(1)
    finally:
        if child.isalive():
            child.kill(9)


def check_plain_error(fixture_bin):
    """The plain REPL prints the error of a failed statement and goes on."""
    child = pexpect.spawn(fixture_bin, ["--plain"], timeout=10,
        dimensions=(24, 80))
    try:
        child.expect_exact(b"test> ")
        child.sendline(b"fail")
        child.expect_exact(b"failed: fail")
        child.expect_exact(b"the statement fail failed")
        child.expect_exact(b"test> ")
        child.sendline(b"after")
        child.expect_exact(b"evaluated: after")
        child.sendline(b"quit")
        child.expect_exact(b"Quit.")
        child.expect(pexpect.EOF)
    except (pexpect.TIMEOUT, pexpect.EOF) as error:
        print("plain REPL error: " + type(error).__name__, file=sys.stderr)
        print(child.before.decode(errors="replace"), file=sys.stderr)
        raise SystemExit(1)
    finally:
        if child.isalive():
            child.kill(9)


def check_secret_with_no_pages(fixture_bin):
    """A secret that gets no memory gives out_of_memory at Enter. The keys
    behind the failed one go nowhere, and the REPL goes on. A fixture that
    cannot refuse a page prints "not here"."""
    long_secret = "k" * (os.sysconf("SC_PAGESIZE") + 1)
    for command, keys in (("no page", "hunter2"),
            ("no growth", long_secret + "\x7f\x7fkk")):
        tester = ReplTester(fixture_bin, "unused", prompt=b"test>")
        try:
            if not tester.wait_ready():
                fail("initial prompt did not appear", tester)
            tester.send(command)
            if not wait_for(tester, lambda lines: any(
                    "Secret:" in line or "not here" in line
                    for line in lines)):
                fail("the secret dialog did not appear", tester)
            if any("not here" in line for line in tester.render()):
                return
            tester.send_text(keys + "\r")
            if not wait_for(tester, lambda lines: any(
                    "no pages: out of memory" in line for line in lines)):
                fail(command + ": no out_of_memory", tester)
            tester._stabilize(0.2)
            if tester.get_input_line().strip() != "test>":
                fail(command + ": a key of the secret is in the input line",
                    tester)
            tester.send("check")
            if not wait_for(tester, lambda lines: any(
                    "stop: no" == line.strip() for line in lines)):
                fail(command + ": the REPL did not go on", tester)
        finally:
            tester.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("fixture_bin")
    args = parser.parse_args()

    check_plain_stop(args.fixture_bin)
    check_plain_error(args.fixture_bin)
    check_secret_with_no_pages(args.fixture_bin)

    tester = ReplTester(args.fixture_bin, "unused", prompt=b"test>")
    try:
        if not tester.wait_ready():
            fail("initial prompt did not appear", tester)

        command = "slow"
        tester._drain()
        tester.send(command)
        if not wait_for(tester,
                lambda lines: any("evaluating" in line for line in lines)):
            fail("evaluation spinner did not appear", tester)
        if not any("evaluating" in line for line in tester.render()):
            fail("spinner stopped before evaluation completed", tester)
        if not any(command in line for line in tester.render()):
            fail("submitted command disappeared during evaluation", tester)

        tester.send_text("ignored while evaluating")
        if not wait_for(tester, lambda lines: not any(
                "evaluating" in line for line in lines)):
            fail("evaluation did not finish", tester)
        # the text must not show, so only a time that covers a late key
        tester._stabilize(1.0)
        if "ignored while evaluating" in tester.get_input_line():
            fail("input changed during evaluation", tester)

        tester.send_text("\x1b[A")
        if not wait_for(tester, lambda lines: command in input_line(lines)):
            fail("completed evaluation was not stored in history", tester)

        tester.send_ctrl("u")
        tester.send("incomplete")
        if not wait_for(tester, lambda lines: not any(
                "evaluating" in line for line in lines)):
            fail("incomplete evaluation did not finish", tester)
        wait_for(tester, lambda lines: any("incomplete" in line
            for line in lines) and any(line.lstrip().startswith("...>")
            for line in lines))
        if not any("incomplete" in line for line in tester.render()):
            fail("incomplete input was not restored", tester)
        if not any(line.lstrip().startswith("...>")
                for line in tester.render()):
            fail("the continuation line shows no continuation prompt", tester)
        tester.send_ctrl("c")
        tester.send("ask")
        if not wait_for(tester, lambda lines: any("Sure?" in line
                for line in lines) and any("[ Yes ]" in line
                for line in lines)):
            fail("the yes or no dialog did not appear", tester)
        tester.send_text("y")
        if not wait_for(tester,
                lambda lines: any("answer: yes" in line for line in lines)):
            fail("y in the dialog gave no yes", tester)
        if not wait_for(tester, lambda lines: not any("[ Yes ]" in line
                for line in lines)):
            fail("the dialog stayed after the answer", tester)
        wait_for(tester, prompt_below_answer)
        check_prompt_below_answer(tester)
        tester.send("ask")
        if not wait_for(tester,
                lambda lines: any("[ Yes ]" in line for line in lines)):
            fail("the second dialog did not appear", tester)
        tester.send_text("\x1b")
        if not wait_for(tester,
                lambda lines: any("answer: none" in line for line in lines)):
            fail("Esc in the dialog gave an answer", tester)
        tester.send("ask")
        if not wait_for(tester,
                lambda lines: any("[ Yes ]" in line for line in lines)):
            fail("the third dialog did not appear", tester)
        tester.send_ctrl("c")
        if not wait_for(tester,
                lambda lines: any("ask 3" in line for line in lines)):
            fail("Ctrl-C in the dialog gave no answer line", tester)
        if not any("answer: none, stop: no, ask 3" in line
                for line in tester.render()):
            fail("Ctrl-C in the dialog was a stop of the command", tester)
        tester.send_text("\x1b[A")
        if not wait_for(tester,
                lambda lines: input_line(lines).endswith("ask")):
            fail("Up did not recall the command of the question", tester)
        tester.send_ctrl("u")
        tester.send("secret")
        if not wait_for(tester,
                lambda lines: any("Secret:" in line for line in lines)):
            fail("the secret dialog did not appear", tester)
        tester.send_text("hunter2")
        if not wait_for(tester,
                lambda lines: any("*******" in line for line in lines)):
            fail("the secret dialog shows no stars", tester)
        if any("hunter2" in line for line in tester.render()):
            fail("the secret dialog shows the secret", tester)
        tester.send_text("\r")
        if not wait_for(tester, lambda lines: any(
                "secret: 7 bytes, matches" in line for line in lines)):
            fail("the program did not get the secret", tester)
        tester.send("secret")
        if not wait_for(tester,
                lambda lines: any("Secret:" in line for line in lines)):
            fail("the second secret dialog did not appear", tester)
        tester.send_text("abc\x1b")
        if not wait_for(tester,
                lambda lines: any("secret: none" in line for line in lines)):
            fail("Esc in the secret dialog gave a value", tester)
        tester.send("secret")
        if not wait_for(tester,
                lambda lines: any("Secret:" in line for line in lines)):
            fail("the third secret dialog did not appear", tester)
        tester.send_ctrl("c")
        if not wait_for(tester, lambda lines: any(
                "secret: none, stop: no" in line for line in lines)):
            fail("Ctrl-C in the dialog was a stop of the command", tester)
        tester.send("loop")
        # the output of a command shows only at its end, so the spinner
        # tells that the loop runs
        if not wait_for(tester,
                lambda lines: any("evaluating" in line for line in lines)):
            fail("the loop did not start", tester)
        # no line of the loop shows before its end, so a pause lets it pass
        # its start line before the Ctrl-C
        tester._stabilize(0.3)
        tester.send_ctrl("c")
        if not wait_for(tester, lambda lines: any("loop stopped" in line
                for line in lines), timeout=3.0):
            fail("Ctrl-C did not stop the loop", tester)
        if not any("loop start, stop: no" in line
                for line in tester.render()):
            fail("the loop started with a stop request", tester)
        if not wait_for(tester, lambda lines: not any(
                "evaluating" in line for line in lines)):
            fail("the stopped loop did not give the prompt back", tester)
        # the REPL must not end, so only a time that covers a slow runner
        tester._stabilize(1.0)
        if not tester.child.isalive():
            fail("Ctrl-C during the loop ended the REPL", tester)
        tester.send("check")
        if not wait_for(tester, lambda lines: any("stop: no" == line.strip()
                for line in lines)):
            fail("the stop request stayed for the next command", tester)
        tester.send("fail")
        if not wait_for(tester, lambda lines: any(
                "the statement fail failed" in line for line in lines)):
            fail("the error of a failed statement did not show", tester)
        tester.send("after")
        if not wait_for(tester, lambda lines: any(
                "evaluated: after" in line for line in lines)):
            fail("the REPL did not go on after a failed statement", tester)
        tester.send("quit")
        tester.child.expect_exact(b"Quit.", timeout=10)
        tester.child.expect(pexpect.EOF, timeout=10)
    finally:
        tester.close()


if __name__ == "__main__":
    main()
