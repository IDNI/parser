#!/usr/bin/env python3
"""A shell with job control, and a helper with the job control of a shell,
see each stop of a program with two threads."""

import signal
import sys
import time

import pexpect

from test_repl_ftxui_async import (job_group, print_job_state, send_signal,
    valid_job_group)

BASH_MODES = ("raise-main", "raise-thread", "kill-main", "kill-thread",
    "catch-raise-thread", "catch-kill-thread")
HELPER_MODES = ("raise-main", "raise-thread", "kill-main", "kill-thread")
# the inherited SIGCHLD action of the test runner can hide a stop
SIGCHLD_FORMS = ("inherit", "reset")
LINE = ('set -m; "$0" "$1"; echo "stop seen" >&2; fg > /dev/null; '
    'echo "fg rc=$?" >&2')
RUN_SECONDS = 10
GROUP_SECONDS = 1
# above the run time, so a failed run still shows the stopped job
HELPER_BOUND_MS = "20000"
HELPER_PAUSE_MS = "200"


def reset_sigchld():
    signal.signal(signal.SIGCHLD, signal.SIG_DFL)


def action_name(action):
    if action == signal.SIG_IGN:
        return "SIG_IGN"
    if action == signal.SIG_DFL:
        return "SIG_DFL"
    if action is None:
        return "a handler not set by Python"
    return "a handler"


def left(end):
    return max(0.1, end - time.monotonic())


def print_inherited(name, child, end):
    """Prints the inherited line of the helper of run @p name. Gives True
    when the helper printed it before the probe started."""
    try:
        found = child.expect_exact([b"helper: inherited", b"probe ready"],
            timeout=left(end))
    except (pexpect.TIMEOUT, pexpect.EOF):
        print(f"{name}: no inherited line", file=sys.stderr)
        raise
    if found == 1:
        print(f"{name}: no inherited line", file=sys.stderr)
        return False
    child.expect_exact(b"\n", timeout=left(end))
    rest = child.before.decode(errors="replace").rstrip()
    print(f"{name}: helper: inherited{rest}", file=sys.stderr)
    return True


def kill_quietly(name, pid, group=False):
    """A cleanup that never raises, so one run cannot end the whole test."""
    try:
        send_signal(pid, signal.SIGKILL, group)
    except (ProcessLookupError, SystemExit) as error:
        print(f"{name}: no SIGKILL to {pid}: {error}", file=sys.stderr)


def stop_seen(name, program, args, texts, preexec_fn=None, inherited=False):
    print(f"{name}: start", file=sys.stderr)
    child = pexpect.spawn(program, args, timeout=RUN_SECONDS,
        preexec_fn=preexec_fn)
    start = time.monotonic()
    end = start + RUN_SECONDS
    job = None
    passed = False
    try:
        # a fast run can end before this read, so a missing group is no fault
        job = job_group(child, start + GROUP_SECONDS)
        # the CI log of a passed run shows the SIGCHLD action of the runner
        if not inherited or print_inherited(name, child, end):
            child.expect_exact(b"probe ready", timeout=left(end))
        for text in texts:
            child.expect_exact(text, timeout=left(end))
        passed = True
        return True
    except (pexpect.TIMEOUT, pexpect.EOF) as error:
        print(f"{name}: {type(error).__name__} job={job}", file=sys.stderr)
        print(child.before.decode(errors="replace"), file=sys.stderr)
        if not valid_job_group(job, child):
            print(f"{name}: no job group: {job}", file=sys.stderr)
        elif child.isalive():
            print_job_state(job, child.pid, program)
        return False
    finally:
        # the bound of a stop that is not seen; after a pass the job is gone
        if not passed and valid_job_group(job, child):
            kill_quietly(name, job, group=True)
        if child.isalive():
            kill_quietly(name, child.pid)
            child.wait()


def bash_seen(probe, form, mode):
    return stop_seen(f"bash {form} {mode}", "bash", ["-c", LINE, probe, mode],
        (b"stop seen", b"probe resumed", b"fg rc=0"),
        reset_sigchld if form == "reset" else None)


def helper_seen(helper, probe, form, mode):
    return stop_seen(f"helper {form} {mode}", helper,
        [f"--{form}-sigchld", HELPER_BOUND_MS, HELPER_PAUSE_MS, probe, mode],
        (b"helper: stop seen", b"probe resumed", b"helper: exit 0"),
        inherited=True)


def required(kind, form):
    # on macOS the helper with the inherited SIGCHLD only reports
    return sys.platform != "darwin" or (kind, form) == ("helper", "reset")


def main():
    probe, helper = sys.argv[1], sys.argv[2]
    # the inherit runs get this action
    print("test process SIGCHLD: "
        + action_name(signal.getsignal(signal.SIGCHLD)), file=sys.stderr)
    results = []
    # bash 3.2 -c with set -m does not see a stop of its child on macOS; the
    # helper modes check the kernel
    if sys.platform != "darwin":
        results += [("bash", form, mode, bash_seen(probe, form, mode))
            for form in SIGCHLD_FORMS for mode in BASH_MODES]
    results += [("helper", form, mode, helper_seen(helper, probe, form, mode))
        for form in SIGCHLD_FORMS for mode in HELPER_MODES]
    for kind, form, mode, seen in results:
        print(f"{kind} {form} {mode}: stop {'seen' if seen else 'not seen'}",
            file=sys.stderr)
    missing = [f"{kind} {form} {mode}" for kind, form, mode, seen in results
        if not seen and required(kind, form)]
    if missing:
        print("failed: " + ", ".join(missing), file=sys.stderr)
        raise SystemExit(1)


if __name__ == "__main__":
    main()
