// Benchmark: nqueens
// 14-Queens solution counting via bitmask recursive backtracking.

use std::time::Instant;

fn dfs(cols: u32, diag1: u32, diag2: u32, all: u32) -> u64 {
    if cols == all {
        return 1;
    }
    let mut count: u64 = 0;
    let mut avail = all & !(cols | diag1 | diag2);
    while avail != 0 {
        let bit = avail & avail.wrapping_neg();
        avail ^= bit;
        count += dfs(cols | bit, (diag1 | bit) << 1, (diag2 | bit) >> 1, all);
    }
    count
}

fn main() {
    let n: u32 = 14;
    let all: u32 = (1u32 << n) - 1;

    let t0 = Instant::now();
    let solutions = dfs(0, 0, 0, all);
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH nqueens {:.6} {}", elapsed_ms, solutions);
}
