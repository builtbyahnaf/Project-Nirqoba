# Stress Test 6 - H0 TLAB 400k Cyclic-Node Benchmark Report

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)  
**Date:** 2026-12-02  
**Suite:** `benchmarks/stress_test_6`  
**Status:** Complete; 90 benchmark processes validated (6 languages × 15 repeats; Java skipped — JDK 25 not installed)

---

## 1. Executive Summary

On the 400,000 × 16-byte `CycleNode` workload (the exact shape behind `KD-002`),
**Nirqoba `0.957-beta`** with the inline H0 TLAB bump-pointer fast path is a
**genuine improvement** over both the prior locked path and the competing
native/managed languages tested:

- **Allocation (`4.000 ms`):** **2.87× faster than C (`11.481 ms`)**, **3.17× faster than C++ (`12.663 ms`)**, **3.13× faster than Rust (`12.510 ms`)**, **7.58× faster than Node.js/V8 (`30.332 ms`)**, and **24.95× faster than Python (`99.805 ms`)**.
- **End-to-end Wall Clock (`35.286 ms`):** Faster than **Rust (`37.681 ms`)**, **C (`38.202 ms`)**, **C++ (`38.502 ms`)**, **Node.js (`132.661 ms`)**, and **Python (`156.663 ms`)**.
- **Peak RSS (`19.33 MiB`):** **~19% leaner than C/C++/Rust (`23.91–23.93 MiB`)** and **2.5× leaner than Python (`48.31 MiB`)**; only Node.js/V8 (`11.70 MiB`) uses less RSS due to V8 pointer compression.
- **Collection (`12.000 ms`):** Slower than manual `free`/`delete`/`drop` (`6.849–7.453 ms`) because Nirqoba runs two full mark-sweep cycles (`gc.collect(); gc.collect();`) over 400,000 objects, yet the **7.5–8.7 ms** allocation savings more than offset the **~5 ms** collection delta.

---

## 2. Results (medians, 15 repeats)

**Command:** `python benchmarks/stress_test_6/run_benchmark.py --repeats 15`  
**Artifact:** [`benchmark_results.json`](benchmark_results.json) (`valid: true`)

| Language | Alloc (ms) | Traverse (ms) | Collect (ms) | Total (ms) | Wall (ms) | Peak RSS (MiB) |
|---|---:|---:|---:|---:|---:|---:|
| C (`cl /O2`) | 11.481 | 0.740 | 6.849 | 19.239 | 38.202 | 23.91 |
| C++ (`cl /O2`) | 12.663 | 0.678 | 6.937 | 20.465 | 38.502 | 23.92 |
| Rust (`rustc -O3`) | 12.510 | 0.895 | 7.453 | 20.346 | 37.681 | 23.93 |
| Python 3.12 | 99.805 | 9.306 | 10.090 | 120.177 | 156.663 | 48.31 |
| JavaScript (Node.js) | 30.332 | 2.736 | 2.030 | 35.025 | 132.661 | 11.70 |
| **Nirqoba `0.957-beta`** | **4.000** | **1.000** | **12.000** | **17.000** | **35.286** | **19.33** |
