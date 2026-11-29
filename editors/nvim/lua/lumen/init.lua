-- Neovim plugin for the Lumen programming language.
-- Provides `lumen lsp` integration, `lumen fmt` formatting, and `:Lumen*` commands.

local lsp = require("lumen.lsp")

local M = {}

---@class LumenLspOpts
---@field enabled? boolean Enable built-in `lumen lsp` auto-attach (default: true)
---@field cmd? string[] Custom LSP command override (default: `{ lumen_bin, "lsp" }`)
---@field on_attach? fun(client: vim.lsp.Client, bufnr: integer)
---@field capabilities? table
---@field silent? boolean Suppress warning when `lumen` binary is not found

---@class LumenOpts
---@field lumen_bin? string Path to `lumen` binary (default: `"lumen"`, falls back to `<root>/lumen`)
---@field std_dir? string Optional `--std-dir` path passed to `lumen lsp`
---@field format_on_save? boolean Run `lumen fmt` automatically before saving `.lm` buffers (default: false)
---@field commands? boolean Register `:LumenFmt`, `:LumenRun`, `:LumenBuild`, `:LumenTest`, `:LumenTestDet`, `:LumenDoc` (default: true)
---@field lsp? LumenLspOpts

local defaults = {
    lumen_bin = nil,
    std_dir = nil,
    format_on_save = false,
    commands = true,
    lsp = {
        enabled = true,
        cmd = nil,
        on_attach = nil,
        capabilities = nil,
        silent = false,
    },
}

M.config = vim.deepcopy(defaults)

--- Resolve the `lumen` binary for a given buffer.
---@param bufnr integer
---@return string
local function get_bin(bufnr)
    local root_dir = lsp.find_root(bufnr)
    return lsp.resolve_bin(root_dir, M.config.lumen_bin) or (M.config.lumen_bin or vim.g.lumen_bin or "lumen")
end

--- Format a Lumen buffer in-place using `lumen fmt` over stdin/stdout.
---@param bufnr? integer
---@return boolean ok
function M.format(bufnr)
    bufnr = bufnr or vim.api.nvim_get_current_buf()
    local bin = get_bin(bufnr)
    if vim.fn.executable(bin) ~= 1 then
        vim.notify("[lumen] `lumen` executable not found: " .. bin, vim.log.levels.ERROR)
        return false
    end

    local lines = vim.api.nvim_buf_get_lines(bufnr, 0, -1, false)
    local input = table.concat(lines, "\n") .. "\n"

    local stdout, stderr, code
    if vim.system then
        local res = vim.system({ bin, "fmt" }, { stdin = input, text = true }):wait()
        stdout = res.stdout or ""
        stderr = res.stderr or ""
        code = res.code
    else
        stdout = vim.fn.system({ bin, "fmt" }, input)
        stderr = stdout
        code = vim.v.shell_error
    end

    if code ~= 0 then
        vim.notify("[lumen fmt] " .. vim.trim(stderr), vim.log.levels.ERROR)
        return false
    end

    local formatted = vim.split(stdout, "\n", { plain = true })
    if #formatted > 0 and formatted[#formatted] == "" then
        table.remove(formatted, #formatted)
    end

    if not vim.deep_equal(lines, formatted) then
        local view = vim.fn.winsaveview()
        vim.api.nvim_buf_set_lines(bufnr, 0, -1, false, formatted)
        vim.fn.winrestview(view)
    end

    return true
end

--- Run a `lumen` subcommand in a bottom split terminal buffer.
---@param args string[]
local function run_in_split(args)
    vim.cmd("botright 14split")
    local buf = vim.api.nvim_create_buf(false, true)
    vim.api.nvim_win_set_buf(0, buf)
    vim.bo[buf].bufhidden = "wipe"
    vim.fn.termopen(args)
end

--- Register user commands for Lumen buffers.
---@param bufnr integer
local function register_buffer_commands(bufnr)
    vim.api.nvim_buf_create_user_command(bufnr, "LumenFmt", function()
        M.format(bufnr)
    end, { desc = "Format current Lumen buffer with `lumen fmt`" })

    vim.api.nvim_buf_create_user_command(bufnr, "LumenRun", function(cmd_opts)
        local file = vim.api.nvim_buf_get_name(bufnr)
        local argv = { get_bin(bufnr), "run", file }
        if cmd_opts.args ~= "" then
            table.insert(argv, "--")
            for _, a in ipairs(cmd_opts.fargs) do
                table.insert(argv, a)
            end
        end
        run_in_split(argv)
    end, { nargs = "*", desc = "Compile and run current Lumen file" })

    vim.api.nvim_buf_create_user_command(bufnr, "LumenBuild", function(cmd_opts)
        local file = vim.api.nvim_buf_get_name(bufnr)
        local argv = { get_bin(bufnr), "build", file }
        for _, a in ipairs(cmd_opts.fargs) do
            table.insert(argv, a)
        end
        run_in_split(argv)
    end, { nargs = "*", desc = "Build current Lumen file (pass --release, -o, etc.)" })

    vim.api.nvim_buf_create_user_command(bufnr, "LumenTest", function(cmd_opts)
        local dir = vim.fs.dirname(vim.api.nvim_buf_get_name(bufnr))
        local argv = { get_bin(bufnr), "test", dir }
        for _, a in ipairs(cmd_opts.fargs) do
            table.insert(argv, a)
        end
        run_in_split(argv)
    end, { nargs = "*", desc = "Run Lumen unit tests in current file's directory" })

    vim.api.nvim_buf_create_user_command(bufnr, "LumenTestDet", function(cmd_opts)
        local dir = vim.fs.dirname(vim.api.nvim_buf_get_name(bufnr))
        local argv = { get_bin(bufnr), "test", "--deterministic" }
        if cmd_opts.args ~= "" then
            table.insert(argv, "--seed")
            table.insert(argv, cmd_opts.fargs[1])
        end
        table.insert(argv, dir)
        run_in_split(argv)
    end, { nargs = "?", desc = "Run deterministic concurrency tests (optional seed)" })

    vim.api.nvim_buf_create_user_command(bufnr, "LumenDoc", function(cmd_opts)
        local file = vim.api.nvim_buf_get_name(bufnr)
        local argv = { get_bin(bufnr), "doc", file }
        if cmd_opts.args ~= "" then
            table.insert(argv, "-o")
            table.insert(argv, cmd_opts.fargs[1])
        end
        run_in_split(argv)
    end, { nargs = "?", desc = "Generate Lumen documentation (optional output dir)" })
end

--- Attach plugin features (LSP, commands, format-on-save) to a Lumen buffer.
---@param bufnr integer
local function on_lumen_filetype(bufnr)
    if M.config.commands then
        register_buffer_commands(bufnr)
    end

    if M.config.lsp and M.config.lsp.enabled then
        lsp.attach(bufnr, {
            lumen_bin = M.config.lumen_bin,
            std_dir = M.config.std_dir,
            cmd = M.config.lsp.cmd,
            on_attach = M.config.lsp.on_attach,
            capabilities = M.config.lsp.capabilities,
            silent = M.config.lsp.silent,
        })
    end
end

--- Configure the Lumen Neovim plugin.
---@param opts? LumenOpts
function M.setup(opts)
    M.config = vim.tbl_deep_extend("force", vim.deepcopy(defaults), opts or {})

    if M.config.lumen_bin then
        vim.g.lumen_bin = M.config.lumen_bin
    end

    local group = vim.api.nvim_create_augroup("LumenNvim", { clear = true })

    vim.api.nvim_create_autocmd("FileType", {
        group = group,
        pattern = "lumen",
        callback = function(ev)
            on_lumen_filetype(ev.buf)
        end,
    })

    if M.config.format_on_save then
        vim.api.nvim_create_autocmd("BufWritePre", {
            group = group,
            pattern = "*.lm",
            callback = function(ev)
                M.format(ev.buf)
            end,
        })
    end

    -- Also attach immediately to any already-open Lumen buffers.
    for _, bufnr in ipairs(vim.api.nvim_list_bufs()) do
        if vim.api.nvim_buf_is_loaded(bufnr) and vim.bo[bufnr].filetype == "lumen" then
            on_lumen_filetype(bufnr)
        end
    end
end

return M
