#!/bin/bash
set -euo pipefail

TOP="$(cd "$(dirname "$0")/.." && pwd)"
cd "$TOP"
"$TOP/scripts/vscode-syntax-highlighting.sh" "$@"
cp "$TOP/LICENSE.md" "$TOP/editors/vscode/LICENSE.md"
mkdir -p "$TOP/build/packages"
VERSION="$(node -p 'require("./editors/vscode/package.json").version')"
npm --prefix "$TOP/editors/vscode" run package -- \
    --out "$TOP/build/packages/tgf-$VERSION.vsix"
