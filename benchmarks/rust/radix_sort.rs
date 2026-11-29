// Benchmark: radix_sort
// 4-pass 8-bit LSD radix sort over 2,000,000 pseudo-random u32 keys.

use std::time::Instant;

fn main() {
    let n: usize = 2_000_000;
    let mut xs = Vec::with_capacity(n);
    let mut tmp = vec![0u32; n];
    let mut seed: u64 = 0xDEADBEEFCAFEBABEu64;
    for _ in 0..n {
        seed = seed
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        xs.push((seed >> 32) as u32);
    }

    let mut counts = [0usize; 256];
    let t0 = Instant::now();
    for pass in 0..4u32 {
        let shift = pass * 8;
        counts.fill(0);
        for i in 0..n {
            let b = ((xs[i] >> shift) & 255) as usize;
            counts[b] += 1;
        }
        let mut sum: usize = 0;
        for i in 0..256 {
            let c = counts[i];
            counts[i] = sum;
            sum += c;
        }
        for i in 0..n {
            let v = xs[i];
            let b = ((v >> shift) & 255) as usize;
            let pos = counts[b];
            tmp[pos] = v;
            counts[b] = pos + 1;
        }
        std::mem::swap(&mut xs, &mut tmp);
    }
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    let chk = (xs[0] as u64) ^ ((xs[n / 2] as u64) << 16) ^ (xs[n - 1] as u64);
    println!("BENCH radix_sort {:.6} {}", elapsed_ms, chk);
}
