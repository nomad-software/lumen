// Benchmark: string_search
// Substring search across a ~4 MB structured log corpus (50 passes x 4 patterns)
// using `str::matches().count()`.

use std::time::Instant;

fn main() {
    let line = "2026-12-13T12:34:56Z INFO worker=07 request_id=9f8a7b6c path=/api/v1/items status=200 latency_ms=14\n";
    let err_line = "2026-12-13T12:34:56Z ERROR worker=07 request_id=9f8a7b6c path=/api/v1/orders status=503 latency_ms=912\n";
    let mut buf = String::with_capacity(4_200_000);
    for i in 0..40_000usize {
        if i % 200 == 199 {
            buf.push_str(err_line);
        } else {
            buf.push_str(line);
        }
    }

    let t0 = Instant::now();
    let mut total: u64 = 0;
    for _ in 0..50 {
        total += buf.matches("status=503").count() as u64;
        total += buf.matches("ERROR worker=07").count() as u64;
        total += buf.matches("latency_ms=912").count() as u64;
        total += buf.matches("NONEXISTENT_TOKEN_XYZ").count() as u64;
    }
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH string_search {:.6} {}", elapsed_ms, total);
}
