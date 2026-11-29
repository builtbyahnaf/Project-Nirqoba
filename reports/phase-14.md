# Macro Phase 14 — Measured Memory and Collector Optimization

**Version:** `0.791-beta`
**Baseline:** `0.784-beta` (Macro Phase 13 — channels, streams, coroutine locks, timeouts)
**Starting commit:** `a07abf8d`
**Date:** 29 November 2026

## 1. Scope

Phase 14 returns to the performance objectives left open by the CDMM micro-phases, with
the V1.0 language and coroutine runtime in place. The brief was:

| Deliverable | Outcome | Status |
|---|---|---|
| Safe Root-Frame LICM for GC roots | Frame open is per activation; the per-iteration work left in the loop was shared-field registration, now de-locked | Done |
| Adaptive nursery thresholds | 4 MiB floor in place; burst-shaped refinement implemented, measured, reverted | Evaluated |
| H0 TLAB redesign addressing KD-002 | Reachability implemented and probed; the regime still loses to the locked path, so it was reverted | Rejected on measurement |
| Verification | 2 new unit tests, 1 new integration fixture, full suites re-run | Done |
| `stress_test_5` measurement | Wall clock and peak RSS against the pre-optimization baseline | Done |
| Version bump | `0.791-beta`, phase identifier `14` | Done |

The phase was run measurement-first. Every optimization below is either shipped with a
measured win or rejected with the numbers that rejected it.

## 2. The measurement problem: this host is 80 % process creation

`stress_test_5` is a whole-process benchmark: it starts a freshly compiled binary,
times it, and reads the peak working set of that process. Before optimizing anything,
the floor of that metric was measured directly.

| Program | Median wall clock |
|---|---|
| Empty Nirqoba program (compiled, runs nothing) | 17.7 – 19.1 ms |
| Empty C program (`gcc`, runs nothing) | 17.95 ms |
| `stress_test_5` Nirqoba | 23.2 – 24.4 ms |
| `stress_test_5` C reference | 17.5 – 23.4 ms (bimodal host) |

Two conclusions follow, and both shape the rest of this report.

1. **The metric is dominated by a constant that no optimization can touch.** Process
   creation, image load and CRT start-up cost ~18-19 ms for both languages. The
   language work in `stress_test_5` is the difference between the empty program and the
   full program: about 4-5 ms for Nirqoba, about 0-1 ms for C.
2. **Interleaved in-process probes are the only trustworthy instrument.** The host
   alternates between a ~17.5 ms and a ~23 ms cluster from run to run, so the same binary
   measures 5 ms apart in different sessions. Every A/B below therefore interleaves the
   two binaries inside one run and reports medians; no cross-session comparison is used
   as evidence.

`stress_test_5` was split into single-phase builds (`stack`, `pool`, `arena`, `gc`) plus
sub-probes of the collector phase. The result was a surprise that redirected the phase:

| Probe | Median | Work over the empty floor |
|---|---|---|
| empty | 17.67 – 19.01 ms | — |
| `stack` phase only | 18.78 ms | ~0 |
| `pool` phase only | 19.34 ms | ~0 |
| `arena` phase only | 19.06 ms | ~0 |
| `gc` phase only | 25.26 – 25.50 ms | **~5-6 ms** |

Allocation strategy (`stack`, `pool`, `arena`) is free at this scale. The entire
optimizable cost sits in the collector phase, and it splits as:

| Sub-probe (single session, 16 interleaved repetitions) | Median | Delta |
|---|---|---|
| empty | 19.01 ms | — |
| 40 000 collected allocations + array appends | 22.43 ms | +3.42 ms |
| the same plus two explicit `gc.collect()` calls | 24.13 ms | +1.70 ms |
| the phase measured through the real benchmark module | 24.25 ms | +5.24 ms |

Inside the collector, the cycle timing facts (`NRQ_GC_TLAB_DIAG=1`, two cycles) read
`pause_ms=0.31-0.32`, `sweep_ms=0.26-0.27`, `mark_ms=0.00`, `sweep_objs=3136`. A cycle
therefore costs ~0.3 ms and whole-page reclamation is already doing its job: 3 136
objects were swept, not 40 000. **Collections are not the problem.** The ~85 ns per
collected allocation is.

## 3. Step 1 — Safe Root-Frame LICM

The lowering already opens one root frame per activation and keeps the per-iteration
check inline: the frame's roots are live for the whole activation, and the loop body
tests the `packed_state` phase byte instead of crossing into the runtime. The new
`positive/gc_safepoint_tlab_burst` fixture asserts that property: a function that
allocates, collects and re-roots a managed chain inside a loop produces exactly one
`nrq_gc_root_frame_open` per activation, and the chain survives eight collections with
the expected values (`2042` = `512 + 511 + 510 + 509`).

What *was* still crossing into the runtime every iteration is the call the compiler emits
for each collected object with shared fields:
`nrq_gc_register_shared_fields(node, offsets, 1)`. That entry point took **two locks per
object**: the registry lock to intern the offset table, and the heap lock to resolve the
object's page (see §5).

## 4. Step 2 — H0 TLAB and KD-002

KD-002 recorded that the runtime TLAB entry point was 3.5x *slower* than the locked path
and was disabled. The re-entry checklist demands that a compiled allocation-only program
using TLABs reach wall clock ≤ the locked path before the inline bump is implemented.

**Root cause confirmed live.** `gc_phase` had no mutator region at all, so
`nrq_gc_mutator_enter` never ran, so the thread had no TLAB and every allocation took
`allocate_locked` under `gc_mutex`. The region was missing because `function_uses_gc`
decides from the function's own field types, and `CycleNode`'s field is a `shared ptr`
(refcounted, not collector-managed); the tier selector picks collector storage for the
payload anyway. A lowering change now treats a function as collector-using when it
allocates a payload whose structure is cyclic, even if its own field is refcounted.

**With the region open, the TLAB loses.** Interleaved A/B, 14 repetitions, same session:

| Probe | Locked path | TLAB path | Result |
|---|---|---|---|
| 40 000 allocations + appends | 25.50 ms | 29.86 ms | TLAB 4.36 ms slower |
| the same plus two collections | 26.52 ms | 31.82 ms | TLAB 5.30 ms slower |

Peak RSS was equal (1.90 vs 1.91 MiB). The diagnostic report confirms the regime is
exercised rather than skipped: `slow_tlab=40000 slow_locked=0 inline_hits=0`, i.e. the
runtime TLAB entry handled every allocation. Instrumented per-object timing puts
~17 ns in the rooted-allocation validation/barrier band and ~36 ns in the TLAB body
itself, against a locked path that does the same work in one lock acquisition plus a
tail bump.

**Decision.** Revert the reachability change; keep the locked path. KD-002's gate is
still not met on this tree, and shipping the region would have made `stress_test_5`
measurably worse. The measurement is recorded here rather than in the defect log alone
because it is the phase's second-largest result.

## 5. Shipped: shared-field registration without per-object locks

`nrq_gc_register_shared_fields` is emitted once per allocated collected object, so an
object loop calls it per iteration. For a *published* headerless object the call is pure
bookkeeping: a headerless page holds one layout and one table, and the first registration
publishes the table on the page (`page->shared_table`). Every later object on that page
repeats two lock acquisitions to re-establish a fact already recorded.

The publishing thread now keeps a small thread-local record of the page it last published
a table on — page base, offsets table, count and page generation. A repeat that matches
all four returns without touching either lock. The record is only stamped when the page's
own storage carries the table (the second-table-per-page fallback and large pages keep
their per-object entries), and `gc_page_generation` advances on every cycle so a recycled
page can never be answered from a stale record.

**Measured** (16 interleaved repetitions, one session, medians):

| Probe | Before | After | Delta |
|---|---|---|---|
| 40 000 allocations + appends | 22.28 ms | 20.73 ms | −1.55 ms (−7.0 %) |
| collector phase incl. two collections | 25.52 ms | 22.68 ms | −2.84 ms (−11.1 %) |

Paired with it: `reset_page_gc_metadata_locked` now clears `page.shared_table`. Every
other fact derived from a page is reset there, and the table was missing. A page reused
for a different payload therefore kept releasing shared references with the *previous*
payload's offsets — wrong refcounts for the new class — and stayed ineligible for
whole-page reclamation for the rest of the run. The unit test in §6 surfaced this; it is
a correctness fix, not a tuning knob.

## 6. Adaptive nursery — evaluated, refined, reverted

`runtime/src/gc.cpp` already enforced `kMinimumNurseryBytes = 4 MiB` in
`adapt_collection_policy_locked`, which is exactly the Phase 14 requirement: a cycle that
reclaimed almost everything cannot make the next one happen a few hundred kilobytes
later. That floor stays.

A burst-shaped refinement was implemented on top: the next window's floor becomes twice
the previous window's allocation total, capped at 16 MiB, and decays to the 4 MiB
minimum once a cycle finds almost everything dead. It was measured and reverted for two
reasons:

* it changed *when* objects are published, because a larger window means fewer cycles,
  which flipped four existing unit tests that read an object's representation right after
  allocation (`AllocPlanPropertyTest`, three cases) from the planned representation to
  `AUTO` (still in the TLAB, unpublished);
* it produced no measurable improvement on `stress_test_5`, where the collector work is
  three collections at ~0.3 ms each, not a burst-avoidance problem.

Keeping the floor and dropping the refinement leaves the policy the phase asked for
without a behaviour change that buys nothing.

## 7. Verification

| Suite | Result |
|---|---|
| Unit tests | **567/567** pass (565 before; +2 new) |
| Integration fixtures | **815/815** pass (814 before; +1 new: `positive/gc_safepoint_tlab_burst`) |
| Runtime check parity | pass |

New tests cover the three areas the brief names:

* **`GcTest.RepeatedSharedFieldRegistrationOnOnePageStaysIdempotent`** — registers four
  records on one published page 32 times and asserts the shared-field registry grows by
  exactly one interned table (no per-object entries), then registers a second payload
  shape and asserts one further table. Repeated registration must not accumulate state.
* **`GcInlineTlabTest.ExhaustedH0SlabDeclinesThenResumesAfterTheSlowPath`** — allocates
  4 000 objects through the inline H0 bump, asserts every returned object is aligned and
  distinct, that the cursor declines instead of writing past the slab's end, that the
  runtime entry point serves the declined request, and that the refilled slab serves
  inline requests again. The rooted object keeps its payload across a collection.
* **`positive/gc_safepoint_tlab_burst`** — the root-registration-across-safepoints
  fixture from §3: allocation, `gc.collect()` and re-rooting inside one loop, with one
  frame per activation and a managed chain that must survive eight collections.

`runtime/src/gc.cpp` was additionally checked against the runtime check parity script,
which keeps the debug and release check sets identical.

## 8. Benchmark

`benchmarks/stress_test_5`, 15 interleaved repetitions, Nirqoba against the C reference,
plus the pre-optimization baseline recorded at the start of the phase:

| Measurement | Wall clock | Peak RSS | vs C |
|---|---|---|---|
| Baseline (`0.784-beta`, start of phase) | 24.4 ms | 10.6 MiB | 1.04x |
| C reference (start of phase) | 23.4 ms | 10.3 MiB | 1.00x |
| **Phase 14 (`0.791-beta`)** | 23.7 ms | 10.8 MiB | **1.26x** |
| C reference (end of phase) | 18.4 ms | 10.3 MiB | 1.00x |

Peak RSS is unchanged within noise (10.8 vs 10.6 MiB, +0.2 MiB, no regression in the
collector's retention). The wall-clock ratio is not directly comparable across the two
rows because the C reference itself moved by 5 ms between sessions (17.5 – 23.4 ms); the
honest statement of the improvement is the interleaved in-process A/B of §5, which is
−7.0 % on the allocation phase and −11.1 % on the full collector phase.

## 9. Progress against the 0.5-0.8x target

The target is a whole-process ratio of C on `stress_test_5`: 0.5-0.8x of 18.7 ms is
9.4-15.0 ms. **Every binary on this host, including an empty C program, needs ~18 ms to
start.** The target is therefore below the measurement floor itself and cannot be reached
by any amount of collector work on this metric; a perfect allocator that did nothing at
all would land at roughly 1.0x.

What can be said precisely:

* Nirqoba's language work in `stress_test_5` is ~4.7 ms (23.7 ms − 19.0 ms floor).
* C's language work in the same benchmark is ~0.7 ms (18.7 ms − 18.0 ms floor).
* Phase 14 removed ~1.5-2.8 ms of the collector's per-object bookkeeping, which is the
  largest single contributor that was under our control at this scale.

Closing the remaining ~4.0 ms needs either a process-startup reduction (image size, CRT
path) or a cheaper collected-object allocation *at the same volume*, which is exactly the
regime KD-002's gate says is not yet won. Both are Phase 15 candidates; neither should be
claimed as done here.

## 10. Files touched

| File | Change |
|---|---|
| `runtime/src/gc.cpp` | shared-field registration memo; `page.shared_table` cleared on recycle |
| `tests/unit/gc_test.cpp` | `RepeatedSharedFieldRegistrationOnOnePageStaysIdempotent` |
| `tests/unit/gc_inline_tlab_test.cpp` | `ExhaustedH0SlabDeclinesThenResumesAfterTheSlowPath` |
| `tests/integration/positive/gc_safepoint_tlab_burst/` | new fixture (program + expectations) |
| `CMakeLists.txt`, `compiler/include/nirqoba/Version.h.in` | `0.791-beta`, phase `14` |
| `docs/VERSION_LOG.md` | `0.791-beta` entry |

## 11. Ready for Phase 15

The tree is clean, the suites are green, and the two open questions this phase measured
are recorded with numbers: the H0 TLAB redesign gate in KD-002 (still closed, with fresh
evidence) and the process-startup floor that dominates `stress_test_5` on this host. A
Phase 15 performance pass should either raise the benchmark's measurement resolution
(in-process timing, not process creation) or attack start-up cost, and should treat the
inline TLAB bump as unschedulable until the runtime entry it would replace is itself
faster than the locked path.
