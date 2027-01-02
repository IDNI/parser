#!/bin/bash
# Check that a release tag points to the source commit that built its packages.
# This script reads the workflows and does not create a release.

# With the argument ccache-base, check instead that each CI test build gives
# ccache the build folder as base, so the store sub-builds reuse its objects.

# With the argument tool-cache, check the Docker layer caches of the workflows.

# With the argument host-tgf, check that the host tgf job and the cl test job
# resolve the same host tgf package. Check also that only the cl test job and
# its script job turn on the measures in the SDK of sdk_consumer_no_net.

# With the argument host-tgf, check also that only the cl test job builds the
# SDK with tgf as its main build.

# With the arguments script-job <ctest> <build folder>, check that each test
# runs in exactly one of the two jobs with the cl preset, on x86_64 and arm64.

# With the argument wasm-websocket, check that the browser job runs the real
# WebSocket test with the output of both wasm builds, and that no skip passes.

# With the argument ci-runs, check when Test Release starts, and that the
# nightly packages only a commit whose newest full run passed. Check also that
# a run by hand writes its commit status.
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# Sets the paths of the checked files below the folder $1. A fixture gives a
# changed copy of the files.
repo_paths() {
	REPO_DIR="$1"
	WORKFLOW_DIR="${REPO_DIR}/.github/workflows"
	WORKFLOW="${WORKFLOW_DIR}/release-packages.yml"
	TEST_WORKFLOW="${WORKFLOW_DIR}/test-release.yml"
	NIGHTLY_WORKFLOW="${WORKFLOW_DIR}/nightly-packages.yml"
	LOGIN_ACTION="${REPO_DIR}/.github/actions/tool-cache-login/action.yml"
	DOCKERFILE="${REPO_DIR}/Dockerfile"
	TESTS_CMAKE="${REPO_DIR}/tests/CMakeLists.txt"
	PRESETS="${REPO_DIR}/CMakePresets.json"
	MAIN_CMAKE="${REPO_DIR}/CMakeLists.txt"
	# A fixture changes a file, so no text of another folder stays.
	JOBS_READ='' JOB_KEYS=() JOB_TEXTS=()
}
repo_paths "${SCRIPT_DIR}/.."
# A test run of a job, also with the preset in a job variable.
PRESET_RUN='(\./dev preset ([^ $]+|\$\{\{ env\.[A-Z_]+ \}\}) run|ctest --preset ([^ $]+|\$\{\{ env\.[A-Z_]+ \}\}))( |$)'

fail() { echo "release-workflow self-check: $*" >&2; exit 1; }

# A process start takes about 0.06 s on a Windows runner. A reader that takes
# "-v name" first starts none. It sets the variable, so the caller needs no
# subshell. With no "-v", it prints its text. The name has no "_" first.
give() {
	if [ -n "$1" ]; then printf -v "$1" '%s' "$2"
	elif [ -n "$2" ]; then printf '%s\n' "$2"
	fi
}

# Sets TEXT_LINES to the lines of the text $1, with no empty line. Only a CR at
# the end of a line goes away, so a check still finds one inside a line.
split_lines() {
	local IFS=$'\n' _text="$1"
	if [[ "$_text" == *$'\r'* ]]; then
		_text=${_text//$'\r\n'/$IFS}
		_text="${_text%$'\r'}"
	fi
	set -f
	TEXT_LINES=($_text)
	set +f
}

# Succeeds for an empty line, a line of spaces and a line with only a comment.
no_content() {
	local _text="${1#"${1%%[![:space:]]*}"}"
	[[ -z "$_text" || "$_text" == '#'* ]]
}

# Succeeds when the text $1 has the line $2.
has_line() { [[ $'\n'"$1"$'\n' == *$'\n'"$2"$'\n'* ]]; }

# Prints the lines of the text $2 that match the regular expression $1.
matching_lines() {
	local _to='' _out='' _line
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	split_lines "$2"
	for _line in ${TEXT_LINES[@]+"${TEXT_LINES[@]}"}; do
		if [[ $_line =~ $1 ]]; then _out+=$'\n'"$_line"; fi
	done
	give "$_to" "${_out#$'\n'}"
}

# Prints the lines of the text $2 that do not match the regular expression $1.
other_lines() {
	local _to='' _out='' _line
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	split_lines "$2"
	for _line in ${TEXT_LINES[@]+"${TEXT_LINES[@]}"}; do
		if ! [[ $_line =~ $1 ]]; then _out+=$'\n'"$_line"; fi
	done
	give "$_to" "${_out#$'\n'}"
}

JOB_HEADER='^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$'
# Reads each job of the workflow $1 into JOB_TEXTS, one time for each file.
read_jobs() {
	local _line _in='' _n="${#JOB_KEYS[@]}"
	[[ "$JOBS_READ" != *"|$1|"* ]] || return 0
	JOBS_READ+="|$1|"
	while IFS= read -r _line || [ -n "$_line" ]; do
		_line="${_line%$'\r'}"
		if [[ "$_line" == '  '[!\ ]* && $_line =~ $JOB_HEADER ]]; then
			_line="${_line#  }" _in=1 _n="${#JOB_KEYS[@]}"
			JOB_KEYS[_n]="$1|${_line%%:*}" JOB_TEXTS[_n]=''
		elif [[ "$_line" == [!\ \#]* ]]; then _in=''
		elif [ -n "$_in" ]; then JOB_TEXTS[_n]+="$_line"$'\n'
		fi
	done < "$1"
}

# Prints the lines of one job of the workflow $2, by default the test workflow.
workflow_job() {
	local _to='' _out='' _file _i
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	_file="${2:-$TEST_WORKFLOW}"
	read_jobs "$_file"
	for ((_i = 0; _i < ${#JOB_KEYS[@]}; _i++)); do
		[ "${JOB_KEYS[_i]}" != "$_file|$1" ] || _out+="${JOB_TEXTS[_i]}"
	done
	while [[ "$_out" == *$'\n' ]]; do _out="${_out%$'\n'}"; done
	give "$_to" "$_out"
}

# Prints the lines of the step named $2 of the job text $1, with no comment
# and no empty line.
job_step() {
	local _to='' _out='' _in='' _line
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	split_lines "$1"
	for _line in ${TEXT_LINES[@]+"${TEXT_LINES[@]}"}; do
		case "$_line" in
		"      - name: $2") _in=1 ;;
		'      - '* | '    '[!\ ]*) _in='' ;;
		esac
		[ -z "$_in" ] || no_content "$_line" || _out+=$'\n'"$_line"
	done
	give "$_to" "${_out#$'\n'}"
}

# Prints the lines of the top level key $1 of the test workflow, with no
# comment and no empty line.
workflow_key() {
	local _to='' _out='' _in='' _line
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	while IFS= read -r _line || [ -n "$_line" ]; do
		_line="${_line%$'\r'}"
		if [[ "$_line" == [!\ \#]* ]]; then
			_in=''
			[ "${_line%%[[:space:]]*}" != "$1:" ] || _in=1
		fi
		[ -z "$_in" ] || no_content "$_line" || _out+=$'\n'"$_line"
	done < "$TEST_WORKFLOW"
	give "$_to" "${_out#$'\n'}"
}

# Prints the shell script of the step named $2 of the job text $1.
step_script() {
	local _to='' _out='' _run='' _line _step
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	# job_step has an own _line, so the value needs another name.
	job_step -v _step "$1" "$2"
	split_lines "$_step"
	for _line in ${TEXT_LINES[@]+"${TEXT_LINES[@]}"}; do
		[ -z "$_run" ] || _out+=$'\n'"${_line#          }"
		[ "$_line" != '        run: |' ] || _run=1
	done
	give "$_to" "${_out#$'\n'}"
}

# Prints the permissions of the job text $1, with no comment.
job_permissions() {
	local _to='' _out='' _in='' _line
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	split_lines "$1"
	for _line in ${TEXT_LINES[@]+"${TEXT_LINES[@]}"}; do
		case "$_line" in
		'    permissions:'*) _in=1; continue ;;
		'    '[!\ ]*) _in='' ;;
		esac
		[ -n "$_in" ] || continue
		if [[ "$_line" == *[[:space:]]'#'* ]]; then
			_line="${_line%%[[:space:]]#*}"
			_line="${_line%"${_line##*[![:space:]]}"}"
		fi
		no_content "$_line" || _out+=$'\n'"$_line"
	done
	give "$_to" "${_out#$'\n'}"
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
	local _to='' _out='' _jobs='' _list='' _job='' _line _need IFS=$' \t\n'
	[ "${1:-}" != -v ] || { _to="$2"; shift 2; }
	set -f
	while IFS= read -r _line || [ -n "$_line" ]; do
		_line="${_line%$'\r'}"
		if [[ "$_line" == [!\ \#]* ]]; then
			_jobs='' _list=''
			[ "${_line%%[[:space:]]*}" != jobs: ] || _jobs=1
		fi
		[ -n "$_jobs" ] && ! no_content "$_line" || continue
		_line="${_line%%[[:space:]]#*}"
		case "$_line" in
		'  '[!\ ]*)
			_line="${_line#  }" _list=''
			_job="${_line%%[[:space:]:]*}"
			_out+=$'\n'"$_job" ;;
		'    needs:'*)
			_line="${_line#    needs:}" _list=1
			for _need in ${_line//[],[]/ }; do _out+=$'\n'"$_job $_need"; done ;;
		'    '[!\ ]*) _list='' ;;
		'      - '*)
			[ -n "$_list" ] || continue
			_line="${_line#      - }"
			for _need in $_line; do _out+=$'\n'"$_job $_need"; break; done ;;
		esac
	done < "$TEST_WORKFLOW"
	set +f
	give "$_to" "${_out#$'\n'}"
}

# Prints each line of a shell script of the job text $1 that has a workflow
# expression. GitHub puts its value into the script text, so it can run as code.
run_expressions() {
	local _to='' _out='' _run='' _indent=0 _line _space
	local _key="^ *(- )?[\"']?run[\"']?[[:space:]]*:"
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	split_lines "$1"
	for _line in ${TEXT_LINES[@]+"${TEXT_LINES[@]}"}; do
		[[ "$_line" == *[![:space:]]* ]] || continue
		_space="${_line%%[! ]*}"
		[ "${#_space}" -gt "$_indent" ] || _run=''
		if [[ $_line =~ $_key ]]; then
			_space="${_line%%run*}" _run=1
			_indent="${#_space}"
			[[ "$_space" != *[\"\'] ]] || _indent=$((_indent - 1))
		fi
		[[ -z "$_run" || "$_line" != *'${{'* ]] || _out+=$'\n'"$_line"
	done
	give "$_to" "${_out#$'\n'}"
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
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ {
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
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ {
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
	# The Linux test jobs build these stages of the Dockerfile in /parser.
	local stage
	for stage in linux linux-asan; do
		docker_stage "$stage" | grep -qE '^ENV .*CCACHE_BASEDIR=/parser/build( |$)' \
			|| fail "the Dockerfile stage $stage sets no CCACHE_BASEDIR=/parser/build"
	done
	echo "release-workflow self-check: ccache base folders passed" >&2
	exit 0
}

# Prints one line for each fault of the Docker layer caches in the given
# workflows. The tool layers stay in GHCR, because the actions cache space is
# for ccache. Only a build result goes to type=gha.
tool_cache_faults() {
	awk -v cond="$TOOL_CACHE_CONDITION" '
		# YAML allows a quoted value, a trailing comment and the flow form, also
		# over more than one line.
		BEGIN {
			q = "\047"
			val = "(read|write|\"read\"|\"write\"|" q "read" q "|" q "write" q ")"
			wval = "(write|\"write\"|" q "write" q ")"
			eol = "[[:space:]]*([[:space:]]#.*)?$"
			flow = "[[:space:]]*[{]([^}#]*,)?[[:space:]]*packages:[[:space:]]*"
		}
		function end_job() {
			if (job == "") return
			if (reg_write && tool_cond != cond)
				print job ": BUILDKIT_TOOL_CACHE_TO is not the trusted push condition"
			# An own permissions block replaces the workflow default.
			njobs++; jname[njobs] = job; jreads[njobs] = reads; jreg[njobs] = reg_write
			jpkg[njobs] = own_perm ? pkg : -1; jwrite[njobs] = own_perm ? write : -1
		}
		# The workflow block can follow the jobs. A workflow with no block has
		# an unknown default, so a job without its own block gets no right.
		function end_file(  i, p, w) {
			end_job(); job = ""
			for (i = 1; i <= njobs; i++) {
				p = (jpkg[i] < 0) ? top_pkg : jpkg[i]
				w = (jwrite[i] < 0) ? top_write : jwrite[i]
				if (jreg[i] && !w) print jname[i] ": writes to type=registry without packages: write"
				if (jreads[i] && !p)
					print jname[i] ": reads TOOL_CACHE, but its permissions give no packages access"
			}
			njobs = 0; top_pkg = 0; top_write = 0; in_top = 0; flow_open = 0
		}
		function uncomment(s) {
			sub(/^[[:space:]]*#.*/, "", s); sub(/[[:space:]]#.*/, "", s)
			return s
		}
		# A flow block is read when its "}" comes. A block that ends before its
		# "}", at a line with the indent of its key or less, gives no right.
		function flow_start(s, top, indent) {
			if (uncomment(s) !~ /^[[:space:]]*[{]/) return
			flow_open = 1; flow_top = top; flow_indent = indent; flow_text = ""; flow_add(s)
		}
		function flow_add(s) {
			flow_text = flow_text " " uncomment(s)
			if (flow_text !~ /[}]/) return
			flow_open = 0
			if (flow_text ~ ("^" flow val "[[:space:]]*[,}]")) {
				if (flow_top) top_pkg = 1; else pkg = 1
			}
			if (flow_text ~ ("^" flow wval "[[:space:]]*[,}]")) {
				if (flow_top) top_write = 1; else write = 1
			}
		}
		FNR == 1 { end_file() }
		flow_open && $0 !~ /^[[:space:]]*(#|[}]|$)/ && match($0, /^ */) && RLENGTH <= flow_indent {
			flow_open = 0
		}
		flow_open { flow_add($0) }
		in_top && $0 !~ /^[[:space:]]*(#|$)/ && $0 !~ /^ / { in_top = 0 }
		/^permissions:/ {
			if ($0 ~ ("^permissions:" eol)) in_top = 1
			if ($0 ~ ("^permissions:[[:space:]]*(read-all|write-all)" eol)) top_pkg = 1
			if ($0 ~ ("^permissions:[[:space:]]*write-all" eol)) top_write = 1
			rest = $0; sub(/^permissions:/, "", rest); flow_start(rest, 1, 0)
		}
		in_top && !flow_open && /^[[:space:]]+[{]/ { flow_start($0, 1, 0) }
		in_top && $0 ~ ("^  packages:[[:space:]]+" val eol) { top_pkg = 1 }
		in_top && $0 ~ ("^  packages:[[:space:]]+" wval eol) { top_write = 1 }
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ {
			end_job()
			job = FILENAME; sub(/.*\//, "", job); job = job ":" $1; sub(/:$/, "", job)
			write = 0; reg_write = 0; tool_cond = ""; checkout = 0; login = 0; login_line = 0
			reads = 0; own_perm = 0; in_perm = 0; pkg = 0
			next
		}
		in_perm && $0 !~ /^[[:space:]]*(#|$)/ && match($0, /^ */) && RLENGTH <= 4 { in_perm = 0 }
		job != "" && /^    permissions:/ {
			own_perm = 1
			if ($0 ~ ("^    permissions:" eol)) in_perm = 1
			if ($0 ~ ("^    permissions:[[:space:]]*(read-all|write-all)" eol)) pkg = 1
			if ($0 ~ ("^    permissions:[[:space:]]*write-all" eol)) write = 1
			rest = $0; sub(/^    permissions:/, "", rest); flow_start(rest, 0, 4)
		}
		in_perm && !flow_open && /^[[:space:]]+[{]/ { flow_start($0, 0, 4) }
		in_perm && $0 ~ ("^      packages:[[:space:]]+" val eol) { pkg = 1 }
		in_perm && $0 ~ ("^      packages:[[:space:]]+" wval eol) { write = 1 }
		/\$\{TOOL_CACHE\}/ { reads = 1 }
		/^      BUILDKIT_TOOL_CACHE_TO: / { tool_cond = $0; sub(/^      BUILDKIT_TOOL_CACHE_TO: /, "", tool_cond) }
		/uses: actions\/checkout@/ { checkout = 1 }
		/^      - uses: \.\/\.github\/actions\/tool-cache-login[[:space:]]*$/ {
			if (!checkout) print job ": logs in to the tool layer cache before its checkout"
			login_line = FNR
		}
		/^          token: \$\{\{ secrets\.GITHUB_TOKEN \}\}[[:space:]]*$/ {
			if (login_line && FNR - login_line == 2) login = 1
		}
		/\$\{TOOL_CACHE\}/ && !login { print job ": reads TOOL_CACHE before the login step" }
		/--cache-to type=gha/ && !/\$\{BUILDKIT_CACHE_TO:\+--cache-to type=gha,/ {
			print job ": writes a tool layer to type=gha"
		}
		/--cache-to type=registry/ {
			reg_write = 1
			if ($0 !~ /\$\{BUILDKIT_TOOL_CACHE_TO:\+--cache-to type=registry,/)
				print job ": a registry cache write outside BUILDKIT_TOOL_CACHE_TO"
			if ($0 !~ /,ignore-error=true\}/)
				print job ": a registry cache write without ignore-error=true"
		}
		{
			line = $0
			while (match(line, /--cache-(from|to) type=(registry,ref=\$\{TOOL_CACHE\}:|gha,scope=)[A-Za-z0-9._-]+/)) {
				ref = substr(line, RSTART, RLENGTH); line = substr(line, RSTART + RLENGTH)
				dir = (ref ~ /^--cache-to/) ? "to" : "from"
				sub(/^--cache-(from|to) type=/, "", ref); sub(/,ref=\$\{TOOL_CACHE\}:/, ":", ref)
				sub(/,scope=/, ":", ref)
				if (dir == "to") written[ref] = 1; else read[ref] = job
			}
		}
		END {
			end_file()
			for (ref in read) if (!(ref in written)) print read[ref] ": reads " ref ", which no job writes"
		}
	' "$@"
}

TOOL_CACHE_CONDITION="\${{ (needs.guard.outputs.allowed == 'true' || (github.event_name == 'push' && github.ref == 'refs/heads/master')) && 'on' || '' }}"

# The real workflows use few of the YAML forms, so each form gets a fixture.
# Fields: name|kind|workflow rights|job header end and job rights|faults.
# Kind and fault r: reads the tool layers. Kind and fault w: writes them.
TOOL_CACHE_CASES=(
	't-flow|r|permissions: { contents: read, packages: read }||'
	't-flow-lines|r|permissions: {\n  contents: read,\n  packages: read\n  }||'
	't-flow-comment|r|permissions: { contents: read, # a } here\n# a note }\n  packages: read }||'
	't-flow-open|r|permissions: { contents: read,\n  packages: read||r'
	't-flow-col0|r|permissions: {\ncontents: read,\npackages: read }||r'
	't-flow-commented|r|permissions: { contents: read, # packages: read\n  }||r'
	't-flow-next-line|r|permissions: {\n  contents: read,\n  packages:\n    read }||'
	't-flow-below|r|permissions:\n  { contents: read, packages: read }||'
	't-flow-packages-first|w|permissions: { packages: write, contents: read }||'
	't-block|w|permissions:\n  contents: read\n  packages: write||'
	't-read-all|r|permissions: read-all||'
	't-read-all-writer|w|permissions: read-all||w'
	't-write-all|w|permissions: write-all||'
	'none|r|||r'
	't-quoted|w|permissions:\n  packages: "write"||'
	't-read-writer|w|permissions: { contents: read, packages: read }||w'
	't-block-read-writer|w|permissions:\n  packages: read||w'
	'j-flow|r||\n    permissions: { contents: read, packages: read }|'
	'j-flow-lines|r||\n    permissions: {\n      contents: read,\n      packages: read\n    }|'
	'j-flow-comment|r||\n    permissions: { # } here\n      contents: read,\n# a note }\n      packages: read }|'
	'j-flow-open|r||\n    permissions: { contents: read,\n      packages: read|r'
	'j-flow-indent|r||\n    permissions: {\n    contents: read,\n    packages: read }|r'
	'j-flow-commented|r||\n    permissions: { contents: read, # packages: read\n      }|r'
	'j-flow-next-line|w||\n    permissions: { contents: read, packages:\n      write }|'
	'j-flow-below|r||\n    permissions:\n      { contents: read, packages: read }|'
	'j-flow-packages-only|r||\n    permissions: { packages: read }|'
	'j-block|r||\n    permissions:\n      contents: read\n      packages: read|'
	'j-read-all|r||\n    permissions: read-all|'
	'j-write-all|w||\n    permissions: write-all|'
	"j-quoted|w||\n    permissions:\n      packages: 'write'|"
	'j-read-writer|w||\n    permissions: { contents: read, packages: read }|w'
	'j-read-all-writer|w||\n    permissions: read-all|w'
	'j-block-read-writer|w||\n    permissions:\n      packages: read|w'
	'j-header-comment|r|| # note\n    permissions: { contents: read }|r'
	'j-own-rights|r|permissions: write-all|\n    permissions: { contents: read }|r'
	'both-faults|w|||wr'
)

check_tool_cache_fixtures() {
	local c name kind top job faults file want="" got
	local -a files=()
	fixture_dir="$(mktemp -d)" || fail "cannot make a temporary folder"
	trap 'rm -rf "$fixture_dir"' EXIT
	for c in "${TOOL_CACHE_CASES[@]}"; do
		IFS='|' read -r name kind top job faults <<<"$c"
		file="$fixture_dir/$name.yml"
		{
			printf '%b\njobs:\n  a:%b\n' "$top" "$job"
			[ "$kind" = r ] || printf '    env:\n      BUILDKIT_TOOL_CACHE_TO: %s\n' "$TOOL_CACHE_CONDITION"
			printf '%s\n' '    steps:' '      - uses: actions/checkout@v4' \
				'      - uses: ./.github/actions/tool-cache-login' '        with:' \
				'          token: ${{ secrets.GITHUB_TOKEN }}'
			if [ "$kind" = r ]; then
				printf '%s\n' '      - run: docker pull "${TOOL_CACHE}:t"'
			else
				printf '%s\n' '      - run: docker build ${BUILDKIT_TOOL_CACHE_TO:+--cache-to type=registry,ref=${TOOL_CACHE}:t,ignore-error=true} .'
			fi
		} >"$file" || fail "cannot write $file"
		files+=("$file")
		[[ "$faults" != *w* ]] || want+="$name.yml:a: writes to type=registry without packages: write"$'\n'
		[[ "$faults" != *r* ]] || want+="$name.yml:a: reads TOOL_CACHE, but its permissions give no packages access"$'\n'
	done
	got="$(tool_cache_faults "${files[@]}")"
	[ "$got" = "${want%$'\n'}" ] \
		|| fail "the fixture workflows give other faults."$'\n'"Expected:"$'\n'"$want"$'\n'"Got:"$'\n'"$got"
}

check_tool_cache() {
	local file faults count
	for file in "$TEST_WORKFLOW" "$WORKFLOW" "$NIGHTLY_WORKFLOW" "$LOGIN_ACTION"; do
		[ -f "$file" ] || fail "missing $file"
	done
	check_tool_cache_fixtures
	faults="$(tool_cache_faults "$TEST_WORKFLOW" "$WORKFLOW" "$NIGHTLY_WORKFLOW")"
	[ -z "$faults" ] || fail "Docker layer cache faults:"$'\n'"$faults"
	count="$(grep -c -- '--cache-to type=registry' "$TEST_WORKFLOW")"
	[ "$count" -ge 5 ] || fail "found $count registry cache writes, expected 5 or more"
	[ -f "$LOGIN_ACTION" ] || fail "missing $LOGIN_ACTION"
	grep -qxF '        echo "TOOL_CACHE=ghcr.io/${GITHUB_REPOSITORY,,}/tool-cache" >> "$GITHUB_ENV"' \
		"$LOGIN_ACTION" || fail "the login action sets no lower-case TOOL_CACHE"
	# The token reaches docker only through the environment and stdin.
	grep -qxF '        CACHE_TOKEN: ${{ inputs.token }}' "$LOGIN_ACTION" \
		|| fail "the login action gives the token no CACHE_TOKEN variable"
	count="$(grep -c 'inputs\.token' "$LOGIN_ACTION")"
	[ "$count" -eq 1 ] || fail "the login action names inputs.token $count times, expected 1"
	grep -qF 'printf '\''%s'\'' "$CACHE_TOKEN" | docker login ghcr.io -u "$GITHUB_ACTOR" --password-stdin \' \
		"$LOGIN_ACTION" || fail "the login action does not log in through stdin"
	grep -qF '|| echo "::warning::' "$LOGIN_ACTION" \
		|| fail "a failed login fails the job"
	echo "release-workflow self-check: tool layer caches passed" >&2
	exit 0
}

HOST_TGF_JOB=windows-msvc-host-tgf
TEST_JOB=windows-msvc
# The job variables of the test job that no host tgf package id reads: the
# producer sets its own ccache base, and the tree hash skips the cache folder.
NEUTRAL_TEST_ENV=" TAU_BUILD_JOBS PRESET CMAKE_C_COMPILER_LAUNCHER CMAKE_CXX_COMPILER_LAUNCHER CCACHE_DIR CCACHE_MAXSIZE CACHE_PREFIX CCACHE_LOGFILE CCACHE_BASEDIR CCACHE_NOHASHDIR "

# Prints "NAME=value" for each variable of the env block of the job text $1.
job_env() {
	local _to='' _out='' _in='' _line _name
	local _key='^      ([A-Za-z_][A-Za-z0-9_]*):'
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	split_lines "$1"
	for _line in ${TEXT_LINES[@]+"${TEXT_LINES[@]}"}; do
		if [[ $_line =~ ^'    env:'[[:space:]]*$ ]]; then _in=1; continue; fi
		[[ "$_line" != '    '[!\ ]* ]] || _in=''
		[[ -n "$_in" && $_line =~ $_key ]] || continue
		_name="${BASH_REMATCH[1]}"
		_line="${_line#      "$_name":}"
		_out+=$'\n'"$_name=${_line#"${_line%%[![:space:]]*}"}"
	done
	give "$_to" "${_out#$'\n'}"
}

# Prints the job and the step of each preset run with continue-on-error. The
# Linux and wasm jobs run their preset in a Docker build.
hidden_preset_runs() {
	PRESET_RUN="$PRESET_RUN" awk '
		BEGIN { run = ENVIRON["PRESET_RUN"] }
		function end_step() {
			if (tests && hides) print job ": " step
			tests = 0; hides = 0
		}
		/^[[:space:]]*(#.*)?$/ { next }
		/^ ? ? ? ?[^ ]/ || /^      - / {
			end_step()
			step = $0; sub(/^ *(- )?(name: )?/, "", step)
		}
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ { job = $1; sub(/:$/, "", job) }
		$0 ~ run || /\.\/dev docker / { tests = 1 }
		/continue-on-error/ { hides = 1 }
		END { end_step() }
	' "$TEST_WORKFLOW"
}

# Prints each statement of the job text $1 that names the file GITHUB_ENV or
# GITHUB_PATH, on one line. The version of ccache moves no package id.
runner_file_writes() {
	awk '
		function end_statement() {
			if (tolower(stmt) ~ /github[._](env|path)/) {
				gsub(/ccache-[0-9.]+-/, "ccache-N-", stmt)
				print stmt
			}
			stmt = ""
		}
		/^[[:space:]]*(#.*)?$/ { next }
		{
			line = $0; sub(/^[[:space:]]+/, "", line); sub(/[[:space:]]+$/, "", line)
			stmt = (stmt == "") ? line : stmt " " line
		}
		line !~ /[|,`\\]$/ { end_statement() }
		END { end_statement() }
	' <<<"$1"
}

# Prints the -D names of the text $1, sorted, one on each line.
define_names() {
	grep -oE -- '-D[A-Z_]+=' <<<"$1" | sed 's/^-D//; s/=$//' | LC_ALL=C sort -u
}

# Prints the value of the field $2 of the configure preset $1.
preset_field() {
	awk -v want="\"name\": \"$1\"," -v key="\"$2\": " '
		/^\t\t\{/ { in_preset = 0 }
		index($0, want) { in_preset = 1 }
		in_preset && index($0, key) {
			v = substr($0, index($0, key) + length(key)); gsub(/[",]/, "", v)
			print v; exit
		}
	' "$PRESETS"
}

# Succeeds when the configure preset $1 inherits $2 directly.
preset_inherits() {
	awk -v want="\"name\": \"$1\"," -v parent="\"$2\"" '
		/^\t\t\{/ { in_preset = 0 }
		index($0, want) { in_preset = 1 }
		in_preset && /"inherits"/ { in_list = 1 }
		in_list && index($0, parent) { found = 1 }
		in_list && /\]/ { in_list = 0; in_preset = 0 }
		END { exit !found }
	' "$PRESETS"
}

# Prints each set() of the variable $1 in the CMake files of the repository. A
# set() can turn on an option that each job gives as OFF. CMake reads a command
# name in each case.
cmake_sets() {
	find "$REPO_DIR" -mindepth 1 -type d \( -name '.?*' -o -name 'build*' -o -name external \
		-o -name tau-lang -o -name node_modules \) -prune -o \( -name CMakeLists.txt -o -name '*.cmake' \) -type f \
		-exec grep -HnE "(^|[^A-Za-z0-9_])[sS][eE][tT][[:space:]]*\([[:space:]]*(CACHE\{)?$1([[:space:]]|[)}])" {} +
}

# Copies the files that the checks read to the folder $1.
fixture_copy() {
	local file
	for file in .github/workflows CMakePresets.json CMakeLists.txt Dockerfile tests/CMakeLists.txt; do
		mkdir -p "$1/$(dirname "$file")" && cp -R "$REPO_DIR/$file" "$1/$file" \
			|| fail "cannot copy $file to $1"
	done
}

# Runs the check $1 on a copy of the files. With the edit function $3, the
# check must refuse the changed file $2 with the text $4. Else it must pass.
fixture_case() {
	local check="$1" file="${2:-}" edit="${3:-}" want="${4:-}" dir got
	if [ -z "${fixture_root:-}" ]; then
		fixture_root="$(mktemp -d)" || fail "cannot make a temporary folder"
		trap 'rm -rf "$fixture_root"' EXIT
		fixture_count=0
		fixture_copy "$fixture_root/files"
	fi
	dir="$fixture_root/case.$((fixture_count += 1))"
	cp -R "$fixture_root/files" "$dir" || fail "cannot make a fixture folder"
	if [ -z "$edit" ]; then
		got="$( { repo_paths "$dir"; "$check"; } 2>&1 >/dev/null)" \
			|| fail "$check refuses the unchanged files:"$'\n'"$got"
		return
	fi
	"$edit" "$fixture_root/files/$file" >"$dir/$file" \
		|| fail "cannot change $file with $edit"
	got="$( { repo_paths "$dir"; "$check"; } 2>&1 >/dev/null)" \
		&& fail "$check passes the fixture $edit"
	[[ "$got" == *"$want"* ]] \
		|| fail "$check refuses the fixture $edit with another fault."$'\n'"Expected:"$'\n'"$want"$'\n'"Got:"$'\n'"$got"
}

# The default SDK has no measures, so each other native job must build it so.
# The preset of the cl job also serves the arm64 job. The script job has no such
# SDK, but the option decides which job runs its test.
check_sdk_measure() {
	local option=TAU_PARSER_TEST_SDK_MEASURE test_job test_run file uses line
	for file in "$MAIN_CMAKE" "$DOCKERFILE"; do
		[ -f "$file" ] || fail "missing $file"
	done
	grep -qE "^option\($option[[:space:]].*[[:space:]]OFF\)[[:space:]]*\$" "$MAIN_CMAKE" \
		|| fail "the option $option has not the default OFF"
	workflow_job -v test_job "$TEST_JOB"
	job_step -v test_run "$test_job" "Build and test"
	line="-D$option=\${{ matrix.compiler == 'cl' && 'ON' || 'OFF' }} \\"
	has_line "$test_run" "            $line" \
		|| fail "the step 'Build and test' of $TEST_JOB must have the line: $line"
	workflow_job -v test_run windows-msvc-scripts
	job_step -v test_run "$test_run" "Build and test"
	[[ "$test_run" == *" -D$option=ON"* ]] \
		|| fail "windows-msvc-scripts does not set $option=ON as $TEST_JOB does"
	# Each line that names the argument, with the line before and after it.
	uses="$(awk '
		/^[[:space:]]*(#.*)?$/ { next }
		{ sub(/^[[:space:]]+/, ""); sub(/[[:space:]]+$/, "") }
		named { print $0; named = 0 }
		/-DSDK_MEASURE/ { print prev; print; named = 1 }
		{ prev = $0 }
	' "$TESTS_CMAKE")"
	line="if($option)"$'\n''set(_tau_test_sdk_measure_arg -DSDK_MEASURE=ON)'$'\n''endif()'
	[ "$uses" = "$line" ] \
		|| fail "tests/CMakeLists.txt gives -DSDK_MEASURE in another way."$'\n'"Expected:"$'\n'"$line"$'\n'"Got:"$'\n'"$uses"
	matching_lines -v uses '^          - compiler: cl[[:space:]]*$' "$test_job"
	split_lines "$uses"
	[ "${#TEXT_LINES[@]}" -eq 1 ] || fail "$TEST_JOB has ${#TEXT_LINES[@]} legs with cl, expected 1"
	uses="$(grep -hF "$option" "$WORKFLOW_DIR"/*.yml \
		"$PRESETS" "$DOCKERFILE")"
	split_lines "$uses"
	[ "${#TEXT_LINES[@]}" -eq 2 ] \
		|| fail "a job other than $TEST_JOB and its script job, a preset or an image sets $option:"$'\n'"$uses"
	uses="$(cmake_sets "$option")"
	[ -z "$uses" ] || fail "a CMake file sets $option:"$'\n'"$uses"
}

# The default SDK of sdk_generate_parser_consumer has no FTXUI. The arm64 cl
# job keeps this check for cl, so only the x86_64 cl job can turn it off.
check_sdk_main_settings() {
	local option=TAU_PARSER_TEST_SDK_MAIN_SETTINGS test_run uses line
	grep -qE "^option\($option[[:space:]].*[[:space:]]OFF\)[[:space:]]*\$" "$MAIN_CMAKE" \
		|| fail "the option $option has not the default OFF"
	line="-D$option=\${{ matrix.compiler == 'cl' && 'ON' || 'OFF' }} \\"
	workflow_job -v test_run "$TEST_JOB"
	job_step -v test_run "$test_run" "Build and test"
	has_line "$test_run" "            $line" \
		|| fail "the step 'Build and test' of $TEST_JOB must have the line: $line"
	uses="$(grep -hF "$option" "$WORKFLOW_DIR"/*.yml \
		"$PRESETS" "$DOCKERFILE")"
	split_lines "$uses"
	[ "${#TEXT_LINES[@]}" -eq 1 ] \
		|| fail "more than one job, preset or image sets $option:"$'\n'"$uses"
	uses="$(cmake_sets "$option")"
	[ -z "$uses" ] || fail "a CMake file sets $option:"$'\n'"$uses"
	# Without the option, the target gives the SDK no setting of this build.
	uses="$(awk '
		/^[[:space:]]*(#.*)?$/ { next }
		{ sub(/^[[:space:]]+/, ""); sub(/[[:space:]]+$/, "") }
		/SDK_MAIN_SETTINGS|_tau_test_sdk_main_args/ { print }
	' "$TESTS_CMAKE")"
	line='set(_tau_test_sdk_main_args "")'$'\n'"if($option)"$'\n'
	line+="message(FATAL_ERROR \"$option=ON needs \""$'\n'
	line+='set(_tau_test_sdk_main_args -DSDK_MAIN_SETTINGS=ON'$'\n''${_tau_test_sdk_main_args}'
	[ "$uses" = "$line" ] \
		|| fail "tests/CMakeLists.txt gives -DSDK_MAIN_SETTINGS in another way."$'\n'"Expected:"$'\n'"$line"$'\n'"Got:"$'\n'"$uses"
}

# Each job gives the options as OFF, so a set() in a CMake file must be found.
fixture_set_main_settings() { cat "$1"; echo 'set(TAU_PARSER_TEST_SDK_MAIN_SETTINGS ON)'; }
fixture_set_measure() { cat "$1"; echo 'set(TAU_PARSER_TEST_SDK_MEASURE ON CACHE BOOL "" FORCE)'; }
check_sdk_fixtures() {
	fixture_case check_sdk_measure
	fixture_case check_sdk_measure tests/CMakeLists.txt fixture_set_measure \
		"a CMake file sets TAU_PARSER_TEST_SDK_MEASURE"
	fixture_case check_sdk_main_settings
	fixture_case check_sdk_main_settings CMakeLists.txt fixture_set_main_settings \
		"a CMake file sets TAU_PARSER_TEST_SDK_MAIN_SETTINGS"
}

# The cl test job resolves the host tgf package in its target
# tau_test_host_tgf. The host tgf job publishes it, so both must compute one id.
check_host_tgf() {
	local file host test target launcher host_run test_run host_names target_names
	local step env_line name value other preset jobs
	for file in "$TEST_WORKFLOW" "$TESTS_CMAKE" "$PRESETS"; do
		[ -f "$file" ] || fail "missing $file"
	done
	host="$(workflow_job "$HOST_TGF_JOB")"
	test="$(workflow_job "$TEST_JOB")"
	[ -n "$host" ] || fail "no job $HOST_TGF_JOB in $TEST_WORKFLOW"
	[ -n "$test" ] || fail "no job $TEST_JOB in $TEST_WORKFLOW"

	grep -qxF '    needs: guard' <<<"$host" || fail "$HOST_TGF_JOB does not need only the guard"
	grep -qxF "    if: needs.guard.outputs.allowed == 'true'" \
		<<<"$host" || fail "$HOST_TGF_JOB runs also when the guard allows no publish"
	grep -qxF '    needs: windows-msvc-store' <<<"$test" \
		|| fail "$TEST_JOB does not need only windows-msvc-store"
	# Only the commit status of the run reads the result of each job.
	jobs="$(job_needs | awk -v host="$HOST_TGF_JOB" '$2 == host && $1 != "status-result" { print $1 }')"
	[ -z "$jobs" ] || fail "a job waits for $HOST_TGF_JOB: $jobs"
	grep -qE '^    timeout-minutes: [0-9]+[[:space:]]*$' <<<"$host" \
		|| fail "$HOST_TGF_JOB has no timeout-minutes"
	# The test job builds a missing package. On a job that tests, the same line
	# hides a failed test from the result of the run.
	grep -qxF '    continue-on-error: true' <<<"$host" \
		|| fail "a failure of $HOST_TGF_JOB fails the run"
	[ "$(grep -cE '^    continue-on-error:' "$TEST_WORKFLOW")" -eq 1 ] \
		|| fail "a job other than $HOST_TGF_JOB has continue-on-error"
	jobs="$(hidden_preset_runs)"
	[ -z "$jobs" ] || fail "a step that runs a preset or a Docker build has continue-on-error: $jobs"
	[ "$(awk '/^    permissions:/ { p = 1; next } /^    [^ ]/ { p = 0 } p' <<<"$host")" \
		= "$(printf '      contents: read\n      packages: write')" ] \
		|| fail "$HOST_TGF_JOB has other permissions than contents: read and packages: write"
	! grep -qE 'actions/cache|ccache' <<<"$host" \
		|| fail "$HOST_TGF_JOB uses a cache entry"
	grep -qxF '        run: ./dev store-publish' <<<"$host" \
		|| fail "$HOST_TGF_JOB does not publish with ./dev store-publish"

	# The id records the paths of cmake and ninja and the banner of cl.
	[ "$(grep -E '^    runs-on:' <<<"$host")" = "$(grep -E '^    runs-on:' <<<"$test")" ] \
		|| fail "$HOST_TGF_JOB and $TEST_JOB run on other runners"
	for step in "Setup Ninja" "Setup MSVC environment" \
			"Put the Visual Studio clang-cl first on PATH"; do
		[ -n "$(job_step "$host" "$step")" ] || fail "$HOST_TGF_JOB has no step '$step'"
		[ "$(job_step "$host" "$step")" = "$(job_step "$test" "$step")" ] \
			|| fail "the step '$step' differs between $HOST_TGF_JOB and $TEST_JOB"
	done
	[ "$(grep -E '^      - name: (Setup |Put the Visual)' <<<"$host")" \
		= "$(grep -E '^      - name: (Setup |Put the Visual)' <<<"$test")" ] \
		|| fail "the PATH steps of $HOST_TGF_JOB and $TEST_JOB come in another order"

	# A variable of one job that the other job does not have can move the id.
	while IFS= read -r env_line; do
		[ -n "$env_line" ] || continue
		name="${env_line%%=*}"
		case "$NEUTRAL_TEST_ENV" in *" $name "*) continue ;; esac
		other="$(job_env "$host" | grep -xF -- "$env_line")"
		[ -n "$other" ] || fail "$TEST_JOB sets $name, and $HOST_TGF_JOB does not set it so"
	done <<<"$(job_env "$test")"
	while IFS= read -r env_line; do
		[ -n "$env_line" ] || continue
		other="$(job_env "$test" | grep -xF -- "$env_line")"
		[ -n "$other" ] || fail "$HOST_TGF_JOB sets ${env_line%%=*}, and $TEST_JOB does not set it so"
	done <<<"$(job_env "$host")"
	# A step can also give a variable or a folder of PATH to the later steps.
	value='echo "$llvm" >> "$GITHUB_PATH"'
	other="$(runner_file_writes "$host")"
	[ "$other" = "$value" ] \
		|| fail "$HOST_TGF_JOB has other writes to GITHUB_ENV or GITHUB_PATH."$'\n'"Expected:"$'\n'"$value"$'\n'"Got:"$'\n'"$other"
	value+=$'\n''Join-Path $env:RUNNER_TEMP "ccache-N-windows-x86_64" | Out-File -FilePath $env:GITHUB_PATH -Encoding utf8 -Append'
	value+=$'\n''"CCACHE_LOGFILE=$log" | Out-File -FilePath $env:GITHUB_ENV -Encoding utf8 -Append'
	other="$(runner_file_writes "$test")"
	[ "$other" = "$value" ] \
		|| fail "$TEST_JOB has other writes to GITHUB_ENV or GITHUB_PATH."$'\n'"Expected:"$'\n'"$value"$'\n'"Got:"$'\n'"$other"
	# The consumer project also reads the variables of the step that runs it.
	test_run="$(job_step "$test" "Build and test")"
	[ -n "$test_run" ] || fail "$TEST_JOB has no step 'Build and test'"
	host_run="$(job_step "$host" "Resolve the host tgf package")"
	[ -n "$host_run" ] || fail "$HOST_TGF_JOB has no step 'Resolve the host tgf package'"
	! grep -qE '^        env:' <<<"$test_run" \
		|| fail "the step 'Build and test' of $TEST_JOB has an env block"
	! grep -qE '^        env:' <<<"$host_run" \
		|| fail "the step 'Resolve the host tgf package' of $HOST_TGF_JOB has an env block"
	case "$(grep -A1 -xF '        run: |' <<<"$test_run")" in
		*$'\n          ./dev preset ${{ env.PRESET }} run '*) ;;
		*) fail "the step 'Build and test' of $TEST_JOB does not start with the run of its preset" ;;
	esac

	# The same arguments as the target, with the compiler of the cl preset.
	target="$(awk '/^\t\tadd_custom_target\(tau_test_host_tgf ALL/ { t = 1 } t; t && /VERBATIM\)/ { exit }' \
		"$TESTS_CMAKE")"
	[ -n "$target" ] || fail "no target tau_test_host_tgf in $TESTS_CMAKE"
	launcher="$(awk '/^\tset\(_tau_test_compiler_launcher_args/ { t = 1 } t; t && /\)$/ { exit }' \
		"$TESTS_CMAKE")"
	grep -qF '${_tau_test_compiler_launcher_args}' <<<"$target" \
		|| fail "tau_test_host_tgf gives no compiler launcher"
	target_names="$(define_names "$target$launcher")"
	host_names="$(define_names "$host_run")"
	[ "$host_names" = "$target_names" ] \
		|| fail "$HOST_TGF_JOB gives other arguments than tau_test_host_tgf:"$'\n'"job: $(echo $host_names)"$'\n'"target: $(echo $target_names)"
	grep -qF -- '-DFILL_ONLY=ON' <<<"$target" || fail "tau_test_host_tgf does not fill only"
	grep -qF -- '-DFILL_ONLY=ON' <<<"$host_run" || fail "$HOST_TGF_JOB does not fill only"
	grep -qF -- '-P "${CMAKE_CURRENT_SOURCE_DIR}/tau-deps-host-tgf-self-check.cmake"' <<<"$target" \
		|| fail "tau_test_host_tgf runs another script"
	grep -qE -- '-P tests/tau-deps-host-tgf-self-check\.cmake[[:space:]]*$' <<<"$host_run" \
		|| fail "$HOST_TGF_JOB runs another script"
	grep -qF -- '"-DSOURCE=$root"' <<<"$host_run" && grep -qxF '          root="$(pwd -W)"' <<<"$host_run" \
		|| fail "$HOST_TGF_JOB gives another source than its checkout"
	grep -qF -- '"-DWORK=$root/build/' <<<"$host_run" \
		|| fail "$HOST_TGF_JOB has a work folder outside build/, so the tree hash reads it"
	grep -qxF "      PRESET: \${{ matrix.compiler == 'clang-cl' && 'release-msvc-all-ci-tests-clang-cl' || 'release-msvc-cl-all-ci-tests' }}" \
		<<<"$test" || fail "$TEST_JOB maps matrix.compiler to other presets"
	preset_inherits release-msvc-cl-all-ci-tests release-msvc-cl \
		&& preset_inherits release-msvc-cl _toolchain-msvc \
		|| fail "release-msvc-cl-all-ci-tests does not take _toolchain-msvc"
	preset=_toolchain-msvc
	value="$(preset_field "$preset" generator)"
	grep -qF -- "-DGENERATOR=$value " <<<"$host_run" \
		|| fail "$HOST_TGF_JOB has another generator than '$value' of $preset"
	value="$(preset_field "$preset" CMAKE_CXX_COMPILER)"
	grep -qF -- "-DCXX=$value " <<<"$host_run" \
		|| fail "$HOST_TGF_JOB has another C++ compiler than '$value' of $preset"
	value="$(preset_field "$preset" CMAKE_C_COMPILER)"
	grep -qF -- "-DCC=$value " <<<"$host_run" \
		|| fail "$HOST_TGF_JOB has another C compiler than '$value' of $preset"
	check_sdk_fixtures
	check_sdk_measure
	check_sdk_main_settings
	echo "release-workflow self-check: the host tgf job passed" >&2
	exit 0
}

# Prints each instruction of the Dockerfile stage $1 on one line, with no
# comment and one space between two words.
docker_stage() {
	local _to='' _out='' _all='' _in='' _more _line IFS=$' \t\n'
	local -a _words
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	set -f
	while IFS= read -r _line || [ -n "$_line" ]; do
		_line="${_line%$'\r'}"
		if [[ "$_line" == 'FROM '* ]]; then
			_words=($_line) _in=''
			[ "${_words[${#_words[@]} - 1]}" != "$1" ] || _in=1
			continue
		fi
		[ -n "$_in" ] && ! no_content "$_line" || continue
		_line="${_line%"${_line##*[![:space:]]}"}" _more=''
		[[ "$_line" != *\\ ]] || { _line="${_line%\\}"; _more=1; }
		_all+=" $_line"
		[ -z "$_more" ] || continue
		_words=($_all)
		_out+=$'\n'"${_words[*]}" _all=''
	done < "$DOCKERFILE"
	set +f
	give "$_to" "${_out#$'\n'}"
}

# Prints the number of the first line of the text $1 that holds $2.
line_of() {
	local _to='' _out='' _before
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	if [[ "$1" == *"$2"* ]]; then
		_before="${1%%"$2"*}"
		_before="${_before//[!$'\n']/}"
		_out=$((${#_before} + 1))
	fi
	give "$_to" "$_out"
}

# The test gives a skip, not an error, when a wasm file is missing, and a
# copy of the wrong build passes.
check_wasm_websocket() {
	local node browser handoff run job build_copy first second clean file part
	local name=doctest_line_websocket_wasm
	for file in "$TEST_WORKFLOW" "$DOCKERFILE"; do
		[ -f "$file" ] || fail "missing $file"
	done
	node="$(docker_stage wasm-node)"
	browser="$(docker_stage wasm-browser)"
	handoff="$(docker_stage wasm-handoff)"

	first="$(line_of "$node" "/wasm-websocket/default/tests/net/")"
	clean="$(line_of "$node" "rm -f build/release-wasm/tests/net/$name.js build/release-wasm/tests/net/$name.wasm && scripts/with-gh-token ./dev preset release-wasm-tests-pthreads ")"
	second="$(line_of "$node" "/wasm-websocket/pthreads/tests/net/")"
	[ -n "$first" ] && [ -n "$clean" ] && [ -n "$second" ] \
		&& [ "$first" -lt "$clean" ] && [ "$clean" -lt "$second" ] \
		|| fail "wasm-node does not copy the output of each wasm build in its turn"
	for part in default pthreads; do
		build_copy="RUN mkdir -p /wasm-websocket/$part/tests/net && cp build/release-wasm/CMakeCache.txt /wasm-websocket/$part/ && cp build/release-wasm/tests/net/$name.js build/release-wasm/tests/net/$name.wasm /wasm-websocket/$part/tests/net/"
		grep -qxF -- "$build_copy" <<<"$node" \
			|| fail "wasm-node does not copy the three files of the build $part"
	done

	[ "$(grep -E '^COPY --from=wasm-(build|node) ' <<<"$browser")" = "$handoff" ] \
		|| fail "wasm-handoff and wasm-browser copy other paths"
	grep -qxF 'COPY --from=wasm-node /wasm-websocket /wasm-websocket' <<<"$handoff" \
		|| fail "wasm-handoff has no /wasm-websocket"

	run="$(grep -F "ctest --preset release-tests -R '^$name\$'" <<<"$browser")"
	[ "$(grep -c . <<<"$run")" -eq 1 ] \
		|| fail "wasm-browser does not run $name in one step"
	for part in "set -e; for build in default pthreads; do " \
			'dir="/wasm-websocket/$build"; ' \
			"for file in $name.js $name.wasm; do test -f \"\$dir/tests/net/\$file\" || { " \
			' exit 1; }; done; ' \
			'-DTAU_PARSER_WASM_TEST_DIR="$dir"; ctest ' \
			"-R '^$name\$' --no-tests=error --output-on-failure; done"; do
		grep -qF -- "$part" <<<"$run" \
			|| fail "the $name step of wasm-browser has no '$part'"
	done

	job="$(workflow_job wasm-node)"
	grep -qxF '            root/.tau/store parser-wasm-entry wasm-websocket' <<<"$job" \
		|| fail "the handoff artifact of wasm-node has no wasm-websocket"
	job="$(workflow_job wasm-browser)"
	for part in wasm-build wasm-node; do
		grep -qF -- "--build-context \"$part=\${RUNNER_TEMP}/wasm-build\"" <<<"$job" \
			|| fail "the browser job gives no build context $part"
	done
	echo "release-workflow self-check: the real WebSocket test passed" >&2
	exit 0
}

SCRIPT_LABEL=script_job

# Prints the names of the tests that ctest lists in the build folder $2 with
# the arguments after it. A native ctest under Git Bash writes CRLF.
ctest_names() {
	local ctest="$1" build="$2"
	shift 2
	"$ctest" --test-dir "$build" -N "$@" | tr -d '\r' \
		| sed -n 's/^ *Test *#[0-9]*: *//p' | LC_ALL=C sort
}

# Prints the -D arguments of the step 'Build and test' $1 for cl, sorted. It
# leaves out the option of the target tau_test_sdk, which changes no test list.
cl_arguments() {
	local _to='' _out='' _line _found _i LC_ALL=C
	local _cl='\$\{\{ matrix\.compiler == '"'cl' && '([^']*)' \|\| '[^']*' "'\}\}'
	local _arg='-D[A-Z_0-9]+=(\$\{\{[^}]*\}\}|[^[:space:]]+)'
	local -a _sorted=()
	[ "$1" != -v ] || { _to="$2"; shift 2; }
	split_lines "$1"
	for _line in ${TEXT_LINES[@]+"${TEXT_LINES[@]}"}; do
		while [[ $_line =~ $_cl ]]; do
			_line="${_line%%"${BASH_REMATCH[0]}"*}${BASH_REMATCH[1]}${_line#*"${BASH_REMATCH[0]}"}"
		done
		while [[ $_line =~ $_arg ]]; do
			_found="${BASH_REMATCH[0]}" _line="${_line#*"${BASH_REMATCH[0]}"}"
			[[ "$_found" != -DTAU_PARSER_TEST_SDK_MAIN_SETTINGS=* ]] || continue
			for ((_i = ${#_sorted[@]}; _i > 0; _i--)); do
				[[ "$_found" < "${_sorted[_i - 1]}" ]] || break
				_sorted[_i]="${_sorted[_i - 1]}"
			done
			_sorted[_i]="$_found"
		done
	done
	for _line in ${_sorted[@]+"${_sorted[@]}"}; do _out+=$'\n'"$_line"; done
	give "$_to" "${_out#$'\n'}"
}

# GitHub shows a skipped job as passed, so no condition can stand before the
# tests of the job $1 with the text $2.
check_job_always_tests() {
	local lines
	matching_lines -v lines '^    (if|continue-on-error):' "$2"
	[ -z "$lines" ] || fail "the job $1 can pass with no test run:"$'\n'"$lines"
	job_step -v lines "$2" "Build and test"
	matching_lines -v lines '^        (if|continue-on-error):' "$lines"
	[ -z "$lines" ] || fail "the step 'Build and test' of $1 can pass with no test run:"$'\n'"$lines"
}

# The script job runs the tests with the label, and the cl job runs the rest.
# $1 script job, $2 cl job, $3 start of the cache prefixes, $4 lines of the
# step 'Build and test' of the cl job after its first command line, $5 options
# of the script job.
check_script_pair() {
	local script_job="$1" cl_job="$2" caches="$3" cl_lines="$4" options="$5"
	local script cl script_run cl_run step line prefix other_prefix other
	workflow_job -v script "$script_job"
	workflow_job -v cl "$cl_job"
	[ -n "$script" ] || fail "no job $script_job in $TEST_WORKFLOW"
	[ -n "$cl" ] || fail "no job $cl_job in $TEST_WORKFLOW"

	check_job_always_tests "$script_job" "$script"
	check_job_always_tests "$cl_job" "$cl"

	# The commands that select the tests. One more line in the script step can
	# end it before ctest, so the whole step must be equal.
	job_step -v script_run "$script" "Build and test"
	line="      - name: Build and test"$'\n'"        run: |"$'\n'
	line+="          ./dev preset \${{ env.PRESET }} --configure-only -DTAU_BUILD_JOBS=\${{ env.TAU_BUILD_JOBS }} \\"$'\n'
	line+="            $options"$'\n'
	line+="          ctest --preset \${{ env.PRESET }} -j \${{ env.TAU_BUILD_JOBS }} --output-on-failure -L $SCRIPT_LABEL"
	[ "$script_run" = "$line" ] \
		|| fail "the step 'Build and test' of $script_job is not as expected."$'\n'"Expected:"$'\n'"$line"$'\n'"Got:"$'\n'"$script_run"
	job_step -v cl_run "$cl" "Build and test"
	line="      - name: Build and test"$'\n'"        run: |"$'\n'
	line+="          ./dev preset \${{ env.PRESET }} run -DTAU_BUILD_JOBS=\${{ env.TAU_BUILD_JOBS }} \\"$'\n'
	line+="$cl_lines"
	[ "$cl_run" = "$line" ] \
		|| fail "the step 'Build and test' of $cl_job is not as expected."$'\n'"Expected:"$'\n'"$line"$'\n'"Got:"$'\n'"$cl_run"
	has_line "$cl" "          - compiler: cl" || fail "$cl_job has no leg with cl"
	# An option can decide which tests exist and which ones have the label.
	cl_arguments -v line "$script_run"
	cl_arguments -v other "$cl_run"
	[ "$line" = "$other" ] \
		|| fail "$script_job and $cl_job configure with other options:"$'\n'"$line"$'\n'"and"$'\n'"$other"

	# The script job runs as the cl leg of the other job does.
	has_line "$script" '      PRESET: release-msvc-cl-all-ci-tests' \
		|| fail "$script_job has another preset than release-msvc-cl-all-ci-tests"
	has_line "$cl" "      PRESET: \${{ matrix.compiler == 'clang-cl' && 'release-msvc-all-ci-tests-clang-cl' || 'release-msvc-cl-all-ci-tests' }}" \
		|| fail "$cl_job maps matrix.compiler to other presets"
	for line in needs runs-on; do
		matching_lines -v step "^    $line:" "$script"
		matching_lines -v other "^    $line:" "$cl"
		[ "$step" = "$other" ] \
			|| fail "$script_job and $cl_job have other values of $line"
	done
	job_permissions -v line "$script"
	job_permissions -v other "$cl"
	[ "$line" = "$other" ] \
		|| fail "$script_job and $cl_job have other permissions"
	matching_lines -v line '^    timeout-minutes: [0-9]+[[:space:]]*$' "$script"
	[ -n "$line" ] || fail "$script_job has no timeout-minutes"
	job_env -v line "$script"
	job_env -v other "$cl"
	matching_lines -v prefix '^CACHE_PREFIX=' "$line"
	other_lines -v line '^(PRESET|CACHE_PREFIX)=' "$line"
	other_lines -v other '^(PRESET|CACHE_PREFIX)=' "$other"
	[ "$line" = "$other" ] \
		|| fail "$script_job and $cl_job set other job variables"
	for step in "Setup Ninja" "Setup MSVC environment" \
			"Put the Visual Studio clang-cl first on PATH" \
			"Restore the dependency store (~/.tau/store)" "Install ccache" \
			"Keep one ccache entry" "Restore ccache" "Save ccache" \
			"Install oras for the dependency store" "Log in to the dependency store"; do
		job_step -v line "$script" "$step"
		job_step -v other "$cl" "$step"
		[ -n "$line" ] || fail "$script_job has no step '$step'"
		[ "$line" = "$other" ] \
			|| fail "the step '$step' differs between $script_job and $cl_job"
	done
	[[ "$script" != *'Save the dependency store'* ]] \
		|| fail "$script_job saves the store, so the other jobs of its runner cannot save their packages"

	# GitHub restores an entry by its prefix, so no prefix starts another one.
	prefix="${prefix//CACHE_PREFIX=/}"
	[ -n "$prefix" ] || fail "$script_job has no CACHE_PREFIX"
	for other_prefix in "${caches}cl-" "${caches}clang-cl-"; do
		case "$prefix" in "$other_prefix"*) fail "$script_job uses the compiler cache $other_prefix" ;; esac
		case "$other_prefix" in "$prefix"*) fail "the prefix $prefix also reads $other_prefix" ;; esac
	done
	[ "$(grep -cxF "      CACHE_PREFIX: $prefix" "$TEST_WORKFLOW")" -eq 1 ] \
		|| fail "another job has the cache prefix $prefix"
}

# The checks of the script jobs that read only the files of the repository.
check_script_files() {
	local file uses count exclude cl_on lines line reports selected
	for file in "$TEST_WORKFLOW" "$DOCKERFILE" "$PRESETS"; do
		[ -f "$file" ] || fail "missing $file"
	done
	exclude="\${{ matrix.compiler == 'cl' && '-- -LE $SCRIPT_LABEL' || '' }}"
	cl_on="\${{ matrix.compiler == 'cl' && 'ON' || 'OFF' }}"
	lines="            -DTAU_PARSER_DEPS_FROM_STORE=ON \\"$'\n'
	lines+="            -DTAU_PARSER_TEST_SDK_MEASURE=$cl_on \\"$'\n'
	lines+="            -DTAU_PARSER_TEST_SDK_MAIN_SETTINGS=$cl_on \\"$'\n'
	lines+="            $exclude"
	check_script_pair windows-msvc-scripts windows-msvc ccache-windows-x86_64- \
		"$lines" \
		"-DTAU_PARSER_DEPS_FROM_STORE=ON -DTAU_PARSER_TEST_SDK_MEASURE=ON"
	check_script_pair windows-arm64-msvc-scripts windows-arm64-msvc ccache-windows-arm64- \
		"            -DTAU_PARSER_DEPS_FROM_STORE=ON $exclude" \
		"-DTAU_PARSER_DEPS_FROM_STORE=ON"

	# Another job that selects or excludes tests, or a filter in a preset, can
	# leave tests out. The wasm browser stage selects its tests by name.
	uses="$(grep -hE -- "$SCRIPT_LABEL|[[:space:]'\"](-LE|-E|-L|-R|-I|--label-exclude|--exclude-regex|--label-regex|--tests-regex|--tests-information)([[:space:]=]|\$)" \
		"$WORKFLOW_DIR"/*.yml "$DOCKERFILE" "$PRESETS" \
		| grep -vE '^[[:space:]]*#|grep -E')"
	# The ASan job repeats a part of the tests, so its label leaves none out.
	line=$'\t''{ ctest --test-dir build/release-asan -L asan -j ${BUILD_JOBS} --no-tests=error --output-on-failure || rc=$?; } && \'
	split_lines "$uses"
	uses='' count=0 selected=0
	for file in ${TEXT_LINES[@]+"${TEXT_LINES[@]}"}; do
		if [ "$file" = "$line" ]; then count=$((count + 1))
		else uses+="${uses:+$'\n'}$file" selected=$((selected + 1))
		fi
	done
	[ "$count" -eq 1 ] \
		|| fail "expected one line that runs the tests with the label asan:"$'\n'"$line"
	# A test can ignore the exit code of its program, so a report file fails
	# the stage.
	reports='&& mkdir -p build/release-asan/asan && rc=0 && export ASAN_OPTIONS="log_path=$PWD/build/release-asan/asan/report" && '
	file="${line#$'\t'}"
	reports+="${file% \\} "
	reports+='for report in build/release-asan/asan/report*; do if [ -f "$report" ]; then echo "ASan report $report:"; cat "$report"; [ $rc -ne 0 ] || rc=1; fi; done && exit $rc'
	docker_stage -v lines linux-asan
	[[ "$lines" == *"$reports" ]] \
		|| fail "the Dockerfile stage linux-asan does not fail on an ASan report, expected at its end:"$'\n'"$reports"
	[ "$selected" -eq 6 ] \
		|| fail "expected 6 lines that select or exclude tests, found $selected:"$'\n'"$uses"
	! grep -qE '"exclude"[[:space:]]*:' "$PRESETS" || fail "a preset excludes tests"
	# A file list of the presets is a list, a test filter is an object. A name
	# inside a filter is no name of a preset.
	uses="$(awk '
		{
			s = $0
			while (match(s, /"name"[[:space:]]*:[[:space:]]*"[^"]*"|"filter"|"include"[[:space:]]*:[[:space:]]*([{]|$)|[{}]/)) {
				t = substr(s, RSTART, RLENGTH); s = substr(s, RSTART + RLENGTH)
				if (t == "{") depth++
				else if (t == "}") { depth--; if (in_filter && depth <= filter_depth) in_filter = 0 }
				else if (t == "\"filter\"") { in_filter = 1; filter_depth = depth }
				else if (t ~ /^"include"/) { print name; if (t ~ /[{]$/) depth++ }
				else if (!in_filter) {
					name = t; sub(/^"name"[[:space:]]*:[[:space:]]*"/, "", name); sub(/"$/, "", name)
				}
			}
		}
	' "$PRESETS")"
	[ "$uses" = "_wasm-threads-tests" ] \
		|| fail "only _wasm-threads-tests may select its tests in a preset, found:"$'\n'"$uses"
}

# An exit before the tests, in the step 'Build and test' of the cl job
# $FIXTURE_JOB.
fixture_cl_exit() {
	awk -v job="  $FIXTURE_JOB:" '
		/^  [A-Za-z0-9_-]+:/ { in_job = ($0 == job) }
		{ print }
		in_job && step && $0 == "        run: |" { print "          exit 0"; step = 0 }
		{ step = in_job && ($0 == "      - name: Build and test") }
	' "$1"
}
fixture_x64_cl_exit() { FIXTURE_JOB=windows-msvc fixture_cl_exit "$1"; }
fixture_arm64_cl_exit() { FIXTURE_JOB=windows-arm64-msvc fixture_cl_exit "$1"; }
# A test filter in a preset other than _wasm-threads-tests.
fixture_preset_include() {
	awk '{ print } !done && /"name": "devel-wasm-tests",/ {
		print "\t\t\t\"filter\": { \"include\": { \"name\": \"doctest\" } },"; done = 1 }' "$1"
}
# An ASan stage that selects its tests with another label.
fixture_asan_label() { sed 's/ -L asan / -L threads /' "$1"; }
# An ASan stage that prints a report file and passes.
fixture_asan_report() { sed 's/ \[ \$rc -ne 0 \] || rc=1;//' "$1"; }
# An ASan stage that gives the programs no report folder.
fixture_asan_log_path() { sed '/export ASAN_OPTIONS=/d' "$1"; }
check_script_fixtures() {
	fixture_case check_script_files
	fixture_case check_script_files .github/workflows/test-release.yml fixture_x64_cl_exit \
		"the step 'Build and test' of windows-msvc is not as expected"
	fixture_case check_script_files .github/workflows/test-release.yml fixture_arm64_cl_exit \
		"the step 'Build and test' of windows-arm64-msvc is not as expected"
	fixture_case check_script_files CMakePresets.json fixture_preset_include \
		"only _wasm-threads-tests may select its tests in a preset"
	fixture_case check_script_files Dockerfile fixture_asan_label \
		"expected one line that runs the tests with the label asan"
	fixture_case check_script_files Dockerfile fixture_asan_report \
		"the Dockerfile stage linux-asan does not fail on an ASan report"
	fixture_case check_script_files Dockerfile fixture_asan_log_path \
		"the Dockerfile stage linux-asan does not fail on an ASan report"
}

# Both jobs of a pair use one regex for the label and one set of options, so
# ctest divides the tests.
check_script_job() {
	local ctest="$1" build="$2" all with without twice sdk
	[ -f "$build/CMakeCache.txt" ] || fail "missing $build/CMakeCache.txt"
	check_script_fixtures
	check_script_files

	# The lists that ctest makes of the configured tests.
	all="$(ctest_names "$ctest" "$build")"
	with="$(ctest_names "$ctest" "$build" -L "$SCRIPT_LABEL")"
	without="$(ctest_names "$ctest" "$build" -LE "$SCRIPT_LABEL")"
	[ -n "$all" ] || fail "ctest lists no test in $build"
	[ -n "$with" ] || fail "no test has the label $SCRIPT_LABEL"
	[ -n "$without" ] || fail "each test has the label $SCRIPT_LABEL"
	twice="$(printf '%s\n%s\n' "$with" "$without" | LC_ALL=C sort | uniq -d)"
	[ -z "$twice" ] || fail "these tests run in both jobs: $(echo $twice)"
	[ "$(printf '%s\n%s\n' "$with" "$without" | LC_ALL=C sort)" = "$all" ] \
		|| fail "the tests of both jobs are not all tests"
	# This test reads objects of the main build only when it has the measures.
	sdk=sdk_consumer_no_net
	if grep -qxF "$sdk" <<<"$all"; then
		if grep -qE '^TAU_PARSER_TEST_SDK_MEASURE:[A-Z]+=ON[[:space:]]*$' "$build/CMakeCache.txt"; then
			grep -qxF "$sdk" <<<"$without" || fail "$sdk has the measures, but the script job runs it"
		else
			grep -qxF "$sdk" <<<"$with" || fail "$sdk has no measures, but the cl job runs it"
		fi
	fi
	echo "release-workflow self-check: the script job runs $(grep -c . <<<"$with") of $(grep -c . <<<"$all") tests" >&2
	exit 0
}

if [ "${1:-}" = script-job ]; then
	[ $# -eq 3 ] || fail "usage: script-job <ctest> <build folder>"
	check_script_job "$2" "$3"
elif [ "${1:-}" = ccache-base ]; then
	check_ccache_base
elif [ "${1:-}" = tool-cache ]; then
	check_tool_cache
elif [ "${1:-}" = host-tgf ]; then
	check_host_tgf
elif [ "${1:-}" = wasm-websocket ]; then
	check_wasm_websocket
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
