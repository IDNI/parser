#!/bin/bash
# Self-check for preset_binary_dir of scripts/devrc: it must give the binaryDir
# of CMakePresets.json for each configure preset.

set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"

fail() {
	echo "dev-preset-dir self-check: $*" >&2
	exit 1
}

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/tau-dev-preset-dir.XXXXXX")" || exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT

source "$PARSER_ROOT/scripts/devrc"
PYTHON="$(dep_python)" || fail "no python3 that runs"

# Print "<preset> <folder>" for each visible configure preset on stdin.
preset_dirs() {
	"$PYTHON" -c '
import json, sys

presets = {p["name"]: p for p in json.load(sys.stdin)["configurePresets"]}

def binary_dir(name):
    preset = presets[name]
    if "binaryDir" in preset:
        return preset["binaryDir"]
    parents = preset.get("inherits", [])
    for parent in [parents] if isinstance(parents, str) else parents:
        found = binary_dir(parent)
        if found:
            return found
    return ""

for name, preset in presets.items():
    if not preset.get("hidden"):
        path = binary_dir(name).replace("${presetName}", name)
        print(name, path.replace("${sourceDir}/", "", 1) or "none")
'
}

# Compare each preset of the CMakePresets.json in folder $1.
check_root() {
	local name want got count=0 bad=0
	cd "$1" || fail "no folder $1"
	preset_dirs < CMakePresets.json > "$SCRATCH/dirs" \
		|| fail "$1: cannot read CMakePresets.json"
	# Python on Windows ends each line with CR LF.
	while IFS=$' \r' read -r name want; do
		count=$((count + 1))
		got="$(preset_binary_dir "$name")"
		[ "$got" = "$want" ] && continue
		echo "${name}: want ${want}, got ${got}" >&2
		bad=$((bad + 1))
	done < "$SCRATCH/dirs"
	[ "$count" -gt 0 ] || fail "$1: no configure preset"
	[ "$bad" -eq 0 ] || fail "$1: ${bad} of ${count} presets have a wrong folder"
	echo "$1: ${count} presets"
}

check_root "$PARSER_ROOT"

# The tau root gives its sanitizer presets the folder of the build type.
mkdir "$SCRATCH/shared"
cat > "$SCRATCH/shared/CMakePresets.json" <<'EOS2'
{"version": 8, "configurePresets": [
	{"name": "_dir", "hidden": true, "binaryDir": "${sourceDir}/build/debug"},
	{"name": "debug-asan", "inherits": "_dir"},
	{"name": "debug-asan-tests", "inherits": ["debug-asan"]},
	{"name": "debug-tsan", "inherits": ["_dir"]}
]}
EOS2
check_root "$SCRATCH/shared"

# A preset with an unknown folder must fail the comparison.
mkdir "$SCRATCH/new"
sed 's|build/debug"|build/debug-new"|' "$SCRATCH/shared/CMakePresets.json" \
	> "$SCRATCH/new/CMakePresets.json"
(check_root "$SCRATCH/new") > /dev/null 2> "$SCRATCH/err" \
	&& fail "a preset with a new folder passes"
grep -q ': 3 of 3 presets have a wrong folder$' "$SCRATCH/err" \
	|| fail "a preset with a new folder: $(cat "$SCRATCH/err")"

echo "dev-preset-dir self-check: ok"
