#!/bin/env bash

# Exit immediately on a failed command: a missing unzip, a failed download,
# or a failed move.
set -euo pipefail

# This script lives in the parser's own scripts/, so devrc is its sibling.
DEV_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "${DEV_ROOT}/scripts/devrc"

dep_entry "$@"

# CI and the local build must use the same Emscripten version.
EMSDK_VERSION=6.0.13
EMSDK_SRC="emsdk-${EMSDK_VERSION}"
EMSDK_DIR="$(dep_shared_prefix)/emsdk"
EMCC_VERSION_FILE="${EMSDK_DIR}/upstream/emscripten/emscripten-version.txt"

echo "EMSDK_DIR: ${EMSDK_DIR}"

if [[ -e "${EMSDK_DIR}/upstream/emscripten/emcc" ]]; then
	installed="$(tr -d '"[:space:]' < "${EMCC_VERSION_FILE}" 2>/dev/null || true)"
	if [[ "$installed" == "$EMSDK_VERSION" ]]; then
		echo "Emscripten ${EMSDK_VERSION} is already installed, skipping emsdk download and install"
		exit 0
	fi
	echo "Installed Emscripten: ${installed:-unknown}. Pinned Emscripten: ${EMSDK_VERSION}."
	if [[ ! -t 0 ]]; then
		echo "No terminal to confirm the install of ${EMSDK_VERSION} into ${EMSDK_DIR}." >&2
		exit 1
	fi
	reply=""
	read -p "Install Emscripten ${EMSDK_VERSION} into ${EMSDK_DIR}? [y/N] " -r reply
	if [[ ! $reply =~ ^[Yy]([Ee][Ss])?$ ]]; then
		echo "Keeping Emscripten ${installed:-unknown}."
		exit 1
	fi
fi

EMSDK_PARENT="$(dirname "${EMSDK_DIR}")"
EMSDK_BASE="$(basename "${EMSDK_DIR}")"

mkdir -p "${EMSDK_PARENT}"
cd "${EMSDK_PARENT}"

# A failed download or unpack must not leave the archive in the shared prefix.
trap 'rm -rf "${EMSDK_PARENT:?}/${EMSDK_SRC}" "${EMSDK_PARENT}/emsdk.zip"' EXIT

curl -fL "https://github.com/emscripten-core/emsdk/archive/refs/tags/${EMSDK_VERSION}.zip" -o emsdk.zip
rm -rf "$EMSDK_SRC"
unzip -q emsdk.zip
mkdir -p "$EMSDK_BASE"
# Copy with "/." so the dotfiles come too, and an older emsdk folder is
# updated in place.
cp -a "$EMSDK_SRC"/. "$EMSDK_BASE"/
rm -rf "$EMSDK_SRC"
rm emsdk.zip
trap - EXIT

cd "$EMSDK_BASE"
./emsdk install "$EMSDK_VERSION"
./emsdk activate "$EMSDK_VERSION"
