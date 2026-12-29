#!/bin/bash
# The Argon2 package for darwin-arm64.
# dep/common/argon2.sh holds the shared recipe.

set -u

DEP_FILE_TARGET=darwin-arm64
DEP_RECIPE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"

source "$(dirname "${BASH_SOURCE[0]}")/../common/argon2.sh"
