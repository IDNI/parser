" To view the license please visit
" https://github.com/IDNI/parser/blob/main/LICENSE.md

" Runs editors/vim with Vim 9 and the real tgf binary, with no UI:
"   TGF_HIGHLIGHT_TGF=<tgf> TGF_HIGHLIGHT_ROOT=<parser root> \
"     vim -Nu NONE -i NONE -Es -S tests/editors/vim_tgf_highlight.vim
" It prints a line for each check and quits with 1 when one fails.

" a changed buffer stays loaded when the test edits the next file
set hidden
let s:tgf = $TGF_HIGHLIGHT_TGF
let s:root = $TGF_HIGHLIGHT_ROOT
let s:failed = 0
let s:dir = tempname()
call mkdir(s:dir, 'p')

function! s:say(text) abort
	call writefile([a:text], '/dev/stdout', 'a')
endfunction

function! s:check(ok, what) abort
	call s:say((a:ok ? '  PASS: ' : '  FAIL: ') .. a:what)
	if !a:ok
		let s:failed += 1
	endif
endfunction

" A wrapper of tgf that counts its runs and, once, waits before it runs.
let s:wrapper = s:dir .. '/tgf_wrapper'
call writefile(['#!/bin/sh',
	\ 'echo run >> ' .. shellescape(s:dir .. '/count'),
	\ 'if [ -f ' .. shellescape(s:dir .. '/slow') .. ' ]; then',
	\ '  rm -f ' .. shellescape(s:dir .. '/slow') .. '; sleep 1',
	\ 'fi',
	\ 'exec ' .. shellescape(s:tgf) .. ' "$@"'], s:wrapper)
call setfperm(s:wrapper, 'rwx------')

" A wrapper of tgf that writes its arguments, one on each line.
let s:args_wrapper = s:dir .. '/tgf_args'
call writefile(['#!/bin/sh',
	\ 'printf ''%s\n'' "$@" > ' .. shellescape(s:dir .. '/args'),
	\ 'exec ' .. shellescape(s:tgf) .. ' "$@"'], s:args_wrapper)
call setfperm(s:args_wrapper, 'rwx------')

let g:tgf_highlight_parser_root = s:root
let g:tgf_highlight_delay_ms = 50
let g:tgf_highlight_map = {
	\ 'tgf': [s:tgf, '{parser}/src/format/tgf/tgf.tgf'],
	\ 'json': [s:wrapper, '{parser}/src/format/json/json.tgf'],
	\ 'bad': ['/no/such/binary'],
	\ 'val': [s:args_wrapper, '{parser}/src/format/json/json.tgf', '--',
	\ '-s', 'value'],
	\ 'hv': [s:tgf, '{parser}/tests/editors/head_variant.tgf'],
	\ 'hvs': [s:wrapper, '{parser}/tests/editors/head_variant.tgf'],
	\ }
execute 'set runtimepath^=' .. fnameescape(s:root .. '/editors/vim')
runtime plugin/tgf_highlight.vim

function! s:runs() abort
	let f = s:dir .. '/count'
	return filereadable(f) ? len(readfile(f)) : 0
endfunction

" The text properties of the buffer, as [line, col, length, type].
function! s:props(buf) abort
	let out = []
	for lnum in range(1, getbufinfo(a:buf)[0].linecount)
		for p in prop_list(lnum, {'bufnr': a:buf})
			call add(out, [lnum, p.col, p.length, p.type])
		endfor
	endfor
	return out
endfunction

" Waits until @cond is true or two seconds pass, and gives true when it is.
function! s:wait_for(cond) abort
	let start = reltime()
	while reltimefloat(reltime(start)) < 2.0
		if eval(a:cond)
			return 1
		endif
		sleep 20m
	endwhile
	return eval(a:cond)
endfunction

function! s:settle() abort
	sleep 1500m
endfunction

call s:say('a .tgf file')
let s:tgf_file = s:dir .. '/a.tgf'
call writefile(['start => ''a'' | "bc".'], s:tgf_file)
execute 'edit ' .. fnameescape(s:tgf_file)
let s:tgf_buf = bufnr('%')
call s:check(s:wait_for('!empty(s:props(s:tgf_buf))'), 'tokens arrive')
call s:check(index(map(s:props(s:tgf_buf), 'v:val[3]'), 'tgf_hl_string') >= 0,
	\ 'a string literal is tgf_hl_string')
call s:check(prop_type_get('tgf_hl_keyword').highlight ==# 'TgfHighlightKeyword'
	\ && execute('highlight TgfHighlightKeyword') =~# 'links to Keyword'
	\ && execute('highlight TgfHighlightVariable') =~# 'links to Identifier'
	\ && execute('highlight TgfHighlightDelimiter') =~# 'links to Delimiter',
	\ 'the types link to the syntax groups')

call s:say('a JSON file with a non-ASCII key')
let s:json_file = s:dir .. '/b.json'
call writefile(["{\"é\":[1,true]}"], s:json_file)
execute 'edit ' .. fnameescape(s:json_file)
let s:json_buf = bufnr('%')
call s:check(s:wait_for('!empty(s:props(s:json_buf))'), 'tokens arrive')
let s:p = s:props(s:json_buf)
" é is two bytes, so the key with its quotes is bytes 2 to 5 of Vim
call s:check(index(s:p, [1, 2, 4, 'tgf_hl_string']) >= 0, 'the key is col 2, 4 bytes')
call s:check(index(s:p, [1, 10, 4, 'tgf_hl_keyword']) >= 0, 'true is col 10, a keyword')

call s:say('a change that is not saved')
call setline(1, '[null]')
doautocmd TextChanged
call s:check(s:wait_for('index(s:props(s:json_buf), [1, 2, 4, ''tgf_hl_keyword'']) >= 0'),
	\ 'null of the new text is a keyword')
call s:check(index(s:props(s:json_buf), [1, 10, 4, 'tgf_hl_keyword']) < 0,
	\ 'the old tokens are gone')

call s:say('a burst of changes starts one run')
call s:settle()
let s:before = s:runs()
for s:i in range(5)
	call setline(1, '[' .. repeat('1,', s:i) .. 'false]')
	doautocmd TextChanged
	sleep 5m
endfor
call s:settle()
call s:check(s:runs() == s:before + 1, 'one run for five changes: '
	\ .. (s:runs() - s:before))

call s:say('an old run that ends late paints nothing')
call writefile([], s:dir .. '/slow')
call setline(1, '[1,true]')
doautocmd TextChanged
sleep 300m
call setline(1, '[null,false]')
doautocmd TextChanged
call s:settle()
let s:p = s:props(s:json_buf)
call s:check(index(s:p, [1, 7, 5, 'tgf_hl_keyword']) >= 0, 'false of the newer text stays')
call s:check(index(s:p, [1, 4, 4, 'tgf_hl_keyword']) < 0, 'true of the older text is gone')
call s:check(execute('messages') !~# 'tgf_highlight:', 'the stopped run shows no message')

call s:say('the words after -- come after highlight')
let s:val_file = s:dir .. '/e.val'
call writefile(['true'], s:val_file)
execute 'edit ' .. fnameescape(s:val_file)
let s:val_buf = bufnr('%')
call s:check(s:wait_for('index(s:props(s:val_buf), [1, 1, 4, ''tgf_hl_keyword'']) >= 0'),
	\ 'true from the start value is a keyword')
let s:args = readfile(s:dir .. '/args')
call s:check(s:args ==# [s:root .. '/src/format/json/json.tgf', 'highlight',
	\ '-s', 'value', '-i', '-'],
	\ 'the order is <grammar> highlight -s value -i -: ' .. join(s:args))

call s:say('a missing binary gives one message')
let s:bad_file = s:dir .. '/c.bad'
call writefile(['x'], s:bad_file)
execute 'edit ' .. fnameescape(s:bad_file)
sleep 300m
doautocmd TextChanged
sleep 300m
let s:msgs = filter(split(execute('messages'), "\n"),
	\ 'v:val =~# ''tgf_highlight: cannot run /no/such/binary''')
call s:check(len(s:msgs) == 1, 'one message after two runs: ' .. len(s:msgs))

call s:say('an unknown head variant gives a warning and the default tokens')
let s:warning = 'tgf_highlight: The grammar defines no such variant (name=v9)'
let s:known_file = s:dir .. '/f.hv'
call writefile(['@variant v1.', 'abc'], s:known_file)
execute 'edit ' .. fnameescape(s:known_file)
let s:known_buf = bufnr('%')
call s:check(s:wait_for('!empty(s:props(s:known_buf))'), 'the tokens of v1 arrive')
call s:check(execute('messages') !~# 'no such variant',
	\ 'a known variant shows no warning')
let s:unknown_file = s:dir .. '/g.hv'
call writefile(['@variant v9.', 'abc'], s:unknown_file)
execute 'edit ' .. fnameescape(s:unknown_file)
let s:unknown_buf = bufnr('%')
call s:check(s:wait_for('stridx(execute(''messages''), s:warning) >= 0'),
	\ 'the warning is a message')
call s:check(s:wait_for('s:props(s:unknown_buf) ==# s:props(s:known_buf)'),
	\ 'the tokens are the tokens of the default variant')

call s:say('an old run of an unloaded buffer shows nothing in the reloaded buffer')
let s:reload_file = s:dir .. '/h.hvs'
call writefile(['@variant v8.', 'abc'], s:reload_file)
call writefile([], s:dir .. '/slow')
execute 'edit ' .. fnameescape(s:reload_file)
let s:reload_buf = bufnr('%')
sleep 300m
" the old run ends here, and its result waits for the loop after the reload
call system('sleep 1.5')
execute 'bunload! ' .. s:reload_buf
call writefile(['@variant v1.', 'abc'], s:reload_file)
execute 'edit ' .. fnameescape(s:reload_file)
call s:settle()
call s:check(!empty(s:props(s:reload_buf)), 'the reloaded buffer gets its tokens')
call s:check(execute('messages') !~# '(name=v8)',
	\ 'the warning of the old run does not show')

call s:say('a file with no map entry runs nothing')
let s:before = s:runs()
execute 'edit ' .. fnameescape(s:dir .. '/d.txt')
call s:settle()
call s:check(s:runs() == s:before, 'no run for .txt')

call s:check(execute('messages') !~# 'E\d\+:', 'no Vim error')
call delete(s:dir, 'rf')
call s:say(s:failed == 0 ? 'all passed' : s:failed .. ' failed')
if s:failed
	cquit 1
endif
qall!
