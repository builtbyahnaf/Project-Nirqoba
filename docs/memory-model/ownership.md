# Manual ownership (Phase 8)

`memory.manual_allocate<T>(bytes[, allocator])` creates a `Manual` owner.
`memory.manual_release(pointer)` is its only release.

```nrqoba
int function main() {
    var value = memory.manual_allocate<int>(4);
    *value = 41;
    print(*value);
    memory.manual_release(value);
    return 0;
}
```

## Rules

- **Distinct category.** `Manual` is owning, transferable and requires
  destruction, but it is not `Owned`, `Raw`, `Shared`, `ArenaBound` or
  `GcManaged`.
- **Allocator identity.** The allocator selected by the call or passed as the
  second argument is recorded by the runtime ownership registry. A release
  returns the block to that allocator. The payload type supplies the natural
  alignment.
- **Exactly once.** A move invalidates the source binding. Releasing with a live
  borrow, releasing twice, or using the pointer after release is rejected by
  Sema's tracked-binding rules.
- **No implicit conversion.** Ordinary deallocation, secure release, shared
  release and resource close calls reject manual storage; manual release rejects
  every other family. The TIR verifier enforces the same pairing.
- **Fallback.** If the programmer does not release explicitly, lexical cleanup
  emits `memory.manual_release`. This is a safety fallback, not a conversion to
  `Owned`.
- **Function-local.** There is no manual pointer type, so manual storage cannot
  cross an owned parameter or return. Use a `borrow` parameter for temporary
  access, or release before the call.
- **No reallocation.** `memory.reallocate` rejects manual storage. Release and
  allocate a replacement.
- **No bulk regions.** Tracked `memory.arena`/`memory.pool` handles are rejected;
  those lifetimes are owned by reset/destroy or `pool_release`.
- **No deterministic field cleanup.** A manual payload whose fields require
  destruction is rejected because manual release frees storage without running
  field destructors.
- **Managed fields.** A payload containing `managed<T>` uses the typed-root
  registration path. Plain manual storage has no GC dependency.

## Unsupported

Manual storage in aggregates is rejected by the existing aggregate-field rule
(an `owned`/`shared`/`borrow` field accepts only the matching ownership form).
Arbitrary manual alignment, manual reallocation, manual weak/shared conversions,
cross-function manual pointers and FFI transfer are not implemented.

## NVE memory-safety verification (1.189-beta)

`nve::MemorySafetyVerifier` (`compiler/include/nirqoba/NVE/MemorySafety.h`,
`compiler/lib/NVE/MemorySafety.cpp`) integrates NVE verification directly with
the existing HMMM/CDMM ownership, borrow, lifetime and allocation-family state.
It does not add a competing ownership model, a new allocator or per-object
runtime metadata.

- **Opt-in scope.** Invoked from `TypeChecker::run_static_verification` after
  `StaticVerifier` and `ProvenanceEngine`, only for functions that already have
  an NVE verification record (`verify` clauses) and only when no earlier
  diagnostics failed. Programs without `verify` blocks are not analysed and
  receive no new obligations or metadata.
- **Obligations (`NVE-MANIFEST-V5`).** Emits `memory_nullability`,
  `memory_bounds`, `memory_lifetime`, `memory_ownership`, `memory_aliasing`,
  `memory_initialization`, `memory_deallocation` and `memory_permission` with
  `contract_scope="memory"`, `trust=Verified` and `static_bound` (`-1` when
  unknown).
- **Proof states.** `Proven` requires no runtime check. `Contradicted` emits
  compile error `NRQ3051`; `Unproven` emits `NRQ3050`; `Unsupported` emits
  `NRQ3052`. `RuntimeEnforced` is allowed only in `verify runtime` / `hybrid`
  mode and only for unproven `memory_nullability`, or unproven `memory_bounds`
  with a known `static_bound >= 0`. Unknown aliasing, lifetime, permissions or
  bounds are never treated as safe, and unsupported constructs are rejected.
- **Guard binding.** Runtime guards bind to the exact protected dereference,
  index or member access (read or write) in TIR Builder and reuse the already
  evaluated pointer/index value (no duplicate evaluation), calling
  `@nve.runtime_guard` -> `nrq_nve_guard(i32,ptr,ptr,ptr)` (deterministic
  `NRQ3061`, fatal exit `70`, no cleanup).
- **Out of scope.** Reusing the evaluated value prevents a check-use race on the
  guarded operation itself, but is not an atomic transaction across later uses.
  Concurrency races, union punning, FFI contracts violated by external code, and
  the secrecy/capability/resource subsystems are out of scope; there is no
  universal memory-safety, erasure, termination or liveness claim. Validation is
  Windows x64 only (Linux deferred, no Linux/WSL host).
- **Verification.** Covered by 9 `NveMemory*` unit tests (full `Nve` unit suite:
  111 tests) and 17 `nve_memory_*` integration fixtures (`nve_*` integration:
  248 fixtures). Set `NIRQOBA_MEMORY_STATS=1` to print
  `NVE-MEMORY-STATS functions=... obligations=... runtime_enforced=... elapsed_ms=...`.
