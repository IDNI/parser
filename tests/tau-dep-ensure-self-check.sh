#!/bin/bash
# Hermetic self-check for dep_ensure in external/parser/scripts/devrc.
#
# Sources devrc, points TAU_SHARED_PREFIX at a random build-local scratch
# directory, and drives dep_ensure with a file-based fake producer. The real
# ~/.tau is never read or written.

set -u
# The remote read is off for this check; the fake producer is the only source.
unset TAU_STORE_REMOTE
unset TAU_DEP_CLAIM_STALE

HERE="$(cd "$(dirname "$0")" && pwd)"
PARSER_ROOT="$(cd "$HERE/.." && pwd)"
DEV_ROOT="$PARSER_ROOT"
# shellcheck source=/dev/null
source "$PARSER_ROOT/scripts/devrc"

fail() {
	echo "tau-dep-ensure self-check: $*" >&2
	exit 1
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

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/tau-dep-ensure.XXXXXX")" || exit 1
SCRATCH="$(to_cmake_path "$SCRATCH")"
cleanup() { rm -rf "$SCRATCH"; }
trap cleanup EXIT
export TAU_SHARED_PREFIX="$SCRATCH/shared"
export TMPDIR="$SCRATCH/tmp"
mkdir -p "$TMPDIR"

COUNTER="$SCRATCH/producer.calls"
: > "$COUNTER"
# A read loop, not wc and tr: each process start costs much on Windows.
calls() {
	local n=0 line
	while IFS= read -r line; do
		n=$((n + 1))
	done < "$COUNTER"
	printf '%s\n' "$n"
}

fake_producer() {
	printf 'x\n' >> "$COUNTER"
	local prefix="$1"
	shift
	mkdir -p "$prefix"
	printf 'hello\n' > "$prefix/file.txt"
}

fake_producer_fail() {
	printf 'x\n' >> "$COUNTER"
	local prefix="$1"
	shift
	mkdir -p "$prefix"
	printf 'partial\n' > "$prefix/partial.txt"
	return 7
}

fake_producer_exit() {
	printf 'x\n' >> "$COUNTER"
	local prefix="$1"
	shift
	mkdir -p "$prefix"
	printf 'partial\n' > "$prefix/partial.txt"
	exit 9
}

fake_producer_path() {
	printf 'x\n' >> "$COUNTER"
	local prefix="$1"
	shift
	mkdir -p "$prefix"
	printf '%s/secret\n' "$HOME" > "$prefix/leak.txt"
}

fake_producer_foreign_path() {
	printf 'x\n' >> "$COUNTER"
	local prefix="$1"
	shift
	mkdir -p "$prefix"
	printf '/home/%s\n' 'runner/foreign-secret' > "$prefix/foreign.txt"
}

bridge_id() {
	local file out
	file="$(mktemp "${TMPDIR:-/tmp}/tau-dep-id.XXXXXX")" || return 1
	printf '%s\n' "$1" > "$file"
	out="$(cmake -P "$PARSER_ROOT/cmake/tau-manifest.cmake" input-id-file "$file" 2>/dev/null)"
	rm -f "$file"
	printf '%s' "$out"
}

BLOCK="$(printf 'dep=demo\nsource=abc')"
BLOCK_OTHER="$(printf 'dep=demo\nsource=xyz')"

# dep_common_fields prints each hash key once.
DEP_RECIPE="$PARSER_ROOT/scripts/dep/linux-x86_64/ftxui.sh"
DEP_RECIPE_COMMON="$PARSER_ROOT/scripts/dep/common/ftxui.sh"
_common="$(dep_common_fields)" || fail "dep_common_fields failed"
for _key in recipe_hash recipe_common_hash helper_build_hash \
		provenance.publish_helper_hash provenance.manifest_writer_hash \
		provenance.store_writer_hash; do
	_n="$(printf '%s\n' "$_common" | grep -c "^${_key}=" || true)"
	[ "$_n" -eq 1 ] || fail "dep_common_fields printed ${_key} ${_n} times"
done

DEP_BUILD_ORIG="$PARSER_ROOT/scripts/dep-build"
DEP_BUILD_BASE="$SCRATCH/dep-build.base"
DEP_BUILD_COPY="$SCRATCH/dep-build"
cp "$DEP_BUILD_ORIG" "$DEP_BUILD_BASE" \
	|| fail "cannot create the dep-build baseline"
cp "$DEP_BUILD_ORIG" "$DEP_BUILD_COPY" \
	|| fail "cannot create the dep-build scratch copy"
export TAU_DEP_BUILD_HELPER="$DEP_BUILD_COPY"

rewrite_dep_build_copy() {
	python3 - "$DEP_BUILD_COPY" "$1" "$2" <<'PY'
import pathlib, sys
path = pathlib.Path(sys.argv[1])
old = sys.argv[2]
new = sys.argv[3]
text = path.read_text()
if old not in text:
	sys.exit(1)
path.write_text(text.replace(old, new, 1))
PY
}

reload_dep_build_copy() {
	# shellcheck source=/dev/null
	source "$DEP_BUILD_COPY" || return 1
	__devrc_dir="$PARSER_ROOT/scripts"
	return 0
}
reload_dep_build_copy || fail "cannot load dep-build scratch copy"

helper_build_hash_for() {
	DEP_RECIPE="$1"
	DEP_RECIPE_COMMON="$2"
	dep_common_fields | sed -n 's/^helper_build_hash=//p'
}

collect_parser_helper_hashes() {
	local dep recipe common hash
	for dep in boost-headers ftxui unordered-dense boringssl argon2 parser-sdk \
			parser-wasm; do
		case "$dep" in
			parser-wasm)
				recipe="$PARSER_ROOT/scripts/dep/wasm32-emscripten/${dep}.sh"
				;;
			*)
				recipe="$PARSER_ROOT/scripts/dep/linux-x86_64/${dep}.sh"
				;;
		esac
		common="$PARSER_ROOT/scripts/dep/common/${dep}.sh"
		hash="$(helper_build_hash_for "$recipe" "$common")" || return 1
		printf '%s=%s\n' "$dep" "$hash"
	done
}

base_helper_hash="$(helper_build_hash_for "$DEP_RECIPE" "$DEP_RECIPE_COMMON")" \
	|| fail "cannot read the base helper_build_hash"

# A function that only dep_ensure calls changes the key.
cp "$DEP_BUILD_BASE" "$DEP_BUILD_COPY" || fail "cannot reset dep-build scratch copy"
rewrite_dep_build_copy \
	'	"$producer" "${staging}/prefix" "$@"' \
	'	: "$producer"
	"$producer" "${staging}/prefix" "$@"' \
	|| fail "cannot edit dep_build_producer"
reload_dep_build_copy || fail "cannot reload dep-build after the producer change"
producer_helper_hash="$(helper_build_hash_for "$DEP_RECIPE" "$DEP_RECIPE_COMMON")" \
	|| fail "cannot read helper_build_hash after the producer change"
[ "$producer_helper_hash" != "$base_helper_hash" ] \
	|| fail "a change of dep_build_producer did not change helper_build_hash"

# A line outside each function changes the key.
cp "$DEP_BUILD_BASE" "$DEP_BUILD_COPY" || fail "cannot reset dep-build scratch copy"
rewrite_dep_build_copy 'DEP_VAR_KEYS=""' 'DEP_VAR_KEYS=""
:' \
	|| fail "cannot edit a line outside each function"
reload_dep_build_copy || fail "cannot reload dep-build after the top-level change"
top_helper_hash="$(helper_build_hash_for "$DEP_RECIPE" "$DEP_RECIPE_COMMON")" \
	|| fail "cannot read helper_build_hash after the top-level change"
[ "$top_helper_hash" != "$base_helper_hash" ] \
	|| fail "a line outside each function did not change helper_build_hash"

# A missing or empty dep-build gives no helper_build_hash.
: > "$SCRATCH/dep-build.empty"
TAU_DEP_BUILD_HELPER="$SCRATCH/dep-build.empty" dep_build_helper_hash 2> /dev/null \
	&& fail "an empty dep-build gave a helper_build_hash"
TAU_DEP_BUILD_HELPER="$SCRATCH/dep-build.missing" dep_build_helper_hash 2> /dev/null \
	&& fail "a missing dep-build gave a helper_build_hash"

# A used dep-build function changes the key.
cp "$DEP_BUILD_BASE" "$DEP_BUILD_COPY" || fail "cannot reset dep-build scratch copy"
rewrite_dep_build_copy \
	'		echo "-Wno-unused-cli"' \
	'		echo "-Wno-unused-cli "' \
	|| fail "cannot edit a used dep-build function"
reload_dep_build_copy || fail "cannot reload dep-build after the used change"
used_helper_hash="$(helper_build_hash_for "$DEP_RECIPE" "$DEP_RECIPE_COMMON")" \
	|| fail "cannot read helper_build_hash after the used change"
[ "$used_helper_hash" != "$base_helper_hash" ] \
	|| fail "a used dep-build function did not change helper_build_hash"

# A function called by a used function changes the key.
cp "$DEP_BUILD_BASE" "$DEP_BUILD_COPY" || fail "cannot reset dep-build scratch copy"
rewrite_dep_build_copy \
	'	target_arch="$(dep_target_arch "$1")"' \
	'	target_arch="$(dep_target_arch "$1")"; : "$target_arch"' \
	|| fail "cannot edit a transitive dep-build function"
reload_dep_build_copy || fail "cannot reload dep-build after the transitive change"
transitive_helper_hash="$(helper_build_hash_for "$DEP_RECIPE" "$DEP_RECIPE_COMMON")" \
	|| fail "cannot read helper_build_hash after the transitive change"
[ "$transitive_helper_hash" != "$base_helper_hash" ] \
	|| fail "a transitive dep-build function did not change helper_build_hash"

# A new dep-build function changes every parser producer key.
cp "$DEP_BUILD_BASE" "$DEP_BUILD_COPY" || fail "cannot reset dep-build scratch copy"
reload_dep_build_copy || fail "cannot reload dep-build before key collection"
all_keys_before="$(collect_parser_helper_hashes)" \
	|| fail "cannot read parser producer helper hashes before adding a function"
printf '\n%s\n' \
	'dep_new_function() {
	:
}' >> "$DEP_BUILD_COPY" \
	|| fail "cannot append a new dep-build function"
reload_dep_build_copy || fail "cannot reload dep-build after adding a function"
all_keys_after="$(collect_parser_helper_hashes)" \
	|| fail "cannot read parser producer helper hashes after adding a function"
while IFS= read -r _key; do
	printf '%s\n' "$all_keys_after" | grep -qxF "$_key" \
		&& fail "a new dep-build function kept the key ${_key%%=*}"
done <<< "$all_keys_before"

# shellcheck source=/dev/null
source "$DEP_BUILD_ORIG" || fail "cannot restore dep-build from the baseline"
__devrc_dir="$PARSER_ROOT/scripts"

# dep_require_commit takes only a full lowercase commit id.
_commit=0123456789abcdef0123456789abcdef01234567
dep_require_commit dep-x X_COMMIT "$_commit" \
	|| fail "dep_require_commit refused a full commit id"
for _bad in "" "${_commit%?}" "${_commit}0" "${_commit%?}g" \
		"0123456789ABCDEF0123456789ABCDEF01234567"; do
	dep_require_commit dep-x X_COMMIT "$_bad" 2> /dev/null \
		&& fail "dep_require_commit took '${_bad}'"
done

# dep_fetch_commit exports a local commit, and refuses a missing one.
_src="$SCRATCH/fetch-src"
git init -q "$_src" || fail "cannot make the fetch source"
printf 'tree\n' > "$_src/a.txt"
git -C "$_src" add a.txt || fail "cannot add to the fetch source"
git -C "$_src" -c user.name=t -c user.email=t@example.invalid -c commit.gpgsign=false \
	commit -q -m x || fail "cannot commit to the fetch source"
_head="$(git -C "$_src" rev-parse HEAD)"
dep_fetch_commit dep-x "$SCRATCH/fetch-out" unused "$_head" "$_src" \
	|| fail "dep_fetch_commit failed on a local commit"
cmp -s "$_src/a.txt" "$SCRATCH/fetch-out/a.txt" \
	|| fail "dep_fetch_commit did not export the tree"
[ ! -e "$SCRATCH/fetch-out/.git" ] || fail "dep_fetch_commit copied the git folder"
dep_fetch_commit dep-x "$SCRATCH/fetch-none" unused "$_commit" "$_src" 2> /dev/null \
	&& fail "dep_fetch_commit took a commit that the checkout does not have"

# The tree keeps the committed bytes under the line-end config of Git for
# Windows, also for a file with the text attribute.
printf 'lf\n' > "$_src/b.txt"
printf 'crlf\r\n' > "$_src/c.bin"
printf 'b.txt text\nc.bin -text\n' > "$_src/.gitattributes"
git -C "$_src" add b.txt c.bin .gitattributes || fail "cannot add the line-end files"
git -C "$_src" -c user.name=t -c user.email=t@example.invalid -c commit.gpgsign=false \
	commit -q -m y || fail "cannot commit the line-end files"
_head="$(git -C "$_src" rev-parse HEAD)"
printf '[core]\n\tautocrlf = true\n\teol = crlf\n' > "$SCRATCH/crlf.gitconfig"
for _mode in local fetch; do
	_out="$SCRATCH/fetch-crlf-${_mode}"
	if [ "$_mode" = local ]; then
		GIT_CONFIG_SYSTEM="$SCRATCH/crlf.gitconfig" \
			dep_fetch_commit dep-x "$_out" unused "$_head" "$_src" 2> /dev/null
	else
		GIT_CONFIG_SYSTEM="$SCRATCH/crlf.gitconfig" \
			dep_fetch_commit dep-x "$_out" "$_src" "$_head" 2> /dev/null
	fi || fail "dep_fetch_commit (${_mode}) failed under core.autocrlf=true"
	for _f in a.txt b.txt c.bin; do
		cmp -s "$_src/${_f}" "${_out}/${_f}" \
			|| fail "dep_fetch_commit (${_mode}) changed the bytes of ${_f}"
	done
done

# dep_compiler_takes_msvc_options finds cl and clang-cl by the name. The
# path has no random part, because dep_compiler_id reads the error text that
# holds it.
for _cxx in cl cl.exe clang-cl clang-cl.exe CLANG-CL.EXE; do
	dep_compiler_takes_msvc_options "no-bin/${_cxx}" 2> /dev/null \
		|| fail "dep_compiler_takes_msvc_options refused ${_cxx}"
done
for _cxx in clang clang++ g++ c++; do
	dep_compiler_takes_msvc_options "no-bin/${_cxx}" 2> /dev/null \
		&& fail "dep_compiler_takes_msvc_options took ${_cxx}"
done

BLOCK_SEMI="$(printf 'dep=demo\nnote=a;b')"
FAIL_BLOCK="$(printf 'dep=faildep\nsource=abc')"
EXIT_BLOCK="$(printf 'dep=exitdep\nsource=abc')"
CONC_BLOCK="$(printf 'dep=concurrent\nsource=abc')"
PATH_BLOCK="$(printf 'source=abc')"
FOREIGN_BLOCK="$(printf 'source=foreign')"
STALE_BLOCK="$(printf 'dep=staledep\nsource=abc')"

# 1. a cold producer builds once and exposes the package
out=""
dep_ensure out producer demo "$BLOCK" fake_producer || fail "cold producer failed"
[ "$(calls)" -eq 1 ] || fail "cold producer calls=$(calls), expected 1"
[ -f "$out/file.txt" ] || fail "cold producer did not expose the package"
case "$out" in
	"$TAU_SHARED_PREFIX"/store/demo/*/prefix) ;;
	*) fail "output prefix is not store-based: $out (shared prefix: $TAU_SHARED_PREFIX)" ;;
esac

# 2. a warm hit never calls the producer
out_warm=""
dep_ensure out_warm producer demo "$BLOCK" fake_producer || fail "warm hit failed"
[ "$(calls)" -eq 1 ] || fail "warm hit called the producer (calls=$(calls))"
[ "$out_warm" = "$out" ] || fail "warm hit returned a different prefix: $out_warm, expected $out"

# 3. a consumer hit never calls the producer
out_consumer=""
dep_ensure out_consumer consumer demo "$BLOCK" fake_producer || fail "consumer hit failed"
[ "$(calls)" -eq 1 ] || fail "consumer hit called the producer (calls=$(calls))"
[ "$out_consumer" = "$out" ] || fail "consumer hit returned a different prefix: $out_consumer, expected $out"

# 4. a changed field creates a new id and calls the producer again
out_changed=""
dep_ensure out_changed producer demo "$BLOCK_OTHER" fake_producer || fail "changed field failed"
[ "$(calls)" -eq 2 ] || fail "changed field did not call the producer (calls=$(calls))"
[ "$out_changed" != "$out" ] || fail "changed field reused the old entry"

# 5. a consumer miss fails and does not call the producer
before="$(calls)"
dep_ensure unused_consumer consumer missing "$BLOCK" fake_producer \
	&& fail "a consumer miss succeeded"
[ "$(calls)" -eq "$before" ] || fail "a consumer miss called the producer"

# 6. a semicolon field value survives and gives a distinct id
id_plain="$(bridge_id "$BLOCK")"
id_semi="$(bridge_id "$BLOCK_SEMI")"
[ "$id_plain" != "$id_semi" ] || fail "a semicolon value did not change the id"
out_semi=""
dep_ensure out_semi producer demo "$BLOCK_SEMI" fake_producer || fail "semicolon block failed"
[ "$(calls)" -eq 3 ] || fail "semicolon block did not call the producer"
[ -f "$out_semi/file.txt" ] || fail "semicolon block did not expose the package"
before="$(calls)"
out_semi_warm=""
dep_ensure out_semi_warm producer demo "$BLOCK_SEMI" fake_producer \
	|| fail "semicolon warm hit failed"
[ "$(calls)" -eq "$before" ] || fail "semicolon warm hit called the producer"
[ "$out_semi_warm" = "$out_semi" ] || fail "semicolon warm hit returned a different prefix: $out_semi_warm, expected $out_semi"

# 7. a producer failure leaves no final entry and removes its staging
before="$(calls)"
dep_ensure unused_fail producer faildep "$FAIL_BLOCK" fake_producer_fail \
	&& fail "a producer failure succeeded"
[ "$(calls)" -eq $((before + 1)) ] || fail "the failing producer was not called"
fail_id="$(bridge_id "$FAIL_BLOCK")"
if ls -d "$TAU_SHARED_PREFIX/store/faildep/"*.staging-* >/dev/null 2>&1; then
	fail "a failed producer left a staging entry"
fi
if ls -d "$TAU_SHARED_PREFIX/store/faildep/"*.claim >/dev/null 2>&1; then
	fail "a failed producer left a claim"
fi
lookup="$(cmake -P "$PARSER_ROOT/cmake/tau-store.cmake" lookup \
	"$TAU_SHARED_PREFIX" faildep "$fail_id" 2>"${SCRATCH}/lookup.err")" \
	|| { cat "${SCRATCH}/lookup.err" >&2; fail "lookup after a failed producer errored"; }
[ "$lookup" = "miss" ] || fail "a failed producer left a final entry"

# 7b. a producer that calls exit is cleaned up by the EXIT trap
before="$(calls)"
dep_ensure unused_exit producer exitdep "$EXIT_BLOCK" fake_producer_exit \
	&& fail "a producer that exited was accepted"
[ "$(calls)" -eq $((before + 1)) ] || fail "the exiting producer was not called"
exit_id="$(bridge_id "$EXIT_BLOCK")"
if ls -d "$TAU_SHARED_PREFIX/store/exitdep/"*.staging-* >/dev/null 2>&1; then
	fail "an exiting producer left a staging entry"
fi
if ls -d "$TAU_SHARED_PREFIX/store/exitdep/"*.claim >/dev/null 2>&1; then
	fail "an exiting producer left a claim"
fi
lookup="$(cmake -P "$PARSER_ROOT/cmake/tau-store.cmake" lookup \
	"$TAU_SHARED_PREFIX" exitdep "$exit_id" 2>"${SCRATCH}/lookup.err")" \
	|| { cat "${SCRATCH}/lookup.err" >&2; fail "lookup after an exiting producer errored"; }
[ "$lookup" = "miss" ] || fail "an exiting producer left a final entry"
if ls "$TMPDIR/"tau-dep-block.* >/dev/null 2>&1; then
	fail "an exiting producer left a block temp file"
fi

# 7c. a failing or empty shared-prefix resolver is rejected before any path
before="$(calls)"
( dep_shared_prefix() { return 1; }
  dep_ensure _r producer demo "$BLOCK" fake_producer \
	2>"$SCRATCH/resolver.err" && exit 1
  exit 0 ) || fail "a failing resolver was accepted"
grep -q "TAU_SHARED_PREFIX" "$SCRATCH/resolver.err" \
	|| fail "a failing resolver was not reported"
( dep_shared_prefix() { printf '%s' ""; }
  dep_ensure _r producer demo "$BLOCK" fake_producer \
	2>"$SCRATCH/resolver2.err" && exit 1
  exit 0 ) || fail "an empty resolver was accepted"
grep -q "TAU_SHARED_PREFIX" "$SCRATCH/resolver2.err" \
	|| fail "an empty resolver was not reported"
if grep -q "/store/" "$SCRATCH/resolver2.err"; then
	fail "a root-level store path was attempted"
fi
[ "$(calls)" -eq "$before" ] || fail "a rejected resolver ran a producer"

# 8. common output variable names are set on the caller
dep_ensure prefix producer demo "$BLOCK" fake_producer || fail "out-var prefix failed"
[ "$prefix" = "$out" ] || fail "out-var prefix was not set to the store prefix: $prefix, expected $out"
dep_ensure id producer demo "$BLOCK" fake_producer || fail "out-var id failed"
[ "$id" = "$out" ] || fail "out-var id was not set: $id, expected $out"
dep_ensure status producer demo "$BLOCK" fake_producer || fail "out-var status failed"
[ "$status" = "$out" ] || fail "out-var status was not set: $status, expected $out"

# 9. invalid arguments fail
dep_ensure out bogus demo "$BLOCK" fake_producer && fail "an invalid mode was accepted"
dep_ensure 1bad producer demo "$BLOCK" fake_producer && fail "an invalid out-var was accepted"
dep_ensure _tau_dep_ensure_reserved producer demo "$BLOCK" fake_producer \
	&& fail "a reserved out-var was accepted"
dep_ensure out producer && fail "too few arguments were accepted"

# 10. a young claim with no owner file fails closed, is not removed, and runs
# no producer
stale_id="$(bridge_id "$STALE_BLOCK")"
mkdir -p "$TAU_SHARED_PREFIX/store/staledep/$stale_id.claim"
before="$(calls)"
if TAU_DEP_CLAIM_TIMEOUT=1 TAU_DEP_CLAIM_POLL=1 \
		dep_ensure unused_stale producer staledep "$STALE_BLOCK" fake_producer \
		2>"$SCRATCH/stale.err"; then
	fail "a stale claim did not fail closed"
fi
[ -d "$TAU_SHARED_PREFIX/store/staledep/$stale_id.claim" ] \
	|| fail "a stale claim was removed"
[ "$(calls)" -eq "$before" ] || fail "a stale claim ran a producer"
grep -q "timed out" "$SCRATCH/stale.err" || fail "the stale claim error was not reported"

# 10a. a wait on a live claim names the owner and the claim
WAIT_BLOCK="$(printf 'dep=waitdep\nsource=abc')"
wait_id="$(bridge_id "$WAIT_BLOCK")"
wait_claim="$TAU_SHARED_PREFIX/store/waitdep/$wait_id.claim"
mkdir -p "$wait_claim"
printf 'otherhost 4242\n' > "$wait_claim/owner"
before="$(calls)"
if TAU_DEP_CLAIM_TIMEOUT=1 TAU_DEP_CLAIM_POLL=1 \
		dep_ensure unused_wait producer waitdep "$WAIT_BLOCK" fake_producer \
		2>"$SCRATCH/wait.err"; then
	fail "a wait on a live claim did not time out"
fi
[ "$(calls)" -eq "$before" ] || fail "a wait on a live claim ran a producer"
[ "$(grep -c "waiting for the build of" "$SCRATCH/wait.err")" -eq 1 ] \
	|| fail "the wait start was not reported once"
grep -q "waitdep: waiting for the build of otherhost 4242 (claim $wait_claim)" \
	"$SCRATCH/wait.err" || fail "the wait start line does not name the owner and the claim"
grep -q "timed out" "$SCRATCH/wait.err" || fail "the wait timeout was not reported"
rm -r "$wait_claim"

# 10b. a claim owned by a dead pid on this host is reclaimed: the owner file and
# the claim directory go away and the producer runs.
sleep 0 & dead_pid=$!
wait "$dead_pid" 2>/dev/null || true
kill -0 "$dead_pid" 2>/dev/null \
	&& fail "the dead-owner pid ${dead_pid} is still alive"
RECLAIM_BLOCK="$(printf 'dep=reclaimdep\nsource=abc')"
reclaim_id="$(bridge_id "$RECLAIM_BLOCK")"
mkdir -p "$TAU_SHARED_PREFIX/store/reclaimdep/$reclaim_id.claim"
printf '%s %s\n' "$(uname -n)" "$dead_pid" \
	> "$TAU_SHARED_PREFIX/store/reclaimdep/$reclaim_id.claim/owner"
before="$(calls)"
if ! TAU_DEP_CLAIM_TIMEOUT=5 TAU_DEP_CLAIM_POLL=1 \
		dep_ensure out_reclaim producer reclaimdep "$RECLAIM_BLOCK" fake_producer \
		2>"$SCRATCH/reclaim.err"; then
	fail "a claim owned by a dead pid was not reclaimed"
fi
[ "$(calls)" -eq $((before + 1)) ] \
	|| fail "the producer did not run after reclaiming a dead-owner claim"
[ -f "$out_reclaim/file.txt" ] || fail "the reclaimed package was not exposed"
if [ -e "$TAU_SHARED_PREFIX/store/reclaimdep/$reclaim_id.claim" ]; then
	fail "a reclaimed claim was left behind"
fi

# 10c. a claim left by a producer subshell that died while its parent shell
# lives is reclaimed too: dep_ensure records $BASHPID, so a live parent never
# keeps a dead producer's claim alive.
RECLAIM_SUB_BLOCK="$(printf 'dep=reclaimsub\nsource=abc')"
reclaim_sub_id="$(bridge_id "$RECLAIM_SUB_BLOCK")"
mkdir -p "$TAU_SHARED_PREFIX/store/reclaimsub/$reclaim_sub_id.claim"
( {
	if [ -n "${BASHPID:-}" ]; then
		printf '%s %s\n' "$(uname -n)" "$BASHPID"
	else
		sh -c 'printf "%s %s\n" "$1" "$PPID"' _ "$(uname -n)"
	fi
} > "$TAU_SHARED_PREFIX/store/reclaimsub/$reclaim_sub_id.claim/owner" )
before="$(calls)"
if ! TAU_DEP_CLAIM_TIMEOUT=5 TAU_DEP_CLAIM_POLL=1 \
		dep_ensure out_reclaim_sub producer reclaimsub "$RECLAIM_SUB_BLOCK" \
		fake_producer 2>"$SCRATCH/reclaim-sub.err"; then
	fail "a claim left by a dead producer subshell was not reclaimed"
fi
[ "$(calls)" -eq $((before + 1)) ] \
	|| fail "the producer did not run after a dead producer subshell"
[ -f "$out_reclaim_sub/file.txt" ] \
	|| fail "the subshell-reclaimed package was not exposed"
if [ -e "$TAU_SHARED_PREFIX/store/reclaimsub/$reclaim_sub_id.claim" ]; then
	fail "a subshell-reclaimed claim was left behind"
fi

# expect_stale_dropped <dep> <claim> <err file>: the claim is gone, the
# producer ran once, and one stderr line names the removed claim.
expect_stale_dropped() {
	local block id before
	block="$(printf 'dep=%s\nsource=abc' "$1")"
	id="$(bridge_id "$block")"
	before="$(calls)"
	if ! TAU_DEP_CLAIM_TIMEOUT=5 TAU_DEP_CLAIM_POLL=1 \
			dep_ensure out_stale producer "$1" "$block" fake_producer 2>"$3"; then
		fail "$1: a stale claim of another host was not dropped"
	fi
	[ "$(calls)" -eq $((before + 1)) ] || fail "$1: the producer did not run"
	[ -f "$out_stale/file.txt" ] || fail "$1: the package was not exposed"
	[ -e "$2" ] && fail "$1: the stale claim was left behind"
	ls -d "$2".stale.* >/dev/null 2>&1 && fail "$1: a renamed stale claim was left behind"
	[ "$(grep -c "removed the stale producer claim $2 of" "$3")" -eq 1 ] \
		|| fail "$1: the removal was not reported once"
}

# 10d. a claim of another host older than the limit is dropped
OLD_START=$(( $(date +%s) - 100000 ))
old_claim="$TAU_SHARED_PREFIX/store/olddep/$(bridge_id "$(printf 'dep=olddep\nsource=abc')").claim"
mkdir -p "$old_claim"
printf 'otherhost 4242\n%s\n' "$OLD_START" > "$old_claim/owner"
expect_stale_dropped olddep "$old_claim" "$SCRATCH/old.err"
grep -q "of otherhost 4242, age " "$SCRATCH/old.err" \
	|| fail "the removal line does not name the host and the pid"

# 10e. a claim of another host younger than the limit blocks
YOUNG_BLOCK="$(printf 'dep=youngdep\nsource=abc')"
young_claim="$TAU_SHARED_PREFIX/store/youngdep/$(bridge_id "$YOUNG_BLOCK").claim"
mkdir -p "$young_claim"
printf 'otherhost 4242\n%s\n' "$OLD_START" > "$young_claim/owner"
before="$(calls)"
if TAU_DEP_CLAIM_STALE=1000000 TAU_DEP_CLAIM_TIMEOUT=1 TAU_DEP_CLAIM_POLL=1 \
		dep_ensure unused_young producer youngdep "$YOUNG_BLOCK" fake_producer \
		2>"$SCRATCH/young.err"; then
	fail "a young claim of another host did not block"
fi
[ "$(calls)" -eq "$before" ] || fail "a young claim of another host ran a producer"
[ -f "$young_claim/owner" ] || fail "a young claim of another host was removed"
grep -q "timed out" "$SCRATCH/young.err" || fail "the young claim timeout was not reported"
grep -q "removed the stale" "$SCRATCH/young.err" && fail "a young claim was reported as removed"
rm -r "$young_claim"

# 10f. an owner file of two fields with an old file time is dropped
two_claim="$TAU_SHARED_PREFIX/store/twodep/$(bridge_id "$(printf 'dep=twodep\nsource=abc')").claim"
mkdir -p "$two_claim"
printf 'otherhost 4242\n' > "$two_claim/owner"
touch -t 200001010000 "$two_claim/owner"
expect_stale_dropped twodep "$two_claim" "$SCRATCH/two.err"

# 10g. a claim with no owner file and an old folder time is dropped
bare_claim="$TAU_SHARED_PREFIX/store/baredep/$(bridge_id "$(printf 'dep=baredep\nsource=abc')").claim"
mkdir -p "$bare_claim"
touch -t 200001010000 "$bare_claim"
expect_stale_dropped baredep "$bare_claim" "$SCRATCH/bare.err"
grep -q "of an unknown host (no owner file), age " "$SCRATCH/bare.err" \
	|| fail "the removal line of a bare claim does not say that the owner is unknown"

# 10h. a new claim keeps "<host> <pid>" on the first line, so an older reader
# stays right, and writes the start time on the second line.
PROBE_BLOCK="$(printf 'dep=probedep\nsource=abc')"
probe_id="$(bridge_id "$PROBE_BLOCK")"
probe_producer() {
	cp "$TAU_SHARED_PREFIX/store/probedep/$probe_id.claim/owner" "$SCRATCH/probe.owner"
	mkdir -p "$1"
	printf 'hello\n' > "$1/file.txt"
}
dep_ensure unused_probe producer probedep "$PROBE_BLOCK" probe_producer \
	|| fail "the owner probe failed"
{ read -r probe_host probe_pid probe_rest; read -r probe_start; } < "$SCRATCH/probe.owner" \
	|| fail "the owner file has no second line"
[ "$probe_host" = "$(uname -n)" ] || fail "the owner file names host $probe_host"
case "$probe_pid" in ''|*[!0-9]*) fail "the owner pid is not a number: $probe_pid" ;; esac
[ -z "$probe_rest" ] || fail "the first owner line has more than two fields"
case "$probe_start" in ''|*[!0-9]*) fail "the owner start time is not a number: $probe_start" ;; esac

# 10i. a take that finds a fresh claim without an owner file after its rename
# removes it and fails: its maker makes a new claim after its owner write fails.
fresh_claim="$SCRATCH/take/fresh.claim"
mkdir -p "$fresh_claim"
if _tau_dep_ensure_take_stale "$fresh_claim" "" 21600; then
	fail "the take of a fresh claim without an owner file succeeded"
fi
[ -e "$fresh_claim" ] && fail "the take gave back a fresh claim without an owner file"
ls -d "$fresh_claim".stale.* >/dev/null 2>&1 && fail "the take of a fresh claim left its take folder"

# 10i2. a take that finds another owner text after its rename gives the
# claim back
owned_claim="$SCRATCH/take/owned.claim"
mkdir -p "$owned_claim"
printf 'otherhost 4343\n%s\n' "$OLD_START" > "$owned_claim/owner"
if _tau_dep_ensure_take_stale "$owned_claim" "$(printf 'otherhost 4242\n%s' "$OLD_START")" 21600; then
	fail "the take of a claim with another owner text succeeded"
fi
[ "$(sed -n '1p' "$owned_claim/owner" 2>/dev/null)" = "otherhost 4343" ] \
	|| fail "the take did not give back a claim with another owner text"
ls -d "$owned_claim".stale.* >/dev/null 2>&1 && fail "the take of an owned claim left its take folder"

# 10j. an old take folder of the claim is removed, and a young one stays, also
# when the old claim inside it has an old start line.
TAKE_BLOCK="$(printf 'dep=takedep\nsource=abc')"
take_claim="$TAU_SHARED_PREFIX/store/takedep/$(bridge_id "$TAKE_BLOCK").claim"
mkdir -p "$take_claim.stale.oldAAA/claim" "$take_claim.stale.newBBB/claim"
printf 'otherhost 4242\n%s\n' "$OLD_START" > "$take_claim.stale.oldAAA/claim/owner"
printf 'otherhost 4242\n%s\n' "$OLD_START" > "$take_claim.stale.newBBB/claim/owner"
touch -t 200001010000 "$take_claim.stale.oldAAA"
dep_ensure unused_take producer takedep "$TAKE_BLOCK" fake_producer \
	2>"$SCRATCH/take.err" || fail "a run with take folders failed"
[ -e "$take_claim.stale.oldAAA" ] && fail "an old take folder was not removed"
[ -f "$take_claim.stale.newBBB/claim/owner" ] || fail "a young take folder was removed"
rm -r "$take_claim.stale.newBBB"

# 10k. when another run takes a new claim before its owner write, the run
# waits again and makes a new claim. The stub removes the first new claim.
STUB_BLOCK="$(printf 'dep=stubdep\nsource=abc')"
stub_claim="$TAU_SHARED_PREFIX/store/stubdep/$(bridge_id "$STUB_BLOCK").claim"
mkdir() {
	if [ "$#" -eq 1 ] && [ "$1" = "$stub_claim" ] && [ ! -e "$SCRATCH/stub.done" ]; then
		command mkdir "$1" || return
		: > "$SCRATCH/stub.done"
		command rmdir "$1"
		return 0
	fi
	command mkdir "$@"
}
before="$(calls)"
TAU_DEP_CLAIM_TIMEOUT=5 TAU_DEP_CLAIM_POLL=1 \
	dep_ensure out_stub producer stubdep "$STUB_BLOCK" fake_producer \
	2>"$SCRATCH/stub.err"
stub_rc=$?
unset -f mkdir
[ "$stub_rc" -eq 0 ] || fail "a run whose new claim was taken before its owner write failed"
[ -e "$SCRATCH/stub.done" ] || fail "the stub did not take the new claim"
[ "$(calls)" -eq $((before + 1)) ] || fail "the producer did not run after the new claim was taken"
grep -q "another run took the new claim $stub_claim before its owner write" "$SCRATCH/stub.err" \
	|| fail "the take of the new claim was not reported"

# 10l. a third run makes a claim at the path between the test and the move of
# the give back. The stub makes it. The claim keeps no nested claim inside it.
third_claim="$SCRATCH/take/third.claim"
mkdir -p "$third_claim"
printf 'otherhost 4343\n%s\n' "$OLD_START" > "$third_claim/owner"
mv() {
	if [ "$#" -eq 2 ] && [ "$2" = "$third_claim" ] && [ ! -e "$SCRATCH/third.done" ]; then
		: > "$SCRATCH/third.done"
		command mkdir "$2"
		printf 'thirdhost 4444\n%s\n' "$OLD_START" > "$2/owner"
	fi
	command mv "$@"
}
_tau_dep_ensure_take_stale "$third_claim" "$(printf 'otherhost 4242\n%s' "$OLD_START")" 21600
third_rc=$?
unset -f mv
[ "$third_rc" -ne 0 ] || fail "the take with a third claim at the path succeeded"
[ -e "$SCRATCH/third.done" ] || fail "the stub did not make the third claim"
[ "$(sed -n '1p' "$third_claim/owner" 2>/dev/null)" = "thirdhost 4444" ] \
	|| fail "the third claim lost its own owner file"
[ -e "$third_claim/claim" ] && fail "the third claim holds the moved claim"
ls -d "$third_claim".stale.* >/dev/null 2>&1 && fail "the take with a third claim left its take folder"

# 10m. the claim folder holds the owner file of another run before the owner
# write. The stub writes that owner file right after the mkdir.
OTHER_BLOCK="$(printf 'dep=otherdep\nsource=abc')"
other_claim="$TAU_SHARED_PREFIX/store/otherdep/$(bridge_id "$OTHER_BLOCK").claim"
mkdir() {
	if [ "$#" -eq 1 ] && [ "$1" = "$other_claim" ] && [ ! -e "$SCRATCH/other.done" ]; then
		command mkdir "$1" || return
		: > "$SCRATCH/other.done"
		printf 'otherhost 4646\n%s\n' "$(date +%s)" > "$1/owner"
		return 0
	fi
	command mkdir "$@"
}
before="$(calls)"
TAU_DEP_CLAIM_TIMEOUT=1 TAU_DEP_CLAIM_POLL=1 \
	dep_ensure unused_other producer otherdep "$OTHER_BLOCK" fake_producer \
	2>"$SCRATCH/other.err"
other_rc=$?
unset -f mkdir
[ -e "$SCRATCH/other.done" ] || fail "the stub did not make the claim of another run"
[ "$other_rc" -ne 0 ] || fail "a run waited on no claim of another run"
[ "$(sed -n '1p' "$other_claim/owner" 2>/dev/null)" = "otherhost 4646" ] \
	|| fail "the run removed or replaced the owner file of another run"
[ "$(calls)" -eq "$before" ] || fail "the run built while another run held the claim"
grep -q "another run took the new claim $other_claim before its owner write" "$SCRATCH/other.err" \
	|| fail "the claim of another run was not reported"
grep -q "cannot write the claim owner file" "$SCRATCH/other.err" \
	&& fail "the claim of another run was reported as an owner write error"
grep -q "timed out" "$SCRATCH/other.err" || fail "the wait on the claim of another run did not time out"
rm -r "$other_claim"

# 10n. the cleanup leaves a claim at its path with the owner text of another
# run, and it removes a claim with its own owner text.
own_claim="$SCRATCH/take/own.claim"
mkdir -p "$own_claim"
printf 'otherhost 4343\n%s\n' "$OLD_START" > "$own_claim/owner"
_tau_dep_ensure_claim="$own_claim"
_tau_dep_ensure_own_text="$(printf 'otherhost 4242\n%s' "$OLD_START")"
_tau_dep_ensure_cleanup
[ "$(sed -n '1p' "$own_claim/owner" 2>/dev/null)" = "otherhost 4343" ] \
	|| fail "the cleanup removed the claim of another run"
_tau_dep_ensure_claim="$own_claim"
_tau_dep_ensure_own_text="$(printf 'otherhost 4343\n%s' "$OLD_START")"
_tau_dep_ensure_cleanup
[ -e "$own_claim" ] && fail "the cleanup did not remove its own claim"

# 10o. a claim folder with no hard links fails at once and leaves no claim
NOLINK_BLOCK="$(printf 'dep=nolinkdep\nsource=abc')"
nolink_claim="$TAU_SHARED_PREFIX/store/nolinkdep/$(bridge_id "$NOLINK_BLOCK").claim"
ln() {
	if [ "$#" -eq 2 ] && [ "$2" = "$nolink_claim/owner" ]; then
		echo "ln: stub link error" >&2
		return 1
	fi
	command ln "$@"
}
before="$(calls)"
TAU_DEP_CLAIM_TIMEOUT=5 TAU_DEP_CLAIM_POLL=1 \
	dep_ensure unused_nolink producer nolinkdep "$NOLINK_BLOCK" fake_producer \
	2>"$SCRATCH/nolink.err"
nolink_rc=$?
unset -f ln
[ "$nolink_rc" -ne 0 ] || fail "a run in a claim folder with no hard links did not fail"
[ "$(calls)" -eq "$before" ] || fail "a run in a claim folder with no hard links built"
grep -q "the claim folder $nolink_claim does not support hard links, or the link failed: ln: stub link error" \
	"$SCRATCH/nolink.err" || fail "a claim folder with no hard links was not reported with the ln text"
grep -q "timed out" "$SCRATCH/nolink.err" && fail "a run in a claim folder with no hard links waited"
[ -e "$nolink_claim" ] && fail "a run in a claim folder with no hard links left its claim"

# 10q. a second writer into one claim folder does not replace the owner file of
# the first, and it waits again. The stub writes the first owner file.
TWO_BLOCK="$(printf 'dep=twowriterdep\nsource=abc')"
two_writer_claim="$TAU_SHARED_PREFIX/store/twowriterdep/$(bridge_id "$TWO_BLOCK").claim"
first_owner() {
	if [ "$#" -eq 2 ] && [ "$2" = "$two_writer_claim/owner" ] \
			&& [ ! -e "$SCRATCH/two-writer.done" ]; then
		: > "$SCRATCH/two-writer.done"
		printf 'otherhost 4545\n%s\n' "$(date +%s)" > "$2"
	fi
}
ln() { first_owner "$@"; command ln "$@"; }
mv() { first_owner "$@"; command mv "$@"; }
before="$(calls)"
TAU_DEP_CLAIM_TIMEOUT=1 TAU_DEP_CLAIM_POLL=1 \
	dep_ensure unused_two_writer producer twowriterdep "$TWO_BLOCK" fake_producer \
	2>"$SCRATCH/two-writer.err"
two_writer_rc=$?
unset -f ln mv
[ -e "$SCRATCH/two-writer.done" ] || fail "the stub did not write the first owner file"
[ "$(sed -n '1p' "$two_writer_claim/owner" 2>/dev/null)" = "otherhost 4545" ] \
	|| fail "the second writer replaced the owner file of the first"
[ "$two_writer_rc" -ne 0 ] || fail "the second writer did not wait on the first"
[ "$(calls)" -eq "$before" ] || fail "the second writer built"
grep -q "another run took the new claim $two_writer_claim before its owner write" \
	"$SCRATCH/two-writer.err" || fail "the second writer did not report the first"
ls "$two_writer_claim"/owner.tmp.* >/dev/null 2>&1 \
	&& fail "the second writer left its temporary owner file"
rm -r "$two_writer_claim"

# 10r. a run that stops right after its link removes its claim. The stub stops
# the run at the removal of the temporary owner file after the link.
STOP_BLOCK="$(printf 'dep=stopdep\nsource=abc')"
stop_claim="$TAU_SHARED_PREFIX/store/stopdep/$(bridge_id "$STOP_BLOCK").claim"
rm() {
	case "${2:-}" in
		"$stop_claim"/owner.tmp.*)
			if [ -e "$stop_claim/owner" ] && [ ! -e "$SCRATCH/stop.done" ]; then
				: > "$SCRATCH/stop.done"
				command rm "$@"
				exit 130
			fi
			;;
	esac
	command rm "$@"
}
before="$(calls)"
TAU_DEP_CLAIM_TIMEOUT=5 TAU_DEP_CLAIM_POLL=1 \
	dep_ensure unused_stop producer stopdep "$STOP_BLOCK" fake_producer \
	2>"$SCRATCH/stop.err"
stop_rc=$?
unset -f rm
[ -e "$SCRATCH/stop.done" ] || fail "the stub did not stop the run after its link"
[ "$stop_rc" -ne 0 ] || fail "a run that stopped after its link did not fail"
[ "$(calls)" -eq "$before" ] || fail "a run that stopped after its link built"
[ -e "$stop_claim" ] && fail "a run that stopped after its link left its claim"

# 10s. a take moves the claim folder between the owner write and the link, and a
# third run makes a bare claim at the path. The run keeps that claim and waits.
MOVE_BLOCK="$(printf 'dep=movedep\nsource=abc')"
move_claim="$TAU_SHARED_PREFIX/store/movedep/$(bridge_id "$MOVE_BLOCK").claim"
ln() {
	if [ "$#" -eq 2 ] && [ "$2" = "$move_claim/owner" ] && [ ! -e "$SCRATCH/move.done" ]; then
		: > "$SCRATCH/move.done"
		command mv "$move_claim" "$SCRATCH/move.taken"
		command mkdir "$move_claim"
	fi
	command ln "$@"
}
before="$(calls)"
TAU_DEP_CLAIM_TIMEOUT=1 TAU_DEP_CLAIM_POLL=1 \
	dep_ensure unused_move producer movedep "$MOVE_BLOCK" fake_producer \
	2>"$SCRATCH/move.err"
move_rc=$?
unset -f ln
[ -e "$SCRATCH/move.done" ] || fail "the stub did not move the claim folder"
[ "$move_rc" -ne 0 ] || fail "a run whose claim folder was moved did not wait"
[ "$(calls)" -eq "$before" ] || fail "a run whose claim folder was moved built"
[ -d "$move_claim" ] || fail "a run whose claim folder was moved removed the claim of the third run"
[ -z "$(ls -A "$move_claim")" ] || fail "a run whose claim folder was moved wrote into the claim of the third run"
grep -q "hard links" "$SCRATCH/move.err" && fail "a moved claim folder was reported as a link error"
grep -q "another run took the new claim $move_claim before its owner write" "$SCRATCH/move.err" \
	|| fail "a run whose claim folder was moved did not report the take"
rm -r "$move_claim" "$SCRATCH/move.taken"

# 10p. a claim with only a temporary owner file is a claim with no owner file:
# a young one blocks, and an old one is dropped.
TMPOWNER_BLOCK="$(printf 'dep=tmpownerdep\nsource=abc')"
tmpowner_claim="$TAU_SHARED_PREFIX/store/tmpownerdep/$(bridge_id "$TMPOWNER_BLOCK").claim"
mkdir -p "$tmpowner_claim"
printf 'otherhost 4242\n%s\n' "$OLD_START" > "$tmpowner_claim/owner.tmp.otherhost.4242.1"
before="$(calls)"
if TAU_DEP_CLAIM_TIMEOUT=1 TAU_DEP_CLAIM_POLL=1 \
		dep_ensure unused_tmpowner producer tmpownerdep "$TMPOWNER_BLOCK" fake_producer \
		2>"$SCRATCH/tmpowner.err"; then
	fail "a young claim with only a temporary owner file did not block"
fi
[ "$(calls)" -eq "$before" ] || fail "a young claim with only a temporary owner file ran a producer"
grep -q "waiting for the build of an unknown host (no owner file yet)" "$SCRATCH/tmpowner.err" \
	|| fail "a temporary owner file was read as the owner"
[ -e "$tmpowner_claim/owner" ] && fail "a waiter wrote an owner file into the claim of another run"
[ -f "$tmpowner_claim/owner.tmp.otherhost.4242.1" ] \
	|| fail "a waiter removed the temporary owner file of a young claim"
touch -t 200001010000 "$tmpowner_claim"
expect_stale_dropped tmpownerdep "$tmpowner_claim" "$SCRATCH/tmpowner-old.err"
grep -q "of an unknown host (no owner file), age " "$SCRATCH/tmpowner-old.err" \
	|| fail "the removal line of a claim with a temporary owner file names an owner"

# 11. concurrent cold start: two processes, exactly one producer
before="$(calls)"
( dep_ensure _c1 producer concurrent "$CONC_BLOCK" fake_producer
  printf '%s\n' "$_c1" > "$SCRATCH/c1" ) &
p1=$!
( dep_ensure _c2 producer concurrent "$CONC_BLOCK" fake_producer
  printf '%s\n' "$_c2" > "$SCRATCH/c2" ) &
p2=$!
wait "$p1" || fail "the first concurrent call failed"
wait "$p2" || fail "the second concurrent call failed"
[ "$(calls)" -eq $((before + 1)) ] \
	|| fail "a concurrent cold start ran the producer $(( $(calls) - before )) times"
[ -s "$SCRATCH/c1" ] && [ -s "$SCRATCH/c2" ] || fail "a concurrent call produced no prefix"
[ "$(cat "$SCRATCH/c1")" = "$(cat "$SCRATCH/c2")" ] \
	|| fail "concurrent calls returned different prefixes: $(cat "$SCRATCH/c1"), $(cat "$SCRATCH/c2")"

# 12. corruption fails without a rebuild and keeps the CMake diagnostics
printf 'corrupted\n' > "$out/file.txt"
before="$(calls)"
if dep_ensure unused_corrupt producer demo "$BLOCK" fake_producer \
		2>"$SCRATCH/err.txt"; then
	fail "a corrupt entry succeeded"
fi
[ "$(calls)" -eq "$before" ] || fail "a corrupt entry triggered a rebuild (calls=$(calls))"
grep -q "output record mismatch" "$SCRATCH/err.txt" \
	|| fail "the integrity diagnostic was suppressed"

# 13. a producer that bakes an absolute home path fails closed and publishes
# nothing, so a consumer can never resolve a package with one.
path_id="$(bridge_id "$PATH_BLOCK")"
before="$(calls)"
if dep_ensure unused_path producer pathdep "$PATH_BLOCK" fake_producer_path \
		2>"$SCRATCH/path.err"; then
	fail "a producer that baked a home path succeeded"
fi
[ "$(calls)" -eq $((before + 1)) ] || fail "the path producer was not called"
if ls -d "$TAU_SHARED_PREFIX/store/pathdep/"*.staging* >/dev/null 2>&1; then
	fail "a gate failure left a staging entry"
fi
lookup="$(cmake -P "$PARSER_ROOT/cmake/tau-store.cmake" lookup \
	"$TAU_SHARED_PREFIX" pathdep "$path_id" 2>"${SCRATCH}/lookup.err")" \
	|| { cat "${SCRATCH}/lookup.err" >&2; fail "lookup after a gate failure errored"; }
[ "$lookup" = "miss" ] || fail "a gate failure left a final entry"
grep -q "absolute build, staging, store, or home path" "$SCRATCH/path.err" \
	|| fail "the gate failure was not reported"

# 14. a producer that bakes a foreign home path also fails closed
foreign_id="$(bridge_id "$FOREIGN_BLOCK")"
before="$(calls)"
if dep_ensure unused_foreign producer foreigndep "$FOREIGN_BLOCK" \
		fake_producer_foreign_path 2>"$SCRATCH/foreign.err"; then
	fail "a producer that baked a foreign home path succeeded"
fi
[ "$(calls)" -eq $((before + 1)) ] || fail "the foreign path producer was not called"
lookup="$(cmake -P "$PARSER_ROOT/cmake/tau-store.cmake" lookup \
	"$TAU_SHARED_PREFIX" foreigndep "$foreign_id" 2>"${SCRATCH}/lookup.err")" \
	|| { cat "${SCRATCH}/lookup.err" >&2; fail "lookup after a foreign gate failure errored"; }
[ "$lookup" = "miss" ] || fail "a foreign gate failure left a final entry"
grep -q "absolute build, staging, store, or home path" "$SCRATCH/foreign.err" \
	|| fail "the foreign gate failure was not reported"

# 15. the first target field names the entry, on the first or a later line
for _tag_block in "$(printf 'target=wasm32\ndep=demo')" \
		"$(printf 'dep=demo\ntarget=wasm32\ntarget=other')"; do
	if dep_ensure unused_tag consumer tagdep "$_tag_block" fake_producer \
			2>"$SCRATCH/tag.err"; then
		fail "a consumer miss with a target field succeeded"
	fi
	grep -qx "tagdep \[wasm32\]: resolving" "$SCRATCH/tag.err" \
		|| fail "the target field did not name the entry"
done

# 16. a field that is not key=value fails before any lookup or producer
before="$(calls)"
if dep_ensure unused_bad producer baddep "$(printf 'dep=demo\nno field')" \
		fake_producer 2>"$SCRATCH/badfield.err"; then
	fail "a block with a bad field succeeded"
fi
grep -q "cannot compute an input id for baddep" "$SCRATCH/badfield.err" \
	|| fail "a bad field was not reported as an id failure"
grep -q "is not key=value" "$SCRATCH/badfield.err" \
	|| fail "a bad field lost the CMake diagnostic"
[ "$(calls)" -eq "$before" ] || fail "a bad field ran a producer"
[ ! -e "$TAU_SHARED_PREFIX/store/baddep" ] \
	|| fail "a bad field created a store directory"

# 17. the block file needs no noclobber in the producer and leaves no file
fake_producer_overwrite() {
	printf 'x\n' >> "$COUNTER"
	mkdir -p "$1"
	printf 'old\n' > "$1/file.txt"
	printf 'new\n' > "$1/file.txt"
}
CLOBBER_BLOCK="$(printf 'dep=clobberdep\nsource=abc')"
dep_ensure clobber_out producer clobberdep "$CLOBBER_BLOCK" \
	fake_producer_overwrite 2>"$SCRATCH/clobber.err" \
	|| { cat "$SCRATCH/clobber.err" >&2; fail "a producer that overwrites a file failed"; }
[ "$(cat "$clobber_out/file.txt")" = "new" ] \
	|| fail "the producer could not overwrite its own file"
dep_ensure clobber_hit producer clobberdep "$CLOBBER_BLOCK" \
	fake_producer_overwrite 2>/dev/null || fail "a hit after the overwrite failed"
if ls "$TMPDIR/"tau-dep-block.* >/dev/null 2>&1; then
	fail "a build or a hit left a block temp file"
fi
before="$(calls)"
if TMPDIR="$SCRATCH/no-such-dir" dep_ensure unused_tmp producer clobberdep \
		"$CLOBBER_BLOCK" fake_producer 2>"$SCRATCH/notmp.err"; then
	fail "a missing TMPDIR was accepted"
fi
grep -q "cannot create a temporary field block" "$SCRATCH/notmp.err" \
	|| fail "a missing TMPDIR was not reported"
[ "$(calls)" -eq "$before" ] || fail "a missing TMPDIR ran a producer"

# 18. two builds of one id get the same staging path, so the compiler cache can
# hit, and a file that a killed build left there does not reach the package.
fake_producer_path() {
	printf '%s\n' "$1" >> "$SCRATCH/staging-paths"
	fake_producer "$1"
}
FIXED_BLOCK="$(printf 'dep=fixeddep\nsource=abc')"
fixed_id="$(bridge_id "$FIXED_BLOCK")"
fixed_dir="$TAU_SHARED_PREFIX/store/fixeddep"
dep_ensure fixed_out producer fixeddep "$FIXED_BLOCK" fake_producer_path \
	2>"$SCRATCH/fixed.err" || { cat "$SCRATCH/fixed.err" >&2; fail "18: the first build failed"; }
rm -rf "${fixed_out%/prefix}"
mkdir -p "$fixed_dir/${fixed_id}.staging-claimed/prefix"
printf 'stale\n' > "$fixed_dir/${fixed_id}.staging-claimed/prefix/stale.txt"
before="$(calls)"
dep_ensure fixed_again producer fixeddep "$FIXED_BLOCK" fake_producer_path \
	2>"$SCRATCH/fixed.err" || { cat "$SCRATCH/fixed.err" >&2; fail "18: the second build failed"; }
[ "$(calls)" -eq $((before + 1)) ] || fail "18: the second build did not call the producer"
[ "$(wc -l < "$SCRATCH/staging-paths" | tr -d ' ')" -eq 2 ] \
	|| fail "18: the producer did not record two staging paths"
[ "$(sed -n 1p "$SCRATCH/staging-paths")" = "$(sed -n 2p "$SCRATCH/staging-paths")" ] \
	|| fail "18: two builds of one id got two staging paths"
[ ! -e "$fixed_again/stale.txt" ] || fail "18: a file of a killed build reached the package"
[ ! -e "$fixed_dir/${fixed_id}.staging-claimed" ] || fail "18: the publish left the staging entry"
if cmake -P "$PARSER_ROOT/cmake/tau-store.cmake" staging "$TAU_SHARED_PREFIX" fixeddep \
		"$fixed_id" other > /dev/null 2>"$SCRATCH/fixed-usage.err"; then
	fail "18: the store writer took an unknown staging form"
fi
grep -q "usage: cmake -P tau-store.cmake staging <prefix> <dep> <id> \[claimed\]" \
	"$SCRATCH/fixed-usage.err" || fail "18: an unknown staging form gave no usage text"

# 18b. a run whose claim another run took leaves the staging folder of the new
# owner in place. The stub does the take and the start of the new build.
TAKEN_BLOCK="$(printf 'dep=takendep\nsource=abc')"
taken_id="$(bridge_id "$TAKEN_BLOCK")"
taken_dir="$TAU_SHARED_PREFIX/store/takendep"
taken_producer() {
	printf 'x\n' >> "$COUNTER"
	rm -rf "$taken_dir/${taken_id}.claim"
	mkdir "$taken_dir/${taken_id}.claim"
	printf 'otherhost 4545\n%s\n' "$(date +%s)" > "$taken_dir/${taken_id}.claim/owner"
	printf 'new\n' > "$1/new-owner.txt"
	return 7
}
if dep_ensure taken_out producer takendep "$TAKEN_BLOCK" taken_producer \
		2>"$SCRATCH/taken.err"; then
	fail "18b: a failed build was accepted"
fi
[ -f "$taken_dir/${taken_id}.staging-claimed/prefix/new-owner.txt" ] \
	|| fail "18b: the cleanup removed the staging folder of the new claim owner"
[ "$(sed -n '1p' "$taken_dir/${taken_id}.claim/owner" 2>/dev/null)" = "otherhost 4545" ] \
	|| fail "18b: the cleanup removed the claim of the new owner"
rm -r "$taken_dir/${taken_id}.claim" "$taken_dir/${taken_id}.staging-claimed"

# 18c. a run whose claim another run takes during a good build publishes
# nothing, and it leaves the staging folder to the new owner.
taken_ok_producer() {
	printf 'x\n' >> "$COUNTER"
	rm -rf "$taken_dir/${taken_id}.claim"
	mkdir "$taken_dir/${taken_id}.claim"
	printf 'otherhost 4545\n%s\n' "$(date +%s)" > "$taken_dir/${taken_id}.claim/owner"
	printf 'new\n' > "$1/new-owner.txt"
}
if dep_ensure taken_ok_out producer takendep "$TAKEN_BLOCK" taken_ok_producer \
		2>"$SCRATCH/taken-ok.err"; then
	fail "18c: a run with a taken claim published its build"
fi
grep -q "another run took the producer claim" "$SCRATCH/taken-ok.err" \
	|| { cat "$SCRATCH/taken-ok.err" >&2; fail "18c: the taken claim was not reported"; }
[ ! -e "$taken_dir/$taken_id" ] || fail "18c: a run with a taken claim published the entry"
[ -f "$taken_dir/${taken_id}.staging-claimed/prefix/new-owner.txt" ] \
	|| fail "18c: the run removed the staging folder of the new claim owner"
[ "$(sed -n '1p' "$taken_dir/${taken_id}.claim/owner" 2>/dev/null)" = "otherhost 4545" ] \
	|| fail "18c: the run removed the claim of the new owner"
rm -r "$taken_dir/${taken_id}.claim" "$taken_dir/${taken_id}.staging-claimed"

# 18d. a take after the claim check of the run and before the publish rename
# publishes nothing. The stub takes the claim right before the publish.
cmake() {
	if [ "${3:-}" = publish ] && [ "${5:-}" = takendep ] \
			&& [ ! -e "$SCRATCH/publish-take.done" ]; then
		: > "$SCRATCH/publish-take.done"
		rm -rf "$taken_dir/${taken_id}.claim"
		mkdir "$taken_dir/${taken_id}.claim"
		printf 'otherhost 4646\n%s\n' "$(date +%s)" > "$taken_dir/${taken_id}.claim/owner"
	fi
	command cmake "$@"
}
dep_ensure taken_late_out producer takendep "$TAKEN_BLOCK" fake_producer \
	2>"$SCRATCH/taken-late.err"
taken_late_rc=$?
unset -f cmake
[ -e "$SCRATCH/publish-take.done" ] || fail "18d: the stub did not take the claim"
[ "$taken_late_rc" -ne 0 ] || fail "18d: a run with a claim taken before the publish rename published its build"
[ ! -e "$taken_dir/$taken_id" ] || fail "18d: a run with a claim taken before the publish rename published the entry"
grep -q "another run took the claim" "$SCRATCH/taken-late.err" \
	|| { cat "$SCRATCH/taken-late.err" >&2; fail "18d: the late take was not reported"; }
[ -d "$taken_dir/${taken_id}.staging-claimed" ] \
	|| fail "18d: the run removed the staging folder of the new claim owner"
[ "$(sed -n '1p' "$taken_dir/${taken_id}.claim/owner" 2>/dev/null)" = "otherhost 4646" ] \
	|| fail "18d: the run removed the claim of the new owner"
rm -r "$taken_dir/${taken_id}.claim" "$taken_dir/${taken_id}.staging-claimed"

# A child resolved only by a producer still needs a use marker on a hit.
nested_child_block="$(printf 'dep=nested-child\nsource=child')"
nested_child_id="$(bridge_id "$nested_child_block")"
nested_child_entry="$TAU_SHARED_PREFIX/store/nested-child/$nested_child_id"
nested_producer() {
	local child_prefix=""
	dep_ensure child_prefix producer nested-child "$nested_child_block" \
		fake_producer || return 1
	printf 'parent\n' > "$1/file.txt"
}
nested_start="$(date -u +%s)"
for nested_phase in cold warm; do
	before="$(calls)"
	nested_parent_block="$(printf '%s\n' 'dep=nested-parent' \
		"source=$nested_phase" "ftxui_package_id=$nested_child_id")"
	nested_out=""
	dep_ensure nested_out producer nested-parent "$nested_parent_block" \
		nested_producer || fail "nested producer failed"
	if [ "$nested_phase" = cold ]; then
		[ "$(calls)" -eq $((before + 1)) ] \
			|| fail "nested cold start did not build its child once"
	else
		[ "$(calls)" -eq "$before" ] \
			|| fail "nested warm hit rebuilt its child"
	fi
	nested_end="$(date -u +%s)"
	for marked_entry in "$nested_child_entry" "${nested_out%/prefix}"; do
		marker_file="$marked_entry/.last-used"
		[ -f "$marker_file" ] || fail "nested resolution has no use marker"
		IFS= read -r marker < "$marker_file" \
			|| fail "nested use marker has no trailing newline"
		case "$marker" in
			''|*[!0-9]*) fail "nested use marker is not epoch seconds" ;;
		esac
		[ "$(wc -l < "$marker_file" | tr -d ' ')" -eq 1 ] \
			|| fail "nested use marker is not one line"
		[ "$marker" -ge "$nested_start" ] && [ "$marker" -le "$nested_end" ] \
			|| fail "nested use marker did not record the current use"
	done
	printf '1\n' > "$nested_child_entry/.last-used"
done

# A failed marker write must not report a successful child resolution.
rm -f "$nested_child_entry/.last-used"
mkdir "$nested_child_entry/.last-used"
nested_parent_block="$(printf 'dep=nested-parent\nsource=blocked')"
if dep_ensure unused_marker producer nested-parent "$nested_parent_block" \
		nested_producer 2>"$SCRATCH/marker.err"; then
	fail "a failed nested use marker write was accepted"
fi
grep -q "cannot record package use" "$SCRATCH/marker.err" \
	|| fail "a failed use marker write was not reported"

# The doctest and Boost producers fetch from a file URL. A fake sha256sum
# prints a line with no digest for each download, and the real digest else.
fetch_target="$(dep_host_target)"
fetch_src="$SCRATCH/fetch-src"
fetch_bin="$SCRATCH/fetch-bin"
mkdir -p "$fetch_src/doctest" "$fetch_bin"
printf 'doctest header\n' > "$fetch_src/doctest/doctest.h"
printf 'doctest license\n' > "$fetch_src/LICENSE.txt"
printf 'no archive\n' > "$fetch_src/boost.tar.gz"
fetch_url="file:///${fetch_src#/}"
fetch_zero="0000000000000000000000000000000000000000000000000000000000000000"
doctest_sha="$(dep_sha256 "$fetch_src/doctest/doctest.h")" || fail "cannot hash the doctest fixture"
license_sha="$(dep_sha256 "$fetch_src/LICENSE.txt")" || fail "cannot hash the license fixture"
mkdir -p "$SCRATCH/no-tools"
if (PATH="$SCRATCH/no-tools"; dep_sha256 "$fetch_src/LICENSE.txt") \
		> "$SCRATCH/no-hash.out" 2> "$SCRATCH/no-hash.err"; then
	fail "dep_sha256 passed with no hash tool"
fi
grep -qF "dep_sha256: neither sha256sum nor shasum is available" "$SCRATCH/no-hash.err" \
	|| { cat "$SCRATCH/no-hash.err" >&2; fail "dep_sha256 does not name the missing hash tools"; }
[ ! -s "$SCRATCH/no-hash.out" ] || fail "dep_sha256 printed a digest with no hash tool"
real_sha256sum="$(command -v sha256sum 2>/dev/null)"
{
	printf '#!/bin/bash\n'
	printf 'case "$1" in *doctest.h|*.tar.gz) echo "no-digest  $1"; exit 0 ;; esac\n'
	if [ -n "$real_sha256sum" ]; then
		printf 'exec "%s" "$@"\n' "$real_sha256sum"
	else
		printf 'exec shasum -a 256 "$@"\n'
	fi
} > "$fetch_bin/sha256sum"
chmod +x "$fetch_bin/sha256sum"
# Bash splits PATH at ':', so the C:/ form of SCRATCH cannot stand there.
fetch_bin_path="$fetch_bin"
if command -v cygpath > /dev/null 2>&1; then
	fetch_bin_path="$(cygpath -u "$fetch_bin")"
fi
doctest_script="$(dep_producer_script "$PARSER_ROOT" doctest "$fetch_target")" \
	|| fail "no doctest producer for ${fetch_target}"
boost_script="$(dep_producer_script "$PARSER_ROOT" boost-headers "$fetch_target")" \
	|| fail "no boost-headers producer for ${fetch_target}"
doctest_args=(-DTAU_DEP_MODE=producer "-DDOCTEST_URL=${fetch_url}"
	"-DDOCTEST_SHA256=${doctest_sha}" "-DDOCTEST_LICENSE_SHA256=${license_sha}")
boost_args=(-DTAU_DEP_MODE=producer "-DBOOST_URL=${fetch_url}/boost.tar.gz"
	"-DBOOST_SHA256=${fetch_zero}")

# fetch_case <name> <expected stderr text> <script> [args...]: the producer
# must exit 1 with the text and with no other cause on stderr.
fetch_case() {
	local name="$1" want="$2" rc=0
	shift 2
	"$BASH" "$@" > "$SCRATCH/fetch.out" 2> "$SCRATCH/fetch.err" || rc=$?
	[ "$rc" -eq 1 ] || { cat "$SCRATCH/fetch.err" >&2; fail "${name}: exit ${rc}, expected 1"; }
	grep -qF "$want" "$SCRATCH/fetch.err" \
		|| { cat "$SCRATCH/fetch.err" >&2; fail "${name}: no '${want}'"; }
}

PATH="$fetch_bin_path:$PATH" fetch_case "doctest bad hash line" \
	"dep-doctest: cannot compute the SHA-256 of doctest/doctest.h" \
	"$doctest_script" "${doctest_args[@]}"
! grep -q "checksum mismatch" "$SCRATCH/fetch.err" \
	|| fail "doctest bad hash line: compared a line with no digest"
PATH="$fetch_bin_path:$PATH" fetch_case "boost bad hash line" \
	"dep-boost-headers: cannot compute the SHA-256 of boost_" \
	"$boost_script" "${boost_args[@]}"
! grep -q "checksum mismatch" "$SCRATCH/fetch.err" \
	|| fail "boost bad hash line: compared a line with no digest"
fetch_case "doctest wrong digest" \
	"dep-doctest: doctest/doctest.h of doctest 2.4.11: checksum mismatch" \
	"$doctest_script" "${doctest_args[@]}" "-DDOCTEST_SHA256=${fetch_zero}"
fetch_case "boost wrong digest" \
	"dep-boost-headers: Boost 1.86.0 checksum mismatch" \
	"$boost_script" "${boost_args[@]}"
"$BASH" "$doctest_script" "${doctest_args[@]}" > "$SCRATCH/fetch.out" 2> "$SCRATCH/fetch.err" \
	|| { cat "$SCRATCH/fetch.err" >&2; fail "doctest fetch with the right digests failed"; }
doctest_prefix="$(sed -n 's/^dep-doctest: package prefix: //p' "$SCRATCH/fetch.out")"
cmp -s "$fetch_src/doctest/doctest.h" "$doctest_prefix/include/doctest/doctest.h" \
	|| fail "doctest fetch did not publish the checked header"

echo "tau-dep-ensure self-check passed" >&2
exit 0
