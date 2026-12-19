" To view the license please visit
" https://github.com/IDNI/parser/blob/main/LICENSE.md

" The Vim 9 side of plugin/tgf_highlight.vim: a job for the command and text
" properties for its tokens.

let s:groups = {
	\ 'keyword': 'Keyword', 'operator': 'Operator', 'string': 'String',
	\ 'comment': 'Comment', 'number': 'Number', 'type': 'Type',
	\ 'variable': 'Identifier', 'delimiter': 'Delimiter',
	\ }

" One group for each token type, linked to a normal syntax group, so a color
" scheme applies. A color scheme clears the links, so ColorScheme calls this.
function! tgf_highlight#links() abort
	for [type, group] in items(s:groups)
		execute 'highlight default link TgfHighlight'
			\ .. toupper(type[0]) .. type[1:] .. ' ' .. group
	endfor
endfunction

call tgf_highlight#links()
" the own group exists also before the syntax groups do
for s:type in keys(s:groups)
	if empty(prop_type_get('tgf_hl_' .. s:type))
		call prop_type_add('tgf_hl_' .. s:type, {'highlight':
			\ 'TgfHighlight' .. toupper(s:type[0]) .. s:type[1:]})
	endif
endfor
unlet s:type

" The state of each buffer: the newest change, its timer, its job, whether a
" message was shown, and the last warning about the text.
let s:state = {}

function! s:get(buf) abort
	if !has_key(s:state, a:buf)
		let s:state[a:buf] = {'gen': 0, 'timer': -1, 'job': v:null,
			\ 'warned': 0, 'text_warning': ''}
	endif
	return s:state[a:buf]
endfunction

function! s:warn_once(buf, msg) abort
	let st = s:get(a:buf)
	if st.warned
		return
	endif
	let st.warned = 1
	echohl WarningMsg
	echomsg 'tgf_highlight: ' .. a:msg
	echohl None
endfunction

" Shows the first line of stderr only when it changes, so a run per key does
" not repeat it.
function! s:warn_text(buf, err) abort
	let st = s:get(a:buf)
	let line = get(filter(copy(a:err), 'v:val =~ ''\S'''), 0, '')
	if !empty(line) && line !=# st.text_warning
		echohl WarningMsg
		echomsg 'tgf_highlight: ' .. line
		echohl None
	endif
	let st.text_warning = line
endfunction

" The command of the map entry for the extension of @buf, or []. The words
" after a '--' word come after `highlight`.
function! tgf_highlight#command(buf) abort
	let name = bufname(a:buf)
	let ext = fnamemodify(name, ':e')
	if empty(name) || empty(ext) || !has_key(g:tgf_highlight_map, ext)
		return []
	endif
	let root = substitute(g:tgf_highlight_parser_root, '/\+$', '', '')
	if empty(root)
		let root = '.'
	endif
	let words = map(copy(g:tgf_highlight_map[ext]),
		\ {_, w -> substitute(w, '{parser}', escape(root, '\&'), 'g')})
	let dashes = index(words, '--')
	if dashes < 0
		return words + ['highlight']
	endif
	if dashes == 0
		return []
	endif
	return words[: dashes - 1] + ['highlight'] + words[dashes + 1 :]
endfunction

function! tgf_highlight#schedule(buf, wait_ms) abort
	if empty(tgf_highlight#command(a:buf))
		return
	endif
	let st = s:get(a:buf)
	let st.gen += 1
	if st.timer != -1
		call timer_stop(st.timer)
	endif
	let gen = st.gen
	let st.timer = timer_start(a:wait_ms,
		\ {-> s:run(a:buf, gen)})
endfunction

" Runs the command now and lets it show a new message.
function! tgf_highlight#refresh(buf) abort
	let st = s:get(a:buf)
	let st.warned = 0
	call tgf_highlight#schedule(a:buf, 0)
endfunction

function! tgf_highlight#forget(buf) abort
	if !has_key(s:state, a:buf)
		return
	endif
	let st = s:state[a:buf]
	if st.timer != -1
		call timer_stop(st.timer)
	endif
	if st.job isnot v:null && job_status(st.job) ==# 'run'
		call job_stop(st.job)
	endif
	call remove(s:state, a:buf)
endfunction

function! s:run(buf, gen) abort
	let st = s:get(a:buf)
	let st.timer = -1
	if st.gen != a:gen || !bufloaded(a:buf)
		return
	endif
	let cmd = tgf_highlight#command(a:buf)
	if empty(cmd)
		return
	endif
	if !executable(cmd[0])
		call s:warn_once(a:buf, 'cannot run ' .. cmd[0])
		return
	endif
	" a newer run replaces the old one, which paints nothing anyway
	if st.job isnot v:null && job_status(st.job) ==# 'run'
		call job_stop(st.job)
	endif
	" the job reads the lines of the buffer, also when it is not saved
	let run = {'buf': a:buf, 'gen': a:gen, 'st': st, 'out': [], 'err': [],
		\ 'exit': v:null, 'closed': 0}
	let st.job = job_start(cmd + ['-i', '-'], {
		\ 'in_io': 'buffer', 'in_buf': a:buf,
		\ 'out_mode': 'nl', 'err_mode': 'nl',
		\ 'out_cb': {_, line -> add(run.out, line)},
		\ 'err_cb': {_, line -> add(run.err, line)},
		\ 'close_cb': {_ -> s:closed(run)},
		\ 'exit_cb': {_, status -> s:exited(run, status)},
		\ })
	if job_status(st.job) ==# 'fail'
		call s:warn_once(a:buf, 'cannot run ' .. cmd[0])
	endif
endfunction

" The exit and the end of the output come in either order, so the run ends
" when both have come.
function! s:exited(run, status) abort
	let a:run.exit = a:status
	call s:finish(a:run)
endfunction

function! s:closed(run) abort
	let a:run.closed = 1
	call s:finish(a:run)
endfunction

function! s:finish(run) abort
	if a:run.exit is v:null || !a:run.closed
		return
	endif
	let buf = a:run.buf
	" an unload drops the state, and a reload starts a new one at gen 1
	if get(s:state, buf, v:null) isnot a:run.st || a:run.st.gen != a:run.gen
		return
	endif
	if a:run.exit != 0
		let why = get(filter(copy(a:run.err), 'v:val =~ ''\S'''), 0, '')
		call s:warn_once(buf, 'the command exited with ' .. a:run.exit
			\ .. (empty(why) ? '' : ': ' .. why))
		return
	endif
	call s:warn_text(buf, a:run.err)
	call s:paint(buf, a:run.out)
endfunction

function! s:paint(buf, lines) abort
	for type in keys(s:groups)
		call prop_remove({'type': 'tgf_hl_' .. type, 'bufnr': a:buf,
			\ 'all': 1})
	endfor
	for line in a:lines
		if line !~# '^{'
			continue
		endif
		try
			let t = json_decode(line)
		catch
			continue
		endtry
		if type(t) != v:t_dict || !has_key(s:groups, get(t, 'type', ''))
			continue
		endif
		" the command counts lines from 0 and bytes from 0, Vim from 1
		try
			call prop_add(t.line + 1, t.col + 1, {
				\ 'type': 'tgf_hl_' .. t.type, 'bufnr': a:buf,
				\ 'length': t.end - t.start})
		catch
			" a token past the end of a line that changed during the run
		endtry
	endfor
endfunction
