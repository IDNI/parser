#!/usr/bin/env python3
"""Exercise asynchronous evaluation in the FTXUI REPL."""

import argparse
import os
import sys
import tempfile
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


def evaluating(lines):
    return any("evaluating" in line for line in lines)


def input_line(lines):
    rows = [line.rstrip() for line in lines if line.strip()]
    return rows[-1] if rows else ""


def start_tester(fixture_bin, cwd=None):
    tester = ReplTester(fixture_bin, "unused", prompt=b"test>", cwd=cwd)
    if not tester.wait_ready():
        tester.close()
        fail("initial prompt did not appear", tester)
    tester._drain()
    return tester


def start_eval(tester, command):
    tester.send(command)
    if not wait_for(tester, evaluating):
        fail("the evaluation of " + command + " did not start", tester)


def wait_input_line(tester, expected, message):
    if not wait_for(tester, lambda lines: not evaluating(lines)
            and input_line(lines) == expected):
        fail(message + ": the input line is not '" + expected + "'", tester)


def check_keys_kept(fixture_bin):
    """Keys typed during an evaluation go into the input line after it, in
    their order, each one time."""
    tester = start_tester(fixture_bin)
    try:
        start_eval(tester, "slow")
        tester.send_text("kept ")
        tester.send_text("typing")
        wait_input_line(tester, "test> kept typing",
            "the keys typed during the evaluation are lost")
    finally:
        tester.close()


def check_line_typed_during_eval(fixture_bin):
    """A full line typed during an evaluation runs after it."""
    tester = start_tester(fixture_bin)
    try:
        start_eval(tester, "slow")
        tester.send("after slow")
        if not wait_for(tester, lambda lines: any(
                "evaluated: after slow" in line for line in lines)):
            fail("the line typed during the evaluation did not run", tester)
        wait_input_line(tester, "test>",
            "the REPL did not come back after the typed line")
        lines = tester.render()
        first = [i for i, line in enumerate(lines) if "partial output" in line]
        second = [i for i, line in enumerate(lines)
            if "evaluated: after slow" in line]
        if not first or first[-1] > second[0]:
            fail("the typed line ran before the evaluation ended", tester)
    finally:
        tester.close()


def check_two_lines_typed_during_eval(fixture_bin):
    """Two full lines typed during one evaluation run after it, in their
    order."""
    tester = start_tester(fixture_bin)

    def rows_in_order(lines):
        def row(text):
            found = [i for i, line in enumerate(lines) if text in line]
            return found[-1] if found else -1
        output, first, second = (row("partial output"),
            row("evaluated: first"), row("evaluated: second"))
        return 0 <= output < first < second

    try:
        start_eval(tester, "slow")
        tester.send("first")
        tester.send("second")
        if not wait_for(tester, rows_in_order):
            fail("the two lines typed during the evaluation did not run "
                "in their order below its output", tester)
        wait_input_line(tester, "test>",
            "the REPL did not come back after the two typed lines")
    finally:
        tester.close()


def check_prompt_after_eval(fixture_bin):
    """A prompt that the evaluation sets shows only after its end."""
    gate = tempfile.TemporaryDirectory(prefix="repl-late-")
    try:
        tester = start_tester(fixture_bin, cwd=gate.name)
    except BaseException:
        gate.cleanup()
        raise
    screens = []

    def running(lines):
        screens.append(list(lines))
        return evaluating(lines)

    def done(lines):
        screens.append(list(lines))
        return not evaluating(lines) and any(
            line.startswith("late>") for line in lines)

    try:
        start_eval(tester, "late")
        # The evaluation waits for the gate, so the first look sees it run.
        if not wait_for(tester, running):
            fail("the evaluation of late did not show as running", tester)
        with open(os.path.join(gate.name, "late.gate"), "w"):
            pass
        if not wait_for(tester, done):
            fail("the prompt of the evaluation did not show", tester)
        if not any(evaluating(lines) for lines in screens):
            fail("the evaluation of late ended before the first look", tester)
        for lines in screens:
            if evaluating(lines) and any(line.startswith("late>")
                    for line in lines):
                fail("the prompt showed during the evaluation", tester)
        lines = tester.render()
        output = [i for i, line in enumerate(lines) if "late output" in line]
        prompt = [i for i, line in enumerate(lines)
            if line.startswith("late>")]
        if not output or prompt[-1] < output[-1]:
            fail("the prompt is not below the output", tester)
    finally:
        tester.close()
        gate.cleanup()


def check_stop_keeps_keys(fixture_bin):
    """Ctrl-C stops an evaluation, and the keys around it are kept, each one
    time."""
    tester = start_tester(fixture_bin)
    try:
        start_eval(tester, "loop")
        tester.send_text("ab")
        tester.send_ctrl("c")
        tester.send_text("cd")
        if not wait_for(tester, lambda lines: any("loop stopped" in line
                for line in lines)):
            fail("Ctrl-C did not stop the loop", tester)
        wait_input_line(tester, "test> abcd",
            "the keys typed around Ctrl-C are lost")
    finally:
        tester.close()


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
    page = os.sysconf("SC_PAGESIZE")
    runs = [("no page", "hunter2")]
    if page <= 4096:
        # a page over the limit of a secret needs no growth
        runs.append(("no growth", "k" * (page + 1) + "\x7f\x7fkk"))
    for command, keys in runs:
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

    # each check of the keys of an evaluation runs, so a run shows all failures
    failed = []
    for check in (check_keys_kept, check_line_typed_during_eval,
            check_two_lines_typed_during_eval, check_prompt_after_eval,
            check_stop_keeps_keys):
        try:
            check(args.fixture_bin)
        except SystemExit:
            failed.append(check.__name__)
    if failed:
        print("failed: " + ", ".join(failed), file=sys.stderr)
        raise SystemExit(1)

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

        if not wait_for(tester, lambda lines: not any(
                "evaluating" in line for line in lines)):
            fail("evaluation did not finish", tester)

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
