-- Indentation setup for Lumen (*.lm).
if vim.b.did_indent then
    return
end
vim.b.did_indent = 1

vim.bo.indentexpr = "v:lua.require'lumen.indent'.get_indent(v:lnum)"
vim.bo.indentkeys = "0{,0},0),0],!^F,o,O,e"

vim.b.undo_indent = "setlocal indentexpr< indentkeys<"
