#!/usr/bin/env python3
"""Each evaluation of the FTXUI REPL runs on the same worker thread.

The fixture has assert on. Its command thread asserts the thread check of
thread_instance(), so an evaluation on a second thread ends the fixture.
A second run parses JSON on the main thread before the REPL, as tgf connect
does, with tree-lock on, as tgf connect turns it on.
"""

import argparse
import os
import sys
import tempfile
import time

from test_repl_ftxui import ReplTester


def count_lines(tester, text):
    return sum(line.strip() == text for line in tester.render())


def wait_count(tester, text, count, timeout=10.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        tester._drain()
        if count_lines(tester, text) >= count:
            return True
        if not tester.child.isalive():
            tester._drain()
            return count_lines(tester, text) >= count
        time.sleep(0.02)
    return False


def fail(message, tester):
    print(message, file=sys.stderr)
    print("\n".join(tester.render()), file=sys.stderr)
    print(f"alive={tester.child.isalive()} "
        f"status={tester.child.exitstatus} "
        f"signal={tester.child.signalstatus}", file=sys.stderr)
    raise SystemExit(1)


def check_evaluations(fixture_bin, flags):
    # the REPL writes its history file into its working folder
    with tempfile.TemporaryDirectory(prefix="repl-thread-") as folder:
        tester = ReplTester(os.path.abspath(fixture_bin),
            " ".join(flags) or "unused", prompt=b"test>", cwd=folder)
        try:
            if not tester.wait_ready():
                fail(f"{flags}: the first prompt did not show", tester)
            tester.send("thread")
            if not wait_count(tester, "thread: first", 1):
                fail(f"{flags}: the first evaluation did not end", tester)
            for evaluation in (2, 3):
                tester.send("thread")
                if not wait_count(tester, "thread: same", evaluation - 1):
                    fail(f"{flags}: evaluation {evaluation} did not run "
                        "on the thread of the first one", tester)
            if not tester.child.isalive():
                fail(f"{flags}: the REPL ended", tester)
        finally:
            tester.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("fixture_bin")
    args = parser.parse_args()

    check_evaluations(args.fixture_bin, [])
    check_evaluations(args.fixture_bin, ["--parse-first", "--tree-lock"])
    print("PASS: repl_ftxui_thread")


if __name__ == "__main__":
    main()
