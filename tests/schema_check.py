#!/usr/bin/env python3
# Validate real tgf JSON output against the AST schema or the whole API schema.
import json
import os
import select
import socket
import subprocess
import sys
import tempfile


def usage():
    print("usage: schema_check.py --ast <tgf> <fixture.tgf> "
          "<ast.schema.json>")
    print("       schema_check.py --api <tgf> <fixture.tgf> "
          "<tgf_api.schema.json> <report.schema.json> <ast.schema.json>")
    return 2


def load_schema(path):
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


def require_jsonschema():
    try:
        import jsonschema
        import referencing
    except ImportError:
        print("jsonschema module is not available")
        return None
    return jsonschema, referencing


def build_validator(jsonschema, referencing, api_path, ref_paths):
    api = load_schema(api_path)
    resources = []
    for path in ref_paths:
        schema = load_schema(path)
        resources.append((schema["$id"],
            referencing.Resource.from_contents(schema)))
    resources.append((api["$id"],
        referencing.Resource.from_contents(api)))
    registry = referencing.Registry().with_resources(resources)
    return jsonschema.Draft202012Validator(api, registry=registry)


def run_ast(tgf, fixture, schema_path):
    mods = require_jsonschema()
    if mods is None:
        return 77
    jsonschema, _ = mods
    schema = load_schema(schema_path)

    proc = subprocess.run([tgf, fixture, "parse", "--json", "-e", "12"],
        capture_output=True, text=True)
    if proc.returncode != 0:
        print("tgf parse failed with code %d" % proc.returncode)
        print(proc.stdout)
        print(proc.stderr)
        return 1
    lines = [l for l in proc.stdout.strip().splitlines() if l]
    if not lines:
        print("tgf wrote no response line")
        return 1
    response = json.loads(lines[-1])
    tree = response.get("result", {}).get("tree")
    if tree is None:
        print("tgf response has no result.tree")
        print(lines[-1])
        return 1

    # Wrap the bare node in a document so the schema $ref resolves.
    jsonschema.validate(instance={"ast": tree}, schema=schema)
    print("ast schema check: %s validates" % fixture)
    return 0


def validate_line(validator, line, label):
    try:
        instance = json.loads(line)
    except ValueError as exc:
        print("api schema check: %s is not JSON: %s" % (label, exc))
        return False
    errors = sorted(validator.iter_errors(instance),
        key=lambda e: list(e.path))
    if not errors:
        return True
    print("api schema check: %s does not validate" % label)
    print("  instance: %s" % line[:400])
    for err in errors[:3]:
        print("  %s: %s" % (list(err.path), err.message))
    return False


def run_oneshot(tgf, validator, args, label):
    proc = subprocess.run([tgf] + args, capture_output=True, text=True)
    ok = True
    lines = [l for l in proc.stdout.splitlines() if l.strip()]
    if not lines:
        print("api schema check: %s wrote no response line" % label)
        return False
    for line in lines:
        if not validate_line(validator, line, "oneshot " + label):
            ok = False
    return ok


def run_repl(tgf, fixture, validator, requests):
    cmd = [tgf]
    if fixture is not None:
        cmd.append(fixture)
    cmd += ["repl", "--json"]
    proc = subprocess.Popen(cmd,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL, text=True, bufsize=1)
    ok = True
    responses = []
    hello = proc.stdout.readline()
    if not validate_line(validator, hello, "hello"):
        ok = False
    for label, request, check_request in requests:
        line = request if isinstance(request, str) \
            else json.dumps(request)
        if check_request and not validate_line(validator, line,
                "request " + label):
            ok = False
        proc.stdin.write(line + "\n")
        proc.stdin.flush()
        response = proc.stdout.readline()
        responses.append(response)
        if not validate_line(validator, response,
                "response " + label):
            ok = False
    proc.stdin.close()
    try:
        proc.wait(timeout=30)
    except subprocess.TimeoutExpired:
        proc.kill()
        print("api schema check: tgf repl did not exit")
        ok = False
    return ok, responses


def check_report_sample(jsonschema, report_path):
    """Validate the report that json::print writes for an info message
    with the value 0: the node has no value field."""
    sample = ('{"nodes":[{"tag":32771,"message":"Count.","key":"parse",'
        '"value":120,"attrs":[],"children":[{"tag":32768,'
        '"message":"Info.","key":"child","attrs":[]}]}]}')
    validator = jsonschema.Draft202012Validator(load_schema(report_path))
    return validate_line(validator, sample, "report of an info message")


def check_serve_event_samples(validator):
    samples = [
        ("first-line-timeout", {
            "t": "2026-01-01T00:00:00.000Z", "dir": "event",
            "event": "first-line-timeout", "kind": "tcp",
            "session": "0" * 32 }),
        ("child-exit", {
            "t": "2026-01-01T00:00:00.000Z", "dir": "event",
            "event": "child-exit", "session": "0" * 32, "exit": 0 }),
        ("dropped-buffer-lines", {
            "t": "2026-01-01T00:00:00.000Z", "dir": "event",
            "event": "dropped-buffer-lines", "session": "0" * 32,
            "count": 1 }),
    ]
    return all(validate_line(validator, json.dumps(value),
        "serve sample " + kind) for kind, value in samples)


class line_reader:
    """The lines of a pipe, each within a timeout. select() sees only the
    pipe, so the reader keeps the lines that a read took ahead itself."""

    def __init__(self, stream):
        self.fd = stream.fileno()
        self.rest = b""

    def line_within(self, timeout):
        while b"\n" not in self.rest:
            ready, _, _ = select.select([self.fd], [], [], timeout)
            if not ready:
                return None
            chunk = os.read(self.fd, 65536)
            if not chunk:
                break
            self.rest += chunk
        line, sep, self.rest = self.rest.partition(b"\n")
        return (line + sep).decode("utf-8") or None


def run_serve(tgf, validator):
    """Validate the stdout lines of serve --json: listening, events and
    the session log copies of --debug-sessions."""
    proc = subprocess.Popen([tgf, "serve", "--json", "-p", "0", "--no-log",
        "--debug-sessions"],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        bufsize=1)
    ok = True
    out = line_reader(proc.stdout)
    try:
        line = out.line_within(30)
        if not line:
            # a build without serve has no server to check
            if proc.poll() is not None and "not built" in \
                    proc.stderr.read():
                return True
            print("api schema check: serve wrote no listening line")
            return False
        ok &= validate_line(validator, line, "serve listening")
        port = json.loads(line)["listening"]["port"]
        with socket.create_connection(("127.0.0.1", port), 30) as s:
            s.sendall(b'{"cmd":"new"}\n')
            s.makefile("r").readline()
        seen = set()
        while "detach" not in seen:
            line = out.line_within(30)
            if not line:
                print("api schema check: serve lines up to detach"
                    " missing, seen: %s" % (", ".join(sorted(
                        str(k) for k in seen)) or "none"))
                return False
            value = json.loads(line)
            kind = value.get("event", value.get("dir"))
            seen.add(kind)
            ok &= validate_line(validator, line, "serve " + str(kind))
        for kind in ("new", "in", "out"):
            if kind not in seen:
                print("api schema check: serve wrote no %s line" % kind)
                ok = False
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            proc.kill()
    return ok


def check_bundle_requests(tgf, fixture, validator, fixture_source):
    """A load with a source bundle validates and loads. The schema and the
    server refuse a member that is no string and a bad logical name."""
    source = '@use "lib/extra.tgf".\n' + fixture_source
    good = {"id": 1, "cmd": "load", "name": "g.tgf", "source": source,
        "sources": {"lib/extra.tgf": "extra => 'x'.\n"}}
    bad = [
        ("sources member not a string", {"lib.tgf": 1}),
        ("sources empty name", {"": "x => 'x'.\n"}),
        ("sources absolute name", {"/etc/lib.tgf": "x => 'x'.\n"}),
        ("sources drive name", {"C:lib.tgf": "x => 'x'.\n"}),
        ("sources NUL in name", {"a\u0000b.tgf": "x => 'x'.\n"}),
    ]
    ok = True
    requests = [("load sources", good, True)]
    for i, (label, sources) in enumerate(bad):
        request = {"id": 2 + i, "cmd": "load", "name": "g.tgf",
            "source": fixture_source, "sources": sources}
        if validator.is_valid(request):
            print("api schema check: the schema accepts " + label)
            ok = False
        requests.append((label, request, False))
    repl_ok, responses = run_repl(tgf, fixture, validator, requests)
    ok &= repl_ok
    if repl_ok:
        first = json.loads(responses[0])
        if first.get("status") != "ok" or \
                not first.get("result", {}).get("loaded"):
            print("api schema check: a load with sources does not load")
            print("  " + responses[0][:400])
            ok = False
        for (label, _), line in zip(bad, responses[1:]):
            if json.loads(line).get("status") != "error":
                print("api schema check: the server accepts " + label)
                ok = False
    return ok


def run_api(tgf, fixture, api_path, report_path, ast_path):
    mods = require_jsonschema()
    if mods is None:
        return 77
    jsonschema, referencing = mods
    validator = build_validator(jsonschema, referencing, api_path,
        [report_path, ast_path])

    with tempfile.TemporaryDirectory() as tmp:
        input_path = os.path.join(tmp, "input.txt")
        with open(input_path, "w", encoding="utf-8") as f:
            f.write("12")
        gen_dir = os.path.join(tmp, "gen")
        with open(fixture, "r", encoding="utf-8") as f:
            fixture_source = f.read()

        requests = [
            ("eval", {"id": 1, "cmd": "eval", "src": "version"}, True),
            ("parse", {"id": 2, "cmd": "parse", "input": "12"}, True),
            ("parse_file", {"id": 3, "cmd": "parse_file",
                "file": input_path}, True),
            ("grammar", {"id": 4, "cmd": "grammar"}, True),
            ("igrammar", {"id": 5,
                "cmd": "igrammar"}, True),
            ("start", {"id": 6, "cmd": "start", "symbol": "start"},
                True),
            ("unreachable", {"id": 7, "cmd": "unreachable"}, True),
            ("reload", {"id": 8, "cmd": "reload"}, True),
            ("load", {"id": 9, "cmd": "load", "file": fixture}, True),
            ("help", {"id": 10, "cmd": "help"}, True),
            ("version", {"id": 11, "cmd": "version"}, True),
            ("license", {"id": 12, "cmd": "license"}, True),
            ("clear", {"id": 13, "cmd": "clear"}, True),
            ("get all", {"id": 14, "cmd": "get"}, True),
            ("get one", {"id": 15, "cmd": "get",
                "option": "trim"}, True),
            ("set", {"id": 16, "cmd": "set", "option": "trim",
                "value": ["a", "b"]}, True),
            ("toggle", {"id": 17, "cmd": "toggle",
                "option": "print-ambiguity"}, True),
            ("enable", {"id": 18, "cmd": "enable",
                "option": "print-ambiguity"}, True),
            ("disable", {"id": 19, "cmd": "disable",
                "option": "print-ambiguity"}, True),
            ("add", {"id": 20, "cmd": "add", "option": "trim",
                "value": ["c"]}, True),
            ("del", {"id": 21, "cmd": "del",
                "option": "trim", "value": ["c"]}, True),
            ("get start", {"id": 26, "cmd": "get",
                "option": "start"}, True),
            ("set start", {"id": 27, "cmd": "set", "option": "start",
                "value": "start"}, True),
            ("hello", {"id": 28, "cmd": "hello"}, True),
            ("load source", {"id": 29, "cmd": "load",
                "name": "g.tgf", "source": fixture_source}, True),
            ("reload source", {"id": 30, "cmd": "reload"}, True),
            ("first sets off", {"id": 34, "cmd": "set",
                "option": "first-sets", "value": False}, True),
            ("parse legacy", {"id": 35, "cmd": "parse",
                "input": "12"}, True),
            ("first sets on", {"id": 36, "cmd": "set",
                "option": "first-sets", "value": True}, True),
            ("error before command", {"id": 22, "cmd": "bogus"},
                False),
            ("old name parse file", {"id": 31, "cmd": "parse file",
                "file": input_path}, False),
            ("old name internal-grammar", {"id": 32,
                "cmd": "internal-grammar"}, False),
            ("old name delete", {"id": 33, "cmd": "delete",
                "option": "trim", "value": ["c"]}, False),
            ("error in command", {"id": 23, "cmd": "parse",
                "input": "!"}, True),
            ("incomplete", {"id": 24, "cmd": "eval", "src": "set"},
                True),
            ("invalid json", "{ not json", False),
            ("quit", {"id": 25, "cmd": "quit"}, True),
        ]

        ok, _ = run_repl(tgf, fixture, validator, requests)

        # the top status of an eval response is quit when a statement
        # quits, even when an earlier statement errored
        quit_request = [("eval quit", {"id": 1, "cmd": "eval",
            "src": "parse ! . quit"}, True)]
        quit_ok, quit_responses = run_repl(tgf, fixture, validator,
            quit_request)
        if quit_ok:
            response = json.loads(quit_responses[-1])
            if response.get("status") != "quit":
                print("api schema check: eval quit top status is "
                      "not quit")
                quit_ok = False
        ok &= quit_ok

        # a run with no grammar: hello.grammar is null, and a command
        # that needs productions reports the no-grammar error
        no_grammar_requests = [
            ("no grammar get", {"id": 1, "cmd": "get",
                "option": "status"}, True),
            ("no grammar parse", {"id": 2, "cmd": "parse",
                "input": "1"}, True),
            ("no grammar set start", {"id": 3, "cmd": "set",
                "option": "start", "value": "start"}, True),
            ("no grammar get start", {"id": 4, "cmd": "get",
                "option": "start"}, True),
            ("no grammar start", {"id": 8, "cmd": "start"}, True),
            ("no grammar load", {"id": 5, "cmd": "load",
                "file": fixture}, True),
            ("no grammar parse ok", {"id": 6, "cmd": "parse",
                "input": "12"}, True),
            ("no grammar quit", {"id": 7, "cmd": "quit"}, True),
        ]
        ng_ok, _ = run_repl(tgf, None, validator, no_grammar_requests)
        ok &= ng_ok

        ok &= run_oneshot(tgf, validator,
            [fixture, "parse", "--json", "-e", "12"], "parse")
        ok &= run_oneshot(tgf, validator,
            [fixture, "parse", "--json", "--first-sets", "false", "-e", "12"],
            "parse --first-sets false")
        ok &= run_oneshot(tgf, validator,
            [fixture, "parse", "--json", "--grammar", "--measure",
             "-e", "12"], "parse --grammar --measure")
        ok &= run_oneshot(tgf, validator,
            [fixture, "grammar", "--json", "--nullable"], "grammar")
        ok &= run_oneshot(tgf, validator,
            [fixture, "gen", "--json", "--name", "schema_check",
             "--header-only", "false", "--output-dir", gen_dir], "gen")
        test_path = os.path.join(tmp, "fixture.tgf.test")
        with open(test_path, "w", encoding="utf-8") as f:
            f.write('start : "12", "1", ~"x".\nstart : "x".\n')
        ok &= run_oneshot(tgf, validator,
            [fixture, "test", "--json", test_path], "test")
        ok &= check_bundle_requests(tgf, fixture, validator, fixture_source)
        ok &= check_report_sample(jsonschema, report_path)
        ok &= check_serve_event_samples(validator)
        ok &= run_serve(tgf, validator)

    if not ok:
        print("api schema check: FAILED")
        return 1
    print("api schema check: %s validates" % fixture)
    return 0


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ("--ast", "--api"):
        return usage()
    if sys.argv[1] == "--ast":
        if len(sys.argv) != 5:
            return usage()
        return run_ast(sys.argv[2], sys.argv[3], sys.argv[4])
    if len(sys.argv) != 7:
        return usage()
    return run_api(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5],
        sys.argv[6])


if __name__ == "__main__":
    sys.exit(main())
