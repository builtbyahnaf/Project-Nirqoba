# Stress Test 6 - Methodology

## Workload

Each implementation allocates **400,000** 16-byte `CycleNode` records
(`int64_t value` + pointer/reference `next`), stores them in a dynamic
container, sums `value` across all 400,000 elements (`CHECKSUM = 79999800000`),
drops the container, and forces full reclamation (`free` / `delete` / `drop` /
`gc.collect()` / `global.gc()`).

## Timing & Measurement

- **In-process phase timers:** `ALLOC_MS`, `TRAVERSE_MS`, `COLLECT_MS`, and
  `TOTAL_MS` are measured inside each process using high-resolution timers
  (`QueryPerformanceCounter` in C, `std::chrono::steady_clock` in C++,
  `std::time::Instant` in Rust, `time.perf_counter()` in Python,
  `performance.now()` in Node.js, and `time.now()` in Nirqoba).
- **External process metrics:** `WALL_MS` (process creation to exit) and
  `PEAK_RSS_MIB` (`GetProcessMemoryInfo` `PeakWorkingSetSize`) are recorded by
  `run_benchmark.py` for every repeat.
- **Interleaved execution:** Each repeat `1..15` runs all languages sequentially
  in fixed order (`c`, `cpp`, `rust`, `python`, `js`, `nirqoba`) to equalize
  thermal and OS scheduler state.
- **Validation:** Every run must exit `0` and print `CHECKSUM 79999800000` and
  `LIVE_AFTER 0`.

## Toolchain Limitations

- `javac` / JDK 25 was not present at `C:\Users\USER\.gradle\jdks\eclipse_adoptium-25-amd64-windows.2`
  on this host, so the Java track (`java/BenchmarkCycle400k.java`) was skipped
  by `run_benchmark.py` with an explicit warning.
