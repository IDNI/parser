#!/bin/bash
# Hermetic self-check for scripts/store-transport.sh.
#
# Builds a tiny store in a random scratch namespace, exports it, imports it into
# a fresh namespace, and verifies it. Then it forces each failure: a lost
# executable bit, a truncated archive, a content corruption, and a missing
# expected entry. Exits zero and prints nothing on success.
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PARSER_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
# shellcheck source=/dev/null
source "${PARSER_ROOT}/scripts/dep-build"
TRANSPORT="${PARSER_ROOT}/scripts/store-transport.sh"
MANIFEST="${PARSER_ROOT}/cmake/tau-manifest.cmake"
STORE_MODULE="${PARSER_ROOT}/cmake/tau-store.cmake"
CMAKE="${CMAKE:-cmake}"

for f in "$TRANSPORT" "$MANIFEST" "$STORE_MODULE"; do
	[ -f "$f" ] || { echo "store-transport self-check: missing $f" >&2; exit 1; }
done

TMP_ROOT="${TMPDIR:-/tmp}"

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

ROOT="$(mktemp -d "${TMP_ROOT}/tau-transport-self.XXXXXX")" || exit 1
ROOT="$(to_cmake_path "$ROOT")"
fail() { echo "store-transport self-check: $*" >&2; rm -rf "$ROOT"; exit 1; }

block_file="${ROOT}/block"
printf 'dep=demo\nsource=abc\n' > "$block_file"
id="$("$CMAKE" -P "$MANIFEST" input-id-file "$block_file")" || fail "cannot compute id"
[ -n "$id" ] || fail "empty id"

make_store() {
	local shared="$1"
	local entry="${shared}/store/demo/${id}"
	mkdir -p "${entry}/prefix/bin" "${entry}/prefix/lib"
	printf '#!/bin/sh\necho ok\n' > "${entry}/prefix/bin/tool"
	chmod 755 "${entry}/prefix/bin/tool"
	printf 'data\n' > "${entry}/prefix/lib/data"
	chmod 644 "${entry}/prefix/lib/data"
	"$CMAKE" -P "$MANIFEST" manifest "${entry}/manifest.json" "$id" \
		"$block_file" "${entry}/prefix" || fail "cannot write manifest"
}

src="${ROOT}/src"; make_store "$src"
entry="demo/${id}"
tar="${ROOT}/store.tar"
"$TRANSPORT" export "$src" "$tar" "$entry" >"${ROOT}/export.log" 2>&1 || {
	cat "${ROOT}/export.log" >&2
	fail "export failed"
}

# round trip
dst="${ROOT}/dst"
"$TRANSPORT" import "$tar" "$dst" "$entry" >"${ROOT}/import.log" 2>&1 || {
	cat "${ROOT}/import.log" >&2
	fail "import failed"
}
"$TRANSPORT" verify "$dst" "$entry" >"${ROOT}/verify.log" 2>&1 || {
	cat "${ROOT}/verify.log" >&2
	fail "verify failed"
}
[ -x "${dst}/store/demo/${id}/prefix/bin/tool" ] || fail "imported bin/tool is not executable"
[ -f "${dst}/store/demo/${id}/prefix/lib/data" ] || fail "imported lib/data is missing"
grep -qE '^store-transport: import seconds: check [0-9]+, extract [0-9]+, modes [0-9]+, publish [0-9]+$' \
	"${ROOT}/import.log" || fail "import printed no seconds of its phases"

# The prefix file gets the same prefix as a lookup, one line for each entry.
"$TRANSPORT" import --prefix-out "${ROOT}/prefix-out.txt" "$tar" "${ROOT}/out-dst" "$entry" \
	>"${ROOT}/import-out.log" 2>&1 || {
	cat "${ROOT}/import-out.log" >&2
	fail "import with --prefix-out failed"
}
lookup_out="$("$CMAKE" -P "$STORE_MODULE" lookup "${ROOT}/out-dst" demo "$id")" \
	|| fail "lookup after the import failed"
[ "$(cat "${ROOT}/prefix-out.txt")" = "$(printf '%s\n' "$lookup_out" | sed -n '2p')" ] \
	|| fail "the prefix file differs from the lookup: $(cat "${ROOT}/prefix-out.txt")"

# A caller reads the first line, so a line of a stale file must not stay.
printf '%s\n' /stale/prefix > "${ROOT}/prefix-stale.txt"
"$TRANSPORT" import --prefix-out "${ROOT}/prefix-stale.txt" "$tar" "${ROOT}/stale-dst" "$entry" \
	>"${ROOT}/import-stale.log" 2>&1 || {
	cat "${ROOT}/import-stale.log" >&2
	fail "import with a stale prefix file failed"
}
stale_lookup="$("$CMAKE" -P "$STORE_MODULE" lookup "${ROOT}/stale-dst" demo "$id")" \
	|| fail "lookup after the stale import failed"
[ "$(cat "${ROOT}/prefix-stale.txt")" = "$(printf '%s\n' "$stale_lookup" | sed -n '2p')" ] \
	|| fail "the prefix file keeps a stale line: $(cat "${ROOT}/prefix-stale.txt")"

# a lost executable bit is rejected (the digest is unchanged)
modefix="${ROOT}/modefix"; mkdir -p "$modefix"
tar -xf - -C "$modefix" < "$tar" || fail "cannot extract for modefix"
chmod 644 "${modefix}/demo/${id}/prefix/bin/tool"
tar --format=posix -cf - -C "$modefix" "$entry" > "${ROOT}/modefix.tar" || fail "cannot re-tar modefix"
# Windows has no POSIX modes, so the transport cannot detect the loss there.
if [ "$(dep_host_os)" != windows ]; then
	if "$TRANSPORT" import "${ROOT}/modefix.tar" "${ROOT}/modefix-dst" "$entry" >/dev/null 2>&1; then
		fail "a lost executable bit was accepted"
	fi
fi

# a truncated archive is rejected (cut into the member data, not just padding)
size="$(wc -c < "$tar")"
head -c $((size / 2)) "$tar" > "${ROOT}/trunc.tar"
if "$TRANSPORT" import "${ROOT}/trunc.tar" "${ROOT}/trunc-dst" "$entry" >/dev/null 2>&1; then
	fail "a truncated archive was accepted"
fi

# a content corruption is rejected by the manifest digest
contentfix="${ROOT}/contentfix"; mkdir -p "$contentfix"
tar -xf - -C "$contentfix" < "$tar" || fail "cannot extract for contentfix"
printf 'x' >> "${contentfix}/demo/${id}/prefix/lib/data"
tar --format=posix -cf - -C "$contentfix" "$entry" > "${ROOT}/contentfix.tar" || fail "cannot re-tar contentfix"
if "$TRANSPORT" import "${ROOT}/contentfix.tar" "${ROOT}/contentfix-dst" "$entry" >/dev/null 2>&1; then
	fail "a content corruption was accepted"
fi

# a missing expected entry fails closed
if "$TRANSPORT" import "$tar" "${ROOT}/missing-dst" "$entry" \
		"demo/0000000000000000000000000000000000000000000000000000000000000000" >/dev/null 2>&1; then
	fail "a missing expected entry was accepted"
fi

rm -rf "$ROOT"
echo "store-transport self-check passed" >&2
exit 0
