# Stress Test 6 - H0 TLAB 400k Cyclic-Node Benchmarks

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This directory contains a controlled, reproducible comparison of Nirqoba's
`0.961-beta` inline H0 TLAB allocator, whole-page `all_dead` `shared_table`
sweep fast path, and inline STW safepoint polling against C, C++, Rust,
Python, and JavaScript (plus a Java track when JDK 25 is installed) on the
KD-002 workload: **400,000 16-byte cyclic-capable `CycleNode` objects**.

The measured numbers are in [`BENCHMARK_REPORT.md`](BENCHMARK_REPORT.md). The
fairness rules, timing protocol, validation, and limitations are documented in
[`METHODOLOGY.md`](METHODOLOGY.md). Machine-readable results are in
[`benchmark_results.json`](benchmark_results.json).

## Test matrix

| Language | Source |
|---|---|
| Nirqoba | `nirqoba/cycle_400k.nrqba` |
| C | `c/cycle_400k.c` |
| C++ | `cpp/cycle_400k.cpp` |
| Rust | `rust/cycle_400k.rs` |
| Java | `java/BenchmarkCycle400k.java` |
| Python | `python/cycle_400k.py` |
| JavaScript | `js/cycle_400k.js` |

Every track measures the same phases **inside the process**:

- allocation of 400,000 16-byte `CycleNode` objects into a dynamic container,
- linear traversal and deterministic checksum (`79999800000`),
- reclamation / full garbage collection,
- end-to-end process wall clock and peak working set (RSS).

## Quick start

```powershell
python benchmarks/stress_test_6/run_benchmark.py --repeats 15
```
