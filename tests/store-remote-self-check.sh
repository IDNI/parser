#!/bin/bash
# Hermetic self-check for the remote store bridge: the <dep>-<id> tag naming
# and the "remote miss builds" rule. A fake oras on PATH stands in for the
# registry, so nothing reaches the network and ~/.tau is never touched.
#
# The check sources devrc, points TAU_SHARED_PREFIX at a random scratch
# directory and drives dep_ensure with a file-based fake producer. One store
# entry is built locally, exported with the real store-transport.sh and handed
# to the fake oras as the remote payload.

set -u
# The case controls TAU_STORE_REMOTE itself; an ambient value must not leak in.
unset TAU_STORE_REMOTE

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
DEV_ROOT="$PARSER_ROOT"
# shellcheck source=/dev/null
source "$PARSER_ROOT/scripts/devrc"

fail() {
	echo "store-remote self-check: $*" >&2
	exit 1
}

# dep_ensure's stderr and the fake oras log hold the reason a remote pull or
# import gave up; print both so a failure names it and not only the symptom.
fail_remote() {
	local log
	for log in "$SCRATCH/remote.err" "$ORAS_LOG"; do
		echo "store-remote self-check: --- ${log} ---" >&2
		[ -f "$log" ] && cat "$log" >&2
	done
	fail "$*"
}

# A TMPDIR ending in / leaves // on macOS, and Git Bash reports /tmp and short
# names where CMake sees C:/...; either one breaks the string compare, so
# normalize the path before translating it.
to_cmake_path() {
	local path
	path="$(cd "$1" && pwd)"
	if command -v cygpath >/dev/null 2>&1; then
		cygpath -m -l "$path"
	else
		printf '%s' "$path"
	fi
}

# SCRATCH stays the POSIX form: PATH and the shell's own paths need it, and a
# converted C:/... path holds a colon that splits the :-separated PATH. Only a
# path compared against CMake's output takes the converted form.
SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/tau-store-remote.XXXXXX")" || exit 1
SCRATCH_CMAKE="$(to_cmake_path "$SCRATCH")"
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT
export TMPDIR="$SCRATCH/tmp"
mkdir -p "$TMPDIR" "$SCRATCH/bin"

# ── the fake oras ───────────────────────────────────────────────────────
export ORAS_LOG="$SCRATCH/oras.log"
: > "$ORAS_LOG"
cat > "$SCRATCH/bin/oras" <<'SH'
#!/bin/sh
printf '%s\n' "$*" >> "$ORAS_LOG"
# The real oras rejects an absolute path for both the pushed file and, on a
# pull, the output directory.
_abs() { case "$1" in /*|[A-Za-z]:[\\/]*) return 0 ;; *) return 1 ;; esac; }
sub="${1:-}"
# FAKE_ORAS_PLAN gives the outcome of each push or pull call in turn, for
# example "refused ok". A call past the end of the plan behaves normally.
if [ -n "${FAKE_ORAS_PLAN:-}" ] && { [ "$sub" = push ] || [ "$sub" = pull ]; }; then
	n=$(( $(wc -l < "$FAKE_ORAS_COUNT") + 1 ))
	printf 'x\n' >> "$FAKE_ORAS_COUNT"
	outcome="$(printf '%s\n' $FAKE_ORAS_PLAN | sed -n "${n}p")"
	case "$outcome" in
		refused)
			echo "Error: http2: Transport: cannot retry err [stream error: stream ID 13; REFUSED_STREAM] after Request.Body was written" >&2
			exit 1 ;;
		reset)
			echo "Error: read tcp 10.0.0.1:443: read: connection reset by peer" >&2
			exit 1 ;;
		timeout)
			echo "Error: dial tcp: i/o timeout" >&2
			exit 1 ;;
		401)
			echo "Error: response status code 401: Unauthorized" >&2
			exit 1 ;;
		403)
			echo "Error: response status code 403: Forbidden" >&2
			exit 1 ;;
		404)
			echo "Error: response status code 404: Not Found" >&2
			exit 1 ;;
		429)
			echo "Error: response status code 429: Too Many Requests" >&2
			exit 1 ;;
		503)
			echo "Error: response status code 503: Service Unavailable" >&2
			exit 1 ;;
		other)
			echo "Error: something else broke" >&2
			exit 1 ;;
	esac
fi
case "$sub" in
	manifest)
		exit 1
		;;
	pull)
		shift
		dir=""
		while [ "$#" -gt 0 ]; do
			case "$1" in
				-o) dir="$2"; shift 2 ;;
				*) shift ;;
			esac
		done
		[ -n "$dir" ] || exit 1
		if _abs "$dir"; then
			echo "Error: absolute file path detected: $dir" >&2
			exit 1
		fi
		if [ -n "${FAKE_ORAS_PULL_SRC:-}" ] && [ -f "$FAKE_ORAS_PULL_SRC" ]; then
			mkdir -p "$dir"
			cp "$FAKE_ORAS_PULL_SRC" "$dir/store-entry.tar"
			exit 0
		fi
		exit 1
		;;
	push)
		shift
		last=""
		for arg in "$@"; do
			case "$arg" in
				-*) ;;
				*) last="$arg" ;;
			esac
		done
		if [ -z "$last" ] || _abs "$last"; then
			echo "Error: absolute file path detected: $last" >&2
			exit 1
		fi
		exit 0
		;;
esac
exit 1
SH
chmod +x "$SCRATCH/bin/oras"
export PATH="$SCRATCH/bin:$PATH"

# ── a producer and its counter ──────────────────────────────────────────
COUNTER="$SCRATCH/producer.calls"
: > "$COUNTER"
calls() { wc -l < "$COUNTER" | tr -d ' '; }
fake_producer() {
	printf 'x\n' >> "$COUNTER"
	local prefix="$1"
	shift
	mkdir -p "$prefix"
	printf 'hello\n' > "$prefix/file.txt"
}

BLOCK="$(printf 'dep=demo\nsource=remote')"
ID="$(printf '%s\n' "$BLOCK" > "$SCRATCH/block"
	cmake -P "$PARSER_ROOT/cmake/tau-manifest.cmake" input-id-file "$SCRATCH/block")"

# ── 1. tag naming ───────────────────────────────────────────────────────
tag="$("$PARSER_ROOT/scripts/store-remote.sh" tag demo "$ID")" \
	|| fail "tag naming failed"
[ "$tag" = "demo-${ID}" ] || fail "tag is '${tag}', expected 'demo-${ID}'"

long_dep="$(printf 'd%.0s' $(seq 1 100))"
long_tag="$("$PARSER_ROOT/scripts/store-remote.sh" tag "$long_dep" "$ID")" \
	|| fail "long tag naming failed"
[ "${#long_tag}" -le 128 ] || fail "long tag is ${#long_tag} chars, over 128"
[ "$long_tag" != "${long_dep}-${ID}" ] || fail "an over-long tag was not shortened"
expr "x${long_tag}" : 'x[A-Za-z0-9_][A-Za-z0-9._-]*$' > /dev/null \
	|| fail "the shortened tag '${long_tag}' is not a valid OCI tag"

# ── 2. a remote read on a miss: the producer is not called ──────────────
export TAU_SHARED_PREFIX="$SCRATCH_CMAKE/source-store"
source_out=""
dep_ensure source_out producer demo "$BLOCK" fake_producer \
	|| fail "the source producer failed"
[ "$(calls)" -eq 1 ] || fail "the source producer ran $(calls) times, expected 1"
"$PARSER_ROOT/scripts/store-transport.sh" export "$TAU_SHARED_PREFIX" \
	"$SCRATCH/remote.tar" "demo/${ID}" >&2 \
	|| fail "the payload export failed"
[ -f "$SCRATCH/remote.tar" ] || fail "the payload export wrote no tar"

export TAU_STORE_REMOTE="ghcr.io/self-check/tau-store"
export FAKE_ORAS_PULL_SRC="$SCRATCH/remote.tar"
export TAU_SHARED_PREFIX="$SCRATCH_CMAKE/remote-store"
before="$(calls)"
remote_out=""
if ! dep_ensure remote_out producer demo "$BLOCK" fake_producer \
		2>"$SCRATCH/remote.err"; then
	fail_remote "a remote-hit read failed"
fi
[ "$(calls)" -eq "$before" ] \
	|| fail_remote "a remote hit called the producer ($(calls) calls)"
[ -f "$remote_out/file.txt" ] || fail "a remote hit exposed no package"
case "$remote_out" in
	"$TAU_SHARED_PREFIX"/store/demo/*/prefix) ;;
	*) fail "the remote prefix is not store-based: $remote_out (shared prefix: $TAU_SHARED_PREFIX)" ;;
esac
grep -q "^pull " "$ORAS_LOG" || fail_remote "a remote hit never called oras pull"
# The hit takes the prefix that the import verified, in the form of a lookup.
remote_lookup="$(cmake -P "$PARSER_ROOT/cmake/tau-store.cmake" lookup \
	"$TAU_SHARED_PREFIX" demo "$ID" | sed -n '2p')"
[ "$remote_out" = "$remote_lookup" ] \
	|| fail "the remote prefix '$remote_out' differs from the lookup '$remote_lookup'"
for f in "$TAU_SHARED_PREFIX"/store/demo/*.pulled-*; do
	if [ -e "$f" ]; then fail "a remote hit left its prefix file: $f"; fi
done

# ── 3. a remote miss builds: the producer is called ─────────────────────
unset FAKE_ORAS_PULL_SRC
export TAU_SHARED_PREFIX="$SCRATCH_CMAKE/miss-store"
before="$(calls)"
miss_out=""
if ! dep_ensure miss_out producer demo "$BLOCK" fake_producer \
		2>"$SCRATCH/miss.err"; then
	fail "a remote miss did not build"
fi
[ "$(calls)" -eq $((before + 1)) ] \
	|| fail "a remote miss did not call the producer"
[ -f "$miss_out/file.txt" ] || fail "a remote miss exposed no package"
grep -q "is not on ${TAU_STORE_REMOTE}; building" "$SCRATCH/miss.err" \
	|| fail "a remote miss was not reported"

# ── 4. a push names the tar relative to the temp folder ─────────────────
# The fake oras rejects an absolute path, as the real one does, so this
# fails if store_remote_push hands it the staged absolute tar path.
: > "$ORAS_LOG"
if ! "$PARSER_ROOT/scripts/store-remote.sh" push "$TAU_SHARED_PREFIX" \
		"demo/${ID}" 2>"$SCRATCH/push.err"; then
	fail_remote "a remote push failed"
fi
grep -q "^push " "$ORAS_LOG" || fail_remote "a remote push never called oras push"
case "$(grep '^push ' "$ORAS_LOG" | tail -n 1)" in
	*" store-entry.tar") ;;
	*) fail_remote "the push did not name store-entry.tar" ;;
esac

# ── 5. no remote: oras is never invoked and the producer builds ─────────
unset TAU_STORE_REMOTE
export TAU_SHARED_PREFIX="$SCRATCH_CMAKE/local-store"
: > "$ORAS_LOG"
before="$(calls)"
local_out=""
if ! dep_ensure local_out producer demo "$BLOCK" fake_producer \
		2>"$SCRATCH/local.err"; then
	fail "a local build failed"
fi
[ "$(calls)" -eq $((before + 1)) ] || fail "a local build did not call the producer"
[ -f "$local_out/file.txt" ] || fail "a local build exposed no package"
[ ! -s "$ORAS_LOG" ] || fail "oras ran with TAU_STORE_REMOTE unset"

# ── 6. an upper-case repository is folded down ──────────────────────────
# The real remote is written with the repository's case, but an OCI
# repository name must be lower case, so the ref folds it before oras sees it.
export TAU_STORE_REMOTE="ghcr.io/Self-Check/Tau-Store"
: > "$ORAS_LOG"
if ! "$PARSER_ROOT/scripts/store-remote.sh" push "$TAU_SHARED_PREFIX" \
		"demo/${ID}" 2>"$SCRATCH/upper.err"; then
	fail_remote "a push to an upper-case remote failed"
fi
grep -q "^push .*ghcr.io/self-check/tau-store:demo-${ID}" "$ORAS_LOG" \
	|| fail_remote "an upper-case repository was not folded down"

# ── 7. a transient registry fault gets a bounded retry ──────────────────
# A fake token in the environment must never reach the retry lines.
export FAKE_ORAS_COUNT="$SCRATCH/oras.count"
export TAU_STORE_ORAS_RETRY_PAUSE=0
export ORAS_PASSWORD="fake-secret-token-7f3a"
export STORE_TOKEN="$ORAS_PASSWORD"
retry_lines() { grep -c '^store: oras ' "$SCRATCH/retry.err"; }
oras_calls() { wc -l < "$FAKE_ORAS_COUNT" | tr -d ' '; }
# expect_oras <sub> <plan> <rc> <calls> <retry lines> [<class>]
expect_oras() {
	local sub="$1" plan="$2" want_rc="$3" want_calls="$4" want_lines="$5"
	local class="${6:-}" rc root
	: > "$FAKE_ORAS_COUNT"
	export FAKE_ORAS_PLAN="$plan"
	if [ "$sub" = pull ]; then
		root="$(mktemp -d "$SCRATCH/pull-store.XXXXXX")"
		FAKE_ORAS_PULL_SRC="$SCRATCH/remote.tar" \
			"$PARSER_ROOT/scripts/store-remote.sh" pull "$root" \
			"demo/${ID}" 2>"$SCRATCH/retry.err"
		rc=$?
	else
		"$PARSER_ROOT/scripts/store-remote.sh" push "$TAU_SHARED_PREFIX" \
			"demo/${ID}" 2>"$SCRATCH/retry.err"
		rc=$?
	fi
	[ "$rc" -eq "$want_rc" ] \
		|| { cat "$SCRATCH/retry.err" >&2; fail "${sub} '${plan}': rc ${rc}, expected ${want_rc}"; }
	[ "$(oras_calls)" -eq "$want_calls" ] \
		|| fail "${sub} '${plan}': $(oras_calls) oras calls, expected ${want_calls}"
	[ "$(retry_lines)" -eq "$want_lines" ] \
		|| fail "${sub} '${plan}': $(retry_lines) retry lines, expected ${want_lines}"
	if [ -n "$class" ]; then
		grep -q "^store: oras ${sub} try 1 of 3 failed (${class}), retry in 0 s$" \
			"$SCRATCH/retry.err" || fail "${sub} '${plan}': no retry line of class ${class}"
	fi
	if grep -q "$ORAS_PASSWORD" "$SCRATCH/retry.err"; then
		fail "${sub} '${plan}': the token reached stderr"
	fi
	if [ "$sub" = pull ] && [ "$want_rc" -eq 0 ]; then
		[ -f "$root/store/demo/${ID}/prefix/file.txt" ] \
			|| fail "pull '${plan}': the retried pull imported no package"
	fi
}
expect_oras push "refused ok" 0 2 1 network
expect_oras push "reset ok" 0 2 1 network
expect_oras push "timeout ok" 0 2 1 timeout
expect_oras push "429 ok" 0 2 1 "http 429"
expect_oras push "503 ok" 0 2 1 "http 5xx"
expect_oras push "refused 503 refused" 1 3 2
expect_oras push "401" 1 1 0
expect_oras push "403" 1 1 0
expect_oras push "404" 1 1 0
expect_oras push "other" 1 1 0
expect_oras push "refused 401" 1 2 1
expect_oras pull "refused ok" 0 2 1 network
expect_oras pull "429 ok" 0 2 1 "http 429"
expect_oras pull "503 503 503" 1 3 2
expect_oras pull "401" 1 1 0
# The last failed try keeps its oras error on stderr.
expect_oras push "503 503 refused" 1 3 2
grep -q "REFUSED_STREAM" "$SCRATCH/retry.err" \
	|| fail "the error of the last try is not on stderr"
# A pause that is not a number falls back to the default of 2 s.
TAU_STORE_ORAS_RETRY_PAUSE=x
: > "$FAKE_ORAS_COUNT"
FAKE_ORAS_PLAN="refused ok" "$PARSER_ROOT/scripts/store-remote.sh" push \
	"$TAU_SHARED_PREFIX" "demo/${ID}" 2>"$SCRATCH/retry.err" \
	|| fail "a push with a bad pause value failed"
grep -q "failed (network), retry in 2 s$" "$SCRATCH/retry.err" \
	|| fail "a bad pause value did not fall back to 2 s"
unset FAKE_ORAS_PLAN TAU_STORE_ORAS_RETRY_PAUSE ORAS_PASSWORD STORE_TOKEN

echo "store-remote self-check passed" >&2
exit 0
