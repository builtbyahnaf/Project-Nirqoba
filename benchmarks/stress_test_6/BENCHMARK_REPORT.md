# Stress Test 6 - H0 TLAB 400k Cyclic-Node Benchmark Report

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)  
**Date:** 2026-12-03  
**Suite:** `benchmarks/stress_test_6`  
**Status:** Complete; 90 benchmark processes validated (6 languages × 15 repeats; Java skipped — JDK 25 not installed)

---

## 1. Executive Summary

On the 400,000 × 16-byte `CycleNode` workload (the exact shape behind `KD-002`),
**Nirqoba `0.961-beta`** — combining the `0.957-beta` inline H0 TLAB bump
allocator with the `0.961-beta` whole-page `all_dead` `shared_table` sweep fast
path, inline `stw_requested` loop safepoint polling, and monotonic `time.now_us()`
timing — beats **every single language tested (C, C++, Rust, JS/V8, Python) in
every single timed phase**:

- **Allocation (`3.893 ms`):** **3.01× faster than C (`11.704 ms`)**, **3.21× faster than C++ (`12.494 ms`)**, **3.12× faster than Rust (`12.129 ms`)**, **7.67× faster than Node.js/V8 (`29.854 ms`)**, and **25.71× faster than Python (`100.106 ms`)**.
- **Traversal (`0.500 ms`):** **1.37× faster than C (`0.687 ms`)**, **1.38× faster than C++ (`0.691 ms`)**, **1.81× faster than Rust (`0.905 ms`)**, **6.10× faster than Node.js/V8 (`3.051 ms`)**, and **19.73× faster than Python (`9.867 ms`)**. Removing 6,250 out-of-line `nrq_gc_safepoint()` calls and 1 ms clock quantization exposes the superior L2/L3 cache density of Nirqoba's contiguous 16-byte headerless H0 pages compared to per-object CRT/system-malloc headers.
- **Collection (`0.779 ms`):** **15.4× faster than Nirqoba `0.957-beta` (`12.000 ms`)**, **8.53× faster than C (`6.643 ms`)**, **9.32× faster than C++ (`7.263 ms`)**, **9.81× faster than Rust (`7.646 ms`)**, **2.60× faster than Node.js/V8 (`2.024 ms`)**, and **12.73× faster than Python (`9.913 ms`)**.
- **Total In-Process (`5.172 ms`):** **3.29× faster than Nirqoba `0.957-beta` (`17.000 ms`)**, **3.71× faster than C (`19.176 ms`)**, **3.95× faster than C++ (`20.405 ms`)**, and **3.93× faster than Rust (`20.338 ms`)**.
- **End-to-End Wall Clock (`23.708 ms`):** **1.59× faster than C (`37.686 ms`)**, **1.61× faster than C++ (`38.146 ms`)**, and **1.59× faster than Rust (`37.630 ms`)**.
- **Peak RSS (`19.23 MiB`):** **19.6% leaner than C/C++/Rust (`23.91–23.93 MiB`)** and **2.51× leaner than Python (`48.28 MiB`)**; only Node.js/V8 (`11.70 MiB`) uses less RSS due to V8 pointer compression.

---

## 2. Results (medians, 15 repeats)

**Command:** `python benchmarks/stress_test_6/run_benchmark.py --repeats 15`  
**Artifact:** [`benchmark_results.json`](benchmark_results.json) (`valid: true`)

| Language | Alloc (ms) | Traverse (ms) | Collect (ms) | Total (ms) | Wall (ms) | Peak RSS (MiB) |
|---|---:|---:|---:|---:|---:|---:|
| C (`cl /O2`) | 11.704 | 0.687 | 6.643 | 19.176 | 37.686 | 23.91 |
| C++ (`cl /O2`) | 12.494 | 0.691 | 7.263 | 20.405 | 38.146 | 23.92 |
| Rust (`rustc -O3`) | 12.129 | 0.905 | 7.646 | 20.338 | 37.630 | 23.93 |
| Python 3.12 | 100.106 | 9.867 | 9.913 | 120.646 | 160.136 | 48.28 |
| JavaScript (Node.js) | 29.854 | 3.051 | 2.024 | 35.021 | 131.535 | 11.70 |
| Nirqoba `0.957-beta` *(baseline)* | 4.000 | 1.000 | 12.000 | 17.000 | 35.286 | 19.33 |
| **Nirqoba `0.961-beta`** | **3.893** | **0.500** | **0.779** | **5.172** | **23.708** | **19.23** |
