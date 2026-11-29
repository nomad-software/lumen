// Benchmark: fannkuch
// Fannkuch-Redux (N = 11): permutation generation and prefix-flipping kernel.

use std::time::Instant;

fn main() {
    let n: usize = 11;
    let mut perm = [0usize; 11];
    let mut perm1 = [0usize; 11];
    let mut count = [0usize; 11];
    for i in 0..n {
        perm1[i] = i;
    }

    let t0 = Instant::now();
    let mut max_flips: i64 = 0;
    let mut checksum: i64 = 0;
    let mut perm_count: i64 = 0;
    let mut r = n;

    loop {
        while r != 1 {
            count[r - 1] = r;
            r -= 1;
        }
        perm.copy_from_slice(&perm1);

        let mut flips: i64 = 0;
        while perm[0] != 0 {
            let k = perm[0];
            let half = (k + 1) / 2;
            for i in 0..half {
                perm.swap(i, k - i);
            }
            flips += 1;
        }
        if flips > max_flips {
            max_flips = flips;
        }
        if (perm_count & 1) == 0 {
            checksum += flips;
        } else {
            checksum -= flips;
        }
        perm_count += 1;

        let mut done = false;
        loop {
            if r == n {
                done = true;
                break;
            }
            let p0 = perm1[0];
            for i in 0..r {
                perm1[i] = perm1[i + 1];
            }
            perm1[r] = p0;
            count[r] -= 1;
            if count[r] > 0 {
                break;
            }
            r += 1;
        }
        if done {
            break;
        }
    }

    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH fannkuch {:.6} {}:{}", elapsed_ms, checksum, max_flips);
}
