# TGF for VS Code

This extension gives semantic tokens for each language that a `.tgf` grammar defines.
It compiles each grammar with the wasm module `syntax_highlighting`, so it needs no `tgf` binary.
The tokens are the same as the tokens of `tgf <grammar> highlight`. See the section "highlight" in
[docs/tgf_tool.md](../../docs/tgf_tool.md).

## Build and install

`scripts/vscode-syntax-highlighting.sh` builds the wasm module in `build/release-wasm`, copies the grammars of
`grammars.json` into `grammars/`, compiles the TypeScript and runs the js test:

```
./dev vscode-syntax-highlighting
```

Then link this folder into the extension folder of the editor and reload the window:

```
ln -s "$PWD/editors/vscode" ~/.vscode/extensions/tgf
```

## Languages of the extension

`package.json` declares these languages, and `grammars.json` gives the grammar of each:

| language | extensions | grammar |
|---|---|---|
| `tgf` | `.tgf` | `src/format/tgf/tgf.tgf` |
| `tgf-test` | `.tgf.test` | `src/format/tgf.test/tgf.test.tgf` |
| `tgf-csv`, also `csv` | none | `src/format/csv/csv.tgf` |
| `tgf-json`, also `json` | none | `src/format/json/json.tgf` |
| `tgf-treemr` | none | `src/format/treemr/treemr.tgf` |
| `tgf-tgf_repl` | none | `src/tgf/tgf_repl.tgf` |

## More grammars: `tgf.extraGrammars`

The user setting `tgf.extraGrammars` adds a grammar of your own. Each entry has these fields:

| field | needed | meaning |
|---|---|---|
| `language` | yes | The language id. A file of that language uses the grammar too. |
| `extensions` | yes | The file extensions, each with its dot, for example `.tau`. |
| `grammar` | yes | The path of the `.tgf` file. |
| `start` | no | The start nonterminal, as `-s` of the tgf tool. |
| `dynamic` | no | The values of `@dynamic` nonterminals, each as `name=value`, as `--dynamic`. |
| `options` | no | Other grammar options, each as name and text, as `--<name> <text>`. |

A path starts with `/`, `~/` or `${workspaceFolder}`. Another path is relative to the first workspace folder.
The extension sets `start`, then `dynamic`, then each option of `options`.

An example for Tau specifications, in `settings.json`:

```json
{
  "tgf.extraGrammars": [
    {
      "language": "tau",
      "extensions": [".tau"],
      "grammar": "~/src/tau-lang/parser/tau.tgf",
      "start": "spec_multiline",
      "dynamic": ["type_name=tau", "type_name=sbf", "type_name=bv"]
    }
  ]
}
```

This entry gives the tokens of
`tgf ~/src/tau-lang/parser/tau.tgf highlight -s spec_multiline --dynamic type_name=tau,type_name=sbf,type_name=bv`.

A grammar with the directive `@highlight variant` takes the variant of each file from the head of the file. The
entry then needs no other option. For a grammar with no such directive, the entry can set the option
`highlight-variant`, for example `"options": { "highlight-variant": "<head rule>, <treemr pattern>" }`. The section
"The variant of the head of a text" of `docs/tgf_tool.md` gives the rules. An unknown variant name gives the tokens
of the default variant. The extension shows the warning of `text_diagnostics()` as a warning diagnostic at the
first line of the file.

How it works:

- The extension reads and compiles each grammar at activation. A change of the setting loads all extra grammars
  again at once, with no reload of the window.
- The extension watches the grammar file of each entry, also a file outside the workspace. A change or a new file
  loads that one grammar again, with its options, and the open files of that grammar get new tokens. A grammar that
  does not compile then gives an error message, and the loaded grammar stays. A deleted file gives one line in the
  output panel, and the loaded grammar stays.
- An entry whose grammar file is missing at activation gets its tokens when the file comes.
- VS Code gives a language id only to a language that an extension declares in its `package.json`. An extension
  cannot declare a language at run time. So the extension registers its token provider for a document filter with
  the language id and a file pattern for each extension, for example `{ "pattern": "**/*.tau" }`. A `.tau` file
  that no other extension knows opens as `plaintext`, and the pattern gives it the tokens.
- If another extension declares the language, for example `tau`, its files have that id and the filter with the
  language id gives them the tokens.
- An entry that is not complete, a grammar that does not compile and an option that fails each give a line in the
  output panel "TGF", and one error message names the count.

Semantic tokens show only when `editor.semanticHighlighting.enabled` is on for the language. The default value
`configuredByTheme` is on for most themes. If your theme turns it off, turn it on for the language of the files,
for example for `plaintext`:

```json
{
  "[plaintext]": { "editor.semanticHighlighting.enabled": true }
}
```

## Commands

| command | meaning |
|---|---|
| `TGF: Show All Tokens` | Write each token of the current file to the output panel. |
| `TGF: Inspect Tokens at Cursor` | Show the tokens at the cursor. |
| `TGF: Show Classification Map` | Write the token type of each nonterminal of each grammar. |

## Test

`tests/syntax_highlighting/test_syntax_highlighting.mjs` loads the wasm module and the compiled extension under node.
It checks the grammars of `grammars.json`, the option calls of the wasm module, the reader of
`tgf.extraGrammars` and the compile of an extra grammar that a file change runs:

```
node tests/syntax_highlighting/test_syntax_highlighting.mjs editors/vscode
```
