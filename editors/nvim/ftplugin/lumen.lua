-- Buffer-local filetype settings for Lumen (*.lm).
if vim.b.did_ftplugin then
    return
end
vim.b.did_ftplugin = 1

-- Canonical formatting style (matches `lumen fmt`): 4 spaces, no tabs.
vim.bo.expandtab = true
vim.bo.shiftwidth = 4
vim.bo.tabstop = 4
vim.bo.softtabstop = 4

-- Lumen only supports `//` line comments (no block comments).
vim.bo.commentstring = "// %s"
vim.bo.comments = ":///,://"

-- Auto-wrap comments and continue `//` on <CR> / `o` / `O`.
vim.opt_local.formatoptions:remove("t")
vim.opt_local.formatoptions:append("croqlj")

-- File suffixes and path handling for `gf` on module imports.
vim.bo.suffixesadd = ".lm"
vim.bo.include = [[^\s*import\s\+]]

-- Compiler / quickfix integration (`:make` builds current file, `gq` formats via `lumen fmt`).
local lumen_bin = vim.g.lumen_bin or "lumen"
vim.bo.makeprg = lumen_bin .. " build %"
vim.bo.formatprg = lumen_bin .. " fmt"
vim.bo.errorformat = table.concat({
    "%f:%l:%c: %trror: %m",
    "%f:%l:%c: %tarning: %m",
    "%f:%l:%c: %tote: %m",
    "%f: %trror: %m",
    "%-G%.%#",
}, ",")

-- Cleanly revert buffer-local changes if filetype is switched away from `lumen`.
vim.b.undo_ftplugin = table.concat({
    "setlocal expandtab< shiftwidth< tabstop< softtabstop<",
    "commentstring< comments< formatoptions< suffixesadd< include<",
    "makeprg< formatprg< errorformat<",
}, " ")
