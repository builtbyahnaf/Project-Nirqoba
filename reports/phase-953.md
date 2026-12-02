# Phase 0.953-beta — Collection Destructors and Owning Elements

Release label `0.951-beta` -> `0.953-beta`. Standard collections (`List<T>`,
`HashMap<K, V>`, and `Set<T>`) now hold and deterministically destroy owning
and `Drop`-implementing elements (`string_owned`, user `Drop` structs, and
nested collections such as `List<List<int>>` and `List<List<string_owned>>`)
without leaking memory or triggering double-frees.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | `sizeof(T)` enabled on fixed-layout `string` and `string_owned` handles | `compiler/lib/Sema/TypeChecker.cpp` |
| 2 | Lifted `owned_array<T>` owning-element restrictions in declarations and `memory.owned_array<T>` while keeping borrowed/shared guards | `compiler/lib/Sema/TypeChecker.cpp` |
| 3 | Allowed non-manual `memory.allocate<T>` for owning container backing buffers | `compiler/lib/Sema/TypeChecker.cpp` |
| 4 | Tracked ownership for `string_owned` and owning-struct parameters and call-site transfers | `compiler/lib/Sema/TypeChecker.cpp` |
| 5 | Ownership transfer on stores into indexed container slots (`items[i] = value`, `entries[slot].key = key`) | `compiler/lib/Sema/TypeChecker.cpp` |
| 6 | Generic/qualified element type resolution in `drop.in_place<T>` | `compiler/lib/Sema/TypeChecker.cpp` |
| 7 | Module-wide TIR destructor registry and cross-module pre-collection honoring monomorphized link symbols | `compiler/include/nirqoba/TIR/IR.h`, `TIR/Builder.h`, `TIR/Builder.cpp`, `Driver/CompilationPipeline.cpp` |
| 8 | Unified binding teardown combining `Drop::drop` + `aggregate.owned_drop` with per-slot liveness flags for conditional moves | `compiler/include/nirqoba/TIR/Builder.h`, `TIR/Builder.cpp` |
| 9 | Full `drop.in_place<T>(&slot)` lowering (user `Drop` + CDMM resource/nested-`Drop` walk + slot zeroing; no-op for trivial types) | `compiler/lib/TIR/Builder.cpp` |
| 10 | MLIR teardown walks invoke user `Drop` on heap/nested structs and release `Drop`-owning backing buffers as raw blocks only | `compiler/lib/Lowering/TirToMlir.cpp` |
| 11 | Generic `Drop` implementations and element teardown on overwrite/clear/remove for `List<T>`, `HashMap<K, V>`, and `Set<T>` | `lib/std/collections/list.nrqba`, `hashmap.nrqba`, `set.nrqba` |
| 12 | 3 TIR unit tests for destructor registry, `drop.in_place`, and owning `owned_array` | `tests/unit/tir_test.cpp` |
| 13 | 8 positive integration fixtures covering `List<DropCell>`, `List<string_owned>`, `HashMap<string_owned, string_owned>`, `Set<string_owned>`, `List<List<int>>`, `List<List<string_owned>>`, `owned_array<T>`, and `drop.in_place` | `tests/integration/positive/` |
| 14 | 2 memory-model fixtures verifying growth transfer without element drops and cascading multi-collection leak freedom | `tests/memory_model/list_grow_owning_transfer`, `tests/memory_model/collections_owning_drop_walk` |

## Architecture notes

### Two-stage container teardown

1. **User `Drop::drop(&self)` runs first** while all container fields are live:
   - `List<T>::drop` iterates `0 .. self.len - 1` and invokes `drop.in_place<T>(&self.items[index])`.
   - `HashMap<K, V>::drop` iterates `0 .. self.capacity - 1` and for each `self.entries[index].used` invokes `drop.in_place<K>(&self.entries[index].key)` and `drop.in_place<V>(&self.entries[index].value)`.
   - `Set<T>::drop` iterates `0 .. self.capacity - 1` and for each `self.entries[index].used` invokes `drop.in_place<T>(&self.entries[index].value)`.
2. **CDMM field walk runs second** and frees only the backing buffer block (`nrq_memory_deallocate_checked`), never re-invoking element destructors on `owned_array<T>` or `Drop`-owning `owned ptr T` backing blocks.

### Reallocation ownership transfer

In `list_grow<T>`, live elements are copied bitwise from `(*list).items[index]` into `block[index]` without invoking element destructors, and `(*list).items = block` releases only the previous backing block (`nrq_memory_deallocate_checked`).
