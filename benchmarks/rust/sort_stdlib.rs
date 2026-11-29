// Benchmark: sort_stdlib
// Standard-library in-place sort (`slice::sort_unstable`) over 500,000 random i64s.

use std::time::Instant;

fn main() {
    let n: usize = 500_000;
    let mut xs = Vec::with_capacity(n);
    let mut seed: u64 = 0x123456789ABCDEF0u64;
    for _ in 0..n {
        seed = seed
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        xs.push(seed as i64);
    }

    let t0 = Instant::now();
    xs.sort_unstable();
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH sort_stdlib {:.6} {}:{}", elapsed_ms, xs[0], xs[n - 1]);
}
