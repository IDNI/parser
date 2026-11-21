-- To view the license please visit
-- https://github.com/IDNI/parser/blob/main/LICENSE.md

-- The Neovim side of plugin/tgf_highlight.vim: vim.system for the command and
-- extmarks for its tokens. It needs Neovim 0.10 or later for vim.system.

local M = {}

local ns = vim.api.nvim_create_namespace('tgf_highlight')
local uv = vim.uv or vim.loop

local groups = {
	keyword = 'Keyword', operator = 'Operator', string = 'String',
	comment = 'Comment', number = 'Number', type = 'Type',
	variable = 'Identifier', delimiter = 'Delimiter',
}

-- The own group of each token type, for example TgfHighlightKeyword.
local own = {}
for t, _ in pairs(groups) do
	own[t] = 'TgfHighlight' .. t:sub(1, 1):upper() .. t:sub(2)
end

-- A color scheme clears the links, so ColorScheme calls this again.
local function define_links()
	for t, group in pairs(groups) do
		vim.api.nvim_set_hl(0, own[t], { link = group, default = true })
	end
end

-- The state of each buffer: the newest change, its timer, its process,
-- whether a message was shown, and the last warning about the text.
local state = {}

local function get(buf)
	local st = state[buf]
	if not st then
		st = { gen = 0, timer = nil, proc = nil, warned = false,
			text_warning = nil }
		state[buf] = st
	end
	return st
end

local function warn_once(buf, msg)
	local st = get(buf)
	if st.warned then return end
	st.warned = true
	vim.notify('tgf_highlight: ' .. msg, vim.log.levels.WARN)
end

-- Shows the first line of stderr only when it changes, so a run per key does
-- not repeat it.
local function warn_text(buf, stderr)
	local st = get(buf)
	local line = (stderr or ''):match('[^\n]*%S[^\n]*')
	if line and line ~= st.text_warning then
		vim.notify('tgf_highlight: ' .. line, vim.log.levels.WARN)
	end
	st.text_warning = line
end

-- The command of the map entry for the extension of buf, or nil. The words
-- after a '--' word come after `highlight`.
function M.command(buf)
	local name = vim.api.nvim_buf_get_name(buf)
	local ext = vim.fn.fnamemodify(name, ':e')
	local entry = (vim.g.tgf_highlight_map or {})[ext]
	if name == '' or ext == '' or type(entry) ~= 'table' then return nil end
	local root = (vim.g.tgf_highlight_parser_root or ''):gsub('/+$', '')
	if root == '' then root = '.' end
	local cmd = {}
	local after = false
	for _, w in ipairs(entry) do
		if w == '--' and not after then
			if #cmd == 0 then return nil end
			cmd[#cmd + 1] = 'highlight'
			after = true
		else
			-- a function as the replacement keeps a % in the path as it is
			cmd[#cmd + 1] = (w:gsub('{parser}', function() return root end))
		end
	end
	if #cmd == 0 then return nil end
	if not after then cmd[#cmd + 1] = 'highlight' end
	return cmd
end

local function paint(buf, stdout)
	if not vim.api.nvim_buf_is_valid(buf) then return end
	vim.api.nvim_buf_clear_namespace(buf, ns, 0, -1)
	for line in vim.gsplit(stdout, '\n', { plain = true }) do
		if line:sub(1, 1) == '{' then
			local ok, t = pcall(vim.json.decode, line)
			if ok and type(t) == 'table' and own[t.type] then
				-- the command and the extmarks both count lines from 0 and bytes
				pcall(vim.api.nvim_buf_set_extmark, buf, ns, t.line, t.col, {
					end_col = t.col + (t['end'] - t.start),
					hl_group = own[t.type],
				})
			end
		end
	end
end

local function run(buf, gen)
	local st = get(buf)
	if st.gen ~= gen or not vim.api.nvim_buf_is_loaded(buf) then return end
	local cmd = M.command(buf)
	if not cmd then return end
	if vim.fn.executable(cmd[1]) ~= 1 then
		warn_once(buf, 'cannot run ' .. cmd[1])
		return
	end
	-- a newer run replaces the old one, which paints nothing anyway
	if st.proc then pcall(function() st.proc:kill(15) end) end
	-- the process reads the lines of the buffer, also when it is not saved
	local text = table.concat(vim.api.nvim_buf_get_lines(buf, 0, -1, false),
		'\n')
	if vim.bo[buf].eol then text = text .. '\n' end
	vim.list_extend(cmd, { '-i', '-' })
	local ok, proc = pcall(vim.system, cmd, { stdin = text, text = true },
		function(res)
			vim.schedule(function()
				-- an unload drops st, and a reload starts a new state at gen 1
				if state[buf] ~= st or st.gen ~= gen then return end
				st.proc = nil
				if res.code ~= 0 then
					local why = (res.stderr or ''):match('[^\n]*%S[^\n]*') or ''
					warn_once(buf, 'the command exited with ' .. res.code
						.. (why ~= '' and (': ' .. why) or ''))
					return
				end
				warn_text(buf, res.stderr)
				paint(buf, res.stdout or '')
			end)
		end)
	if not ok then
		warn_once(buf, 'cannot run ' .. cmd[1] .. ': ' .. tostring(proc))
		return
	end
	st.proc = proc
end

-- Waits wait_ms, so a fast typist starts one process and not one per key.
function M.schedule(buf, wait_ms)
	if not M.command(buf) then return end
	local st = get(buf)
	st.gen = st.gen + 1
	local gen = st.gen
	if st.timer then
		st.timer:stop()
		st.timer:close()
		st.timer = nil
	end
	local timer = uv.new_timer()
	st.timer = timer
	timer:start(wait_ms, 0, vim.schedule_wrap(function()
		if not timer:is_closing() then timer:close() end
		if st.timer == timer then st.timer = nil end
		run(buf, gen)
	end))
end

function M.forget(buf)
	local st = state[buf]
	if not st then return end
	if st.timer then
		st.timer:stop()
		st.timer:close()
	end
	if st.proc then pcall(function() st.proc:kill(15) end) end
	state[buf] = nil
end

-- Runs the command now and lets it show a new message.
function M.refresh()
	local buf = vim.api.nvim_get_current_buf()
	get(buf).warned = false
	M.schedule(buf, 0)
end

function M.setup()
	define_links()
	local group = vim.api.nvim_create_augroup('tgf_highlight', { clear = true })
	vim.api.nvim_create_autocmd({ 'BufReadPost', 'BufNewFile', 'BufFilePost' }, {
		group = group,
		callback = function(ev) M.schedule(ev.buf, 0) end,
	})
	vim.api.nvim_create_autocmd({ 'TextChanged', 'TextChangedI', 'TextChangedP' }, {
		group = group,
		callback = function(ev)
			M.schedule(ev.buf, vim.g.tgf_highlight_delay_ms or 300)
		end,
	})
	vim.api.nvim_create_autocmd('BufUnload', {
		group = group,
		callback = function(ev) M.forget(ev.buf) end,
	})
	vim.api.nvim_create_autocmd('ColorScheme', {
		group = group,
		callback = define_links,
	})
end

return M
