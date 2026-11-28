# Nirqoba — AO + BO Performance Optimization Roadmap

**Scope:** Optimize the existing hybrid memory-management architecture. Deterministic ownership remains the default; GC remains available for workloads that require tracing.

**Primary targets:** `stress_test_2` allocation and construction bottlenecks.

## AO — Allocator Optimization

**Priority: Critical**

### AO-1 — Compiler-assisted TLAB allocation
**Files:**
- `runtime/src/gc.cpp`
- `compiler/lib/Lowering/TirToMlir.cpp`

**Problem:** Managed allocations still pass through `nrq_gc_allocate_array_typed_rooted()` even though the runtime already has a TLAB fast path.

**Implementation:**
- Add a compiler-generated fast allocation path using a stable, versioned runtime allocation-state interface.
- Perform the TLAB bump-pointer allocation directly in generated code.
- Retain the existing runtime entry point as the slow path for TLAB exhaustion, collection requests, and exceptional conditions.
- Preserve object initialization, alignment, root visibility, and allocation safety.

**Expected benefit:** Remove repeated runtime-call overhead from allocation-heavy loops.

### AO-2 — Reduce per-allocation bookkeeping
**File:** `runtime/src/gc.cpp`

**Target:** `allocate_tlab()` and `account_tlab_allocation()`.

**Implementation:**
- Consolidate redundant per-object accounting operations.
- Batch accounting updates where semantics permit.
- Avoid unnecessary metadata writes on the allocation fast path.
- Preserve observable allocation statistics and collection-triggering behavior.
- Keep the existing 64 KB TLAB initially; do not change its size without evidence.

**Expected benefit:** Reduce CPU instructions and memory writes per allocation.

### AO-3 — Optimize object initialization
**File:** `runtime/src/gc.cpp`

**Target:** `allocate_tlab()` and its payload-zeroing path.

**Implementation:**
- Eliminate redundant initialization when the compiler can prove that every required field is initialized before the object becomes observable.
- Retain zero initialization for fields and payload regions that require it.
- Ensure partially initialized objects can never become visible to the collector or other threads.

**Expected benefit:** Reduce unnecessary memory clearing, particularly for small objects.

---

## BO — Builder Optimization

**Priority: Critical**

### BO-1 — Fuse root-store and unpin operations
**Files:**
- `compiler/lib/Lowering/TirToMlir.cpp`
- `runtime/src/gc.cpp`

**Problem:** Generated code can emit `nrq_gc_root_store()` followed by `nrq_gc_unpin()`, although the runtime already provides `nrq_gc_root_store_release()`.

**Implementation:**
- Add a compiler lowering transformation that recognizes this exact operation sequence.
- Replace it with `nrq_gc_root_store_release()`.
- Preserve the original operation ordering and all root/barrier semantics.
- Do not fuse unrelated operations.

**Expected benefit:** Remove one generated runtime-call boundary from eligible managed-reference handoffs.

### BO-2 — Fuse single-slot root-frame setup
**Files:**
- `compiler/lib/Lowering/TirToMlir.cpp`
- `runtime/src/gc.cpp`

**Problem:** Multi-slot root-frame fusion already exists, but the single-slot path still uses separate frame setup and static root registration operations.

**Implementation:**
- Add a fused single-slot root-frame operation.
- Reuse the existing root-frame infrastructure.
- Avoid redundant frame initialization and registration calls.
- Preserve strict LIFO frame closure.

**Expected benefit:** Reduce overhead for functions returning or temporarily holding individual managed references.

### BO-3 — Reduce redundant root operations
**File:** `compiler/lib/Lowering/TirToMlir.cpp`

**Implementation:**
- Remove duplicate root registrations within the same live range.
- Reuse an existing root slot when its lifetime and identity are unchanged.
- Avoid publishing unchanged references repeatedly.
- Keep roots visible at every required safepoint.
- Never remove a root merely because its value remains in SSA form.

**Expected benefit:** Reduce root-management overhead in recursive builders and managed-object construction.

---

## Execution order

| Order | Upgrade | Priority |
|---|---|---|
| 1 | BO-1: Root-store/unpin fusion | Critical |
| 2 | BO-2: Single-slot frame fusion | High |
| 3 | AO-1: Compiler-assisted TLAB allocation | Critical |
| 4 | AO-2: Allocation bookkeeping | High |
| 5 | BO-3: Redundant root-operation elimination | High |
| 6 | AO-3: Initialization optimization | Medium |

## Mandatory constraints

- Do not redesign or migrate the hybrid memory architecture.
- Do not make GC the default memory-management strategy.
- Do not weaken ownership, lifetime, root visibility, barriers, or collection synchronization.
- Preserve debug-runtime instrumentation and production/debug semantic equivalence.
- Inspect the actual generated IR and assembly to verify that each compiler optimization is emitted.
- Implement actual code changes, not investigation-only reports.
- Use separate, meaningful commits for independent upgrades.
- Do not add ChatGPT or the assistant as a co-author.
- Follow the project versioning rule: increment the beta version by `+0.004` after every two meaningful upgrades.

## Completion criteria

1. All existing tests pass.
2. No regressions in ownership, destruction, GC safety, or multithreaded behavior.
3. Generated code demonstrably contains the intended fast paths and fused operations.
4. Re-run `stress_test_2` and compare against the same-host baseline.
5. Report exact files changed, commits, benchmark results, and any unfinished items.

**Do not begin ColO work in this roadmap.**