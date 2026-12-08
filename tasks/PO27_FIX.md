# PO-27A — SlotIndex Tombstone Growth Regression Fix

**Project:** Nirqoba  
**Authoritative owner:** Muhammad Tahmid Ahnaf (@builtbyahnaf)  
**Priority:** Critical  
**Scope:** `runtime/src/gc.cpp`, `SlotIndex`

## Objective

Fix the CPU-bound execution hang and pathological memory growth introduced by the custom `SlotIndex` implementation in commit `0b2d457`.

The investigation identified tombstone-driven capacity growth as the primary root-cause candidate. The original GC synchronization deadlock hypothesis has been retracted based on live GDB evidence.

## Required implementation

1. Replace unconditional capacity doubling with occupancy-aware rehashing.
2. When live occupancy is high, grow the table.
3. When tombstones cause the load threshold to be exceeded but live occupancy is low, compact at the existing capacity.
4. Preserve all existing lookup, insertion, deletion, and root-tracking semantics.
5. Preserve overflow checks and allocation-failure handling.
6. Ensure unsuccessful lookups always terminate, even under collision-heavy conditions.

Use the existing `PageDirectory` rehash policy as a reference, but do not blindly copy it without checking `SlotIndex` invariants.

## Required tests

- Repeated insert/release with one live entry.
- Repeated insert/release with several live entries.
- Genuine live-entry capacity growth.
- Collision-heavy insertion and lookup.
- Repeated slot-address reuse.
- Lookup after same-capacity compaction.
- Lookup after capacity growth.
- Empty-table behavior.
- Full-table unsuccessful lookup termination.
- Capacity-overflow handling.

Tests must exercise the actual `SlotIndex` implementation.

## Required instrumentation

Expose test-only diagnostics for:

- Current capacity.
- Live entry count.
- Tombstone count.
- Rehash count.
- Same-capacity compaction count.
- Capacity-growth count.
- Maximum probe length.

Do not leave expensive diagnostics enabled in release builds.

## Benchmark validation

After unit tests pass:

1. Rebuild the compiler and runtime.
2. Regenerate all three stress-test executables.
3. Run each executable independently.
4. Confirm completion within a reasonable timeout.
5. Validate checksums and object reclamation.
6. Repeat execution to detect intermittent failures.
7. Run the complete Stress Test 2 suite.

Do not optimize other GC subsystems during this fix.

## Acceptance criteria

- No unbounded tombstone-driven capacity growth.
- Table capacity tracks peak concurrent live entries rather than historical insertion count.
- No infinite probe loops.
- No memory corruption or lost root registrations.
- No regression in collection correctness.
- All three stress-test executables complete.
- Performance results are reproducible.

## Reporting

Create `reports/performance/po-27a-slot-index-regression-fix.md`.

Include the root cause, exact changes, before/after capacity traces, probe statistics, tests, benchmark results, and remaining limitations.

**Authority:** Muhammad Tahmid Ahnaf (@builtbyahnaf) is the project owner and final decision-maker. Coding agents must not modify this plan, change its acceptance criteria, or claim completion without verified evidence. Any proposed deviation requires explicit owner approval.