" To view the license please visit
" https://github.com/IDNI/parser/blob/main/LICENSE.md

" Colors a buffer with the tokens of `tgf <grammar> highlight` or of a
" specialized binary such as `json_grammar highlight`. Vim 9 uses text
" properties, Neovim uses extmarks.

if exists('g:loaded_tgf_highlight')
	finish
endif
let g:loaded_tgf_highlight = 1

" The extension of a file name, without the dot, gives its command: the
" program and the arguments before `highlight`, then optionally a '--' word
" and the arguments after `highlight`. {parser} in an argument is
" g:tgf_highlight_parser_root.
if !exists('g:tgf_highlight_map')
	let g:tgf_highlight_map = {
		\ 'tgf': ['tgf', '{parser}/src/format/tgf/tgf.tgf'],
		\ }
endif
if !exists('g:tgf_highlight_parser_root')
	let g:tgf_highlight_parser_root = ''
endif
if !exists('g:tgf_highlight_delay_ms')
	let g:tgf_highlight_delay_ms = 300
endif

if has('nvim')
	lua require('tgf_highlight').setup()
	command! TgfHighlightRefresh lua require('tgf_highlight').refresh()
	finish
endif

if v:version < 900 || !has('textprop') || !has('job') || !has('timers')
	finish
endif

augroup tgf_highlight
	autocmd!
	autocmd BufReadPost,BufNewFile,BufFilePost *
		\ call tgf_highlight#schedule(str2nr(expand('<abuf>')), 0)
	autocmd TextChanged,TextChangedI,TextChangedP *
		\ call tgf_highlight#schedule(str2nr(expand('<abuf>')),
		\ g:tgf_highlight_delay_ms)
	autocmd BufUnload * call tgf_highlight#forget(str2nr(expand('<abuf>')))
	autocmd ColorScheme * call tgf_highlight#links()
augroup END

command! TgfHighlightRefresh call tgf_highlight#refresh(bufnr('%'))
