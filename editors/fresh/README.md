# TGF highlight for Fresh

`tgf_highlight.ts` colors a buffer with the tokens of the `highlight` command of the tgf tool.
The command is `tgf <grammar> highlight`, or `<name>_grammar highlight` for a specialized binary.
See the section "highlight" in [docs/tgf_tool.md](../../docs/tgf_tool.md).

## Install

Copy the file or link it into the plugin folder of Fresh, then start Fresh again:

```
ln -s "$PWD/editors/fresh/tgf_highlight.ts" ~/.config/fresh/plugins/tgf_highlight.ts
```

`fresh --cmd config paths` shows the plugin folder. `tgf` must be on `PATH`, or the map gives its full path.

## Config

The plugin reads `plugins.tgf_highlight.settings` in `~/.config/fresh/config.json`.
The Settings UI also shows the three fields under "Plugin Settings".

| field | default | meaning |
|---|---|---|
| `parser_root` | `""` | The parser checkout. `{parser}` in a map entry is this folder. |
| `map` | `[".tgf=tgf {parser}/src/format/tgf/tgf.tgf"]` | One entry for each file extension. |
| `delay_ms` | `300` | The wait after a change before the command runs again. |

A map entry is `<extension>=<program> [<grammar>] [-- <words>]`. The words before `--` come before `highlight`.
The words after `--` come after `highlight`, before `-i <file>`:

- `.tgf=tgf {parser}/src/format/tgf/tgf.tgf` runs `tgf <parser>/src/format/tgf/tgf.tgf highlight -i <file>`.
- `.json=json_grammar` runs `json_grammar highlight -i <file>`, a specialized binary with no grammar file.
- `.tau=tgf /path/tau.tgf -- -s spec_multiline --dynamic type_name=tau,type_name=bv` runs
  `tgf /path/tau.tgf highlight -s spec_multiline --dynamic type_name=tau,type_name=bv -i <file>`.

A word cannot hold a space, because the plugin splits the entry at each space.

A grammar with the directive `@highlight variant` takes the variant of each file from the head of the file. The
map entry then needs no other word. A treemr pattern holds spaces, so a map entry cannot give the option
`--highlight-variant`. Put the directive into the grammar. The section "The variant of the head of a text" of
`docs/tgf_tool.md` gives the rules. An unknown variant name gives the tokens of the default variant and a warning
on stderr, with exit code 0. The plugin shows the first line of that warning as a status message when the warning
of the buffer changes.

An example for the TGF files and the JSON files:

```json
{
  "plugins": {
    "tgf_highlight": {
      "settings": {
        "parser_root": "/home/me/src/parser",
        "map": [
          ".tgf=tgf {parser}/src/format/tgf/tgf.tgf",
          ".json=/home/me/src/parser/build/release/json_grammar"
        ]
      }
    }
  }
}
```

`./dev specialize src/format/json/json.tgf` builds `json_grammar`.

## How it works

- The plugin runs the command when a file opens and after each change, with the delay of `delay_ms`.
  Many fast changes start one run.
- Fresh gives a child process no stdin. So the plugin writes the buffer text to a temporary file and runs the command
  with `-i <file>`. Thus it also colors a buffer that is not saved. It removes the file after the run.
- A new run replaces the tokens of the buffer. A run that ends after a newer change paints nothing.
- The command and `addOverlay` both count bytes, so the plugin uses the offsets as they are.
- A failed command or a missing binary shows one status message for each buffer.
  The command "TGF Highlight Refresh" runs the command of the current buffer again and can show a new message.

The theme key of each token type:

| type | theme key |
|---|---|
| `keyword` | `syntax.keyword` |
| `operator` | `syntax.operator` |
| `string` | `syntax.string` |
| `comment` | `syntax.comment` |
| `number` | `syntax.number` |
| `type` | `syntax.type` |
| `variable` | `syntax.variable` |
| `delimiter` | `syntax.punctuation_delimiter` |

## Test

`tests/editors/fresh_tgf_highlight.mjs` runs the plugin under node (23.6 or later strips the types) with a fake
editor and the real tgf binary:

```
node tests/editors/fresh_tgf_highlight.mjs build/release/tgf "$PWD"
```

`fresh --cmd script check editors/fresh/tgf_highlight.ts` checks the names of the editor API.
