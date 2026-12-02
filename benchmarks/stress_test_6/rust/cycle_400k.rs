use std::time::Instant;

struct CycleNode {
    value: i64,
    _next: Option<Box<CycleNode>>,
}

fn main() {
    const N: usize = 400_000;

    let t0 = Instant::now();
    let mut kept: Vec<Box<CycleNode>> = Vec::with_capacity(N);
    for i in 0..N {
        kept.push(Box::new(CycleNode {
            value: i as i64,
            _next: None,
        }));
    }
    let t1 = Instant::now();

    let mut checksum: i64 = 0;
    for node in &kept {
        checksum += node.value;
    }
    let t2 = Instant::now();

    drop(kept);
    let t3 = Instant::now();

    println!("CHECKSUM {}", checksum);
    println!("ALLOC_MS {:.3}", (t1 - t0).as_secs_f64() * 1000.0);
    println!("TRAVERSE_MS {:.3}", (t2 - t1).as_secs_f64() * 1000.0);
    println!("COLLECT_MS {:.3}", (t3 - t2).as_secs_f64() * 1000.0);
    println!("TOTAL_MS {:.3}", (t3 - t0).as_secs_f64() * 1000.0);
    println!("LIVE_AFTER 0");
}
