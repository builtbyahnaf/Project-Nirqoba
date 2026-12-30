# HMMM and CDMM performance architecture

**Status:** introduced as an architectural record in `1.151-beta`; validated on
Windows x64 only. Linux native validation for this milestone is deferred in
`TODO_FOR_LINUX.md`, and macOS remains unsupported. HMMM is the policy model
already implemented by the compiler and runtime; it is not a second memory
model and does not replace CDMM, `Drop`, ownership checking or the tracing
collector.

## 1. Two names, two halves of one design

**HMMM (Hybrid Memory Management Model)** is the whole-system lifetime and
allocation policy: deterministic owned storage by default, borrowed views with
no release cost, scoped stack/arena/pool storage when lifetime analysis proves
it safe, explicit shared reference counting when sharing is intended, manual
storage as an escape hatch, and an opt-in tracing collector for cyclic or
dynamic graphs.

**CDMM (Compiler-Driven Memory Management)** is how the compiler and runtime
implement that policy: TIR ownership categories and cleanup insertion, escape
and lifetime analysis, allocation-plan/layout descriptors, the explicit
allocator substrate (`arena`, `pool`, `slab`, `stack`, `region`, `buddy`,
`tlsf`), the ordinary owned allocator, shared-reference storage and the
adaptive collector representation.

The performance rule is therefore:

> Pay for ownership only where ownership is not provable, and do not put a
> runtime check, header, copy or collector barrier on a path whose lifetime and
> representation the compiler already knows.

That rule is why the common case stays deterministic and headerless. The
collector is not a fallback that silently takes over ordinary values, and
arena/pool storage is not traced.

## 2. Allocation and lifetime policies

| Policy | Selected for | Release mechanism | Per-object metadata |
|---|---|---|---|
| Borrowed view | `&`, `borrow` parameters, borrowed slices | none; source lifetime bounds use | none |
| Stack slot | non-escaping bounded allocation promoted by CDMM | scope exit / stack unwind | none beyond the frame |
| Ordinary owned | allocation whose owner is statically known but whose storage escapes a bounded scope | `memory.deallocate` / compiler-inserted cleanup / `Drop` | allocator record outside the payload; no object header |
| Arena / bulk zone | allocations sharing one reset/destroy lifetime | `arena_reset` / `arena_destroy`; registered destructors run in reverse allocation order | none, or a destructor record per destructible object |
| Pool | repeated same-layout objects with independent lifetime | `pool_release` / `pool_reset` | page/chunk bitmap and free list; optional generation only when requested |
| Shared | explicit cross-owner sharing (`memory.shared_allocate`) | strong count reaching zero | explicit shared-reference state |
| GC-managed | opt-in cyclic or dynamically traced graphs (`array.allocate`, `managed<T>`) | collector reachability | adaptive `H0`/`H8`/`H16` representation from the owning page |
| Manual | escape hatch where the program owns the lifetime directly | `memory.manual_release` | explicit manual ownership; never silently reclassified |

Planning and diagnostics are documented in [cdmm.md](cdmm.md),
[alloc-hints.md](alloc-hints.md), [collector-architecture.md](collector-architecture.md)
and [ownership.md](ownership.md). The ownership representation contract is in
[../memory/ownership-representation.md](../memory/ownership-representation.md).

## 3. Strategy-selection rules

CDMM classifies allocation sites using lifetime, escape, layout and
destructibility facts. The rules are deliberately conservative: a strategy is
eligible only when its release mechanism is compatible with every use the
compiler can see.

1. **No allocation at all.** A dead allocation with a plain payload that no
   path can observe is removed before strategy selection. This is the first
   optimization: no allocator call, no arena creation and no cleanup.
2. **Borrowed, not allocated.** A borrowed parameter or view never produces a
   release, a reference count or a collector root.
3. **Stack promotion.** Storage whose address does not escape its activation
   and needs no wall-clock lifetime beyond the frame is placed in the frame.
   Over-aligned storage still honours its alignment.
4. **Arena for bounded groups.** Allocations bounded to a function or loop
   whose lifetime is tied to a common scope can use a scratch arena; a function
   that returns storage gets a nullable trailing arena handle when at least one
   caller is caller-bounded. Callers that let the value escape pass null and
   keep the general allocator.
5. **Pool for repeated layouts.** A group of sites with one repeated layout and
   no collector references can share a pool whose chunk metadata holds the
   liveness bitmap, free list and optional generation. A pool is not selected
   for a plan that carries a collector representation or managed references.
6. **Collector only by explicit managed entry point.** `managed<T>` and collector
   allocation entry points create traced storage. A deterministic plan carries
   `NRQ_ALLOC_PLAN_DETERMINISTIC`; collector entry points refuse it rather than
   silently making a deterministic site collectable. Arena/pool entry points
   refuse plans carrying collector representations or managed references.
7. **Everything else keeps ordinary ownership or shared storage.** Escape from
   the activation, unknown foreign use or ownership shared across explicit
   owners stays on the general path; it is never forced into an arena merely to
   avoid a release.

The rules are implemented as compiler analysis and runtime allocation-plan
checks, not as per-element runtime guards. `--inspect-cdmm` reports the decision
for each allocation site, including the facts that selected it (`bounded to
function`, `promoted to the stack`, `repeated layout`, and the escape reason).
The report is diagnostic only: adding the flag does not change the emitted
program.

## 4. Compiler and runtime responsibilities

**Compiler (TIR, Sema and lowering):**

- Enforces ownership, move, borrow and per-field liveness rules.
- Inserts deterministic cleanup for recognized resource producers and emits
  `Drop`/scope-exit cleanup in reverse ownership order.
- Runs escape/lifetime analysis and strategy selection; removes dead
  allocations; produces allocation plans and layout descriptors for pools and
  arenas.
- Emits collector root stores/barriers only for collector-managed values and
  uses the runtime root-store/root-copy helpers for generated stores.
- Keeps ordinary `stringify` and checked `try_stringify` paths separate where a
  compile-time property (for example, parsed UTF-8) lets one branch be avoided
  without changing observable validation.

**Runtime:**

- Provides the allocation substrate: ordinary owned allocation/deallocation,
  arenas, pools, slabs, stack/region strategies, shared reference counting and
  the tracing collector.
- Enforces allocation-plan/layout agreement at the explicit-strategy boundary:
  planned pool/arena entry points validate compiler-computed size, alignment
  and plan flags; collector entry points reject deterministic plans; explicit
  strategies reject plans carrying managed representations.
- Keeps allocator identity and provenance disjoint: a collector page is not in
  an arena/pool range, collection does not move/free explicit storage, and an
  explicit reset/release does not touch collector pages.
- Runs deterministic arena/pool destructors in reverse allocation order and
  keeps allocation closed while destructors run, so a destructor cannot append
  to the list being walked.

## 5. Ownership, cleanup and collector interaction

- **Deterministic first.** Every owned value has one owner and a statically
  ordered release. Passing or returning an owned value transfers responsibility;
  the moved-from binding does not release it again.
- **Cleanup is lexical and path-sensitive.** Normal scope exit, early `return`,
  propagated `Result`/`Option` errors and partially initialized owned fields run
  cleanup. `Drop` and `defer` use the same ownership state; see
  [../cleanup.md](../runtime/cleanup.md).
- **Collector storage is opt-in.** It is non-moving, precise, generational and
  incremental; automatic collection starts disabled. Its adaptive object
  representation belongs to collector pages, so a collector object can be `H0`,
  `H8` or `H16` while an equally sized arena object remains headerless.
- **Cross-strategy references are explicit, not merged.** An arena or pool can
  hold a collector pointer if that storage is registered as a root for the
  required interval; destroying the explicit storage does not free the
  collector object. Ownership classes remain distinct.
- **No hidden copies or metadata where static ownership suffices.** Ordinary
  default-aligned allocations are returned directly from the process heap
  without a private prefix; pointers are passed as borrowed pointers; static
  cleanup uses compiler state rather than a per-object destructor closure.

## 6. Performance evidence and regression policy

Performance claims in this repository are paired or repeated observations on a
shared host, never single-run guarantees.

### 6.1 Existing allocation/collector baselines

`benchmarks/phase5_arena/` compares ordinary ownership, pools and arenas using
checksum-verified workloads and reports cycles over 15 runs. Its recorded
`results.json` shows why strategy selection must not be reduced to "arena is
always faster":

- `small_ordinary` median `141,824,056` cycles; `small_pool` median
  `344,364,634` cycles (`2.4281x` ordinary); `small_arena` median
  `128,661,766` cycles (`0.9072x` ordinary, with a noisy high tail).
- `mixed_ordinary` median `72,317,346` cycles; `mixed_arena` median
  `128,853,940` cycles (`1.7818x` ordinary), again with a bimodal distribution.

Pools therefore are not claimed universally faster; their value is predictable
slot reuse, bounded metadata and O(1) release. Arenas are selected for grouped
lifetimes, not for every allocation. `benchmarks/aor/phase7/` measures
collector allocation, marking, sweeping, old-to-young barrier cost and
fragmentation/utilization for the adaptive representations; it remains the
collector-side baseline and is not a deterministic-path benchmark.

The `1.151-beta` standard-library paired run exercises allocation-sensitive
JSON builder/parser/string-builder paths and hashing through the same compiler
on both sides. Its raw per-session values, dispersion and win counts are in
`benchmarks/stdlib_perf/results-1.151-beta-windows-x64.json`; interpretation and
accepted limits are in `benchmarks/stdlib_perf/README.md`.

### 6.2 Regression thresholds used for acceptance

For a paired benchmark pass (`>= 4` recorded sessions after warmup, alternating
baseline/candidate, identical checksums):

- **Confirmed win:** the candidate median improves by at least `5%` and wins at
  least `2/3` of sessions (for six sessions, at least `4/6`).
- **Confirmed regression:** the candidate median worsens by at least `5%` and
  loses at least `2/3` of sessions. It must be investigated, removed or recorded
  as an explicit tradeoff with a follow-up limit; it is not hidden by averaging.
- **Noise/flat:** smaller deltas or split win counts are reported as observed
  dispersion, not as speedups or regressions.
- **Correctness gate:** a checksum mismatch, skipped workload or changed output
  rejects the whole run regardless of timings.

These thresholds are acceptance guidance for this milestone, not a claim that
shared-host measurements are deterministic. A run on an idle machine or with
more sessions can refine a noisy result; no Linux/macOS result is inferred from
Windows.

### 6.3 NVE memory-safety verification (`1.189-beta`)

NVE Phase 8.1 adds `nve::MemorySafetyVerifier`
(`compiler/include/nirqoba/NVE/MemorySafety.h`,
`compiler/lib/NVE/MemorySafety.cpp`) on top of the existing HMMM/CDMM ownership,
borrow, lifetime and allocation-family state. It adds no per-object runtime
metadata, no new allocator and no competing ownership model, and runs from
`TypeChecker::run_static_verification` after `StaticVerifier` and
`ProvenanceEngine` only for functions with an existing NVE verification record
(`verify` clauses) when earlier diagnostics succeeded. Ordinary programs
without `verify` blocks pay zero analysis and metadata cost.

Statically `Proven` memory obligations (`NVE-MANIFEST-V5`,
`contract_scope="memory"`, `trust=Verified`, `static_bound`) emit zero guard
sites and zero executable-size delta. Only `RuntimeEnforced` obligations in
`verify runtime`/`hybrid` mode (unproven `memory_nullability`, or unproven
`memory_bounds` with known `static_bound >= 0`) emit a guard bound to the exact
protected dereference/index/member operation in TIR Builder, reusing the same
evaluated pointer/index value and calling `@nve.runtime_guard` ->
`nrq_nve_guard(i32,ptr,ptr,ptr)` (deterministic `NRQ3061`, fatal exit `70`, no
cleanup). `Contradicted` (`NRQ3051`), `Unproven` (`NRQ3050`) and `Unsupported`
(`NRQ3052`) are compile errors; unknown aliasing, lifetime, permissions and
bounds are never treated as safe.

Measured Windows x64 benchmark (`-O2`, `1,000,000` iterations, median of 7;
`benchmarks/nve/results-memory-1.189-beta.json`):

- `proven`: `0` guard calls, `executable_bytes_delta=0`, run ratio `0.8823` vs
  unverified (host noise; no guard cost).
- `runtime_guarded`: `1` guard call, `+7168` bytes executable delta, run ratio
  `1.3264` vs unverified.

Set `NIRQOBA_MEMORY_STATS=1` to emit
`NVE-MEMORY-STATS functions=... obligations=... runtime_enforced=... elapsed_ms=...`.
Test coverage: 9 `NveMemory*` unit tests (full `Nve` unit suite: 111 tests) and
17 `nve_memory_*` integration fixtures (`nve_*` integration: 248 fixtures).
Scope limits match [ownership.md](ownership.md): reusing the evaluated value
avoids a check-use race on the guarded operation itself but is not an atomic
transaction across later uses; concurrency races, union punning, external FFI
violations and secrecy/capability/resource subsystems are out of scope, with no
universal memory-safety, erasure, termination or liveness claim. Linux
validation is deferred (no Linux/WSL host).

## 7. Accepted limits in this milestone

The following are intentionally not claimed closed by `1.151-beta`:

- TIR generic owning-element teardown, foreign-returned nested aggregate
  cleanup, and borrowed/deferred temporary pointee cleanup remain as documented
  in `docs/TODO.md`; container `Drop`/`OwnedSlab<T>` and `string_owned` scan
  behavior are unchanged. No per-element runtime guard was added to hide this.
- QA2-03 dynamic-index fixed-array moves, per-element owned/ADT teardown guards,
  owned-array overwrite destruction and full closure nested-move support remain
  documented limitations; SC-02/SC-03 remain source-only candidates without a
  concrete failing fixture.
- Collector fragmentation and utilization are measured by the existing AOR
  benchmark; HMMM does not claim a new collector algorithm or a universal
  peak-memory win.
- Allocation benchmarking covers the existing arena/pool, collector and
  standard-library workloads. There is no new synthetic multi-thread
  allocator/fragmentation harness in this milestone; no unsupported claim is
  made for those dimensions.

## 8. References

- [overview.md](overview.md) — allocation strategy overview.
- [cdmm.md](cdmm.md) — explicit strategies, plans, `--inspect-cdmm`, promotion.
- [ownership.md](ownership.md) — ownership and borrow contracts.
- [collector-architecture.md](collector-architecture.md) — collector pages,
  headers, tracing and sweep.
- [../memory/management.md](../memory/management.md) — owned/manual/GC memory.
- [../memory/ownership-representation.md](../memory/ownership-representation.md)
  — TIR ownership representation.
- [../cleanup.md](../runtime/cleanup.md) — cleanup guarantees and limits.
- `benchmarks/phase5_arena/`, `benchmarks/aor/phase7/`,
  `benchmarks/stdlib_perf/`, `benchmarks/nve/results-memory-1.189-beta.json` —
  recorded evidence.
