#!/usr/bin/env bash
# Writes lower=true for the Test Release guard only after a full check, so
# each fault, empty answer and timeout lets the tests run. scripts/README.md
# names the rule, the modes closed and tested, and the variables.
set -u

remote="${CI_STACK_REMOTE:-origin}"
workflow="${CI_STACK_WORKFLOW:-test-release.yml}"
wait_seconds="${CI_STACK_WAIT:-120}"
# Each pause is two times the one before, so a late run costs few questions.
pause_seconds="${CI_STACK_PAUSE:-40}"
# The step has 5 minutes. No new question starts after this time.
limit_seconds="${CI_STACK_LIMIT:-180}"
max_job_calls="${CI_STACK_JOB_CALLS:-2}"
repo="${GITHUB_REPOSITORY:-}"
namespace="refs/ci-stack"
tab="$(printf '\t')"
newline="
"

note() { echo "ci-stack-position: $*" >&2; }

time_left() { [ "$SECONDS" -lt "$limit_seconds" ]; }

# Each question of the lookup goes through here, so none starts after the limit.
ask() {
	time_left || { note "no time left after ${limit_seconds} s"; return 1; }
	gh api -X GET "$@" < /dev/null
}

# Only a branch of the push list of the workflow can have a push run.
in_push_list() {
	case "$1" in
		feature/?*|issue/?*) return 0 ;;
	esac
	return 1
}

fetch_branches() {
	git fetch --quiet --no-tags --prune --filter=blob:none "$remote" \
		"+refs/heads/feature/*:${namespace}/feature/*" \
		"+refs/heads/issue/*:${namespace}/issue/*"
}

# Prints "<tip> <branch>" for each other branch that contains the commit $1
# and has another tip. A branch with the same tip is a copy, not a branch above.
# The top of a stack comes first, because its run never skips the tests.
branches_above() {
	local sha="$1" own="$2" refs tip name above="" tips="" order commit
	refs="$(git for-each-ref --contains "$sha" \
		--format='%(objectname) %(refname)' "${namespace}/")" || return 1
	while read -r tip name; do
		[ -n "$name" ] || continue
		[ "${name#${namespace}/}" != "$own" ] || continue
		[ "$tip" != "$sha" ] || continue
		above="${above}${tip} ${name#${namespace}/}${newline}"
		tips="${tips}${newline}${tip}"
	done <<EOF
$refs
EOF
	[ -n "$above" ] || return 0
	order="$(printf '%s\n' "^${sha}${tips}" | git rev-list --topo-order --stdin)" \
		|| return 1
	while read -r commit; do
		case "${newline}${above}" in
			*"${newline}${commit} "*) ;;
			*) continue ;;
		esac
		while read -r tip name; do
			[ "$tip" != "$commit" ] || printf '%s %s\n' "$tip" "$name"
		done <<EOF
$above
EOF
	done <<EOF
$order
EOF
}

# Succeeds when the branch $1 has a push run for its tip $2 that waits, runs,
# or ended with a result. A cancelled run tests nothing, so it does not count.
has_counted_run() {
	local branch="$1" tip="$2" runs run_branch run_sha run_event run_status run_conclusion
	runs="$(ask "repos/${repo}/actions/workflows/${workflow}/runs" \
		-f "branch=${branch}" -f "head_sha=${tip}" -f event=push -F per_page=20 \
		--jq '.workflow_runs[] | [.head_branch, .head_sha, .event, .status, (.conclusion // "none")] | @tsv')" \
		|| { note "cannot read the runs of ${branch}"; return 1; }
	while IFS="$tab" read -r run_branch run_sha run_event run_status run_conclusion; do
		[ "$run_branch" = "$branch" ] && [ "$run_sha" = "$tip" ] \
			&& [ "$run_event" = push ] || continue
		case "$run_status" in
			queued|in_progress|waiting|requested|pending) return 0 ;;
			completed)
				case "$run_conclusion" in
					success|failure) return 0 ;;
				esac
				;;
		esac
	done <<EOF
$runs
EOF
	return 1
}

# Exit 0 when a test job of the run $1 ended with success or failure, 1 when
# none did, 2 on a fault. The self-check compares the names with the workflow.
test_job_ended() {
	local id="$1" jobs job_status job_conclusion job_name
	jobs="$(ask "repos/${repo}/actions/runs/${id}/jobs" -F per_page=100 \
		--jq '.jobs[] | [.status, (.conclusion // "none"), .name] | @tsv')" \
		|| { note "cannot read the jobs of run ${id}"; return 2; }
	while IFS="$tab" read -r job_status job_conclusion job_name; do
		[ "$job_status" = completed ] || continue
		case "$job_conclusion" in
			success|failure) ;;
			*) continue ;;
		esac
		case "$job_name" in
			*" tests"|*" tests ("*) return 0 ;;
		esac
	done <<EOF
$jobs
EOF
	return 1
}

# Sets time_digits to the digits of the GitHub time $1, because a comparison of
# numbers is the same in each locale. Fails for another form.
read_time() {
	local d='[0123456789]'
	case "$1" in
		$d$d$d$d-$d$d-$d${d}T$d$d:$d$d:$d${d}Z) ;;
		*) note "a time of an unknown form: '$1'"; return 1 ;;
	esac
	time_digits="${1//[!0123456789]/}"
}

# Raises boundary to the newest time of a list for the branch $1. $2 names the
# list, and $3 is its smallest length. The other arguments are the question.
# The first line of the answer is "array" and the length.
raise_boundary() {
	local branch="$1" what="$2" least="$3" list kind count time ref
	shift 3
	list="$(ask "$@" -F per_page=100)" \
		|| { note "cannot read the ${what} of ${branch}"; return 1; }
	{
		IFS="$tab" read -r kind count
		# A full page can hide a newer time.
		if [ "$kind" != array ] || ! [ "$count" -ge "$least" ] || [ "$count" -ge 100 ]; then
			note "the ${what} of ${branch}: an unusable list (${kind} ${count})"
			return 1
		fi
		while IFS="$tab" read -r time ref; do
			if [ "$ref" != "refs/heads/${branch}" ]; then
				note "the ${what} of ${branch}: an entry of '${ref}'"
				return 1
			fi
			read_time "$time" || return 1
			[ "$time_digits" -le "$boundary" ] || boundary="$time_digits"
		done
	} <<EOF
$list
EOF
}

# Sets boundary to the last creation of the branch $1 or the last close of a
# pull request of it. An older run can belong to another use of the name.
read_boundary() {
	boundary=0
	raise_boundary "$1" "creations" 1 "repos/${repo}/activity" \
		-f "ref=refs/heads/$1" -f activity_type=branch_creation \
		--jq '[type, length], (.[] | [.timestamp, .ref]) | @tsv' \
		&& raise_boundary "$1" "closed pull requests" 0 "repos/${repo}/pulls" \
			-f state=closed -f "head=${repo%%/*}:$1" \
			--jq '[type, length], (.[] | [.closed_at, "refs/heads/" + .head.ref]) | @tsv'
}

# Prints "<id> <time>" for each earlier push run or run by hand of the branch
# $1 that ended with a result. The run of this push has the commit $2, so no run
# of that commit counts. The longest run comes first: a skipped run is short.
earlier_runs() {
	local branch="$1" sha="$2" runs
	local id run_branch run_sha run_event run_status run_conclusion run_time
	runs="$(ask "repos/${repo}/actions/workflows/${workflow}/runs" \
		-f "branch=${branch}" -F per_page=100 \
		--jq 'def minutes: (((.[0:4] | tonumber) * 12 + (.[5:7] | tonumber)) * 31
				+ (.[8:10] | tonumber)) * 1440
				+ (.[11:13] | tonumber) * 60 + (.[14:16] | tonumber);
			.workflow_runs
			| sort_by((.run_started_at // .created_at | minutes) - (.updated_at | minutes))
			| .[] | [.id, .head_branch, .head_sha, .event, .status, (.conclusion // "none"), .created_at]
			| @tsv')" \
		|| { note "cannot read the runs of ${branch}"; return 1; }
	while IFS="$tab" read -r id run_branch run_sha run_event run_status run_conclusion run_time; do
		[ "$run_branch" = "$branch" ] && [ "$run_sha" != "$sha" ] \
			&& [ "$run_status" = completed ] || continue
		case "$run_event" in
			push|workflow_dispatch) ;;
			*) continue ;;
		esac
		case "$run_conclusion" in
			success|failure) printf '%s %s\n' "$id" "$run_time" ;;
		esac
	done <<EOF
$runs
EOF
}

# Succeeds when one of the runs $2 of the branch $1 ran tests after the last
# creation of the branch and after its last closed pull request.
# A run past the limit only adds tests.
earlier_run_tested() {
	local branch="$1" runs="$2" calls=0 rc id run_time run_digits time_digits boundary=""
	while read -r id run_time; do
		read_time "$run_time" || return 1
		run_digits="$time_digits"
		[ -z "$boundary" ] || [ "$run_digits" -gt "$boundary" ] || continue
		if [ "$calls" -ge "$max_job_calls" ]; then
			note "the limit ends the search after ${calls} runs of ${branch}"
			return 1
		fi
		calls=$((calls + 1))
		rc=0
		test_job_ended "$id" || rc=$?
		case "$rc" in
			0) ;;
			1) continue ;;
			*) return 1 ;;
		esac
		if [ -z "$boundary" ]; then
			read_boundary "$branch" || return 1
		fi
		if [ "$run_digits" -gt "$boundary" ]; then
			note "run ${id} of ${branch} ran tests"
			return 0
		fi
	done <<EOF
$runs
EOF
	return 1
}

lookup() {
	local event="${GITHUB_EVENT_NAME:-}" ref="${GITHUB_REF:-}" sha="${GITHUB_SHA:-}"
	local output="${GITHUB_OUTPUT:-}" own above tip branch deadline earlier=""
	local round=0 count left pause="$pause_seconds"
	if [ "$event" != push ]; then
		note "event '${event}': the tests run"
		return 0
	fi
	case "$ref" in
		refs/heads/*) own="${ref#refs/heads/}" ;;
		*) own="" ;;
	esac
	if ! in_push_list "$own"; then
		note "ref '${ref}' never skips: the tests run"
		return 0
	fi
	case "$sha" in
		''|*[!0-9a-f]*) note "fault: no commit hash in GITHUB_SHA: the tests run"; return 0 ;;
	esac
	if [ -z "$repo" ] || [ -z "$output" ]; then
		note "fault: GITHUB_REPOSITORY or GITHUB_OUTPUT is empty: the tests run"
		return 0
	fi
	# The name of a new branch can have old runs of a deleted branch.
	if [ "${CI_STACK_CREATED:-}" != false ]; then
		note "the push created ${own}, or the event does not tell it: the tests run"
		return 0
	fi

	deadline=$((SECONDS + wait_seconds))
	while :; do
		# A failed fetch leaves old refs, so this round makes no decision.
		if fetch_branches; then
			if ! above="$(branches_above "$sha" "$own")"; then
				note "fault: cannot list the branches that contain ${sha}: the tests run"
				return 0
			fi
			if [ -z "$above" ]; then
				note "no branch above ${sha}: the tests run"
				return 0
			fi
			if [ -z "$earlier" ]; then
				earlier="$(earlier_runs "$own" "$sha")" || earlier=""
				if [ -z "$earlier" ]; then
					note "no earlier run of ${own} with a result: the tests run"
					return 0
				fi
			fi
			# One question for each round: the top first, then the next branch.
			count=0
			while read -r tip branch; do count=$((count + 1)); done <<EOF
$above
EOF
			left=$((round % count))
			while read -r tip branch; do
				[ "$left" -gt 0 ] || break
				left=$((left - 1))
			done <<EOF
$above
EOF
			if has_counted_run "$branch" "$tip"; then
				if ! earlier_run_tested "$own" "$earlier"; then
					note "no earlier run of ${own} with tests: the tests run"
					return 0
				fi
				note "branch ${branch} (${tip}) contains ${sha} and has a push run: the tests of this branch skip"
				echo "lower=true" >> "$output" \
					|| note "fault: cannot write ${output}: the tests run"
				return 0
			fi
			round=$((round + 1))
		else
			note "the fetch failed: no decision in this round"
		fi
		left=$((deadline - SECONDS))
		[ "$left" -gt 0 ] && time_left || break
		[ "$pause" -le "$left" ] || pause="$left"
		sleep "$pause"
		pause=$((pause * 2))
	done
	note "no branch above with a push run in ${wait_seconds} s: the tests run"
	return 0
}

# Exit 0 when the run $1 ran its tests, 1 when it skipped them, 2 on a fault.
# A run that skipped them has no job other than the guard that ran.
run_tested() {
	local id="$1" jobs job_status job_conclusion ran=0
	jobs="$(gh api -X GET "repos/${repo}/actions/runs/${id}/jobs" -F per_page=100 \
		--jq '.jobs[] | [.status, (.conclusion // "none")] | @tsv' < /dev/null)" \
		|| { note "cannot read the jobs of run ${id}"; return 2; }
	while IFS="$tab" read -r job_status job_conclusion; do
		[ -n "$job_status" ] || continue
		[ "$job_conclusion" = skipped ] || ran=$((ran + 1))
	done <<EOF
$jobs
EOF
	[ "$ran" -ge 2 ] && return 0
	return 1
}

# Succeeds when the newest run of the branch $1 ran its tests.
base_tests_ran() {
	local branch="$1" runs id run_branch run_event run_status run_conclusion newest=""
	runs="$(gh api -X GET "repos/${repo}/actions/workflows/${workflow}/runs" \
		-f "branch=${branch}" -F per_page=20 \
		--jq '.workflow_runs[] | [.id, .head_branch, .event, .status, (.conclusion // "none")] | @tsv')" \
		|| { note "cannot read the runs of ${branch}"; return 1; }
	while IFS="$tab" read -r id run_branch run_event run_status run_conclusion; do
		[ "$run_branch" = "$branch" ] || continue
		case "$run_event" in
			push|workflow_dispatch) newest="$id"; break ;;
		esac
	done <<EOF
$runs
EOF
	if [ -z "$newest" ]; then
		note "no push run and no run by hand of ${branch}"
		return 1
	fi
	if [ "$run_conclusion" = cancelled ]; then
		note "the newest run ${newest} of ${branch} is cancelled"
		return 1
	fi
	if [ "$run_event" = workflow_dispatch ]; then
		note "the newest run ${newest} of ${branch} is a run by hand, and it never skips"
		return 0
	fi
	if run_tested "$newest"; then
		note "the newest run ${newest} of ${branch} ran its tests"
		return 0
	fi
	note "the newest run ${newest} of ${branch} ran no test, or its jobs are unreadable"
	return 1
}

# The nightly gate: succeeds when the newest completed push run or run by hand
# of the commit CI_STACK_SHA that ran its tests passed. A pull request run can
# test another tree, and a lower run of a stack skips its tests.
tested() {
	local sha="${CI_STACK_SHA:-}" runs id run_sha run_event run_status run_conclusion rc
	case "$sha" in
		''|*[!0-9a-f]*) gate_error "no commit hash in CI_STACK_SHA"; return 1 ;;
	esac
	if [ -z "$repo" ]; then
		gate_error "GITHUB_REPOSITORY is empty"
		return 1
	fi
	# With a status filter, GitHub leaves some finished runs out of its answer.
	runs="$(gh api -X GET "repos/${repo}/actions/workflows/${workflow}/runs" \
		-f "head_sha=${sha}" -F per_page=100 \
		--jq '.workflow_runs[] | [.id, .head_sha, .event, .status, (.conclusion // "none")] | @tsv')" \
		|| { gate_error "cannot read the runs of ${sha}"; return 1; }
	while IFS="$tab" read -r id run_sha run_event run_status run_conclusion; do
		[ "$run_sha" = "$sha" ] && [ "$run_status" = completed ] || continue
		case "$run_event" in
			push|workflow_dispatch) ;;
			*) continue ;;
		esac
		case "$id" in
			''|*[!0-9]*) gate_error "a run of ${sha} has no id"; return 1 ;;
		esac
		rc=0
		run_tested "$id" || rc=$?
		case "$rc" in
			0) ;;
			1) note "run ${id} skipped its tests"; continue ;;
			*) gate_error "cannot read the jobs of run ${id}"; return 1 ;;
		esac
		if [ "$run_conclusion" = success ]; then
			echo "Test Release run ${id} of ${sha} ran its tests and passed"
			return 0
		fi
		gate_error "Test Release run ${id} of ${sha} ran its tests and ended ${run_conclusion}"
		return 1
	done <<EOF
$runs
EOF
	gate_error "no completed Test Release run of ${sha} ran its tests"
	return 1
}

gate_error() { echo "::error::$*"; }

closed() {
	local base="${CI_STACK_BASE:-}"
	if ! in_push_list "$base"; then
		note "base '${base}' never skips: nothing to start"
		return 0
	fi
	if [ -z "$repo" ]; then
		note "fault: GITHUB_REPOSITORY is empty"
		return 1
	fi
	base_tests_ran "$base" && return 0
	note "start ${workflow} on ${base}"
	gh api -X POST "repos/${repo}/actions/workflows/${workflow}/dispatches" \
		-f "ref=${base}" >/dev/null \
		|| { note "fault: cannot start ${workflow} on ${base}"; return 1; }
}

case "${1:-}" in
	'') lookup ;;
	closed) closed ;;
	tested) tested ;;
	*) note "unknown mode '$1'"; exit 2 ;;
esac
