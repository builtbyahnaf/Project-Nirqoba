# Phase 0.957-beta — CDMM Runtime Hardening (KD-001 & KD-002)

Release label `0.953-beta` -> `0.957-beta`. Resolved both P0 runtime defects
tracked in `docs/KNOWN_DEFECTS.md` (`KD-001` headerless full-GC mark-loss race
and `KD-002` H0 TLAB performance inversion / inline lowering) and added
multi-coroutine concurrency stress fixtures exercising `Task<T>`, `launch`,
`Channel<T>`, `List<List<int>>`, `HashMap<string_owned, string_owned>`, and
cyclic GC-managed graphs simultaneously.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | Bumped compiler/runtime release label to `0.957-beta` | `CMakeLists.txt` |
| 2 | Upgraded Dekker barrier handshake (`begin_fast_barrier`, `begin_cycle`) to `std::memory_order_seq_cst` | `runtime/src/gc.cpp` |
| 3 | Routed `nrq_gc_root_store` through fast barrier and guarded `*slot == value` against active-cycle address reuse | `runtime/src/gc.cpp` |
| 4 | Stopped stamping pre-snapshot TLAB flushes during `Preparing` with `cycle - 1` birth bits | `runtime/src/gc.cpp` |
| 5 | Materialized `page->starts_pending` before reading `page->object_starts` in `sweep_chunk_locked` | `runtime/src/gc.cpp` |
| 6 | Eliminated `Preparing`-phase mark poisoning in `mark_value_locked`, `store_root_value_locked`, and `nrq_gc_root_copy`; preserved newborn children and overwritten slots across `Sweeping` | `runtime/src/gc.cpp` |
| 7 | Converted `mark_bits`, `born_bits`, `object_starts`, and `h0_states` accesses to `std::atomic_ref` | `runtime/src/gc.cpp` |
| 8 | Cleared stale H0 TLAB cursors on page-generation rollover and parked leaving mutators during stop-the-world handshakes | `runtime/src/gc.cpp` |
| 9 | Resolved unpublished H0 TLAB pages in `nrq_gc_register_shared_fields` + lock-free `field_entry_count` check in sweep | `runtime/src/gc.cpp` |
| 10 | Clamped H0 TLAB bump windows (`h0_slab_end`, `clamp_h0_window`) and removed `unflushed_bytes` double-counting | `runtime/include/nirqoba/runtime/gc_inline.h`, `runtime/src/gc.cpp` |
| 11 | Added adaptive 4 KiB -> 64 KiB H0 TLAB slab ramp and bounded free-run batching | `runtime/src/gc.cpp` |
| 12 | Extended `summarize_mutator_regions` to cover GC-classified `memory.allocate` sites | `compiler/lib/Lowering/TirToMlir.cpp` |
| 13 | Emitted inline H0 TLAB bump-pointer fast path (`emit_inline_h0_planned_allocation`) at `nrq_gc_allocate_planned` sites | `compiler/lib/Lowering/TirToMlir.cpp` |
| 14 | Added 3 KD-001 and 2 KD-002 C++ unit regression tests | `tests/unit/gc_thread_stress_test.cpp`, `tests/unit/gc_inline_tlab_test.cpp` |
| 15 | Added 4 `.nrqba` integration stress fixtures and 3 `.nrqba` memory-model fixtures | `tests/integration/positive/`, `tests/memory_model/` |

## Architecture notes

### KD-001 root cause & repair

`begin_cycle` transitioned `collection_phase` to `Preparing` and released
`gc_mutex` before `stop_mutators()` finished. Any mutator calling
`nrq_gc_root_store` or `nrq_gc_root_copy` in that interval took `gc_mutex` and
invoked `mark_value_locked`, which accepted `Preparing` (`!= Idle`) and set mark
bits using the cleared `active_mark` (`epoch == 0`). Moments later,
`prepare_cycle_locked` called `active_mark.reset()` without clearing page mark
bits, so `enqueue_roots_locked` saw the parent's poisoned mark bit, returned
early without pushing it onto the worklist, and left its cycle `N-1` newborn
child unmarked on full collections (whereas minor collections accidentally
rescued it through `remembered_young`). Restricting barrier marking strictly to
`Marking || Sweeping`, enforcing `seq_cst` Dekker fences, materializing pending
page starts before sweep, and using atomic bitmap/state operations eliminates
the entire class of concurrent mark-loss races.

### KD-002 root cause & repair

Compiled cyclic-node allocations (`CycleNode`) emit `nrq_gc_register_shared_fields`
immediately after H0 TLAB allocation, while the object's start bit is still
unpublished. `find_object_locked` returned invalid for unpublished H0 TLAB
slots, forcing every single object onto `gc_mutex` + `registry.mutex` + an
`std::unordered_map` allocation (+26.3 MiB RSS and 3.5x wall-clock overhead on
400k nodes). Resolving unpublished H0 TLAB pages directly from the active H0
page / `page_directory` restores O(1) per-page table sharing and TLS memo hits;
combining that with `clamp_h0_window`, adaptive 4 KiB -> 64 KiB H0 slab sizing,
mutator-region reachability, and inline H0 bump-pointer lowering makes the H0
TLAB path both faster and leaner than the locked path.
