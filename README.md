# 💡 The Lumen Programming Language

**Lumen** is a small, memory-safe systems programming language with a self-hosted compiler targeting portable C11. It has no garbage collector, no lifetime annotations, and no hidden runtime.

- **Values, not aliases:** Variables own their values; passing and assignment copy or move.
- **Second-class references:** `in T` and `inout T` parameters borrow without lifetimes and can never escape or be stored.
- **Methods via UFCS:** Any function whose first parameter is `self` can be called as `x.f(y)`, and static constructors use `Type.new()`.
- **Monomorphized generics:** Static dispatch over explicit interface bounds (`!(T: Ord + Clone)`).
- **Data-race-free concurrency:** Structured `scope` / `spawn`, `Send` checking, `Mutex!(T)`, `Atomic!(T)`, and typed `channel!(T)` — with a swappable deterministic scheduler for reproducible concurrency testing.
- **Batteries-included toolchain:** One `lumen` binary provides `build`, `run`, `test`, `bench`, `fmt`, `doc`, and `lsp`.

## A Taste of Lumen

```dlang
import std.algorithm.iter.{filter, map, sumI64};
import std.io;
import std.iter;

// Interfaces & monomorphized generics
interface Shape {
    func area(self: in Self) -> f64;
}

struct Circle: Shape {
    r: f64,
}

// Methods via UFCS: any function taking `self` can be called as `c.area()` or `c.scale(2.0)`
func area(self: in Circle) -> f64 {
    return 3.141592653589793 * self.r * self.r;
}

func scale(self: inout Circle, factor: f64) {
    self.r *= factor;
}

func totalArea!(T: Shape)(items: in [T]) -> f64 {
    var sum = 0.0;
    for item in items {
        sum += item.area();
    }
    return sum;
}

func isEven(x: in i64) -> bool {
    return x % 2 == 0;
}

func square(x: own i64) -> i64 {
    return x * x;
}

func main() {
    var circles: [2]Circle = [Circle { r: 1.0 }, Circle { r: 2.0 }];
    circles[0].scale(2.0); // safe mutable borrow (`inout`)

    // Structured concurrency: both tasks safely borrow outer locals without lifetimes
    var area_sum = 0.0;
    var pipe_sum: i64 = 0;
    scope {
        spawn {
            area_sum = totalArea(circles);
        }
        spawn {
            // Lazy, zero-allocation UFCS iterator pipeline
            pipe_sum = iter.range(1, 21)
                .filter(isEven)
                .map(square)
                .sumI64();
        }
    }

    io.printf("total area = %f, even squares (1..20) = %d\n", area_sum, pipe_sum);
}
```

See [examples/](examples/) for 17 progressive runnable examples covering ownership, closures, error handling, concurrency, C interop, UFCS pipelines, and the standard library.

---

## Quickstart

### Prerequisites

- A C11 compiler (`cc`, GCC, or Clang) with `pthreads` and `libm`
- `make` and `bash` (plus `python3` for the LSP integration test)

### Build the Compiler

The repository includes a verified fixed-point C11 bootstrap seed ([bootstrap/lumen_stage1.c](bootstrap/lumen_stage1.c)) for initial bootstrapping:

```bash
# Bootstrap ./lumen from the C11 seed (only needed once when ./lumen doesn't exist)
make bootstrap

# Build ./lumen from Lumen source (compiler/src/main.lm) using Lumen itself
make build
```

Running `make` (or `make build`) builds the self-hosted compiler from Lumen source—and automatically runs `make bootstrap` first if `./lumen` does not exist yet.

### Run or build

```bash
./lumen run main.lm
./lumen build main.lm --release -o app && ./app
```

## CLI Commands

| Command | Description |
|---|---|
| `lumen build <path> [options]` | Compile a `.lm` file or module directory to a native binary (`--release`, `-o`, `--emit-c`, `--emit-c-only`, `--module <name>=<dir>`, `--cc`, `--cflag`, `-l`, `-L`; auto-loads `lumen.toml`) |
| `lumen run <path> [options] [-- args...]` | Compile to a temporary binary and execute, forwarding arguments after `--` |
| `lumen test [path] [options]` | Discover and run `@test` functions in `*_test.lm` files with subprocess trap isolation (`--filter`, `--deterministic`, `--seed`, `--module`) |
| `lumen bench [path] [options]` | Discover and run `@benchmark` functions in `*_test.lm` files serially with `-O2` optimization (`--filter`, `--benchtime`, `--count`, `--format default\|go`, `--debug`) |
| `lumen fmt [-w \| --check] [path...]` | Format source files canonically while preserving `//` comments and sorting imports (reads stdin if no path is given) |
| `lumen doc [path] [options]` | Extract `//` documentation into Markdown and static HTML (`-o <dir>`, `--format html\|markdown\|all`, `--private`) |
| `lumen lsp [--std-dir <dir>] [--module <name>=<dir>]` | Run the JSON-RPC 2.0 Language Server over stdin/stdout (diagnostics, hover, completion, signature help, go-to-definition, references, implementation, rename, formatting, document symbols; auto-loads `lumen.toml`) |

### Project Manifest (`lumen.toml`)

Place an optional `lumen.toml` at your project root to share external module paths and C build/link flags automatically across `build`, `run`, `test`, `bench`, and `lsp`:

```toml
[modules]
qt6 = ".lumen/deps/qt6"

[build]
cc = "cc"                                   # optional C compiler override
cflags = ["-I/usr/include/qt6"]             # extra C flags / C include paths
libdirs = [".lumen/deps/qt6"]               # -L search paths (relative to lumen.toml)
libs = ["qt_shim", "Qt6Widgets", "stdc++"]  # -l libraries to link
```

You can also map or override external directory modules directly on the CLI with `--module <name>=<dir>`:

```bash
./lumen run src/main.lm --module qt6=.lumen/deps/qt6
```

### Deterministic Concurrency Testing

Run concurrent unit tests under a seeded lock-step scheduler with automatic deadlock detection:

```bash
./lumen test --deterministic --seed 42 tests/unit
```

## Standard Library Overview

All 91 modules under `std.*` are bundled and auto-discovered by the compiler:

- **Core & Freestanding:** `std.cmp`, `std.mem`, `std.ptr`, `std.bits`, `std.math`, `std.math.big`, `std.num`, `std.complex`, `std.numeric`, `std.ascii`, `std.utf8`, `std.utf16`, `std.parse`, `std.alloc`, `std.hash`, `std.functional`, `std.rand`
- **Collections, Iteration & Algorithms:** `std.collections` (`Map`, `Set`, `IndexedMap`, `IndexedSet`, `Deque`, `BinaryHeap`, `BitSet`, `BTreeMap`, `BTreeSet`, `LruCache`, `Pool`/`Handle`), `std.iter`, `std.algorithm.{iter, search, sort, mutate, sets, cmp}`
- **Text, Formatting & Regex:** `std.strings`, `std.bytes`, `std.unicode`, `std.fmt`, `std.fmt.table`, `std.html`, `std.regex` (linear-time Thompson NFA / PikeVM)
- **OS, I/O, Filesystem & CLI:** `std.ffi`, `std.io`, `std.io.buf`, `std.path`, `std.fs` (including `OsFs`/`MemFs`), `std.os`, `std.time`, `std.time.calendar`, `std.process`, `std.signal`, `std.runtime`, `std.errors`, `std.cli`, `std.log`
- **Concurrency:** `std.sync` (`RwLock`, `WaitGroup`, `Once`, `Barrier`, `Semaphore`, `ReusePool`), `std.context`, `std.parallel`
- **Data Formats, Compression & Archives:** `std.encoding.{binary, hex, base64, base32, asn1, csv, toml, pem}`, `std.json`, `std.compress.{deflate, gzip, zlib, lz4}`, `std.archive.{tar, zip}`
- **Networking, Crypto & Databases:** `std.net.{ip, url, ws}`, `std.net` (`TcpStream`, `TcpListener`, `UdpSocket`), `std.net.http`, `std.net.http.test`, `std.mime`, `std.mime.multipart`, `std.crypto.{consttime, sha256, sha512, sha1, blake3, hmac, hkdf, pbkdf2, chacha20poly1305, aesgcm, ed25519, rand, x509, tls}`, `std.uuid`, `std.db`
- **Testing & Benchmarking:** `std.testing`, `std.testing.assert`, `std.testing.bench`

## Repository Layout

- [compiler/src/](compiler/src/) — Self-hosted compiler and developer tooling (16 modules: `common`, `token`, `lexer`, `ast`, `parser`, `module`, `types`, `sema`, `borrow`, `ir`, `codegen_c`, `test_runner`, `fmt_tool`, `doc_tool`, `lsp_tool`, `main`)
- [runtime/](runtime/) — Minimal C11 runtime header ([lumen_rt.h](runtime/lumen_rt.h)) and swappable concurrency shims ([lumen_conc_os.h](runtime/lumen_conc_os.h) for pthreads, [lumen_conc_det.h](runtime/lumen_conc_det.h) for `--deterministic`)
- [std/](std/) — Bundled standard library (91 modules under `std.*`)
- [bootstrap/lumen_stage1.c](bootstrap/lumen_stage1.c) — Verified fixed-point C11 bootstrap seed
- [tests/](tests/) — Language conformance (`pass/`, `fail/`, `trap/`), native unit tests (`unit/`), deterministic deadlock tests (`det/`), and tooling tests (`tooling/`)
- [examples/](examples/) — Progressive code examples for learning Lumen and exercising the compiler (`./examples/run_examples.sh`)
- [benchmarks/](benchmarks/) — Reproducible Lumen vs. Rust benchmark suite with checksum verification and binary-size measurements (`./benchmarks/run_benchmarks.sh`)
- [editors/](editors/) — Editor integrations (including a Lua Neovim plugin in [editors/nvim/](editors/nvim/))
- [docs/](docs/) — Language specification, grammar, standard library reference, and toolchain guide

## Performance (Lumen vs. Rust)

Because Lumen compiles whole programs to portable C11 (with cold trap paths and zero-instruction loop barriers) and ships composable stack/arena allocators (`FixedBufferAllocator`, `Arena`), compile-time-lowered formatting, libc-backed string search, SWAR UTF-8 validation, and a SWAR SwissTable `Map` directly in `std`, it beats idiomatic stable Rust (`std`) on **10 of 13 benchmarks** while producing **7.1x–8.6x smaller native binaries**:

| Benchmark | Lumen | Rust (`rustc -O`) | Speedup | Source |
|---|---:|---:|---:|---|
| Zero-allocation stack-buffer formatting (500k records, `fmt.bprintf`) | **7.8 ms** (`--release`) | 25.1 ms | **3.21x faster** | [`fmt_bprintf.lm`](benchmarks/lumen/fmt_bprintf.lm) vs [`.rs`](benchmarks/rust/fmt_bprintf.rs) |
| Parallel per-request scratch allocation (8 threads, `FixedBufferAllocator`) | **85.6 ms** (`-O3`) | 175.5 ms | **2.05x faster** | [`arena_parallel.lm`](benchmarks/lumen/arena_parallel.lm) vs [`.rs`](benchmarks/rust/arena_parallel.rs) |
| Single-thread per-request scratch allocation (`FixedBufferAllocator`) | **113.0 ms** (`-O3`) | 189.0 ms | **1.67x faster** | [`arena_requests.lm`](benchmarks/lumen/arena_requests.lm) vs [`.rs`](benchmarks/rust/arena_requests.rs) |
| 2D Game of Life stencil (512×512 × 400 gens, safe row slices) | **217.0 ms** (`-O3`) | 282.4 ms | **1.30x faster** | [`game_of_life.lm`](benchmarks/lumen/game_of_life.lm) vs [`.rs`](benchmarks/rust/game_of_life.rs) |
| Substring search (4 MB log corpus, 50 × 4 patterns, `strings.count`) | **86.8 ms** (`-O3`) | 111.0 ms | **1.28x faster** | [`string_search.lm`](benchmarks/lumen/string_search.lm) vs [`.rs`](benchmarks/rust/string_search.rs) |
| Fannkuch-Redux (`N = 11`) | **1805.0 ms** (`-O3`) | 2283.3 ms | **1.26x faster** | [`fannkuch.lm`](benchmarks/lumen/fannkuch.lm) vs [`.rs`](benchmarks/rust/fannkuch.rs) |
| UTF-8 validation (200 MB mixed ASCII + multi-byte text) | **67.5 ms** (`--release`) | 79.3 ms | **1.17x faster** | [`utf8_validate.lm`](benchmarks/lumen/utf8_validate.lm) vs [`.rs`](benchmarks/rust/utf8_validate.rs) |
| Stdlib HashMap (200k `i64` inserts + lookups) | **10.3 ms** (`-O3`, **8.9 ms** Clang) | 11.9 ms | **1.16x faster** (**1.33x** Clang) | [`hashmap.lm`](benchmarks/lumen/hashmap.lm) vs [`.rs`](benchmarks/rust/hashmap.rs) |
| 14-Queens bitmask backtracking | **166.2 ms** (`-O3`) | 186.1 ms | **1.12x faster** | [`nqueens.lm`](benchmarks/lumen/nqueens.lm) vs [`.rs`](benchmarks/rust/nqueens.rs) |
| Parallel Mandelbrot (4 threads, `scope`/`spawn`, 2400×2400) | **387.3 ms** (`-O3`) | 404.2 ms | **1.04x faster** | [`mandelbrot_parallel.lm`](benchmarks/lumen/mandelbrot_parallel.lm) vs [`.rs`](benchmarks/rust/mandelbrot_parallel.rs) |
| Native binary size (across all 13 benchmarks) | **54.0–66.6 KB** | 465.9–518.9 KB | **7.1x–8.6x smaller** | [benchmarks/](benchmarks/) |

*Measured on Intel Core i7-6700K (4C/8T, Linux x86_64) with GCC 16.2.1 as Lumen's C11 backend and `rustc 1.100.1` (`rustc -O`), median of 5 alternating runs with bit-identical checksum verification; all binaries can be made even smaller by stripping symbols. See [benchmarks/README.md](benchmarks/README.md) for the complete 13-benchmark suite — including `radix_sort` (1.04x–1.05x), `spectral_norm` (1.11x–1.12x), and `sort_stdlib` (1.34x–1.41x) — and run `./benchmarks/run_benchmarks.sh` to reproduce on your own machine.*

## Testing & Bootstrap Verification

```bash
# Run the full conformance, unit, deterministic, and tooling test suite
make test

# Run all examples (debug, release, native tests, and formatting checks)
make examples

# Run the entire suite with AddressSanitizer, LeakSanitizer, and UndefinedBehaviorSanitizer
make test-san

# Verify 2-stage fixed-point bootstrap parity against bootstrap/lumen_stage1.c
make bootstrap-verify

# Rebuild and update bootstrap/lumen_stage1.c after compiler changes
make bootstrap-update
```

## Documentation

- [Language Specification](docs/spec.md)
- [Formal Grammar (EBNF)](docs/grammar.ebnf)
- [Standard Library Reference](docs/stdlib.md)
- [Allocators Guide](docs/allocators.md)
- [Toolchain Specification](docs/tooling.md)
- [Project Roadmap & Status](TODO.md)

## Inspirations

Lumen draws from several systems languages, combining ideas that fit together without lifetime annotations or a garbage collector:

- **C (C11)** — Portable C11 code generation, direct `extern "C"` interop, and a minimal self-hosted bootstrap seed.
- **D** — Uniform Function Call Syntax (UFCS) and the `!(T)` generic instantiation syntax (`List!(T)`, `Result!(T, E)`).
- **Go** — Small language surface, single-binary batteries-included toolchain (`build`, `run`, `test`, `fmt`, `doc`, `lsp`), `*_test.lm` test placement, and pragmatic standard library design.
- **Hylo (formerly Val)** — Mutable value semantics ("values, not aliases"), second-class `in` / `inout` / `own` parameter passing without lifetimes, and scoped callback projections (`with` / `withRef`).
- **Rust** — Ownership with deterministic `drop`, exhaustive `match` over algebraic enums, `Option` / `Result` with `?` propagation, `Send`-checked concurrency, monomorphized interface bounds, and explicit `unsafe`.
- **Zig** — Explicit, composable allocators (`Allocator`, `Arena`, `FixedBufferAllocator`, `TrackingAllocator`), explicit wrapping operators (`+%`, `-%`, `*%`), and no hidden runtime.
