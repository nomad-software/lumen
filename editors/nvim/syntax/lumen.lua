-- Syntax highlighting for the Lumen programming language (*.lm).
-- Matches the lexical grammar in docs/spec.md and compiler/src/lexer.lm.

if vim.b.current_syntax then
    return
end

local function syn(cmd)
    vim.cmd("syntax " .. cmd)
end

local function hi_link(from, to)
    vim.api.nvim_set_hl(0, from, { link = to, default = true })
end

-- Case-sensitive keywords and identifiers.
syn("case match")

-- ---------------------------------------------------------------------------
-- Keywords (31 total from docs/spec.md §2.4)
-- ---------------------------------------------------------------------------
syn("keyword lumenKeyword let var const impl pub")
syn("keyword lumenDeclFunc func nextgroup=lumenFuncDef skipwhite")
syn("keyword lumenDeclType struct enum interface type nextgroup=lumenTypeDef skipwhite")
syn("keyword lumenImport import")
syn("keyword lumenConditional if else match")
syn("keyword lumenRepeat while for in")
syn("keyword lumenJump break continue return")
syn("keyword lumenOwnership own inout")
syn("keyword lumenUnsafe unsafe")
syn("keyword lumenConcurrency scope spawn")
syn("keyword lumenInterop extern export")
syn("keyword lumenBoolean true false")
syn("keyword lumenSelf self Self")

-- ---------------------------------------------------------------------------
-- Primitive & Prelude Types / Variants / Built-ins
-- ---------------------------------------------------------------------------
syn("keyword lumenPrimitiveType i8 i16 i32 i64 isize u8 u16 u32 u64 usize f32 f64 bool char str cstr void")
syn("keyword lumenPreludeType Option Result String List Alloc Rc Arena Allocator Atomic Mutex Sender Receiver Send Iterable")
syn("keyword lumenVariant Some None Ok Err")
syn("keyword lumenBuiltin channel cast panic dispose")

-- ---------------------------------------------------------------------------
-- Identifiers, Declarations, Attributes, and Constants
-- ---------------------------------------------------------------------------
syn([[match lumenFuncDef "\<[A-Za-z_][A-Za-z0-9_]*\>" contained]])
syn([[match lumenTypeDef "\<[A-Za-z_][A-Za-z0-9_]*\>" contained]])

-- Attributes: `@layout(C)`, `@test`, `@test(shouldPanic)`, etc.
syn([[match lumenAttribute "@[A-Za-z_][A-Za-z0-9_]*"]])

-- Convention: UPPER_CASE constants (at least 2 chars, starting with uppercase).
syn([[match lumenConstant "\<[A-Z][A-Z0-9_]\+\>"]])

-- Convention: PascalCase user-defined types (at least one lowercase char so UPPER_CASE stays Constant).
syn([[match lumenUserType "\<[A-Z][A-Za-z0-9_]*[a-z][A-Za-z0-9_]*\>"]])

-- Function and method calls: `foo(...)` or generic `foo!(T)(...)`.
-- Note: `syn keyword` rules take precedence over `syn match`, so keywords like `if(...)` remain keywords.
syn([[match lumenFuncCall "\<[a-z_][A-Za-z0-9_]*\ze\s*\%(!(\|(\)"]])

-- ---------------------------------------------------------------------------
-- Operators and Punctuation
-- ---------------------------------------------------------------------------
-- Wrapping arithmetic, arrows, ranges, compound assignments, and `?` propagation.
syn([[match lumenOperator "\%(+\|-\|\*\)%=\?"]])
syn([[match lumenOperator "->\|=>\|\.\."]])
syn([[match lumenOperator "<<=\|>>=\|==\|!=\|<=\|>=\|&&\|||\|+=\|-=\|\*=\|/=\|%=\|&=\||=\|\^="]])
syn([[match lumenOperator "[+\-*/%&|^~<>!?=]"]])
syn([[match lumenGenericBang "!\ze("]])
syn([[match lumenDelimiter "[(){}\[\],;:]"]])

-- ---------------------------------------------------------------------------
-- Literals: Numbers, Characters, Strings, and C Strings
-- ---------------------------------------------------------------------------
-- Numeric type suffixes (highlighted separately as Type inside number/float literals).
syn([[match lumenIntSuffix "[iu]\%(8\|16\|32\|64\|size\)\>" contained]])
syn([[match lumenFloatSuffix "f\%(32\|64\)\>" contained]])

-- Integer literals: hex, binary, decimal with optional `_` separators and integer suffix.
syn([[match lumenNumber "\<0[xX][0-9a-fA-F_]\+\%([iu]\%(8\|16\|32\|64\|size\)\)\?\>" contains=lumenIntSuffix]])
syn([[match lumenNumber "\<0[bB][01_]\+\%([iu]\%(8\|16\|32\|64\|size\)\)\?\>" contains=lumenIntSuffix]])
syn([[match lumenNumber "\<\d[0-9_]*\%([iu]\%(8\|16\|32\|64\|size\)\)\?\>" contains=lumenIntSuffix]])

-- Float literals (carefully avoiding `0..10` range operator).
syn([[match lumenFloat "\<\d[0-9_]*\.\d[0-9_]*\%([eE][+-]\?\d[0-9_]*\)\?\%(f32\|f64\)\?\>" contains=lumenFloatSuffix]])
syn([[match lumenFloat "\<\d[0-9_]*[eE][+-]\?\d[0-9_]*\%(f32\|f64\)\?\>" contains=lumenFloatSuffix]])
syn([[match lumenFloat "\<\d[0-9_]*\%(f32\|f64\)\>" contains=lumenFloatSuffix]])

-- Escapes and compile-time format specifiers inside strings/chars.
syn([[match lumenEscape "\\[nrt\\'\"0]" contained]])
syn([[match lumenEscapeError "\\[^nrt\\'\"0]" contained]])
syn([[match lumenFormatSpec "%[%duxXfscbpv]" contained]])

-- Character literals: `'a'`, `'\n'`, UTF-8 scalar values.
syn([[region lumenChar start=/'/ skip=/\\./ end=/'/ oneline contains=lumenEscape,lumenEscapeError]])

-- String (`str`) and null-terminated C string (`cstr`: `c"..."`) literals.
syn([[region lumenCString start=/\<c"/ skip=/\\./ end=/"/ contains=lumenEscape,lumenEscapeError]])
syn([[region lumenString start=/"/ skip=/\\./ end=/"/ contains=lumenEscape,lumenEscapeError,lumenFormatSpec]])

-- ---------------------------------------------------------------------------
-- Comments (`//` line comments only; Lumen has no block comments)
-- ---------------------------------------------------------------------------
syn("keyword lumenTodo TODO FIXME XXX HACK NOTE BUG SAFETY contained")
syn([[region lumenComment start="//" end="$" contains=lumenTodo,@Spell]])

-- ---------------------------------------------------------------------------
-- Highlight Group Links (standard Neovim / colorscheme-friendly groups)
-- ---------------------------------------------------------------------------
hi_link("lumenKeyword", "Keyword")
hi_link("lumenDeclFunc", "Keyword")
hi_link("lumenDeclType", "Keyword")
hi_link("lumenImport", "Include")
hi_link("lumenConditional", "Conditional")
hi_link("lumenRepeat", "Repeat")
hi_link("lumenJump", "Keyword")
hi_link("lumenOwnership", "StorageClass")
hi_link("lumenUnsafe", "Exception")
hi_link("lumenConcurrency", "Keyword")
hi_link("lumenInterop", "PreProc")
hi_link("lumenBoolean", "Boolean")
hi_link("lumenSelf", "Special")

hi_link("lumenPrimitiveType", "Type")
hi_link("lumenPreludeType", "Type")
hi_link("lumenUserType", "Type")
hi_link("lumenTypeDef", "Type")
hi_link("lumenVariant", "Constant")
hi_link("lumenBuiltin", "Special")

hi_link("lumenFuncDef", "Function")
hi_link("lumenFuncCall", "Function")
hi_link("lumenAttribute", "PreProc")
hi_link("lumenConstant", "Constant")

hi_link("lumenOperator", "Operator")
hi_link("lumenGenericBang", "Operator")
hi_link("lumenDelimiter", "Delimiter")

hi_link("lumenNumber", "Number")
hi_link("lumenFloat", "Float")
hi_link("lumenIntSuffix", "Special")
hi_link("lumenFloatSuffix", "Special")
hi_link("lumenChar", "Character")
hi_link("lumenString", "String")
hi_link("lumenCString", "String")
hi_link("lumenEscape", "SpecialChar")
hi_link("lumenEscapeError", "Error")
hi_link("lumenFormatSpec", "SpecialChar")

hi_link("lumenComment", "Comment")
hi_link("lumenTodo", "Todo")

vim.b.current_syntax = "lumen"
