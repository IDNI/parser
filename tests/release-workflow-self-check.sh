#!/bin/bash
# Check that a release tag points to the source commit that built its packages.
# This script reads the workflows and does not create a release.

# With the argument ci-runs, check when Test Release starts, and that the
# nightly packages only a commit whose newest full run passed.
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKFLOW="${SCRIPT_DIR}/../.github/workflows/release-packages.yml"
TEST_WORKFLOW="${SCRIPT_DIR}/../.github/workflows/test-release.yml"
NIGHTLY_WORKFLOW="${SCRIPT_DIR}/../.github/workflows/nightly-packages.yml"

fail() { echo "release-workflow self-check: $*" >&2; exit 1; }

# Prints the lines of one job of the workflow $2, by default the test workflow.
workflow_job() {
	awk -v want="$1" '
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ { job = $1; sub(/:$/, "", job); next }
		/^[^ #]/ { job = "" }
		job == want
	' "${2:-$TEST_WORKFLOW}"
}

# Prints the lines of the step named $2 of the job text $1, with no comment
# and no empty line.
job_step() {
	awk -v want="      - name: $2" '
		/^      - / { in_step = ($0 == want) }
		/^    [^ ]/ { in_step = 0 }
		in_step && !/^[[:space:]]*(#.*)?$/
	' <<<"$1"
}

# Prints the lines of the top level key $1 of the test workflow, with no
# comment and no empty line.
workflow_key() {
	awk -v want="$1:" '
		/^[^ #]/ { found = ($1 == want) }
		found && !/^[[:space:]]*(#.*)?$/
	' "$TEST_WORKFLOW"
}

# Runs the nightly gate with a fake gh. $1 names the case, $2 is pass or stop,
# and each other argument is a run "event status result", the newest first.
gate_case() {
	local name="$1" want="$2" got=stop
	shift 2
	: > "$tmp/runs"
	[ $# -eq 0 ] || printf '%s\n' "$@" > "$tmp/runs"
	if PATH="$tmp/bin:$PATH" GATE_TMP="$tmp" REPOSITORY=own/repo SHA=abc123 \
		"$BASH" -e "$tmp/gate" > "$tmp/out" 2>&1; then got=pass; fi
	[ ! -e "$tmp/bad-call" ] || fail "nightly gate, $name: $(cat "$tmp/bad-call")"
	[ "$got" = "$want" ] || fail "nightly gate, $name: $got, not $want: $(cat "$tmp/out")"
}

check_ci_runs() {
	local text want
	[ -f "$TEST_WORKFLOW" ] || fail "missing $TEST_WORKFLOW"
	[ -f "$NIGHTLY_WORKFLOW" ] || fail "missing $NIGHTLY_WORKFLOW"
	want='on:
  push:
    branches: [ "master", "devel", "devel-*" ]
  pull_request:
    types: [ opened ]
  workflow_dispatch:'
	text="$(workflow_key on)"
	[ "$text" = "$want" ] || fail "Test Release has other triggers: $text"
	want='concurrency:
  group: ${{ github.workflow }}-${{ github.ref }}
  cancel-in-progress: true'
	text="$(workflow_key concurrency)"
	[ "$text" = "$want" ] || fail "a run by hand and a push run of a branch need one group: $text"
	text="$(grep -nE '(outputs\.|^ +)lower([^a-z_-]|$)' "$TEST_WORKFLOW")"
	[ -z "$text" ] || fail "a job of Test Release reads lower: $text"
	# Each job needs the guard, so a condition there can skip all tests.
	text="$(workflow_job guard)"
	[ -n "$text" ] || fail "no job guard in $TEST_WORKFLOW"
	! grep -qE '^    if:' <<<"$text" || fail "the guard has a condition"

	tmp="$(mktemp -d "${TMPDIR:-/tmp}/ci-runs.XXXXXX")" || fail "cannot make a folder"
	trap 'rm -rf "$tmp"' EXIT
	mkdir "$tmp/bin" || fail "cannot make a folder"
	job_step "$(workflow_job check_tests "$NIGHTLY_WORKFLOW")" \
		"Read the Test Release result for this commit" \
		| awk 'run { sub(/^          /, ""); print } /^        run: \|$/ { run = 1 }' > "$tmp/gate"
	[ -s "$tmp/gate" ] || fail "no nightly gate in $NIGHTLY_WORKFLOW"
	# Without jq, the fake prints the lines that the query must give.
	cat > "$tmp/bin/gh" <<'EOF'
#!/bin/bash
url="repos/own/repo/actions/workflows/test-release.yml/runs?head_sha=abc123&per_page=100"
if [ "$#" != 4 ] || [ "$1 $2 $3" != "api $url --jq" ]; then
	echo "unknown call: $*" > "$GATE_TMP/bad-call"
	exit 1
fi
if command -v jq >/dev/null 2>&1; then
	json='' n=100
	while read -r event status result; do
		[ -z "$result" ] || result="\"$result\""
		# The oldest run comes first, so the order of the answer does not help.
		json="{\"run_number\":$((n -= 1)),\"event\":\"$event\",\"status\":\"$status\",\"conclusion\":${result:-null}}${json:+,$json}"
	done < "$GATE_TMP/runs"
	printf '{"workflow_runs":[%s]}' "$json" | jq -r "$4" | tr -d '\r' || exit 1
else
	tr ' ' '\t' < "$GATE_TMP/runs"
fi
[ ! -e "$GATE_TMP/fault" ] || exit 1
EOF
	chmod +x "$tmp/bin/gh"
	gate_case "a passed push run" pass "push completed success"
	gate_case "a passed run by hand" pass "workflow_dispatch completed success" "push completed failure"
	gate_case "a failed newest run" stop "push completed failure" "workflow_dispatch completed success"
	gate_case "a cancelled newest run" stop "push completed cancelled" "push completed success"
	gate_case "only a pull request run" stop "pull_request completed success"
	gate_case "a pull request run above a failed run" stop "pull_request completed success" "push completed failure"
	gate_case "a run that is not complete" pass "push in_progress" "push completed success"
	gate_case "no run" stop
	: > "$tmp/fault"
	gate_case "a fault of gh" stop "push completed success"
	echo "release-workflow self-check: the CI runs passed" >&2
	exit 0
}

if [ "${1:-}" = ci-runs ]; then
	check_ci_runs
elif [ $# -ne 0 ]; then
	fail "unknown argument '$1'"
fi

[ -f "$WORKFLOW" ] || fail "missing $WORKFLOW"

grep -q 'uses: softprops/action-gh-release@' "$WORKFLOW" \
	|| fail "the publish job no longer uses softprops/action-gh-release"

# The value must be exactly the building commit, not a branch name.
grep -qE 'target_commitish:[[:space:]]*"?\$\{\{ github\.sha \}\}"?[[:space:]]*$' \
	"$WORKFLOW" \
	|| fail "gh-release must set target_commitish to \${{ github.sha }}"

echo "release-workflow self-check passed" >&2
exit 0
