#!/bin/bash
set -euo pipefail

TOP="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$TOP"
./dev vscode-package "$@"

VERSION="$(node -p 'require("./editors/vscode/package.json").version')"
PACKAGE="$TOP/build/packages/tgf-$VERSION.vsix"
test -s "$PACKAGE"

mkdir -p "$TOP/build/tmp"
TEMP="$(mktemp -d "$TOP/build/tmp/vscode-package.XXXXXX")"
trap 'rm -rf "$TEMP"' EXIT
unzip -l "$PACKAGE"
unzip -q "$PACKAGE" -d "$TEMP/packed"
test -s "$TEMP/packed/extension/out/extension.js"
test -s "$TEMP/packed/extension/wasm/syntax_highlighting.wasm"
node "$TOP/tests/syntax_highlighting/test_syntax_highlighting.mjs" "$TEMP/packed/extension"

EDITOR=""
if command -v code >/dev/null 2>&1; then
    EDITOR=code
elif command -v cursor >/dev/null 2>&1; then
    EDITOR=cursor
fi
if [ -z "$EDITOR" ]; then
    echo "SKIP: code and cursor are missing. Inspect the archive only."
else
    "$EDITOR" --user-data-dir "$TEMP/user" --extensions-dir "$TEMP/extensions" \
        --install-extension "$PACKAGE"
    "$EDITOR" --user-data-dir "$TEMP/user" --extensions-dir "$TEMP/extensions" \
        --list-extensions | grep -qx idni.tgf
    echo "PASS: the editor lists idni.tgf from the package."
fi
echo "PASS: the package contains the extension and its grammars."
