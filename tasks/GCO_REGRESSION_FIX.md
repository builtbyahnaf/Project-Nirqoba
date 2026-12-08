# Nirqoba — GC Optimization Regression Correction

**Project Owner:** Muhammad Tahmid Ahnaf (@builtbyahnaf)  
**Scope:** Corrective implementation of GC 1.1–1.5  
**Priority:** Critical

## Objective

The latest GC 1.1–1.5 implementation introduced significant performance regressions, particularly in Test 02 (recursive tree construction and traversal).

The primary identified hotspot is `rebuild_pointer_root_slots()` inside `nrq_gc_root_frame_end()`. Consider it merely as an ambiguous hint, not a confirmation.

The implementation currently clears and reconstructs the entire pointer-root index whenever a GC-instrumented frame exits. This introduces repeated work proportional to the number of remaining active roots and causes severe overhead in recursive workloads.

The architectural investigation is complete. Correct the implementation directly.

## 1. Critical: Fix GC 1.3

Inspect `nrq_gc_root_frame_end()` and the shadow-stack implementation.

Replace full pointer-root index reconstruction with incremental removal.

Requirements:

- Use the root-frame checkpoint to identify roots belonging to the exiting frame.
- Remove only roots introduced after that checkpoint.
- Update `pointer_root_slots` incrementally.
- Preserve outer-frame roots.
- Preserve duplicate-registration semantics if multiple root entries can refer to the same slot.
- Avoid scanning or rehashing all remaining active roots.
- Preserve collector-safe root enumeration and synchronization.
- Preserve correct nested-frame, recursive-call and exception-unwinding behavior.

Do not simply remove synchronization or weaken root tracking.

Target complexity: root-frame destruction should scale with the number of roots owned by the exiting frame, not the total number of active roots.

## 2. Audit GC 1.1–1.2

Inspect the atomic safepoint and thread-local mutator lifecycle implementations.

Correct any unnecessary synchronization introduced into ordinary execution.

Requirements:

- No global mutex acquisition on the normal safepoint fast path when no collection is requested.
- No repeated global registration for nested mutator entry.
- No repeated global unregistration for nested mutator exit.
- Preserve correct collection coordination during entry/exit races.
- Preserve TLAB publication and thread lifecycle invariants.

## 3. Audit GC 1.4

Inspect the optimized write barrier and remembered-buffer implementation.

Requirements:

- Avoid unnecessary global synchronization during collector-idle reference stores.
- Preserve concurrent marking correctness.
- Preserve generational old-to-young tracking.
- Ensure remembered buffers are safely published and drained.
- Avoid unnecessary buffer processing and synchronization.
- Handle collection phase transitions safely.

Do not bypass required barriers.

## 4. Audit GC 1.5

Inspect rooted allocation and TLAB changes.

Requirements:

- Remove redundant root validation where safely possible.
- Preserve root visibility during allocation-triggered collection.
- Avoid unnecessary synchronization on the common TLAB allocation path.
- Preserve allocation metadata and object publication correctness.
- Handle TLAB refill, retirement and thread termination correctly.

## 5. Scope restrictions

- Preserve the existing GC architecture.
- Do not introduce a replacement collector.
- Do not rewrite unrelated compiler or runtime components.
- Do not modify benchmark workloads or reference implementations.
- Do not change language semantics or memory ownership rules.
- Do not undo all five upgrades indiscriminately.
- Do not introduce speculative optimizations unrelated to the identified regressions.

## 6. Testing restrictions

**Do not run benchmarks until explicitly authorized by the project owner.**

You may:
- Compile the compiler and runtime.
- Run existing correctness tests.
- Add focused regression tests.
- Run GC stress tests for correctness.
- Use sanitizers where supported.
- Inspect LLVM IR and generated assembly when needed.

Do not execute `stress_test_2` or other performance benchmarks until user says so.

## 7. Required regression tests

Add or update correctness tests covering:

- Deeply nested root frames.
- Recursive managed functions.
- Multiple roots per frame.
- Duplicate root-slot registration, if supported.
- Nested frame destruction.
- Early returns and exception unwinding.
- Collection while other threads modify roots.
- Thread termination with active or pending root state.
- Remembered-buffer publication and draining.
- Allocation-triggered collection.

## 8. Final report

Report:

1. Exact root cause and affected source locations.
2. Files modified.
3. How incremental root removal works.
4. How duplicate root registrations are handled.
5. Other synchronization or hot-path corrections made.
6. Correctness tests executed and their actual results.
7. Remaining risks or incomplete work.
8. Explicitly state that no benchmarks were run.

The report must be saved in reports/performance/

Do not claim performance improvements without measurements.

**The goal is to correct the regressions while retaining the intended GC 1.1–1.5 optimization goals.**