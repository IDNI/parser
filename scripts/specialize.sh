#!/bin/bash
set -euo pipefail

DEV_ROOT="$(cd "$(dirname "$0")/.." && pwd)"

usage() {
	echo "usage: ./dev specialize <file>.tgf [cmake-args...]" >&2
	exit "${1:-1}"
}

specialize_help() {
	cat <<'EOF'
usage: ./dev specialize <file>.tgf [cmake-args...]

Build a grammar-baked REPL binary from a .tgf file.

Arguments after the grammar file go to the CMake configure step:
  Debug, RelWithDebInfo, …   build type (default Release)
  -D…                        CMake cache options

The configure sets -DTAU_PARSER_SPECIALIZE and builds <basename>_grammar.
EOF
	exit 0
}

[[ $# -ge 1 ]] || usage 1

case "$1" in
	--help|-h) specialize_help ;;
esac

TGF_ARG="$1"
if [[ ! -f "$TGF_ARG" ]]; then
	echo "specialize: not a file: ${TGF_ARG}" >&2
	exit 1
fi
case "$TGF_ARG" in
	*.tgf) ;;
	*)
		echo "specialize: not a .tgf file: ${TGF_ARG}" >&2
		exit 1
		;;
esac

TGF_FILE="$(realpath -- "$TGF_ARG")"

source "${DEV_ROOT}/scripts/devrc"

shift
dev_entry "$@"
BASENAME="$(basename "$TGF_FILE" .tgf)"
EXE_NAME="${BASENAME}_grammar"
BUILD_PRESET="$(printf '%s' "$BUILD_TYPE" | tr '[:upper:]' '[:lower:]')"
BUILD_DIR="$(preset_binary_dir "$BUILD_PRESET")"

# A library build compiles the grammar table as data, which a header-only
# build cannot. All three are set, so a library kind cached earlier does not
# clash with the default.
library_given=0
for def in "${DEV_CMAKE[@]+"${DEV_CMAKE[@]}"}"; do
	if [[ "$def" =~ ^-DTAU_PARSER_BUILD_(HEADER_ONLY|STATIC_LIBRARY|SHARED_LIBRARY)[:=] ]]; then
		library_given=1
	fi
done
if [[ $library_given -eq 0 ]]; then
	DEV_CMAKE+=(-DTAU_PARSER_BUILD_STATIC_LIBRARY=ON
		-DTAU_PARSER_BUILD_SHARED_LIBRARY=OFF
		-DTAU_PARSER_BUILD_HEADER_ONLY=OFF)
fi

cmake -B "${DEV_ROOT}/${BUILD_DIR}" \
	-DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
	-DTAU_PARSER_BUILD_TGF=ON \
	-DTAU_PARSER_SPECIALIZE="${TGF_FILE}" \
	"${DEV_CMAKE[@]+"${DEV_CMAKE[@]}"}" \
	"${DEV_ROOT}"

cmake --build "${DEV_ROOT}/${BUILD_DIR}" \
	--target "${EXE_NAME}" -j "${TAU_BUILD_JOBS}"

echo "Built: ${BUILD_DIR}/${EXE_NAME}"
echo "Note: re-specializing replaces the CMake target;"
echo "      old *_grammar binaries remain until ./dev clean"
