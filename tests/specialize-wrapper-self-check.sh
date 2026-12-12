#!/bin/bash
# Hermetic self-check for the library kind that ./dev specialize gives to the
# configure. A fake cmake on PATH records each call, so nothing is built.
# A fake git answers the submodule check, so a tree without .git works too.

set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
SCRATCH="$(mktemp -d)"
trap 'rm -rf "$SCRATCH"' EXIT

fail() {
	echo "specialize-wrapper self-check: $*" >&2
	exit 1
}

REAL_CMAKE="$(command -v cmake)" || fail "no cmake on PATH"
export REAL_CMAKE
mkdir -p "$SCRATCH/bin"
# The jobs resolver runs a cmake script, so a -P call goes to the real cmake.
cat > "$SCRATCH/bin/cmake" <<'EOF'
#!/bin/bash
[ "${1-}" = "-P" ] && exec "$REAL_CMAKE" "$@"
for arg in "$@"; do printf '%s\n' "$arg"; done >> "$FAKE_CMAKE_LOG"
echo "---" >> "$FAKE_CMAKE_LOG"
EOF
cat > "$SCRATCH/bin/git" <<'EOF'
#!/bin/bash
[ "$1 $2" = "submodule status" ] && exit 0
echo "fake git: unexpected call: $*" >&2
exit 1
EOF
chmod +x "$SCRATCH/bin/cmake" "$SCRATCH/bin/git"
: > "$SCRATCH/g.tgf"

KINDS=(HEADER_ONLY STATIC_LIBRARY SHARED_LIBRARY)

# The -D options of the configure call, which is the first call.
configure_args() {
	export FAKE_CMAKE_LOG="$SCRATCH/cmake.log"
	: > "$FAKE_CMAKE_LOG"
	(cd "$SCRATCH" && PATH="$SCRATCH/bin:$PATH" TAU_BUILD_JOBS=1 \
		bash "$PARSER_ROOT/scripts/specialize.sh" "$SCRATCH/g.tgf" "$@") \
		> "$SCRATCH/out.log" 2>&1 \
		|| { cat "$SCRATCH/out.log" >&2; fail "specialize.sh failed for: $*"; }
	sed '/^---$/q' "$FAKE_CMAKE_LOG" | grep '^-D'
}

# The value of the library kind $2 in the options $1, empty when absent.
kind_value() {
	grep -E "^-DTAU_PARSER_BUILD_$2(:BOOL)?=" <<<"$1" | tail -n 1 | sed 's/^[^=]*=//'
}

# The kinds that are on after the options $1 meet a cache whose kind $2 is on,
# with the same rule as CMakeLists.txt: header-only clashes with a library.
check_no_clash() {
	local args="$1" cached="$2" kind value on=()
	for kind in "${KINDS[@]}"; do
		value="$(kind_value "$args" "$kind")"
		[ -z "$value" ] && [ "$kind" = "$cached" ] && value=ON
		[ "$value" = ON ] && on+=("$kind")
	done
	if [[ " ${on[*]-} " == *" HEADER_ONLY "* ]] && [ "${#on[@]}" -gt 1 ]; then
		fail "a cache with ${cached}=ON clashes: ${on[*]} are on"
	fi
}

# No library option: the three static-library options.
args="$(configure_args)"
[ "$(kind_value "$args" STATIC_LIBRARY)" = ON ] || fail "no STATIC_LIBRARY=ON by default"
[ "$(kind_value "$args" SHARED_LIBRARY)" = OFF ] || fail "no SHARED_LIBRARY=OFF by default"
[ "$(kind_value "$args" HEADER_ONLY)" = OFF ] || fail "no HEADER_ONLY=OFF by default"
for kind in "${KINDS[@]}"; do
	check_no_clash "$args" "$kind"
done

# A library option of the caller: it stays alone, and the default adds none.
for given in -DTAU_PARSER_BUILD_HEADER_ONLY=ON \
		-DTAU_PARSER_BUILD_STATIC_LIBRARY:BOOL=ON \
		-DTAU_PARSER_BUILD_SHARED_LIBRARY=ON; do
	args="$(configure_args "$given")"
	[ "$(grep -cE '^-DTAU_PARSER_BUILD_(HEADER_ONLY|STATIC_LIBRARY|SHARED_LIBRARY)[:=]' <<<"$args")" = 1 ] \
		|| fail "with ${given} the configure gets other library options: ${args}"
	grep -qxF -- "$given" <<<"$args" || fail "the configure loses ${given}"
done

echo "specialize-wrapper self-check: ok"
