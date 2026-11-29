# Lumen vs. Rust Benchmarks

A self-contained, zero-dependency benchmark suite comparing **Lumen** and **Rust** across memory allocation, formatting, string search, UTF-8 validation, structured concurrency, compute kernels, standard-library collections/algorithms, and native binary size.

Every benchmark has a paired, algorithmically equivalent implementation in [`lumen/`](lumen/) and [`rust/`](rust/) using only each language's bundled standard library (no external packages or crates required). Both implementations print a deterministic checksum, and [`run_benchmarks.sh`](run_benchmarks.sh) verifies bit-exact parity on every run.

---

## Quickstart: Run on Your Machine

Prerequisites:
- `./lumen` built in the repository root (`make build`)
- `rustc` in `PATH`
- A C11 compiler (`cc`, GCC, or Clang), `bash`, and `python3`

```bash
# Run all 13 benchmarks (matched -O3 vs rustc -O, 1 warmup + 5 alternating timed runs)
./benchmarks/run_benchmarks.sh

# Run using Lumen's out-of-the-box --release (-O2) flag
./benchmarks/run_benchmarks.sh --o2

# Swap Lumen's C11 backend to Clang
./benchmarks/run_benchmarks.sh --cc clang

# Run a single benchmark with 7 timed runs and Markdown output
./benchmarks/run_benchmarks.sh --filter arena --runs 7 --markdown
```

Compiled binaries are placed in `benchmarks/build/` (gitignored).

---

## Reference Results

Measured on:
- **CPU:** Intel Core i7-6700K @ 4.00 GHz (4 cores / 8 threads)
- **OS:** Linux 7.3.8 x86_64
- **Lumen C11 backend:** `cc` (GCC 16.2.1)
- **Rust:** `rustc 1.100.1` (`rustc -O`, i.e. `-C opt-level=3`)
- **Methodology:** 1 warmup run + 5 alternating timed runs per binary, reporting the **median**. All 13 checksums verified bit-identical.

### Matched `-O3` (`lumen build --release --cflag -O3` vs. `rustc -O`)

Lumen wins **10 of 13** benchmarks at matched `-O3`:

| Benchmark | Category | Lumen (ms) | Rust (ms) | Speedup (Rust / Lumen) | Winner | Checksum |
|---|---|---:|---:|---:|---|---|
| [`fmt_bprintf`](lumen/fmt_bprintf.lm) / [`.rs`](rust/fmt_bprintf.rs) | Stack-buffer formatting | **7.91** | 25.20 | **3.19x** | **Lumen** | `119730160` |
| [`arena_parallel`](lumen/arena_parallel.lm) / [`.rs`](rust/arena_parallel.rs) | Stack allocator (8T) | **85.61** | 175.52 | **2.05x** | **Lumen** | `9900516993058808697` |
| [`arena_requests`](lumen/arena_requests.lm) / [`.rs`](rust/arena_requests.rs) | Stack allocator (1T) | **112.96** | 189.04 | **1.67x** | **Lumen** | `16286910028938800406` |
| [`game_of_life`](lumen/game_of_life.lm) / [`.rs`](rust/game_of_life.rs) | 2D byte stencil (safe) | **216.95** | 282.43 | **1.30x** | **Lumen** | `14960` |
| [`string_search`](lumen/string_search.lm) / [`.rs`](rust/string_search.rs) | Substring search (4 MB) | **86.83** | 110.96 | **1.28x** | **Lumen** | `30000` |
| [`fannkuch`](lumen/fannkuch.lm) / [`.rs`](rust/fannkuch.rs) | Permutation compute | **1805.00** | 2283.30 | **1.26x** | **Lumen** | `556355:51` |
| [`hashmap`](lumen/hashmap.lm) / [`.rs`](rust/hashmap.rs) | Stdlib hash map | **10.26** | 11.85 | **1.16x** | **Lumen** | `19999900000` |
| [`nqueens`](lumen/nqueens.lm) / [`.rs`](rust/nqueens.rs) | Bitmask backtracking | **166.16** | 186.10 | **1.12x** | **Lumen** | `365596` |
| [`utf8_validate`](lumen/utf8_validate.lm) / [`.rs`](rust/utf8_validate.rs) | UTF-8 validation (200 MB) | **71.55** | 78.89 | **1.10x** | **Lumen** | `20` |
| [`mandelbrot_parallel`](lumen/mandelbrot_parallel.lm) / [`.rs`](rust/mandelbrot_parallel.rs) | Parallel FP (4T) | **387.31** | 404.23 | **1.04x** | **Lumen** | `271083632` |
| [`radix_sort`](lumen/radix_sort.lm) / [`.rs`](rust/radix_sort.rs) | 4-pass LSD radix sort | 16.91 | **16.07** | 0.95x | Rust (1.05x) | `140707638869967` |
| [`spectral_norm`](lumen/spectral_norm.lm) / [`.rs`](rust/spectral_norm.rs) | FP power iteration | 177.74 | **158.47** | 0.89x | Rust (1.12x) | `1274224152` |
| [`sort_stdlib`](lumen/sort_stdlib.lm) / [`.rs`](rust/sort_stdlib.rs) | Stdlib sort | 11.09 | **7.86** | 0.71x | Rust (1.41x) | `-9223315178048792051:9223358317230913905` |

### Default `--release` (`lumen build --release` (`-O2`) vs. `rustc -O`)

Even with Lumen's default `-O2` release flag against Rust's `-O` (`-C opt-level=3`), Lumen wins **8 of 13** benchmarks and ties `fannkuch`:

| Benchmark | Lumen `-O2` (ms) | Rust `-O` (ms) | Speedup (Rust / Lumen) | Winner |
|---|---:|---:|---:|---|
| `fmt_bprintf` | **7.81** | 25.08 | **3.21x** | **Lumen** |
| `arena_parallel` | **86.27** | 184.77 | **2.14x** | **Lumen** |
| `arena_requests` | **111.85** | 187.80 | **1.68x** | **Lumen** |
| `game_of_life` | **218.62** | 280.60 | **1.28x** | **Lumen** |
| `string_search` | **87.68** | 110.30 | **1.26x** | **Lumen** |
| `utf8_validate` | **67.54** | 79.34 | **1.17x** | **Lumen** |
| `hashmap` | **10.36** | 11.80 | **1.14x** | **Lumen** |
| `mandelbrot_parallel` | **388.12** | 404.69 | **1.04x** | **Lumen** |
| `fannkuch` | 2222.63 | 2284.92 | 1.03x | Tie (~1.00x) |
| `radix_sort` | 16.98 | **16.34** | 0.96x | Rust (1.04x) |
| `nqueens` | 199.31 | **184.98** | 0.93x | Rust (1.08x) |
| `spectral_norm` | 177.40 | **159.56** | 0.90x | Rust (1.11x) |
| `sort_stdlib` | 10.55 | **7.86** | 0.74x | Rust (1.34x) |

### Native Binary Sizes (Smaller is Better)

| Benchmark | Lumen (KB) | Rust (KB) | Size Reduction |
|---|---:|---:|---:|
| `fmt_bprintf` | **62.0** | 468.8 | **7.6x smaller** |
| `arena_parallel` | **66.6** | 514.0 | **7.7x smaller** |
| `arena_requests` | **62.1** | 470.4 | **7.6x smaller** |
| `game_of_life` | **62.1** | 467.3 | **7.5x smaller** |
| `fannkuch` | **62.0** | 467.9 | **7.5x smaller** |
| `string_search` | **62.0** | 469.5 | **7.6x smaller** |
| `hashmap` | **62.1** | 478.4 | **7.7x smaller** |
| `nqueens` | **57.9** | 465.9 | **8.0x smaller** |
| `utf8_validate` | **61.9** | 466.8 | **7.5x smaller** |
| `mandelbrot_parallel` | **62.2** | 518.9 | **8.3x smaller** |
| `radix_sort` | **62.0** | 467.9 | **7.5x smaller** |
| `spectral_norm` | **62.3** | 467.2 | **7.5x smaller** |
| `sort_stdlib` | **66.2** | 471.4 | **7.1x smaller** |

*(Default `--release` `-O2` Lumen binaries are **54.0–62.6 KB**, up to **8.6x smaller** than Rust. Both Lumen and Rust binaries can be reduced further by stripping symbols with `strip`.)*

---

## Analysis: Why Each Result Happens

### Where Lumen Wins

1. **Compile-time-checked zero-allocation formatting (`fmt_bprintf` — 3.19x–3.21x faster):**
   Lumen lowers `fmt.bprintf` format strings directly at compile time into flat buffer writes and an inline 2-digit lookup-table integer formatter in `runtime/lumen_rt.h`, avoiding Rust's `core::fmt::Arguments` dynamic formatter dispatch and `Display` trait vtable calls.

2. **First-class composable allocators (`arena_parallel` 2.05x–2.14x, `arena_requests` 1.67x–1.68x faster):**
   Both workloads stream 2,560 synthetic events per request, filter them on payload bits, and partition them into 16 dynamically growing buckets plus 16 label strings (so final bucket capacities are data-dependent and unknown up front).
   - Lumen's standard library provides a lock-free atomic bump `FixedBufferAllocator` (`withFixedBuffer`) and `Arena` out of the box, and `List.newIn!` / `String.newIn` accept any `Allocator` without lifetime annotations or third-party crates. Each request bump-allocates inside a stack buffer (with in-place `realloc` extension when growing the top allocation) and reclaims everything in O(1) via `fba.reset()`, eliminating heap `realloc`/`free` overhead and cross-thread allocator contention.
   - Stable Rust's `std` does not expose `allocator_api`, so idiomatic `Vec`/`String` code routes every growth and drop through the global allocator (achieving arena semantics in Rust requires external crates like `bumpalo` plus explicit lifetime parameters).

3. **Portable C11 backend + zero-cost loop barriers (`game_of_life` 1.30x, `fannkuch` 1.26x, `nqueens` 1.12x, `mandelbrot_parallel` 1.04x faster):**
   Because Lumen emits a single whole-program C11 translation unit with cold trap paths and zero-instruction `__asm__ volatile("")` loop barriers, GCC 16 optimizes integer/branch/bitmask loops and auto-vectorizes the 2D safe row-slice stencil in `game_of_life` more aggressively than `rustc`/LLVM — and users can also pass `--cc clang` whenever LLVM is preferable for a given workload.

4. **Host-libc SIMD substring search (`string_search` — 1.26x–1.28x faster):**
   `std.strings` and `std.bytes` delegate search and comparison to bounds- and NULL-guarded C11 `memchr`/`memcmp` helpers in `runtime/lumen_rt.h`, automatically leveraging the host libc's hand-tuned SIMD routines (AVX2 on glibc, NEON on macOS). *(Note: exact throughput depends on the platform's libc implementation.)*

5. **SwissTable-style flat hash map (`hashmap` — 1.14x–1.16x faster on GCC, 1.33x faster on Clang):**
   `std.collections.Map` uses a single-allocation flat table with 8-byte aligned SWAR control groups, 7-bit hash tags, triangular group probing, 87.5% load factor, tombstone-free deletes when an empty slot exists in the group, and a fast word-oriented non-cryptographic `MapHasher`. (Note: Rust's default `std::collections::HashMap` uses `hashbrown` with DoS-resistant `SipHash-1-3`, trading some hashing throughput for adversarial-input resistance.)

6. **16-byte SWAR UTF-8 validation (`utf8_validate` — 1.10x–1.17x faster):**
   `std.utf8.isValid` delegates to `lm_utf8_validate` with a 16-byte/8-byte SWAR ASCII fast-path and tight multi-byte validation.

7. **Minimal native binaries (7.1x–8.6x smaller):**
   Lumen compiles to lean C11 linked against libc/libm/pthreads with abort-on-trap semantics, avoiding Rust's statically linked runtime, unwinding tables, and panic-formatting infrastructure. Both sides can be reduced further by stripping symbols.

### Where Rust Wins

- **`sort_stdlib` (Rust 1.34x–1.41x faster):** Lumen's `std.algorithm.sort.ascending` uses a monomorphized branchless Lomuto pdqsort with 4/8-element sorting networks (10.6–11.1 ms vs Rust's 7.9 ms `ipnsort`, which uses a specialized 20-element bidirectional small-sort network).
- **`spectral_norm` & `radix_sort` (Rust 1.04x–1.12x faster):** Near parity, with LLVM slightly ahead on `eval_a` floating-point division scheduling and histogram scatter loops.
