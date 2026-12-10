#!/usr/bin/env bash
# Prints the 20 slowest build steps of a preset from its .ninja_log, the sum
# and the count of all steps, and the ccache counts of the job.
# Usage: scripts/ci-build-times.sh <preset>
set -u
DEV_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "${DEV_ROOT}/scripts/devrc"

log="${DEV_ROOT}/$(preset_binary_dir "$1")/.ninja_log"
if [[ ! -f $log ]]; then
	echo "no build log: ${log}"
else
	# A rebuild appends a new line for an output, so the last line counts.
	# The outputs of one step share its times and its command hash.
	steps=$(awk -F'\t' '!/^#/ && NF >= 5 {
			last[$4] = ($2 - $1) / 1000 "\t" $1 "\t" $2 "\t" $5
		}
		END {
			for (out in last) {
				split(last[out], f, "\t")
				key = f[2] " " f[3] " " f[4]
				if (!(key in seen)) { seen[key] = 1; print f[1] "\t" out }
			}
		}' "$log")
	echo "The 20 slowest build steps (seconds, output):"
	printf '%s\n' "$steps" | sort -t "$(printf '\t')" -k1,1nr | head -n 20 \
		| awk -F'\t' '{ printf "%9.1f  %s\n", $1, $2 }'
	printf '%s\n' "$steps" | awk -F'\t' 'NF { sum += $1; n++ }
		END { printf "All %d build steps: %.1f s\n", n, sum }'
fi

# The counts tell a warm build with cache hits from a full compile.
if command -v ccache > /dev/null 2>&1; then
	ccache -s | grep -E '^(Cacheable calls|  Hits|  Misses)' | head -n 3
	uncacheable=$(ccache -s -v | grep -E \
		'Unsupported compiler option|Called for linking|No input file|Preprocessing failed' \
		| head -n 5)
	if [[ -n $uncacheable ]]; then
		echo "ccache uncacheable reasons:"
		printf '%s\n' "$uncacheable"
	fi
else
	echo "ccache: not in this job"
fi
