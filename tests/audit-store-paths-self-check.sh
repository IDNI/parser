#!/bin/bash
# Hermetic self-check of scripts/audit-store-paths.sh: a clean tree and a tree
# with each tracked path kind. With OLD_AUDIT_SCRIPT, it compares the output
# and the exit code of the old and the new script byte for byte.

set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
AUDIT_SCRIPT="${1:-$PARSER_ROOT/scripts/audit-store-paths.sh}"
OLD_AUDIT_SCRIPT="${OLD_AUDIT_SCRIPT:-}"

fail() {
	echo "audit-store-paths self-check: $*" >&2
	exit 1
}

run_capture() {
	local script="$1" label="$2"
	shift 2
	"$script" "$@" > "$SCRATCH/${label}.out" 2> "$SCRATCH/${label}.err"
	return $?
}

assert_eq_files() {
	local a="$1" b="$2" what="$3"
	if ! cmp -s "$a" "$b"; then
		echo "audit-store-paths self-check: ${what} mismatch" >&2
		echo "--- $a ---" >&2
		cat "$a" >&2
		echo "--- $b ---" >&2
		cat "$b" >&2
		fail "${what} differs"
	fi
}

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/tau-audit-store-paths.XXXXXX")" \
	|| exit 1
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT

CLEAN="$SCRATCH/clean"
DIRTY="$SCRATCH/dirty"
mkdir -p "$CLEAN" "$DIRTY/alpha" || fail "cannot build fixture folders"

cat > "$CLEAN/plain.txt" <<'EOF'
this tree is clean
EOF

cat > "$DIRTY/alpha/multi.txt" <<'EOF'
/home/alice/project
/tmp/build-a
/tmp/build-b
/tmp/build-c
/tmp/build-d
/tmp/tmp_XXXXXX
/tmp/mylogsink.xml
/home/user/.boost_compute/test
/home/web_user/virtual-fs
EOF
cat > "$DIRTY/alpha/staging.txt" <<'EOF'
prefix/.staging-abc123/work
EOF
cat > "$DIRTY/alpha/with:colon.txt" <<'EOF'
/home/bob/colon
EOF

# usage: no path arguments
run_capture "$AUDIT_SCRIPT" new_usage
usage_rc=$?
[ "$usage_rc" -eq 2 ] || fail "usage exit code ${usage_rc}, expected 2"
grep -qx "usage: audit-store-paths.sh <path>..." "$SCRATCH/new_usage.err" \
	|| fail "usage output mismatch"

# clean tree: clean status and zero exit code
run_capture "$AUDIT_SCRIPT" new_clean "$CLEAN"
clean_rc=$?
[ "$clean_rc" -eq 0 ] || fail "clean exit code ${clean_rc}, expected 0"
grep -qx "audit-store-paths: clean" "$SCRATCH/new_clean.out" \
	|| fail "clean output mismatch"
[ ! -s "$SCRATCH/new_clean.err" ] || fail "clean run wrote stderr"

# dirty tree: absolute-path findings with grouped per-file counts
run_capture "$AUDIT_SCRIPT" new_dirty "$DIRTY"
dirty_rc=$?
[ "$dirty_rc" -eq 1 ] || fail "dirty exit code ${dirty_rc}, expected 1"
grep -Fx "5	$DIRTY/alpha/multi.txt" "$SCRATCH/new_dirty.out" >/dev/null \
	|| fail "missing count for multi.txt"
grep -Fx "1	$DIRTY/alpha/staging.txt" "$SCRATCH/new_dirty.out" >/dev/null \
	|| fail "missing count for staging.txt"
grep -Fx "1	$DIRTY/alpha/with:colon.txt" "$SCRATCH/new_dirty.out" >/dev/null \
	|| fail "missing count for with:colon.txt"
grep -q "audit-store-paths: absolute paths found" "$SCRATCH/new_dirty.err" \
	|| fail "dirty status line missing"
if grep -q "tmp_XXXXXX" "$SCRATCH/new_dirty.err"; then
	fail "excluded mkstemp template was reported"
fi
if grep -q "/home/web_user/virtual-fs" "$SCRATCH/new_dirty.err"; then
	fail "excluded emscripten home path was reported"
fi

# Optional equivalence proof against the old script.
if [ -n "$OLD_AUDIT_SCRIPT" ]; then
	run_capture "$OLD_AUDIT_SCRIPT" old_usage
	old_usage_rc=$?
	[ "$old_usage_rc" -eq "$usage_rc" ] \
		|| fail "usage exit code differs from old script"
	assert_eq_files "$SCRATCH/old_usage.out" "$SCRATCH/new_usage.out" "usage stdout"
	assert_eq_files "$SCRATCH/old_usage.err" "$SCRATCH/new_usage.err" "usage stderr"

	run_capture "$OLD_AUDIT_SCRIPT" old_clean "$CLEAN"
	old_clean_rc=$?
	[ "$old_clean_rc" -eq "$clean_rc" ] \
		|| fail "clean exit code differs from old script"
	assert_eq_files "$SCRATCH/old_clean.out" "$SCRATCH/new_clean.out" "clean stdout"
	assert_eq_files "$SCRATCH/old_clean.err" "$SCRATCH/new_clean.err" "clean stderr"

	run_capture "$OLD_AUDIT_SCRIPT" old_dirty "$DIRTY"
	old_dirty_rc=$?
	[ "$old_dirty_rc" -eq "$dirty_rc" ] \
		|| fail "dirty exit code differs from old script"
	assert_eq_files "$SCRATCH/old_dirty.out" "$SCRATCH/new_dirty.out" "dirty stdout"
	assert_eq_files "$SCRATCH/old_dirty.err" "$SCRATCH/new_dirty.err" "dirty stderr"
fi

echo "audit-store-paths self-check passed" >&2
