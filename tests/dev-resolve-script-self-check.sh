#!/bin/bash
# Hermetic self-check for resolve_script of scripts/devrc. A fake build.sh in
# a scratch root records the call, so nothing configures or builds.

set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"

fail() {
	echo "dev-resolve-script self-check: $*" >&2
	exit 1
}

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/tau-dev-resolve-script.XXXXXX")" || exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT

export CALLS="$SCRATCH/calls"
ROOT="$SCRATCH/root"

# Both roots have a build.sh that records its folder and its arguments.
for root in "$ROOT" "$ROOT/other"; do
	mkdir -p "$root/scripts"
	printf '#!/bin/bash\necho "%s: $*" >> "$CALLS"\n' "${root##*/}" \
		> "$root/scripts/build.sh"
	chmod +x "$root/scripts/build.sh"
done
cp "$PARSER_ROOT/dev" "$ROOT/" || exit 1
for file in devrc dep-build debug.sh release.sh relwithdebinfo.sh; do
	cp "$PARSER_ROOT/scripts/$file" "$ROOT/scripts/" || exit 1
done

# Run ./dev with the other arguments: $1 is the recorded call.
assert_call() {
	local want="$1"
	shift
	: > "$CALLS"
	(cd "$ROOT" && ./dev "$@") > "$SCRATCH/out" 2>&1 < /dev/null \
		|| fail "./dev $*: exit $?: $(cat "$SCRATCH/out")"
	[ "$(cat "$CALLS")" = "$want" ] \
		|| fail "./dev $*: want '${want}', got '$(cat "$CALLS")'"
}

# Run ./dev with arguments that name no script.
assert_no_script() {
	: > "$CALLS"
	(cd "$ROOT" && ./dev "$@") > "$SCRATCH/out" 2>&1 < /dev/null \
		&& fail "./dev $*: exit 0, want an error"
	grep -q "^Error: 'scripts/.*\.sh' not found$" "$SCRATCH/out" \
		|| fail "./dev $*: no error text in: $(cat "$SCRATCH/out")"
	[ ! -s "$CALLS" ] || fail "./dev $*: called '$(cat "$CALLS")'"
}

assert_builds() {
	assert_call "root: Release --target one" build Release --target one
	assert_call "root: Release" build.sh Release
	assert_call "root: Debug -v" debug -v
	assert_call "root: Release -v" release -v
	assert_call "root: RelWithDebInfo -v" relwithdebinfo -v
}

assert_builds
# The folders of the presets are in build/. A folder can also have the name
# of a wrapper.
mkdir -p "$ROOT/build/release" "$ROOT/debug" "$ROOT/release"
assert_builds

# A folder with scripts/ is a root, as a relative and as an absolute path.
assert_call "other: Release" other build Release
assert_call "other: Release" "$ROOT/other" build Release
assert_call "root: Release" "$ROOT" build Release

mkdir "$ROOT/empty"
assert_no_script empty build
assert_no_script absent build
assert_no_script other absent
assert_no_script ""

echo "dev-resolve-script self-check: ok"
