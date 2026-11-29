-- Built-in Neovim LSP client setup for `lumen lsp` (no nvim-lspconfig required).
local M = {}

local ROOT_MARKERS = { "lumen.toml", "mod.lm", "Makefile", ".git" }

--- Find the best project root directory for a Lumen buffer.
---@param bufnr integer
---@return string
function M.find_root(bufnr)
    local name = vim.api.nvim_buf_get_name(bufnr)
    if name == "" then
        return vim.fn.getcwd()
    end

    local start_dir = vim.fs.dirname(name)
    if vim.fs.root then
        local root = vim.fs.root(bufnr, ROOT_MARKERS)
        if root then
            return root
        end
    else
        local found = vim.fs.find(ROOT_MARKERS, { path = start_dir, upward = true })[1]
        if found then
            return vim.fs.dirname(found)
        end
    end

    return start_dir
end

--- Resolve the `lumen` binary path, checking configured binary, `$PATH`, or `<root>/lumen`.
---@param root_dir string
---@param configured_bin string|nil
---@return string|nil
function M.resolve_bin(root_dir, configured_bin)
    local candidate = configured_bin or vim.g.lumen_bin or "lumen"
    if vim.fn.executable(candidate) == 1 then
        return candidate
    end

    local local_bin = root_dir .. "/lumen"
    if vim.fn.executable(local_bin) == 1 then
        return local_bin
    end

    return nil
end

--- Start or attach the `lumen lsp` client to `bufnr`.
---@param bufnr integer
---@param opts table|nil
---@return integer|nil client_id
function M.attach(bufnr, opts)
    opts = opts or {}
    local root_dir = M.find_root(bufnr)

    local cmd = opts.cmd
    if not cmd then
        local bin = M.resolve_bin(root_dir, opts.lumen_bin)
        if not bin then
            if not opts.silent then
                vim.notify(
                    "[lumen] Could not find `lumen` binary in $PATH or project root. "
                        .. "Set `lumen_bin` in require('lumen').setup({ lumen_bin = '/path/to/lumen' }).",
                    vim.log.levels.WARN
                )
            end
            return nil
        end
        cmd = { bin, "lsp" }
        if opts.std_dir then
            table.insert(cmd, "--std-dir")
            table.insert(cmd, opts.std_dir)
        end
    end

    return vim.lsp.start({
        name = "lumen_lsp",
        cmd = cmd,
        root_dir = root_dir,
        on_attach = opts.on_attach,
        capabilities = opts.capabilities,
    }, { bufnr = bufnr })
end

return M
