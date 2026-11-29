-- Lua indentexpr for Lumen (*.lm).
local M = {}

--- Strip string/char literals and `//` line comments so brackets inside them
--- do not affect indentation calculations.
---@param line string
---@return string
local function strip_strings_and_comments(line)
    local out = {}
    local i = 1
    local len = #line
    local in_quote = nil

    while i <= len do
        local ch = line:sub(i, i)
        if in_quote then
            if ch == "\\" and i < len then
                i = i + 2
            elseif ch == in_quote then
                in_quote = nil
                i = i + 1
            else
                i = i + 1
            end
        else
            if ch == "/" and line:sub(i + 1, i + 1) == "/" then
                break
            elseif ch == '"' or ch == "'" then
                in_quote = ch
                i = i + 1
            else
                out[#out + 1] = ch
                i = i + 1
            end
        end
    end

    return table.concat(out)
end

--- Compute indentation width in spaces for line `lnum`.
---@param lnum integer
---@return integer
function M.get_indent(lnum)
    if lnum <= 1 then
        return 0
    end

    local prev_lnum = vim.fn.prevnonblank(lnum - 1)
    if prev_lnum == 0 then
        return 0
    end

    local sw = vim.fn.shiftwidth()
    local prev_line = strip_strings_and_comments(vim.fn.getline(prev_lnum))
    local curr_line = strip_strings_and_comments(vim.fn.getline(lnum))

    local ind = vim.fn.indent(prev_lnum)

    -- Count net unmatched opening delimiters on the previous non-blank line.
    local open_delta = 0
    for ch in prev_line:gmatch("[%(%)%[%]%{%}]") do
        if ch == "{" or ch == "(" or ch == "[" then
            open_delta = open_delta + 1
        elseif ch == "}" or ch == ")" or ch == "]" then
            open_delta = open_delta - 1
        end
    end

    -- Ignore leading closing delimiters on the previous line because they already
    -- dedented that line itself.
    local prev_leading_closes = 0
    for ch in (prev_line:match("^%s*([%)%]%}]+)") or ""):gmatch(".") do
        if ch then
            prev_leading_closes = prev_leading_closes + 1
        end
    end
    local effective_open = open_delta + prev_leading_closes
    if effective_open > 0 then
        ind = ind + sw
    end

    -- Dedent current line if it starts with a closing delimiter (`}`, `)`, `]`).
    if curr_line:match("^%s*[%)%]%}]") then
        ind = ind - sw
    end

    if ind < 0 then
        return 0
    end
    return ind
end

return M
