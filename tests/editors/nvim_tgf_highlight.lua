-- To view the license please visit
-- https://github.com/IDNI/parser/blob/main/LICENSE.md

-- Runs editors/vim with Neovim and the real tgf binary, with no UI:
--   TGF_HIGHLIGHT_TGF=<tgf> TGF_HIGHLIGHT_ROOT=<parser root> \
--     nvim --headless --clean -l tests/editors/nvim_tgf_highlight.lua
-- It prints a line for each check and exits with 1 when one fails.

-- a changed buffer stays loaded when the test edits the next file
vim.o.hidden = true
local tgf = os.getenv('TGF_HIGHLIGHT_TGF') or ''
local root = os.getenv('TGF_HIGHLIGHT_ROOT') or ''
local failed = 0
local dir = vim.fn.tempname()
vim.fn.mkdir(dir, 'p')

local function say(text)
	io.stdout:write(text, '\n')
end

local function check(ok, what)
	say((ok and '  PASS: ' or '  FAIL: ') .. what)
	if not ok then failed = failed + 1 end
end

-- A wrapper of tgf that counts its runs and, once, waits before it runs.
local wrapper = dir .. '/tgf_wrapper'
local q = vim.fn.shellescape
vim.fn.writefile({ '#!/bin/sh',
	'echo run >> ' .. q(dir .. '/count'),
	'if [ -f ' .. q(dir .. '/slow') .. ' ]; then',
	'  rm -f ' .. q(dir .. '/slow') .. '; sleep 1',
	'fi',
	'exec ' .. q(tgf) .. ' "$@"' }, wrapper)
vim.fn.setfperm(wrapper, 'rwx------')

-- A wrapper of tgf that writes its arguments, one on each line.
local args_wrapper = dir .. '/tgf_args'
vim.fn.writefile({ '#!/bin/sh',
	[[printf '%s\n' "$@" > ]] .. q(dir .. '/args'),
	'exec ' .. q(tgf) .. ' "$@"' }, args_wrapper)
vim.fn.setfperm(args_wrapper, 'rwx------')

vim.g.tgf_highlight_parser_root = root
vim.g.tgf_highlight_delay_ms = 50
vim.g.tgf_highlight_map = {
	tgf = { tgf, '{parser}/src/format/tgf/tgf.tgf' },
	json = { wrapper, '{parser}/src/format/json/json.tgf' },
	bad = { '/no/such/binary' },
	val = { args_wrapper, '{parser}/src/format/json/json.tgf', '--',
		'-s', 'value' },
	hv = { tgf, '{parser}/tests/editors/head_variant.tgf' },
	hvs = { wrapper, '{parser}/tests/editors/head_variant.tgf' },
}
vim.opt.runtimepath:prepend(root .. '/editors/vim')
vim.cmd('runtime plugin/tgf_highlight.vim')

local function runs()
	local f = dir .. '/count'
	return vim.fn.filereadable(f) == 1 and #vim.fn.readfile(f) or 0
end

-- The extmarks of the buffer, as { row, col, length, group }, from 0.
local function marks(buf)
	local ns = vim.api.nvim_get_namespaces().tgf_highlight
	local out = {}
	if not ns then return out end
	for _, m in ipairs(vim.api.nvim_buf_get_extmarks(buf, ns, 0, -1,
		{ details = true })) do
		local d = m[4]
		out[#out + 1] = { m[2], m[3], d.end_col - m[3], d.hl_group }
	end
	return out
end

local function has(list, item)
	for _, v in ipairs(list) do
		if vim.deep_equal(v, item) then return true end
	end
	return false
end

-- Runs the event loop until cond is true or two seconds pass.
local function wait_for(cond)
	return vim.wait(2000, cond, 20)
end

local function settle()
	vim.wait(1500, function() return false end, 20)
end

local function sleep(ms)
	vim.wait(ms, function() return false end, 5)
end

local function edit(path)
	vim.cmd('edit ' .. vim.fn.fnameescape(path))
	return vim.api.nvim_get_current_buf()
end

local function change(text)
	vim.api.nvim_buf_set_lines(0, 0, -1, false, { text })
	vim.cmd('doautocmd TextChanged')
end

local function messages()
	return vim.api.nvim_exec2('messages', { output = true }).output
end

local function links_to(group, target)
	return vim.api.nvim_get_hl(0, { name = group }).link == target
end

say('a .tgf file')
local tgf_file = dir .. '/a.tgf'
vim.fn.writefile({ [[start => 'a' | "bc".]] }, tgf_file)
local tgf_buf = edit(tgf_file)
check(wait_for(function() return #marks(tgf_buf) > 0 end), 'tokens arrive')
local found = false
for _, m in ipairs(marks(tgf_buf)) do
	if m[4] == 'TgfHighlightString' then found = true end
end
check(found, 'a string literal is TgfHighlightString')
check(links_to('TgfHighlightKeyword', 'Keyword')
	and links_to('TgfHighlightVariable', 'Identifier')
	and links_to('TgfHighlightDelimiter', 'Delimiter'),
	'the types link to the syntax groups')

say('a JSON file with a non-ASCII key')
local json_file = dir .. '/b.json'
vim.fn.writefile({ '{"é":[1,true]}' }, json_file)
local json_buf = edit(json_file)
check(wait_for(function() return #marks(json_buf) > 0 end), 'tokens arrive')
local p = marks(json_buf)
-- é is two bytes, so the key with its quotes is bytes 1 to 4
check(has(p, { 0, 1, 4, 'TgfHighlightString' }), 'the key is col 1, 4 bytes')
check(has(p, { 0, 9, 4, 'TgfHighlightKeyword' }), 'true is col 9, a keyword')

say('a change that is not saved')
change('[null]')
check(wait_for(function()
	return has(marks(json_buf), { 0, 1, 4, 'TgfHighlightKeyword' })
end), 'null of the new text is a keyword')
check(not has(marks(json_buf), { 0, 9, 4, 'TgfHighlightKeyword' }),
	'the old tokens are gone')
check(vim.bo[json_buf].modified, 'the buffer is not saved')

say('a burst of changes starts one run')
settle()
local before = runs()
for i = 0, 4 do
	change('[' .. string.rep('1,', i) .. 'false]')
	sleep(5)
end
settle()
check(runs() == before + 1, 'one run for five changes: ' .. (runs() - before))

say('an old run that ends late paints nothing')
vim.fn.writefile({}, dir .. '/slow')
change('[1,true]')
sleep(300)
change('[null,false]')
settle()
p = marks(json_buf)
check(has(p, { 0, 6, 5, 'TgfHighlightKeyword' }), 'false of the newer text stays')
check(not has(p, { 0, 3, 4, 'TgfHighlightKeyword' }), 'true of the older text is gone')
check(not messages():find('tgf_highlight:', 1, true),
	'the stopped run shows no message')

say('the words after -- come after highlight')
local val_file = dir .. '/e.val'
vim.fn.writefile({ 'true' }, val_file)
local val_buf = edit(val_file)
check(wait_for(function()
	return has(marks(val_buf), { 0, 0, 4, 'TgfHighlightKeyword' })
end), 'true from the start value is a keyword')
local args = vim.fn.readfile(dir .. '/args')
check(vim.deep_equal(args, { root .. '/src/format/json/json.tgf', 'highlight',
	'-s', 'value', '-i', '-' }),
	'the order is <grammar> highlight -s value -i -: ' .. table.concat(args, ' '))

say('a missing binary gives one message')
local bad_file = dir .. '/c.bad'
vim.fn.writefile({ 'x' }, bad_file)
edit(bad_file)
sleep(300)
vim.cmd('doautocmd TextChanged')
sleep(300)
local count = 0
for line in vim.gsplit(messages(), '\n', { plain = true }) do
	if line:find('tgf_highlight: cannot run /no/such/binary', 1, true) then
		count = count + 1
	end
end
check(count == 1, 'one message after two runs: ' .. count)

say('an unknown head variant gives a warning and the default tokens')
local warning = 'tgf_highlight: The grammar defines no such variant (name=v9)'
local known_file = dir .. '/f.hv'
vim.fn.writefile({ '@variant v1.', 'abc' }, known_file)
local known_buf = edit(known_file)
check(wait_for(function() return #marks(known_buf) > 0 end),
	'the tokens of v1 arrive')
check(not messages():find('no such variant', 1, true),
	'a known variant shows no warning')
local unknown_file = dir .. '/g.hv'
vim.fn.writefile({ '@variant v9.', 'abc' }, unknown_file)
local unknown_buf = edit(unknown_file)
check(wait_for(function()
	return messages():find(warning, 1, true) ~= nil
end), 'the warning is a message')
check(wait_for(function()
	return vim.deep_equal(marks(unknown_buf), marks(known_buf))
end), 'the tokens are the tokens of the default variant')

say('an old run of an unloaded buffer shows nothing in the reloaded buffer')
local reload_file = dir .. '/h.hvs'
vim.fn.writefile({ '@variant v8.', 'abc' }, reload_file)
vim.fn.writefile({}, dir .. '/slow')
local reload_buf = edit(reload_file)
sleep(300)
-- the old run ends here, and its result waits for the loop after the reload
vim.uv.sleep(1500)
vim.cmd('bunload! ' .. reload_buf)
vim.fn.writefile({ '@variant v1.', 'abc' }, reload_file)
reload_buf = edit(reload_file)
settle()
check(#marks(reload_buf) > 0, 'the reloaded buffer gets its tokens')
check(not messages():find('(name=v8)', 1, true),
	'the warning of the old run does not show')

say('a file with no map entry runs nothing')
before = runs()
edit(dir .. '/d.txt')
settle()
check(runs() == before, 'no run for .txt')

check(not messages():find('E%d+:') and vim.v.errmsg == '',
	'no Neovim error')
vim.fn.delete(dir, 'rf')
say(failed == 0 and 'all passed' or (failed .. ' failed'))
if failed > 0 then vim.cmd('cquit 1') end
vim.cmd('qall!')
