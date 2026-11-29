// Benchmark: spectral_norm
// Spectral norm approximation (N = 2000, 10 power iterations).

use std::time::Instant;

#[inline]
fn eval_a(i: usize, j: usize) -> f64 {
    let ij = i + j;
    1.0 / ((ij * (ij + 1) / 2 + i + 1) as f64)
}

fn mult_av(n: usize, v: &[f64], out: &mut [f64]) {
    for i in 0..n {
        let mut s = 0.0;
        for j in 0..n {
            s += eval_a(i, j) * v[j];
        }
        out[i] = s;
    }
}

fn mult_atv(n: usize, v: &[f64], out: &mut [f64]) {
    for i in 0..n {
        let mut s = 0.0;
        for j in 0..n {
            s += eval_a(j, i) * v[j];
        }
        out[i] = s;
    }
}

fn main() {
    let n: usize = 2000;
    let mut u = vec![1.0f64; n];
    let mut v = vec![0.0f64; n];
    let mut tmp = vec![0.0f64; n];

    let t0 = Instant::now();
    for _ in 0..10 {
        mult_av(n, &u, &mut tmp);
        mult_atv(n, &tmp, &mut v);
        mult_av(n, &v, &mut tmp);
        mult_atv(n, &tmp, &mut u);
    }
    let mut vbv = 0.0;
    let mut vv = 0.0;
    for i in 0..n {
        vbv += u[i] * v[i];
        vv += v[i] * v[i];
    }
    let res = (vbv / vv).sqrt();
    let elapsed_ms = t0.elapsed().as_nanos() as f64 / 1_000_000.0;
    let chk = (res * 1_000_000_000.0) as u64;
    println!("BENCH spectral_norm {:.6} {}", elapsed_ms, chk);
}
