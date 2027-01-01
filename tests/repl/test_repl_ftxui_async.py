#!/usr/bin/env python3
"""Exercise asynchronous evaluation in the FTXUI REPL."""

import argparse
import os
import re
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import termios
import time
import unicodedata

import pexpect
import pyte

from test_repl_ftxui import ReplTester, end_child


# A pid or group of 0 or less signals a whole group or all user processes.
def send_signal(pid, number, group=False):
    if not isinstance(pid, int) or pid <= 0:
        raise SystemExit(f"refused to send signal {number} to pid {pid}")
    if group:
        os.killpg(pid, number)
    else:
        os.kill(pid, number)


class IoTrace:
    """Keeps the times of the writes to the REPL and of its output, so a
    failed wait shows whether the REPL stopped to draw."""

    def __init__(self, tester):
        self.started = time.monotonic()
        self.feeder = tester.child.logfile_read
        self.events = []
        self.wait = ""
        tester.child.logfile_read = self
        send = tester.child.send

        def traced_send(data):
            self.events.append((self.ms(), "write", len(data)))
            return send(data)
        tester.child.send = traced_send
        tester.io_trace = self

    def ms(self):
        return int((time.monotonic() - self.started) * 1000)

    def write(self, data):
        if self.events and self.events[-1][1] == "read" \
                and self.ms() - self.events[-1][0] < 50:
            at, kind, length = self.events.pop()
            self.events.append((at, kind, length + len(data)))
        else:
            self.events.append((self.ms(), "read", len(data)))
        self.feeder.write(data)

    def flush(self):
        self.feeder.flush()

    def print(self):
        print("io trace: " + self.wait, file=sys.stderr)
        for at, kind, length in self.events[-40:]:
            print(f"io ms={at} {kind} bytes={length}", file=sys.stderr)


def wait_for(tester, predicate, timeout=10.0):
    deadline = time.monotonic() + timeout
    lines = tester.render()
    changed = time.monotonic()
    while time.monotonic() < deadline:
        tester._drain()
        now = tester.render()
        if now != lines:
            lines, changed = now, time.monotonic()
        if predicate(now):
            return True
        time.sleep(0.02)
    trace = getattr(tester, "io_trace", None)
    if trace is not None:
        trace.wait = (f"wait_end_ms={trace.ms()} timeout_s={timeout} "
            f"screen_still_ms={int((time.monotonic() - changed) * 1000)} "
            f"alive={tester.child.isalive()}")
    return False


def fail(message, tester):
    print(message, file=sys.stderr)
    print("\n".join(tester.render()), file=sys.stderr)
    trace = getattr(tester, "io_trace", None)
    if trace is not None:
        trace.print()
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


# NO_MUTANT: start_tester makes the folder that close() removes, and
# ends the REPL and its folder when a step of its setup fails.
def start_tester(fixture_bin, mode="unused", cwd=None, cols=120, rows=40):
    # a REPL with no folder of the check gets a new one, so no two REPLs
    # share a history file
    tmp = None
    if cwd is None:
        tmp = tempfile.TemporaryDirectory(prefix="repl-async-")
        cwd = tmp.name
    try:
        tester = ReplTester(os.path.abspath(fixture_bin), mode,
            prompt=b"test>", cwd=cwd, cols=cols, rows=rows)
    except BaseException:
        if tmp is not None:
            tmp.cleanup()
        raise
    tester._tmp = tmp
    try:
        # keeps the rows that scroll off the top
        tester.screen = pyte.HistoryScreen(cols, rows, history=1000)
        tester.feeder.stream = pyte.Stream(tester.screen)
        IoTrace(tester)
        if not tester.wait_ready():
            fail("initial prompt did not appear", tester)
        tester._drain()
    except BaseException:
        tester.close()
        raise
    return tester


def check_own_folder(fixture_bin):
    """Each REPL of the checks runs in a new folder, which close()
    removes."""
    tester = start_tester(fixture_bin)
    folder = tester._tmp.name if tester._tmp is not None else None
    try:
        if folder is None or os.path.samefile(folder, os.getcwd()):
            fail("the REPL runs in the folder of the test", tester)
        cwd = f"/proc/{tester.child.pid}/cwd"
        if os.path.exists(cwd) and not os.path.samefile(cwd, folder):
            fail("the REPL runs in another folder", tester)
    finally:
        tester.close()
    if os.path.exists(folder):
        fail("close() did not remove the folder of the REPL", tester)


def check_end_closes_terminal(fixture_bin):
    """The end of a child closes its terminal, also when the stop of a
    tester fails."""
    child = pexpect.spawn(fixture_bin, ["--plain"], timeout=10)
    end_child(child)
    if child.isalive() or not child.closed:
        print("end_child left the child or its terminal open",
            file=sys.stderr)
        raise SystemExit(1)
    tester = start_tester(fixture_bin)
    folder = tester._tmp.name

    def failed_stop():
        raise RuntimeError("a failed stop")
    tester._stop_child = failed_stop
    try:
        tester.close()
    except RuntimeError:
        pass
    else:
        fail("close() hid the failed stop", tester)
    if tester.child.isalive() or not tester.child.closed \
            or tester._tmp is not None or os.path.exists(folder):
        fail("close() left the REPL, its terminal or its folder after a "
            "failed stop", tester)
    try:
        tester.close()
    except RuntimeError:
        pass
    else:
        fail("a second close() hid the failed stop", tester)
    if tester.child.isalive() or not tester.child.closed \
            or tester._tmp is not None or os.path.exists(folder):
        fail("the REPL, its terminal or its folder is open after a second "
            "close()", tester)
    tester = start_tester(fixture_bin)
    tester.close()
    tester.close()
    if tester.child.isalive() or not tester.child.closed:
        fail("the REPL or its terminal is open after two close() calls",
            tester)


def check_failed_start(fixture_bin):
    """A failed start of the REPL removes its folder, and a failed setup
    after the start also ends the REPL."""
    folders = []
    started = []
    make_folder = tempfile.TemporaryDirectory
    wait_ready = ReplTester.wait_ready

    def recorded_folder(*args, **kwargs):
        folder = make_folder(*args, **kwargs)
        folders.append(folder.name)
        return folder

    def failed_wait(tester, *args, **kwargs):
        started.append(tester)
        raise RuntimeError("a failed setup")
    empty = make_folder(prefix="repl-async-empty-")
    tempfile.TemporaryDirectory = recorded_folder
    try:
        try:
            start_tester(os.path.join(empty.name, "no-such-program"))
        except pexpect.ExceptionPexpect:
            pass
        else:
            print("the REPL started with no program", file=sys.stderr)
            raise SystemExit(1)
        ReplTester.wait_ready = failed_wait
        try:
            tester = start_tester(fixture_bin)
        except RuntimeError:
            pass
        else:
            tester.close()
            print("start_tester() hid the failed setup", file=sys.stderr)
            raise SystemExit(1)
    finally:
        tempfile.TemporaryDirectory = make_folder
        ReplTester.wait_ready = wait_ready
        empty.cleanup()
    if len(folders) != 2 or len(started) != 1:
        print(f"the starts made {len(folders)} folders and "
            f"{len(started)} REPLs", file=sys.stderr)
        raise SystemExit(1)
    left = [folder for folder in folders if os.path.exists(folder)]
    if left:
        print(f"a failed start left the folders {left}", file=sys.stderr)
        raise SystemExit(1)
    if started[0].child.isalive() or not started[0].child.closed:
        fail("a failed setup left the REPL or its terminal", started[0])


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


def check_keys_before_secret_dropped(fixture_bin):
    """Keys typed before the secret dialog opens reach neither the input
    line nor the history."""
    tester = start_tester(fixture_bin)
    try:
        start_eval(tester, "slow secret")
        tester.send("hunter2")
        if not wait_for(tester,
                lambda lines: any("Secret:" in line for line in lines)):
            fail("the secret dialog did not appear", tester)
        tester.send_text("\x1b")
        if not wait_for(tester,
                lambda lines: any("secret: none" in line for line in lines)):
            fail("the dialog took the keys typed before it", tester)
        wait_input_line(tester, "test>",
            "the keys typed before the dialog reached the input line")
        # a statement must not show, so only a time that covers a slow runner
        tester._stabilize(1.0)
        if any("hunter2" in line for line in tester.render()):
            fail("the keys typed before the dialog ran as a statement",
                tester)
        tester.send_text("\x1b[A")
        if not wait_for(tester,
                lambda lines: input_line(lines).endswith("slow secret")):
            fail("the keys typed before the dialog are in the history",
                tester)
    finally:
        tester.close()


def wait_secret_dialog(tester, command):
    tester.send(command)
    if not wait_for(tester,
            lambda lines: any("Secret:" in line for line in lines)):
        fail("the secret dialog did not appear", tester)


def check_no_leaked_key(tester, command):
    """No key of the dialog time is in the input line, in a statement or in
    the history."""
    wait_input_line(tester, "test>",
        "a key of the dialog time reached the input line")
    # a statement after the leaked one shows that the loop has no key left
    tester.send("check")
    if not wait_for(tester, lambda lines: any("stop: no" == line.strip()
            for line in lines)):
        fail("the REPL did not go on after the dialog", tester)
    wait_input_line(tester, "test>", "the REPL did not come back")
    if any("leaked" in line for line in tester.render()):
        fail("a key of the dialog time ran as a statement", tester)
    tester.send_text("\x1b[A")
    wait_input_line(tester, "test> check", "Up did not recall the check")
    tester.send_text("\x1b[A")
    wait_input_line(tester, "test> " + command,
        "a key of the dialog time is in the history")
    # an empty line lets the close of the tester end the REPL
    tester.send_ctrl("u")


def check_queued_keys_dropped(fixture_bin):
    """A line in the queue of the screen when the dialog opens is dropped."""
    tester = start_tester(fixture_bin)
    try:
        wait_secret_dialog(tester, "queued secret")
        tester.send_text("\x1b")
        if not wait_for(tester,
                lambda lines: any("secret: none" in line for line in lines)):
            fail("the dialog took the queued keys", tester)
        check_no_leaked_key(tester, "queued secret")
    finally:
        tester.close()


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
        tester = start_tester(fixture_bin)
        try:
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
            check_no_leaked_key(tester, command)
        finally:
            tester.close()


def check_keys_after_secret_dropped(fixture_bin):
    """The keys that came with the secret and its Enter are no part of the
    secret and are dropped, also more keys than one read takes. With
    --slow-keys the rest stays in the terminal when the dialog ends, so
    only the drop at the end of the dialog removes it."""
    runs = [("unused", "leaked\r"), ("unused", "leaked" * 100 + "\r")]
    if sys.platform.startswith("linux"):
        runs.append(("--slow-keys", "leaked" * 100 + "\r"))
    for mode, rest in runs:
        tester = start_tester(fixture_bin, mode)
        try:
            wait_secret_dialog(tester, "secret")
            tester.send_text("hunter2\r" + rest)
            if not wait_for(tester, lambda lines: any(
                    "secret: 7 bytes, matches" in line for line in lines)):
                fail("the keys after the Enter changed the secret", tester)
            check_no_leaked_key(tester, "secret")
        finally:
            tester.close()


def check_plain_secret_keys(fixture_bin):
    """The control keys of the secret question on a raw terminal, and the
    drop of the rest of a cancelled line."""
    child = pexpect.spawn(fixture_bin, ["--plain"], timeout=10,
        dimensions=(24, 80))
    matches = b"secret: 7 bytes, matches"
    try:
        child.expect_exact(b"test> ")
        for keys in (b"hun\x1b[Dte\x1bOAr2\x1b[1;5C\r", b"huntx\x7fer2\r",
                b"hunt\xc3\xa9\x7fer2\r", b"hunter2\x1b\r",
                b"hunter2\x1b[\r", b"hunter2\x1b\xc3\xa9\r",
                b"hunter2\x1b[[A\r"):
            child.sendline(b"secret")
            child.expect_exact(b"Secret: ")
            child.send(keys)
            child.expect_exact(matches)
        # the keys behind the Enter are no statement
        child.sendline(b"secret")
        child.expect_exact(b"Secret: ")
        child.send(b"hunter2\rleaked\r")
        child.expect_exact(matches)
        child.sendline(b"check")
        child.expect_exact(b"stop: no")
        if b"leaked" in child.before:
            print("the keys behind the Enter of a secret ran",
                file=sys.stderr)
            raise SystemExit(1)
        # a secret over the limit is no secret
        child.sendline(b"secret")
        child.expect_exact(b"Secret: ")
        child.send(b"x" * 4097 + b"\r")
        child.expect_exact(b"secret: none, stop: no")
        for key in (b"\x03", b"\x04", b"\x1b\x03"):
            child.sendline(b"secret")
            child.expect_exact(b"Secret: ")
            child.send(b"ab" + key + b"leaked\r")
            child.expect_exact(b"secret: none, stop: no")
            child.sendline(b"check")
            child.expect_exact(b"stop: no")
            if b"leaked" in child.before:
                print("the rest of a cancelled line came back",
                    file=sys.stderr)
                raise SystemExit(1)
        child.sendline(b"quit")
        child.expect_exact(b"Quit.")
        child.expect(pexpect.EOF)
    except (pexpect.TIMEOUT, pexpect.EOF) as error:
        print("plain REPL secret: " + type(error).__name__, file=sys.stderr)
        print(child.before.decode(errors="replace"), file=sys.stderr)
        raise SystemExit(1)
    finally:
        end_child(child)


def no_icrnl():
    mode = termios.tcgetattr(0)
    mode[0] &= ~termios.ICRNL
    termios.tcsetattr(0, termios.TCSANOW, mode)


def check_plain_secret_cr_lf(fixture_bin):
    """A CR LF is one line end around a secret question of a raw terminal,
    also with a late LF, and a cancel drops each line behind it. Guards: the
    ICRNL of term::open(), drop_lf, cr_ended_ and drop_paste() of
    read_secret_keys, and the LF that shows for a CR."""
    matches = b"secret: 7 bytes, matches"
    none = b"secret: none, stop: no"
    # the mode, the command, the keys of each step, the answers
    for setup, command, steps, answers in (
            (None, b"secret\r\n", (b"hunter2\r",), (matches,)),
            (no_icrnl, b"secret\r\n", (b"hunter2\r",), (matches,)),
            (no_icrnl, b"secret\r", (b"\n", b"hunter2\r"), (matches,)),
            (None, b"two secrets\r", (b"hunter2\r", b"\n", b"hunter2\r"),
                (matches, matches)),
            (None, b"two secrets\r", (b"ab\x03cd\r", b"\n", b"hunter2\r"),
                (none, matches)),
            (None, b"secret\r", (b"ab\x03cd\rhunter2\r",), (none,)),
            (no_icrnl, b"secret\r", (b"ab\x03cd\r\nhunter2\r\n",), (none,))):
        child = pexpect.spawn(fixture_bin, ["--plain"], timeout=10,
            dimensions=(24, 80), preexec_fn=setup)
        seen = b""
        try:
            child.expect_exact(b"test> ")
            child.send(command)
            child.expect_exact(b"Secret: ")
            for keys in steps:
                # keys in the drop behind a line end are no keys
                time.sleep(0.4)
                child.send(keys)
            for answer in answers:
                child.expect_exact(answer)
                seen += child.before
            # keys in the drop behind a line end are no keys
            time.sleep(0.4)
            child.send(b"check\r")
            child.expect_exact(b"\r\nstop: no")
            seen += child.before
            child.send(b"quit\r")
            child.expect_exact(b"Quit.")
            child.expect(pexpect.EOF)
        except (pexpect.TIMEOUT, pexpect.EOF) as error:
            fail_plain("plain REPL CR LF: " + type(error).__name__ + " "
                + repr((command, steps)), child)
        finally:
            end_child(child)
        if b"hunter2" in seen or b"cd" in seen or b"evaluated" in seen:
            print("a secret ran as a statement: " + repr((command, steps)),
                file=sys.stderr)
            raise SystemExit(1)


def read_screen(child, seconds, stop=None):
    """What @p child shows in @p seconds, or until it shows @p stop."""
    seen = b""
    end = time.monotonic() + seconds
    while time.monotonic() < end and not (stop and stop in seen):
        try:
            seen += child.read_nonblocking(65536, timeout=0.01)
        except pexpect.TIMEOUT:
            pass
        except pexpect.EOF:
            break
    return seen


def read_screen_after(child, seen, mark, text, seconds):
    """Adds to @p seen what @p child shows until @p text shows after the
    last @p mark, at most @p seconds."""
    end = time.monotonic() + seconds
    while time.monotonic() < end and text not in seen[seen.rfind(mark):]:
        try:
            seen += child.read_nonblocking(65536, timeout=0.01)
        except pexpect.TIMEOUT:
            pass
        except pexpect.EOF:
            break
    return seen


def read_screen_until_end(child, seconds):
    """What @p child shows until it ends, at most @p seconds."""
    seen = b""
    end = time.monotonic() + seconds
    while time.monotonic() < end and child.isalive():
        try:
            seen += child.read_nonblocking(65536, timeout=0.01)
        except pexpect.TIMEOUT:
            pass
        except pexpect.EOF:
            break
    return seen


# The REPL takes a paste as ended when no key comes for secret_key_gap_ms
# (100 ms). A later write is typing then, so the margin covers the delivery.
PASTE_GAP_NS = 80_000_000


def write_gap_ns(trace):
    """The longest gap between the writes behind the secret command."""
    starts = [at for at, operation, _ in trace if operation == "write-start"]
    dones = [at for at, operation, _ in trace if operation == "write-done"]
    gaps = [starts[i + 1] - dones[i] for i in range(1, len(starts) - 1)
        if i < len(dones)]
    return max(gaps, default=0)


def paste_after_secret(fixture_bin, args, keys, pause, rest, answer):
    """One run of a paste behind a question. Gives None when it passes,
    else the reason, the trace and the screen."""
    child = pexpect.spawn(fixture_bin, args, timeout=10, dimensions=(40, 80))
    # the 0.05 s of pexpect would come close to the pause
    child.delaybeforesend = None
    started = time.monotonic_ns()
    trace = []

    class ReadTrace:
        def write(self, data):
            trace.append((time.monotonic_ns() - started, "read", len(data)))

        def flush(self):
            pass

    child.logfile_read = ReadTrace()

    def send(data):
        trace.append((time.monotonic_ns() - started, "write-start",
            len(data)))
        count = child.send(data)
        trace.append((time.monotonic_ns() - started, "write-done", count))

    try:
        child.expect_exact(b"test> ")
        send(b"secret\r")
        child.expect_exact(b"Secret:")
        # keys in the drop behind the command are no keys, and no text shows
        # its end
        read_screen(child, 0.3)
        send(keys)
        for part in rest:
            # a sleep of macOS can take 0.1 s or more, which ends the paste
            end = time.monotonic() + pause
            while time.monotonic() < end:
                pass
            send(part)
        # no leaked line may show after the answer, so a fixed time
        seen = read_screen(child, 5, answer) + read_screen(child, 0.5)
        if answer in seen and b"leaked" not in seen:
            return None
        reason = ("answer=" + str(answer in seen)
            + " leaked=" + str(b"leaked" in seen))
    except (pexpect.TIMEOUT, pexpect.EOF) as error:
        reason, seen = type(error).__name__, child.before or b""
    finally:
        end_child(child)
    return reason, trace, seen


def check_paste_after_secret(fixture_bin):
    """A paste behind the key that ends a question, also in later writes, runs
    no statement. Guards: drop_paste() and the pause of run_screen_dialog. A
    leak with a gap of PASTE_GAP_NS or more runs again and then passes."""
    lines = tuple(b"leaked%d\r" % i for i in range(40))
    for args in ([], ["--plain"]):
        for keys, pause, rest, answer in (
                (b"hunter2\r", 0.03, (b"leaked\r",), b"matches"),
                (b"hunter2\r", 0.005, lines, b"matches"),
                (b"ab\x03", 0.03, (b"cd\r", b"leaked\r"), b"secret: none"),
                (b"ab\x04", 0.005, lines, b"secret: none"),
                (b"x" * 4097 + b"\r", 0.03, (b"leaked\r",), b"secret: none")):
            for run in range(1, 6):
                failure = paste_after_secret(fixture_bin, args, keys, pause,
                    rest, answer)
                if (failure is None
                        or failure[0] != "answer=True leaked=True"
                        or write_gap_ns(failure[1]) < PASTE_GAP_NS):
                    break
            if failure is None:
                continue
            if (failure[0] == "answer=True leaked=True"
                    and write_gap_ns(failure[1]) >= PASTE_GAP_NS):
                # each run typed the rest after the paste window
                print("paste not checked: write_gap_ns="
                    + str(write_gap_ns(failure[1])), file=sys.stderr)
                continue
            reason, trace, screen = failure
            print("paste diagnostic: " + reason + " mode="
                + ("plain" if args else "dialog")
                + " key_bytes=" + str(len(keys))
                + " end_key=" + str(keys[-1])
                + " pause=" + str(pause) + " runs=" + str(run)
                + " write_gap_ns=" + str(write_gap_ns(trace)), file=sys.stderr)
            for elapsed, operation, length in trace:
                print(f"paste ns={elapsed} {operation} bytes={length}",
                    file=sys.stderr)
            print(screen.replace(b"hunter2", b"<secret>").decode(
                errors="replace"), file=sys.stderr)
            raise SystemExit(1)


# The REPL ends a question when no key comes for secret_key_gap_ms (100 ms).
KEY_GAP_NS = 100_000_000


def read_screen_clock(child, seconds):
    """What @p child shows in @p seconds, read with no wait in select."""
    seen = b""
    # a sleep of macOS can take 0.1 s or more, which ends the question
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        try:
            seen += child.read_nonblocking(65536, timeout=0)
        except pexpect.TIMEOUT:
            pass
        except pexpect.EOF:
            break
    return seen


def check_endless_keys(fixture_bin):
    """Keys with no pause keep a question open, and a signal ends it with
    the mode of the terminal. Guards: the pause starts again at each key,
    and the ended flag of run_screen_dialog. A question that ends after a
    key gap of KEY_GAP_NS or more is not checked."""
    for args in ([], ["--plain"]):
        for number in (signal.SIGTERM, signal.SIGINT):
            child = pexpect.spawn(fixture_bin, args, timeout=10,
                dimensions=(40, 80))
            child.delaybeforesend = None
            what = " ".join(args) + " " + number.name
            # SIGINT stops only the command of the legacy front
            ends = not args or number == signal.SIGTERM
            try:
                child.expect_exact(b"test>")
                child.send(b"secret\r")
                child.expect_exact(b"Secret:")
                # keys in the drop behind the command are no keys, and no
                # text shows its end
                read_screen(child, 0.3)
                child.send(b"hunter2\r")
                sent = [time.monotonic_ns()]
                seen = b""
                checked = True
                for step in range(300):
                    if step == 50:
                        gap = max(b - a for a, b in zip(sent, sent[1:]))
                        if b"bytes, matches" in seen and gap >= KEY_GAP_NS:
                            print(f"keys not checked: key_gap_ns={gap}",
                                file=sys.stderr)
                            checked = False
                            break
                        if b"bytes, matches" in seen:
                            print("the question did not wait: " + what
                                + f" key_gap_ns={gap}", file=sys.stderr)
                            raise SystemExit(1)
                        send_signal(child.pid, number)
                    try:
                        child.send(b"k")
                    except OSError:
                        break
                    sent.append(time.monotonic_ns())
                    seen += read_screen_clock(child, 0.02)
                    if b"bytes, matches" in seen and not ends:
                        break
                    if not child.isalive():
                        break
                if not checked:
                    continue
                if ends:
                    seen += read_screen_until_end(child, 1)
                else:
                    # a Ctrl-C in the drop behind the question is no key
                    seen += read_screen(child, 1)
                    child.send(b"\x03")
                    read_screen_until_end(child, 1)
                if child.isalive():
                    print("a signal did not end the question: " + what,
                        file=sys.stderr)
                    print(seen[-600:].decode(errors="replace"),
                        file=sys.stderr)
                    raise SystemExit(1)
                mode = termios.tcgetattr(child.child_fd)[3]
                if not mode & termios.ECHO or not mode & termios.ICANON:
                    print("the mode stayed raw: " + what, file=sys.stderr)
                    raise SystemExit(1)
            except (pexpect.TIMEOUT, pexpect.EOF) as error:
                fail_plain("endless keys: " + type(error).__name__ + what,
                    child)
            finally:
                end_child(child)


def sigterm_after_secret(fixture_bin, delay, at_prompt):
    """Gives the screen when a SIGTERM @p delay seconds after the Enter of
    a secret, or at the prompt behind the dialog, does not end the REPL."""
    child = pexpect.spawn(fixture_bin, [], timeout=10, dimensions=(40, 80))
    child.delaybeforesend = None
    try:
        child.expect_exact(b"test>")
        child.send(b"secret\r")
        child.expect_exact(b"Secret:")
        # keys in the drop behind the command are no keys, and no text shows
        # its end
        read_screen(child, 0.3)
        child.send(b"hunter2\r")
        sent = time.monotonic()
        seen = b""
        if at_prompt:
            seen = read_screen(child, 5, b"bytes, matches")
            seen = read_screen_after(child, seen, b"bytes, matches",
                b"test>", 0.5)
        else:
            time.sleep(max(0.0, delay - (time.monotonic() - sent)))
        send_signal(child.pid, signal.SIGTERM)
        end = time.monotonic() + 5
        while time.monotonic() < end and child.isalive():
            seen += read_screen(child, 0.02)
        return seen if child.isalive() else None
    finally:
        end_child(child)


def print_state_output(command, first_line=False):
    try:
        done = subprocess.run(command, capture_output=True, text=True,
            timeout=10)
        text = done.stdout + done.stderr
    except (OSError, subprocess.SubprocessError) as error:
        text = f"{command[0]}: {error}\n"
    if first_line and text.strip():
        text = text.splitlines()[0]
    print(text.rstrip(), file=sys.stderr)


def print_job_state(job, shell_pid, shell="bash"):
    """Prints the shell and the processes of a failed dialog job check. On
    macOS the job state tells a shell that does not continue the job from a
    stop that does not end."""
    shell_path = shutil.which(shell)
    print(f"job state: shell={shell_path} job={job} shell_pid={shell_pid}",
        file=sys.stderr)
    if shell_path:
        print_state_output([shell_path, "--version"], first_line=True)
    # -g selects a session on Linux, so the rows of the job are picked here
    try:
        done = subprocess.run(["ps", "-A", "-o",
            "pid,ppid,pgid,tpgid,stat,wchan,command"], capture_output=True,
            text=True, timeout=10)
        lines = done.stdout.splitlines()
        print("\n".join(lines[:1] + [line for line in lines[1:]
            if line.split()[2:3] == [str(job)]
            or line.split()[0:1] == [str(shell_pid)]]), file=sys.stderr)
        if done.returncode != 0:
            print(done.stderr.rstrip(), file=sys.stderr)
    except (OSError, subprocess.SubprocessError) as error:
        print(f"ps: {error}", file=sys.stderr)
    if sys.platform == "darwin":
        print_state_output(["ps", "-M", "-p", str(job)])
    else:
        print_state_output(["ps", "-L", "-o", "pid,lwp,stat,wchan", "-p",
            str(job)])


def terminal_group(child):
    """The foreground group of the terminal of @p child, or the error text
    when the shell closed the terminal."""
    try:
        return os.tcgetpgrp(child.child_fd)
    except OSError as error:
        return str(error)


def valid_job_group(group, child):
    """A terminal without a foreground group gives 0, and the group of the
    child of pexpect is no job, so neither may get a signal."""
    return isinstance(group, int) and group > 1 and group != child.pid


def job_group(child, end):
    """The first job group in the foreground of the terminal of @p child
    before the time @p end, or else the last value read."""
    while True:
        group = terminal_group(child)
        if valid_job_group(group, child) or time.monotonic() >= end:
            return group
        # the job owns the terminal only a few ms before a stop of its own
        time.sleep(0.001)


def print_after_sigchld(child, job, shell):
    """Sends SIGCHLD to the shell of a failed job check. A group other than
    the job, secret: none or fg rc= after it show that the shell saw the
    stop now, so it only missed the SIGCHLD. Only the job in the list and
    neither text show that wait4 does not report the stop."""
    if not child.isalive():
        return
    send_signal(child.pid, signal.SIGCHLD)
    seen = b""
    groups = []
    for _ in range(50):
        seen += read_screen(child, 0.05)
        groups.append(terminal_group(child))
    fg_came = b"fg rc=" in seen
    closed = b"secret: none" in seen
    print("after a SIGCHLD to the shell: "
        f"fg rc= {'came' if fg_came else 'did not come'}, "
        f"secret: none {'came' if closed else 'did not come'}, "
        f"terminal groups: {groups} job={job}", file=sys.stderr)
    if fg_came or closed or any(isinstance(group, int) and group != job
            for group in groups):
        print("reading: the shell saw the stop after the SIGCHLD, so it "
            "only missed the SIGCHLD", file=sys.stderr)
    elif all(group == job for group in groups):
        print("reading: wait4 does not report the stop", file=sys.stderr)
    else:
        print("reading: not known, the terminal group was not readable",
            file=sys.stderr)
    print_job_state(job, child.pid, shell)


# The echo shows whether the shell ran fg and whether fg ended.
JOB_STOP_FG = 'fg > /dev/null; echo "fg rc=$?" >&2'


# The path of job_control_helper, set by main() from --job-helper.
JOB_HELPER = None
JOB_HELPER_BOUND_MS = "20000"


def job_kind():
    """bash 3.2 -c with set -m does not see a stop of its child on macOS, so
    there the job control helper runs the job checks."""
    return "helper" if sys.platform == "darwin" and JOB_HELPER else "bash"


def job_program():
    return JOB_HELPER if job_kind() == "helper" else "bash"


def spawn_job(fixture_bin, pause_ms, dimensions):
    """Starts the fixture as a job that stays stopped @p pause_ms after a
    stop and then goes on in the foreground."""
    if job_kind() == "helper":
        args = ["--reset-sigchld", JOB_HELPER_BOUND_MS, str(pause_ms),
            fixture_bin]
    else:
        pause = f"sleep {pause_ms / 1000:g}; " if pause_ms else ""
        args = ["-c", 'set -m; "$0"; ' + pause + JOB_STOP_FG, fixture_bin]
    return pexpect.spawn(job_program(), args, timeout=10,
        dimensions=dimensions)


def sigterm_after_job_stop(fixture_bin, delay, at_prompt):
    """Gives the screen when a SIGTERM @p delay seconds after a job stop of
    the secret dialog, or at the prompt behind it, does not end the REPL.
    The job control continues the job at once, and the resume closes the
    dialog."""
    child = spawn_job(fixture_bin, 0, (40, 80))
    child.delaybeforesend = None
    try:
        try:
            child.expect_exact(b"test>")
            child.send(b"secret\r")
            child.expect_exact(b"Secret:")
        except (pexpect.TIMEOUT, pexpect.EOF) as error:
            # the caller prints this as the screen of a failed run
            return (f"the dialog did not open: {type(error).__name__}\n"
                .encode() + child.before)
        # the stop comes after the drop behind the command, and no text shows
        # its end
        read_screen(child, 0.3)
        job = job_group(child, time.monotonic() + 5)
        if not valid_job_group(job, child):
            print(f"SIGTERM after a job stop ({job_kind()}): no job group: "
                f"{job}", file=sys.stderr)
            return f"no job group: {job}\n".encode()
        send_signal(job, signal.SIGTSTP, group=True)
        stopped = time.monotonic()
        seen = b""
        if at_prompt:
            seen = read_screen(child, 5, b"secret: none")
            seen = read_screen_after(child, seen, b"secret: none", b"test>",
                0.5)
        else:
            time.sleep(max(0.0, delay - (time.monotonic() - stopped)))
        send_signal(job, signal.SIGTERM)
        end = time.monotonic() + 5
        while time.monotonic() < end and child.isalive():
            seen += read_screen(child, 0.02)
        if not child.isalive():
            return None
        print_job_state(job, child.pid, job_program())
        if job_kind() == "bash":
            print_after_sigchld(child, job, "bash")
        return seen
    finally:
        end_child(child)


def check_sigterm_near_dialog_end(fixture_bin):
    """A SIGTERM ends the REPL also when the secret dialog takes it in its
    last loop turn, behind the task of its own end. The delays cover the
    end of the drop behind the Enter. Guard: dialog_signalled."""
    for delay_ms in range(80, 131, 2):
        seen = sigterm_after_secret(fixture_bin, delay_ms / 1000, False)
        if seen is not None:
            print(f"a SIGTERM did not end the REPL: delay_ms={delay_ms}",
                file=sys.stderr)
            print(seen[-600:].replace(b"hunter2", b"<secret>").decode(
                errors="replace"), file=sys.stderr)
            raise SystemExit(1)
    seen = sigterm_after_secret(fixture_bin, 0, True)
    if seen is not None:
        print("a SIGTERM at the prompt after a dialog did not end the REPL",
            file=sys.stderr)
        print(seen[-600:].replace(b"hunter2", b"<secret>").decode(
            errors="replace"), file=sys.stderr)
        raise SystemExit(1)


def check_sigterm_after_dialog_resume(fixture_bin):
    """A SIGTERM ends the REPL also in the last loop turn of a secret dialog
    after a stop, which puts back the old handlers, and a resume. The delays
    cover the end of the drop. Guard: the watch of signals after a resume."""
    if sigterm_after_resume_fails(fixture_bin):
        raise SystemExit(1)


def sigterm_after_resume_fails(fixture_bin):
    for delay_ms in range(80, 201, 4):
        seen = sigterm_after_job_stop(fixture_bin, delay_ms / 1000, False)
        if seen is not None:
            print(f"a SIGTERM after a dialog resume did not end the REPL "
                f"({job_kind()}): delay_ms={delay_ms}", file=sys.stderr)
            print_masked(seen)
            return True
    seen = sigterm_after_job_stop(fixture_bin, 0, True)
    if seen is not None:
        print("a SIGTERM at the prompt after a resumed dialog did not end "
            f"the REPL ({job_kind()})", file=sys.stderr)
        print_masked(seen)
        return True
    return False


# the screen after a stop can redraw the dialog many times, so the whole
# output shows where it stopped
def print_masked(seen):
    print(seen.replace(b"hunter2", b"<secret>").decode(errors="replace"),
        file=sys.stderr)


def key_ends_repl(fixture_bin, key):
    tester = start_tester(fixture_bin)
    try:
        tester.send_ctrl(key)
        end = time.monotonic() + 5
        while time.monotonic() < end and tester.child.isalive():
            tester._drain()
        if tester.child.isalive():
            fail(f"Ctrl-{key.upper()} at an empty prompt did not end the REPL",
                tester)
    finally:
        tester.close()


def check_ctrl_d_ends_repl(fixture_bin):
    """Ctrl-D at an empty prompt ends the REPL. Guard: request_end()."""
    key_ends_repl(fixture_bin, "d")


def check_ctrl_c_ends_repl(fixture_bin):
    """Ctrl-C at an empty prompt ends the REPL. Guard: request_end()."""
    key_ends_repl(fixture_bin, "c")


def check_plain_secret_stop(fixture_bin):
    """A stop and a continue ask again on a raw terminal. The keys typed
    before and during the stop are no part of the secret, and the question
    hides the keys again also when the stop set the echo on. Guards: the
    s.clear() of read_secret_keys, and the drop and the mode of
    ask_again()."""
    for echo_on in (False, True):
        child = pexpect.spawn(fixture_bin, ["--plain"], timeout=10,
            dimensions=(24, 80))
        try:
            child.expect_exact(b"test> ")
            child.sendline(b"secret")
            child.expect_exact(b"Secret: ")
            child.send(b"xy")
            # the question reads the keys before the stop, and no text shows it
            time.sleep(0.3)
            send_signal(child.pid, signal.SIGSTOP)
            wait_stopped(child.pid)
            if echo_on:
                mode = termios.tcgetattr(child.child_fd)
                mode[3] |= termios.ECHO | termios.ICANON
                termios.tcsetattr(child.child_fd, termios.TCSANOW, mode)
            child.send(b"ab")
            # the keys wait in the stopped terminal before the continue
            time.sleep(0.1)
            send_signal(child.pid, signal.SIGCONT)
            child.expect_exact(b"Secret: ")
            child.send(b"hunter2\r")
            child.expect_exact(b"secret: 7 bytes, matches")
            if b"hunter2" in child.before:
                fail_plain("the question showed the secret after a stop",
                    child)
            child.sendline(b"quit")
            child.expect_exact(b"Quit.")
            child.expect(pexpect.EOF)
        except (pexpect.TIMEOUT, pexpect.EOF) as error:
            fail_plain("plain REPL secret stop: " + type(error).__name__,
                child)
        finally:
            end_child(child)


def check_plain_secret_signals(fixture_bin):
    """SIGINT cancels the question and asks the command to stop. SIGTERM
    ends the process with the mode of the shell. Guards: the hand over of
    terminal_prompt, and shell_mode_on_signal of read_secret_keys."""
    child = pexpect.spawn(fixture_bin, ["--plain"], timeout=10,
        dimensions=(24, 80))
    try:
        child.expect_exact(b"test> ")
        child.sendline(b"secret")
        child.expect_exact(b"Secret: ")
        send_signal(child.pid, signal.SIGINT)
        child.expect_exact(b"secret: none, stop: yes")
        child.sendline(b"secret")
        child.expect_exact(b"Secret: ")
        send_signal(child.pid, signal.SIGTERM)
        child.expect(pexpect.EOF)
        mode = termios.tcgetattr(child.child_fd)
        if not mode[3] & termios.ECHO or not mode[3] & termios.ICANON:
            fail_plain("SIGTERM left the terminal with no echo", child)
    except (pexpect.TIMEOUT, pexpect.EOF) as error:
        fail_plain("plain REPL secret signals: " + type(error).__name__,
            child)
    finally:
        end_child(child)


def read_until(stream, text, timeout=10.0):
    data = b""
    deadline = time.monotonic() + timeout
    while text not in data:
        left = deadline - time.monotonic()
        if left <= 0 or not select.select([stream], [], [], left)[0]:
            break
        chunk = os.read(stream.fileno(), 4096)
        if not chunk:
            break
        data += chunk
    return data


def check_pipe_secret_signal(fixture_bin):
    """A signal in the middle of a piped secret loses no byte in both
    fronts, also on a pipe with O_NONBLOCK. SIGUSR1 of the fixture has no
    SA_RESTART. Guards: read_again in read_secret_line, in read_pipe_byte
    and in the loop of repl::run()."""
    for args, nonblock in (([], False), (["--plain"], False),
            (["--plain"], True)):
        read_end, write_end = os.pipe()
        os.set_blocking(read_end, not nonblock)
        proc = subprocess.Popen([fixture_bin] + args, stdin=read_end,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        os.close(read_end)
        try:
            os.write(write_end, b"secret\n")
            out = read_until(proc.stdout, b"Secret: ")
            os.write(write_end, b"hun")
            # the signal comes while the read of the secret waits
            time.sleep(0.2)
            proc.send_signal(signal.SIGUSR1)
            time.sleep(0.2)
            os.write(write_end, b"ter2\nquit\n")
            os.close(write_end)
            write_end = -1
            rest, _ = proc.communicate(timeout=10)
            out += rest
        finally:
            if write_end >= 0:
                os.close(write_end)
            if proc.poll() is None:
                proc.kill()
                proc.wait()
        if b"secret: 7 bytes, matches" not in out:
            print("a signal in a piped secret lost a byte: "
                + " ".join(args) + (" O_NONBLOCK" if nonblock else ""),
                file=sys.stderr)
            print(out.decode(errors="replace"), file=sys.stderr)
            raise SystemExit(1)


def check_pipe_line_ends(fixture_bin):
    """Each line end ends a piped statement in both fronts, so the secret
    behind it is no statement. Guards: the CR of read_pipe_line,
    drop_line_feed in both questions, and the dropped LF of repl::run()."""
    for args in ([], ["--plain"]):
        for text in (b"secret\nhunter2\nafter\n",
                b"secret\r\nhunter2\r\nafter\r\n",
                b"secret\rhunter2\nafter\r",
                b"ask\r\ny\r\nsecret\r\nhunter2\r\nafter\r\n"):
            out = subprocess.run([fixture_bin] + args, input=text,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                timeout=10).stdout
            if out.count(b"secret: 7 bytes, matches") != 1 \
                    or out.count(b"evaluated: ") != 1 \
                    or b"evaluated: after\n" not in out \
                    or out.count(b"Sure? ") != text.count(b"ask"):
                print("a line end of a pipe: " + " ".join(args)
                    + " " + repr(text), file=sys.stderr)
                print(out.decode(errors="replace"), file=sys.stderr)
                raise SystemExit(1)
        out = subprocess.run([fixture_bin] + args,
            input=b"incomplete\r\nmore\r\n", stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, timeout=10).stdout
        if b"evaluated: incomplete\nmore\n" not in out:
            print("a CR LF gave two lines: " + " ".join(args),
                file=sys.stderr)
            raise SystemExit(1)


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


def wait_stopped(pid):
    _, status = os.waitpid(pid, os.WUNTRACED)
    if not os.WIFSTOPPED(status):
        print("the fixture did not stop", file=sys.stderr)
        raise SystemExit(1)


def fail_plain(message, child):
    print(message, file=sys.stderr)
    print(child.before.decode(errors="replace"), file=sys.stderr)
    raise SystemExit(1)


def check_dialog_stop(fixture_bin):
    """A stop and a continue close the secret dialog, and the keys typed
    during the stop reach nothing. Guard: dialog_resumed of
    run_screen_dialog."""
    tester = start_tester(fixture_bin)
    try:
        wait_secret_dialog(tester, "secret")
        send_signal(tester.child.pid, signal.SIGSTOP)
        wait_stopped(tester.child.pid)
        tester.send_text("leaked\r")
        send_signal(tester.child.pid, signal.SIGCONT)
        if not wait_for(tester,
                lambda lines: any("secret: none" in line for line in lines)):
            fail("a stop and a continue left the dialog open", tester)
        check_no_leaked_key(tester, "secret")
    finally:
        tester.close()


def check_dialog_job_stop(fixture_bin):
    """SIGTSTP to the job of the dialog closes the dialog, because the stop
    shows the keys typed in it. The job control stops and continues the job.
    Guard: dialog_resumed of run_screen_dialog."""
    if dialog_job_stop_fails(fixture_bin):
        raise SystemExit(1)


def dialog_job_stop_fails(fixture_bin):
    # the job stays stopped for 1 s, so the keys come during the stop
    child = spawn_job(fixture_bin, 1000, (24, 80))
    job = None
    # the job control takes the terminal when it sees the stop, so only the
    # job in the list means that it did not see the stop
    groups = []
    try:
        child.expect_exact(b"test>")
        child.send(b"secret\r")
        child.expect_exact(b"Secret:")
        job = job_group(child, time.monotonic() + 5)
        if not valid_job_group(job, child):
            print(f"dialog job stop ({job_kind()}): no job group: {job}",
                file=sys.stderr)
            return True
        send_signal(job, signal.SIGTSTP, group=True)
        for _ in range(6):
            time.sleep(0.05)
            groups.append(terminal_group(child))
        child.send(b"leaked")
        child.expect_exact(b"secret: none")
        child.send(b"quit\r")
        child.expect_exact(b"Quit.")
        child.expect(pexpect.EOF)
        return False
    except (pexpect.TIMEOUT, pexpect.EOF) as error:
        if valid_job_group(job, child):
            print(f"terminal groups after the stop: {groups} job={job}",
                file=sys.stderr)
            print_job_state(job, child.pid, job_program())
            if job_kind() == "bash":
                print_after_sigchld(child, job, "bash")
        print(f"dialog job stop ({job_kind()}): {type(error).__name__}",
            file=sys.stderr)
        print(child.before.decode(errors="replace"), file=sys.stderr)
        return True
    finally:
        end_child(child)


def check_sigterm_ends_repl(fixture_bin):
    """SIGTERM ends the REPL, also when the evaluation asks after it and
    when a dialog is open, and it loses no output. Guards: loop_ended_ of
    post_and_wait and drain_output, and the Exit of the screen below in
    run_screen_dialog."""
    for command in ("slow secret", "secret"):
        tester = start_tester(fixture_bin)
        try:
            if command == "secret":
                wait_secret_dialog(tester, command)
            else:
                start_eval(tester, command)
            send_signal(tester.child.pid, signal.SIGTERM)
            try:
                tester.child.expect(pexpect.EOF, timeout=5)
            except pexpect.TIMEOUT:
                fail("SIGTERM did not end the REPL: " + command, tester)
            tester.child.close()
            if tester.child.exitstatus != 0:
                fail("SIGTERM broke the end of the REPL: " + command, tester)
            if b"secret: none" not in tester.child.before:
                fail("the last output is lost: " + command, tester)
        finally:
            tester.close()


def check_sigterm_then_enter(fixture_bin):
    """SIGTERM at an idle prompt ends the REPL also when an Enter comes
    right after it. The key thread can post the Enter after the loop took
    its exit. Guard: the FTXUI patch ftxui-signal-exit.patch."""
    for delay_ms in range(0, 31):
        tester = start_tester(fixture_bin)
        tester.child.delaybeforesend = None
        try:
            send_signal(tester.child.pid, signal.SIGTERM)
            time.sleep(delay_ms / 1000)
            try:
                tester.send_text("x\r")
            except OSError:
                pass
            expect_clean_end(tester, "a SIGTERM before an Enter: "
                f"delay_ms={delay_ms}")
        finally:
            tester.close()


def check_sigterm_and_stop(fixture_bin):
    """SIGTERM at an idle prompt ends the REPL also when a SIGTSTP comes in
    the same loop step, before or after it. The stop task of FTXUI installs
    the screen again. Guard: the FTXUI patch ftxui-signal-exit.patch."""
    for first, second in ((signal.SIGTERM, signal.SIGTSTP),
            (signal.SIGTSTP, signal.SIGTERM)):
        for delay_ms in range(0, 6):
            tester = start_tester(fixture_bin)
            try:
                send_signal(tester.child.pid, first)
                time.sleep(delay_ms / 1000)
                send_signal(tester.child.pid, second)
                expect_clean_end(tester, f"{first.name} then {second.name}: "
                    f"delay_ms={delay_ms}")
            finally:
                tester.close()


def expect_clean_end(tester, what):
    end = time.monotonic() + 3
    while time.monotonic() < end and tester.child.isalive():
        tester._drain()
    if tester.child.isalive():
        fail(what + ": the REPL did not end", tester)
    tester.child.close()
    if tester.child.exitstatus != 0:
        fail(f"{what}: the REPL ended with status {tester.child.exitstatus}"
            f", signal {tester.child.signalstatus}", tester)


def sighup_fails(fixture_bin, command, ready):
    """Gives the failure when a SIGHUP after @p command and the text @p ready
    does not give the terminal back or does not end the REPL by SIGHUP."""
    with tempfile.TemporaryDirectory(prefix="repl-sighup-") as folder:
        # sh keeps the pty mode, so the test reads it before the REPL starts
        child = pexpect.spawn("/bin/sh", ["-c", 'read go; exec "$0"',
            fixture_bin], timeout=10, dimensions=(24, 80), cwd=folder)
        try:
            before = termios.tcgetattr(child.child_fd)
            child.sendline(b"")
            child.expect_exact(b"test>")
            if termios.tcgetattr(child.child_fd)[3] & termios.ICANON:
                return "the screen did not set the raw mode"
            if command:
                child.send(command.encode() + b"\r")
                child.expect_exact(ready)
            send_signal(child.pid, signal.SIGHUP)
            child.expect(pexpect.EOF)
            after = termios.tcgetattr(child.child_fd)
            child.close()
            if after != before:
                return "the terminal mode differs from the mode before"
            if child.signalstatus != signal.SIGHUP:
                return (f"the REPL did not end by SIGHUP: status "
                    f"{child.exitstatus}, signal {child.signalstatus}")
            return None
        except (pexpect.TIMEOUT, pexpect.EOF) as error:
            return type(error).__name__ + ": " \
                + child.before.decode(errors="replace")
        finally:
            end_child(child)


def check_sighup_gives_terminal_back(fixture_bin):
    """SIGHUP gives the terminal back in its mode from before the start and
    ends the REPL by SIGHUP: at the prompt, in an evaluation and in the
    secret dialog. Guard: hangup_watch of run_interactive."""
    failed = False
    # the REPL shows the output of a command only at its end
    for command, ready in (("", b""), ("loop", b"evaluating"),
            ("secret", b"Secret:")):
        error = sighup_fails(fixture_bin, command, ready)
        if error:
            print(f"SIGHUP at '{command or 'the prompt'}': {error}",
                file=sys.stderr)
            failed = True
    if failed:
        raise SystemExit(1)


def ignored_sighup_fails(fixture_bin):
    """Gives the failure when a SIGHUP that was ignored before the start
    ends the REPL or changes the terminal mode."""
    with tempfile.TemporaryDirectory(prefix="repl-sighup-") as folder:
        # nohup ignores SIGHUP in the same way, and exec keeps it ignored
        child = pexpect.spawn("/bin/sh", ["-c",
            'trap "" HUP; read go; exec "$0"', fixture_bin], timeout=10,
            dimensions=(24, 80), cwd=folder)
        try:
            before = termios.tcgetattr(child.child_fd)
            child.sendline(b"")
            child.expect_exact(b"test>")
            send_signal(child.pid, signal.SIGHUP)
            child.send(b"check\r")
            child.expect_exact(b"stop: no")
            if termios.tcgetattr(child.child_fd)[3] & termios.ICANON:
                return "the screen mode ended after the SIGHUP"
            child.send(b"\x04")
            child.expect(pexpect.EOF)
            after = termios.tcgetattr(child.child_fd)
            child.close()
            if after != before:
                return "the terminal mode differs from the mode before"
            if child.signalstatus is not None or child.exitstatus != 0:
                return (f"the REPL did not end with exit code 0: status "
                    f"{child.exitstatus}, signal {child.signalstatus}")
            return None
        except (pexpect.TIMEOUT, pexpect.EOF) as error:
            return type(error).__name__ + ": " \
                + child.before.decode(errors="replace")
        finally:
            end_child(child)


def check_ignored_sighup_kept(fixture_bin):
    """A SIGHUP ignored before the start stays ignored while the screen runs.
    Guard: the SIG_IGN check of hangup_watch::watch."""
    error = ignored_sighup_fails(fixture_bin)
    if error:
        print(f"ignored SIGHUP: {error}", file=sys.stderr)
        raise SystemExit(1)


def spawn_with_mode(fixture_bin, folder, *args):
    """Starts the fixture on a pty, and gives it with the pty mode from
    before the start."""
    # sh keeps the pty mode, so the test reads it before the REPL starts
    child = pexpect.spawn("/bin/sh", ["-c", 'read go; exec "$@"', "sh",
        fixture_bin, *args], timeout=10, dimensions=(24, 80), cwd=folder)
    before = termios.tcgetattr(child.child_fd)
    child.sendline(b"")
    child.expect_exact(b"test>")
    return child, before


def wait_screen_end(child, seconds=5.0):
    """True when the pty is in the line mode again within @p seconds."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if termios.tcgetattr(child.child_fd)[3] & termios.ICANON:
            return True
        time.sleep(0.02)
    return False


def read_until_quiet(child, quiet=0.3, seconds=3.0):
    """What @p child shows until it shows nothing for @p quiet seconds, at
    most @p seconds."""
    seen = b""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        try:
            seen += child.read_nonblocking(65536, timeout=quiet)
        except (pexpect.TIMEOUT, pexpect.EOF):
            break
    return seen


# Line wrap on and cursor on: the modes that a TerminalOutput screen with no
# mouse changes. check_normal_end_modes ties them to the end of FTXUI.
SCREEN_MODES = (b"\x1b[?7h", b"\x1b[?25h")
STYLE_RESET = b"\x1b[0m"
# Not the default shape 1 of FTXUI, so only a kept answer gives it back.
REPORTED_SHAPE = 4
MODE_PATTERN = re.compile(rb"\x1b\[\?([0-9;]+)([hl])")
SHAPE_PATTERN = re.compile(rb"\x1b\[([0-9]+) q")


def shape_answer(shape):
    """The DECRQSS answer of a terminal with the cursor shape @p shape."""
    # FTXUI reads the shape as one byte minus '0', so 74 and -15 can come
    return b"\x1bP1$r" + bytes([ord("0") + shape]) + b" q\x1b\\"


def screen_end(shape):
    """The bytes that a second SIGHUP writes for the cursor shape @p shape."""
    return STYLE_RESET + b"".join(SCREEN_MODES) + b"\x1b[%d q" % shape


def mode_states(shown):
    """The last value, h or l, of each private mode that @p shown sets."""
    states = {}
    for numbers, value in MODE_PATTERN.findall(shown):
        for number in numbers.split(b";"):
            states[number] = value
    return states


def normal_end_fails(fixture_bin):
    """Gives the failure when the normal end of the REPL screen and of the
    secret dialog leaves another mode than SCREEN_MODES, or does not give
    back the reported cursor shape."""
    with tempfile.TemporaryDirectory(prefix="repl-sighup-") as folder:
        child, before = spawn_with_mode(fixture_bin, folder)
        try:
            shown = child.before + child.after
            # a real terminal answers the query of the install
            child.send(shape_answer(REPORTED_SHAPE))
            child.send(b"secret\r")
            shown += read_screen(child, 5, stop=b"Secret:")
            child.send(b"\x1b")
            shown += read_screen(child, 5, stop=b"secret: none")
            shown += read_until_quiet(child)
            child.send(b"\x04")
            end = read_screen_until_end(child, 5)
            end += read_screen(child, 1)
            shown += end
            if child.isalive():
                return "Ctrl-D did not end the REPL: " \
                    + end.decode(errors="replace")
            after = termios.tcgetattr(child.child_fd)
            child.close()
            if child.signalstatus is not None or child.exitstatus != 0:
                return (f"the REPL did not end with exit code 0: status "
                    f"{child.exitstatus}, signal {child.signalstatus}")
            if after != before:
                return "the terminal mode differs from the mode before"
            missing = [mode for mode in SCREEN_MODES if mode not in end]
            if missing:
                return f"the normal end has no {missing!r}: {end!r}"
            expected = mode_states(b"".join(SCREEN_MODES))
            states = mode_states(shown)
            if states != expected:
                return (f"the screens leave the modes {states!r}, the "
                    f"handler gives back {expected!r}")
            shapes = SHAPE_PATTERN.findall(shown)
            if not shapes or int(shapes[-1]) != REPORTED_SHAPE:
                return f"the normal end gives the cursor shape {shapes[-1:]!r}"
            return None
        except (pexpect.TIMEOUT, pexpect.EOF) as error:
            return type(error).__name__ + ": " \
                + child.before.decode(errors="replace")
        finally:
            end_child(child)


def check_normal_end_modes(fixture_bin):
    """The normal end of the REPL screen and of the secret dialog changes
    the same modes as SCREEN_MODES, so a second SIGHUP gives back each mode.
    Guard: TerminalOutput() and TrackMouse(false) of both screens."""
    error = normal_end_fails(fixture_bin)
    if error:
        print(f"normal end: {error}", file=sys.stderr)
        raise SystemExit(1)


def second_sighup_fails(fixture_bin, change_mode, shape):
    """Gives the failure when a second SIGHUP during a command that does not
    stop does not end the REPL by SIGHUP in 3 s with the mode from before
    and the end of the screen with the cursor shape @p shape. With
    @p change_mode, the test changes the mode before the second SIGHUP, so
    only the handler can give the mode back."""
    with tempfile.TemporaryDirectory(prefix="repl-sighup-") as folder:
        child, before = spawn_with_mode(fixture_bin, folder)
        try:
            # the handler must give back this shape, not a default one
            child.send(shape_answer(shape))
            child.send(b"spin\r")
            child.expect_exact(b"evaluating")
            send_signal(child.pid, signal.SIGHUP)
            if not wait_screen_end(child):
                return "the screen did not end after the first SIGHUP"
            if not child.isalive():
                return "the REPL ended before the second SIGHUP"
            # the end of the first screen must not count for the second one
            read_until_quiet(child)
            if change_mode:
                # two SIGHUPs in a row merge into one, so the screen cannot
                # stay raw for the second one
                mode = termios.tcgetattr(child.child_fd)
                mode[3] &= ~(termios.ICANON | termios.ECHO)
                termios.tcsetattr(child.child_fd, termios.TCSANOW, mode)
            send_signal(child.pid, signal.SIGHUP)
            # far below the 30 s bound of spin
            shown = read_screen_until_end(child, 3)
            shown += read_screen(child, 1)
            if child.isalive():
                return "the REPL did not end in 3 s: " \
                    + shown.decode(errors="replace")
            after = termios.tcgetattr(child.child_fd)
            child.close()
            if after != before:
                return "the terminal mode differs from the mode before"
            if screen_end(shape) not in shown:
                return f"no end of the screen after the second SIGHUP: " \
                    f"{shown!r}"
            if child.signalstatus != signal.SIGHUP:
                return (f"the REPL did not end by SIGHUP: status "
                    f"{child.exitstatus}, signal {child.signalstatus}")
            return None
        except (pexpect.TIMEOUT, pexpect.EOF) as error:
            return type(error).__name__ + ": " \
                + child.before.decode(errors="replace")
        finally:
            end_child(child)


def check_second_sighup_ends_repl(fixture_bin):
    """A second SIGHUP ends the REPL when the end of the screen waits for a
    command that does not read the stop request. Guard: the second SIGHUP
    in hangup_watch::on_hangup."""
    failed = False
    # two digits and a sign take the other ways of the shape bytes
    for change_mode, shape in ((False, REPORTED_SHAPE),
            (True, REPORTED_SHAPE), (False, 74), (False, -15)):
        error = second_sighup_fails(fixture_bin, change_mode, shape)
        if error:
            print(f"second SIGHUP"
                f"{' after a mode change' if change_mode else ''}"
                f", shape {shape}: {error}", file=sys.stderr)
            failed = True
    if failed:
        raise SystemExit(1)


def closed_terminal_fails(fixture_bin, after_end):
    """Gives the failure when a terminal that closes during a command that
    does not stop does not end the REPL by SIGHUP. With @p after_end, a
    SIGTERM ends the screen before, so the end waits for the command."""
    with tempfile.TemporaryDirectory(prefix="repl-sighup-") as folder:
        child, _ = spawn_with_mode(fixture_bin, folder)
        try:
            child.send(b"spin\r")
            child.expect_exact(b"evaluating")
            if after_end:
                send_signal(child.pid, signal.SIGTERM)
                if not wait_screen_end(child):
                    return "the screen did not end after the SIGTERM"
            # child.close() would send signals of its own
            null = os.open(os.devnull, os.O_RDWR)
            os.dup2(null, child.child_fd)
            os.close(null)
            # far below the 30 s bound of spin
            end = time.monotonic() + 10
            while child.isalive():
                if time.monotonic() > end:
                    return "the REPL did not end in 10 s"
                time.sleep(0.05)
            if child.signalstatus != signal.SIGHUP:
                return (f"the REPL did not end by SIGHUP: status "
                    f"{child.exitstatus}, signal {child.signalstatus}")
            return None
        except (pexpect.TIMEOUT, pexpect.EOF) as error:
            return type(error).__name__ + ": " \
                + child.before.decode(errors="replace")
        finally:
            end_child(child)


def check_closed_terminal_ends_repl(fixture_bin):
    """A closed terminal sends one SIGHUP and no second one. It ends the REPL
    also when a command does not read the stop request. Guard:
    hangup_watch::terminal_gone in the wait of run_interactive."""
    failed = False
    for after_end in (False, True):
        error = closed_terminal_fails(fixture_bin, after_end)
        if error:
            print(f"closed terminal"
                f"{' after the screen end' if after_end else ''}: {error}",
                file=sys.stderr)
            failed = True
    if failed:
        raise SystemExit(1)


def check_open_terminal_keeps_repl(fixture_bin):
    """One SIGHUP does not end the wait for a command when the terminal is
    open, also when typed text waits there. Guard: the event mask of
    hangup_watch::terminal_gone."""
    with tempfile.TemporaryDirectory(prefix="repl-sighup-") as folder:
        child, _ = spawn_with_mode(fixture_bin, folder)
        try:
            child.send(b"spin\r")
            child.expect_exact(b"evaluating")
            send_signal(child.pid, signal.SIGHUP)
            if not wait_screen_end(child):
                print("the screen did not end after the SIGHUP",
                    file=sys.stderr)
                raise SystemExit(1)
            child.send(b"typed\n")
            # longer than the 2 s between two checks of the terminal
            time.sleep(3)
            if not child.isalive():
                print("the REPL did not wait for the command at an open "
                    "terminal", file=sys.stderr)
                raise SystemExit(1)
        finally:
            end_child(child)


def host_hangup_fails(fixture_bin, after_end):
    """Gives the failure when a host SIGHUP handler does not run once after
    the screen ends, or when the second screen does not run. With
    @p after_end, a SIGTERM ends the first screen during a command that does
    not stop, and the SIGHUP comes after the end of the screen."""
    with tempfile.TemporaryDirectory(prefix="repl-sighup-") as folder:
        child, before = spawn_with_mode(fixture_bin, folder,
            "--host-hangup")
        try:
            if after_end:
                child.send(b"spin\r")
                child.expect_exact(b"evaluating")
                send_signal(child.pid, signal.SIGTERM)
                if not wait_screen_end(child):
                    return "the screen did not end after the SIGTERM"
            send_signal(child.pid, signal.SIGHUP)
            if after_end:
                # the SIGHUP must come while the end waits for spin
                time.sleep(0.3)
                with open(os.path.join(folder, "spin.gate"), "w"):
                    pass
            child.expect_exact(b"host hangups: ")
            first = child.readline().strip()
            if first != b"1, raw: no":
                return f"after the first screen: host hangups: {first}"
            if termios.tcgetattr(child.child_fd) != before:
                return "the terminal mode differs from the mode before"
            child.sendline(b"")
            child.expect_exact(b"test>")
            # Ctrl-A and Ctrl-K: a command that the end of the first screen
            # cut stays in the input line
            child.send(b"\x01\x0bcheck\r")
            child.expect_exact(b"stop: no")
            child.send(b"\x04")
            child.expect_exact(b"host hangups: ")
            second = child.readline().strip()
            if second != b"1, raw: no":
                return f"after the second screen: host hangups: {second}"
            child.expect(pexpect.EOF)
            after = termios.tcgetattr(child.child_fd)
            child.close()
            if after != before:
                return "the terminal mode differs from the mode before"
            if child.signalstatus is not None or child.exitstatus != 0:
                return (f"the REPL did not end with exit code 0: status "
                    f"{child.exitstatus}, signal {child.signalstatus}")
            return None
        except (pexpect.TIMEOUT, pexpect.EOF) as error:
            return type(error).__name__ + ": " \
                + child.before.decode(errors="replace")
        finally:
            end_child(child)


def check_host_hangup_handler(fixture_bin):
    """A host SIGHUP handler runs once, after the screen gave the terminal
    back. A SIGHUP after the end of the screen does not end the next screen.
    Guard: the restore in hangup_watch::pass_on, and the clear of
    hangup_exit after loop.Run()."""
    failed = False
    for after_end in (False, True):
        error = host_hangup_fails(fixture_bin, after_end)
        if error:
            print(f"host SIGHUP handler"
                f"{' after the screen end' if after_end else ''}: {error}",
                file=sys.stderr)
            failed = True
    if failed:
        raise SystemExit(1)


def check_secret_dialog_ctrl_d(fixture_bin):
    """Ctrl-D cancels the secret dialog, as in the legacy front. Guard: the
    CtrlD case of ask_secret_in_dialog."""
    tester = start_tester(fixture_bin)
    try:
        wait_secret_dialog(tester, "secret")
        tester.send_text("abc\x04")
        if not wait_for(tester,
                lambda lines: any("secret: none" in line for line in lines)):
            fail("Ctrl-D in the secret dialog did not cancel", tester)
    finally:
        tester.close()


def check_background_drop(fixture_bin):
    """A background process drops no key and says so. Guard: the
    in_foreground check of drop_unread_keys."""
    child = pexpect.spawn(fixture_bin, ["--background-drop"], timeout=10)
    try:
        child.expect_exact(b"the keys can stay")
    except (pexpect.TIMEOUT, pexpect.EOF) as error:
        print("background drop: " + type(error).__name__, file=sys.stderr)
        raise SystemExit(1)
    finally:
        end_child(child)


def check_dialog_keys(fixture_bin):
    """The keys of the two dialogs. Guards: pop_utf8_char in the secret
    dialog, the limit of the secret dialog, and the !closed check of
    run_screen_dialog, which keeps the Enter behind a y from the answer."""
    for command, keys, answer in (
            ("secret", "hunté\x7fer2\r", "secret: 7 bytes, matches"),
            ("secret", "x" * 4097 + "\r", "secret: none"),
            ("ask", "y\r", "answer: yes")):
        tester = start_tester(fixture_bin)
        try:
            tester.send(command)
            if not wait_for(tester, lambda lines: any(
                    "Secret:" in line or "[ Yes ]" in line for line in lines)):
                fail("the dialog of " + command + " did not appear", tester)
            tester.send_text(keys)
            if not wait_for(tester,
                    lambda lines: any(answer in line for line in lines)):
                fail("the dialog did not give '" + answer + "'", tester)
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
        end_child(child)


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
        end_child(child)


LONG_PROMPT = '[ "/home/user/grammars/expression.tgf" start ] test> '


def resize(tester, cols):
    tester.screen.resize(tester.rows, cols)
    tester.child.setwinsize(tester.rows, cols)


def wait_last_rows(tester, expected, message):
    """The last rows of the screen are the expected ones."""
    def shown(lines):
        rows = [unicodedata.normalize("NFC", line) for line in lines
            if line.strip()]
        return rows[-len(expected):] == expected
    if not wait_for(tester, shown):
        fail(message + ": the last rows are not " + repr(expected), tester)


def check_prompt_fits(fixture_bin):
    """The prompt gets shorter when the terminal changes its width, and the
    input stays on the row."""
    tester = start_tester(fixture_bin, f"--prompt '{LONG_PROMPT}'", cols=60)
    try:
        tester.send_text("first")
        for cols, row in (
                (60, LONG_PROMPT + "first"),
                (56, '[ "/home/user/.../expression.tgf" start ] test> first'),
                (40, '[ "...pression.tgf" start ] test> first'),
                (20, "...rt ] test> first"),
                (12, "test> first"),
                (8, "st> rst"),
                (60, LONG_PROMPT + "first")):
            resize(tester, cols)
            wait_last_rows(tester, [row], f"{cols} columns")
        # an input that is too wide scrolls behind the last word
        digits = "0123456789" * 4
        resize(tester, 20)
        tester.send_text(digits)
        wait_last_rows(tester, ["test> " + digits[-13:]], "a wide input")
    finally:
        tester.close()


def check_prompt_forms_fit(fixture_bin):
    """A Windows path, an empty path and a prompt with colors."""
    name = '[ "expression.tgf" start ]'
    for prompt, cols, row in (
            ('[ "C:\\grammars\\expression.tgf" start ] test> ', 45,
                '[ "...\\expression.tgf" start ] test> first'),
            ('[ "" start ] test> ', 20, "...rt ] test> first"),
            (f"\x1b[32m{name}\x1b[0m \x1b[1mtest>\x1b[0m ", 34,
                '[ "...on.tgf" start ] test> first'),
            (f"\x1b[32m{name}\x1b[0m \x1b[1mtest>\x1b[0m ", 20,
                "...rt ] test> first")):
        tester = start_tester(fixture_bin, f"--prompt '{prompt}'", cols=cols)
        try:
            tester.send_text("first")
            wait_last_rows(tester, [row], repr(prompt))
            if "\x1b" not in prompt:
                continue
            # the colors of the parts that stay do not change
            y = [i for i, line in enumerate(tester.render())
                if line.strip()][-1]
            cells = tester.screen.buffer[y]
            at = row.index("test>")
            if cells[at - 2].fg != "green" or cells[at].fg != "default" \
                    or not cells[at].bold:
                fail(f"{cols} columns: the prompt lost its colors", tester)
        finally:
            tester.close()


def check_unicode_prompt_fits(fixture_bin):
    """The width of a prompt counts columns: two for a wide character and
    none for a combining one."""
    prompt = '[ "/日本/e\u0301te\u0301/グラマー.tgf" start ] test> '
    tester = start_tester(fixture_bin, f"--prompt '{prompt}'", cols=60)
    try:
        tester.send_text("first")
        for cols, path in (
                (47, "/日本/\u00e9t\u00e9/グラマー.tgf"),
                (44, "/.../グラマー.tgf"),
                (40, "...グラマー.tgf"),
                (39, "...ラマー.tgf")):
            resize(tester, cols)
            wait_last_rows(tester, [f'[ "{path}" start ] test> first'],
                f"{cols} columns")
        # a wide input takes two columns for each character
        resize(tester, 47)
        tester.send_ctrl("u")
        tester.send_text("日本語")
        wait_last_rows(tester, ['[ "/.../グラマー.tgf" start ] test> 日本語'],
            "a wide input")
    finally:
        tester.close()


def check_continuation_fits(fixture_bin):
    """Each row of a continued input starts in the same column."""
    tester = start_tester(fixture_bin, f"--prompt '{LONG_PROMPT}'", cols=56)
    try:
        tester.send("incomplete")
        wait_for(tester, lambda lines: input_line(lines).endswith("...>"))
        tester.send_text("0123456789abc")
        wait_last_rows(tester, [
            '[ "/.../expression.tgf" start ] test> incomplete',
            " " * 33 + "...> 0123456789abc"], "a long prompt")
        tester.send_ctrl("c")  # a quit behind the first line does not end it
    finally:
        tester.close()
    tester = start_tester(fixture_bin,
        "--continuation 'a long continuation prompt> '", cols=30)
    try:
        tester.send("incomplete")
        wait_for(tester, lambda lines: input_line(lines).endswith("prompt>"))
        tester.send_text("next")
        wait_last_rows(tester, ["test> " + " " * 13 + "incomplete",
            "...nuation prompt> next"], "a long continuation prompt")
        tester.send_ctrl("c")  # a quit behind the first line does not end it
    finally:
        tester.close()


def check_invalid_utf8_prompt_fits(fixture_bin):
    """A byte that is no UTF-8 takes one column, so the input and the cursor
    stand where the prompt ends."""
    path = b'[ "/home/\xe3\x81a/x.tgf" start ] test> '
    for prompt, cols, row in (
            (path, 40, '[ "/home/\ufffd\ufffda/x.tgf" start ] test> first'),
            (path, 39, '[ "/.../x.tgf" start ] test> first'),
            (b"\xc3 \xf0\x9f test> ", 60,
                "\ufffd \ufffd\ufffd test> first"),
            (b"test> \xe3", 60, "test> \ufffdfirst")):
        tester = start_tester(fixture_bin,
            f"--prompt '{os.fsdecode(prompt)}'", cols=cols)
        try:
            tester.send_text("first")
            def shown(lines, row=row, cols=cols):
                rows = [unicodedata.normalize("NFC", line) for line in lines
                    if line.strip()]
                if rows[-1:] != [row]:
                    return False
                # behind the last column, pyte counts one column more
                return min(tester.screen.cursor.x, cols - 1) == len(row)
            if not wait_for(tester, shown):
                fail(f"{prompt!r}: the last row or the cursor is not "
                    + repr(row), tester)
        finally:
            tester.close()


def transcript(tester):
    """The rows that scrolled off the top, and then the screen."""
    return ["".join(line[x].data for x in range(tester.cols)).rstrip()
        for line in tester.screen.history.top] + tester.render()


def wait_transcript(tester, expected, message):
    """The expected rows stand one after the other, with no row between."""
    def shown(_):
        rows = transcript(tester)
        return any(rows[i:i + len(expected)] == expected
            for i in range(len(rows)))
    if not wait_for(tester, shown):
        fail(message + ": no rows " + repr(expected) + " in "
            + repr(transcript(tester)), tester)


def check_submitted_rows_fit(fixture_bin):
    """Each submitted row has the prompt of one limit, also when no draw
    comes between the keys and Enter."""
    first = '[ "/home/.../expression.tgf" start ] test> incomplete'
    rows = ['[ "/.../expression.tgf" start ] test> incomplete',
        " " * 33 + "...> 0123456789abc"]
    output = ["evaluated: incomplete", "0123456789abc"]
    for batches in (
            ("incomplete\r", "0123456789abc\r"),
            ("incomplete\r", "0123456789abc", "\r"),
            ("incomplete\r0123456789abc\r",)):
        tester = start_tester(fixture_bin, f"--prompt '{LONG_PROMPT}'",
            cols=56)
        try:
            for batch in batches:
                tester.send_text(batch)
                tester._stabilize(0.3)
            wait_transcript(tester, [first, *rows, *output,
                LONG_PROMPT.rstrip()], repr(batches))
            # Enter on the first row, which was not the row of the cursor
            tester.send_text("incomplete\r")
            tester._stabilize(0.3)
            tester.send_text("\x01x\r")
            wait_transcript(tester, [first,
                '[ "/home/.../expression.tgf" start ] test> xincomplete',
                " " * 38 + "...>", "evaluated: xincomplete", "",
                LONG_PROMPT.rstrip()], "a cursor on the first row")
            # The entry of the history has more rows than the last frame. The
            # second key moves the cursor to the first row of the newer entry.
            tester.send_text("\x1b[A" * 3 + "\r")
            wait_transcript(tester, ["evaluated: xincomplete", "", *rows,
                *output, LONG_PROMPT.rstrip()], "an entry of the history")
        finally:
            tester.close()


def check_submitted_rows_scroll(fixture_bin):
    """A row that wraps, and an input that is higher than the terminal."""
    tester = start_tester(fixture_bin, f"--prompt '{LONG_PROMPT}'", cols=20)
    try:
        tester.send_text("incomplete\r")
        tester._stabilize(0.3)
        tester.send_text("0123456789abcdefghi\r")
        wait_transcript(tester, ["...test> incomplete", "test> incomplete",
            " ...> 0123456789abcd", "efghi", "evaluated: incomplet", "e",
            "0123456789abcdefghi"], "a row that wraps")
    finally:
        tester.close()
    tester = start_tester(fixture_bin, cols=40, rows=4)
    try:
        for _ in range(5):
            tester.send_text("incomplete\r")
            tester._stabilize(0.3)
        tester.send_text("last\r")
        wait_transcript(tester, ["test> incomplete",
            *[" ...> incomplete"] * 4, " ...> last", "evaluated: incomplete",
            *["incomplete"] * 4, "last", "test>"], "an input of six rows")
    finally:
        tester.close()


def check_submitted_prompt_fits(fixture_bin):
    """The row above the output is one row, and a question stays whole."""
    tester = start_tester(fixture_bin, f"--prompt '{LONG_PROMPT}'", cols=56)
    row = '[ "/home/user/.../expression.tgf" start ] test> first'
    try:
        tester.send("first")
        if not wait_for(tester, lambda lines: "evaluated: first" in lines):
            fail("the input did not run", tester)
        lines = tester.render()
        if lines[lines.index("evaluated: first") - 1] != row:
            fail("the submitted input is not on one row", tester)
        tester.send("secret")
        if not wait_for(tester, lambda lines: any(
                "Secret:" in line for line in lines)):
            fail("the question is not whole", tester)
        tester.send_text("hunter2")
        if not wait_for(tester, lambda lines: any(
                "*******" in line for line in lines)):
            fail("the secret dialog shows no stars", tester)
        tester.send_text("\r")
        if not wait_for(tester, lambda lines: any(
                "secret: 7 bytes, matches" in line for line in lines)):
            fail("the program did not get the secret", tester)
        if any("hunter" in line for line in tester.render()):
            fail("the screen shows the secret", tester)
    finally:
        tester.close()


def size_at_cr(fixture_bin, value):
    """Runs the fixture with --size-at-cr, and with no value for None."""
    args = [] if value is None else [value]
    return subprocess.run([fixture_bin, "--size-at-cr", *args],
        stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT, timeout=60, check=False)


def can_change_size_at_cr(fixture_bin):
    """Whether the fixture gives a new terminal size after a CR."""
    probe = size_at_cr(fixture_bin, "20x12")
    if b"size at cr: bad value" in probe.stdout:
        raise SystemExit("the fixture refused the size 20x12")
    if b"size at cr: not here" not in probe.stdout:
        return True
    print("Enter after a resize: not checked, the fixture cannot change "
        "the terminal size")
    return False


def check_size_at_cr_bad_value(fixture_bin):
    """A size that does not parse ends the fixture with an error, so a
    typo in a check does not look like a platform with no resize."""
    # a field of the terminal size holds at most 65535
    for value in ("20", "20x", "20x12x", "0x12", "20x-1", "x12", "+20x12",
            "65536x12", "20x65536", "99999999999999999999x12", "", None):
        probe = size_at_cr(fixture_bin, value)
        # the fixture changes the size on Linux only
        if b"size at cr: not here" in probe.stdout \
                and not sys.platform.startswith("linux"):
            print("a bad size: not checked, the fixture cannot change "
                "the terminal size")
            return
        if probe.returncode != 2 or b"size at cr: bad value " \
                + (value or "").encode() not in probe.stdout:
            print(f"the size {value} gave rc={probe.returncode} "
                + repr(probe.stdout[-200:]), file=sys.stderr)
            raise SystemExit(1)
    probe = size_at_cr(fixture_bin, "65535x1")
    if b"size at cr: bad value" in probe.stdout:
        print("the fixture refused the size 65535x1", file=sys.stderr)
        raise SystemExit(1)


def grow_from_history(tester, rows):
    """Makes the screen higher, and moves rows back from its history, as
    many terminals do. pyte adds the new rows at the bottom."""
    screen = tester.screen
    old = screen.lines
    screen.resize(rows, screen.columns)
    pulled = min(rows - old, len(screen.history.top))
    back = [screen.history.top.pop() for _ in range(pulled)][::-1]
    lines = back + [screen.buffer[y] for y in range(old)]
    for y, line in enumerate(lines):
        screen.buffer[y] = line
    screen.cursor.y += pulled
    screen.dirty.update(range(rows))
    tester.rows = rows
    return pulled


def write_history(folder, rows):
    """A history file whose one entry has the rows."""
    path = os.path.join(folder, "history")
    with open(path, "w", encoding="utf-8") as history:
        history.write("\\n".join(rows) + "\n")
    return path


def check_enter_after_narrower_resize(fixture_bin):
    """Enter between a resize and the next draw prints the input at the new
    width, below the frame of the new width."""
    if not can_change_size_at_cr(fixture_bin):
        return
    # The fixture gives the new size from the read of the CR on, so the
    # loop handles Enter before it draws at the new size.
    tester = start_tester(fixture_bin, "--size-at-cr 20x12", cols=60,
        rows=12)
    text = "0123456789abcdefghijklmnopq"
    try:
        tester.send("first")
        if not wait_for(tester, lambda lines: "evaluated: first" in lines):
            fail("the input did not run", tester)
        tester.send_text(text)
        if not wait_for(tester, lambda lines: input_line(lines).endswith(
                text)):
            fail("the input does not show", tester)
        tester._stabilize(0.3)
        tester.send_text("\r")
        tester.screen.resize(12, 20)
        tester.cols = 20
        wait_transcript(tester, ["test> 0123456789abcd", "efghijklmnopq",
            "evaluated: 012345678", "9abcdefghijklmnopq", "test>"],
            "a narrower terminal")
    finally:
        tester.close()


def check_enter_after_higher_resize(fixture_bin):
    """Enter between a resize and the next draw keeps the rows that a higher
    terminal takes back from its history above an input that was higher
    than the terminal."""
    if not can_change_size_at_cr(fixture_bin):
        return
    rows = [f"row {i}" for i in range(1, 8)]
    with tempfile.TemporaryDirectory(prefix="repl-frame-") as folder:
        history = write_history(folder, rows)
        tester = start_tester(fixture_bin,
            f"--history {history} --size-at-cr 40x9", cwd=folder, cols=40,
            rows=5)
        try:
            for i in range(1, 5):
                tester.send(f"a{i}")
                if not wait_for(tester, lambda lines, i=i:
                        f"evaluated: a{i}" in lines):
                    fail(f"the input a{i} did not run", tester)
            tester.send_text("\x1b[1;5A")  # the first entry of the history
            if not wait_for(tester, lambda lines: input_line(lines).endswith(
                    "row 7")):
                fail("the entry of the history does not show", tester)
            tester._stabilize(0.3)
            tester.send_text("\r")
            if grow_from_history(tester, 9) != 4:
                fail("the history has fewer than 4 rows", tester)
            wait_transcript(tester, ["evaluated: a4", "test> row 1",
                *[" ...> " + row for row in rows[1:]], "evaluated: row 1",
                *rows[1:], "test>"], "a higher terminal")
        finally:
            tester.close()


def check_output_after_resize(fixture_bin):
    """The output of an evaluation that ends after a resize and before the
    next draw waits for the frame of the new size, so the prompt comes
    back below the output."""
    if not can_change_size_at_cr(fixture_bin):
        return
    # FTXUI draws the first frame of a narrower terminal at the top row
    tester = start_tester(fixture_bin, "--size-at-cr 20x12", cols=60,
        rows=12)
    try:
        tester.send("first")
        if not wait_for(tester, lambda lines: "evaluated: first" in lines):
            fail("the input did not run", tester)
        # the evaluation gives the fixture the size of 20 columns
        tester.send("narrow")
        wait_transcript(tester, ["narrow output", "test>"],
            "an output after a resize")
    finally:
        tester.close()


class OutputCapture:
    """Keeps the bytes of the REPL from the moment of its creation."""

    def __init__(self, tester):
        self.data = bytearray()
        self.next = tester.child.logfile_read
        tester.child.logfile_read = self

    def write(self, data):
        self.data += data
        self.next.write(data)

    def flush(self):
        self.next.flush()


def check_output_with_no_draw(fixture_bin):
    """The output of an input of several rows stands right below it, also
    when the evaluation ends before the next draw."""
    probe = subprocess.run([fixture_bin, "--hold-threads"],
        stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT, timeout=60, check=False)
    if b"hold threads: not here" in probe.stdout:
        print("output with no draw: not checked, the fixture cannot hold "
            "the start of a thread")
        return
    rows = ["first row", "second row", "third row"]
    with tempfile.TemporaryDirectory(prefix="repl-frame-") as folder:
        history = write_history(folder, rows)
        # Each new thread holds the loop, so the new worker ends the job
        # before the loop draws the spinner.
        tester = start_tester(fixture_bin,
            f"--hold-threads --history {history}", cwd=folder)
        try:
            tester.send_text("\x1b[A")
            if not wait_for(tester, lambda lines: input_line(lines).endswith(
                    "third row")):
                fail("the entry of the history does not show", tester)
            tester._stabilize(0.3)
            output = OutputCapture(tester)
            tester.send_text("\r")
            wait_transcript(tester, ["test> first row", " ...> second row",
                " ...> third row", "evaluated: first row", *rows[1:],
                "test>"], "an output with no draw")
            if b"evaluating" in output.data:
                fail("the spinner showed, so a draw came before the output",
                    tester)
        finally:
            tester.close()


# A failed check of these ends the run at once.
FIRST_CHECKS = (
    ("plain", check_plain_stop),
    ("plain", check_plain_error),
    ("plain", check_plain_secret_keys),
    ("plain", check_plain_secret_cr_lf),
    ("paste", check_paste_after_secret),
    ("paste", check_endless_keys),
    ("plain", check_plain_secret_stop),
    ("plain", check_plain_secret_signals),
    ("plain", check_pipe_secret_signal),
    ("plain", check_pipe_line_ends),
)

# Each of these runs, so a run shows all failures.
OTHER_CHECKS = (
    ("keys", check_keys_kept),
    ("keys", check_keys_before_secret_dropped),
    ("keys", check_queued_keys_dropped),
    ("keys", check_secret_with_no_pages),
    ("keys", check_keys_after_secret_dropped),
    ("dialog", check_dialog_stop),
    ("dialog", check_dialog_job_stop),
    ("sigterm", check_sigterm_ends_repl),
    ("sigterm", check_sigterm_then_enter),
    ("sigterm", check_sigterm_and_stop),
    ("sighup", check_sighup_gives_terminal_back),
    ("sighup", check_ignored_sighup_kept),
    ("sighup", check_second_sighup_ends_repl),
    ("sighup", check_closed_terminal_ends_repl),
    ("sighup", check_open_terminal_keeps_repl),
    ("sighup", check_normal_end_modes),
    ("sighup", check_host_hangup_handler),
    ("dialog", check_secret_dialog_ctrl_d),
    ("dialog", check_background_drop),
    ("sigterm_dialog_end", check_sigterm_near_dialog_end),
    ("sigterm_resume", check_sigterm_after_dialog_resume),
    ("dialog", check_ctrl_d_ends_repl),
    ("dialog", check_ctrl_c_ends_repl),
    ("dialog", check_dialog_keys),
    ("keys", check_line_typed_during_eval),
    ("keys", check_two_lines_typed_during_eval),
    ("keys", check_prompt_after_eval),
    ("keys", check_stop_keeps_keys),
    ("prompt", check_own_folder),
    ("prompt", check_end_closes_terminal),
    ("prompt", check_failed_start),
    ("prompt", check_prompt_fits),
    ("prompt", check_prompt_forms_fit),
    ("prompt", check_unicode_prompt_fits),
    ("prompt", check_continuation_fits),
    ("prompt", check_submitted_prompt_fits),
    ("prompt", check_invalid_utf8_prompt_fits),
    ("prompt", check_submitted_rows_fit),
    ("prompt", check_submitted_rows_scroll),
    ("frame", check_enter_after_narrower_resize),
    ("frame", check_enter_after_higher_resize),
    ("frame", check_output_with_no_draw),
    ("frame", check_output_after_resize),
    ("frame", check_size_at_cr_bad_value),
)

GROUPS = sorted({group for group, _ in FIRST_CHECKS + OTHER_CHECKS})


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("fixture_bin", nargs="?")
    # without the helper the dialog job checks use bash on each platform
    parser.add_argument("--job-helper", default=None)
    # ctest runs each group as its own test, so the groups run at once
    parser.add_argument("--group", choices=GROUPS, default=None)
    # the configure reads the groups here, so they exist one time only
    parser.add_argument("--list-groups", action="store_true")
    args = parser.parse_args()
    if args.list_groups:
        print("\n".join(GROUPS))
        return
    if args.fixture_bin is None:
        parser.error("the fixture program is missing")
    global JOB_HELPER
    JOB_HELPER = args.job_helper

    def selected(group):
        return args.group is None or args.group == group

    for group, check in FIRST_CHECKS:
        if selected(group):
            check(args.fixture_bin)

    failed = []
    for group, check in OTHER_CHECKS:
        if not selected(group):
            continue
        try:
            check(args.fixture_bin)
        except SystemExit:
            failed.append(check.__name__)
    if failed:
        print("failed: " + ", ".join(failed), file=sys.stderr)
        raise SystemExit(1)

    if selected("dialog"):
        check_session(args.fixture_bin)


def check_session(fixture_bin):
    """One REPL runs commands, dialogs, secrets and a stopped loop one after
    the other, and keeps its history."""
    tester = ReplTester(fixture_bin, "unused", prompt=b"test>")
    IoTrace(tester)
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
        # the Esc before gave the same line
        if not wait_for(tester, lambda lines: sum(
                "secret: none, stop: no" in line for line in lines) == 2):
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
