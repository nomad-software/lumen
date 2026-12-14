# Lumen for Neovim

Pure-Lua Neovim support for the **Lumen** programming language (`*.lm`), including filetype detection, syntax highlighting, 4-space indentation, quickfix compiler integration, `lumen fmt` formatting, and built-in `lumen lsp` Language Server support.

## Features

- **Filetype detection** ([ftdetect/lumen.lua](ftdetect/lumen.lua)) — Automatically sets `filetype=lumen` for `*.lm` files.
- **Syntax highlighting** ([syntax/lumen.lua](syntax/lumen.lua)) — Covers all 31 Lumen keywords, primitive and prelude types (`Option`, `Result`, `List`, `String`, `Alloc`, `Rc`, `Arena`, `Atomic`, `Mutex`, `Send`, `Iterable`, etc.), `@attributes`, wrapping operators (`+%`, `-%`, `*%`), `c"..."` C strings, escape sequences, compile-time `printf` format specifiers (`%d`, `%u`, `%x`, `%f`, `%s`, `%c`, `%b`, `%p`, `%v`, `%%`), numeric suffixes (`i8`–`usize`, `f32`/`f64`), and `//` comments.
- **Canonical buffer settings** ([ftplugin/lumen.lua](ftplugin/lumen.lua)) — 4-space indentation (matching `lumen fmt`), `// %s` comments, `formatprg` (`gq`), and `makeprg`/`errorformat` for `:make` + quickfix (`:copen`).
- **Smart indentation** ([indent/lumen.lua](indent/lumen.lua), [lua/lumen/indent.lua](lua/lumen/indent.lua)) — Brace/bracket/paren-aware 4-space indentation that ignores delimiters inside comments and string literals.
- **Built-in LSP integration** ([lua/lumen/lsp.lua](lua/lumen/lsp.lua)) — Connects Neovim's native LSP client to `lumen lsp` (diagnostics, hover, completion, signature help, go-to-definition, references, implementation, rename, document symbols, formatting) with zero external dependencies.
- **Toolchain commands** ([lua/lumen/init.lua](lua/lumen/init.lua)) — `:LumenFmt`, `:LumenRun`, `:LumenBuild`, `:LumenTest`, `:LumenTestDet`, and `:LumenDoc`.

## Requirements

- **Neovim 0.9+** (tested on Neovim 0.12)
- The `lumen` compiler binary in your `$PATH`, in your project root (`./lumen`), or configured via `lumen_bin`

## Installation

### Try It Immediately (No Config Changes)

From the root of the Lumen repository:

```bash
nvim --cmd "set rtp+=./editors/nvim" \
     --cmd "lua require('lumen').setup()" \
     examples/01_hello.lm
```

### [lazy.nvim](https://github.com/folke/lazy.nvim)

Point `dir` at your local checkout of `editors/nvim`:

```lua
{
    dir = "/path/to/lumen/editors/nvim",
    name = "lumen.nvim",
    ft = "lumen",
    config = function()
        require("lumen").setup({
            -- Optional: override if `lumen` is not in $PATH or project root
            -- lumen_bin = "/path/to/lumen/lumen",
            format_on_save = true,
        })
    end,
}
```

### Native Neovim Packages (`packpath`)

Symlink `editors/nvim` into Neovim's package directory:

```bash
mkdir -p ~/.local/share/nvim/site/pack/lumen/start
ln -s /path/to/lumen/editors/nvim ~/.local/share/nvim/site/pack/lumen/start/lumen.nvim
```

Filetype detection, syntax highlighting, buffer options, and indentation work automatically without any extra setup. To also enable `lumen lsp`, `:Lumen*` commands, and optional format-on-save, add to your `init.lua`:

```lua
require("lumen").setup()
```

### Manual `runtimepath` (`init.lua`)

```lua
vim.opt.rtp:append("/path/to/lumen/editors/nvim")
require("lumen").setup()
```

## Configuration

All options passed to `require("lumen").setup(opts)` are optional. Defaults are shown below:

```lua
require("lumen").setup({
    -- Path to the `lumen` executable.
    -- When nil, searches `$PATH` for `lumen`, then `<project-root>/lumen`.
    lumen_bin = nil,

    -- Optional `--std-dir <dir>` argument forwarded to `lumen lsp`.
    std_dir = nil,

    -- Automatically run `lumen fmt` on `*.lm` files before saving.
    format_on_save = false,

    -- Register buffer-local `:Lumen*` commands in Lumen buffers.
    commands = true,

    -- Built-in `lumen lsp` integration.
    lsp = {
        enabled = true,
        cmd = nil,          -- Override command, e.g. { "/custom/lumen", "lsp" }
        on_attach = nil,    -- function(client, bufnr) ... end
        capabilities = nil, -- e.g. require("cmp_nvim_lsp").default_capabilities()
        silent = false,     -- Suppress warning if `lumen` binary isn't found
    },
})
```

### Example with LSP Keymaps

```lua
require("lumen").setup({
    format_on_save = true,
    lsp = {
        on_attach = function(_, bufnr)
            local map = function(lhs, rhs, desc)
                vim.keymap.set("n", lhs, rhs, { buffer = bufnr, desc = desc })
            end
            map("gd", vim.lsp.buf.definition, "Lumen: Go to definition")
            map("K", vim.lsp.buf.hover, "Lumen: Hover documentation")
            map("<leader>ds", vim.lsp.buf.document_symbol, "Lumen: Document symbols")
            map("<leader>f", function() require("lumen").format(bufnr) end, "Lumen: Format buffer")
            map("[d", vim.diagnostic.goto_prev, "Previous diagnostic")
            map("]d", vim.diagnostic.goto_next, "Next diagnostic")
        end,
    },
})
```

## Commands & Workflows

Once `require("lumen").setup()` is called, the following buffer-local commands are available in `.lm` files:

| Command | Description |
|---|---|
| `:LumenFmt` | Format the current buffer in-place using `lumen fmt` |
| `:LumenRun [args...]` | Compile and run the current file in a split terminal (args forwarded after `--`) |
| `:LumenBuild [flags...]` | Build the current file (e.g. `:LumenBuild --release -o app`) |
| `:LumenTest [flags...]` | Run `lumen test` on the current file's directory (e.g. `:LumenTest --filter foo`) |
| `:LumenTestDet [seed]` | Run `lumen test --deterministic` (optionally with a seed, e.g. `:LumenTestDet 42`) |
| `:LumenDoc [out_dir]` | Generate HTML & Markdown documentation with `lumen doc` |

### Built-in Vim Features

- **Quickfix builds:** Run `:make` to compile the current file with `lumen build %` and jump directly to compiler errors with `:copen`, `:cn`, and `:cp`.
- **Commenting:** `gc` (built-in in Neovim 0.10+) comments/uncomments lines with `// `.
- **Manual formatting:** Use `gggqG` to format with `formatprg` (`lumen fmt`) even without calling `setup()`.

## Directory Layout

```text
editors/nvim/
├── README.md            # This guide
├── ftdetect/lumen.lua   # *.lm -> filetype=lumen
├── ftplugin/lumen.lua   # Indentation, comments, makeprg, errorformat, formatprg
├── indent/lumen.lua     # Connects indentexpr to lua/lumen/indent.lua
├── syntax/lumen.lua     # Full syntax highlighting rules & highlight links
└── lua/lumen/
    ├── init.lua         # setup(), formatting, and :Lumen* commands
    ├── indent.lua       # Comment- & string-aware Lua indenter
    └── lsp.lua          # Native vim.lsp integration for `lumen lsp`
```
