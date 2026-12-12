# TGF highlight for Vim and Neovim

This plugin colors a buffer with the tokens of the `highlight` command of the tgf tool.
The command is `tgf <grammar> highlight`, or `<name>_grammar highlight` for a specialized binary.
See the section "highlight" in [docs/tgf_tool.md](../../docs/tgf_tool.md).

- Vim 9 with `+job`, `+timers` and `+textprop`: `autoload/tgf_highlight.vim` uses `job_start` and text properties.
- Neovim 0.10 or later: `lua/tgf_highlight.lua` uses `vim.system` and extmarks.
- `plugin/tgf_highlight.vim` selects the path with `has('nvim')`.

## Install

Add the folder to `runtimepath`, for example with a link into the package folder:

```
mkdir -p ~/.vim/pack/tgf/start
ln -s "$PWD/editors/vim" ~/.vim/pack/tgf/start/tgf_highlight
```

For Neovim, use `~/.local/share/nvim/site/pack/tgf/start` in place of `~/.vim/pack/tgf/start`.
`tgf` must be on `PATH`, or the map gives its full path.

## Config

Set these variables before the plugin loads, for example in `~/.vimrc` or `init.vim`:

| variable | default | meaning |
|---|---|---|
| `g:tgf_highlight_parser_root` | `''` | The parser checkout. `{parser}` in a map entry is this folder. |
| `g:tgf_highlight_map` | `{'tgf': ['tgf', '{parser}/src/format/tgf/tgf.tgf']}` | One entry for each file extension. |
| `g:tgf_highlight_delay_ms` | `300` | The wait after a change before the command runs again. |

A map key is a file extension without the dot. Its value is the program and the arguments before `highlight`.
A `'--'` item is optional. The items after it come after `highlight`, before `-i -`:

- `'tgf': ['tgf', '{parser}/src/format/tgf/tgf.tgf']` runs `tgf <parser>/src/format/tgf/tgf.tgf highlight -i -`.
- `'json': ['json_grammar']` runs `json_grammar highlight -i -`, a specialized binary with no grammar file.
- `'tau': ['tgf', '/path/tau.tgf', '--', '-s', 'spec_multiline', '--dynamic', 'type_name=tau,type_name=bv']` runs
  `tgf /path/tau.tgf highlight -s spec_multiline --dynamic type_name=tau,type_name=bv -i -`.

A grammar with the directive `@highlight variant` takes the variant of each file from the head of the file. The
map entry then needs no other item. For a grammar with no such directive, add the two items
`'--highlight-variant', '<head rule>, <treemr pattern>'` after `'--'`. The section "The variant of the head of a
text" of `docs/tgf_tool.md` gives the rules. An unknown variant name gives the tokens of the default variant and a
warning on stderr, with exit code 0. The plugin shows the first line of that warning as a warning message when the
warning of the buffer changes.

The same map works in Neovim. In a Lua config, write the map as a table:

```lua
vim.g.tgf_highlight_map = {
	tau = { 'tgf', '/path/tau.tgf', '--', '-s', 'spec_multiline', '--dynamic', 'type_name=tau,type_name=bv' },
}
```

An example for the TGF files and the JSON files:

```vim
let g:tgf_highlight_parser_root = '~/src/parser'->expand()
let g:tgf_highlight_map = {
	\ 'tgf': ['tgf', '{parser}/src/format/tgf/tgf.tgf'],
	\ 'json': [g:tgf_highlight_parser_root .. '/build/release/json_grammar'],
	\ }
```

`./dev specialize src/format/json/json.tgf` builds `json_grammar`.

`:TgfHighlightRefresh` runs the command of the current buffer again.

## How it works

- The plugin runs the command when a file opens and after each change, with the delay of `g:tgf_highlight_delay_ms`.
  Many fast changes start one run.
- The command reads the buffer lines on its stdin (`-i -`), so the plugin also colors a buffer that is not saved.
- A new run stops the old one and replaces the tokens of the buffer. A run that ends after a newer change paints
  nothing.
- The command counts lines and bytes from 0. Vim counts from 1, so the plugin adds 1. Neovim extmarks count from 0
  and take the values as they are.
- A failed command or a missing binary shows one message for each buffer. `:TgfHighlightRefresh` can show a new one.

Each token type has its own group, linked with `highlight default link` to a normal syntax group. So a color scheme
applies, and a user can set a group of its own.

| type | group | links to |
|---|---|---|
| `keyword` | `TgfHighlightKeyword` | `Keyword` |
| `operator` | `TgfHighlightOperator` | `Operator` |
| `string` | `TgfHighlightString` | `String` |
| `comment` | `TgfHighlightComment` | `Comment` |
| `number` | `TgfHighlightNumber` | `Number` |
| `type` | `TgfHighlightType` | `Type` |
| `variable` | `TgfHighlightVariable` | `Identifier` |
| `delimiter` | `TgfHighlightDelimiter` | `Delimiter` |

## Test

`tests/editors/vim_tgf_highlight.vim` runs the Vim path in a headless Vim with the real tgf binary:

```
TGF_HIGHLIGHT_TGF="$PWD/build/release/tgf" TGF_HIGHLIGHT_ROOT="$PWD" \
	vim -Nu NONE -i NONE -Es -S tests/editors/vim_tgf_highlight.vim
```

ctest runs it as `editors_vim_tgf_highlight` when it finds a Vim 9 with the needed features.

`tests/editors/nvim_tgf_highlight.lua` runs the Neovim path in the same way, tested with Neovim 0.12.5:

```
TGF_HIGHLIGHT_TGF="$PWD/build/release/tgf" TGF_HIGHLIGHT_ROOT="$PWD" \
	nvim --headless --clean -l tests/editors/nvim_tgf_highlight.lua
```

ctest runs it as `editors_nvim_tgf_highlight` when it finds a Neovim 0.10 or later.
