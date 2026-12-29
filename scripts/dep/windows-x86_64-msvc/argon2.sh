#!/bin/bash
# The Argon2 package for windows-x86_64-msvc.
# dep/common/argon2.sh holds the shared recipe.

set -u

DEP_FILE_TARGET=windows-x86_64-msvc
DEP_RECIPE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
# MSVC names a static library <name>.lib.
DEP_ARGON2_LIB="argon2.lib"

source "$(dirname "${BASH_SOURCE[0]}")/../common/argon2.sh"
