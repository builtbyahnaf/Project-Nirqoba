# Phase 0.961-beta — H0 Whole-Page Shared Sweep, Inline STW Safepoints & Monotonic Sub-ms Timers

Release label `0.957-beta` -> `0.961-beta`. Eliminated the two remaining
runtime/codegen bottlenecks identified in Stress Test 6 (`Collect` per-object
fallback on `shared_table` H0 pages and loop-backedge out-of-line
`nrq_gc_safepoint()` calls) and added QPC-backed monotonic microsecond and
nanosecond timers (`time.now_us`, `time.now_ns`).

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | Declared `nrq_time_now_us()` and `nrq_time_now_ns()` C ABI monotonic clocks | `runtime/include/nirqoba/runtime/system.h` |
| 2 | Implemented overflow-safe QPC-backed `nrq_time_now_us` / `nrq_time_now_ns` on Windows | `runtime/src/system_windows.cpp` |
| 3 | Type-checked `time.now_us()` and `time.now_ns()` zero-arg builtins | `compiler/lib/Sema/TypeChecker.cpp` |
| 4 | Classified and lowered `time.now_us` / `time.now_ns` as collection-free `nounwind willreturn` intrinsics | `compiler/include/nirqoba/Lowering/RuntimeAttributes.h`, `compiler/lib/Lowering/TirToMlir.cpp` |
| 5 | Factored `page_has_per_object_shared_entries` and added `h0_shared_table_fits_slot` + `release_h0_page_shared_fields_locked` | `runtime/src/gc.cpp` |
| 6 | Enabled whole-page `all_dead` sweep fast path for H0 pages with uniform `shared_table` (skipping prior-cycle holes and avoiding per-object atomic bitmap/span churn) | `runtime/src/gc.cpp` |
| 7 | Exposed `stw_requested` at offset 20 of `NrqGcInlineConfig` and unified STW stop/resume/park handshakes onto it as the single atomic source of truth | `runtime/include/nirqoba/runtime/gc_inline.h`, `runtime/src/gc.cpp` |
| 8 | Marked `nrq_gc_safepoint` `cold`, inlined `stw_requested` acquire poll in `TirToMlir.cpp`, detached cold poll/park blocks, and tuned `kSafepointInterval` from `64` -> `1024` with branch weights | `compiler/include/nirqoba/Lowering/RuntimeAttributes.h`, `compiler/lib/Lowering/TirToMlir.cpp` |
| 9 | Added 7 C++ unit/pipeline/concurrency stress tests and 3 `.nrqba` integration fixtures | `tests/unit/`, `tests/integration/positive/` |
| 10 | Upgraded Stress Test 6 to `time.now_us()` and re-ran 15x cross-language suite | `benchmarks/stress_test_6/` |
| 11 | Bumped compiler/runtime release label to `0.961-beta` | `CMakeLists.txt`, `docs/VERSION_LOG.md` |

## Verification Gates (`RelWithDebInfo`)

- **Compiler version:** `nirqoba compiler version 0.961-beta (Phase 16)`
- **C++ Unit Suite (`nirqoba_unit_tests.exe`):** **596/596 passed** (0 failures)
- **Integration & Memory-Model Suite (`tests/run_tests.py`):** **954/954 passed** (0 failures, 0 skipped)
- **Concurrency Stress Gate (`GcThreadStressTest` x 100 consecutive runs):** **100/100 passed (0 failures)**
- **Stress Test 6 (400,000 × 16-byte `CycleNode`, medians across 15 runs, `-O2`):**
  - **Alloc:** `3.893 ms` (**3.01× faster than C**, **3.21× faster than C++**, **3.12× faster than Rust**)
  - **Traverse:** `0.500 ms` (**1.37× faster than C**, **1.38× faster than C++**, **1.81× faster than Rust**)
  - **Collect:** `0.779 ms` (**15.4× faster than `0.957-beta`**, **8.53× faster than C**, **9.32× faster than C++**, **9.81× faster than Rust**)
  - **Total In-Process:** `5.172 ms` (**3.71× faster than C**, **3.95× faster than C++**, **3.93× faster than Rust**)
  - **Wall Clock:** `23.708 ms` (**1.59× faster than C**, **1.61× faster than C++**, **1.59× faster than Rust**)
  - **Peak RSS:** `19.23 MiB` (**19.6% lower than C/C++/Rust's `23.91–23.93 MiB`**)
