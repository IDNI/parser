#!/bin/bash
# Check that a release tag points to the source commit that built its packages.
# With the argument ccache-base, check instead that each CI test build gives
# ccache the build folder as base, so the store sub-builds reuse its objects.
# This script reads the workflows and does not create a release.

# With the argument ci-runs, check when Test Release starts, and that the
# nightly packages only a commit whose newest full run passed. Check also that
# a run by hand writes its commit status.
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKFLOW="${SCRIPT_DIR}/../.github/workflows/release-packages.yml"
TEST_WORKFLOW="${SCRIPT_DIR}/../.github/workflows/test-release.yml"
NIGHTLY_WORKFLOW="${SCRIPT_DIR}/../.github/workflows/nightly-packages.yml"
DOCKERFILE="${SCRIPT_DIR}/../Dockerfile"
# A preset run of a job, also with the preset in a job variable.
PRESET_RUN='\./dev preset ([^ $]+|\$\{\{ env\.[A-Z_]+ \}\}) run( |$)'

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

# Prints the shell script of the step named $2 of the job text $1.
step_script() {
	job_step "$1" "$2" \
		| awk 'run { sub(/^          /, ""); print } /^        run: \|$/ { run = 1 }'
}

# Prints the permissions of the job text $1, with no comment.
job_permissions() {
	awk '
		/^    permissions:/ { p = 1; next }
		/^    [^ ]/ { p = 0 }
		{ sub(/[[:space:]]+#.*/, "") }
		p && !/^[[:space:]]*(#.*)?$/
	' <<<"$1"
}

# Prints each line, with its number, of the file $1 that gives the right to
# write commit statuses. A comment gives no right.
status_write_lines() {
	sed 's/[[:space:]]#.*//' "$1" \
		| grep -nE "write-all|statuses[\"']?[[:space:]]*:[[:space:]]*[\"']?write" \
		| grep -vE '^[0-9]+:[[:space:]]*#'
}

# Prints a line "job" for each job of the test workflow, and a line "job need"
# for each job that it needs.
job_needs() {
	awk '
		/^[^ #]/ { in_jobs = ($1 == "jobs:"); in_list = 0 }
		!in_jobs || /^[[:space:]]*(#.*)?$/ { next }
		{ sub(/[[:space:]]#.*/, "") }
		/^  [^ ]/ { job = $1; sub(/:.*/, "", job); in_list = 0; print job; next }
		/^    [^ ]/ { in_list = 0 }
		/^    needs:/ {
			in_list = 1; sub(/^    needs:/, ""); gsub(/[][,]/, " ")
			for (i = 1; i <= NF; i++) print job, $i
			next
		}
		in_list && /^      - / { print job, $2 }
	' "$TEST_WORKFLOW"
}

# Prints each line of a shell script of the job text $1 that has a workflow
# expression. GitHub puts its value into the script text, so it can run as code.
run_expressions() {
	awk '
		{ match($0, /^ */) }
		in_run && NF && RLENGTH <= indent { in_run = 0 }
		/^ *(- )?["\047]?run["\047]?[[:space:]]*:/ {
			in_run = 1; indent = index($0, "run") - 1
			if (substr($0, indent, 1) ~ /["\047]/) indent--
		}
		in_run && /[$][{][{]/
	' <<<"$1"
}

# Prints each job of the test workflow that does not need the guard, also not
# through another job.
jobs_without_guard() {
	job_needs | awk '
		NF == 1 { job[++n] = $1; next }
		{ from[++m] = $1; to[m] = $2 }
		END {
			ok["guard"] = 1
			for (more = 1; more; ) {
				more = 0
				for (i = 1; i <= m; i++)
					if (ok[to[i]] && !ok[from[i]]) ok[from[i]] = more = 1
			}
			for (i = 1; i <= n; i++) if (!ok[job[i]]) print job[i]
		}
	'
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

# Runs the script $1 of a status job with a fake gh. $2 is the state and $3 the
# description that it must write. Each other argument is a "job result".
status_case() {
	local script="$1" state="$2" description="$3" json='' job result want
	shift 3
	while read -r job result; do
		[ -n "$job" ] || continue
		json+="${json:+,}\"$job\":{\"result\":\"$result\",\"outputs\":{\"allowed\":\"true\"}}"
	done <<<"$(printf '%s\n' "$@")"
	want="$(printf '%s\n' api --silent repos/own/repo/statuses/abc123 -f "state=$state" \
		-f "context=Test Release (by hand)" -f target_url=https://run/1 -f "description=$description")"
	rm -f "$tmp/call"
	PATH="$tmp/status-bin:$PATH" GATE_TMP="$tmp" REPOSITORY=own/repo SHA=abc123 \
		RUN_URL=https://run/1 RESULTS="{$json}" RUN_CANCELLED="${RUN_CANCELLED:-}" \
		"$BASH" -e "$script" > "$tmp/out" 2>&1 \
		|| fail "the status step stops for $state ($*): $(cat "$tmp/out")"
	[ "$(cat "$tmp/call")" = "$want" ] \
		|| fail "the status step writes another status for $state ($*): $(cat "$tmp/call")"
	: > "$tmp/status-fault"
	! PATH="$tmp/status-bin:$PATH" GATE_TMP="$tmp" REPOSITORY=own/repo SHA=abc123 \
		RUN_URL=https://run/1 RESULTS="{$json}" RUN_CANCELLED="${RUN_CANCELLED:-}" \
		"$BASH" -e "$script" > "$tmp/out" 2>&1 \
		|| fail "the status step for $state passes after a fault of gh"
	rm "$tmp/status-fault"
}

# A check of a job shows on a pull request only after an event of a push or a
# pull request. So a run by hand writes a commit status.
check_manual_status() {
	local job text step line want needs
	needs="$(job_needs)"
	printf '%s\n' '    permissions:' '      statuses: read' '      contents: read # statuses: write' \
		'    # statuses: write' > "$tmp/rights.yml"
	text="$(status_write_lines "$tmp/rights.yml")"
	[ -z "$text" ] || fail "statuses: read or a comment counts as statuses: write: $text"
	[ "$(job_permissions "$(cat "$tmp/rights.yml")")" = "$(printf '%s\n' '      statuses: read' '      contents: read')" ] \
		|| fail "a comment counts as a right: $(job_permissions "$(cat "$tmp/rights.yml")")"
	printf '%s\n' '      statuses: write # the status' "      \"statuses\": 'write'" > "$tmp/rights.yml"
	[ "$(status_write_lines "$tmp/rights.yml" | grep -c .)" -eq 2 ] \
		|| fail "statuses: write with a comment or quotes does not count"
	text="$(status_write_lines "$TEST_WORKFLOW")"
	[ "$(grep -c . <<<"$text")" -eq 2 ] \
		|| fail "only status-start and status-result can have statuses: write: $text"
	for job in status-start status-result; do
		text="$(workflow_job "$job")"
		[ -n "$text" ] || fail "no job $job in $TEST_WORKFLOW"
		[ "$(job_permissions "$text")" = '      statuses: write' ] \
			|| fail "$job has other rights than statuses: write"
		! grep -qE '^[[:space:]]+(- )?uses:' <<<"$text" || fail "$job uses an action"
		want="    if: github.event_name == 'workflow_dispatch'" step="Write the pending status"
		if [ "$job" = status-result ]; then
			want="    if: always() && github.event_name == 'workflow_dispatch'" step="Write the result status"
		fi
		[ "$(grep -E '^    if:' <<<"$text")" = "$want" ] || fail "$job has another condition than:$want"
		for line in 'SHA: ${{ github.sha }}' 'REPOSITORY: ${{ github.repository }}' \
				'RUN_URL: ${{ github.server_url }}/${{ github.repository }}/actions/runs/${{ github.run_id }}'; do
			grep -qxF "          $line" <<<"$(job_step "$text" "$step")" || fail "$job does not set $line"
		done
		step_script "$text" "$step" > "$tmp/$job"
		[ -s "$tmp/$job" ] || fail "$job has no step '$step'"
	done
	grep -qxF '          RESULTS: ${{ toJSON(needs) }}' <<<"$text" \
		|| fail "status-result does not read the results of its needs"
	# A skipped job can follow a cancel, so the result step reads the cancel.
	want="$(printf '%s\n' '      - name: Note a cancel of the run' '        if: cancelled()' \
		'        run: echo "RUN_CANCELLED=true" >> "$GITHUB_ENV"')"
	[ "$(job_step "$text" "Note a cancel of the run")" = "$want" ] \
		|| fail "status-result does not note a cancel of the run"
	grep -qxF '        if: always()' <<<"$(job_step "$text" "Write the result status")" \
		|| fail "the result step of status-result does not run after a cancel"
	[ "$(grep -E '^      - name: ' <<<"$text" | head -n 1)" = '      - name: Note a cancel of the run' ] \
		|| fail "status-result notes the cancel after another step"
	want="$(grep -vE ' |^status-result$' <<<"$needs" | LC_ALL=C sort)"
	text="$(sed -n 's/^status-result //p' <<<"$needs" | LC_ALL=C sort)"
	[ "$text" = "$want" ] || fail "status-result must need each other job. Expected:"$'\n'"$want"$'\n'"Got:"$'\n'"$text"
	text="$(grep -E '^status-start | status-start$' <<<"$needs")"
	[ "$text" = "status-result status-start" ] \
		|| fail "status-start waits for a job, or a test job waits for it: $text"

	mkdir "$tmp/status-bin" || fail "cannot make a folder"
	cat > "$tmp/status-bin/gh" <<'EOF'
#!/bin/bash
printf '%s\n' "$@" > "$GATE_TMP/call"
[ ! -e "$GATE_TMP/status-fault" ]
EOF
	chmod +x "$tmp/status-bin/gh"
	status_case "$tmp/status-start" pending "The run started."
	if ! command -v jq >/dev/null 2>&1; then
		echo "release-workflow self-check: no jq, the result status did not run" >&2
		return
	fi
	# A native jq under Git Bash writes CRLF.
	printf '#!/bin/bash\nset -o pipefail\n"%s" "$@" | tr -d "\\r"\n' "$(command -v jq)" > "$tmp/status-bin/jq"
	chmod +x "$tmp/status-bin/jq"
	job="$tmp/status-result"
	status_case "$job" success "Each job passed or was skipped." "guard success" "linux success"
	status_case "$job" success "Each job passed or was skipped." "guard success" "linux skipped"
	status_case "$job" failure "Not passed: linux" "guard success" "linux failure" "wasm skipped"
	status_case "$job" failure "Not passed: linux" "guard success" "linux cancelled"
	status_case "$job" failure "Not passed: wasm, linux" "wasm cancelled" "guard success" "linux failure"
	RUN_CANCELLED=true status_case "$job" failure "The run was cancelled." "guard success" "linux skipped"
	RUN_CANCELLED=true status_case "$job" failure "Not passed: linux" "guard success" "linux cancelled"
	want="Not passed: job-1"
	set -- "job-1 failure"
	for line in {2..30}; do
		want+=", job-$line"
		set -- "$@" "job-$line failure"
	done
	status_case "$job" failure "${want:0:140}" "$@"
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
	[ "$(job_permissions "$text")" = '      contents: read' ] \
		|| fail "the guard has other rights than contents: read"
	# The status must not wait for the guard.
	text="$(jobs_without_guard | grep -vx status-start)"
	[ -z "$text" ] || fail "these jobs do not wait for the guard: $(echo $text)"
	for want in guard status-start status-result check_tests; do
		text="$(workflow_job "$want" "$([ "$want" != check_tests ] || echo "$NIGHTLY_WORKFLOW")")"
		[ -n "$text" ] || fail "no job $want"
		text="$(run_expressions "$text")"
		[ -z "$text" ] || fail "a shell script of $want has an expression: $text"
	done

	tmp="$(mktemp -d "${TMPDIR:-/tmp}/ci-runs.XXXXXX")" || fail "cannot make a folder"
	trap 'rm -rf "$tmp"' EXIT
	mkdir "$tmp/bin" || fail "cannot make a folder"
	step_script "$(workflow_job check_tests "$NIGHTLY_WORKFLOW")" \
		"Read the Test Release result for this commit" > "$tmp/gate"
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
	check_manual_status
	echo "release-workflow self-check: the CI runs passed" >&2
	exit 0
}

# Prints the name of each job of the test workflow that runs a preset and has
# no CCACHE_BASEDIR of the build folder.
jobs_without_base() {
	PRESET_RUN="$PRESET_RUN" awk '
		BEGIN { run = ENVIRON["PRESET_RUN"] }
		/^  [A-Za-z0-9_-]+:[[:space:]]*$/ {
			if (job != "" && tests && !base) print job
			job = $1; sub(/:$/, "", job); tests = 0; base = 0
			next
		}
		$0 ~ run { tests = 1 }
		/^      CCACHE_BASEDIR: \$\{\{ github\.workspace \}\}\/build[[:space:]]*$/ {
			base = 1
		}
		END { if (job != "" && tests && !base) print job }
	' "$TEST_WORKFLOW"
}

# Prints the name of each Windows job of the test workflow that runs a preset
# and has no CCACHE_NOHASHDIR. cl and clang-cl else hash the working folder.
windows_jobs_without_nohashdir() {
	PRESET_RUN="$PRESET_RUN" awk '
		BEGIN { run = ENVIRON["PRESET_RUN"] }
		/^  [A-Za-z0-9_-]+:[[:space:]]*$/ {
			if (job ~ /^windows-/ && tests && !nohash) print job
			job = $1; sub(/:$/, "", job); tests = 0; nohash = 0
			next
		}
		$0 ~ run { tests = 1 }
		/^      CCACHE_NOHASHDIR: 1[[:space:]]*$/ { nohash = 1 }
		END { if (job ~ /^windows-/ && tests && !nohash) print job }
	' "$TEST_WORKFLOW"
}

check_ccache_base() {
	[ -f "$TEST_WORKFLOW" ] || fail "missing $TEST_WORKFLOW"
	[ -f "$DOCKERFILE" ] || fail "missing $DOCKERFILE"
	local missing count
	missing="$(jobs_without_base)"
	[ -z "$missing" ] || fail "these test jobs set no CCACHE_BASEDIR of" \
		"\${{ github.workspace }}/build: $(echo $missing)"
	missing="$(windows_jobs_without_nohashdir)"
	[ -z "$missing" ] || fail "these Windows test jobs set no" \
		"CCACHE_NOHASHDIR: 1: $(echo $missing)"
	count="$(grep -cE "^      CCACHE_NOHASHDIR: 1[[:space:]]*$" "$TEST_WORKFLOW")"
	[ "$count" -ge 2 ] || fail "found $count CCACHE_NOHASHDIR lines, expected 2 or more"
	count="$(grep -cE "$PRESET_RUN" "$TEST_WORKFLOW")"
	[ "$count" -ge 4 ] || fail "found $count tests preset runs, expected 4 or more"
	# The Linux test jobs build the stage linux of the Dockerfile in /parser.
	awk '
		/^FROM / { stage = ($0 ~ / AS linux[[:space:]]*$/) }
		stage && /CCACHE_BASEDIR=\/parser\/build([[:space:]]|$)/ { found = 1 }
		END { exit !found }
	' "$DOCKERFILE" \
		|| fail "the Dockerfile stage linux sets no CCACHE_BASEDIR=/parser/build"
	echo "release-workflow self-check: ccache base folders passed" >&2
	exit 0
}

if [ "${1:-}" = ccache-base ]; then
	check_ccache_base
elif [ "${1:-}" = ci-runs ]; then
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
