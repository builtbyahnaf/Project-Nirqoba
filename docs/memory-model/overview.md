# Memory model overview (Phase 8)

**Version:** `0.583-beta`

Nirqoba keeps six allocation strategies distinct:

| Strategy | Producer | Release | Lifetime |
|---|---|---|---|
| Ordinary owned | `memory.allocate`, `memory.owned_array` | `memory.deallocate`, `array.owned_release` | lexical / transferred owner |
| Borrowed | `&`, `borrow` parameters, views | none | source-bound |
| Arena / pool | `memory.arena`, `memory.pool` | reset/destroy, `memory.pool_release` | allocator region |
| Shared | `memory.shared_allocate` | `memory.shared_release` | explicit strong count |
| GC-managed | `array.allocate`, `managed<T>` | collector | reachability |
| Manual | `memory.manual_allocate` | `memory.manual_release` | function-local explicit owner |

Manual storage is an escape hatch, not the default. Its TIR ownership category
is `Manual`; it never silently becomes `Owned`, `Raw`, `Shared`, `ArenaBound` or
`GcManaged`. See [ownership.md](ownership.md) for the manual contract,
[interop.md](interop.md) for the absent FFI boundary and
[garbage-collection.md](garbage-collection.md) for rooting.

Since `1.151-beta`, [hmmm-performance.md](hmmm-performance.md) records the
unified **Hybrid Memory Management Model (HMMM)** and **Compiler-Driven Memory
Management (CDMM)** performance architecture: strategy-selection rules,
compiler/runtime responsibilities, ownership/cleanup/GC interaction, benchmark
evidence and regression thresholds. HMMM names the existing policy model; it
does not add a competing allocator or collector.

The canonical detailed manuals remain [managed and explicit
memory](../memory/management.md), [allocator strategies](../memory/allocators.md)
and [ownership representation](../memory/ownership-representation.md).

In `1.189-beta` (NVE Phase 8.1), `nve::MemorySafetyVerifier`
(`compiler/include/nirqoba/NVE/MemorySafety.h`,
`compiler/lib/NVE/MemorySafety.cpp`) layers static and guarded memory-safety
checks on top of the existing HMMM/CDMM ownership, borrow, lifetime and
allocation-family state without introducing a competing ownership model,
allocator or per-object metadata. It runs in
`TypeChecker::run_static_verification` after `StaticVerifier` and
`ProvenanceEngine` only for functions with `verify` clauses (and no prior
diagnostics); unverified programs are not analysed and receive no new
obligations or metadata. `NVE-MANIFEST-V5` records eight `contract_scope="memory"`
obligation kinds (`trust=Verified`, `static_bound`, `-1` when unknown) with
proof states `Proven`, `Contradicted` (`NRQ3051`), `Unproven` (`NRQ3050`),
`Unsupported` (`NRQ3052`) and `RuntimeEnforced` (in `verify runtime`/`hybrid`
mode only, for unproven `memory_nullability` or `memory_bounds` with
`static_bound >= 0`, lowering to `nrq_nve_guard` / `NRQ3061`, fatal exit `70`,
no cleanup). Statically proven paths emit zero guards; concurrency races, union
punning, external FFI violations and secrecy/capability/resource subsystems are
out of scope, and no universal memory-safety, erasure, termination or liveness
claim is made. Validated on Windows x64 only (Linux deferred; no Linux/WSL
host). See [ownership.md](ownership.md) and
[hmmm-performance.md](hmmm-performance.md) for contract and cost details.
