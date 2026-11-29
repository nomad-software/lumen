// Benchmark: game_of_life
// 512x512 Conway's Game of Life (2D 8-neighbor byte stencil, 400 generations).
// Uses safe, bounds-checked row slices (zero `unsafe`).

use std::time::Instant;

fn life_step(cur: &[u8], nxt: &mut [u8], w: usize, h: usize) {
    for y in 1..(h - 1) {
        let up = &cur[(y - 1) * w..y * w];
        let mid = &cur[y * w..(y + 1) * w];
        let dn = &cur[(y + 1) * w..(y + 2) * w];
        let out = &mut nxt[y * w..(y + 1) * w];
        for x in 1..(w - 1) {
            let nb = up[x - 1] + up[x] + up[x + 1]
                   + mid[x - 1] + mid[x + 1]
                   + dn[x - 1] + dn[x] + dn[x + 1];
            out[x] = if nb == 3 || (mid[x] == 1 && nb == 2) { 1 } else { 0 };
        }
    }
}

fn main() {
    let w: usize = 512;
    let h: usize = 512;
    let sz = w * h;
    let mut cur = Vec::with_capacity(sz);
    let mut nxt = vec![0u8; sz];
    let mut seed: u64 = 42;
    for _ in 0..sz {
        seed = seed.wrapping_mul(6364136223846793005).wrapping_add(1);
        cur.push(if (seed >> 62) == 0 { 1 } else { 0 });
    }

    let t0 = Instant::now();
    for _ in 0..400 {
        life_step(&cur, &mut nxt, w, h);
        std::mem::swap(&mut cur, &mut nxt);
    }
    let alive: u64 = cur.iter().map(|&x| x as u64).sum();
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH game_of_life {:.6} {}", elapsed_ms, alive);
}
