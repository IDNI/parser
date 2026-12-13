#!/bin/bash
# Hermetic self-check for the interpreter choice of ./dev preset.
# A fake cmake on PATH records the configure arguments and TAU_PYTHON, and
# stub interpreters answer the version probe, so no real configure runs.

set -u
unset TAU_PYTHON

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
PRESET_SCRIPT="$PARSER_ROOT/scripts/preset.sh"

fail() {
	echo "preset-python self-check: $*" >&2
	exit 1
}

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/tau-preset-python.XXXXXX")" || exit 1
SCRATCH="$(cd "$SCRATCH" && pwd -P)"
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT

REAL_CMAKE="$(command -v cmake)" || fail "no cmake on PATH"
export REAL_CMAKE
FAKE_CMAKE_LOG="$SCRATCH/cmake.log"
export FAKE_CMAKE_LOG

mkdir -p "$SCRATCH/bin" "$SCRATCH/py" "$SCRATCH/shared/py312/bin"
cat > "$SCRATCH/bin/cmake" <<'EOF'
#!/bin/bash
[ "${1-}" = "-P" ] && exec "$REAL_CMAKE" "$@"
{
	printf 'TAU_PYTHON=%s\n' "${TAU_PYTHON-}"
	for arg in "$@"; do printf '%s\n' "$arg"; done
	echo "---"
} >> "$FAKE_CMAKE_LOG"
exit 0
EOF
cat > "$SCRATCH/bin/git" <<'EOF'
#!/bin/bash
[ "$1 $2" = "submodule status" ] && exit 0
echo "fake git: unexpected call: $*" >&2
exit 1
EOF
# Each stub interpreter passes the 3.12 probe of dep_python.
printf '#!/bin/sh\nexit 0\n' > "$SCRATCH/py/a"
printf '#!/bin/sh\nexit 0\n' > "$SCRATCH/py/b"
printf '#!/bin/sh\nexit 0\n' > "$SCRATCH/shared/py312/bin/python3"
chmod +x "$SCRATCH/bin/cmake" "$SCRATCH/bin/git" "$SCRATCH/py/a" \
	"$SCRATCH/py/b" "$SCRATCH/shared/py312/bin/python3"
# Without this MSYS value, ln -s of Git Bash makes a copy, not a link.
MSYS=winsymlinks:nativestrict ln -s a "$SCRATCH/py/link-a"
HAVE_LINK=0
[ -L "$SCRATCH/py/link-a" ] && HAVE_LINK=1
# ctest hides the skip lines of a passed test, so CI must run the link cases.
[ "${CI-}" = true ] && [ "$HAVE_LINK" = 0 ] \
	&& fail "CI is true, but this host cannot make a symbolic link"

export PATH="$SCRATCH/bin:$PATH"
export TAU_BUILD_JOBS=1
export TAU_SHARED_PREFIX="$SCRATCH/shared"

PY_A="$SCRATCH/py/a"
PY_B="$SCRATCH/py/b"
PY_LINK_A="$SCRATCH/py/link-a"
PY_VENV="$SCRATCH/shared/py312/bin/python3"

run_preset() {
	: > "$FAKE_CMAKE_LOG"
	(cd "$PARSER_ROOT" && bash "$PRESET_SCRIPT" release --configure-only "$@") \
		> "$SCRATCH/out" 2> "$SCRATCH/err"
}

assert_python() {
	local want="$1" label="$2" cmake_want="$1"
	if command -v cygpath > /dev/null 2>&1; then
		cmake_want="$(cygpath -m "$want")" || fail "${label}: cannot convert the path"
	fi
	grep -qxF "TAU_PYTHON=${want}" "$FAKE_CMAKE_LOG" \
		|| fail "${label}: TAU_PYTHON is not ${want}: $(cat "$FAKE_CMAKE_LOG")"
	grep -qxF -- "-DPython3_EXECUTABLE=${cmake_want}" "$FAKE_CMAKE_LOG" \
		|| fail "${label}: -DPython3_EXECUTABLE is not ${cmake_want}: $(cat "$FAKE_CMAKE_LOG")"
}

assert_refused() {
	local rc="$1" pattern="$2" label="$3"
	[ "$rc" -ne 0 ] || fail "${label}: the run did not stop"
	[ ! -s "$FAKE_CMAKE_LOG" ] \
		|| fail "${label}: cmake ran: $(cat "$FAKE_CMAKE_LOG")"
	grep -qF -- "$pattern" "$SCRATCH/err" \
		|| fail "${label}: no '${pattern}' in: $(cat "$SCRATCH/err")"
}

run_preset "-DPython_EXECUTABLE=${PY_A}" \
	|| fail "Python_EXECUTABLE: exit $?: $(cat "$SCRATCH/err")"
assert_python "$PY_A" "Python_EXECUTABLE"

run_preset "-DPython3_EXECUTABLE=${PY_B}" \
	|| fail "Python3_EXECUTABLE: exit $?: $(cat "$SCRATCH/err")"
assert_python "$PY_B" "Python3_EXECUTABLE"

run_preset "-DPython_EXECUTABLE:FILEPATH=${PY_A}" \
	|| fail "typed value: exit $?: $(cat "$SCRATCH/err")"
assert_python "$PY_A" "typed value"

if [ "$HAVE_LINK" = 1 ]; then
	run_preset "-DPython_EXECUTABLE=${PY_LINK_A}" "-DPython3_EXECUTABLE=${PY_A}" \
		|| fail "link and target: exit $?: $(cat "$SCRATCH/err")"
	assert_python "$PY_LINK_A" "link and target"
else
	echo "preset-python self-check: skip link and target: this host cannot make a symbolic link"
fi

run_preset "-DPython_EXECUTABLE=${PY_A}" "-DPython3_EXECUTABLE=${PY_B}"
assert_refused $? "name different files" "two different values"

TAU_PYTHON="$PY_B" run_preset "-DPython_EXECUTABLE=${PY_A}"
assert_refused $? "TAU_PYTHON" "TAU_PYTHON and a different value"

if [ "$HAVE_LINK" = 1 ]; then
	TAU_PYTHON="$PY_LINK_A" run_preset "-DPython_EXECUTABLE=${PY_A}" \
		|| fail "TAU_PYTHON and the same file: exit $?: $(cat "$SCRATCH/err")"
	assert_python "$PY_A" "TAU_PYTHON and the same file"
else
	echo "preset-python self-check: skip TAU_PYTHON and the same file: this host cannot make a symbolic link"
fi

run_preset "-DPython_EXECUTABLE=${SCRATCH}/py/none"
assert_refused $? "no interpreter" "a missing file"

# The relative value names a real file from the root, where the run starts.
PY_A_REL="$(realpath --relative-to="$PARSER_ROOT" "$PY_A")"
run_preset "-DPython_EXECUTABLE=${PY_A_REL}"
assert_refused $? "-DPython_EXECUTABLE=${PY_A_REL} needs an absolute path" \
	"a relative value"

run_preset || fail "no value: exit $?: $(cat "$SCRATCH/err")"
assert_python "$PY_VENV" "no value"

TAU_PYTHON="$PY_B" run_preset \
	|| fail "TAU_PYTHON only: exit $?: $(cat "$SCRATCH/err")"
assert_python "$PY_B" "TAU_PYTHON only"

# ./dev gives the arguments after -- to ctest, as the CI jobs need it.
cat > "$SCRATCH/bin/ctest" <<'EOF'
#!/bin/bash
printf '%s\n' "$@" > "$FAKE_CTEST_LOG"
EOF
chmod +x "$SCRATCH/bin/ctest"
export FAKE_CTEST_LOG="$SCRATCH/ctest.log"
assert_ctest() {
	local label="$1" want="$2"
	shift 2
	: > "$FAKE_CTEST_LOG"
	(cd "$PARSER_ROOT" && bash "$PRESET_SCRIPT" release-tests run "$@") \
		> "$SCRATCH/out" 2> "$SCRATCH/err" || fail "${label}: exit $?: $(cat "$SCRATCH/err")"
	[ "$(tr '\n' ' ' < "$FAKE_CTEST_LOG")" = "--preset release-tests -j 1 --output-on-failure ${want}" ] \
		|| fail "${label}: ctest got: $(cat "$FAKE_CTEST_LOG")"
}
assert_ctest "ctest with no argument" ""
assert_ctest "ctest with arguments" "-LE some_label " -- -LE some_label

echo "preset-python self-check: ok"
