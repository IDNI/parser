#!/bin/bash
# The doctest header package of the LOCAL store, for each target. The
# header and the license of the pinned release tag are checked against their
# SHA-256. No compiler enters the identity: each target gives the same bytes.

set -u

DEV_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
source "${DEV_ROOT}/scripts/devrc"

DEP_RECIPE_COMMON="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
DOCTEST_VERSION="2.4.11"
# The files of the release tag and their SHA-256, so a build gets the exact
# header this project pins.
DOCTEST_URL_DEFAULT="https://raw.githubusercontent.com/doctest/doctest/v${DOCTEST_VERSION}"
DOCTEST_SHA256_DEFAULT="44faa038e9c3f9728efbda143748d01124ea0a27f4bf78f35a15d8fab2e039fb"
DOCTEST_LICENSE_SHA256_DEFAULT="0fe0b331fa1513dcce8604ff1fa925f32d1cea17d8aeb1c2471fad40d291adc5"

_dep_doctest_field_block() {
	{
		printf '%s\n' \
			"dep=doctest" \
			"target=${DOCTEST_TARGET}" \
			"version=${DOCTEST_VERSION}" \
			"sha256=${DOCTEST_SHA256}" \
			"license_sha256=${DOCTEST_LICENSE_SHA256}"
		dep_common_fields || return 1
	}
}

_dep_doctest_download() {
	local url="$1" file="$2"
	echo "Downloading ${url}"
	if command -v curl > /dev/null 2>&1; then
		curl -fsSL -o "$file" "$url"
	elif command -v wget > /dev/null 2>&1; then
		wget -qO "$file" "$url"
	else
		echo "dep-doctest: neither curl nor wget is available" >&2
		return 1
	fi
}

# Download @p path of the release into @p file and check its SHA-256.
_dep_doctest_fetch() {
	local path="$1" file="$2" expected="$3" actual
	_dep_doctest_download "${DOCTEST_URL}/${path}" "$file" || return 1
	if command -v sha256sum > /dev/null 2>&1; then
		read -r actual _ < <(sha256sum "$file") || return 1
	elif command -v shasum > /dev/null 2>&1; then
		read -r actual _ < <(shasum -a 256 "$file") || return 1
	else
		echo "dep-doctest: neither sha256sum nor shasum is available" >&2
		return 1
	fi
	if [ "$actual" != "$expected" ]; then
		echo "dep-doctest: ${path} of doctest ${DOCTEST_VERSION}: checksum mismatch" >&2
		echo "  expected: ${expected}" >&2
		echo "  actual:   ${actual}" >&2
		return 1
	fi
}

# Producer callback. $1 is the staging prefix. The downloads live in a
# temporary directory, so only checked files reach the published tree.
_dep_doctest_producer() {
	local staging_prefix="$1" tmp
	tmp="$(mktemp -d)" || return 1
	if ! _dep_doctest_fetch doctest/doctest.h "${tmp}/doctest.h" \
				"$DOCTEST_SHA256" \
			|| ! _dep_doctest_fetch LICENSE.txt "${tmp}/LICENSE.txt" \
				"$DOCTEST_LICENSE_SHA256" \
			|| ! mkdir -p "${staging_prefix}/include/doctest" \
				"${staging_prefix}/share/licenses/doctest" \
			|| ! mv "${tmp}/doctest.h" \
				"${staging_prefix}/include/doctest/doctest.h" \
			|| ! mv "${tmp}/LICENSE.txt" \
				"${staging_prefix}/share/licenses/doctest/LICENSE.txt"; then
		rm -rf "$tmp"
		return 1
	fi
	rm -rf "$tmp"
	return 0
}

dep_entry "$@"

dep_require_file_target doctest
dep_require_target_host dep-doctest "${DEP_TARGET:-$(dep_host_target)}"

mode="$(dep_var TAU_DEP_MODE producer)"
case "$mode" in
	producer|consumer) ;;
	*)
		echo "dep-doctest: -DTAU_DEP_MODE must be producer or consumer, got '${mode}'" >&2
		exit 2
		;;
esac

DOCTEST_URL="$(dep_var DOCTEST_URL "$DOCTEST_URL_DEFAULT")"
DOCTEST_SHA256="$(dep_var DOCTEST_SHA256 "$DOCTEST_SHA256_DEFAULT")"
DOCTEST_LICENSE_SHA256="$(dep_var DOCTEST_LICENSE_SHA256 "$DOCTEST_LICENSE_SHA256_DEFAULT")"
DOCTEST_TARGET="${DEP_TARGET:-$(dep_host_target)}"

block="$(_dep_doctest_field_block)" || {
	echo "dep-doctest: cannot build the identity field block" >&2
	exit 1
}

out=""
if ! dep_ensure out "$mode" doctest "$block" _dep_doctest_producer; then
	echo "dep-doctest: ${mode} failed" >&2
	exit 1
fi

echo "dep-doctest: package prefix: ${out}"
