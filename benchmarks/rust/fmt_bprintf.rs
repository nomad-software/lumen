// Benchmark: fmt_bprintf
// Zero-allocation stack-buffer formatting: 500,000 structured records formatted
// via `std::io::Write` (`write!`) into a 128-byte stack buffer.

use std::io::Write;
use std::time::Instant;

fn main() {
    let mut buf = [0u8; 128];
    let n: i64 = 500_000;
    let mut total_len: u64 = 0;

    let t0 = Instant::now();
    for i in 0..n {
        let mut cur = &mut buf[..];
        let _ = write!(cur, "id={} val={} tag={}", i, (i * 7 + 3) as u64, "ok");
        let written = 128 - cur.len();
        total_len += (written as u64) + (buf[0] as u64) + (buf[written - 1] as u64);
    }
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH fmt_bprintf {:.6} {}", elapsed_ms, total_len);
}
