# PO-27 — Stress Test 2 Regression Correction and Peak-Performance Recovery

**Task:** PO 27 — Runtime/Compiler Regression Investigation and Recovery  
**Priority:** Critical — release-blocking  
**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)
**Target:** Nirqoba 0.186-beta (development), released baseline 0.181-beta  
**Status:** Investigation specification; implementation and benchmark results pending  
**Scope:** `stress_test_2`, GC runtime protocol, compiler GC-effect analysis, mutator-region placement, benchmark-runner reliability

---

## 1. Objective

Restore reliable completion and recover the performance of all three `stress_test_2` workloads before adding further optimization features.

The current development build has been reported to time out in every stress-test workload. Do not treat this as a normal performance-tuning task. A timeout across multiple workloads can indicate a shared runtime bottleneck, repeated global synchronization, a collection-progress defect, or a benchmark-runner failure.

The implementation must:

1. Identify the exact regression introduced between the last known-good build and 0.186-beta.
2. Correct the underlying runtime/compiler causes rather than raising timeouts or weakening workloads.
3. Restore TLAB batching across helper calls and recursive call chains.
4. Remove avoidable global-lock operations from managed-reference handoffs.
5. Preserve GC correctness under recursion, nested frames, explicit collection, and concurrent collection.
6. Make benchmark failures observable and reproducible.
7. Demonstrate performance recovery with controlled, repeatable measurements.

**Do not begin unrelated compiler optimization work until this PO passes its acceptance gates.**

## 2. Repository Evidence and Confirmed Problems

The current repository source contains the following issues. Treat these as confirmed source-level findings; verify whether each is present in the exact local 0.186-beta checkout before changing it.

### 2.1 Transfer-pin buffer slots are not reclaimed when their net delta reaches zero

**Location:** `runtime/src/gc.cpp`

Current implementation characteristics:

- `MutatorState` has a fixed `transfer_pins[32]` buffer and an append-oriented `transfer_pin_count`.
- `find_transfer_delta()` searches every entry below `transfer_pin_count` and returns a matching object even when its delta is zero.
- `nrq_gc_unpin()` decrements a positive pending delta but does not clear the entry or make its slot reusable when the delta reaches zero.
- `nrq_gc_pin_transfer()` appends only while `transfer_pin_count < 32`.
- Once the count reaches 32, later distinct handoffs fall back to `gc_mutex` and `pinned_objects`.

For a workload that repeatedly returns unique managed objects and immediately releases each handoff, the first 32 entries can become zero-delta entries while still occupying the entire buffer. Every later unique return then falls back to global bookkeeping. This is a permanent fast-path cliff until the buffer is drained.

This affects at least the helper-return patterns in Test 01 and Test 02. It is not sufficient to increase the capacity from 32 to a larger constant.

**Required correction:**

1. Define an inactive transfer-pin slot unambiguously. Prefer `object == nullptr` as the empty-slot marker; do not treat a zero-delta entry with a non-null object as active.
2. When a positive delta is decremented to zero, clear the object and make the slot reusable.
3. When a negative delta is incremented to zero, also clear the object and make the slot reusable.
4. Make `find_transfer_delta()` ignore empty slots and zero-delta entries.
5. Reuse empty slots before increasing the logical high-water count.
6. Keep the buffer compact or use a free-slot index only if it is demonstrably cheaper and remains owner-thread-only.
7. When the buffer genuinely has no reusable slot, leave the fast-barrier region before acquiring `gc_mutex`. Under the mutex, settle the mutator's pending deltas in order before applying the new operation. Preserve the existing deadlock-avoidance rule: never wait for `gc_mutex` while holding a fast-barrier region that the collector is waiting to drain.
8. Clear or compact the buffer after a successful drain. Keep the semantics of positive and negative deltas, including repeated pins, repeated unpins, and pin/unpin cancellation.
9. Validate pending TLAB objects correctly. A managed return may refer to an object not yet published in the global object list; cycle preparation must publish TLABs before folding positive transfer pins and enumerating pinned roots.

**Do not silently change pin semantics, pin diagnostics, or the public runtime ABI.**

### 2.2 Mutator-region elision does not correctly cover recursive call graphs

**Location:** `compiler/lib/Lowering/PassPipeline.cpp`, `compiler/lib/Lowering/TirToMlir.cpp`

The current `ElideNestedMutatorRegionsPass` builds a direct call graph and removes a callee's `nrq_gc_mutator_enter`/`leave` pair only when all callers are already covered by an established region. Its current conservative policy prevents recursive functions from qualifying when they call themselves and also have an outside caller.

This is correct but leaves a major performance opportunity unused:

- Test 02's `build_tree` recursively constructs 2,097,151 nodes.
- Test 02's `sum_tree` recursively traverses the same tree.
- The recursive functions can retain mutator enter/leave operations on every activation.
- `nrq_gc_mutator_leave()` on the outermost depth publishes the pending TLAB and drains runtime buffers. Repeated region exits therefore defeat allocation batching.
- A recursive activation can also pay avoidable root-frame and registration work.

**Required correction:**

Replace the all-or-nothing recursive-function treatment with a call-graph solution that handles strongly connected components (SCCs) and externally enterable functions.

1. Build a direct-call graph over generated function definitions.
2. Identify functions that directly use GC and functions whose callees may allocate, collect, or otherwise require the mutator protocol.
3. Propagate GC effects to callers to a fixed point, including recursive SCCs.
4. Condense recursive SCCs into a DAG.
5. Identify externally enterable functions: `main`, externally linked functions, address-taken functions, and any function that may be invoked by native/runtime code.
6. Ensure every externally enterable path establishes a mutator region before executing GC-capable code.
7. Once a region is established, elide redundant nested enter/leave pairs throughout the covered call graph, including recursive edges inside the SCC.
8. Preserve a region boundary for any function that can be entered without an already-established region.
9. Ensure loops in functions that may invoke GC-capable callees still receive the required safepoint observation mechanism. A caller must not become unregistered while a callee allocates or while another thread requests collection.
10. Do not confuse “needs a root frame” with “needs a mutator region.” A function may need a mutator region because it calls an allocating helper while needing no local GC roots itself.

**Important workload example — Test 03:**

`build_cycles()` contains no managed local or managed parameter, but calls `make_one_cycle()` 500,000 times. `make_one_cycle()` allocates managed objects. If only direct managed types determine `uses_gc_mutator_`, the caller does not establish a region and each helper invocation may independently enter/leave the mutator. That publishes tiny TLAB batches repeatedly. The compiler must propagate the callee's GC effects to the caller so the outer loop can keep one region open and poll at safe points.

### 2.3 Benchmark runner loses timeout evidence

**Location:** `benchmarks/stress_test_2/run_benchmark.py`

`run_command()` calls `subprocess.run(..., timeout=...)` but does not catch `subprocess.TimeoutExpired`. A timeout can therefore escape `run_suite()`, terminate the benchmark runner, and prevent the final JSON result from being written.

**Required correction:**

1. Catch `subprocess.TimeoutExpired` for both compilation and execution.
2. Record the command, test ID, implementation, repeat number, timeout duration, elapsed wall time, partial stdout, partial stderr, and timeout status.
3. Write a raw log for the timed-out attempt.
4. Continue to the next selected benchmark where safe; one timed-out process must not erase the results of earlier attempts.
5. Persist a checkpoint after every attempt, using an atomic temporary-file replacement so a crash does not corrupt the previous result file.
6. Never overwrite the previous successful benchmark artifact with a partial or failed run. Use a distinct output path for diagnostic runs.
7. Ensure a timed-out child process is terminated. On Windows, account for child processes rather than assuming that terminating only the immediate process always cleans up the full process tree.
8. Distinguish `timed_out`, `nonzero_exit`, `validation_failed`, and `passed` in machine-readable output.
9. Do not increase the timeout to make a regression appear to pass.

### 2.4 Root-liveness analysis requires a complexity and correctness audit

**Location:** `compiler/lib/Lowering/TirToMlir.cpp`

The current `analyze_gc_root_plan()` includes work whose cost can grow with the number of managed slots, operations, and collection points:

- For each GEP, it scans the managed-slot address sets to find its origin.
- It repeats the GEP propagation loop until no set changes.
- For each managed slot, it scans the function's operations to find loads derived from the slot.
- It checks candidate liveness against collection points.

This is not yet proven to cause the reported runtime timeout; it is a compile-time scalability risk and a correctness-sensitive analysis. Audit it, measure it separately, and avoid mixing a broad rewrite into the immediate runtime recovery unless local evidence identifies it as part of the regression.

The analysis must remain conservative: false-positive roots cost performance; false-negative roots can cause use-after-free.

### 2.5 Collection progress and runtime lock ordering must be verified

**Location:** `runtime/src/gc.cpp`

The collector uses:

- `gc_mutex`
- `collection_cycle_mutex`
- `mutator_mutex`
- per-mutator barrier-depth counters
- a mutator registry and condition variables
- sliced marking and sweeping
- per-mutator TLABs, remembered buffers, and transfer-pin buffers

Audit every fallback path introduced or touched by the fix for lock-order inversion and collector starvation. In particular:

- Never acquire `gc_mutex` while holding a fast-barrier region if the collector can be waiting for that region to drain.
- Never wait for a collection cycle while remaining registered as a running mutator that the active collector is waiting to park.
- Ensure a recursive function can reach a safepoint within the documented bound.
- Ensure TLAB publication and transfer-pin draining happen before the collector enumerates pinned roots.
- Ensure no mutator leaves the registry while its pending TLAB, remembered references, transfer pins, or stack roots are silently discarded.

## 3. Required Investigation Before Editing

The coding agent must first inspect the exact local checkout and produce a short diagnosis note before making changes.

### 3.1 Establish the actual regression boundary

Compare:

- the last known-good local build and source revision, if available;
- released 0.181-beta;
- current 0.186-beta;
- the current Git branch and uncommitted working-tree diff.

Do not rely on version strings inside source files. The author has explicitly stated that version metadata may be inconsistent and will be corrected separately.

Identify the first commit or code change after the known-good baseline that causes each regression. If no known-good local binary or commit is available, say so and establish a controlled baseline rather than inventing one.

### 3.2 Separate compile time from runtime

Record independently:

- compiler process wall time;
- executable process wall time;
- phase timings printed by the benchmark;
- collection time;
- peak working set / memory use;
- exit code or timeout;
- CPU utilization and whether the process is making progress.

A benchmark that spends 600 seconds compiling is not the same failure as one that spends 600 seconds allocating or collecting.

### 3.3 Isolate the three workloads

Run only the Nirqoba implementation for one test at a time, initially with one repeat. Use a diagnostic output path and a timeout that records failure rather than aborting the runner.

Workload characteristics:

| Test | Workload | Main suspected pressure |
|---|---|---|
| 01 | 1,000,000-node managed chain | managed-return pin/unpin, TLAB batching, root handoff |
| 02 | 2,097,151-node recursive tree | recursive mutator regions, managed-return handoff, root frames, marking |
| 03 | 500,000 two-node cycles | helper-call mutator boundaries, TLAB publication, root-frame churn, cycle reclamation |

Do not infer that one defect explains all three. Record the first phase that stalls or becomes disproportionately slow.

### 3.4 Inspect generated IR before and after the compiler changes

For each workload, capture both pre-optimization and optimized LLVM IR.

Count at minimum:

- `nrq_gc_mutator_enter`
- `nrq_gc_mutator_leave`
- `nrq_gc_root_frame_begin`
- `nrq_gc_root_register_frame`
- `nrq_gc_root_register_typed`
- `nrq_gc_root_store`
- `nrq_gc_root_copy`
- `nrq_gc_pin_transfer`
- `nrq_gc_unpin`
- `nrq_gc_safepoint`
- managed allocation calls

Record counts per function and identify whether the recursive/helper functions still contain region enter/leave pairs. Do not use source-level function counts as a substitute for inspecting emitted IR.

## 4. Implementation Work Packages

### 4.1 Fix transfer-pin slot lifecycle

Implement the reusable-slot semantics in §2.1.

Required regression coverage:

- More than 32 unique positive handoffs, each immediately unpinned.
- More than 32 unique handoffs retained until a drain.
- Positive delta returning to zero.
- Negative delta returning to zero.
- Negative delta followed by one or more pins.
- Repeated pins and unpins for the same object.
- Duplicate object handoffs across nested calls.
- A pending object that remains unpublished in the owner's TLAB.
- A full buffer that genuinely contains nonzero entries.
- A collection request racing with pin/unpin activity.
- Mutator leave and thread-exit cleanup with pending deltas.

Add debug-only counters for:
- buffer high-water occupancy;
- reusable/empty slots;
- zero-delta entries (must not remain active);
- genuine full-buffer fallbacks;
- global pin-table operations caused by fallback;
- number of deltas folded per drain.

The ordinary balanced managed-return path must not degrade into one global pin-table operation per return after the first 32 objects.

### 4.2 Fix transitive GC-effect propagation and recursive region elision

Implement the SCC-aware call-graph strategy in §2.2.

Required cases:

- `main → helper → allocating_helper`;
- loop in a non-managed function calling an allocating helper;
- direct recursion;
- mutual recursion;
- recursive SCC with one external entry;
- recursive SCC with multiple external entries;
- address-taken callback;
- public function callable from native code;
- a GC-free helper that must remain free of GC protocol calls;
- a function that needs a mutator region but does not need a root frame.

The compiler must not remove a region from a function that can be entered externally without one. Conversely, it must not retain a region pair on every recursive activation when the entire SCC is already executing inside a valid outer region.

### 4.3 Preserve TLAB batching

After region propagation is fixed:

- Verify that `nrq_gc_mutator_leave()` publishes only at the outermost required boundary, not once per helper invocation.
- Verify that helper calls inside the established region do not force TLAB publication.
- Verify that loop backedges in transitive GC-capable callers retain a bounded safepoint path.
- Verify that explicit collection from a nested callee remains safe.
- Verify that a collection request from another thread is observed within the documented safepoint bound.
- Do not disable safepoints or defer collection indefinitely to improve benchmark numbers.

### 4.4 Audit root liveness and registration without broad semantic changes

Verify that the current root plan correctly handles:

- managed parameters live across a collecting call;
- managed values returned from a call and used after another collection point;
- aggregate values containing multiple managed references;
- derived addresses from managed stack slots;
- values loaded from managed slots;
- branches and loop backedges;
- recursive calls;
- direct and indirect calls;
- explicit `gc.collect()` calls;
- values dead before the next collection point;
- arrays whose element layout contains managed references.

Add focused fixtures that assert both runtime liveness and emitted root protocol. Do not weaken collection-point classification to reduce root counts.

### 4.5 Repair benchmark-runner failure handling

Implement the changes in §2.3 and add unit tests for:

- command succeeds;
- command exits nonzero;
- command times out before producing output;
- command times out after partial stdout;
- command times out after partial stderr;
- compilation timeout;
- execution timeout;
- checkpoint survives a simulated interruption;
- a later benchmark still runs after an earlier timeout;
- previous successful JSON is not overwritten by a failed diagnostic run.

### 4.6 Add focused diagnostic benchmarks

Keep the existing benchmark workloads unchanged. Add separate microbenchmarks or probes for:

1. Direct allocation in one function with no helper-return handoff.
2. Allocation through a helper returning a managed pointer.
3. Allocation through a recursive helper.
4. Allocation through a void helper called repeatedly from a non-managed loop.
5. Pin/unpin throughput for more than 32 unique objects.
6. Root registration and frame teardown with 1, 2, 8, 32, and 64 roots.
7. Collection time for a fixed graph with different allocation batch sizes.

These are diagnostic probes. They must not replace or weaken `stress_test_2`.

## 5. Correctness Invariants — Non-Negotiable

1. A managed object remains reachable whenever a live managed value can be observed after a collection point.
2. A managed return is protected until the caller either publishes it into a root or releases the handoff.
3. A pending TLAB object may be pinned before publication, but it must become visible before pinned-root enumeration.
4. Positive and negative transfer-pin deltas preserve the exact net pin count.
5. An empty transfer-pin slot cannot be mistaken for a live delta.
6. A transfer-pin fallback cannot deadlock with collector barrier draining.
7. A mutator region is established before any code in that execution path can allocate or access GC-managed state.
8. A function callable from outside the generated call graph establishes its own region unless the ABI explicitly guarantees that the caller already established one.
9. Recursive and mutually recursive calls preserve one valid outer region without repeatedly entering/leaving it.
10. Safepoint observation remains bounded; no optimization may silently remove the only poll that lets a collector park a mutator.
11. Root frames remain LIFO and duplicate slot registrations preserve their ownership counts.
12. Collection remains correct for both explicit and automatic GC.
13. The benchmark's object counts, checksums, graph shape, collection counts, and reclamation checks remain unchanged.

## 6. Test and Verification Plan

Run tests in this order. Stop and fix failures before proceeding.

### Gate A — Focused runtime tests

- New transfer-pin buffer tests.
- Existing GC unit tests.
- Repeated execution of concurrent GC tests.
- Thread-exit and nested-root-frame tests.
- Debug assertions for transfer-pin buffer invariants.

### Gate B — Compiler protocol tests

- SCC-aware mutator-region tests.
- Transitive GC-effect propagation tests.
- Recursive and mutually recursive fixtures.
- Address-taken/public-entry fixtures.
- Optimized and raw IR assertions for protocol counts.
- Root-liveness correctness fixtures.

### Gate C — General regression suites

- Full unit-test suite.
- Full positive/negative integration suite.
- Existing memory, ownership, arrays, and FFI tests.
- Windows MSVC dev and release configurations where available.

### Gate D — Focused microbenchmarks

Run diagnostic probes and compare:
- direct allocation vs helper return;
- helper return before/after buffer reuse;
- recursive call before/after region elision;
- void helper loop before/after transitive GC-effect propagation.

### Gate E — Stress Test 2

Only after Gates A–D pass:

1. Run Test 01, Nirqoba only, one repeat.
2. Run Test 02, Nirqoba only, one repeat.
3. Run Test 03, Nirqoba only, one repeat.
4. Run the full suite with all implementations and three process repeats.
5. Preserve all raw logs and JSON output under a new timestamped diagnostic directory.
6. Repeat the full suite once more if the first run shows unusual variance.

The author has already run the failing suite, so the coding agent is authorized to execute the benchmark suite after the focused tests pass. Do not fabricate or infer results from source inspection.

## 7. Performance Acceptance Criteria

### 7.1 Functional recovery

- All 3 Nirqoba workloads complete.
- Every expected checksum matches.
- Test 02 retains exactly 2,097,151 live objects after each collection batch.
- Test 03 reclaims all 500,000 cycles.
- No timeout, deadlock, invalid pin, root corruption, or unexpected collection count.
- The benchmark runner records all results and failures without crashing.

### 7.2 Structural recovery

For representative generated IR:

- Recursive calls inside a covered SCC do not repeatedly enter/leave the mutator.
- A caller that repeatedly invokes a GC-allocating helper establishes the region outside the loop.
- The helper-return path does not publish a one-object TLAB batch on every return.
- Balanced transfer-pin deltas reuse slots after reaching zero.
- The common transfer-pin path does not fall back to `gc_mutex` after 32 distinct balanced handoffs.
- Root registration is batched where the frame descriptor path is applicable.
- No redundant `root_copy` is reintroduced for direct pointer roots.

### 7.3 Timing recovery

Use a same-machine, same-toolchain, same-target comparison. Prefer the last known-good 0.181-beta executable/source if available. If it is unavailable, record that limitation and establish a controlled baseline from the best reproducible artifact available.

For each phase, report:
- median;
- minimum and maximum;
- mean and standard deviation;
- per-process wall time;
- peak working set;
- compiler flags and target;
- compiler/runtime commit identifiers.

Acceptance:

- No workload exceeds the configured timeout.
- No workload has an unexplained order-of-magnitude regression relative to the last known-good build.
- The regression fix must not merely move the time from allocation to collection or hide work outside the timed region.
- The final report must show before/after values for every phase and explain any remaining gap.
- Do not claim C++/Rust/Java parity unless the measured result supports it.

A 5% Java-parity target is a later optimization objective, not a reason to falsify the recovery baseline or weaken this PO.

## 8. Benchmark Methodology Corrections

The current runner compiles Nirqoba with `-O3` only. Keep this as the reproducible baseline, but make compiler flags configurable and record the exact command. Do not silently switch the benchmark to `--native`, aggressive IPO, PGO, or another target mode.

Run separate configurations when supported:

- baseline `-O3`;
- host-native target;
- aggressive IPO;
- PGO profile-generate + profile-use.

Do not compare a profile-use build against a baseline build without clearly labeling the configuration.

The benchmark methodology must continue to state the existing fairness limitations:

- Test 01 compares managed allocation/traversal with native allocation baselines; reclamation is not algorithm-equivalent.
- Tests 02 and 03 use embedded mini mark-sweep collectors for C/C++/Rust.
- Java SerialGC is not the same collector algorithm as Nirqoba's non-moving collector.
- Absolute timings are host- and toolchain-specific.

## 9. Non-Goals

Do not use this PO to:

- redesign the GC algorithm;
- introduce a moving or compacting collector;
- implement parallel marking;
- change the language's ownership or managed-reference semantics;
- remove safepoints to improve a benchmark;
- disable GC or pinning in the measured Nirqoba workloads;
- increase buffer capacity as the only transfer-pin fix;
- rewrite the entire compiler optimization pipeline;
- implement new language syntax;
- change the C/C++/Rust/Java benchmark workloads to make Nirqoba look faster;
- update version metadata merely to make the source files appear consistent.

## 10. Required Implementation Report

Create a report under `reports/performance/` using the PO naming convention.

The report must include:

1. Exact regression boundary and commits compared.
2. Root cause for each affected workload.
3. Files changed.
4. Transfer-pin buffer invariants before and after.
5. Call-graph/SCC region analysis and external-entry safety argument.
6. Before/after generated IR counts for each workload.
7. TLAB batch-size evidence.
8. Tests actually executed and exact results.
9. Benchmark commands, flags, machine metadata, raw artifact paths, and complete before/after tables.
10. Timeout/failure-runner test results.
11. Remaining risks and follow-up work.

Clearly label findings as **confirmed**, **measured**, **inferred**, or **not yet verified**. No performance claim may be based only on fewer IR instructions or a successful build.

## 11. Completion Gate

PO-27 is complete only when:

- all correctness gates pass;
- all three Nirqoba stress workloads finish;
- benchmark output is complete and reproducible;
- the transfer-pin fast path remains reusable beyond 32 unique handoffs;
- recursive and helper-heavy workloads retain sensible TLAB batch sizes;
- before/after timings show that the regression has been removed;
- the author-facing report documents the evidence and remaining limitations.

**Do not begin PO-28 until PO-27 has passed.**
