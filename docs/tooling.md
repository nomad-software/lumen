# Lumen Toolchain Specification

## 1. Overview

The `lumen` binary is the single entry point for compiling, running, testing, formatting, documenting, and editing Lumen programs.

The language itself is defined in [spec.md](spec.md) and [grammar.ebnf](grammar.ebnf). This document specifies the CLI, project conventions, test runner, formatter, documentation generator, and Language Server.

### 1.1 Commands

| Command | Summary |
|---|---|
| `lumen run <path> [-- args...]` | Compile and execute a program |
| `lumen build <path> [flags]` | Compile a native binary |
| `lumen test [flags] [path]` | Discover and run unit tests |
| `lumen bench [flags] [path]` | Discover and run microbenchmarks |
| `lumen fmt [flags] [path...]` | Format source files canonically |
| `lumen doc [flags] [path]` | Generate Markdown and HTML API documentation |
| `lumen lsp [flags]` | Run the built-in Language Server over stdio |

### 1.2 Path arguments and module resolution

- `<path>` may be a `.lm` file or a directory containing `mod.lm` (or `main.lm`). When omitted on `test`, `bench`, `fmt`, or `doc`, `<path>` defaults to `.`.
- Module imports ([spec.md §10](spec.md)) resolve in order:
  1. Relative to the root module directory (`<root>/<name>.lm` or `<root>/<name>/mod.lm`).
  2. External module mappings declared via `lumen.toml` `[modules]` or `--module <name>=<dir>` (`import <name>;` → `<dir>/mod.lm`, `import <name>.<sub>;` → `<dir>/<sub>.lm` or `<dir>/<sub>/mod.lm`). CLI `--module` overrides `lumen.toml` for the same name.
  3. Bundled standard library (`std.*`).
- Files ending in `_test.lm` are ignored by `lumen build` and `lumen run`; they are compiled only by `lumen test` and `lumen bench` (and inspected by `lumen fmt` and `lumen lsp`).

### 1.3 Project manifest (`lumen.toml`)

`lumen build`, `lumen run`, `lumen test`, `lumen bench`, and `lumen lsp` automatically search upward from the target file/directory for an optional `lumen.toml` manifest:

```toml
[modules]
qt6 = ".lumen/deps/qt6"

[build]
cc = "cc"                                   # optional C compiler override
cflags = ["-I/usr/include/qt6"]             # extra C flags / C include paths
libdirs = [".lumen/deps/qt6"]               # -L search paths (relative to lumen.toml)
libs = ["qt_shim", "Qt6Widgets", "stdc++"]  # -l libraries to link
```

- Relative paths in `[modules]` and `[build].libdirs` resolve relative to the directory containing `lumen.toml`.
- CLI flags merge cleanly with `lumen.toml`: `--module` overrides matching `[modules]` names, `--cc` overrides `[build].cc`, and `--cflag`, `-L`, `-l` append to `[build]`.

---

## 2. Building and running (`build`, `run`)

```text
lumen run app.lm [flags] [-- arg1 arg2 ...]
lumen build app.lm [--release] [-o <output>] [--emit-c <file>] [--emit-c-only] [--module <name>=<dir>] [--cc <compiler>] [--cflag <flag>] [-l <lib>] [-L <dir>] [--runtime-dir <dir>] [--std-dir <dir>]
```

Every `build` and `run` runs the full compiler frontend (parsing, type checking, exhaustiveness, move/exclusivity analysis, and `Send` checking) before lowering to C11 and invoking the host C compiler ([spec.md §12](spec.md)).

### 2.1 Build profiles

| Mode | Flag | Runtime checks ([spec.md §3.1](spec.md)) | C11 flags |
|---|---|---|---|
| Debug | *(default)* | Integer overflow and invalid shifts trap; `#line` directives emitted | `-O0 -g -fno-strict-aliasing` |
| Release | `--release` | Integer overflow wraps; shifts mask; bounds checks remain enabled | `-O2 -fno-strict-aliasing` |

### 2.2 Output and C interop

- `lumen build app.lm` writes the executable `./app` (or the path given by `-o`).
- `lumen run app.lm` builds into a temporary cache directory, executes the binary, forwards any arguments after `--` to the program, and exits with the program's exit code.
- External Lumen directory modules (containing `mod.lm`) are mapped with `--module <name>=<dir>` (repeatable) or `[modules]` in `lumen.toml`.
- External C libraries declared via `extern "C"` ([spec.md §9.2](spec.md)) are linked with `-l <lib>` and `-L <dir>` (repeatable) or `[build]` in `lumen.toml`.
- `--cc <compiler>` selects the C11 compiler (defaulting to `$CC`, then `cc`).
- `--cflag <flag>` passes an extra flag to the C11 compiler (repeatable, e.g. `--cflag -fsanitize=address,undefined`).
- `--emit-c <file>` writes the generated C11 source to `<file>` for inspection or downstream packaging; `--emit-c-only` stops after emitting C11 without invoking the C compiler.
- `--runtime-dir <dir>` and `--std-dir <dir>` override auto-discovery of `runtime/lumen_rt.h` and the bundled `std/` directory.

---

## 3. Testing (`test`)

```text
lumen test [path] [--filter <pattern>] [--deterministic] [--seed <u64>] [--release] [--module <name>=<dir>] [--cc <compiler>] [--cflag <flag>] [-l <lib>] [-L <dir>]
```

### 3.1 Test files and discovery

Lumen combines Go-style test file placement with explicit `@test` attributes ([spec.md §2.6](spec.md)):

- Unit tests live in `*_test.lm` files alongside the module they test (e.g. `geom_test.lm` next to `geom.lm`).
- A `*_test.lm` file belongs to the same module as its sibling file, so tests may call private declarations without making them `pub`.
- Runnable tests are top-level, non-generic functions annotated with `@test` taking no parameters and returning `void`:

```lumen
import std.testing.assert;

func makeUnitCircle() -> Circle {
    return Circle { r: 1.0 };
}

@test
func unitCircleArea() {
    let c = makeUnitCircle();
    assert.isTrue(c.area() > 3.14, "unit circle area");
}
```

- Functions without `@test` in `*_test.lm` files are ordinary helpers and are not executed directly.
- Optional attribute arguments (already valid under [grammar.ebnf](grammar.ebnf)):
  - `@test(shouldPanic)` — passes only if the test traps/panics.
  - `@test(skip = "reason")` — skips the test and reports the reason.

### 3.2 Execution and failure isolation

Because `panic` aborts without unwinding ([spec.md §6.6](spec.md)), `lumen test` isolates test execution across worker subprocesses so a panicking test (or assertion failure) is caught, reported with its message and source location, and does not prevent remaining tests from running.

- `--filter <pattern>` runs only tests whose qualified name matches `<pattern>`.
- Tests run in parallel across CPU cores by default unless `--deterministic` is set.
- `lumen test` exits with code `0` if all selected tests pass, and non-zero if any test fails or fails to compile.

### 3.3 Deterministic concurrency testing (`--deterministic`)

```text
lumen test --deterministic app_test.lm
lumen test --deterministic --seed 42 app_test.lm
```

Because safe Lumen code expresses all concurrency through `scope`/`spawn`, `channel`, `Mutex`, and `Atomic` ([spec.md §8](spec.md)), `--deterministic` links the test binary against an alternate deterministic C11 concurrency shim instead of free-running OS scheduling:

- **Mechanism:** Each `spawn` task runs in lock-step under a coordinator mutex/condition variable. Every synchronization point (`spawn`, `scope` join, `Mutex.lock`, `channel.send`/`recv`, and `Atomic` operations) yields to the coordinator, which chooses the next runnable task using a seeded PRNG.
- **Reproducibility:** When a failure occurs, `lumen test` prints the `--seed <u64>` value so the exact interleaving can be replayed.
- **Deadlock detection:** If all active tasks are blocked on `Mutex` or `channel` with none runnable, the coordinator immediately fails the test with a deadlock report instead of hanging.
- **Scope limits:** Deterministic scheduling covers Lumen concurrency primitives only; blocking `extern "C"` calls and pure CPU loops without synchronization points are not preempted.

### 3.4 Benchmarking (`bench`)

```text
lumen bench [path] [--filter <pattern>] [--benchtime <ms>] [--count <n>] [--format default|go] [--debug] [--module <name>=<dir>] [--cc <compiler>] [--cflag <flag>] [-l <lib>] [-L <dir>]
```

Benchmarks follow the same file placement and zero-coupling philosophy as `@test`:

- Benchmarks live alongside tests in `*_test.lm` files and have full access to private sibling declarations.
- Runnable benchmarks are top-level, non-generic functions annotated with `@benchmark` taking no parameters and returning `void`:

```lumen
import std.testing.bench;

@benchmark
func benchCircleArea() {
    let c = makeUnitCircle(); // setup outside timed loop
    bench.measure("unit", func() {
        bench.blackBox(c.area());
    });
}
```

- Optional attribute argument: `@benchmark(skip = "reason")` skips the benchmark while keeping it visible in default output. A function cannot be annotated with both `@test` and `@benchmark`.
- **Library-driven measurement (`std.testing.bench`):**
  - `bench.measure(name, f)` and `bench.measureBytes(name, bytes_per_op, f)` run `f` with adaptive iteration calibration and report iterations, `ns/op`, latency quantiles (`p50`/`p95`/`p99`), and optional `MB/s` throughput.
  - `bench.measureTracked(name, f)` and `bench.measureTrackedBytes(name, bytes_per_op, f)` pass a `TrackingAllocator` (`in Allocator`) to additionally report `B/op` and `allocs/op` without hidden global allocator hooks.
  - `bench.blackBox(val)` acts as a C11 optimization barrier so `-O2` cannot dead-code-eliminate the benchmarked computation.
- **Execution semantics:**
  - Compiles with `-O2` (release profile) by default; pass `--debug` to compile without optimization for debugging.
  - Executes benchmarks **serially** (one isolated subprocess at a time) to avoid cross-core contention while still containing panics/traps.
  - `--benchtime <ms>` sets the adaptive target duration per measurement (default `500` ms, forwarded via `LUMEN_BENCH_TIME_MS`).
  - `--count <n>` repeats each measurement `n` times (default `1`, forwarded via `LUMEN_BENCH_COUNT`).
  - `--format default|go` selects Lumen's single-line quantile summary (`default`) or Go `benchfmt` output (`go`, with `os:`/`arch:`/`cpu:` headers and tab-separated `Benchmark<name>-<cpus>` lines directly consumable by `benchstat`).
  - `--deterministic` and `--seed` are not supported on `lumen bench`.

---

## 4. Formatting (`fmt`)

```text
lumen fmt [-w | --check] [path...]
```

`lumen fmt` formats Lumen source into a single canonical style while losslessly preserving all `//` comments.

- **Default (no flags):** prints formatted source to stdout (stdin is read when no path is given).
- **`-w`:** rewrites files in place (only when formatting changes the file).
- **`--check`:** prints unformatted file paths and exits non-zero if any file would change (for CI).

### 4.1 Canonical style rules

- **Indentation:** 4 spaces (no tabs).
- **Braces:** Opening `{` on the same line as the declaration, `if`/`while`/`for`/`match`/`scope`/`spawn`/`unsafe`, preceded by a single space.
- **Imports:** Grouped at the top of the file and sorted lexicographically (standard library `std.*` first, then project modules, separated by one blank line). Items inside `import m.{a, b};` are sorted alphabetically.
- **Spacing:** Single space around binary and assignment operators; no space after unary operators (`-x`, `!ok`, `*p`); space after `:` and `,` (`x: i32, y: i32`); spaces around `->` and `=>`.
- **Trailing commas:** Preserved on multi-line parameter lists, struct literals, arrays, and `match` arms; removed on single-line lists.
- **Blank lines:** Consecutive blank lines collapse to at most one; a single trailing newline ends every file.
- **Comments:** Leading and trailing line comments remain attached to their tokens/nodes without being reordered or dropped.

---

## 5. Documentation (`doc`)

```text
lumen doc [path] [-o <dir>] [--format html|markdown|all] [--private]
```

`lumen doc` extracts API documentation from plain `//` line comments ([spec.md §2.2](spec.md))—there is no separate doc-comment syntax.

### 5.1 Comment attachment rules

- **Declaration docs:** A contiguous block of `//` comments immediately preceding a declaration (with no intervening blank line) documents that declaration.
- **Module docs:** A contiguous block of `//` comments at the very top of a file, separated from the first `import` or declaration by a blank line, documents the module.
- **Fields and variants:** A `//` comment immediately above (or trailing on the same line as) a `pub` struct field or enum variant documents that member.
- Comment bodies are parsed as standard Markdown.

```lumen
// Geometry primitives and area calculations.

import std.math;

// A circle defined by its radius.
pub struct Circle {
    // Radius in units; must be non-negative.
    pub r: f64,
}

// Returns the area of the circle.
pub func area(self: in Circle) -> f64 {
    return 3.14159 * self.r * self.r;
}
```

### 5.2 Output

- Documents `pub` declarations by default; pass `--private` to include module-private items.
- Generates both static HTML and Markdown by default (`--format all`) into `./docs-out/` (or `-o <dir>`), including type signatures, interface conformances, type-qualified static functions, and UFCS methods grouped with their type.

---

## 6. Language Server (`lsp`)

```text
lumen lsp [--std-dir <dir>] [--module <name>=<dir>]
```

`lumen lsp` speaks the Language Server Protocol (JSON-RPC 2.0 over stdin/stdout with `Content-Length` framing and full document sync) and reuses the compiler's lexer, parser, type checker, borrow/exclusivity checker, formatter, and doc-comment extractor directly so editor feedback matches `lumen build`.

### 6.1 Capabilities

| Capability | Behavior |
|---|---|
| Diagnostics | Real-time syntax, type, move, exclusivity, and `Send` errors published on `didOpen`/`didChange`/`didSave` (cleared on `didClose`) |
| Hover | Resolved type signature, parameter modes, interface bounds, and `//` doc comment |
| Completion | Local symbols, module exports, dot-member methods/fields, built-ins, and keywords |
| Signature help | Active parameter and full signature for calls and methods |
| Go to definition | Jump to declarations, struct fields, imports, and UFCS method targets |
| References | Find references to symbols and struct fields across open files and workspace |
| Implementation | Jump from an interface to its conforming `impl` declarations |
| Rename | Rename symbols and struct fields across declarations and references |
| Document formatting | Delegates directly to `lumen fmt` |
| Document symbols | Outline of types, functions, interfaces, and constants in the current file |

---

## 7. Architecture

To stay aligned with Lumen's small-compiler target ([spec.md §1.1](spec.md)), all commands share one frontend library:

1. **Trivia-preserving lexer and parser:** [compiler/src/lexer.lm](../compiler/src/lexer.lm), [compiler/src/ast.lm](../compiler/src/ast.lm), and [compiler/src/parser.lm](../compiler/src/parser.lm) retain `//` comments and exact source spans, powering [fmt_tool.lm](../compiler/src/fmt_tool.lm), [doc_tool.lm](../compiler/src/doc_tool.lm), and [lsp_tool.lm](../compiler/src/lsp_tool.lm) without separate parsers.
2. **Swappable C11 concurrency shim:** Keeps `scope`/`spawn`/`Mutex`/`channel`/`Atomic` behind [runtime/lumen_conc_os.h](../runtime/lumen_conc_os.h) (OS pthreads) and [runtime/lumen_conc_det.h](../runtime/lumen_conc_det.h) (`--deterministic`), selected by [runtime/lumen_rt.h](../runtime/lumen_rt.h) without touching the frontend or IR.
