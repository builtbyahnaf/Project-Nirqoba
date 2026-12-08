# Nirqoba — Comprehensive Performance Investigation & Bottleneck Discovery

**Project:** Nirqoba Programming Language  
**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)  
**Investigation Type:** Runtime, Compiler, Memory Architecture & Performance  
**Priority:** Critical  
**Scope:** AO (Allocator Optimization), BO (Builder Optimization), ColO (Collector Optimization), Object Layout, Compiler/Codegen, Runtime Architecture, and Hidden Performance Bottlenecks

---

# 0. Mission Statement

Conduct a comprehensive, evidence-driven investigation into Nirqoba's performance architecture.

This is NOT merely another allocator, builder, or garbage collector optimization task.

We have already invested considerable effort in AO, BO, and ColO. Despite that, Nirqoba still exhibits significant performance gaps against C, C++, Rust, and Java in several workloads. Some recent benchmarks also indicate a substantial regression in garbage collection performance.

There is a possibility that we have been optimizing the wrong layer, or that our current optimization efforts have overlooked a more fundamental bottleneck.

**The objective is to discover what actually consumes execution time, identify architectural inefficiencies, evaluate unfinished optimization work, and produce a prioritized implementation roadmap.**

The investigation must answer:

1. What is currently making Nirqoba slow?
2. Which performance problems are caused by the allocator, builder, and collector?
3. Which problems originate elsewhere in the compiler, generated machine code, runtime ABI, memory layout, or execution architecture?
4. Is our object header unnecessarily large?
5. Are there hidden costs that our existing benchmarks and reports have failed to expose?
6. Which optimizations offer the highest realistic performance improvement?
7. What should we implement first without destabilizing the runtime or sacrificing correctness?

Do not assume our previous conclusions are correct simply because they appear in existing reports.

Challenge them when the source code or measurements disagree. Make sure you make an honest, fair and justified report in reports/bottleneck_discovery.md

Produce one extra artifact alongside the report: reports/performance/performance_cost_model.md. It should estimate the cost of one complete object lifecycle—allocation, initialization, construction, reference publication, traversal, marking, and reclamation. That cost model could expose something we've missed: an operation that looks cheap in isolation but is paid millions of times.
---

# 1. Investigation Rules

## 1.1 Evidence over assumptions

Every significant finding must be supported by at least one of:

- Source-code inspection.
- LLVM IR inspection.
- Generated assembly inspection.
- Runtime instrumentation.
- Reproducible benchmark measurements.
- Memory-layout measurements.
- Controlled experiments.

Do not describe an optimization as successful merely because its implementation looks more efficient.

A reduction in function calls, allocations, branches, or data structures is not automatically a performance improvement.

Measure the actual result.

## 1.2 Inspect the actual repository

Inspect the current repository, including:

- C++ source files (`.cpp`, `.h`, and related files).
- Compiler implementation.
- LLVM IR generation and optimization.
- Runtime implementation.
- Memory management.
- Object representation.
- Root registration and reference tracking.
- GC marking and sweeping.
- Allocation and deallocation.
- Generated runtime interfaces.
- Build configuration and linking.
- Benchmark implementations.
- Existing investigation reports.
- Version logs and recent commit history.

Do not rely exclusively on documentation. Documentation may be outdated or may describe an optimization that was never fully implemented.

## 1.3 Investigation before implementation

This task is primarily an investigation.

**Do not perform broad architectural modifications during the investigation.**

You may create temporary diagnostic instrumentation, isolated experiments, or benchmark prototypes where necessary. Keep those changes separate and document them.

Do not silently modify production behavior.

## 1.4 Preserve existing architectural decisions

Nirqoba's long-term design is a hybrid memory model:

- Deterministic ownership should handle the majority of suitable operations.
- Garbage collection should handle domains where it offers a meaningful advantage.
- Advanced users should retain appropriate control over memory-management behavior.
- Performance must remain a primary architectural requirement.

Do not recommend reverting to a GC-everywhere architecture simply because it simplifies implementation.

The existing production/debug runtime separation must also be preserved:

- `nirqoba_runtime`: production runtime.
- `nirqoba_runtime_debug`: debug runtime.
- `NRQ_RUNTIME_DEBUG_ENABLED`: compile-time configuration.

Debug-only profiling, validation, tracking, and diagnostics must not unnecessarily burden production execution.

---

# 2. Establish the Correct Benchmark Baseline

Before investigating performance, establish exactly which compiler and runtime binaries were measured.

This is especially important because Nirqoba's versioning convention differs from a conventional latest-version-is-release workflow.

## 2.1 Versioning convention

The current working build is not necessarily the latest completed release.

Benchmarks are generally executed against the previous completed release (n-1).

Consequently:

- The current working version must not automatically be reported as the benchmarked compiler version.
- The latest repository version must not be assumed to be the version used in a benchmark.
- The actual executable and its build provenance must determine the measured version.

A previous investigation appears to have confused the working version with the benchmarked compiler version.

Our current understanding is:

- Peak-performing compiler: probably `0.257-beta`.
- Regressed compiler: probably `0.260-beta`.
- Current working development version: approximately `0.266-beta`.

These are provisional identities. Verify them.

Do not treat them as established facts until the actual binaries, build metadata, and source commits have been matched.

## 2.2 Benchmark data requiring verification

The following measurements were supplied during the previous investigation.

| Workload | Earlier | Later | Observed change |
|---|---:|---:|---:|
| Test 01 Allocation | 137 ms | 140 ms | Nearly unchanged |
| Test 01 Traversal | 9 ms | 10 ms | Nearly unchanged |
| Test 01 Collection | 25 ms | 77 ms | 3.08x slower |
| Test 02 Build | 478 ms | 558 ms | 1.17x slower |
| Test 02 Traversal | 15 ms | 16 ms | Nearly unchanged |
| Test 02 Collection | 85 ms | 234 ms | 2.75x slower |
| Test 03 Build | 102 ms | 135 ms | 1.32x slower |
| Test 03 Collection | 25 ms | 88 ms | 3.52x slower |

The likely comparison is `0.257-beta` against `0.260-beta`, but the original benchmark labels and binary provenance must be checked.

### Initial observation

The most suspicious pattern is:

- Allocation is relatively stable.
- Traversal is relatively stable.
- Collection becomes approximately 2.8–3.5 times slower.
- Construction also regresses, although less dramatically.

This suggests that the regression may be concentrated in collection-related work, or in shared infrastructure used by collection.

However, do not immediately conclude that the collector itself is responsible.

A shared synchronization mechanism, memory-layout change, page-management operation, root-management change, or instrumentation path could produce similar symptoms.

## 2.3 Required benchmark metadata

Every benchmark result must identify:

| Field | Description |
|---|---|
| `compiler_version` | Actual version of the compiler executable |
| `working_version` | Version of the development workspace |
| `baseline_release` | Release used as the comparison baseline |
| `compiler_commit` | Exact compiler source commit |
| `runtime_commit` | Exact runtime source commit |
| `runtime_configuration` | Production or debug |
| `build_configuration` | Debug, Release, RelWithDebInfo, etc. |
| `optimization_flags` | Compiler and LLVM optimization settings |
| `linker_configuration` | Linker and relevant options |
| `benchmark_commit` | Exact benchmark harness revision |
| `timestamp` | Benchmark execution time |
| `environment` | CPU, OS, RAM, compiler toolchain |
| `iterations` | Warmup and measured iteration counts |

If existing benchmark artifacts do not contain enough information, explicitly mark their provenance as unverified.

Do not manufacture missing metadata.

## 2.4 Benchmark methodology

Where possible:

- Build both versions from exact commits.
- Use identical build configurations.
- Use identical benchmark inputs.
- Use the same runtime configuration.
- Perform warmups.
- Run multiple measured iterations.
- Report median, minimum, maximum, and variance.
- Keep machine conditions as consistent as possible.
- Separate compilation time from program execution time.
- Separate GC time from total program execution time.

Do not compare a production runtime against a debug runtime.

---

# 3. AO — Allocator Optimization Investigation

**Objective:** Determine whether the allocation architecture itself is efficient enough, and whether any unfinished AO work is responsible for performance gaps.

Inspect all allocator-related code, including TLABs, pages, spans, free lists, allocation fast paths, large-object allocation, and memory reclamation interfaces.

## 3.1 Existing observations

Previous investigations indicate:

- Nirqoba's allocation performance is substantially slower than Java in some workloads.
- The allocator has received reusable-page indexing and free-span management improvements.
- Allocation and traversal performance have sometimes remained relatively stable despite collection regressions.
- Object construction may be paying substantial runtime overhead even when the underlying allocation operation is reasonably efficient.

One especially important observation from `java-gap.md`:

**The cost of constructing an object may be much larger than the cost of reserving its raw memory.**

Do not conflate object allocation with the complete object-construction process.

## 3.2 Investigate the following

### A. Allocation fast path

Determine:

- How many operations occur for a normal allocation?
- How many branches are executed?
- How many runtime function calls are involved?
- Does allocation require locking?
- Are TLABs actually being used efficiently?
- Does the generated code perform the bump-pointer operation directly?
- Is allocation delegated through a runtime call unnecessarily?
- Can LLVM optimize the allocation sequence?
- Are alignment checks repeated unnecessarily?
- Is zero-initialization performed even when it is not required?

Investigate whether the compiler could emit an inline TLAB bump-allocation fast path with a runtime slow path.

This is a potentially high-impact optimization.

### B. TLAB architecture

Investigate:

- TLAB size and refill frequency.
- Per-thread versus shared allocation state.
- Cache-line contention.
- TLAB waste.
- Fragmentation.
- Refill synchronization.
- Large-object allocation.
- Allocation behavior under multithreaded workloads.

Do not simply increase TLAB size without measuring the consequences.

### C. Page and span management

Inspect:

- Reusable-page indexing.
- Free-span ordering.
- Span coalescing.
- Page acquisition.
- Page release.
- Bitmap management.
- Metadata allocation.
- Fragmentation behavior.
- Repeated scanning.
- Whether allocation and collection maintain conflicting data structures.

Verify whether the free-span ordering fix and page-index work are complete and correct.

### D. Allocator scalability

Even if single-threaded performance is acceptable, determine whether allocation scales with multiple threads.

Look for:

- Global locks.
- Atomic contention.
- False sharing.
- Shared counters.
- Cache-line bouncing.
- Unnecessary cross-thread coordination.

### E. Memory reservation and zero-fill

Investigate whether Nirqoba unnecessarily:

- Initializes memory that will immediately be overwritten.
- Clears unused portions of allocated pages.
- Performs redundant initialization.
- Touches memory earlier than necessary.
- Uses overly conservative allocation sizes.

Any proposal to eliminate zero-fill must preserve memory-safety guarantees and prevent uninitialized data from becoming observable.

## 3.3 Required AO deliverable

Provide:

1. Current allocator architecture.
2. Actual allocation fast-path operation sequence.
3. Identified unfinished AO work.
4. Allocation overhead breakdown.
5. Memory fragmentation analysis.
6. Multithreaded scalability observations.
7. High-impact optimization candidates.
8. Expected performance impact and implementation risk.

---

# 4. BO — Builder and Object Construction Optimization

**Objective:** Investigate the complete cost of constructing an object, not merely allocating its memory.

This is potentially one of Nirqoba's largest remaining performance opportunities.

## 4.1 Existing observations

The previous `reports/performance/java-gap.md` investigation identified a major Java performance gap in object-heavy workloads.

Its recorded figures include:

| Workload | Nirqoba | Java | Approximate Nirqoba overhead |
|---|---:|---:|---:|
| Test 01 allocation | 137 ms | 2.48 ms | 55.2x |
| Test 02 build | 478 ms | 16 ms | 29.9x |
| Test 03 build | 102 ms | 5.72 ms | 17.8x |

These are historical report figures, not independently verified current measurements.

The report also identified approximately nine runtime operations/calls around certain recursive object-construction paths.

These included operations related to:

- Opening a root frame.
- Registering root slots.
- Allocation.
- Publishing references.
- Transferring pins or ownership.
- Closing the frame.

The report estimated approximately 350–470 CPU cycles of runtime overhead per constructed node before memory traffic.

**This estimate must be independently verified.**

A particularly important concern is that LLVM-generated code and the statically linked MSVC runtime may sit across optimization boundaries that prevent cross-translation-unit inlining or broader optimization.

Investigate this rather than assuming the linker or LLVM will automatically eliminate the overhead.

## 4.2 Root management

Inspect:

- Root-frame opening.
- Root-slot registration.
- Root-slot indexing.
- Root-frame closure.
- Root removal.
- Reference publication.
- Managed-reference handoff.
- Pin transfers.
- Root-table lookup.
- Root-table resizing.
- Frame descriptor generation.
- Frame descriptor registration.

Previous BO work reportedly introduced:

- Compiler-generated frame descriptors.
- Flat open-addressing root-slot tables.
- Batched frame-end releases.
- Static registration for trusted descriptors.
- Reduced validation in production builds.

Verify which of these changes actually exist in the current implementation.

Also determine whether they meaningfully reduce the cost of constructing large object graphs.

## 4.3 Investigate call fusion

Evaluate whether operations such as:

- Opening a frame and publishing its slots.
- Returning an object and transferring its managed references.
- Registering multiple root slots.
- Closing a frame and releasing multiple slots.

Can be combined into fewer operations.

Do not fuse operations if doing so compromises GC correctness, exception safety, or ownership semantics.

## 4.4 Investigate generated code

For representative object-construction programs:

1. Inspect the generated LLVM IR.
2. Inspect optimized LLVM IR.
3. Inspect generated assembly.
4. Count runtime calls.
5. Identify indirect calls.
6. Identify redundant branches.
7. Identify repeated metadata lookups.
8. Identify unnecessary memory initialization.
9. Identify redundant reference operations.
10. Determine whether the compiler emits unnecessarily complicated object-construction sequences.

Measure the actual machine-code cost.

## 4.5 Builder optimization candidates

Investigate, but do not automatically implement:

- Inline allocation fast paths.
- Combined root-frame operations.
- Fused managed-reference handoffs.
- Root-frame reuse where semantically safe.
- Elimination of redundant null initialization.
- Elimination of unnecessary zero-fill.
- Reduced runtime calls per constructed object.
- More efficient generated object-construction code.
- Improved inlining across runtime/compiler boundaries.
- Alternative runtime linkage or bitcode-based runtime optimization.

## 4.6 Required BO deliverable

Provide:

1. Complete construction lifecycle.
2. Runtime calls per constructed object.
3. Generated IR and assembly observations.
4. Root-management overhead.
5. Identified unfinished BO work.
6. Optimization candidates ranked by expected impact.
7. A benchmark demonstrating whether each existing BO optimization actually helps.

---

# 5. ColO — Collector Optimization Investigation

**Objective:** Identify why collection performance regressed and determine whether the current collector architecture has avoidable overhead.

This investigation is especially important because the supplied benchmark data suggests a substantial collection regression.

## 5.1 Existing observations

Previous work has reportedly introduced:

- Free-span ordering correction.
- Reusable-page indexing.
- Page-ordered sweeping.
- Young-only minor collection.
- Byte-sized GC slices.
- Narrow-layout marking fast paths.
- Various hot-path optimizations.

The following commits are known investigation landmarks:

| Change | Commit |
|---|---|
| Free-span ordering fix | `f1d2b4204ceff2e03868ac18fa6c0f62bc0e017b` |
| Page-ordered sweep | `e830b65b85994abe5cc18156a277d67d81d7c37a` |
| Production/debug runtime separation | `c0e0542c947fb8588134b0d63bd5115f3e1d490c` |
| Narrow-layout marking fast path | `5d62abf2cdaf7c1f4970f2c68cd093092fd8d11` |

Verify their actual implementation and their relationship to the correctly identified benchmark commits.

Do not assume that every listed change is responsible for the regression.

## 5.2 Narrow-layout marking observation

A previous source inspection identified a fast path in `runtime/src/gc.cpp`:

`enqueue_narrow_children_locked(ObjectHeader*, MarkContext&)`

For eligible objects without a trace callback, with a small number of reference offsets and a compatible element layout, the collector reads reference pointers directly and enqueues them.

Otherwise, it falls back to `trace_children()`.

This bypasses the trace callback for eligible objects.

It appears to be a reasonable optimization in isolation.

However, its actual benefit and any interaction with other marking logic must be measured.

Do not revert it merely because it is one of the newer changes.

## 5.3 Split collection into measurable stages

The total GC time is insufficient for diagnosing the problem.

Measure the following independently:

1. Collection initiation.
2. Root discovery.
3. Root scanning.
4. Mark queue initialization.
5. Object marking.
6. Reference traversal.
7. Weak-reference processing, if applicable.
8. Finalization.
9. Sweep preparation.
10. Page iteration.
11. Bitmap scanning.
12. Object reclamation.
13. Free-span generation.
14. Span coalescing.
15. Page-index maintenance.
16. Collection completion and synchronization.

Report both individual stage times and total time.

Ensure stage instrumentation does not materially distort production benchmark timings.

Use diagnostic builds for detailed profiling and separate production builds for authoritative timing comparisons.

## 5.4 Investigate likely regression sources

These are hypotheses, not conclusions.

### A. Sweep overhead

Inspect `sweep_chunk_locked()` and related sweep logic.

Investigate:

- Page iteration complexity.
- Bitmap scanning.
- Empty-page detection.
- Object reclamation.
- Repeated metadata access.
- Cache locality.
- Free-span generation.
- Page-release overhead.

### B. Span coalescing

Inspect `release_span_locked()` and related logic.

Investigate:

- Array shifting.
- Linear scans.
- Repeated merging.
- Fragmentation.
- Worst-case complexity.
- Whether preserving ordering introduced significant overhead.

### C. Page-index maintenance

Investigate whether reusable-page indexing reduces allocation time but increases collection or page-management time.

Measure both sides of the trade-off.

### D. Byte-sized GC slices

Investigate:

- Slice size.
- Number of slices.
- Lock reacquisition frequency.
- Synchronization overhead.
- Scheduling overhead.
- Queue management.
- Work distribution.
- Whether small slices cause excessive repeated setup work.

A design intended to improve responsiveness may accidentally reduce throughput.

### E. Marking architecture

Investigate:

- Mark queue structure.
- Queue allocation.
- Pointer chasing.
- Trace callback overhead.
- Object metadata lookups.
- Branch predictability.
- Duplicate reference processing.
- Visited-object checks.
- Reference offset iteration.

### F. Collection synchronization

Look for:

- Global collector locks.
- Mutator synchronization.
- Stop-the-world pauses.
- Lock contention.
- Atomic operations.
- Repeated lock acquisition.
- Thread wakeups.
- Unnecessary synchronization between collection phases.

### G. Young-generation behavior

Verify whether minor collections genuinely avoid old-generation work.

Measure:

- Old-page visitation.
- Remembered-set overhead.
- Cross-generation references.
- Dirty-card or equivalent tracking.
- Promotion costs.
- Major-collection frequency.

Do not assume that a feature called young-only collection is actually young-only in its expensive execution paths.

## 5.5 Required GC counters

Where feasible, collect:

- Objects discovered.
- Objects marked.
- Objects scanned.
- Objects reclaimed.
- Objects surviving collection.
- Bytes scanned.
- Bytes reclaimed.
- Pages visited.
- Pages skipped.
- Bitmap words scanned.
- Free spans generated.
- Spans coalesced.
- Mark queue operations.
- Duplicate references encountered.
- Slice count.
- Lock acquisition count.
- Lock wait time.
- Collection pause time.

Compare these counters across the correctly identified versions.

The purpose is to determine whether the regression is caused by:

- More work being performed.
- The same work becoming more expensive.
- More synchronization.
- Worse memory locality.
- A combination of these factors.

## 5.6 Required ColO deliverable

Provide:

1. Actual GC architecture.
2. Stage-by-stage timing breakdown.
3. Regression analysis.
4. Verification of previously implemented optimizations.
5. Identified unfinished ColO work.
6. Controlled experiments isolating suspicious changes.
7. A recommended correction plan.

---

# 6. Critical Investigation — Object Header and Memory Layout

**Priority: Very High**

I strongly suspect that Nirqoba's object representation may be imposing a substantial performance and memory-footprint penalty.

The previous Java-gap report estimated:

- Nirqoba object header: approximately 96 bytes.
- Example object payload: approximately 24 bytes.
- Total aligned footprint: approximately 128 bytes.
- Comparable Java object footprint: approximately 48 bytes under the report's assumptions.

The report estimated that a tree containing 2,097,151 nodes could consume approximately 256 MB in Nirqoba versus approximately 48 MB in Java.

These figures are estimates and must be independently verified against the actual implementations.

**Do not assume that the existing 96-byte figure represents the irreducible cost of Nirqoba's object model.**

Investigate whether it is an architectural necessity, historical accumulation, implementation artifact, or an unfortunate combination.

## 6.1 First: inspect the actual object header

Find every field contained in the current object header.

For each field, document:

| Field | Size | Purpose | Required in every object? | Hot-path usage |
|---|---:|---|---|---|
| Field A | Actual | Actual purpose | Yes/No | Frequency |
| Field B | Actual | Actual purpose | Yes/No | Frequency |

Use actual `sizeof`, `alignof`, offsets, and relevant compiler/runtime layout rules.

Do not rely on manually adding field sizes.

Account for:

- Padding.
- Alignment.
- Atomic types.
- Pointer width.
- Inheritance or embedded structures.
- Conditional compilation.
- Allocator metadata.
- Per-object metadata.
- Metadata stored outside the object.

Distinguish between:

1. Logical header size.
2. Physical header size.
3. Allocator metadata overhead.
4. Alignment overhead.
5. Total per-object footprint.

## 6.2 Evaluate multiple header sizes

Do not settle on 48 bytes simply because it sounds reasonable.

Investigate at least these targets:

| Candidate | Investigation |
|---|---|
| 96 bytes | Current baseline, if verified |
| 64 bytes | Moderate reduction |
| 48 bytes | Aggressive compact layout |
| 40 bytes | Further reduction |
| 32 bytes | Compact layout |
| 24 bytes | Extreme compact layout |

The exact sizes are targets for investigation, not guaranteed feasible layouts.

For every candidate, determine:

- Whether it is structurally possible.
- Which fields must remain.
- Which fields can be compressed.
- Which fields can be derived.
- Which fields can be moved elsewhere.
- Whether side metadata is required.
- Whether pointer tagging is viable.
- Whether additional memory indirection would be introduced.
- Whether GC performance improves or degrades.
- Whether allocation performance improves or degrades.
- Whether object traversal becomes faster or slower.

Do not optimize the header in isolation.

## 6.3 Investigate a hybrid object-header architecture

Consider whether different object categories should use different metadata layouts.

For example:

**Compact objects**
- Small objects.
- Simple payloads.
- Few or no references.
- Minimal metadata requirements.

**Reference-bearing objects**
- Objects requiring GC tracing.
- Objects with reference offsets.
- Objects with more complicated ownership relationships.

**Complex objects**
- Objects requiring finalization.
- Objects with custom tracing.
- Objects with additional runtime state.

**Specialized runtime objects**
- Objects that need additional metadata for particular runtime operations.

Investigate whether the runtime can choose a layout based on actual object requirements rather than forcing every object to pay for the largest possible header.

Do not create unnecessary object categories merely for the sake of complexity.

## 6.4 Investigate split hot/cold metadata

A potentially interesting alternative:

- Keep frequently accessed metadata close to the object.
- Move rarely accessed metadata into a separate structure.
- Access cold metadata only when necessary.

For example, some finalization or debugging metadata might not need to occupy every object's hot allocation footprint.

However, this must be evaluated carefully.

A smaller header can become slower if it introduces:

- Extra pointer indirection.
- More cache misses.
- More side-table lookups.
- Additional synchronization.
- Complicated GC metadata access.

Measure total execution performance, not just bytes saved.

## 6.5 Investigate metadata compression

Explore:

- Smaller integer representations.
- Compact flags.
- Bitfields where appropriate.
- Pointer tagging, where alignment and portability permit.
- Derivable object properties.
- Shared type descriptors.
- Shared trace metadata.
- Type-level metadata instead of repeated per-object metadata.
- Relative offsets instead of full pointers, where viable.

Check all relevant architecture and ABI constraints.

Do not sacrifice portability or correctness for a small theoretical memory saving.

## 6.6 Investigate object payload and allocator interaction

A smaller header may change:

- Size classes.
- Page utilization.
- Allocation density.
- Cache-line occupancy.
- Cache locality.
- Fragmentation.
- Sweep efficiency.
- Marking throughput.
- Memory bandwidth consumption.

Benchmark representative workloads, including:

- Tiny objects.
- Medium objects.
- Large objects.
- Linked lists.
- Trees.
- Dense object graphs.
- Objects with no references.
- Objects with many references.

The objective is not merely to reduce memory consumption.

The objective is to improve the complete allocation → construction → traversal → collection lifecycle.

## 6.7 Header experiment matrix

Produce a theoretical layout comparison first.

Then, if feasible, implement isolated experimental prototypes.

Compare:

| Metric | 96B | 64B | 48B | 40B | 32B | 24B |
|---|---:|---:|---:|---:|---:|---:|
| Actual header size | | | | | | |
| Average object footprint | | | | | | |
| Allocation time | | | | | | |
| Construction time | | | | | | |
| Traversal time | | | | | | |
| Marking time | | | | | | |
| Sweeping time | | | | | | |
| Total GC time | | | | | | |
| Peak memory | | | | | | |
| Cache behavior | | | | | | |
| Implementation complexity | | | | | | |

Use `N/A` where a layout cannot be implemented safely or meaningfully.

Do not fabricate experimental results.

## 6.8 Required conclusion

Answer these questions explicitly:

1. Is 96 bytes justified?
2. Is 48 bytes realistically achievable?
3. Is 32 bytes achievable without unacceptable trade-offs?
4. Is 24 bytes structurally feasible?
5. Would a hybrid layout outperform a uniform layout?
6. Would side metadata make the smaller header slower?
7. Which metadata belongs in every object?
8. Which metadata should be shared or moved elsewhere?
9. What layout would you recommend for production Nirqoba?

Give a concrete recommendation with evidence.

---

# 7. Hidden Bottleneck Investigation — Look Beyond AO, BO, and ColO

**Priority: Critical**

This section is particularly important.

We may have been focusing too heavily on allocator, builder, and collector performance while overlooking other architectural bottlenecks.

Investigate the complete execution pipeline.

Do not assume that the performance problem must belong to one of the three existing optimization tracks.

## 7.1 Compiler-generated code quality

Inspect whether Nirqoba generates unnecessarily expensive machine code.

Investigate:

- LLVM IR quality.
- LLVM optimization pipeline.
- Optimization pass ordering.
- Inlining decisions.
- Function specialization.
- Redundant loads and stores.
- Bounds checks.
- Runtime checks.
- Reference-management instructions.
- Unnecessary branches.
- Register pressure.
- Spills.
- Indirect calls.
- Unnecessary memory copies.
- Unoptimized loops.
- Missed vectorization.
- Missed constant propagation.
- Missed dead-code elimination.

Compare generated code with equivalent C, C++, and Rust implementations.

Do not compare source-code length or syntax.

Compare actual optimized machine code.

## 7.2 Runtime ABI and function-call overhead

Investigate the boundary between compiler-generated code and the runtime.

Look for:

- Excessive runtime calls.
- ABI mismatches or inefficient calling conventions.
- Cross-translation-unit optimization limitations.
- Static-library optimization boundaries.
- Unnecessary wrappers.
- Function-pointer dispatch.
- Virtual calls.
- Indirect calls.
- Redundant parameter passing.
- Stack-frame overhead.
- Unnecessary temporary objects.

Determine whether the current runtime-linking architecture prevents important optimizations.

Evaluate whether LLVM bitcode integration, LTO, or other approaches could help.

Do not recommend replacing the runtime architecture without quantifying the actual benefit and implementation cost.

## 7.3 Memory bandwidth and cache locality

Investigate whether Nirqoba spends excessive time moving memory rather than computing.

Look for:

- Poor object locality.
- Pointer chasing.
- Large object headers.
- Excessive metadata reads.
- Cache-line underutilization.
- Cache misses.
- TLB misses.
- False sharing.
- Memory bandwidth saturation.
- Unnecessary copying.
- Fragmented allocations.

Use hardware performance counters where available.

At minimum, attempt to distinguish CPU execution overhead from memory-system overhead.

## 7.4 Synchronization and atomics

Inspect every performance-critical path for:

- Mutex operations.
- Spinlocks.
- Atomics.
- Memory fences.
- Shared counters.
- Lock contention.
- Unnecessary synchronization.
- Thread coordination.
- Cache-line bouncing.

A single-threaded benchmark can still suffer from expensive synchronization primitives.

Determine whether synchronization is actually necessary for the operation being performed.

## 7.5 Type metadata and tracing architecture

Investigate:

- Runtime type descriptors.
- Trace callbacks.
- Reference-offset tables.
- Type lookups.
- Object metadata retrieval.
- Dynamic dispatch.
- Per-object versus per-type metadata.
- Repeated type information.
- Metadata caching.

Could type-level metadata be shared more efficiently?

Could certain tracing operations be generated directly by the compiler?

Could static information eliminate runtime lookups?

## 7.6 Compiler/runtime boundary overhead

Investigate whether the compiler emits too many operations because it does not understand the runtime's internal semantics well enough.

For example:

- Can ownership transfer be represented more efficiently?
- Can reference publication be combined?
- Can root management be simplified?
- Can known object layouts eliminate generic runtime calls?
- Can statically known object types avoid dynamic tracing?
- Can compiler-generated descriptors replace repeated runtime setup?

The goal is to avoid unnecessary runtime work, not merely make that work faster.

## 7.7 Exception, safety, and diagnostic overhead

Investigate whether production builds accidentally retain:

- Debug assertions.
- Runtime validation.
- GC tracking.
- Profiling counters.
- Diagnostic branches.
- Expensive safety checks.
- Unnecessary error-path preparation.

Verify the production/debug split in actual binaries.

Inspect generated assembly where necessary.

Do not remove safety guarantees merely to improve benchmarks.

## 7.8 Standard library and language-level overhead

Investigate whether high-level operations introduce unexpected runtime overhead.

Look at:

- String handling.
- Containers.
- Iterators.
- Dynamic dispatch.
- Generic abstractions.
- Reference-counted structures, if present.
- Temporary object creation.
- Copying and moves.
- Closure or lambda representation.
- Collection APIs.

Do not assume that a fast runtime automatically means fast language-level programs.

## 7.9 OS and memory allocation interaction

Investigate:

- Virtual memory reservation.
- Page commitment.
- System allocation calls.
- Page faults.
- Memory mapping.
- Page release.
- Heap expansion.
- Memory reclamation.
- Working-set growth.

Determine whether Nirqoba performs unnecessary operating-system interactions.

## 7.10 Benchmark blind spots

Investigate whether our current benchmarks are hiding problems.

Questions:

- Do benchmarks measure realistic application behavior?
- Are warmups sufficient?
- Are JIT warmups and JVM behavior handled fairly?
- Are allocations and collections measured separately?
- Are GC workloads comparable across languages?
- Are compiler optimization settings equivalent in intent?
- Are benchmark inputs identical?
- Is the benchmark dominated by a particular object size?
- Are we measuring memory bandwidth or runtime overhead?
- Are the reported results stable?
- Are we accidentally benchmarking debug code?
- Are compiler binaries being confused with workspace versions?

Identify workloads that are missing from our existing suite.

---

# 8. Comparative Investigation: C, C++, Rust, and Java

The goal is not to copy another language's architecture blindly.

The goal is to understand why its implementation performs better in particular workloads.

For each relevant workload, compare:

- Allocation strategy.
- Object representation.
- Memory overhead.
- Construction sequence.
- Runtime calls.
- Reference management.
- Cache locality.
- Collection overhead.
- Generated machine code.
- Compiler optimizations.

Pay particular attention to Java.

Java's object model and garbage collector may have implementation advantages that are not obvious from source-level comparisons.

Investigate:

- Object header design.
- Compressed references.
- Object alignment.
- Thread-local allocation buffers.
- Fast allocation paths.
- GC barriers.
- Generational collection.
- Heap layout.
- Runtime intrinsics.
- JIT optimization.

Distinguish JVM-specific advantages from advantages that Nirqoba could realistically reproduce in an ahead-of-time compiler.

Do not assume Nirqoba should copy Java's object model.

Do not assume C or Rust's performance is automatically achievable simply by reducing GC overhead.

---

# 9. Unfinished Work Audit

Existing optimization plans may be partially implemented, abandoned, or superseded.

Audit the actual status of all AO, BO, and ColO work.

Inspect:

- Existing plans.
- Progress reports.
- Version logs.
- Commit history.
- Source implementation.
- Benchmark evidence.

Create a table:

| Optimization | Track | Planned | Implemented | Verified | Benchmark evidence | Remaining work |
|---|---|---|---|---|---|---|
| Example | AO | Yes | Yes/No/Partial | Yes/No | Yes/No | Details |

Classify each item as:

- Not started.
- Partially implemented.
- Implemented but unverified.
- Implemented and benchmarked.
- Completed.
- Superseded.
- Abandoned.
- Requires redesign.

Pay particular attention to the BO work that previously had code-level optimization claims but no corresponding benchmark evidence.

An implementation is not finished merely because its code has been merged.

---

# 10. Controlled Experiment Strategy

The investigation must produce a reproducible experimental plan.

## 10.1 Isolate individual changes

Where possible, compare:

- Baseline implementation.
- Baseline plus one optimization.
- Baseline plus a second optimization.
- Combined optimizations.

Avoid changing several architectural variables simultaneously.

## 10.2 Prioritize representative workloads

Use the existing stress tests, but also investigate additional workloads if necessary.

At minimum:

1. Integer arithmetic.
2. Recursive computation.
3. Tiny-object allocation.
4. Large-object allocation.
5. Linked-list construction.
6. Linked-list traversal.
7. Binary-tree construction.
8. Binary-tree traversal.
9. High-survival GC workload.
10. High-reclamation GC workload.
11. Objects with no references.
12. Objects with many references.
13. String-heavy workload.
14. Mixed allocation workload.
15. Multithreaded allocation and collection.

The goal is to distinguish architectural weaknesses instead of relying on a single synthetic workload.

## 10.3 Measure more than execution time

Collect:

- Execution time.
- Allocation throughput.
- Objects constructed per second.
- Bytes allocated.
- Peak memory.
- Average object footprint.
- GC time.
- GC pause time.
- Objects scanned.
- Objects reclaimed.
- Cache misses.
- Branch mispredictions.
- Instructions executed.
- Cycles executed.
- Lock contention.
- Runtime calls per operation.

Some metrics may not be available on the current platform. Document that limitation instead of inventing values.

---

# 11. Optimization Prioritization

Once the investigation is complete, rank the optimization opportunities.

Use this table:

| Rank | Optimization | Track | Expected impact | Evidence | Complexity | Risk | Dependencies |
|---|---|---|---|---|---|---|---|

Use these impact categories:

- Critical.
- Very High.
- High.
- Medium.
- Low.

Use these risk categories:

- Low.
- Moderate.
- High.
- Architectural.

The priority must reflect realistic expected performance improvement, not implementation novelty.

A small architectural change that removes a costly operation from every object construction may be more valuable than a sophisticated GC optimization.

## 11.1 Suggested initial investigation priorities

These are starting hypotheses, not mandatory conclusions.

| Priority | Investigation | Reason |
|---|---|---|
| 1 | Benchmark provenance and regression reproduction | We need trustworthy baselines |
| 2 | GC stage-level regression analysis | Collection regression is unusually large |
| 3 | Object header and total footprint | Potentially enormous memory and cache impact |
| 4 | Object construction runtime-call count | Existing report suggests substantial per-object overhead |
| 5 | Generated code and ABI boundaries | Potentially hidden compiler/runtime bottleneck |
| 6 | AO fast-path efficiency | Allocation may still have major headroom |
| 7 | BO completion and measurement | Existing optimizations need verification |
| 8 | Synchronization and cache behavior | Possible shared bottleneck |
| 9 | Remaining ColO work | Optimize only after identifying the expensive stages |
| 10 | Additional workload coverage | Avoid optimizing benchmark artifacts rather than the language |

Reorder these priorities if the evidence supports a different sequence.

---

# 12. Performance Safety and Architectural Constraints

Any future implementation plan must respect these constraints.

1. Do not regress already-fast arithmetic and traversal workloads to improve GC.
2. Do not introduce additional production instrumentation without proving its cost is negligible.
3. Do not make the default memory model GC-everywhere.
4. Do not compromise ownership correctness.
5. Do not introduce unnecessary metadata indirection merely to reduce header size.
6. Do not sacrifice object-layout portability without explicit justification.
7. Do not increase synchronization unnecessarily.
8. Do not optimize a synthetic benchmark at the expense of realistic application performance.
9. Do not accept performance improvements that depend on undefined behavior.
10. Do not claim success without reproducible benchmark evidence.

Any future memory-model migration must have a frozen pre-migration performance baseline.

The migration must be evaluated against that baseline, not against an unrelated development build.

---

# 13. Required Final Investigation Report

Return a single comprehensive Markdown report:

`reports/performance/COMPREHENSIVE_PERFORMANCE_INVESTIGATION.md`

The report must contain the following sections.

## A. Executive Summary

Summarize:

- Current performance condition.
- Most significant confirmed bottlenecks.
- Biggest hidden discoveries.
- Most important architectural weaknesses.
- Recommended next steps.

Be direct. Do not disguise serious problems with optimistic language.

## B. Repository and Version Verification

Include:

- Current working version.
- Actual benchmarked versions.
- Relevant commit SHAs.
- Benchmark provenance.
- Any unresolved version uncertainty.

## C. Current Performance Architecture

Explain the compiler-to-runtime execution pipeline, allocation architecture, object representation, root management, and collector architecture.

Include diagrams where useful.

## D. Benchmark Analysis

Provide verified benchmark tables.

Explain:

- Regressions.
- Improvements.
- Stable workloads.
- Unexplained behavior.
- Missing measurements.

## E. AO Investigation

Document allocator architecture, bottlenecks, unfinished work, and recommendations.

## F. BO Investigation

Document construction lifecycle, runtime calls, generated code, root-management overhead, unfinished work, and recommendations.

## G. ColO Investigation

Document collector architecture, regression sources, stage timings, unfinished work, and recommendations.

## H. Object Header Investigation

Provide:

- Actual current header structure.
- Actual memory footprint.
- Candidate layout comparisons.
- Compact-header feasibility.
- Hybrid-layout feasibility.
- Hot/cold metadata recommendations.
- Final recommended layout.

Explicitly answer whether 48, 32, or 24 bytes is realistic. DO NOT declare the header redesign plan successful just because it gets 24 bytes. A 24-byte header with an expensive side-table lookup could lose to a 48-byte header. We want the fastest total architecture, not the smallest number on a struct.

## I. Hidden Bottleneck Findings

Document issues outside AO, BO, and ColO.

This section is mandatory.

If you find that the dominant bottleneck is elsewhere, make that the central finding rather than forcing it into an existing optimization category.

## J. Unfinished Work Audit

Include the complete AO/BO/ColO implementation-status table.

## K. Root Cause Analysis

For every confirmed bottleneck, include:

- What is happening.
- Why it happens.
- Where it happens in the source.
- How it affects performance.
- Which workloads it affects.
- How it was verified.
- Confidence level.

Separate confirmed causes from plausible hypotheses.

## L. Recommended Optimization Roadmap

Provide a phased implementation plan.

For each phase:

- Objective.
- Exact source areas.
- Required changes.
- Dependencies.
- Correctness risks.
- Benchmark requirements.
- Acceptance criteria.

## M. Performance Acceptance Criteria

Recommend concrete performance gates.

At minimum:

- No unexplained regression in existing workloads.
- No production overhead from debug-only features.
- No unverified improvement claims.
- No significant regression in allocation, traversal, or collection.
- Memory footprint improvements must be measured.
- All major architectural changes must have before/after benchmark evidence.

## N. Unresolved Questions

List every important question that could not be answered.

Do not hide uncertainty.

---

# 14. Evidence and Source Referencing Requirements

For every major finding, include:

- Exact source file.
- Relevant function or class.
- Line numbers where available.
- Relevant commit SHA.
- Relevant benchmark artifact.
- Measurement or experiment supporting the conclusion.

For example:

`runtime/src/gc.cpp` → `sweep_chunk_locked()` → relevant lines.

Do not invent source references or line numbers.

If a finding comes from an existing report rather than an independent experiment, label it accordingly.

If the source code and documentation disagree, report the discrepancy.

If a function is missing, renamed, or no longer relevant, state that explicitly.

---

# 15. Final Instructions to the Agent

This investigation should be thorough enough that the next implementation phase does not have to repeat the same discovery work.

Do not merely summarize existing reports.

Do not blindly follow existing AO, BO, and ColO roadmaps.

Do not assume the GC is the only problem.

Do not assume object headers must remain 96 bytes.

Do not assume 48 bytes is the correct answer.

Do not assume 24 bytes is impossible.

Do not recommend complex architectural changes without explaining their measurable benefit.

**Look for the bottleneck we have not noticed yet.**

The most valuable discovery may not be another allocator optimization or another GC optimization. It may be an unnecessary runtime operation emitted for every object, an inefficient object representation, an ABI boundary preventing optimization, a cache-locality problem, or an architectural decision that makes every workload pay for functionality it does not need.

Investigate the entire pipeline.

If an existing design is fundamentally inefficient, say so.

If an optimization has been completed but provides negligible benefit, say so.

If a previous assumption was wrong, correct it.

If the evidence points toward a completely different optimization direction, recommend that direction.

**The final deliverable must be a detailed, technically grounded Markdown investigation report—not a generic list of possible optimizations.**

The objective is to understand Nirqoba's performance deeply enough to make the next architectural decisions with confidence.