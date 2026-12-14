# Lumen Roadmap & TODO

## Compiler & Codegen

- [ ] **Implement `%v` (`fmt.Format`) codegen end-to-end:** `sema.lm` accepts `%v` for types conforming to `fmt.Format`, but `ir.lm` skips generic `Format.format!(W: Writer)` methods and `codegen_c.lm` (`emitFmtBuiltin`) falls back to emitting `""`. Wire monomorphization and emission for `%v` and add pass/fail tests.
- [ ] **Escape non-`@layout(C)` struct field names in C11 codegen:** `codegen_c.lm` emits struct field names verbatim, which can collide with C11 keywords or POSIX macros (e.g., `short`, `long`, `double`, `default`, `errno`). Prefix non-`@layout(C)` struct field identifiers in generated C while preserving `@layout(C)` field names for C ABI interop.
- [ ] **Deduplicate large copy-pasted dispatch blocks in `sema.lm`:** Consolidate the duplicated enum variant constructor paths (`Type.Variant`, `mod.Type.Variant`, bare `Variant`), type-qualified static/fn-ptr dispatch (`Type.fn`, `mod.Type.fn`), and function-pointer call argument checks to reduce divergence risk.
- [ ] **Deduplicate C11 compiler invocation across CLI driver and test/bench runner:** Extract the 3x duplicated `cc` resolution and flag-assembly logic in `compiler/src/main.lm` and `compiler/src/test_runner.lm` into a shared helper.

## C11 Runtime

- [ ] **Support over-aligned (`align > alignof(max_align_t)`) allocations:** Update `lm_alloc_raw`, `lm_try_alloc_raw`, `lm_realloc_raw`, `lm_try_realloc_raw`, `lm_freelist_alloc_fn`, and `lm_fallback_alloc_fn` in `runtime/lumen_rt.h` to honor requested alignments beyond `max_align_t` (and avoid shrinking recycled free-list blocks in `lm_freelist_free_fn`).
- [ ] **Make `lm_rt_proc_spawn` strictly async-signal-safe in multithreaded programs:** Build `envp` prior to `fork()` (or use `posix_spawn`) instead of calling `setenv()` / mutating `environ` in the child after `fork()`, handle stdio FD collisions cleanly, and set `FD_CLOEXEC` on internal pipes.
- [ ] **Support multi-TU C linking with `runtime/lumen_rt.h`:** Split non-`static` runtime function definitions behind an implementation guard (e.g., `LUMEN_RT_IMPLEMENTATION`) or separate compilation unit so C host programs linking against Lumen `export "C"` libraries can include `lumen_rt.h` without multiple-definition linker errors.
