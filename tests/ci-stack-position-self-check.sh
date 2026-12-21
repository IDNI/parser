#!/bin/bash
# Check the stack rule of scripts/ci-stack-position.sh with local repositories
# and a fake gh, and check the conditions of the Test Release jobs.
# It reaches no network. A process is slow on Windows, so it uses builtins.
set -u
# The cases read these names as their own input, so a value from outside
# changes a case or sends the output of the script out of the test folder.
unset REPO OUTPUT WAIT PAUSE REMOTE CREATED LIMIT JOB_CALLS

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="${SCRIPT_DIR}/.."
SCRIPT="${ROOT}/scripts/ci-stack-position.sh"
TEST_WORKFLOW="${ROOT}/.github/workflows/test-release.yml"
CLOSED_WORKFLOW="${ROOT}/.github/workflows/closed-pr-base-tests.yml"
NIGHTLY_WORKFLOW="${ROOT}/.github/workflows/nightly-packages.yml"
LOWER_CONDITION="needs.guard.outputs.lower != 'true'"
TAB=$'\t'
NL=$'\n'

fail() { echo "ci-stack-position self-check: $*" >&2; exit 1; }
note() { echo "ci-stack-position self-check: $*" >&2; }

for f in "$SCRIPT" "$TEST_WORKFLOW" "$CLOSED_WORKFLOW" "$NIGHTLY_WORKFLOW"; do
	[ -f "$f" ] || fail "missing $f"
done

# Sets the variable $1 to the text of the file $2.
slurp() { IFS= read -r -d '' "$1" < "$2" || :; }

# Sets MATCHES to the number of lines of the text $1 that match the regex $2.
count_lines() {
	local line
	MATCHES=0
	while IFS= read -r line; do
		[[ $line =~ $2 ]] && MATCHES=$((MATCHES + 1))
	done <<EOF
$1
EOF
}
has_line() { count_lines "$1" "$2"; [ "$MATCHES" -gt 0 ]; }

# Prints "<job> TAB <needs> TAB <job condition>" for each job of a workflow.
parse_jobs() {
	awk '
		function flush() {
			if (job == "") return
			gsub(/[[:space:]]+/, " ", needs); sub(/^ /, "", needs); sub(/ $/, "", needs)
			# A tab is white space for read, so an empty field is a dash.
			print job "\t" (needs == "" ? "-" : needs) "\t" (cond == "" ? "-" : cond)
		}
		/^jobs:/ { injobs = 1; next }
		injobs && /^[^ #]/ { injobs = 0 }
		!injobs { next }
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ {
			flush(); job = $1; sub(/:$/, "", job); needs = ""; cond = ""; mode = ""
			next
		}
		job == "" { next }
		/^    [A-Za-z_-]+:/ { mode = "" }
		/^    needs:/ {
			v = $0; sub(/^    needs:[[:space:]]*/, "", v); gsub(/[][,"\047]/, " ", v)
			needs = needs " " v
			if (v ~ /^[[:space:]]*$/) mode = "needs"
			next
		}
		/^    if:/ { v = $0; sub(/^    if:[[:space:]]*/, "", v); cond = v; mode = "if"; next }
		mode == "needs" && /^      - / {
			v = $0; sub(/^      - /, "", v); gsub(/["\047]/, "", v); needs = needs " " v
			next
		}
		mode == "if" && /^      / { v = $0; sub(/^ +/, "", v); cond = cond " " v; next }
		END { flush() }
	' "$1"
}

# Prints each run line of a workflow, or of one job of it, that puts an
# expression into the shell text.
expressions_in_run() {
	awk -v want="${2:-}" '
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ { job = $1; sub(/:$/, "", job); inrun = 0; next }
		want != "" && job != want { next }
		inrun {
			match($0, /^ */)
			if (RLENGTH > runindent || $0 ~ /^[[:space:]]*$/) {
				if ($0 ~ /\$\{\{/) print FILENAME ":" NR ": " $0
				next
			}
			inrun = 0
		}
		/^ +(- )?run:/ {
			if ($0 ~ /\$\{\{/) print FILENAME ":" NR ": " $0
			match($0, /^ */); runindent = RLENGTH; inrun = 1
		}
	' "$1"
}

# Prints the lines of one job of a workflow.
job_block() {
	awk -v want="$2" '
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ { job = $1; sub(/:$/, "", job); next }
		/^[^ #]/ { job = "" }
		job == want
	' "$1"
}

# Sets DEFAULT to the default number of the variable $1 of the script.
script_default() {
	[[ $SCRIPT_TEXT =~ \{$1:-([0-9]+)\} ]] || fail "$1 has no default number"
	DEFAULT="${BASH_REMATCH[1]}"
}

# One push can start a guard for each branch of a long stack at once, and all
# of them share the hourly call limit of the repository.
check_call_budget() {
	local wait pause time=0 rounds=1
	script_default CI_STACK_WAIT; wait="$DEFAULT"
	script_default CI_STACK_PAUSE; pause="$DEFAULT"
	[ "$pause" -gt 0 ] || fail "the lookup makes no pause"
	while [ "$time" -lt "$wait" ]; do
		time=$((time + pause)); pause=$((pause * 2)); rounds=$((rounds + 1))
	done
	script_default CI_STACK_JOB_CALLS
	# The earlier runs, the job lists, two lists of times, and the rounds.
	[ $((1 + DEFAULT + 2 + rounds)) -le 8 ] \
		|| fail "one lookup can make $((1 + DEFAULT + 2 + rounds)) calls"
}

# Each job other than the guard skips when lower is true: a job that needs the
# guard has the condition, and each other job needs a job that skips.
check_test_workflow() {
	local table job needs cond skip=" " changed reason n guard_found=0 status_fn
	table="$(parse_jobs "$TEST_WORKFLOW")"
	[ -n "$table" ] || fail "no job in $TEST_WORKFLOW"
	status_fn='always()|failure()|cancelled()|success()'
	while IFS="$TAB" read -r job needs cond; do
		if [ "$job" = guard ]; then
			guard_found=1
			GUARD_IF="${cond#>- }"
			[ "$needs" = - ] || fail "the guard needs '$needs'"
			continue
		fi
		[ "$needs" != - ] || fail "job $job needs no job, so it runs on a lower branch"
		case "$cond" in
			*always\(\)*|*failure\(\)*|*cancelled\(\)*|*success\(\)*)
				fail "job $job has a status function ($status_fn) in its condition: $cond" ;;
		esac
		case " $needs " in
			*" guard "*)
				# Another part of the condition can only narrow it, so an "or"
				# cannot run the job on a lower branch.
				case "$cond" in
					*"||"*) fail "job $job has an or in its condition: $cond" ;;
					"$LOWER_CONDITION"|"$LOWER_CONDITION && "*) skip="$skip$job " ;;
					*) fail "job $job needs the guard and has no condition $LOWER_CONDITION first" ;;
				esac
				;;
		esac
	done <<EOF
$table
EOF
	[ "$guard_found" = 1 ] || fail "no job guard in $TEST_WORKFLOW"
	changed=1
	while [ "$changed" = 1 ]; do
		changed=0
		while IFS="$TAB" read -r job needs cond; do
			case "$skip" in *" $job "*) continue ;; esac
			[ "$job" != guard ] || continue
			for n in $needs; do
				case "$skip" in
					*" $n "*) skip="$skip$job "; changed=1; break ;;
				esac
			done
		done <<EOF
$table
EOF
	done
	while IFS="$TAB" read -r job needs cond; do
		[ "$job" != guard ] || continue
		case "$skip" in
			*" $job "*) ;;
			*) fail "job $job does not skip on a lower branch (needs: $needs)" ;;
		esac
		case " $needs " in
			*" guard "*) reason="its condition $LOWER_CONDITION" ;;
			*) reason="its needs: $needs" ;;
		esac
		note "job $job skips on a lower branch through $reason"
	done <<EOF
$table
EOF

	local guard step limit
	guard="$(job_block "$TEST_WORKFLOW" guard)"
	step="${guard#*"        id: stack"}"
	step="${step%%"$NL      - "*}"
	has_line "$guard" '^      lower: \$\{\{ steps\.stack\.outputs\.lower \}\}[[:space:]]*$' \
		|| fail "the guard has no output lower of the step stack"
	has_line "$guard" '^        run: bash scripts/ci-stack-position\.sh[[:space:]]*$' \
		|| fail "the guard does not run scripts/ci-stack-position.sh"
	has_line "$step" '^          CI_STACK_CREATED: \$\{\{ github\.event\.created \}\}[[:space:]]*$' \
		|| fail "the guard does not give the field created of the push event"
	for n in actions contents pull-requests; do
		has_line "$guard" "^      $n: read[[:space:]]*\$" \
			|| fail "the guard has no permission $n: read"
	done
	[[ $step =~ timeout-minutes:\ ([0-9]+) ]] || fail "the stack lookup has no timeout"
	limit=$((BASH_REMATCH[1] * 60))
	script_default CI_STACK_LIMIT
	[ "$DEFAULT" -le $((limit - 60)) ] \
		|| fail "the lookup asks for $DEFAULT s, and its step ends after $limit s"
	# The permission is one more question, and a lower branch needs no answer.
	step="${guard#*"        id: permission"}"
	step="${step%%"$NL      - "*}"
	has_line "$step" "^        if: steps\.stack\.outputs\.lower != 'true'[[:space:]]*\$" \
		|| fail "the guard asks for the permission of the pusher on a lower branch"
	has_line "${guard%%"        id: permission"*}" '^        id: stack[[:space:]]*$' \
		|| fail "the guard asks for the permission of the pusher before the stack lookup"
	! has_line "$guard" '^      [a-z-]+: write' \
		|| fail "the guard asks for a write permission"
	count_lines "$guard" '^        continue-on-error: true[[:space:]]*$'
	[ "$MATCHES" -ge 2 ] || fail "a fault of the stack lookup can fail the guard"
	n="$(expressions_in_run "$TEST_WORKFLOW" guard)"
	[ -z "$n" ] || fail "the guard puts an expression into a shell command: $n"
}

# Sets TEST_JOBS and OTHER_JOBS to the job names that GitHub shows, one for
# each line. A job is a test job when it has the step "Build and test".
check_job_names() {
	local table job step matrix name
	TEST_JOBS="" OTHER_JOBS=""
	table="$(awk '
		function flush() { if (job != "") print job "\t" step "\t" matrix "\t" name }
		/^jobs:/ { injobs = 1; next }
		injobs && /^[^ #]/ { injobs = 0 }
		!injobs { next }
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ {
			flush(); job = $1; sub(/:$/, "", job); step = matrix = 0; name = ""
			next
		}
		/^    name:/ { name = $0; sub(/^    name:[[:space:]]*/, "", name); sub(/[[:space:]]+$/, "", name) }
		/^      matrix:/ { matrix = 1 }
		/^      - name: Build and test[[:space:]]*$/ { step = 1 }
		END { flush() }
	' "$TEST_WORKFLOW")"
	while IFS="$TAB" read -r job step matrix name; do
		case "$name" in
			*'${{'*) fail "job $job has an expression in its name: $name" ;;
			*" · tests"|*" · tests ("*")")
				[ "$step" = 1 ] || fail "job $job has the name of a test job and no step Build and test: $name"
				# GitHub adds the matrix values to the name.
				[ "$matrix" = 0 ] || name="$name (value)"
				TEST_JOBS="$TEST_JOBS$name$NL"
				;;
			*" · environment"|*" · host tgf"|*" · pusher permission")
				[ "$step" = 0 ] || fail "job $job has the step Build and test and no name of a test job: $name"
				OTHER_JOBS="$OTHER_JOBS$name$NL"
				;;
			*) fail "job $job has a name of an unknown kind: '$name'" ;;
		esac
	done <<EOF
$table
EOF
	[ -n "$TEST_JOBS" ] && [ -n "$OTHER_JOBS" ] || fail "no test job or no other job"
}

# Evaluates the concurrency group and GUARD_IF by the GitHub expression rules.
# A line of GROUP_CASES is "id|label|event|ref|head_ref|head repo|run id|want".
# It prints the lines group, cancel, case and error, with a tab between fields.
eval_concurrency() {
	awk '
		function fault(msg) { if (!err) print "error\t" msg; err = 1 }
		function tokenize(s,   i, j, n, c, t) {
			split("", tok); ntok = 0; i = 1; n = length(s)
			while (i <= n) {
				c = substr(s, i, 1); t = substr(s, i, 2)
				if (c == " " || c == "\t") { i++; continue }
				if (t == "&&" || t == "||" || t == "==" || t == "!=") { tok[++ntok] = t; i += 2; continue }
				if (c == "(" || c == ")" || c == "!" || c == ",") { tok[++ntok] = c; i++; continue }
				if (c == Q) {
					t = ""; i++
					while (1) {
						if (i > n) { fault("an open string in: " s); return }
						c = substr(s, i, 1)
						if (c == Q && substr(s, i + 1, 1) == Q) { t = t Q; i += 2; continue }
						i++
						if (c == Q) break
						t = t c
					}
					tok[++ntok] = Q t
					continue
				}
				if (c ~ /[A-Za-z_]/) {
					j = i
					while (j <= n && substr(s, j, 1) ~ /[A-Za-z0-9_.-]/) j++
					tok[++ntok] = substr(s, i, j - i); i = j
					continue
				}
				fault("an unknown character " c " in: " s); return
			}
		}
		# A value is "b1", "b0", "n" for null, or "s" and the text.
		function truthy(v) { return v != "b0" && v != "n" && v != "s" }
		function str(v) {
			if (v == "n") return ""
			if (v == "b1") return "true"
			if (v == "b0") return "false"
			return substr(v, 2)
		}
		function num(v) {
			if (v == "n" || v == "b0" || v == "s") return 0
			if (v == "b1") return 1
			if (v ~ /^s-?[0-9]+(\.[0-9]+)?$/) return substr(v, 2) + 0
			return "nan"
		}
		function equal(a, b,   x, y) {
			if (substr(a, 1, 1) == substr(b, 1, 1)) return tolower(a) == tolower(b)
			x = num(a); y = num(b)
			if (x == "nan" || y == "nan") return 0
			return x == y
		}
		function expect(t) { if (tok[pos] != t) fault("no " t " at token " pos); pos++ }
		function p_or(   v, w) {
			v = p_and()
			while (tok[pos] == "||") { pos++; w = p_and(); if (!truthy(v)) v = w }
			return v
		}
		function p_and(   v, w) {
			v = p_cmp()
			while (tok[pos] == "&&") { pos++; w = p_cmp(); if (truthy(v)) v = w }
			return v
		}
		function p_cmp(   v, w, op) {
			v = p_not()
			if (tok[pos] == "==" || tok[pos] == "!=") {
				op = tok[pos++]; w = p_not()
				v = (equal(v, w) == (op == "==")) ? "b1" : "b0"
			}
			return v
		}
		function p_not(   v) {
			if (tok[pos] != "!") return p_prim()
			pos++; v = p_not()
			return truthy(v) ? "b0" : "b1"
		}
		function p_prim(   t, v, a, b, f) {
			t = tok[pos++]
			if (t == "(") { v = p_or(); expect(")"); return v }
			if (substr(t, 1, 1) == Q) return "s" substr(t, 2)
			if (t == "true") return "b1"
			if (t == "false") return "b0"
			if (t == "null") return "n"
			if (tok[pos] == "(") {
				pos++; a = p_or(); expect(","); b = p_or(); expect(")")
				f = tolower(t)
				if (f == "startswith") return index(tolower(str(a)), tolower(str(b))) == 1 ? "b1" : "b0"
				if (f == "contains") return index(tolower(str(a)), tolower(str(b))) > 0 ? "b1" : "b0"
				fault("an unknown function " t); return "n"
			}
			if (t in ctx) return ctx[t]
			fault("an unknown name " t); return "n"
		}
		function evaluate(s,   v) {
			tokenize(s); pos = 1
			if (err) return "n"
			v = p_or()
			if (pos != ntok + 1) fault("extra text at token " pos " of: " s)
			return v
		}
		function render(s,   out, i, j) {
			out = ""
			while ((i = index(s, "${{")) > 0) {
				j = index(substr(s, i + 3), "}}")
				if (j == 0) { fault("an open expression in: " s); return out }
				out = out substr(s, 1, i - 1) str(evaluate(substr(s, i + 3, j - 1)))
				s = substr(s, i + j + 4)
			}
			return out s
		}
		BEGIN { Q = "\047" }
		/^concurrency:/ { inc = 1; next }
		inc && /^[^ #]/ { inc = 0 }
		!inc { next }
		/^  group:/ {
			v = $0; sub(/^  group:[[:space:]]*/, "", v); sub(/[[:space:]]+$/, "", v)
			if (v == ">-") { folded = 1; group = "" } else group = v
			next
		}
		folded && /^    / { v = $0; sub(/^ +/, "", v); sub(/[[:space:]]+$/, "", v); group = group (group == "" ? "" : " ") v; next }
		/^  [^ ]/ { folded = 0 }
		/^  cancel-in-progress:/ { v = $0; sub(/^  cancel-in-progress:[[:space:]]*/, "", v); sub(/[[:space:]]+$/, "", v); cancel = v }
		END {
			print "group\t" group
			print "cancel\t" cancel
			n = split(ENVIRON["GROUP_CASES"], lines, "\n")
			for (k = 1; k <= n && !err; k++) {
				if (lines[k] == "") continue
				split(lines[k], f, "|")
				split("", ctx)
				ctx["github.workflow"] = "sTest Release"
				ctx["github.repository"] = "sowner/repo"
				ctx["github.event_name"] = "s" f[3]
				ctx["github.ref"] = "s" f[4]
				ctx["github.head_ref"] = "s" f[5]
				ctx["github.event.pull_request.head.repo.full_name"] = f[6] == "" ? "n" : "s" f[6]
				ctx["github.run_id"] = "s" f[7]
				g = render(group)
				r = truthy(evaluate(ENVIRON["GUARD_IF"])) ? "run" : "skip"
				if (!err) print "case\t" f[1] "\t" f[2] "\t" f[8] "\t" f[4] "\t" f[7] "\t" g "\t" r
			}
		}
	' "$TEST_WORKFLOW"
}

# A pull_request run that the guard skips has its own group, so a second run
# of the same push does not cancel it. Each other run uses the group of its ref.
check_concurrency() {
	local cases out kind id label want ref run group guard text="" cancel="" expected
	[ -n "${GUARD_IF:-}" ] || fail "no guard condition"
	expected="\${{ github.workflow }}-\${{ !($GUARD_IF) && github.run_id || github.ref }}"
	cases="push1|a push to feature/x|push|refs/heads/feature/x|||101|ref
push2|a second push to feature/x|push|refs/heads/feature/x|||102|ref
master|a push to master|push|refs/heads/master|||103|ref
hand|a run by hand|workflow_dispatch|refs/heads/feature/x|||104|ref
pr1|a PR of feature/x|pull_request|refs/pull/7/merge|feature/x|owner/repo|105|run
pr2|a second run of the PR of feature/x|pull_request|refs/pull/7/merge|feature/x|owner/repo|106|run
issue|a PR of issue/x|pull_request|refs/pull/8/merge|issue/x|owner/repo|107|run
devel|a PR of devel|pull_request|refs/pull/9/merge|devel|owner/repo|108|run
develx|a PR of devel-x|pull_request|refs/pull/10/merge|devel-x|owner/repo|109|run
develxy|a PR of devel-x/y|pull_request|refs/pull/11/merge|devel-x/y|owner/repo|110|ref
other|a PR of tmp/x|pull_request|refs/pull/12/merge|tmp/x|owner/repo|111|ref
upper|a PR of Feature/x|pull_request|refs/pull/13/merge|Feature/x|owner/repo|112|run
fork|a fork PR of feature/x|pull_request|refs/pull/14/merge|feature/x|fork/repo|115|ref"
	out="$(GUARD_IF="$GUARD_IF" GROUP_CASES="$cases" eval_concurrency)" \
		|| fail "cannot evaluate the concurrency group: $out"
	while IFS="$TAB" read -r kind id label want ref run group guard; do
		case "$kind" in
			group) text="$id" ;;
			cancel) cancel="$id" ;;
			error) fail "the concurrency group: $id" ;;
			case)
				if [ "$want" = run ]; then
					[ "$group" = "Test Release-$run" ] \
						|| fail "$label: the group is '$group', not the group of its run"
					[ "$guard" = skip ] || fail "$label: the guard runs, so the run tests in its own group"
				else
					[ "$group" = "Test Release-$ref" ] \
						|| fail "$label: the group is '$group', not the group of its ref"
					[ "$guard" = run ] || fail "$label: the guard skips, so the run shares a group"
				fi
				printf -v "group_$id" '%s' "$group"
				note "concurrency: $label: guard $guard, group $group"
				;;
			*) fail "the concurrency group: unexpected line $kind" ;;
		esac
	done <<EOF
$out
EOF
	[ "$text" = "$expected" ] \
		|| fail "the condition of the concurrency group is not the guard condition negated:${NL}group:    $text${NL}expected: $expected"
	[ "$cancel" = true ] || fail "the concurrency group has cancel-in-progress '$cancel'"
	[ -n "${group_fork:-}" ] || fail "the concurrency group: not each case ran"
	[ "$group_push1" = "$group_push2" ] || fail "two pushes of one branch have two groups"
	[ "$group_pr1" != "$group_pr2" ] || fail "two skipped runs of one PR share a group"
}

# Prints the shell text of the run block of the step $1 of the closed PR
# workflow.
closed_step() {
	awk -v want="$1" '
		/^      - / { name = $0; sub(/^      - name: */, "", name); sub(/[[:space:]]+$/, "", name) }
		inrun && /^          / { sub(/^          /, ""); print; next }
		inrun && /^[[:space:]]*$/ { print ""; next }
		{ inrun = 0 }
		name == want && /^        run: \|[[:space:]]*$/ { inrun = 1 }
	' "$CLOSED_WORKFLOW"
}

# The job for a closed PR takes no script of the PR head and skips a fork.
check_closed_workflow() {
	local hits text line shape=""
	slurp text "$CLOSED_WORKFLOW"
	has_line "$text" '^  pull_request:[[:space:]]*$' \
		|| fail "the closed PR workflow does not use pull_request"
	has_line "$text" '^    types: \[ closed \][[:space:]]*$' \
		|| fail "the closed PR workflow runs for another event than closed"
	! has_line "$text" 'pull_request_target' \
		|| fail "the closed PR workflow uses pull_request_target"
	[ "$(awk '/^on:/ { on = 1; next } /^[^ #]/ { on = 0 } on && /^  [^ #]/' \
		"$CLOSED_WORKFLOW")" = "  pull_request:" ] \
		|| fail "the closed PR workflow has another trigger"
	! has_line "$text" 'head\.sha|head\.ref|github\.head_ref|refs/pull/' \
		|| fail "the closed PR workflow reads the PR head"
	has_line "$text" '^permissions: \{\}[[:space:]]*$' \
		|| fail "the closed PR workflow gives permissions to each job"
	has_line "$text" 'github\.event\.pull_request\.merged == false' \
		|| fail "the closed PR workflow runs for a merged PR"
	has_line "$text" 'github\.event\.pull_request\.head\.repo\.full_name == github\.repository' \
		|| fail "the closed PR workflow runs for a fork"
	count_lines "$text" '^ +ref:'
	[ "$MATCHES" = 1 ] || fail "the closed PR workflow checks out more than one ref"
	has_line "$text" '^          ref: refs/heads/\$\{\{ github\.event\.pull_request\.base\.ref \}\}[[:space:]]*$' \
		|| fail "the closed PR workflow checks out another ref than the base branch"
	has_line "$text" '^          persist-credentials: false[[:space:]]*$' \
		|| fail "the closed PR workflow keeps the token in the checkout"
	# Only a base that is gone skips the later steps, and no fault is hidden.
	while IFS= read -r line; do
		case "$line" in
			"      - "*) shape="$shape step" ;;
			"        id: base"*) shape="$shape base" ;;
			"        if: steps.base.outputs.gone != 'true'"*) shape="$shape not-gone" ;;
			"        if:"*) shape="$shape other-if" ;;
			*continue-on-error:*) shape="$shape continue-on-error" ;;
		esac
	done <<EOF
$text
EOF
	[ "$shape" = " step base step not-gone step not-gone" ] \
		|| fail "the closed PR workflow has other step conditions:$shape"
	# Without the token, the branch lookup of a private repository always fails.
	count_lines "$text" '^          GH_TOKEN: \$\{\{ github\.token \}\}[[:space:]]*$'
	[ "$MATCHES" = 2 ] || fail "the branch lookup or the start of the tests has no token"
	LOOK_STEP="$(closed_step "Look for the base branch")"
	START_STEP="$(closed_step "Start the tests when the newest run of the base skipped them")"
	[ -n "$LOOK_STEP" ] && [ -n "$START_STEP" ] \
		|| fail "the closed PR workflow has no run block"
	hits="$(expressions_in_run "$CLOSED_WORKFLOW")"
	[ -z "$hits" ] || fail "the closed PR workflow puts an expression into a shell command: $hits"
}

# The nightly takes its test result from the mode tested, which ignores a run
# that skipped its tests.
check_nightly_workflow() {
	local gate hits
	gate="$(job_block "$NIGHTLY_WORKFLOW" check_tests)"
	[ -n "$gate" ] || fail "no job check_tests in $NIGHTLY_WORKFLOW"
	has_line "$gate" '^          sparse-checkout: scripts/ci-stack-position\.sh[[:space:]]*$' \
		|| fail "the nightly gate does not check out scripts/ci-stack-position.sh"
	has_line "$gate" '^          CI_STACK_SHA: \$\{\{ github\.sha \}\}[[:space:]]*$' \
		|| fail "the nightly gate does not read the commit of the run"
	has_line "$gate" '^        run: bash scripts/ci-stack-position\.sh tested[[:space:]]*$' \
		|| fail "the nightly gate does not run the mode tested"
	! has_line "$gate" '--jq' \
		|| fail "the nightly gate reads a run result of its own"
	hits="$(expressions_in_run "$NIGHTLY_WORKFLOW" check_tests)"
	[ -z "$hits" ] || fail "the nightly gate puts an expression into a shell command: $hits"
}

slurp SCRIPT_TEXT "$SCRIPT"
check_test_workflow
check_call_budget
check_job_names
check_concurrency
check_closed_workflow
check_nightly_workflow

tmp="$(mktemp -d "${TMPDIR:-/tmp}/ci-stack-position.XXXXXX")" || fail "cannot make a folder"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/home" "$tmp/bin" "$tmp/gh" "$tmp/step-script/scripts" "$tmp/step-no-script/scripts" \
	|| fail "cannot make the test folders"
export HOME="$tmp/home" GIT_CONFIG_NOSYSTEM=1

cat > "$tmp/bin/gh" <<'EOF'
#!/bin/bash
# The answers are in FAKE_GH_DIR. A job: "status conclusion name", a time: "time
# ref", a run: "id branch sha event status conclusion time minutes".
dir="$FAKE_GH_DIR"
tab=$'\t' cr=$'\r' lf=$'\n' crlf=$'\r\n' none='"none"'
line="$*"
echo "${line//$lf/ }" >> "$dir/calls"
method=GET path="" branch="" sha="" ref="" head="" kind="" status="" per_page=30 jq_text=""
[ "${1:-}" = api ] || exit 3
shift
while [ $# -gt 0 ]; do
	case "$1" in
		-X) method="$2"; shift ;;
		-f|-F)
			case "$2" in
				branch=*) branch="${2#branch=}" ;;
				head_sha=*) sha="${2#head_sha=}" ;;
				ref=*) ref="${2#ref=}" ;;
				head=*) head="${2#head=}" ;;
				state=*|activity_type=*) kind="${2#*=}" ;;
				status=*) status="${2#status=}" ;;
				per_page=*) per_page="${2#per_page=}" ;;
			esac
			shift ;;
		--jq) jq_text="$2"; shift ;;
		repos/*) path="$1" ;;
	esac
	shift
done

# Sets json to the answer in the form of the API, for the real --jq text.
to_json() {
	local a b c d e f g h i item list=""
	i=0
	while IFS="$tab" read -r a b c d e f g h; do
		i=$((i + 1))
		if [ "$1" = jobs ]; then
			item="{\"id\":$i,\"name\":\"${c:-job $i}\",\"status\":\"$a\",\"conclusion\":\"$b\"}"
		elif [ "$1" = refs ]; then
			item="{\"ref\":\"$a\",\"object\":{\"type\":\"commit\"}}"
		elif [ "$1" = created ]; then
			item="{\"timestamp\":\"$a\",\"ref\":\"$b\",\"activity_type\":\"branch_creation\"}"
		elif [ "$1" = closed-prs ]; then
			item="{\"number\":$i,\"closed_at\":\"$a\",\"head\":{\"ref\":\"${b#refs/heads/}\"}}"
		else
			item="{\"id\":$a,\"name\":\"Test Release\",\"head_branch\":\"$b\",\"head_sha\":\"$c\""
			item="$item,\"event\":\"$d\",\"status\":\"$e\",\"conclusion\":\"$f\""
			item="$item,\"created_at\":\"${g:-2026-12-01T00:00:00Z}\""
			item="$item,\"run_started_at\":\"2026-11-30T23:30:00Z\""
			item="$item,\"updated_at\":\"2026-12-01T00:${h:-10}:00Z\"}"
		fi
		list="$list${list:+,}$item"
	done < "$2"
	list="${list//$none/null}"
	case "$1" in
		jobs) json="{\"jobs\":[$list]}" ;;
		refs|created|closed-prs) json="[$list]" ;;
		*) json="{\"workflow_runs\":[$list]}" ;;
	esac
	[ ! -e "$dir/$1-no-list" ] || json='{}'
}

# Without jq: the lines that each --jq text of the script prints.
fixed_lines() {
	local a b c d e f g h i=0
	case "$1" in
		created|closed-prs)
			if [ -e "$dir/$1-no-list" ]; then
				printf 'object\t0\n'
				return
			fi
			while IFS= read -r a; do i=$((i + 1)); done < "$2"
			printf 'array\t%s\n' "$i"
			;;
	esac
	while IFS="$tab" read -r a b c d e f g h; do
		case "$1" in
			created|closed-prs) printf '%s\t%s\n' "$a" "$b" ;;
			jobs)
				case "$jq_text" in
					*.name*) printf '%s\t%s\t%s\n' "$a" "$b" "$c" ;;
					*) printf '%s\t%s\n' "$a" "$b" ;;
				esac
				;;
			own) printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$a" "$b" "$c" "$d" "$e" "$f" "$g" ;;
			refs) printf '%s\n' "$a" ;;
			lookup) printf '%s\t%s\t%s\t%s\t%s\n' "$b" "$c" "$d" "$e" "$f" ;;
			closed) printf '%s\t%s\t%s\t%s\t%s\n' "$a" "$b" "$d" "$e" "$f" ;;
			tested) printf '%s\t%s\t%s\t%s\t%s\n' "$a" "$c" "$d" "$e" "$f" ;;
		esac
	done < "$2"
}

answer() {
	local file="$2" json out
	[ -e "$file" ] || file=/dev/null
	[ -n "$jq_text" ] || exit 4
	if command -v jq >/dev/null 2>&1; then
		to_json "$1" "$file"
		out="$(jq -r "$jq_text" <<< "$json")" || exit 5
		# A native jq under Git Bash writes CRLF, and gh --jq writes LF.
		out="${out//$crlf/$lf}"; out="${out%$cr}"
		[ -z "$out" ] || printf '%s\n' "$out"
	else
		fixed_lines "$1" "$file"
	fi
}

key="${branch//\//_}"
if [ -e "$dir/slow" ]; then
	read -r slow < "$dir/slow"
	[[ "$path $sha" != *"$slow"* ]] || sleep 1
fi
case "$method $path" in
	"GET repos/owner/repo/git/matching-refs/heads/"*)
		[ ! -e "$dir/fail-refs" ] || exit 1
		# The URL ends at a "#", and the server decodes each %XX.
		prefix="${path#repos/owner/repo/git/matching-refs/}"
		prefix="${prefix%%#*}"
		printf -v prefix '%b' "${prefix//%/\\x}"
		: > "$dir/matching"
		while IFS= read -r line; do
			[[ $line != "refs/$prefix"* ]] || printf '%s\n' "$line" >> "$dir/matching"
		done < "$dir/refs"
		answer refs "$dir/matching"
		;;
	"POST "*/dispatches)
		[ ! -e "$dir/dispatch-fail" ] || exit 1
		printf '%s\n' "$ref" >> "$dir/dispatched"
		;;
	"GET "*/actions/runs/*/jobs)
		id="${path%/jobs}"; id="${id##*/}"
		[ -e "$dir/jobs-$id" ] || exit 1
		answer jobs "$dir/jobs-$id"
		;;
	"GET repos/owner/repo/activity")
		[ "$kind" = branch_creation ] && [[ $ref == refs/heads/?* ]] || exit 1
		[ ! -e "$dir/fail-created" ] || exit 1
		# A branch with no file of its own was created before its old run.
		key="${ref#refs/heads/}"; key="${key//\//_}"
		if [ ! -e "$dir/created-$key" ]; then
			printf '2026-11-30T12:00:00Z\t%s\n' "$ref" > "$dir/page"
			answer created "$dir/page"
		else
			answer created "$dir/created-$key"
		fi
		;;
	"GET repos/owner/repo/pulls")
		# Without the state, the server lists the open ones.
		[ "$kind" = closed ] || { answer closed-prs /dev/null; exit; }
		[[ $head == owner:?* ]] || exit 1
		[ ! -e "$dir/fail-closed-prs" ] || exit 1
		key="${head#owner:}"
		answer closed-prs "$dir/closed-${key//\//_}"
		;;
	"GET repos/owner/repo/actions/workflows/test-release.yml/runs")
		if [ -n "$branch" ] && [[ $jq_text == *created_at* ]]; then
			[ ! -e "$dir/fail-own-$key" ] || exit 1
			# With the status filter, the server leaves out some finished runs.
			[ -z "$status" ] || { answer own /dev/null; exit; }
			# A branch with no file of its own has one old run with tests.
			if [ -e "$dir/own-$key" ]; then
				n=0
				while [ "$n" -lt "$per_page" ] && IFS= read -r line; do
					printf '%s\n' "$line"
					n=$((n + 1))
				done < "$dir/own-$key" > "$dir/page"
			else
				printf '900\t%s\t%s\tpush\tcompleted\tsuccess\t2026-12-01T00:00:00Z\n' \
					"$branch" 0000 > "$dir/page"
			fi
			answer own "$dir/page"
		elif [ -n "$sha" ]; then
			[ ! -e "$dir/fail-$sha" ] || exit 1
			if [ -e "$dir/late-$sha" ]; then
				read -r n < "$dir/late-$sha"
				if [ "$n" -gt 0 ]; then
					echo $((n - 1)) > "$dir/late-$sha"
					answer lookup /dev/null
					exit
				fi
			fi
			if [ -n "$branch" ]; then
				answer lookup "$dir/runs-$sha"
			elif [ -n "$status" ]; then
				# The filtered answer misses the newest run of the commit.
				{ IFS= read -r line; while IFS= read -r line; do printf '%s\n' "$line"; done; } \
					< "$dir/runs-$sha" > "$dir/page"
				answer tested "$dir/page"
			else
				answer tested "$dir/runs-$sha"
			fi
		else
			[ ! -e "$dir/fail-branch-$key" ] || exit 1
			answer closed "$dir/branch-$key"
		fi
		;;
	*) exit 3 ;;
esac
EOF
chmod +x "$tmp/bin/gh" || fail "cannot make the fake gh"
if command -v jq >/dev/null 2>&1; then
	note "the fake gh applies each --jq text of the script with jq"
else
	note "no jq: the fake gh prints fixed lines, so no test reads the --jq texts"
fi

origin="$tmp/owner/repo"
git init -q --bare "$origin" || fail "cannot make the origin repository"

# mk and branch write the input of one git fast-import. Each variable of mk
# holds a mark until the import, and then the hash of its commit.
commits=""
marks=0
mk() { # <variable> [<variable of the parent>]
	marks=$((marks + 1))
	commits="$commits $1"
	printf -v "$1" ':%s' "$marks"
	{ printf 'commit refs/build/%s\nmark :%s\n' "$1" "$marks"
	  printf 'committer test <test@example.invalid> 1767225600 +0000\n'
	  printf 'data %s\n%s\n' "${#1}" "$1"
	  [ -z "${2:-}" ] || printf 'from %s\n' "${!2}"
	  echo; } >> "$tmp/import"
}
branch() { # <branch> <variable of the commit>
	printf 'reset refs/heads/%s\nfrom %s\n\n' "$1" "${!2}" >> "$tmp/import"
}
run_line() { # <branch> <sha> <event> <status> <conclusion>
	printf '1\t%s\t%s\t%s\t%s\t%s\n' "$1" "$2" "$3" "$4" "$5"
}

# One branch.
mk one_base; mk one one_base
branch feature/one one
# A chain of three. The top branch has a slash in its name.
mk a; mk b a; mk c b
branch feature/chain-a a; branch feature/chain-b b; branch issue/chain/top c
# A fix on the lower branch only.
mk fix_base; mk fix_low fix_base; mk fix_up fix_base
branch feature/fix-low fix_low; branch feature/fix-up fix_up
# Two branches on one base.
mk two_base; mk two_x two_base; mk two_y two_base
branch feature/two-base two_base; branch feature/two-x two_x; branch issue/two-y two_y
# A copy of the same commit under another name.
mk copy
branch feature/copy copy; branch issue/copy-2 copy
# A branch above that is outside the push list.
mk out_low; mk out_up out_low
branch feature/out-low out_low; branch tmp/out-up out_up
# Branches above with each kind of answer.
for kind in none cancelled late red empty fail other pr timeout; do
	mk "low_$kind"; mk "up_$kind" "low_$kind"
	branch "feature/$kind-low" "low_$kind"; branch "feature/$kind-up" "up_$kind"
done
# Two branches that each were above the other: the newest tip of x is above y.
mk cross_1; mk cross_y cross_1; mk cross_2 cross_y
branch feature/cross-x cross_2; branch feature/cross-y cross_y
# Three branches above one commit, and the names do not follow the stack.
mk slow_low; mk slow_1 slow_low; mk slow_2 slow_1; mk slow_3 slow_2
branch feature/slow-low slow_low; branch feature/slow-up-a slow_2
branch feature/slow-up-b slow_3; branch feature/slow-up-c slow_1
# The bases of the closed PR job that exist. The branch lookup lists each
# branch whose name starts with the base name, so some names start others.
mk closed_base
branch feature/skipped closed_base; branch feature/tested closed_base
branch feature/tested-more closed_base; branch feature/gone-later closed_base
branch 'feature/p%41#b' closed_base

for name in $commits; do
	printf 'get-mark %s\n' "${!name}" >> "$tmp/import"
done
git -C "$origin" -c fastimport.unpackLimit=1 fast-import --quiet \
	< "$tmp/import" > "$tmp/hashes" || fail "cannot import the commits"
for name in $commits; do
	read -r "$name" || fail "no hash of the commit $name"
	[[ ${!name} =~ ^[0-9a-f]{40,}$ ]] || fail "the commit $name has the hash '${!name}'"
done < "$tmp/hashes"
git -C "$origin" for-each-ref --format='%(refname)' refs/heads/ > "$tmp/gh/refs" \
	|| fail "cannot list the branches"

run_line feature/one "$one" push in_progress none > "$tmp/gh/runs-$one"
run_line feature/chain-b "$b" push completed success > "$tmp/gh/runs-$b"
run_line issue/chain/top "$c" push in_progress none > "$tmp/gh/runs-$c"
run_line feature/fix-up "$fix_up" push queued none > "$tmp/gh/runs-$fix_up"
run_line feature/two-x "$two_x" push in_progress none > "$tmp/gh/runs-$two_x"
run_line issue/two-y "$two_y" push completed success > "$tmp/gh/runs-$two_y"
{ run_line feature/copy "$copy" push in_progress none
  run_line issue/copy-2 "$copy" push in_progress none; } > "$tmp/gh/runs-$copy"
run_line tmp/out-up "$out_up" push completed success > "$tmp/gh/runs-$out_up"
run_line feature/cancelled-up "$up_cancelled" push completed cancelled > "$tmp/gh/runs-$up_cancelled"
run_line feature/late-up "$up_late" push queued none > "$tmp/gh/runs-$up_late"
echo 2 > "$tmp/gh/late-$up_late"
run_line feature/red-up "$up_red" push completed failure > "$tmp/gh/runs-$up_red"
: > "$tmp/gh/runs-$up_empty"
: > "$tmp/gh/fail-$up_fail"
run_line feature/someone-else "$up_other" push in_progress none > "$tmp/gh/runs-$up_other"
run_line feature/pr-up "$up_pr" pull_request in_progress none > "$tmp/gh/runs-$up_pr"
run_line feature/cross-x "$cross_2" push in_progress none > "$tmp/gh/runs-$cross_2"
run_line feature/cross-y "$cross_y" push completed success > "$tmp/gh/runs-$cross_y"
run_line feature/slow-up-c "$slow_1" push completed success > "$tmp/gh/runs-$slow_1"
printf 'completed\t%s\t%s\n' success "Setup · pusher permission" \
	success "Linux x86_64 · tests" > "$tmp/gh/jobs-900"

git clone -q --no-checkout "$origin" "$tmp/clone" 2>/dev/null || fail "cannot clone origin"

# <label> <lower|run> <ref> <sha> [<event>]: runs the lookup in the clone.
lookup_case() {
	local out="$tmp/output" got=run text
	: > "$out"
	( cd "$tmp/clone" && GITHUB_EVENT_NAME="${5:-push}" GITHUB_REF="$3" \
		GITHUB_SHA="$4" GITHUB_REPOSITORY="${REPO-owner/repo}" GITHUB_OUTPUT="${OUTPUT-$out}" \
		CI_STACK_WAIT="${WAIT:-0}" CI_STACK_PAUSE="${PAUSE:-0}" \
		CI_STACK_REMOTE="${REMOTE:-origin}" CI_STACK_CREATED="${CREATED-false}" \
		CI_STACK_LIMIT="${LIMIT:-180}" CI_STACK_JOB_CALLS="${JOB_CALLS:-2}" \
		PATH="$tmp/bin:$PATH" FAKE_GH_DIR="$tmp/gh" exec bash "$SCRIPT" ) 2>> "$tmp/log" \
		|| fail "$1: the script failed"
	slurp text "$out"
	case "$text" in
		"") ;;
		"lower=true$NL") got=lower ;;
		*) fail "$1: unexpected output: $text" ;;
	esac
	[ "$got" = "$2" ] || fail "$1: expected '$2', got '$got'"
}
# Sets MATCHES to the number of gh calls with the commit hash $1.
count_questions() {
	local text
	slurp text "$tmp/gh/calls"
	count_lines "$text" "head_sha=$1"
}

lookup_case "one branch" run refs/heads/feature/one "$one"
lookup_case "the own branch with a newer tip" run refs/heads/feature/one "$one_base"
lookup_case "chain: the lowest branch" lower refs/heads/feature/chain-a "$a"
lookup_case "chain: the middle branch" lower refs/heads/feature/chain-b "$b"
lookup_case "chain: the top branch with a slash" run refs/heads/issue/chain/top "$c"
lookup_case "a fix on the lower branch only" run refs/heads/feature/fix-low "$fix_low"
lookup_case "two branches on one base: the base" lower refs/heads/feature/two-base "$two_base"
lookup_case "two branches on one base: x" run refs/heads/feature/two-x "$two_x"
lookup_case "two branches on one base: y" run refs/heads/issue/two-y "$two_y"
lookup_case "a copy: the first name" run refs/heads/feature/copy "$copy"
lookup_case "a copy: the second name" run refs/heads/issue/copy-2 "$copy"
lookup_case "a branch above outside the push list" run refs/heads/feature/out-low "$out_low"
lookup_case "a branch above with no run" run refs/heads/feature/none-low "$low_none"
lookup_case "a branch above with a cancelled run" run refs/heads/feature/cancelled-low "$low_cancelled"
WAIT=30 lookup_case "a branch above with a run that starts late" lower \
	refs/heads/feature/late-low "$low_late"
count_questions "$up_late"
[ "$MATCHES" -eq 3 ] || fail "the late run needs three questions"
count_lines "$(cat "$tmp/gh/calls")" "branch=feature/late-low .*per_page=100"
[ "$MATCHES" -eq 1 ] || fail "the wait reads the earlier runs $MATCHES times"
lookup_case "a branch above with a red run" lower refs/heads/feature/red-low "$low_red"
lookup_case "an empty answer" run refs/heads/feature/empty-low "$low_empty"
lookup_case "a failed answer" run refs/heads/feature/fail-low "$low_fail"
lookup_case "a run of another branch" run refs/heads/feature/other-low "$low_other"
lookup_case "a pull_request run above" run refs/heads/feature/pr-low "$low_pr"
lookup_case "cross: the old tip of x" lower refs/heads/feature/cross-x "$cross_1"
lookup_case "cross: y" lower refs/heads/feature/cross-y "$cross_y"
lookup_case "cross: the new tip of x" run refs/heads/feature/cross-x "$cross_2"
# The refs of the chain are in the clone now. A failed fetch must not use them.
REMOTE="$tmp/missing.git" lookup_case "a failed fetch" run refs/heads/feature/chain-a "$a"
start=$SECONDS
# The second pause is two times the first and ends with the wait, so the lookup
# asks three times. It asks two times when one round takes 5 s or more.
WAIT=8 PAUSE=3 lookup_case "the wait ends" run refs/heads/feature/timeout-low "$low_timeout"
[ $((SECONDS - start)) -le 24 ] || fail "the wait of 8 s took $((SECONDS - start)) s"
count_questions "$up_timeout"
[ "$MATCHES" -ge 2 ] \
	|| fail "the lookup asks only once in its wait: a fault, or one round took 7 s or more"
[ "$MATCHES" -le 3 ] || fail "the lookup asks $MATCHES times in its wait, so its pauses are too short"
start=$SECONDS
WAIT=1 PAUSE=40 lookup_case "a pause longer than the wait" run refs/heads/feature/timeout-low "$low_timeout"
[ $((SECONDS - start)) -lt 40 ] || fail "a pause goes on after the wait"

: > "$tmp/gh/calls"
lookup_case "the base branch devel" run refs/heads/devel "$a"
lookup_case "a devel- branch" run refs/heads/devel-next "$a"
lookup_case "master" run refs/heads/master "$a"
lookup_case "a tag" run refs/tags/feature/chain-a "$a"
lookup_case "a run by hand" run refs/heads/feature/chain-a "$a" workflow_dispatch
lookup_case "a pull request" run refs/heads/feature/chain-a "$a" pull_request
lookup_case "no commit hash" run refs/heads/feature/chain-a ""
lookup_case "a commit hash with a quote" run refs/heads/feature/chain-a "$a'"
REPO="" lookup_case "no repository" run refs/heads/feature/chain-a "$a"
[ ! -s "$tmp/gh/calls" ] || fail "a run that never skips asked gh: $(cat "$tmp/gh/calls")"
# The output file of this case stays empty, so only gh shows a fault.
OUTPUT="" lookup_case "no output file" run refs/heads/feature/chain-a "$a"
[ ! -s "$tmp/gh/calls" ] || fail "no output file: the script asked gh: $(cat "$tmp/gh/calls")"
lookup_case "an unknown commit" run refs/heads/feature/chain-a \
	0123456789abcdef0123456789abcdef01234567

# The cases of the earlier runs of the own branch. Each one has a branch above
# with a run, so only the own runs let the tests run.
own_ref=refs/heads/feature/chain-a
own_sha=d0d0d0d0d0d0d0d0d0d0d0d0d0d0d0d0d0d0d0d0
# Lines "<id> <event> <status> <conclusion> [@<time>] [+<minutes>] [<branch>
# [<sha>]]", newest first. The run ends so many minutes after midnight.
own_runs() {
	local line id event status conclusion b sha time minutes
	: > "$tmp/gh/own-feature_chain-a"
	for line in "$@"; do
		read -r id event status conclusion b sha <<EOF
$line
EOF
		time=2026-12-01T00:00:00Z minutes=10
		case "$b" in @*) time="${b#@}"; read -r b sha <<< "$sha" ;; esac
		case "$b" in +*) minutes="${b#+}"; read -r b sha <<< "$sha" ;; esac
		printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$id" "${b:-feature/chain-a}" \
			"${sha:-$own_sha}" "$event" "$status" "$conclusion" "$time" "$minutes" \
			>> "$tmp/gh/own-feature_chain-a"
	done
}
# <created|closed> <time>...: the times that GitHub lists for the own branch.
own_times() {
	local file="$tmp/gh/$1-feature_chain-a" time
	shift
	: > "$file"
	for time in "$@"; do
		printf '%s\trefs/heads/feature/chain-a\n' "$time" >> "$file"
	done
}
# Fails when the calls since the last reset differ from the numbers for the
# list of runs, the job lists, the two lists of times and the branches above.
check_calls() { # <label> <runs> <job lists> <creations> <closed> <above>
	local text got="" pattern
	slurp text "$tmp/gh/calls"
	for pattern in 'branch=[^ ]+ -F per_page=100' '/actions/runs/[0-9]+/jobs' /activity /pulls head_sha=; do
		count_lines "$text" "$pattern"
		got="$got $MATCHES"
	done
	[ "$got" = " $2 $3 $4 $5 $6" ] || fail "$1: the calls are$got, expected $2 $3 $4 $5 $6"
	count_lines "$text" .
	[ "$MATCHES" = $(($2 + $3 + $4 + $5 + $6)) ] || fail "$1: $MATCHES calls"
	: > "$tmp/gh/calls"
}
named_jobs() { # <id> then "<conclusion> <name>"...
	local id="$1" job
	shift
	: > "$tmp/gh/jobs-$id"
	for job in "$@"; do
		printf 'completed\t%s\t%s\n' "${job%% *}" "${job#* }" >> "$tmp/gh/jobs-$id"
	done
}
# Sets MATCHES to the number of job lists that the script asked for.
count_job_calls() {
	local text
	slurp text "$tmp/gh/calls"
	count_lines "$text" '/actions/runs/[0-9]+/jobs'
}
named_jobs 901 "success Setup · pusher permission" "skipped Linux x86_64 · environment" \
	"skipped Linux x86_64 · tests"
named_jobs 902 "success Setup · pusher permission" "failure Linux x86_64 · environment" \
	"success macOS arm64 · environment" "skipped Linux x86_64 · tests" "cancelled macOS arm64 · tests"
named_jobs 903 "success Setup · pusher permission" "success Linux x86_64 · environment" \
	"failure Linux x86_64 · tests"
: > "$tmp/gh/jobs-905"
printf 'in_progress\tsuccess\tLinux x86_64 · tests\n' > "$tmp/gh/jobs-906"

: > "$tmp/gh/calls"
own_runs
WAIT=30 lookup_case "own runs: a new branch with a branch above" run $own_ref "$a"
check_calls "a branch with no earlier run" 1 0 0 0 0
own_runs "901 push completed success"
lookup_case "own runs: the only run skipped its tests" run $own_ref "$a"
own_runs "900 push completed cancelled"
lookup_case "own runs: the only run is cancelled" run $own_ref "$a"
own_runs "902 push completed failure"
lookup_case "own runs: a run failed in an environment job" run $own_ref "$a"
own_runs "901 push completed success" "900 push completed success"
lookup_case "own runs: an old run passed" lower $own_ref "$a"
own_runs "903 push completed failure"
lookup_case "own runs: a run failed in a test" lower $own_ref "$a"
own_runs "900 workflow_dispatch completed success"
lookup_case "own runs: a run by hand" lower $own_ref "$a"
own_runs "900 push completed success feature/chain-a $a"
lookup_case "own runs: a run of the pushed commit" run $own_ref "$a"
own_runs "900 push in_progress success"
lookup_case "own runs: a run in progress" run $own_ref "$a"
own_runs "904 push in_progress none" "900 push completed success"
lookup_case "own runs: a run in progress above a tested run" lower $own_ref "$a"
own_runs "900 pull_request completed success"
lookup_case "own runs: a pull request run" run $own_ref "$a"
own_runs "900 push completed success feature/chain-b"
lookup_case "own runs: a run of another branch" run $own_ref "$a"
own_runs "905 push completed success"
lookup_case "own runs: an empty job list" run $own_ref "$a"
own_runs "906 push completed success"
lookup_case "own runs: a test job with no end" run $own_ref "$a"
own_runs "904 push completed success" "900 push completed success"
lookup_case "own runs: an unreadable job list" run $own_ref "$a"
own_runs "900 push completed success"
: > "$tmp/gh/fail-own-feature_chain-a"
lookup_case "own runs: an unreadable run list" run $own_ref "$a"
rm -f "$tmp/gh/fail-own-feature_chain-a"

# The server cuts the list, and the script limits the reads of job lists.
own_lines=()
for ((i = 0; i < 100; i++)); do own_lines[i]="901 pull_request completed skipped"; done
own_runs "${own_lines[@]}" "900 push completed success"
lookup_case "own runs: an old run behind the page limit" run $own_ref "$a"
own_runs "${own_lines[@]:1}" "900 push completed success"
lookup_case "own runs: the last run of the page" lower $own_ref "$a"
own_runs "901 push completed success" "901 push completed success" "900 push completed success"
: > "$tmp/gh/calls"
JOB_CALLS=2 lookup_case "own runs: an old run behind the limit of the job lists" run $own_ref "$a"
count_job_calls
[ "$MATCHES" = 2 ] || fail "a limit of 2 job lists reads $MATCHES"
JOB_CALLS=3 lookup_case "own runs: the last run of the limit" lower $own_ref "$a"

# A skipped run is short, so the longest run comes first and saves job lists.
# Without jq, the fake gh does not sort.
if command -v jq >/dev/null 2>&1; then
	own_runs "901 push completed success" "901 push completed success" \
		"901 push completed success" "900 push completed success +40"
	: > "$tmp/gh/calls"
	lookup_case "own runs: a long run under short ones" lower $own_ref "$a"
	check_calls "the usual lower branch" 1 1 1 1 1
fi
# Two job lists and three rounds: the most calls of one branch. The rounds ask
# for the top, the next branch and the top again, so both have a late run. The
# third answer ends the wait, so a long wait costs time only on a slow machine.
own_runs "901 push completed success" "900 push completed success"
echo 1 > "$tmp/gh/late-$c"
echo 1 > "$tmp/gh/late-$b"
: > "$tmp/gh/calls"
WAIT=60 PAUSE=1 lookup_case "the calls of a late run" lower $own_ref "$a"
check_calls "the calls of a late run" 1 2 1 1 3
rm -f "$tmp/gh/late-$b" "$tmp/gh/late-$c"

# Some calls take 1 s, so the time limit ends the questions.
printf '/jobs\n' > "$tmp/gh/slow"
own_runs "901 push completed success" "901 push completed success" "901 push completed success" \
	"901 push completed success" "901 push completed success" "900 push completed success"
: > "$tmp/gh/calls"
LIMIT=2 JOB_CALLS=30 lookup_case "slow calls: the earlier runs" run $own_ref "$a"
count_job_calls
[ "$MATCHES" -le 2 ] || fail "a limit of 2 s reads $MATCHES slow job lists"
own_runs "900 push completed success"
: > "$tmp/gh/calls"
LIMIT=1 lookup_case "slow calls: the creation of the branch" run $own_ref "$a"
count_lines "$(cat "$tmp/gh/calls")" /activity
[ "$MATCHES" = 0 ] || fail "the lookup asks for the creation after its time limit"
printf '%s\n' "$slow_3" > "$tmp/gh/slow"
: > "$tmp/gh/calls"
start=$SECONDS
WAIT=30 LIMIT=1 lookup_case "slow calls: the branches above" run refs/heads/feature/slow-low "$slow_low"
[ $((SECONDS - start)) -lt 30 ] || fail "the rounds go on after the time limit"
count_questions ""
[ "$MATCHES" -le 1 ] || fail "a limit of 1 s asks $MATCHES slow questions about the branches above"
rm -f "$tmp/gh/slow"
: > "$tmp/gh/calls"
LIMIT=0 lookup_case "no time left: the list of runs" run $own_ref "$a"
[ ! -s "$tmp/gh/calls" ] || fail "the lookup asks gh after its time limit"
# The top comes first, and each round asks about one branch.
WAIT=30 lookup_case "the third branch above has a run" lower refs/heads/feature/slow-low "$slow_low"
order=""
while IFS= read -r line; do
	case "$line" in *head_sha=*) line="${line#*branch=}"; order="$order ${line%% *}" ;; esac
done < "$tmp/gh/calls"
[ "$order" = " feature/slow-up-b feature/slow-up-a feature/slow-up-c" ] \
	|| fail "the lookup asks about the branches above in the order$order"

# A run counts only after the last creation of the branch.
own_runs "900 push completed cancelled @2026-12-03T00:00:00Z" "900 push completed success"
own_times created 2026-12-02T00:00:00Z
lookup_case "created again: a cancelled run above an old tested run" run $own_ref "$a"
own_runs "902 push completed failure @2026-12-03T00:00:00Z" "900 push completed success"
lookup_case "created again: a run that failed before its tests" run $own_ref "$a"
own_runs "900 push completed success"
own_times created 2026-12-01T00:00:01Z
lookup_case "creation: 1 s after the run" run $own_ref "$a"
own_times created 2026-12-01T00:00:00Z
lookup_case "creation: in the second of the run" run $own_ref "$a"
own_times created 2026-11-30T23:59:59Z
lookup_case "creation: 1 s before the run" lower $own_ref "$a"
own_times created 2026-12-02T00:00:00Z 2026-11-01T00:00:00Z
lookup_case "creation: two entries, the newest first" run $own_ref "$a"
own_times created 2026-11-01T00:00:00Z 2026-12-02T00:00:00Z
lookup_case "creation: two entries, the oldest first" run $own_ref "$a"
own_runs "900 push completed success" "903 push completed failure @2026-12-03T00:00:00Z"
: > "$tmp/gh/calls"
lookup_case "creation: an old run, then a run after it" lower $own_ref "$a"
check_calls "two tested runs" 1 2 1 1 1
own_runs "900 push completed success" "901 push completed success" \
	"903 push completed failure @2026-12-03T00:00:00Z"
lookup_case "creation: an old run costs no job list" lower $own_ref "$a"
own_runs "900 push completed success"
own_times created
lookup_case "creation: no entry" run $own_ref "$a"
for time in "2026-11-30 00:00:00Z" 2026-11-30T00:00:00+00:00 2026-11-30T00:00:00.5Z none; do
	own_times created "$time"
	lookup_case "creation: the time '$time'" run $own_ref "$a"
done
printf '2026-11-30T00:00:00Z\trefs/heads/feature/chain\n' > "$tmp/gh/created-feature_chain-a"
lookup_case "creation: an entry of another branch" run $own_ref "$a"
own_times created 2026-11-30T00:00:00Z
for name in created closed-prs; do
	: > "$tmp/gh/fail-$name"
	lookup_case "an unreadable list: $name" run $own_ref "$a"
	rm -f "$tmp/gh/fail-$name"
	: > "$tmp/gh/$name-no-list"
	lookup_case "an answer with no list: $name" run $own_ref "$a"
	rm -f "$tmp/gh/$name-no-list"
done
own_runs "900 push completed success @yesterday"
lookup_case "own runs: a run with an unknown time" run $own_ref "$a"

# A run counts only after the last closed pull request of the branch.
own_runs "900 push completed success"
own_times closed 2026-12-01T00:00:01Z
lookup_case "closed pull request: after the run" run $own_ref "$a"
own_times closed 2026-12-01T00:00:00Z
lookup_case "closed pull request: in the second of the run" run $own_ref "$a"
own_times closed 2026-11-30T23:59:59Z
lookup_case "closed pull request: before the run" lower $own_ref "$a"
own_times closed 2026-11-29T00:00:00Z 2026-12-02T00:00:00Z
lookup_case "closed pull request: two entries" run $own_ref "$a"
own_times closed none
lookup_case "closed pull request: no time" run $own_ref "$a"
own_lines=()
for ((i = 0; i < 100; i++)); do own_lines[i]=2026-11-29T00:00:00Z; done
own_times closed "${own_lines[@]}"
lookup_case "closed pull requests: a full page" run $own_ref "$a"
own_times closed "${own_lines[@]:1}"
lookup_case "closed pull requests: the longest list" lower $own_ref "$a"
rm -f "$tmp/gh/closed-feature_chain-a" "$tmp/gh/created-feature_chain-a"

# Only the value false of the field created allows a skip.
own_runs "900 push completed success"
: > "$tmp/gh/calls"
CREATED=true lookup_case "created: a new branch with old tested runs" run $own_ref "$a"
CREATED="" lookup_case "created: no value" run $own_ref "$a"
CREATED=null lookup_case "created: an unknown value" run $own_ref "$a"
[ ! -s "$tmp/gh/calls" ] || fail "a created branch asked gh"
CREATED=false lookup_case "created: not a new branch" lower $own_ref "$a"

# The script must know each job name of the workflow. A run in which each other
# job passed ran no test, and one test job is enough.
named_jobs 907 "skipped Linux x86_64 · tests"
while IFS= read -r name; do
	[ -z "$name" ] || printf 'completed\tsuccess\t%s\n' "$name" >> "$tmp/gh/jobs-907"
done <<EOF
$OTHER_JOBS
EOF
own_runs "907 push completed success"
lookup_case "job names: each job that is no test job" run $own_ref "$a"
own_runs "908 push completed success"
while IFS= read -r name; do
	[ -n "$name" ] || continue
	named_jobs 908 "success $name"
	lookup_case "job names: $name" lower $own_ref "$a"
done <<EOF
$TEST_JOBS
EOF
rm -f "$tmp/gh/own-feature_chain-a"

# <label> <dispatch|none> <base>: compares the started tests with the wanted.
check_started() {
	local got=none text
	slurp text "$tmp/gh/dispatched"
	if [ -n "$text" ]; then
		[ "$text" = "$3$NL" ] || fail "$1: started the tests on '$text'"
		got=dispatch
	fi
	[ "$got" = "$2" ] || fail "$1: expected '$2', got '$got'"
}
# <label> <dispatch|none> <base> [<exit code>]: runs the mode closed.
closed_case() {
	local rc=0
	: > "$tmp/gh/dispatched"
	GITHUB_REPOSITORY="${REPO-owner/repo}" CI_STACK_BASE="$3" PATH="$tmp/bin:$PATH" \
		FAKE_GH_DIR="$tmp/gh" bash "$SCRIPT" closed 2>> "$tmp/log" || rc=$?
	[ "$rc" = "${4:-0}" ] || fail "$1: exit $rc, expected ${4:-0}"
	check_started "$1" "$2" "$3"
}
job_lines() { # <id> <conclusion>...
	local id="$1"
	shift
	: > "$tmp/gh/jobs-$id"
	for c in "$@"; do
		printf 'completed\t%s\n' "$c" >> "$tmp/gh/jobs-$id"
	done
}
closed_sha=c0c0c0c0c0c0c0c0c0c0c0c0c0c0c0c0c0c0c0c0
closed_runs() { # <branch> then lines "<id> <event> <status> <conclusion>"
	local b="$1" key line id event status conclusion
	key="${b//\//_}"
	shift
	: > "$tmp/gh/branch-$key"
	for line in "$@"; do
		read -r id event status conclusion <<EOF
$line
EOF
		printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$id" "$b" "$closed_sha" "$event" "$status" \
			"$conclusion" >> "$tmp/gh/branch-$key"
	done
}

closed_runs feature/skipped "11 pull_request completed skipped" "12 push completed success"
job_lines 12 success skipped skipped skipped
closed_runs feature/tested "21 push completed failure"
job_lines 21 success success failure skipped
closed_runs feature/cancelled "31 push completed cancelled"
job_lines 31 success success
closed_runs feature/by-hand "41 workflow_dispatch in_progress none" "42 push completed success"
job_lines 42 success skipped
closed_runs feature/no-jobs "51 push in_progress none"
closed_runs feature/guard-only "61 push in_progress none"
printf 'in_progress\tnone\n' > "$tmp/gh/jobs-61"
closed_runs feature/no-run
closed_runs feature/deep/name "71 push completed success"
job_lines 71 success skipped
closed_runs feature/env-failed "81 push completed failure" "82 push completed success"
job_lines 81 success failure skipped
job_lines 82 success skipped
: > "$tmp/gh/fail-branch-feature_failed"

: > "$tmp/gh/calls"
closed_case "closed: base devel" none devel
closed_case "closed: base master" none master
closed_case "closed: a base outside the list" none tmp/x
[ ! -s "$tmp/gh/calls" ] || fail "a base that never skips asked gh"
closed_case "closed: the newest push run skipped" dispatch feature/skipped
closed_case "closed: the newest push run tested" none feature/tested
closed_case "closed: the newest run failed in an environment job" none feature/env-failed
closed_case "closed: the newest run is cancelled" dispatch feature/cancelled
closed_case "closed: the newest run is a run by hand" none feature/by-hand
closed_case "closed: the jobs cannot be read" dispatch feature/no-jobs
closed_case "closed: only the guard runs" dispatch feature/guard-only
closed_case "closed: no run" dispatch feature/no-run
closed_case "closed: a base with a slash" dispatch feature/deep/name
closed_case "closed: the runs cannot be read" dispatch feature/failed
REPO="" closed_case "closed: no repository" none feature/skipped 1
rc=0
bash "$SCRIPT" no-such-mode 2>> "$tmp/log" || rc=$?
[ "$rc" = 2 ] || fail "an unknown mode: exit $rc, expected 2"

cp "$SCRIPT" "$tmp/step-script/scripts/" || fail "cannot copy the script"
printf '%s\n' "$LOOK_STEP" > "$tmp/look.sh"
printf '%s\n' "$START_STEP" > "$tmp/start.sh"
# <label> <dispatch|none> <base> <script|no-script> [<message> [<repository>]]:
# runs the run blocks of the closed PR workflow as GitHub does, in a checkout
# with or without the script. The branch lookup prints <message>, or nothing.
closed_step_case() {
	local text output
	: > "$tmp/gh/dispatched"
	: > "$tmp/step-output"
	GITHUB_REPOSITORY="${6:-owner/repo}" CI_STACK_BASE="$3" PATH="$tmp/bin:$PATH" \
		FAKE_GH_DIR="$tmp/gh" GITHUB_OUTPUT="$tmp/step-output" bash -e "$tmp/look.sh" \
		> "$tmp/look-log" 2>> "$tmp/log" || fail "$1: the branch lookup failed"
	slurp text "$tmp/look-log"
	case "$text" in
		"${5:-}"*) ;;
		*) fail "$1: the branch lookup does not print '$5' but '$text'" ;;
	esac
	[ -n "${5:-}" ] || [ -z "$text" ] || fail "$1: the branch lookup prints '$text'"
	slurp output "$tmp/step-output"
	case "$output" in
		"gone=true$NL") ;;
		"")
			( cd "$tmp/step-$4" && GITHUB_REPOSITORY=owner/repo CI_STACK_BASE="$3" \
				CI_STACK_WORKFLOW=test-release.yml PATH="$tmp/bin:$PATH" \
				FAKE_GH_DIR="$tmp/gh" exec bash -e "$tmp/start.sh" ) >> "$tmp/log" 2>&1 \
				|| fail "$1: the run block failed"
			;;
		*) fail "$1: unexpected output of the branch lookup: $output" ;;
	esac
	check_started "$1" "$2" "$3"
}
closed_step_case "closed step: the newest run skipped" dispatch feature/skipped script
closed_step_case "closed step: the newest run tested" none feature/tested script
closed_step_case "closed step: a base with no script" dispatch feature/tested no-script
closed_step_case "closed step: the base branch is gone" none feature/gone no-script "::notice::"
closed_step_case "closed step: no branch starts with the base name" none feature/vanished \
	no-script "::notice::"
closed_step_case "closed step: a base with % and # in its name" dispatch 'feature/p%41#b' no-script
closed_step_case "closed step: the repository is missing" dispatch feature/skipped script \
	"::warning::" owner/missing
: > "$tmp/gh/fail-refs"
closed_step_case "closed step: the branch lookup fails" dispatch feature/skipped script "::warning::"
rm -f "$tmp/gh/fail-refs"
if command -v jq >/dev/null 2>&1; then
	: > "$tmp/gh/refs-no-list"
	closed_step_case "closed step: the branch lookup gives no list" dispatch feature/gone \
		no-script "::warning::"
	rm -f "$tmp/gh/refs-no-list"
fi

: > "$tmp/gh/dispatch-fail"
closed_case "closed: the start fails" none feature/skipped 1

# <label> <pass|stop> <sha>: runs the test gate of the nightly.
tested_case() {
	local got=pass rc=0 out="$tmp/tested-output" text
	GITHUB_REPOSITORY="${REPO-owner/repo}" CI_STACK_SHA="$3" PATH="$tmp/bin:$PATH" \
		FAKE_GH_DIR="$tmp/gh" bash "$SCRIPT" tested > "$out" 2>> "$tmp/log" || rc=$?
	slurp text "$out"
	if [ "$rc" != 0 ]; then
		got=stop
		case "$NL$text" in
			*"$NL::error::"*) ;;
			*) fail "$1: the gate stops with no error line" ;;
		esac
	fi
	[ "$got" = "$2" ] || fail "$1: expected '$2', got '$got' ($text)"
}
# <sha> then lines "<id> <branch> <event> <conclusion>", the newest first.
tested_runs() {
	local sha="$1" line id b event conclusion
	shift
	: > "$tmp/gh/runs-$sha"
	for line in "$@"; do
		read -r id b event conclusion <<EOF
$line
EOF
		printf '%s\t%s\t%s\t%s\tcompleted\t%s\n' "$id" "$b" "$sha" "$event" "$conclusion" \
			>> "$tmp/gh/runs-$sha"
	done
}
# The commit hash of each nightly case. printf -v sets no array element in
# bash 3.2.
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18; do
	printf -v hash 'abc%037d' "$i"
	n_sha[$i]="$hash"
done

tested_runs "${n_sha[1]}" "101 master push success"
job_lines 101 success success success
tested_runs "${n_sha[2]}" "111 master push failure"
job_lines 111 success success failure skipped
tested_runs "${n_sha[3]}" "121 feature/x push success" "122 master push failure"
job_lines 121 success skipped skipped skipped
job_lines 122 success failure success
tested_runs "${n_sha[4]}" "130 feature/x pull_request skipped" \
	"131 feature/x push success" "132 master push success"
job_lines 130 skipped skipped skipped
job_lines 131 success skipped skipped
job_lines 132 success success success
tested_runs "${n_sha[5]}" "141 feature/x push success" "142 feature/x pull_request skipped"
job_lines 141 success skipped skipped
job_lines 142 skipped skipped
tested_runs "${n_sha[6]}"
: > "$tmp/gh/fail-${n_sha[7]}"
tested_runs "${n_sha[8]}" "171 master push success"
tested_runs "${n_sha[9]}" "181 master push cancelled" "182 master push success"
job_lines 181 success success cancelled
job_lines 182 success success success
tested_runs "${n_sha[10]}" "191 feature/x push success" "192 master push success"
job_lines 192 success success
# A run of another commit and a run in progress do not count.
{ printf '201\tmaster\t%s\tpush\tcompleted\tsuccess\n' "${n_sha[1]}"
  printf '202\tmaster\t%s\tpush\tcompleted\tfailure\n' "${n_sha[11]}"; } > "$tmp/gh/runs-${n_sha[11]}"
job_lines 201 success success
job_lines 202 success failure
{ printf '211\tmaster\t%s\tpush\tin_progress\tnone\n' "${n_sha[12]}"
  printf '212\tmaster\t%s\tpush\tcompleted\tsuccess\n' "${n_sha[12]}"; } > "$tmp/gh/runs-${n_sha[12]}"
job_lines 211 success success
job_lines 212 success success

tested_runs "${n_sha[18]}" "271 master push failure" "272 master push success"
job_lines 271 success failure
job_lines 272 success success
tested_case "nightly: a newer red run above a green one" stop "${n_sha[18]}"
tested_case "nightly: green with tests" pass "${n_sha[1]}"
tested_case "nightly: red with tests" stop "${n_sha[2]}"
tested_case "nightly: a newer skipped run above a red one" stop "${n_sha[3]}"
tested_case "nightly: a newer skipped run above a green one" pass "${n_sha[4]}"
tested_case "nightly: only a skipped run" stop "${n_sha[5]}"
tested_case "nightly: no run" stop "${n_sha[6]}"
tested_case "nightly: an unreadable run list" stop "${n_sha[7]}"
tested_case "nightly: an unreadable job list" stop "${n_sha[8]}"
tested_case "nightly: a cancelled run" stop "${n_sha[9]}"
tested_case "nightly: an unreadable job list of a newer run" stop "${n_sha[10]}"
tested_case "nightly: a newer green run of another commit" stop "${n_sha[11]}"
tested_case "nightly: a newer run in progress" pass "${n_sha[12]}"
# A run that failed before its tests is no skipped run of a lower branch.
env_sha=abcdef0123456789abcdef0123456789abcdef01
tested_runs "$env_sha" "261 master push failure" "262 master push success"
named_jobs 261 "success Setup · pusher permission" "failure Linux x86_64 · environment" \
	"skipped Linux x86_64 · tests"
named_jobs 262 "success Setup · pusher permission" "success Linux x86_64 · tests"
tested_case "nightly: a newer run that failed in an environment job" stop "$env_sha"
printf '1.5\tmaster\t%s\tpush\tcompleted\tsuccess\n' "${n_sha[13]}" > "$tmp/gh/runs-${n_sha[13]}"
# The jobs answer passes, so only the id check stops this case.
job_lines 1.5 success success
tested_case "nightly: a run with no number as id" stop "${n_sha[13]}"
tested_runs "${n_sha[14]}" "221 feature/fork pull_request success" "222 master push failure"
job_lines 221 success success success
job_lines 222 success failure
tested_case "nightly: a green pull request run above a red push run" stop "${n_sha[14]}"
tested_runs "${n_sha[15]}" "231 master workflow_dispatch success"
job_lines 231 success success
tested_case "nightly: a green run by hand" pass "${n_sha[15]}"
tested_runs "${n_sha[16]}" "241 feature/fork pull_request success"
job_lines 241 success success
tested_case "nightly: only a green pull request run" stop "${n_sha[16]}"
# A failed job with continue-on-error leaves the result of its run a success.
tested_runs "${n_sha[17]}" "251 master push success"
job_lines 251 success failure success
tested_case "nightly: a green run with a failed optional job" pass "${n_sha[17]}"
: > "$tmp/gh/calls"
tested_case "nightly: no commit hash" stop ""
tested_case "nightly: a commit hash with a quote" stop "${n_sha[1]}'"
REPO="" tested_case "nightly: no repository" stop "${n_sha[1]}"
[ ! -s "$tmp/gh/calls" ] || fail "the nightly gate asked gh with no valid commit hash"

# The Windows test jobs have a native jq that writes CRLF, so each platform
# with jq runs the whole check again with such a jq.
if real_jq="$(command -v jq)"; then
	case "$(jq -n 1 | od -An -c)" in
		*'\r'*) note "this jq writes CRLF" ;;
		*)
			[ -z "${CI_STACK_SELF_CHECK_CRLF:-}" ] || fail "the jq shim writes no CRLF"
			mkdir "$tmp/crlf-bin" || fail "cannot make the jq shim folder"
			{ echo '#!/bin/bash'
			  echo 'set -o pipefail'
			  printf '%q "$@" | awk '\''{ printf "%%s\\r\\n", $0 }'\''\n' "$real_jq"
			} > "$tmp/crlf-bin/jq" && chmod +x "$tmp/crlf-bin/jq" \
				|| fail "cannot make the jq shim"
			note "the check again with a jq that writes CRLF"
			CI_STACK_SELF_CHECK_CRLF=1 PATH="$tmp/crlf-bin:$PATH" \
				bash "${BASH_SOURCE[0]}" || fail "the check with a jq that writes CRLF failed"
			;;
	esac
elif [ -n "${CI_STACK_SELF_CHECK_CRLF:-}" ]; then
	fail "the check with a CRLF jq found no jq"
fi

note "passed"
exit 0
