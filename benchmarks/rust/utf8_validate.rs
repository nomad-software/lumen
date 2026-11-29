// Benchmark: utf8_validate
// Validates 200 MB of mixed ASCII + multi-byte UTF-8 text (20 passes x 10 MB)
// using `std::str::from_utf8`.

use std::time::Instant;

fn main() {
    let mut data = Vec::with_capacity(10_000_000);
    let chunk = "Hello, world! Systems programming with UTF-8: café, naïve, 日本語, 🚀!\n".as_bytes();
    while data.len() + chunk.len() <= 10_000_000 {
        data.extend_from_slice(chunk);
    }

    let mut ok_count: u64 = 0;
    let t0 = Instant::now();
    for _ in 0..20 {
        if std::str::from_utf8(std::hint::black_box(&data)).is_ok() {
            ok_count += 1;
        }
    }
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH utf8_validate {:.6} {}", elapsed_ms, ok_count);
}
