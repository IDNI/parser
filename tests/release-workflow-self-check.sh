#!/bin/bash
# Check that a release tag points to the source commit that built its packages.
# This script reads the workflows and does not create a release.

# With the argument ccache-base, check instead that each CI test build gives
# ccache the build folder as base, so the store sub-builds reuse its objects.

# With the argument tool-cache, check the Docker layer caches of the workflows.

# With the argument host-tgf, check that the host tgf job and the cl test job
# resolve the same host tgf package. Check also that only the cl test job and
# its script job turn on the measures in the SDK of sdk_consumer_no_net, and
# that only the cl test job builds the SDK with tgf as its main build.

# With the arguments script-job <ctest> <build folder>, check that each test
# runs in exactly one of the two jobs with the cl preset, on x86_64 and arm64.

# With the argument wasm-websocket, check that the browser job runs the real
# WebSocket test with the output of both wasm builds, and that no skip passes.
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKFLOW="${SCRIPT_DIR}/../.github/workflows/release-packages.yml"
TEST_WORKFLOW="${SCRIPT_DIR}/../.github/workflows/test-release.yml"
NIGHTLY_WORKFLOW="${SCRIPT_DIR}/../.github/workflows/nightly-packages.yml"
LOGIN_ACTION="${SCRIPT_DIR}/../.github/actions/tool-cache-login/action.yml"
DOCKERFILE="${SCRIPT_DIR}/../Dockerfile"
TESTS_CMAKE="${SCRIPT_DIR}/CMakeLists.txt"
PRESETS="${SCRIPT_DIR}/../CMakePresets.json"
MAIN_CMAKE="${SCRIPT_DIR}/../CMakeLists.txt"
# A test run of a job, also with the preset in a job variable.
PRESET_RUN='(\./dev preset ([^ $]+|\$\{\{ env\.[A-Z_]+ \}\}) run|ctest --preset ([^ $]+|\$\{\{ env\.[A-Z_]+ \}\}))( |$)'

fail() { echo "release-workflow self-check: $*" >&2; exit 1; }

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

# Prints the lines of one job of the test workflow.
workflow_job() {
	awk -v want="$1" '
		/^  [A-Za-z0-9_-]+:[[:space:]]*([[:space:]]#.*)?$/ { job = $1; sub(/:$/, "", job); next }
		/^[^ #]/ { job = "" }
		job == want
	' "$TEST_WORKFLOW"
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

# Prints the permissions of the job text $1, with no comment.
job_permissions() {
	awk '
		/^    permissions:/ { p = 1; next }
		/^    [^ ]/ { p = 0 }
		p && !/^[[:space:]]*(#.*)?$/
	' <<<"$1"
}

# Prints "NAME=value" for each variable of the env block of the job text $1.
job_env() {
	awk '
		/^    env:[[:space:]]*$/ { in_env = 1; next }
		/^    [^ ]/ { in_env = 0 }
		in_env && /^      [A-Za-z_][A-Za-z0-9_]*:/ {
			name = $1; sub(/:$/, "", name)
			value = $0; sub(/^      [A-Za-z_][A-Za-z0-9_]*:[[:space:]]*/, "", value)
			print name "=" value
		}
	' <<<"$1"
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

# The default SDK has no measures, so each other native job must build it so.
# The preset of the cl job also serves the arm64 job. The script job has no such
# SDK, but the option decides which job runs its test.
check_sdk_measure() {
	local option=TAU_PARSER_TEST_SDK_MEASURE test_run file count uses line
	for file in "$MAIN_CMAKE" "$DOCKERFILE"; do
		[ -f "$file" ] || fail "missing $file"
	done
	grep -qE "^option\($option[[:space:]].*[[:space:]]OFF\)[[:space:]]*\$" "$MAIN_CMAKE" \
		|| fail "the option $option has not the default OFF"
	test_run="$(job_step "$(workflow_job "$TEST_JOB")" "Build and test")"
	line="-D$option=\${{ matrix.compiler == 'cl' && 'ON' || 'OFF' }} \\"
	grep -qxF "            $line" <<<"$test_run" \
		|| fail "the step 'Build and test' of $TEST_JOB must have the line: $line"
	grep -qF -- " -D$option=ON" <<<"$(job_step "$(workflow_job windows-msvc-scripts)" "Build and test")" \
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
	count="$(workflow_job "$TEST_JOB" | grep -cE '^          - compiler: cl[[:space:]]*$')"
	[ "$count" -eq 1 ] || fail "$TEST_JOB has $count legs with cl, expected 1"
	uses="$(grep -hF "$option" "${SCRIPT_DIR}"/../.github/workflows/*.yml \
		"$PRESETS" "$DOCKERFILE")"
	[ "$(grep -c . <<<"$uses")" -eq 2 ] \
		|| fail "a job other than $TEST_JOB and its script job, a preset or an image sets $option:"$'\n'"$uses"
}

# The default SDK of sdk_generate_parser_consumer has no FTXUI. The arm64 cl
# job keeps this check for cl, so only the x86_64 cl job can turn it off.
check_sdk_main_settings() {
	local option=TAU_PARSER_TEST_SDK_MAIN_SETTINGS uses line
	grep -qE "^option\($option[[:space:]].*[[:space:]]OFF\)[[:space:]]*\$" "$MAIN_CMAKE" \
		|| fail "the option $option has not the default OFF"
	line="-D$option=\${{ matrix.compiler == 'cl' && 'ON' || 'OFF' }} \\"
	grep -qxF "            $line" <<<"$(job_step "$(workflow_job "$TEST_JOB")" "Build and test")" \
		|| fail "the step 'Build and test' of $TEST_JOB must have the line: $line"
	uses="$(grep -hF "$option" "${SCRIPT_DIR}"/../.github/workflows/*.yml \
		"$PRESETS" "$DOCKERFILE")"
	[ "$(grep -c . <<<"$uses")" -eq 1 ] \
		|| fail "more than one job, preset or image sets $option:"$'\n'"$uses"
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
	grep -qxF "    if: needs.guard.outputs.lower != 'true' && needs.guard.outputs.allowed == 'true'" \
		<<<"$host" || fail "$HOST_TGF_JOB runs also when the guard allows no publish"
	grep -qxF '    needs: windows-msvc-store' <<<"$test" \
		|| fail "$TEST_JOB does not need only windows-msvc-store"
	jobs="$(grep -nE "^    needs:.*$HOST_TGF_JOB|^      - $HOST_TGF_JOB[[:space:]]*$" "$TEST_WORKFLOW")"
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
	check_sdk_measure
	check_sdk_main_settings
	echo "release-workflow self-check: the host tgf job passed" >&2
	exit 0
}

# Prints each instruction of the Dockerfile stage $1 on one line, with no
# comment and one space between two words.
docker_stage() {
	awk -v want="$1" '
		/^FROM / { stage = $NF; next }
		stage != want || /^[[:space:]]*(#.*)?$/ { next }
		{
			more = sub(/\\[[:space:]]*$/, "")
			line = line " " $0
			if (more) next
			gsub(/[[:space:]]+/, " ", line); sub(/^ /, "", line); sub(/ $/, "", line)
			print line; line = ""
		}
	' "$DOCKERFILE"
}

# Prints the number of the first line of the text $1 that holds $2.
line_of() {
	grep -nF -- "$2" <<<"$1" | head -n1 | cut -d: -f1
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
	sed "s/\${{ matrix\.compiler == 'cl' && '\([^']*\)' || '[^']*' }}/\1/g" <<<"$1" \
		| grep -oE -- '-D[A-Z_0-9]+=(\$\{\{[^}]*\}\}|[^[:space:]]+)' \
		| grep -v '^-DTAU_PARSER_TEST_SDK_MAIN_SETTINGS=' | LC_ALL=C sort
}

# GitHub shows a skipped job as passed, so no condition can stand before the
# tests of the job $1 with the text $2.
check_job_always_tests() {
	local lines
	lines="$(grep -E '^    (if|continue-on-error):' <<<"$2")"
	[ -z "$lines" ] || fail "the job $1 can pass with no test run:"$'\n'"$lines"
	lines="$(job_step "$2" "Build and test" | grep -E '^        (if|continue-on-error):')"
	[ -z "$lines" ] || fail "the step 'Build and test' of $1 can pass with no test run:"$'\n'"$lines"
}

# The script job runs the tests with the label, and the cl job runs the rest.
# $1 script job, $2 cl job, $3 start of the cache prefixes, $4 last line of the
# step 'Build and test' of the cl job, $5 options of the script job.
check_script_pair() {
	local script_job="$1" cl_job="$2" caches="$3" last="$4" options="$5"
	local script cl script_run cl_run step line prefix other_prefix
	script="$(workflow_job "$script_job")"
	cl="$(workflow_job "$cl_job")"
	[ -n "$script" ] || fail "no job $script_job in $TEST_WORKFLOW"
	[ -n "$cl" ] || fail "no job $cl_job in $TEST_WORKFLOW"

	check_job_always_tests "$script_job" "$script"
	check_job_always_tests "$cl_job" "$cl"

	# The commands that select the tests. One more line in the script step can
	# end it before ctest, so the whole step must be equal.
	script_run="$(job_step "$script" "Build and test")"
	line="      - name: Build and test"$'\n'"        run: |"$'\n'
	line+="          ./dev preset \${{ env.PRESET }} --configure-only -DTAU_BUILD_JOBS=\${{ env.TAU_BUILD_JOBS }} \\"$'\n'
	line+="            $options"$'\n'
	line+="          ctest --preset \${{ env.PRESET }} -j \${{ env.TAU_BUILD_JOBS }} --output-on-failure -L $SCRIPT_LABEL"
	[ "$script_run" = "$line" ] \
		|| fail "the step 'Build and test' of $script_job is not as expected."$'\n'"Expected:"$'\n'"$line"$'\n'"Got:"$'\n'"$script_run"
	cl_run="$(job_step "$cl" "Build and test")"
	[ "$(tail -n 1 <<<"$cl_run")" = "$last" ] \
		|| fail "the last line of the step 'Build and test' of $cl_job must be:$last"
	grep -qxF "          - compiler: cl" <<<"$cl" || fail "$cl_job has no leg with cl"
	# An option can decide which tests exist and which ones have the label.
	[ "$(cl_arguments "$script_run")" = "$(cl_arguments "$cl_run")" ] \
		|| fail "$script_job and $cl_job configure with other options:"$'\n'"$(cl_arguments "$script_run")"$'\n'"and"$'\n'"$(cl_arguments "$cl_run")"

	# The script job runs as the cl leg of the other job does.
	grep -qxF '      PRESET: release-msvc-cl-all-ci-tests' <<<"$script" \
		|| fail "$script_job has another preset than release-msvc-cl-all-ci-tests"
	grep -qxF "      PRESET: \${{ matrix.compiler == 'clang-cl' && 'release-msvc-all-ci-tests-clang-cl' || 'release-msvc-cl-all-ci-tests' }}" \
		<<<"$cl" || fail "$cl_job maps matrix.compiler to other presets"
	for line in needs runs-on; do
		[ "$(grep -E "^    $line:" <<<"$script")" = "$(grep -E "^    $line:" <<<"$cl")" ] \
			|| fail "$script_job and $cl_job have other values of $line"
	done
	[ "$(job_permissions "$script")" = "$(job_permissions "$cl")" ] \
		|| fail "$script_job and $cl_job have other permissions"
	grep -qE '^    timeout-minutes: [0-9]+[[:space:]]*$' <<<"$script" \
		|| fail "$script_job has no timeout-minutes"
	[ "$(job_env "$script" | grep -vE '^(PRESET|CACHE_PREFIX)=')" \
		= "$(job_env "$cl" | grep -vE '^(PRESET|CACHE_PREFIX)=')" ] \
		|| fail "$script_job and $cl_job set other job variables"
	for step in "Setup Ninja" "Setup MSVC environment" \
			"Put the Visual Studio clang-cl first on PATH" \
			"Restore the dependency store (~/.tau/store)" "Install ccache" \
			"Keep one ccache entry" "Restore ccache" "Save ccache" \
			"Install oras for the dependency store" "Log in to the dependency store"; do
		[ -n "$(job_step "$script" "$step")" ] || fail "$script_job has no step '$step'"
		[ "$(job_step "$script" "$step")" = "$(job_step "$cl" "$step")" ] \
			|| fail "the step '$step' differs between $script_job and $cl_job"
	done
	! grep -qF 'Save the dependency store' <<<"$script" \
		|| fail "$script_job saves the store, so the other jobs of its runner cannot save their packages"

	# GitHub restores an entry by its prefix, so no prefix starts another one.
	prefix="$(job_env "$script" | sed -n 's/^CACHE_PREFIX=//p')"
	[ -n "$prefix" ] || fail "$script_job has no CACHE_PREFIX"
	for other_prefix in "${caches}cl-" "${caches}clang-cl-"; do
		case "$prefix" in "$other_prefix"*) fail "$script_job uses the compiler cache $other_prefix" ;; esac
		case "$other_prefix" in "$prefix"*) fail "the prefix $prefix also reads $other_prefix" ;; esac
	done
	[ "$(grep -cxF "      CACHE_PREFIX: $prefix" "$TEST_WORKFLOW")" -eq 1 ] \
		|| fail "another job has the cache prefix $prefix"
}

# Both jobs of a pair use one regex for the label and one set of options, so
# ctest divides the tests.
check_script_job() {
	local ctest="$1" build="$2" file uses count exclude all with without twice sdk
	for file in "$TEST_WORKFLOW" "$DOCKERFILE" "$PRESETS" "$build/CMakeCache.txt"; do
		[ -f "$file" ] || fail "missing $file"
	done
	exclude="\${{ matrix.compiler == 'cl' && '-- -LE $SCRIPT_LABEL' || '' }}"
	check_script_pair windows-msvc-scripts windows-msvc ccache-windows-x86_64- \
		"            $exclude" \
		"-DTAU_PARSER_DEPS_FROM_STORE=ON -DTAU_PARSER_TEST_SDK_MEASURE=ON"
	check_script_pair windows-arm64-msvc-scripts windows-arm64-msvc ccache-windows-arm64- \
		"            -DTAU_PARSER_DEPS_FROM_STORE=ON $exclude" \
		"-DTAU_PARSER_DEPS_FROM_STORE=ON"

	# Another job that selects or excludes tests, or a filter in a preset, can
	# leave tests out. The wasm browser stage selects its tests by name.
	uses="$(grep -hE -- "$SCRIPT_LABEL|[[:space:]'\"](-LE|-E|-L|-R|-I|--label-exclude|--exclude-regex|--label-regex|--tests-regex|--tests-information)([[:space:]=]|\$)" \
		"${SCRIPT_DIR}"/../.github/workflows/*.yml "$DOCKERFILE" "$PRESETS" \
		| grep -vE '^[[:space:]]*#|grep -E')"
	count="$(grep -c . <<<"$uses")"
	[ "$count" -eq 6 ] \
		|| fail "expected 6 lines that select or exclude tests, found $count:"$'\n'"$uses"
	! grep -qE '"exclude"[[:space:]]*:' "$PRESETS" || fail "a preset excludes tests"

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
