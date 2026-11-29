// Benchmark: hashmap
// Standard-library hash map: 200,000 i64 inserts followed by 200,000 lookups
// using `std::collections::HashMap` (hashbrown SwissTable + SipHash-1-3).

use std::collections::HashMap;
use std::time::Instant;

fn main() {
    let n: i64 = 200_000;
    let t0 = Instant::now();
    let mut m = HashMap::new();
    for i in 0..n {
        let k = i.wrapping_mul(2654435761) ^ (i >> 7);
        m.insert(k, i);
    }
    let mut sum: i64 = 0;
    for i in 0..n {
        let k = i.wrapping_mul(2654435761) ^ (i >> 7);
        if let Some(&v) = m.get(&k) {
            sum += v;
        }
    }
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH hashmap {:.6} {}", elapsed_ms, sum);
}
