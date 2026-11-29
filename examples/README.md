# Lumen Examples

A progressive tour of **Lumen** designed both to help newcomers learn the language and to exercise the compiler and standard library end-to-end.

## Quick Start

Make sure `./lumen` is built (`make` from the repository root), then run any example:

```bash
# Compile and execute an example
./lumen run examples/01_hello.lm

# Build an optimized native binary
./lumen build examples/01_hello.lm --release -o hello && ./hello

# Run a multi-file directory module
./lumen run examples/12_modules

# Run native @test unit tests and @benchmark microbenchmarks
./lumen test examples/13_testing
./lumen test --deterministic --seed 42 examples/13_testing
./lumen bench examples/13_testing

# Pass CLI arguments to an example after `--`
./lumen run examples/16_cli_and_filesystem.lm -- --verbose --format=short docs/guide.md
```

## Run All Examples (Compiler Smoke Test)

Every example prints readable output and verifies its own invariants (exiting non-zero on failure). Run the entire suite in both debug and `--release` modes, plus native tests and formatting checks:

```bash
./examples/run_examples.sh
```

Or run under AddressSanitizer and UndefinedBehaviorSanitizer:

```bash
make lumen-san
./examples/run_examples.sh ./lumen-san --san
```

## Index

### Core Language
| # | Example | Concepts Covered |
|---|---|---|
| 01 | [01_hello.lm](01_hello.lm) | `func main()`, `std.io.printf`, comments, building & running |
| 02 | [02_variables_and_types.lm](02_variables_and_types.lm) | `let`/`var`/`const`, primitives, wrapping math (`+%`), `cast!(T)`, tuples, arrays, `type` aliases |
| 03 | [03_control_flow.lm](03_control_flow.lm) | `if`/`else`, `while`, `for` ranges, `match`, `break`/`continue`, custom `Iterable!(T)` |
| 04 | [04_structs_and_enums.lm](04_structs_and_enums.lm) | Structs, UFCS methods (`self`), tagged-union enums, exhaustive `match`, `Option!(T)` |
| 05 | [05_ownership_and_borrowing.lm](05_ownership_and_borrowing.lm) | Copy vs move, `in`/`inout`/`own`, exclusivity, `drop`, `dispose`, `Alloc`, `Rc`, `Arena` |
| 06 | [06_interfaces_and_generics.lm](06_interfaces_and_generics.lm) | `interface`, struct conformance & `impl`, monomorphized generics (`!(T: A + B)`) |
| 07 | [07_closures_and_projections.lm](07_closures_and_projections.lm) | Function pointers, non-escaping `in func` / `inout func` closures, `with` & `splitAt` projections |
| 08 | [08_error_handling.lm](08_error_handling.lm) | `Result!(T, E)`, `?` propagation, custom error enums, `std.errors` wrapping |
| 09 | [09_strings_and_formatting.lm](09_strings_and_formatting.lm) | `str` vs `String`, `fmt.sprintf`/`bprintf`/`fprintf`, custom `fmt.Writer`, `std.strings`, tables |
| 10 | [10_concurrency.lm](10_concurrency.lm) | Structured `scope`/`spawn`, `Atomic`, `Mutex`, `RwLock`, MPMC `channel!(T)`, `std.parallel` |
| 11 | [11_unsafe_and_c_interop.lm](11_unsafe_and_c_interop.lm) | `extern "C"`, `export "C"`, `@layout(C)`, `cstr`, raw pointers, safe wrappers |

### Modules & Testing
| # | Example | Concepts Covered |
|---|---|---|
| 12 | [12_modules/](12_modules/main.lm) | Multi-file modules, directory modules (`mod.lm`), `pub` visibility, explicit imports |
| 13 | [13_testing/](13_testing/math_ops_test.lm) | `@test`, `@test(shouldPanic)`, `@test(skip = "...")`, `@benchmark`, `std.testing.bench`, sibling private access, deterministic concurrency tests |

### Standard Library Showcases
| # | Example | Concepts Covered |
|---|---|---|
| 14 | [14_collections_and_algorithms.lm](14_collections_and_algorithms.lm) | `Map`, `Set`, `BinaryHeap`, `BTreeMap`, `std.algorithm.sort`/`search`, lazy iterator pipelines |
| 15 | [15_json_and_regex.lm](15_json_and_regex.lm) | `std.json`, `std.regex` captures & replace, `std.encoding.base64`, `std.crypto.sha256` |
| 16 | [16_cli_and_filesystem.lm](16_cli_and_filesystem.lm) | `std.cli`, `os.args()`, `std.path`, `std.fs.MemFs` |
| 17 | [17_pipelines_and_ufcs.lm](17_pipelines_and_ufcs.lm) | D-style UFCS pipelines chaining `std.iter` and `std.algorithm.{iter, sort, search, mutate, sets}` |
