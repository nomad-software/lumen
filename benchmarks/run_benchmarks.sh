#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
LUMEN_BIN="${LUMEN_BIN:-$REPO_ROOT/lumen}"
BUILD_DIR="$SCRIPT_DIR/build"

RUNS=5
CC_BIN="${CC:-cc}"
OPT_FLAG="-O3"
FILTER=""
MARKDOWN=0

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Compiles and runs the Lumen vs Rust benchmark suite, verifies bit-exact
checksums between both implementations, and reports median runtimes and
native binary sizes.

Options:
  --runs <n>        Number of timed runs per benchmark (default: 5)
  --cc <compiler>   C11 backend compiler for Lumen (default: \$CC or cc)
  --o2              Use Lumen's default --release (-O2) instead of --cflag -O3
  --lumen <path>    Path to the lumen binary (default: ../lumen)
  --filter <pat>    Run only benchmarks whose name contains <pat>
  --markdown        Emit Markdown tables
  -h, --help        Show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --runs)     [[ $# -ge 2 ]] || { echo "error: missing value for '$1'" >&2; exit 1; }; RUNS="$2"; shift 2 ;;
        --cc)       [[ $# -ge 2 ]] || { echo "error: missing value for '$1'" >&2; exit 1; }; CC_BIN="$2"; shift 2 ;;
        --o2)       OPT_FLAG=""; shift ;;
        --lumen)    [[ $# -ge 2 ]] || { echo "error: missing value for '$1'" >&2; exit 1; }; LUMEN_BIN="$2"; shift 2 ;;
        --filter)   [[ $# -ge 2 ]] || { echo "error: missing value for '$1'" >&2; exit 1; }; FILTER="$2"; shift 2 ;;
        --markdown) MARKDOWN=1; shift ;;
        -h|--help)  usage; exit 0 ;;
        *)          echo "error: unknown option '$1'" >&2; usage; exit 1 ;;
    esac
done

if [[ ! -x "$LUMEN_BIN" ]]; then
    echo "error: lumen compiler not found at '$LUMEN_BIN' (run 'make build' from repo root first)" >&2
    exit 1
fi
if ! command -v rustc >/dev/null 2>&1; then
    echo "error: rustc not found in PATH" >&2
    exit 1
fi
if ! command -v "$CC_BIN" >/dev/null 2>&1; then
    echo "error: C compiler '$CC_BIN' not found in PATH" >&2
    exit 1
fi

BENCHMARKS=(
    fmt_bprintf
    arena_parallel
    arena_requests
    game_of_life
    fannkuch
    string_search
    hashmap
    nqueens
    utf8_validate
    mandelbrot_parallel
    radix_sort
    spectral_norm
    sort_stdlib
)

SELECTED=()
for b in "${BENCHMARKS[@]}"; do
    if [[ -z "$FILTER" || "$b" == *"$FILTER"* ]]; then
        SELECTED+=("$b")
    fi
done

if [[ ${#SELECTED[@]} -eq 0 ]]; then
    echo "error: no benchmarks matched filter '$FILTER'" >&2
    exit 1
fi

mkdir -p "$BUILD_DIR/lumen" "$BUILD_DIR/rust"

LUMEN_FLAGS=("--release" "--cc" "$CC_BIN")
LUMEN_DESC="lumen build --release --cc $CC_BIN"
if [[ -n "$OPT_FLAG" ]]; then
    LUMEN_FLAGS+=("--cflag" "$OPT_FLAG")
    LUMEN_DESC="$LUMEN_DESC --cflag $OPT_FLAG"
fi
RUST_FLAGS=("-O")
RUST_DESC="rustc -O (opt-level=3)"

echo "=== Environment ==="
echo "Host:        $(uname -srm)"
if [[ -r /proc/cpuinfo ]]; then
    CPU_MODEL="$(awk -F: '/model name/{gsub(/^ +/, "", $2); print $2; exit}' /proc/cpuinfo)"
    [[ -n "$CPU_MODEL" ]] && echo "CPU:         $CPU_MODEL ($(nproc 2>/dev/null || echo '?') threads)"
fi
echo "Lumen:       $LUMEN_DESC"
echo "C backend:   $("$CC_BIN" --version | head -n 1)"
echo "Rust:        $(rustc --version) [$RUST_DESC]"
echo "Runs:        1 warmup + $RUNS timed (alternating Lumen/Rust, reporting median)"
echo ""

echo "=== Compiling (${#SELECTED[@]} benchmarks) ==="
for b in "${SELECTED[@]}"; do
    printf "  %-22s " "$b"
    "$LUMEN_BIN" build "$SCRIPT_DIR/lumen/${b}.lm" "${LUMEN_FLAGS[@]}" -o "$BUILD_DIR/lumen/$b"
    rustc "${RUST_FLAGS[@]}" "$SCRIPT_DIR/rust/${b}.rs" -o "$BUILD_DIR/rust/$b"
    echo "ok"
done
echo ""

python3 - "$BUILD_DIR" "$RUNS" "$MARKDOWN" "${SELECTED[@]}" <<'PY'
import os
import statistics
import subprocess
import sys

build_dir = sys.argv[1]
runs = int(sys.argv[2])
markdown = int(sys.argv[3]) == 1
benches = sys.argv[4:]

def run_once(path):
    out = subprocess.check_output([path], text=True).strip()
    for line in out.splitlines():
        if line.startswith("BENCH "):
            parts = line.split()
            if len(parts) == 4:
                return float(parts[2]), parts[3]
    raise RuntimeError(f"unexpected output from {path}: {out!r}")

results = []
for b in benches:
    lm_bin = os.path.join(build_dir, "lumen", b)
    rs_bin = os.path.join(build_dir, "rust", b)

    # Warmup + checksum verification
    _, lm_chk = run_once(lm_bin)
    _, rs_chk = run_once(rs_bin)
    if lm_chk != rs_chk:
        sys.stderr.write(f"CHECKSUM MISMATCH in {b}: lumen={lm_chk} vs rust={rs_chk}\n")
        sys.exit(1)

    lm_times = []
    rs_times = []
    for _ in range(runs):
        t_lm, c_lm = run_once(lm_bin)
        t_rs, c_rs = run_once(rs_bin)
        if c_lm != lm_chk or c_rs != rs_chk:
            sys.stderr.write(f"NON-DETERMINISTIC CHECKSUM in {b}\n")
            sys.exit(1)
        lm_times.append(t_lm)
        rs_times.append(t_rs)

    lm_med = statistics.median(lm_times)
    rs_med = statistics.median(rs_times)
    ratio = rs_med / lm_med if lm_med > 0 else 0.0

    lm_kb = os.path.getsize(lm_bin) / 1024.0
    rs_kb = os.path.getsize(rs_bin) / 1024.0
    results.append((b, lm_med, rs_med, ratio, lm_chk, lm_kb, rs_kb))

print("=== Runtime Results (median of {} runs, lower is better) ===".format(runs))
if markdown:
    print("| Benchmark | Lumen (ms) | Rust (ms) | Speedup (Rust / Lumen) | Winner | Checksum |")
    print("|---|---:|---:|---:|---|---|")
    for b, lm, rs, ratio, chk, *_ in results:
        if ratio >= 1.03:
            winner = f"**Lumen ({ratio:.2f}x)**"
        elif ratio <= 0.97:
            winner = f"Rust ({1.0/ratio:.2f}x)"
        else:
            winner = "Tie (~1.00x)"
        print(f"| `{b}` | {lm:.2f} | {rs:.2f} | {ratio:.2f}x | {winner} | `{chk}` |")
else:
    print(f"{'Benchmark':<22} {'Lumen (ms)':>11} {'Rust (ms)':>11} {'Speedup':>9}  {'Winner':<18} Checksum")
    print("-" * 88)
    for b, lm, rs, ratio, chk, *_ in results:
        if ratio >= 1.03:
            winner = f"Lumen ({ratio:.2f}x)"
        elif ratio <= 0.97:
            winner = f"Rust ({1.0/ratio:.2f}x)"
        else:
            winner = "Tie (~1.00x)"
        print(f"{b:<22} {lm:>11.2f} {rs:>11.2f} {ratio:>8.2f}x  {winner:<18} {chk}")

print("")
print("=== Binary Size Results (smaller is better; all binaries can be made smaller with strip) ===")
if markdown:
    print("| Benchmark | Lumen (KB) | Rust (KB) | Smaller |")
    print("|---|---:|---:|---:|")
    for b, _, _, _, _, lm_kb, rs_kb in results:
        sr = rs_kb / lm_kb if lm_kb > 0 else 0.0
        print(f"| `{b}` | {lm_kb:.1f} | {rs_kb:.1f} | **{sr:.1f}x** |")
else:
    print(f"{'Benchmark':<22} {'Lumen KB':>9} {'Rust KB':>9} {'Smaller':>9}")
    print("-" * 54)
    for b, _, _, _, _, lm_kb, rs_kb in results:
        sr = rs_kb / lm_kb if lm_kb > 0 else 0.0
        print(f"{b:<22} {lm_kb:>9.1f} {rs_kb:>9.1f} {sr:>8.1f}x")
PY
