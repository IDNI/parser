#!/bin/bash
# The BoringSSL package for windows-x86_64-msvc.
# dep/common/boringssl.sh holds the shared recipe.

set -u

DEP_FILE_TARGET=windows-x86_64-msvc
DEP_RECIPE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
# The assembly needs NASM on Windows.
DEP_BORINGSSL_TARGET_ARGS="-DOPENSSL_NO_ASM=1"
# MSVC names a static library <name>.lib.
DEP_BORINGSSL_LIBS="crypto.lib ssl.lib"

source "$(dirname "${BASH_SOURCE[0]}")/../common/boringssl.sh"
