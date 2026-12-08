# Nirqoba : Pre-Migration Performance Optimization Track

**Track:** Pre-Migration Performance Stabilization  
**Repository:** `https://github.com/builtbyahnaf/Project-Nirqoba`  
**Authoritative project owner:** Muhammad Tahmid Ahnaf (`@builtbyahnaf`)  
**Implementation authority:** The project owner  
**Status:** Proposed — Awaiting Approval

---

## 1. Purpose

This track addresses the remaining performance bottlenecks in Nirqoba's current runtime before the planned Hybrid Memory Model Migration.

The latest Stress Test 2 results demonstrate that Nirqoba has recovered from its previous execution failures. However, allocation and object construction remain substantially slower than the C, C++, Rust, and Java reference implementations.

The objective is to optimize the existing implementation, establish reliable performance baselines, and eliminate avoidable runtime overhead before beginning the memory model migration.

This is a **pre-migration optimization track**.

It is not permission to redesign the memory architecture, introduce a different ownership model, or modify the migration plan.

Also, keep in mind that you are strictly prohibited from running any benchmarks even if explicitly mentioned here until the owner allows you to.

## 2. Authoritative constraints

The following requirements are mandatory.

### 2.1 Preserve the existing architecture

The current architecture must remain intact throughout this track.

In particular:

- Preserve the existing ownership and lifetime semantics.
- Preserve the current GC behavior and correctness guarantees.
- Do not replace deterministic ownership with tracing GC.
- Do not replace selective GC with universal GC.
- Do not introduce a different memory model.
- Do not prematurely implement features belonging to the Hybrid Memory Model Migration.
- Do not remove safety checks merely to improve benchmark numbers.

The intended hybrid memory architecture remains the project's long-term direction. This track must not compromise it.

### 2.2 No unauthorized architectural changes

The coding agent must not:

- Rewrite the GC subsystem without evidence that a specific change is necessary.
- Introduce speculative allocator algorithms.
- Replace working data structures merely because another implementation appears theoretically faster.
- Modify compiler semantics to accommodate runtime optimizations.
- Change benchmark workloads to make results appear better.
- Remove diagnostic or correctness checks without proving they are unnecessary in the affected configuration.

Every meaningful optimization must have a measurable justification.

### 2.3 Preserve reproducibility

All benchmark comparisons must use:

- The same machine and hardware configuration.
- The same compiler and optimization settings.
- The same benchmark inputs.
- The same runtime configuration.
- The same correctness assertions.
- Multiple independent executions.

Use medians for primary comparisons. Record individual measurements and variability.

Never compare results from materially different configurations as if they were equivalent.

---

# 3. Current performance baseline

The following measurements are the baseline supplied by the project owner.

All measurements are in milliseconds.

| Workload | Nirqoba | C | C++ | Rust | Java |
|---|---:|---:|---:|---:|---:|
| 01 Allocation | 296.0 | 29.1 | 28.2 | 32.9 | 2.6 |
| 01 Traversal | 18.0 | 5.8 | 5.9 | 6.1 | 2.0 |
| 01 Collection | 44.0 | 17.4 | 17.2 | 19.2 | 7.2 |
| 02 Build | 729.0 | 26.0 | 24.8 | 23.1 | 17.6 |
| 02 Traversal | 15.0 | 13.3 | 13.2 | 7.4 | 5.8 |
| 02 Collection | 87.0 | 34.9 | 33.5 | 36.9 | 70.9 |
| 03 Build | 227.0 | 7.0 | 6.6 | 6.5 | 6.1 |
| 03 Collection | 42.0 | 6.7 | 7.3 | 6.9 | 49.9 |

## 3.1 Initial observations

1. Test 01 allocation remains significantly slower than every reference implementation.
2. Test 02 construction is a major bottleneck.
3. Test 03 construction is another major bottleneck.
4. Test 02 traversal is already close to C and C++.
5. Test 02 collection is competitive with Java.
6. Test 03 collection is faster than Java but considerably slower than C, C++, and Rust.

These observations are starting hypotheses, not proof of individual subsystem bottlenecks.

The implementation must be profiled before optimization decisions are finalized.

---

# 4. Phase structure

The track consists of three independent optimization domains.

| Phase | Domain | Primary objective |
|---|---|---|
| AO-01 | Allocator Optimization | Reduce allocation-path overhead |
| BO-01 | Builder Optimization | Reduce object graph construction overhead |
| ColO-01 | Collection Optimization | Reduce reclamation and collection overhead |

The intended execution order is:

**AO-01 → BO-01 → ColO-01 → Performance Freeze → Hybrid Memory Model Migration**

Each phase must have its own implementation report, tests, benchmark results, and acceptance decision.

Do not begin the next phase until the current phase has been reviewed and accepted.

---

# 5. AO-01 — Allocator Optimization

**Domain:** AO — Allocator Optimization  
**Priority:** Critical  
**Primary workloads:** Test 01 Allocation, Test 02 Build, Test 03 Build

## 5.1 Objective

Investigate and optimize the current allocation path.

The objective is to reduce the cost of creating managed objects without changing the semantics of allocation, ownership, lifetime management, or garbage collection.

The agent must establish exactly where allocation time is being spent. After the investigation, make a report for Allocator Investigative Report in reports/.

## 5.2 Investigation requirements

Inspect the relevant allocator and runtime implementation, including:

- Allocation entry points.
- Allocation metadata creation.
- Object header initialization.
- Heap and page allocation.
- Size-class handling, if present.
- Free-list management.
- Allocation bookkeeping.
- Root registration and shadow-stack interaction.
- Synchronization and atomic operations.
- Thread-local allocation mechanisms, if present.
- GC-related work performed during allocation.

Identify operations that occur for every allocation and determine whether they are necessary.

### Specific questions to investigate

1. Does every allocation perform expensive global synchronization?
2. Are metadata structures unnecessarily allocated or initialized?
3. Is root registration performing redundant work?
4. Are allocator lookups or bookkeeping operations repeated unnecessarily?
5. Can existing thread-local facilities reduce synchronization?
6. Can allocation metadata be reused safely?
7. Are memory pages and object placement sufficiently cache-friendly?
8. Is allocation triggering unnecessary GC bookkeeping?
9. Are debug-only operations accidentally active in release builds?

These are investigation questions, not predetermined implementation requirements.

## 5.3 Permitted optimization directions

Only when profiling supports them, investigate:

- Fast allocation paths.
- Thread-local allocation buffers.
- Free-list and metadata reuse.
- Reduced redundant initialization.
- Batched bookkeeping.
- Improved size-class selection.
- Reduced synchronization.
- Better memory locality.
- Avoidance of unnecessary metadata operations.

Do not introduce all these mechanisms automatically.

Select the smallest set of changes that produces measurable improvements without compromising correctness.

## 5.4 Correctness requirements

All optimizations must preserve:

- Correct allocation alignment.
- Correct object initialization.
- Allocation failure handling.
- Thread safety.
- Root visibility.
- GC discoverability.
- Correct deallocation behavior.
- Existing ownership guarantees.
- Existing object lifetime semantics.

No allocated object may become invisible to the collector when it should remain reachable.

## 5.5 Benchmark validation

At minimum, validate:

- Test 01 allocation.
- Test 02 build.
- Test 03 build.

Also execute the complete Stress Test 2 suite to detect regressions.

Record:

- Allocation count.
- Total allocated bytes.
- Allocation throughput.
- Allocation-path time.
- Metadata/bookkeeping time, where measurable.
- Synchronization overhead, where measurable.
- Reallocation or reuse statistics, if applicable.

## 5.6 Acceptance criteria

AO-01 is complete only when:

1. The dominant allocation overhead has been identified.
2. At least one evidence-backed optimization has been implemented, or the investigation demonstrates why further optimization is not justified.
3. Allocation correctness tests pass.
4. Existing GC and ownership behavior remains correct.
5. Test 01 allocation improves without introducing significant regressions elsewhere.
6. Test 02 and Test 03 build performance are measured independently.
7. All Stress Test 2 workloads complete successfully.
8. Results are reproducible across repeated runs.

A lower benchmark time alone is not sufficient evidence of correctness.

**Deliverable:** `reports/performance/ao-01-allocator-optimization.md`

---

# 6. BO-01 — Builder Optimization

**Domain:** BO — Builder Optimization  
**Priority:** Critical  
**Primary workloads:** Test 02 Build, Test 03 Build

## 6.1 Objective

Investigate and optimize the object graph construction process.

This phase begins after AO-01 is accepted.

Its purpose is to identify construction-specific overhead that remains after allocator improvements. After the investigation, make a report for Builder Investigative Report in reports/.

The agent must distinguish between:

- Time spent allocating memory.
- Time spent initializing objects.
- Time spent linking objects.
- Time spent maintaining graph relationships.
- Time spent performing ownership or GC bookkeeping.

Do not assume that every construction bottleneck is an allocator problem.

## 6.2 Investigation requirements

Analyze the construction patterns of Test 02 and Test 03 separately.

### Test 02 — Binary tree construction

Investigate:

- Node creation.
- Parent-child linking.
- Object initialization.
- Pointer/reference assignment.
- Repeated metadata operations.
- Construction ordering.
- Cache locality.
- Unnecessary intermediate operations.

### Test 03 — Cyclic graph construction

Investigate:

- Creation of cyclic object pairs.
- Establishment of bidirectional references.
- Write barriers.
- Reference tracking.
- Root and lifetime bookkeeping.
- Repeated relationship registration.
- Unnecessary synchronization.

Pay particular attention to the cost of creating cyclic references.

## 6.3 Permitted optimization directions

Where supported by evidence, investigate:

- Reduced redundant initialization.
- More efficient object linking.
- Better construction ordering.
- Reduced repeated bookkeeping.
- Cache-friendly construction patterns.
- Batched relationship updates, where semantically safe.
- Optimized write barriers.
- Reuse of temporary construction data.

Any batching or deferred bookkeeping must preserve the collector's visibility and correctness requirements.

## 6.4 Explicit restrictions

Do not:

- Change the benchmark's graph structure.
- Reduce the number of nodes.
- Remove cyclic references.
- Skip required initialization.
- Eliminate necessary write barriers.
- Change ownership semantics.
- Optimize traversal by weakening object construction guarantees.

Test 02 and Test 03 must continue to represent their original workloads.

## 6.5 Benchmark validation

At minimum, validate:

- Test 02 build.
- Test 03 build.
- Test 02 traversal.
- Test 03 collection.

Run the complete Stress Test 2 suite.

Record construction time separately from allocation time wherever possible.

## 6.6 Acceptance criteria

BO-01 is complete only when:

1. Construction-specific overhead has been identified.
2. Test 02 and Test 03 have independent performance analyses.
3. Evidence-backed optimizations have been implemented where justified.
4. Graph topology and benchmark correctness remain unchanged.
5. All required object relationships are valid.
6. No traversal or collection regressions are introduced.
7. The full Stress Test 2 suite passes.
8. Repeated measurements demonstrate reproducible results.

**Deliverable:** `reports/performance/bo-01-builder-optimization.md`

---

# 7. ColO-01 — Collection Optimization

**Domain:** ColO — Collection Optimization  
**Priority:** High  
**Primary workloads:** Test 01 Collection, Test 02 Collection, Test 03 Collection

## 7.1 Objective

Investigate and optimize the existing garbage collection and reclamation paths.

This phase must focus on collection-specific costs rather than revisiting the entire GC architecture.

The collector's current semantics must remain unchanged. After the investigation, make a report for Collection Investigative Report in reports/.

## 7.2 Investigation requirements

Analyze each collection workload independently.

### Test 01 — Linked-chain reclamation

Investigate:

- Object reachability analysis.
- Root processing.
- Reclamation traversal.
- Metadata lookup.
- Object destruction.
- Free-list updates.

### Test 02 — Large binary-tree collection

Investigate:

- Marking throughput.
- Worklist management.
- Object visitation.
- Mark-state updates.
- Sweep throughput.
- Page and metadata lookup.
- Memory reclamation.

### Test 03 — Cyclic reclamation

Investigate:

- Cycle detection.
- Reachability analysis.
- Root processing.
- Cycle reclamation.
- Reference and metadata updates.
- Worklist or auxiliary structure overhead.

Cyclic reclamation must remain correct. Do not introduce shortcuts that only work for acyclic graphs.

## 7.3 Permitted optimization directions

Where profiling supports them, investigate:

- Reduced redundant metadata lookups.
- Efficient marking and sweeping.
- Improved worklist management.
- Better memory locality.
- Reduced redundant root processing.
- Efficient reclamation batching.
- Optimized page-directory or object-index operations.
- Reduced unnecessary synchronization.
- Better handling of cyclic structures.

Do not introduce concurrent or parallel collection merely because it might improve throughput. Such a change requires a separate correctness and synchronization analysis.

## 7.4 Correctness requirements

Preserve:

- Reachability correctness.
- Root visibility.
- Correct cycle reclamation.
- No premature reclamation.
- No double-free.
- No memory leaks caused by bookkeeping errors.
- Correct object destruction.
- Thread-safety guarantees.
- Existing collection-cycle synchronization.

Any optimization affecting marking, sweeping, or reclamation must include tests for its relevant edge cases.

## 7.5 Benchmark validation

At minimum, validate:

- Test 01 collection.
- Test 02 collection.
- Test 03 collection.

Also validate allocation and traversal to detect indirect regressions.

## 7.6 Acceptance criteria

ColO-01 is complete only when:

1. Collection overhead has been profiled.
2. Each workload has an independent analysis.
3. Any optimization is backed by measurements.
4. Reachability and reclamation correctness tests pass.
5. Cyclic reclamation remains correct.
6. No allocation or traversal regression is introduced without explicit justification.
7. The full Stress Test 2 suite completes successfully.
8. Results are reproducible.

**Deliverable:** `reports/performance/colo-01-collection-optimization.md`

---

# 8. Performance Freeze — Pre-Migration Acceptance Gate

**Domain:** PF — Performance Freeze  
**Priority:** Mandatory  
**Execution:** After AO-01, BO-01, and ColO-01

This is a validation milestone, not another optimization phase.

Its purpose is to establish a stable and documented baseline before the Hybrid Memory Model Migration begins.

## 8.1 Required validation

Run all Stress Test 2 workloads using the final accepted implementation.

For every workload, record:

- Nirqoba execution time.
- C execution time.
- C++ execution time.
- Rust execution time.
- Java execution time.
- Relative performance.
- Repeated-run median.
- Measurement variability.
- Correctness assertions.
- Checksum verification.
- Object counts.
- Reclamation verification.

Use equivalent benchmark configurations.

Do not hide outliers or selectively report favorable runs.

## 8.2 Regression requirements

Verify that:

- No workload hangs.
- No workload times out.
- No checksum changes unexpectedly.
- No objects remain unreclaimed when they should be reclaimed.
- No reachable objects are reclaimed prematurely.
- No concurrency regressions are introduced.
- No debug instrumentation unintentionally penalizes release builds.

## 8.3 Final performance report

Create:

`reports/performance/pre-migration-performance-freeze.md`

The report must include:

1. Original baseline.
2. Final measurements.
3. Percentage improvement for each workload.
4. Comparison against C, C++, Rust, and Java.
5. Identified remaining bottlenecks.
6. Known limitations.
7. Reproducibility instructions.
8. Test environment and build configuration.
9. Explicit correctness results.
10. Outstanding issues that should be addressed during or after migration.

## 8.4 Acceptance criteria

The Performance Freeze milestone is accepted only after:

- All three optimization phases have been reviewed.
- The full benchmark suite passes.
- Correctness assertions pass.
- The final performance report is complete.
- No unresolved critical regression remains.
- The project owner explicitly approves the results.

There is no arbitrary requirement that Nirqoba must beat C++ or Rust in every workload before migration. The objective is to establish a stable, measurable, and well-understood baseline—not to chase benchmark numbers through unsafe changes.

---

# 9. Mandatory phase reporting format

Every phase report must contain:

1. **Executive summary**
2. **Initial bottleneck hypothesis**
3. **Relevant source files and functions**
4. **Profiling methodology**
5. **Measured bottleneck breakdown**
6. **Root cause analysis**
7. **Implemented changes**
8. **Algorithms and design rationale**
9. **Correctness and regression tests**
10. **Before-and-after benchmark tables**
11. **Known limitations**
12. **Files modified**
13. **Remaining issues**
14. **Final recommendation**

The agent must distinguish clearly between:

- Confirmed findings.
- Strong hypotheses.
- Unverified assumptions.
- Implemented changes.
- Proposed future changes.

Never report an optimization as successful without measurements.

---

# 10. Migration Boundary — Strict Separation

**This section is especially important.**

The Hybrid Memory Model Migration is a separate, owner-controlled project milestone.

It is deliberately excluded from this optimization track.

The migration must not begin during AO-01, BO-01, ColO-01, or Performance Freeze.

No phase in this document authorizes the agent to:

- Implement deterministic ownership migration.
- Introduce or redesign borrowing semantics.
- Change lifetime inference.
- Change ownership transfer semantics.
- Redesign GC selection policies.
- Change default memory management behavior.
- Replace the current memory model.
- Merge optimization work with migration work.
- Rewrite migration documentation or silently change migration decisions.

The existing Hybrid Memory Model Migration Plan remains authoritative and unchanged.

The optimization phases must finish first.

After Performance Freeze:

1. The project owner reviews the results.
2. The project owner approves the pre-migration baseline.
3. The migration plan is revisited independently.
4. The migration begins as a separate milestone under its own implementation instructions.

**No optimization phase may silently consume, replace, or modify the migration milestone.**

---

# 11. Execution Instructions for the Coding Agent

Before implementing anything:

1. Inspect the current repository state.
2. Identify the current allocator, builder, and collector implementations.
3. Inspect the existing Stress Test 2 benchmark harness.
4. Verify the current benchmark configurations.
5. Identify relevant existing instrumentation.
6. Establish a reproducible baseline.
7. Present the investigation findings before making architectural changes.

Work sequentially.

Do not combine all three domains into one large refactoring operation.

Keep changes focused and independently reviewable.

After each phase:

- Run the relevant tests.
- Run the full Stress Test 2 suite.
- Produce the required report.
- List every modified file.
- Explain the trade-offs.
- Report any failed or inconclusive experiment.
- Wait for project-owner acceptance before proceeding.

If a proposed optimization requires changing memory semantics, stop and report it. Do not implement it under this track.

If the expected improvement cannot be demonstrated, do not retain complexity merely to claim that an optimization was performed.

---

# 12. Final Definition of Success

This track succeeds when Nirqoba has:

- A substantially better allocation path.
- More efficient object graph construction.
- A well-profiled and optimized collection path.
- Reproducible benchmark results.
- No compromised memory safety or ownership guarantees.
- No regression in existing functionality.
- A stable pre-migration performance baseline.

The purpose is to make the existing implementation a reliable foundation for the next architectural milestone.

**The next milestone after this track is the separately approved Hybrid Memory Model Migration.**

No migration work is included in this document.

---

**Project authority:** Muhammad Tahmid Ahnaf (`@builtbyahnaf`)  
**Track:** Pre-Migration Performance Optimization  
**Phases:** AO-01 → BO-01 → ColO-01 → Performance Freeze  
**Migration status:** Not started; separate milestone; existing plan remains authoritative.