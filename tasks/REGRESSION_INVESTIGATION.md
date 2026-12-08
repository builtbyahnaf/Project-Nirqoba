# PO-27 Incident: Runtime Execution Hang Investigation

**Project:** Nirqoba  
**Authoritative project owner:** Muhammad Tahmid Ahnaf (`@builtbyahnaf`)  
**Scope:** Runtime deadlock / execution hang  
**Affected executables:** `01_nirqoba.exe`, `02_nirqoba.exe`, `03_nirqoba.exe`

## 1. Incident

All three generated Nirqoba stress-test executables hang during execution. Compilation completes successfully.

This is a runtime execution failure. Do not treat it as a compiler frontend or build-system issue without evidence.

## 2. Immediate restrictions

- Do NOT begin PO-28.
- Do NOT redesign the garbage collector.
- Do NOT replace the hybrid memory architecture.
- Do NOT remove synchronization, barriers, safepoints, or root tracking to improve benchmark results.
- Do NOT suppress deadlocks with arbitrary timeouts or forced unlocks.
- Do NOT declare PO-27 complete based on unit tests alone.
- Do NOT make speculative fixes before identifying the blocking operation.

## 3. Investigation targets

Primary file: `runtime/src/gc.cpp`

Investigate the complete synchronization protocol involving:

- `collection_cycle_mutex`
- `gc_mutex`
- `mutator_mutex`
- `stop_mutators()`
- `wait_for_fast_barriers()`
- `begin_cycle()`
- `run_collection()`
- `nrq_gc_mutator_enter()`
- `nrq_gc_mutator_leave()`
- `nrq_gc_safepoint()`
- Thread-exit cleanup and mutator registry removal
- TLAB publication and buffered pin settlement

Pay particular attention to the scenario where a registered mutator requests collection while another collection is already active.

Prove that this cannot create a wait cycle in which the active collector waits for a mutator that is itself blocked waiting for the collector.

## 4. Required diagnostic implementation

Add temporary, thread-safe diagnostic instrumentation.

Every collection transition must report:

- Thread ID
- Cycle ID
- Current collection phase
- Lock acquisition and release
- Mutator registration state
- Barrier depth
- Parked mutator count
- Collection request state

Implement a configurable progress watchdog. When a phase exceeds its allowed duration, report the stalled phase and relevant thread state.

The watchdog must not modify synchronization behavior or force progress.

## 5. Reproduction requirements

Create isolated runtime tests for:

1. GC initialization and shutdown.
2. One allocation followed by full collection.
3. Rooted allocation followed by collection.
4. Two registered mutators with concurrent collection.
5. Multiple simultaneous collection requests.
6. Mutator thread exit during collection.
7. Repeated TLAB allocation, publication, and collection.
8. Repeated collection under sustained allocation.

Every test must have a timeout and report its last completed phase.

## 6. Evidence before fixing

Before changing production synchronization, provide:

- Exact blocking call stacks, where reproducible.
- A thread/lock wait-for graph.
- The last completed collection phase.
- The responsible source locations.
- A concrete explanation of the deadlock or stall.
- A minimal reproducer.

If the issue is intermittent, repeat the reproducer and retain diagnostic logs.

## 7. Fix requirements

Implement the smallest correct fix supported by the evidence.

Preserve:

- Precise object tracing.
- Root correctness.
- TLAB publication guarantees.
- Transfer-pin correctness.
- Mutator lifecycle correctness.
- Lock-order invariants.
- Hybrid memory-management semantics.

Add a regression test that fails against the broken behavior and passes against the corrected implementation.

## 8. Acceptance criteria

PO-27 cannot be declared complete until:

- All runtime regression tests pass.
- All three Nirqoba stress-test executables complete.
- Checksums and object-reclamation assertions pass.
- Repeated executions do not hang.
- No data races or deadlocks are introduced.
- Performance is measured against the established baseline.
- Diagnostic instrumentation can be disabled cleanly for release builds.

## 9. Final report

Create `reports/performance/po-27-runtime-hang-investigation.md`.

Include:

- Root cause.
- Reproduction steps.
- Affected synchronization paths.
- Before/after behavior.
- Exact source files changed.
- Tests added and their results.
- Performance impact.
- Remaining risks.

**Important:** Report only verified results. If the root cause remains unknown, explicitly state that PO-27 is still blocked. Do not fabricate successful tests or claim completion.