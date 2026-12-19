#!/bin/bash
# Check that a release tag points to the source commit that built its packages.
# With the argument ccache-base, check instead that each CI test build gives
# ccache the build folder as base, so the store sub-builds reuse its objects.
# This script reads the workflows and does not create a release.
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKFLOW="${SCRIPT_DIR}/../.github/workflows/release-packages.yml"
TEST_WORKFLOW="${SCRIPT_DIR}/../.github/workflows/test-release.yml"
DOCKERFILE="${SCRIPT_DIR}/../Dockerfile"
# A preset run of a job, also with the preset in a job variable.
PRESET_RUN='\./dev preset ([^ $]+|\$\{\{ env\.[A-Z_]+ \}\}) run( |$)'

fail() { echo "release-workflow self-check: $*" >&2; exit 1; }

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
