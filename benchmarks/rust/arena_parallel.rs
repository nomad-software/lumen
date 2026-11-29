// Benchmark: arena_parallel
// 8-thread parallel per-request streaming event bucketing using `std::thread::scope`
// and idiomatic stable Rust `std` (`Vec` and `String` on the global allocator).

use std::time::Instant;

fn process_request(req_id: usize) -> u64 {
    let mut buckets: Vec<Vec<u64>> = Vec::new();
    let mut labels: Vec<String> = Vec::new();

    for b in 0..16usize {
        buckets.push(Vec::new());

        let mut lbl = String::new();
        lbl.push_str("bucket:");
        match b & 3 {
            0 => lbl.push_str("alpha"),
            1 => lbl.push_str("beta"),
            2 => lbl.push_str("gamma"),
            _ => lbl.push_str("delta"),
        }
        labels.push(lbl);
    }

    let mut state: u64 = (req_id as u64)
        .wrapping_mul(0x9E3779B97F4A7C15)
        .wrapping_add(0xBF58476D1CE4E5B9);
    for _ in 0..2560usize {
        state = state
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        if (state & 3) != 0 {
            let b = ((state >> 8) & 15) as usize;
            let val = state >> 16;
            buckets[b].push(val);
        }
    }

    let mut acc: u64 = 0;
    for b in 0..16usize {
        let row = &buckets[b];
        let n = row.len();
        if n > 0 {
            acc = acc
                .wrapping_add(row[0])
                .wrapping_add(row[n - 1])
                .wrapping_add(n as u64);
        }
        acc = acc.wrapping_add(labels[b].len() as u64);
    }

    acc
}

fn worker(tid: usize, rounds: usize) -> u64 {
    let mut total: u64 = 0;
    for r in 0..rounds {
        total = total.wrapping_add(process_request(tid * 1_000_000 + r));
    }
    total
}

fn main() {
    let rounds_per_thread: usize = 10_000;
    let mut res = [0u64; 8];

    let t0 = Instant::now();
    std::thread::scope(|s| {
        let handles: Vec<_> = (0..8)
            .map(|tid| s.spawn(move || worker(tid, rounds_per_thread)))
            .collect();
        for (i, h) in handles.into_iter().enumerate() {
            res[i] = h.join().unwrap();
        }
    });
    let total = res.iter().fold(0u64, |a, &b| a.wrapping_add(b));
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH arena_parallel {:.6} {}", elapsed_ms, total);
}
