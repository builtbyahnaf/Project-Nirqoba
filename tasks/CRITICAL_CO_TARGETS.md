# Nirqoba Compiler Performance Roadmap

**Project:** Nirqoba  
**Owner:** Muhammad Tahmid Ahnaf  
**Repository:** https://github.com/builtbyahnaf/Project-Nirqoba  
**Source extension:** `.nrqba`  
**Status:** Active (performance engineering)  
**Primary objective:** Build a compiler and runtime capable of delivering competitive, hardware-efficient performance across systems programming, numerical computing, data processing, AI/ML, and graphics.

---

## 1. Performance Philosophy

Nirqoba must not pursue optimization for the sake of collecting optimization passes.

The objective is to generate efficient machine code, minimize runtime overhead, exploit hardware capabilities, and make good performance accessible without requiring developers to manually optimize every operation.

Our performance strategy rests on five principles:

1. **Semantic knowledge first.** The compiler should understand ownership, lifetimes, aliasing, mutability, and data flow well enough to expose optimization opportunities.
2. **Use LLVM effectively.** Reuse LLVM's mature optimization infrastructure instead of unnecessarily implementing equivalent passes.
3. **Eliminate work before accelerating it.** Removing unnecessary allocations, copies, memory accesses, and function calls is often more valuable than making the remaining operations faster.
4. **Optimize for actual hardware.** Code generation should take advantage of CPU architecture, vector instructions, cache behavior, and available target features.
5. **Prove improvements.** Every meaningful optimization must demonstrate correctness and measurable performance improvements.

### Performance targets

Nirqoba should aim to:

- Beat or approach native Rust, C and C++ performance in systems-oriented workloads.
- Remain competitive with Rust in workloads where comparable abstractions and safety guarantees are used.
- Significantly outperform conventional Python execution in computational workloads.
- Deliver efficient numerical and data-processing operations without forcing developers into low-level code.
- Minimize abstraction overhead so high-level syntax does not automatically imply high runtime cost.

These are engineering targets, not universal performance guarantees. Results must be measured independently for each workload.

---

## 2. Existing Optimization Infrastructure

The following infrastructure already exists in the compiler and must be treated as the foundation for subsequent work.

| Component | Current implementation | Status |
|---|---|---|
| TIR → MLIR lowering | Nirqoba TIR translated into MLIR | Implemented |
| MLIR optimization pipeline | Canonicalization, CSE, constant folding and related passes | Implemented |
| Sparse Conditional Constant Propagation | SCCP integration | Implemented |
| LLVM optimization pipeline | LLVM PassBuilder default optimization pipeline | Implemented |
| Optimization levels | LLVM optimization level selection | Implemented |
| LLVM backend | LLVM IR lowering and target-machine code generation | Implemented |
| Array bounds checks | Inline comparison and branch-based guards | Implemented |
| Stack-owned array analysis | Initial stack-promotion analysis | Implemented |
| GC-aware lowering | GC mutator and root-frame instrumentation | Implemented |

**Important:** The LLVM default optimization pipeline already includes many established optimizations, depending on the selected optimization level and LLVM version. These include constant propagation, instruction combining, dead-code elimination, GVN, loop transformations, and vectorization.

Do not implement duplicate versions of these optimizations merely because their names appear in this roadmap.

Instead, investigate whether Nirqoba's generated IR gives LLVM enough information to perform them effectively.

### Existing implementation files

| File | Responsibility |
|---|---|
| `compiler/lib/Backend/Optimization.cpp` | LLVM optimization pipeline |
| `compiler/include/nirqoba/Backend/Optimization.h` | Optimization interfaces |
| `compiler/lib/Lowering/PassPipeline.cpp` | MLIR optimization passes |
| `compiler/include/nirqoba/Lowering/PassPipeline.h` | MLIR pipeline interfaces |
| `compiler/lib/Lowering/TirToMlir.cpp` | TIR-to-MLIR lowering and semantic information |
| `compiler/lib/Lowering/NrqToLLVMPass.cpp` | Lowering towards LLVM |
| `compiler/lib/Backend/ObjectEmitter.cpp` | Target machine and object emission |
| `compiler/lib/Driver/CompilationPipeline.cpp` | Compilation pipeline orchestration |

Future optimization work should extend these components where appropriate rather than introducing parallel infrastructure without architectural justification.

### 2.1 Delivered by the LLVM pipeline, and verified

The transforms in 3.6, 3.7 and 3.9 that name a pass LLVM already runs were
verified rather than reimplemented. Each claim below is backed by an artifact that
asserts on the optimized module (`--emit=llvm`), not on lowering output, and the
whole matrix is recorded in `reports/performance/po-26-optimizer-evidence.md`.

| Transform | Owner | Evidence |
|---|---|---|
| Unreachable-block and dead-function elimination | SCCP, SimplifyCFG, GlobalDCE | `tests/integration/positive/opt_unreachable_code` |
| Function inlining | LLVM inliner | `tests/integration/positive/opt_inlining` |
| Interprocedural optimization | IPSCCP, inliner, Attributor (`--ipo=aggressive`) | `compiler/lib/Backend/Optimization.cpp` |
| Loop-invariant code motion | LICM | `tests/integration/positive/opt_licm` |
| Loop unrolling | LoopUnroll (cost model) | exercised before `opt_vectorize_owned` decides |
| Loop strength reduction, induction-variable simplification | LSR, IndVarSimplify | `tests/integration/positive/opt_vectorize_owned` (`%index.next`, `%n.vec`) |
| Loop vectorization | LoopVectorize | `tests/integration/positive/opt_vectorize_owned` |
| SLP vectorization | SLPVectorizer | no artifact yet (see the report's deferred item) |

Two limits belong to the generated IR rather than to the pipeline, and both are
recorded as checked absences:

- a managed loop carries a safepoint poll on its back edges, so it is neither
  vectorized nor stripped of loop-invariant loads
  (`tests/integration/positive/opt_vectorize_managed_blocked`);
- loops over `memory.owned_array` carry no protocol and do vectorize, which is
  the evidence that the IR is otherwise good enough.

Anything in 3.6, 3.7 or 3.9 that remains open is therefore about the shape of the
IR this compiler emits, not about adding a parallel implementation of a pass LLVM
already provides.


---

# 3. Optimization Priorities

Priorities are based on their expected impact on generated runtime performance, not implementation convenience.

## P0 — Critical performance foundations

These tasks should receive priority before adding large collections of advanced optimization passes.

### 3.1 Alias Analysis and Memory-Effect Inference

**Priority:** P0  
**Expected impact:** Very high  
**Primary areas:**

- `compiler/lib/Lowering/TirToMlir.cpp`
- `compiler/lib/TIR/Builder.cpp`
- `compiler/lib/Backend/Optimization.cpp`
- Relevant TIR and lowering interfaces

**Problem**

The optimizer cannot safely eliminate redundant memory operations, reorder loads and stores, or exploit independent memory accesses unless it can determine how memory references interact.

Insufficient alias information can prevent otherwise straightforward optimizations.

**Required work**

1. Develop an alias-analysis foundation using Nirqoba's ownership and borrowing semantics.
2. Identify references that are provably independent.
3. Track read-only and write-only memory access where applicable.
4. Infer function memory effects.
5. Propagate memory-effect information across function calls.
6. Expose valid alias and memory-effect information to LLVM.
7. Enable more effective load/store forwarding and redundant memory-operation elimination.

**Important safety conditions**

- Never infer `noalias` merely because two pointers have different values.
- Exclusive mutable access must be proven.
- Shared references, interior mutability, FFI, callbacks, and runtime-managed objects must be considered.
- Incorrect alias metadata can produce silently incorrect machine code.

**Acceptance criteria**

- Alias-analysis tests covering owned, borrowed, mutable, shared, and escaping references.
- LLVM IR inspection demonstrating valid alias information.
- Tests proving that optimization does not change program behavior.
- Benchmarks demonstrating reduced memory operations or measurable runtime improvements.

### 3.2 Escape Analysis and Allocation Elimination

**Priority:** P0  
**Expected impact:** Very high  
**Primary areas:**

- `compiler/lib/Lowering/TirToMlir.cpp`
- `compiler/lib/TIR/Builder.cpp`
- `compiler/lib/TIR/Verifier.cpp`
- `compiler/lib/Backend/Optimization.cpp`
- Runtime allocation interfaces

**Problem**

Unnecessary heap allocations and temporary objects can impose allocation, initialization, synchronization, and reclamation costs.

The compiler already contains initial stack-owned array analysis. This should evolve into a more comprehensive escape-analysis system.

**Required work**

1. Determine whether objects escape their defining function or scope.
2. Promote provably nonescaping objects to stack storage.
3. Eliminate temporary allocations when their contents can be represented as SSA values.
4. Eliminate redundant allocation/deallocation pairs.
5. Identify opportunities for scalar replacement of aggregates.
6. Reuse storage when object lifetimes do not overlap.
7. Identify suitable arena/region allocation opportunities.
8. Propagate escape information across function boundaries where practical.

**Hybrid memory-management integration**

The compiler should eventually select an appropriate memory strategy based on object semantics and lifetime:

- Stack/value storage for short-lived local values.
- Deterministic ownership for ordinary owned objects.
- Borrowing for safe zero-copy access.
- Arena/region allocation for bulk-lifetime workloads.
- Garbage collection for appropriate dynamic and cyclic object graphs.
- Reference counting for explicitly shared ownership where justified.
- Manual/raw memory for low-level and interoperability use cases.

The compiler must not silently migrate live objects between incompatible memory-management domains.

Cross-domain references must preserve lifetime and ownership guarantees.

**Acceptance criteria**

- Escape-analysis tests covering local objects, returned objects, recursion, closures, callbacks, and FFI.
- IR inspection showing eliminated or promoted allocations.
- No invalid stack promotion of escaping objects.
- Benchmarks measuring allocation count, allocation time, memory consumption, and total execution time.

### 3.3 GC Root-Liveness Optimization

**Priority:** P0  
**Expected impact:** High for GC-managed workloads  
**Primary areas:**

- `compiler/lib/Lowering/TirToMlir.cpp`
- `compiler/lib/TIR/Verifier.cpp`
- GC runtime implementation, including `gc.cpp` and `gc.h`

**Problem**

GC root registration and root-frame management can introduce overhead even when managed references are no longer needed.

Function-level root instrumentation may retain more references than necessary.

**Required work**

1. Implement backward liveness analysis for GC-managed references.
2. Identify managed references live at potential safepoints.
3. Generate precise root information for those safepoints.
4. Avoid registering references that are provably dead.
5. Reduce unnecessary root-frame operations.
6. Preserve correct root visibility during allocation and collection.
7. Ensure correct behavior under recursion, nested frames, exceptions, and multithreading.

**Safety requirements**

- Every live managed reference must remain visible to the collector.
- A reference must never be removed from the root set while it may still be used.
- Safepoints must be correctly identified.
- Concurrent collection and mutator synchronization must remain correct.
- Existing GC stress tests must continue to pass.

**Acceptance criteria**

- Root-liveness tests covering nested calls, recursion, exceptions, and loops.
- GC stress tests with allocation and collection at different safepoints.
- Reduced root-registration overhead.
- No increase in invalid reclamation or memory corruption.
- Benchmark comparison against the existing implementation.

### 3.4 Accurate Runtime Function Attributes

**Priority:** P0  
**Expected impact:** High  
**Primary area:** `compiler/lib/Lowering/TirToMlir.cpp`

**Problem**

LLVM's optimizer needs accurate information about function behavior to eliminate unnecessary calls, reorder operations safely, and optimize across function boundaries.

Runtime function declarations and generated calls must communicate their actual semantics.

**Required work**

Review `ensure_runtime_fn(...)` and related runtime declarations.

Infer and apply valid attributes where supported, including:

- `nounwind`
- `nocapture`
- `readonly`
- `writeonly`
- `willreturn`
- `cold`
- `noreturn`
- Appropriate memory-effect information

Investigate whether runtime functions can safely expose additional information about allocation, synchronization, global state, and side effects.

**Safety requirements**

Attributes must describe actual runtime behavior.

For example:

- A function that allocates or accesses mutable global state must not incorrectly be marked as having no memory effects.
- A function that can throw, unwind, or fail to return must not receive incompatible attributes.
- A function that retains a pointer must not incorrectly receive `nocapture`.

**Acceptance criteria**

- Runtime attribute tests.
- LLVM IR verification.
- Optimization tests demonstrating valid improvements.
- No miscompilation caused by incorrect attributes.

---

## P1 — High-impact optimization

### 3.5 SSA Promotion, Scalar Replacement and Aggregate Optimization

**Priority:** P1  
**Expected impact:** High  
**Primary areas:**

- `compiler/lib/Lowering/TirToMlir.cpp`
- `compiler/lib/Lowering/PassPipeline.cpp`
- `compiler/lib/Backend/Optimization.cpp`

**Required work**

Investigate whether generated IR allows LLVM to effectively perform:

1. Mem2Reg and promotion of eligible memory-backed variables.
2. Scalar Replacement of Aggregates (SROA).
3. Redundant load elimination.
4. Store-to-load forwarding.
5. Dead Store Elimination.
6. Aggregate copy elimination.
7. Lifetime-based stack-slot reuse.
8. Elimination of unnecessary temporary materialization.

Do not duplicate existing LLVM passes. Improve the quality of generated IR and add custom passes only when a demonstrated deficiency remains.

**Acceptance criteria**

- Representative tests for structs, arrays, tuples, and local aggregates.
- IR inspection demonstrating scalarization and eliminated memory traffic.
- Performance comparisons against unoptimized and baseline optimized builds.

### 3.6 Loop Optimization and SIMD Vectorization

**Priority:** P1  
**Expected impact:** Very high for numerical and data workloads  
**Status:** LICM, unrolling, strength reduction, induction-variable simplification
and loop vectorization are delivered by the LLVM pipeline and verified per 2.1.
The open work is the managed-loop safepoint trade-off and SLP evidence.  
**Primary areas:**

- `compiler/lib/Lowering/TirToMlir.cpp`
- `compiler/lib/Lowering/PassPipeline.cpp`
- `compiler/lib/Backend/Optimization.cpp`
- `compiler/lib/Backend/ObjectEmitter.cpp`

**Required work**

Improve the compiler's ability to expose loop structure and memory independence to LLVM.

Investigate:

- Loop invariant code motion (LICM).
- Induction-variable simplification.
- Strength reduction.
- Loop vectorization.
- SLP vectorization.
- Loop unrolling and peeling.
- Loop unswitching.
- Reduction recognition.
- Vectorized memory operations.
- Alignment information.
- Safe loop fusion and loop interchange where profitable.

**Important considerations**

- Do not blindly force vectorization.
- Memory dependencies must be proven or safely handled through runtime checks.
- Small loops may become slower when aggressively vectorized or unrolled.
- Avoid adding MLIR affine transformations when the relevant loop structure has already been lowered into generic control flow and LLVM is better positioned to optimize it.

**Acceptance criteria**

- SIMD-friendly numerical benchmarks.
- LLVM optimization remarks confirming successful or missed vectorization.
- Assembly inspection confirming actual vector instructions.
- Correctness tests for reductions, overflow behavior, and floating-point semantics.
- Performance comparisons across multiple input sizes.

### 3.7 Function and Call Optimization

**Priority:** P1  
**Expected impact:** High  
**Status:** Inlining, tail calls and dead-function removal are verified per 2.1;
the remaining work is call-site information, not an inliner implementation.  
**Primary areas:**

- `compiler/lib/Lowering/TirToMlir.cpp`
- `compiler/lib/Lowering/MLIRGen.cpp`
- `compiler/lib/Backend/Optimization.cpp`

**Required work**

Investigate:

1. Inlining opportunities.
2. Tail-call optimization.
3. Tail-recursion elimination.
4. Devirtualization where call targets are known.
5. Function specialization for known constant arguments.
6. Elimination of unnecessary argument conversions.
7. Reduced temporary stack-slot materialization.
8. Efficient calling conventions for internal functions.
9. Leaf-function optimization.

LLVM should handle ordinary inlining and tail-call opportunities wherever possible.

Custom transformations should only be introduced when Nirqoba's lowering or semantics prevent LLVM from recognizing an otherwise valid optimization.

**Acceptance criteria**

- IR and assembly inspection.
- Function-call-heavy benchmarks.
- Recursive and tail-recursive correctness tests.
- No unacceptable code-size or compilation-time regression.

### 3.8 Target-Aware Code Generation

**Priority:** P1  
**Expected impact:** Very high  
**Primary area:** `compiler/lib/Backend/ObjectEmitter.cpp`

**Problem**

A generic target configuration may leave hardware-specific performance opportunities unused.

**Required work**

Introduce clear target profiles:

- **Portable:** Conservative instruction-set assumptions for broader compatibility.
- **Native:** Optimize for the current machine's supported CPU features.
- **Explicit target:** Allow developers to specify a target architecture and feature set.

Investigate:

- CPU feature detection.
- Instruction selection.
- SIMD instruction availability.
- Target-specific optimization.
- ABI and calling-convention correctness.
- Alignment and data-layout information.
- Target-specific inlining and loop cost models.

**Safety requirements**

- Native binaries must not be distributed as universally portable binaries.
- Portable builds must not accidentally emit unsupported instructions.
- CPU feature selection must be consistent with the final deployment target.

**Acceptance criteria**

- Correct target selection tests.
- Assembly inspection for supported instruction sets.
- Benchmarks comparing portable and native profiles.
- Cross-target correctness tests where supported.

---

## P2 — Advanced optimization and scaling

### 3.9 Interprocedural Optimization

**Priority:** P2  
**Expected impact:** High for larger programs  
**Status:** The per-module pipeline already runs IPSCCP and the inliner, and
`--ipo=aggressive` adds the Attributor; the open work is whole-program scope
across modules, not a local IPA pass.  
**Primary areas:**

- `compiler/lib/Backend/Optimization.cpp`
- `compiler/lib/Driver/CompilationPipeline.cpp`
- `compiler/lib/Backend/ObjectEmitter.cpp`
- Linker integration

**Required work**

Investigate:

- Interprocedural constant propagation.
- Function specialization.
- Cross-module inlining.
- Global dead-code elimination.
- Internal linkage optimization.
- Interprocedural escape analysis.
- Interprocedural memory-effect analysis.
- Devirtualization.
- ThinLTO or an equivalent scalable link-time optimization strategy.

**Acceptance criteria**

- Multi-module benchmark programs.
- Correct cross-module symbol handling.
- Measurable runtime improvements.
- Compilation-time and peak-memory measurements.

### 3.10 Profile-Guided Optimization

**Priority:** P2  
**Expected impact:** Potentially very high in production workloads

**Required work**

Develop a future PGO system that can use runtime execution profiles to improve:

- Hot and cold function identification.
- Branch probability estimation.
- Inlining decisions.
- Loop optimization.
- Code layout.
- Function specialization.
- Hot-path and cold-path separation.

Investigate both instrumentation-based and sample-based approaches supported by LLVM.

**Acceptance criteria**

- Reproducible profile generation.
- Correct profile consumption.
- Performance comparisons between PGO and non-PGO builds.
- No dependence on a single benchmark workload.

### 3.11 Data Layout and Cache Efficiency

**Priority:** P2  
**Expected impact:** High for data-intensive workloads

**Required work**

Investigate:

- Structure layout optimization where ABI constraints permit.
- Cache-friendly data access.
- Memory alignment.
- False-sharing reduction.
- Object layout and locality.
- Array-of-Structures versus Structure-of-Arrays transformations where semantics permit.
- Cache-aware iteration.
- Memory prefetching only when justified by measurements.

**Acceptance criteria**

- Cache-sensitive benchmarks.
- Hardware-counter evidence where available.
- Correct ABI and interoperability behavior.
- Measurable improvements rather than speculative transformations.

### 3.12 Advanced Memory Optimizations

**Priority:** P2  
**Expected impact:** High for allocation-heavy workloads

Build upon the hybrid memory-management architecture.

Investigate:

- Allocation fast paths.
- Thread-local allocation buffers.
- Arena allocation.
- Lifetime-based storage reuse.
- Efficient reference-counting operations.
- GC allocation and collection improvements.
- Reduced synchronization.
- Object-header and metadata overhead.
- Cache-local allocation strategies.

Memory-management decisions must remain compatible with ownership, borrowing, and lifetime guarantees.

### 3.13 Advanced Garbage Collection Algorithms

**Priority:** Critical  
**Expected impact:** Highly reduces tracing, marking, sweeping, and reclamation costs, particularly for large object graphs and cyclic structures.

**Required work:**

- **Object Discovery and Reference Resolution**
  - Optimize managed-object lookup during marking and sweeping.
  - Investigate page-local object-start metadata and allocation bitmaps to reduce repeated `ObjectIndex` hash lookups.
  - Optimize managed-pointer validation and object-header resolution.
  - Eliminate redundant reference checks during graph traversal.
  - Preserve safe handling of interior pointers and invalid references.

- **High-Performance Marking**
  - Optimize mark-bit access and updates.
  - Prevent repeated tracing of already-visited objects.
  - Improve mark-stack and worklist data structures.
  - Introduce cache-friendly graph traversal strategies.
  - Investigate batched marking and reference processing.
  - Reduce atomic operations during marking wherever collector correctness permits.

- **Efficient Sweeping and Reclamation**
  - Optimize object-index removal and metadata cleanup.
  - Investigate page-based and region-based sweeping.
  - Batch object reclamation operations.
  - Reduce per-object synchronization and bookkeeping.
  - Reclaim completely empty pages efficiently.
  - Minimize fragmentation during reclamation.

- **Generational Collection Improvements**
  - Evaluate a young-generation collection strategy for short-lived objects.
  - Optimize remembered-set scanning and processing.
  - Minimize unnecessary object promotion.
  - Tune generation thresholds using allocation and survival statistics.
  - Ensure old-to-young references remain correctly tracked.

- **Adaptive Collection Policies**
  - Dynamically adjust collection thresholds using observed allocation rates, survival rates, and heap utilization.
  - Avoid unnecessary full-heap collections.
  - Prevent excessive heap growth.
  - Balance collection frequency, pause time, throughput, and memory consumption.

**Acceptance criteria:**
- Large object graphs can be marked and reclaimed with substantially lower overhead.
- Object discovery and reference resolution no longer rely on unnecessarily expensive per-reference operations.
- Sweeping and reclamation avoid unnecessary per-object synchronization and metadata work.
- Generational and adaptive collection policies demonstrate measurable improvements on workloads where they are applicable.
- All existing GC correctness, cyclic-reference, root-lifetime, and multithreaded tests pass.
- No optimization introduces memory corruption, premature reclamation, missed references, or unbounded heap growth.


### 3.14 Runtime Synchronization and GC Protocol Optimization

**Priority:** Critical  
**Expected impact:** Very high. Reduces synchronization, atomic operations, root-management overhead, and runtime protocol costs during ordinary managed execution.

**Required work:**

- **Thread-Local Root Management**
  - Optimize `ShadowStack` root registration and removal.
  - Eliminate unnecessary hash-map operations for ordinary root slots.
  - Investigate fixed-size frame-local root storage for functions with statically known root requirements.
  - Batch root registration and removal operations.
  - Optimize root-frame checkpoint and rollback operations.
  - Preserve duplicate-slot, nested-frame, and root-lifetime semantics.

- **Root Store and Write Barrier Optimization**
  - Optimize `nrq_gc_root_store()` fast paths.
  - Investigate alternatives to global `barrier_readers` atomic increments and decrements.
  - Introduce thread-local or epoch-based synchronization where correctness can be proven.
  - Avoid unnecessary remembered-set lookups and updates.
  - Optimize managed-field write barriers.
  - Ensure concurrent marking cannot miss newly published references.

- **Mutator Lifecycle Optimization**
  - Reduce repeated `nrq_gc_mutator_enter()` and `nrq_gc_mutator_leave()` calls.
  - Investigate compiler-assisted mutator-region boundaries.
  - Eliminate redundant nested lifecycle operations.
  - Handle exceptions, callbacks, FFI boundaries, thread entry, and native-to-managed calls correctly.
  - Preserve correct thread registration and deregistration.

- **Managed Reference Handoff Optimization**
  - Optimize `nrq_gc_pin_transfer()` and `nrq_gc_unpin()`.
  - Investigate thread-local handoff-root stacks or caller-provided return-root slots.
  - Eliminate unnecessary global mutex acquisition during managed-reference returns.
  - Batch handoff bookkeeping where safe.
  - Guarantee that returned objects remain visible to the collector throughout the callee-to-caller handoff.

- **Collection Coordination**
  - Optimize collector-to-mutator synchronization.
  - Reduce stop-the-world coordination overhead.
  - Investigate efficient safepoint acknowledgement mechanisms.
  - Minimize unnecessary global locks and condition-variable wakeups.
  - Avoid unnecessary synchronization when the collector is idle.

- **Synchronization Correctness**
  - Preserve memory-ordering guarantees across all synchronization changes.
  - Verify collector snapshots cannot race with root registration, removal, or mutation.
  - Avoid replacing synchronized operations with plain reads or writes without a proven correctness argument.
  - Ensure concurrent collection remains safe under thread creation, termination, and exceptional control flow.


### 3.15 Compiler-Assisted Runtime Optimization

**Priority:** Critical  
**Expected impact:** Very high. Eliminates redundant runtime operations before machine-code generation, reducing execution overhead across managed workloads.

**Required work:**

- **GC Protocol-Aware Optimization**
  - Introduce compiler-level analysis of GC-related runtime operations.
  - Identify and eliminate redundant root registrations and removals.
  - Eliminate provably unnecessary root stores.
  - Coalesce compatible root operations.
  - Remove redundant mutator lifecycle calls.
  - Optimize safepoint placement using root-liveness and control-flow analysis.
  - Preserve correctness across exceptional and non-local control flow.

- **Advanced Root Liveness and Stack Maps**
  - Improve root-liveness analysis across function boundaries.
  - Generate compact root descriptors or stack maps.
  - Reduce runtime root-discovery and processing overhead.
  - Avoid keeping dead objects artificially reachable.
  - Minimize root metadata generation and runtime processing.
  - Preserve correctness across recursion, closures, callbacks, and exceptional exits.

- **Interprocedural Memory and Ownership Optimization**
  - Extend escape analysis across function boundaries.
  - Improve ownership and lifetime propagation between functions.
  - Identify opportunities for stack, arena, region, and deterministic ownership.
  - Eliminate redundant retain, release, and ownership-transfer operations.
  - Optimize managed-reference return paths.
  - Ensure transformations preserve observable lifetime and destruction semantics.

- **Runtime Intrinsic and ABI Optimization**
  - Introduce specialized compiler intrinsics for frequently used runtime operations.
  - Optimize calling conventions for runtime helpers where ABI constraints permit.
  - Reduce unnecessary runtime function-call overhead.
  - Inline small runtime fast paths where doing so produces measurable improvements.
  - Optimize hot runtime paths using profile-guided information.
  - Preserve public FFI and binary compatibility requirements.

- **Whole-Program Runtime Optimization**
  - Use interprocedural analysis to identify managed execution regions.
  - Optimize GC protocol boundaries across function calls.
  - Apply profile-guided optimization to frequently executed allocation, traversal, and collection paths.
  - Specialize hot paths where profile evidence justifies it.
  - Remove redundant runtime checks only when compile-time analysis proves them unnecessary.
  - Coordinate compiler optimizations with the runtime's actual synchronization and memory-management guarantees.

- **Optimization Validation**
  - Verify generated LLVM IR and machine code to ensure intended runtime operations are actually eliminated or simplified.
  - Detect optimization regressions caused by increased code size, register pressure, or compilation overhead.
  - Preserve correctness under optimization-level changes and different target architectures.
  
---


# 4. Optimization Diagnostics and Developer Tooling

**Priority:** P1  
**Expected impact:** High for development efficiency and optimization quality

Optimization should be observable.

Developers and compiler engineers must be able to determine why a particular optimization occurred or failed.

### Required capabilities

1. Emit optimized LLVM IR.
2. Emit assembly.
3. Display optimization remarks.
4. Explain missed vectorization opportunities.
5. Explain missed inlining opportunities.
6. Report relevant alias-analysis limitations.
7. Report allocation and escape-analysis decisions.
8. Show optimization pipeline configuration.
9. Provide compilation-time statistics.

### Proposed command-line interface

The following are proposed interfaces, not claims about currently supported flags:

```bash
nirqoba build main.nrqba -O3
nirqoba build main.nrqba -O3 --emit=llvm
nirqoba build main.nrqba -O3 --emit=asm
nirqoba build main.nrqba -O3 --opt-remarks
nirqoba build main.nrqba -O3 --opt-remarks=loop-vectorize
nirqoba build main.nrqba -O3 --stats
```

The exact CLI design should follow the existing driver architecture.

---

# 5. Performance Verification and Benchmarking

The verification and benchmark part must not be excuted until the user allows or commands. YOU ARE NOT ALLOWED TO EXECUTE THIS SECTION UNTIL THEN.

Performance improvements are not accepted based solely on successful compilation or the presence of an optimization pass. Every significant optimization must be evaluated against a reproducible baseline.

### Required benchmark categories

| Category | What it measures |
|---|---|
| Arithmetic | Scalar computation and instruction throughput |
| Recursion | Call overhead and recursive optimization |
| Allocation | Allocation and reclamation overhead |
| Memory traversal | Pointer chasing and sequential access |
| Arrays | Indexing, bounds checks, and iteration |
| Matrices | Numerical computation and vectorization |
| Sorting | Branch behavior and data movement |
| Function calls | Call overhead and inlining |
| String processing | Allocation, copying, and memory operations |
| Multi-module programs | Interprocedural optimization |
| Data processing | Large-scale iteration and transformations |

### Benchmark rules

1. Compare equivalent algorithms and equivalent outputs.
2. Use identical input data.
3. Verify checksums and correctness.
4. Separate compilation time from execution time.
5. Measure both warm and cold execution where relevant.
6. Run multiple iterations and report appropriate statistics.
7. Record compiler version, LLVM version, CPU, optimization flags, and environment.
8. Inspect generated IR and assembly when claiming a compiler optimization.
9. Include memory consumption and allocation counts for memory-related work.
10. Preserve historical results so regressions are visible.

### Required comparison targets

Where applicable, compare against:

- Optimized C.
- Optimized C++.
- Optimized Rust.
- Optimized Java.
- Other relevant domain-specific implementations.

Comparisons must use equivalent optimization settings and algorithms wherever possible.

Do not claim that Nirqoba is faster than another language based on one isolated benchmark.

### Performance acceptance criteria

A change should be accepted when it demonstrates at least one of the following:

- A measurable runtime improvement.
- Reduced memory usage.
- Reduced allocation count.
- Reduced instruction count or memory traffic.
- Improved vectorization or hardware utilization.
- A meaningful improvement in compilation efficiency without harming generated code quality.

A performance optimization that produces no measurable benefit should be reconsidered unless it establishes a necessary architectural foundation.

---

# 6. Implementation Order

The following order is recommended to minimize duplicated work and avoid optimizing an incomplete foundation.

| Order | Task | Priority |
|---:|---|---|
| 1 | Audit existing LLVM and MLIR optimization pipeline | P0 |
| 2 | Alias analysis and memory-effect inference | P0 |
| 3 | Escape analysis and allocation elimination | P0 |
| 4 | GC root-liveness optimization | P0 |
| 5 | Accurate runtime function attributes | P0 |
| 6 | SSA promotion and scalar replacement improvements | P1 |
| 7 | Loop optimization and SIMD vectorization | P1 |
| 8 | Function and call optimization | P1 |
| 9 | Target-aware code generation | P1 |
| 10 | Optimization diagnostics | P1 |
| 11 | Interprocedural optimization and ThinLTO | P2 |
| 12 | Profile-guided optimization | P2 |
| 13 | Data layout and cache optimization | P2 |
| 14 | Advanced memory optimizations | P2 |

This is a dependency-oriented order, not an instruction to delay independent work unnecessarily. Tasks may proceed in parallel only when they do not modify conflicting compiler subsystems or depend on unfinished semantic guarantees.

---

# 7. Coding Agent Instructions

These requirements apply to every agent working on compiler performance.

## 7.1 Architectural rules

- Read the relevant implementation and existing reports before modifying code.
- Preserve the existing TIR → MLIR → LLVM architecture unless a documented architectural change is approved.
- Do not introduce a parallel optimization pipeline without demonstrating why the existing one is insufficient.
- Do not reimplement LLVM optimizations that already exist in the selected LLVM pipeline.
- Prefer exposing correct semantic information to LLVM over implementing duplicate low-level transformations.
- Preserve Nirqoba's ownership, borrowing, and memory-safety guarantees.
- Do not weaken correctness guarantees to obtain benchmark improvements.
- Do not change established project-level architectural decisions without explicit approval from the project owner.

## 7.2 Performance rules

Before implementing an optimization:

1. Identify the actual bottleneck.
2. Locate the responsible compiler or runtime component.
3. Inspect generated MLIR, LLVM IR, or assembly where appropriate.
4. Establish a reproducible baseline.
5. Define the expected optimization.
6. Implement the smallest appropriate change.
7. Verify correctness.
8. Measure the result.
9. Report regressions and trade-offs.

Never claim an optimization works merely because a pass was registered or executed.

A pass running successfully does not prove that it transformed the program.

## 7.3 Safety rules

- Never add unproven LLVM attributes or alias metadata.
- Never assume a pointer is unique without proof.
- Never promote an escaping allocation to stack storage.
- Never remove a GC root while its reference may remain live.
- Never reorder memory operations without valid dependency information.
- Never change floating-point semantics silently.
- Never assume CPU features unsupported by the selected target.
- Never optimize away observable side effects.

## 7.4 Change isolation

Agents should avoid combining unrelated optimization tasks into one implementation.

Each task should have:

- A clearly defined objective.
- A limited set of modified components.
- Dedicated correctness tests.
- Relevant benchmark evidence.
- A report documenting the implementation.

If a task requires architectural changes outside its assigned scope, stop and document the dependency rather than silently expanding the task.

## 7.5 Required completion report

Every completed optimization task must produce a report containing:

1. Problem identified.
2. Root cause.
3. Files modified.
4. Algorithm or transformation implemented.
5. Why the approach is correct.
6. Tests added or modified.
7. LLVM IR or assembly evidence, where applicable.
8. Before-and-after benchmark results.
9. Compilation-time and memory impact, where relevant.
10. Known limitations.
11. Remaining optimization opportunities.

A task is not complete merely because its code compiles.

## 7.6 Code instructions

1. Use namespaces and other things in cpp source files during implementation to make codes look less ugly but without any change in logic and algorithms.

---

# 8. Explicitly Deferred Work

The following should not take priority over the core optimization foundations.

- Custom implementations of standard LLVM optimization passes without evidence of a deficiency.
- Aggressive speculative optimization without profiling data.
- Blind loop unrolling or forced vectorization.
- Premature GPU optimization before CPU execution and the relevant intermediate representations are reliable.
- Complex caching systems without measured evidence of benefit.
- Optimization features that increase compilation complexity but do not improve generated code.
- Benchmark-specific hacks that do not generalize.
- Unsafe memory transformations that compromise ownership or lifetime guarantees.

GPU compilation, accelerator-specific code generation, and domain-specific optimization remain important parts of Nirqoba's long-term direction. They should build on a stable semantic and optimization foundation.

---

# 9. Definition of Performance Maturity

Nirqoba's performance infrastructure should be considered mature only when:

- LLVM receives sufficiently accurate semantic and memory-effect information.
- Escape analysis can eliminate avoidable allocations safely.
- Hybrid memory management introduces minimal unnecessary overhead.
- Generated code makes effective use of SSA, vectorization, and target-specific optimization.
- Interprocedural optimization is available where beneficial.
- Optimization decisions can be inspected and explained.
- Benchmarks are reproducible and cover multiple workload categories.
- Performance regressions can be detected systematically.
- High-level abstractions do not impose unnecessary runtime costs.
- Correctness and memory safety remain intact under optimization.

The ultimate objective is not to create the largest optimization pipeline.

It is to create a compiler that understands programs well enough to generate exceptionally efficient machine code across multiple domains.

**Performance should emerge from the architecture, not from an endless collection of patches.**
