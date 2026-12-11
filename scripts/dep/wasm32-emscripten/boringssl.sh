#!/bin/bash
# The BoringSSL package for wasm32-emscripten.
# dep/common/boringssl.sh holds the shared recipe.

set -u

DEP_FILE_TARGET=wasm32-emscripten
DEP_RECIPE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
# The browser WebSocket API supplies TLS, so only libcrypto is built.
DEP_BORINGSSL_TARGETS="crypto"
DEP_BORINGSSL_LIBS="libcrypto.a"
# BoringSSL has no wasm assembly.
DEP_BORINGSSL_TARGET_ARGS="-DOPENSSL_NO_ASM=1"

source "$(dirname "${BASH_SOURCE[0]}")/../common/boringssl.sh"
