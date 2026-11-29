// Benchmark: mandelbrot_parallel
// 4-thread parallel Mandelbrot set (2400x2400, max_iter=200) using `std::thread::scope`.

use std::time::Instant;

fn mandel_rows(y_start: i32, y_end: i32, w: i32, h: i32, max_iter: i32) -> u64 {
    let inv_w = 3.0 / (w as f64);
    let inv_h = 2.4 / (h as f64);
    let mut total: u64 = 0;
    for py in y_start..y_end {
        let ci = (py as f64) * inv_h - 1.2;
        for px in 0..w {
            let cr = (px as f64) * inv_w - 2.0;
            let mut zr = 0.0f64;
            let mut zi = 0.0f64;
            let mut it: i32 = 0;
            while it < max_iter {
                let zr2 = zr * zr;
                let zi2 = zi * zi;
                if zr2 + zi2 > 4.0 {
                    break;
                }
                zi = 2.0 * zr * zi + ci;
                zr = zr2 - zi2 + cr;
                it += 1;
            }
            total += it as u64;
        }
    }
    total
}

fn main() {
    let w: i32 = 2400;
    let h: i32 = 2400;
    let max_iter: i32 = 200;
    let mut res = [0u64; 4];

    let t0 = Instant::now();
    std::thread::scope(|s| {
        let h0 = s.spawn(|| mandel_rows(0, 600, w, h, max_iter));
        let h1 = s.spawn(|| mandel_rows(600, 1200, w, h, max_iter));
        let h2 = s.spawn(|| mandel_rows(1200, 1800, w, h, max_iter));
        let h3 = s.spawn(|| mandel_rows(1800, 2400, w, h, max_iter));
        res = [
            h0.join().unwrap(),
            h1.join().unwrap(),
            h2.join().unwrap(),
            h3.join().unwrap(),
        ];
    });
    let total: u64 = res.iter().sum();
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    println!("BENCH mandelbrot_parallel {:.6} {}", elapsed_ms, total);
}
