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

import pexpect

from test_repl_ftxui import ReplTester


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


def start_tester(fixture_bin, mode="unused", cwd=None):
    tester = ReplTester(fixture_bin, mode, prompt=b"test>", cwd=cwd)
    IoTrace(tester)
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
        if child.isalive():
            child.kill(9)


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
            if child.isalive():
                child.kill(9)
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
        if child.isalive():
            child.kill(9)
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
                if child.isalive():
                    child.kill(9)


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
        if child.isalive():
            child.kill(9)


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
        if child.isalive():
            child.kill(9)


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
            if child.isalive():
                child.kill(9)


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
        if child.isalive():
            child.kill(9)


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
        if child.isalive():
            child.kill(9)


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
            if child.isalive():
                child.kill(9)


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
            if child.isalive():
                child.kill(9)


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
            if child.isalive():
                child.kill(9)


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
            if child.isalive():
                child.kill(9)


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
            if child.isalive():
                child.kill(9)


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
        if child.isalive():
            child.kill(9)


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
