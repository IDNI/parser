#!/bin/bash
# Check that a release tag points to the source commit that built its packages.
# This script reads the workflows and does not create a release.

# With the argument ccache-base, check instead that each CI test build gives
# ccache the build folder as base, so the store sub-builds reuse its objects.

# With the argument tool-cache, check the Docker layer caches of the workflows.
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKFLOW="${SCRIPT_DIR}/../.github/workflows/release-packages.yml"
TEST_WORKFLOW="${SCRIPT_DIR}/../.github/workflows/test-release.yml"
NIGHTLY_WORKFLOW="${SCRIPT_DIR}/../.github/workflows/nightly-packages.yml"
LOGIN_ACTION="${SCRIPT_DIR}/../.github/actions/tool-cache-login/action.yml"
DOCKERFILE="${SCRIPT_DIR}/../Dockerfile"
# A preset run of a job, also with the preset in a job variable.
PRESET_RUN='\./dev preset ([^ $]+|\$\{\{ env\.[A-Z_]+ \}\}) run( |$)'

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

if [ "${1:-}" = ccache-base ]; then
	check_ccache_base
elif [ "${1:-}" = tool-cache ]; then
	check_tool_cache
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
