# Nirqoba — Post-Migration Object Header & 8-Byte Header Investigation

**Status:** ⏳ Deferred — revisit after deterministic ownership migration  
**Priority:** High  
**Category:** Runtime Architecture / Object Representation / Memory Management  
**Owner:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

---

## 1. Purpose

Revisit Nirqoba's object representation after completing the deterministic ownership-first memory architecture.

The current 48-byte `ObjectHeader` was optimized around a GC-centric runtime. However, deterministic ownership is intended to become Nirqoba's default memory-management strategy, with GC retained as a selective mechanism.

Consequently, the current header must not automatically become the permanent representation for every Nirqoba allocation.

**Primary objective: achieve the smallest practical per-object overhead without sacrificing execution speed, memory safety, cache locality, allocation throughput, or runtime simplicity.**

### Long-term research target

Investigate whether Nirqoba can achieve an **8-byte object header** for GC-managed objects, taking inspiration from compact object representations such as HotSpot's Compact Object Headers.

This is an optimization target, not a predetermined implementation requirement.

Also investigate whether deterministically owned objects can eliminate the per-object header entirely.

---

## 2. Revisit the existing architecture

- [ ] Reopen the Object Representation & Header Optimization roadmap.
- [ ] Review the final OHR implementation and the H48 field audit.
- [ ] Review the H32, H40, H36 and H24 candidate investigations.
- [ ] Identify which current header fields exist exclusively because of the current GC implementation.
- [ ] Re-evaluate every field against the completed ownership-first architecture.
- [ ] Identify information that can be derived from compiler-generated metadata, allocator metadata, page metadata or shared descriptors.
- [ ] Identify information that genuinely needs to remain per-instance.
- [ ] Check whether previous design decisions unnecessarily couple object representation to the current collector.

**Important:** Do not assume that the current 48-byte header is the correct foundation for the next architecture.

### Current fields to reconsider

| Field | Current purpose | Future investigation |
|---|---|---|
| `page` | GC page association | Page-directory or allocator metadata lookup |
| `mark_next` | GC marking overflow worklist | Compact marking state or alternative worklist architecture |
| `next` / `tlab_next` | GC bookkeeping and allocation publication | Page-local or allocator-side bookkeeping |
| `birth_epoch` | GC sweep snapshot | Alternative snapshot/epoch tracking |
| `element_count` | Array element count | Allocation metadata, array descriptor or compact encoding |
| `state` | Runtime object state | Separate immutable and mutable state |
| `layout` | Shared structural layout | Compact descriptor identification or direct reference |

Do not remove a field simply because it is theoretically derivable. Measure the cost of recovering it.

---

## 3. Establish policy-specific object representations

- [ ] Separate object representation from memory-management policy.
- [ ] Avoid forcing GC bookkeeping into deterministically owned objects.
- [ ] Investigate whether owned allocations can have zero per-object runtime header overhead.
- [ ] Design a compact representation for shared-ownership allocations only where shared-lifetime bookkeeping is necessary.
- [ ] Preserve a dedicated GC-managed representation.
- [ ] Ensure borrowed references do not introduce unnecessary allocation metadata.
- [ ] Make the compiler select appropriate allocation and destruction paths using statically known ownership information wherever possible.

### Target architecture

| Management policy | Desired representation |
|---|---|
| Deterministic ownership | Zero or minimal per-object overhead |
| Borrowed references | No additional allocation header by default |
| Shared ownership | Minimal required shared-lifetime metadata |
| GC-managed | Independently optimized collector-compatible representation |

The compiler should know the allocation policy whenever possible. Avoid introducing a universal runtime branch on every object access merely to determine its management strategy.

---

## 4. Investigate an 8-byte GC object header

**Research whether an 8-byte header is achievable without introducing expensive indirection or excessive metadata elsewhere.**

Do not directly copy Java's implementation. Study the principles behind compact headers and adapt them to Nirqoba's architecture.

### 4.1 Compact metadata representation

- [ ] Investigate whether a single 64-bit word can encode the minimum required per-instance information.
- [ ] Investigate compact type/layout identifiers instead of storing a full pointer in every object.
- [ ] Investigate using unused bits for small runtime flags where alignment and pointer representation make this safe.
- [ ] Evaluate compact state encoding and atomic-update requirements.
- [ ] Determine which metadata can be reconstructed from allocator/page information.
- [ ] Determine which information must remain directly accessible.
- [ ] Avoid packing frequently updated fields together if doing so introduces expensive atomic read-modify-write operations.
- [ ] Establish clear limits for layout identifier capacity and identifier reuse.

Potential conceptual representation:

```cpp
struct CompactObjectHeader {
    char flag1; /*if flag1 is 'A' then something, 'B' then something*/
    char type;
    char policy;
    uint8_t size; //size of something
};
```

size_type	1-byte enum (A, B, C)
alignment	1-byte integer
...or something like that
Compiler should simply know what is what (hardcoded), so that runtime can deliver maximum possible performance.
This is illustrative hypothesis, not a finalized ABI.

Possible logical contents include:

- Compact layout/type identifier.
- Essential per-instance state.
- Small management-policy or allocation flags, if necessary.
- GC-related state only where the chosen collector requires it.

Do not assume all these fields can fit simultaneously. Determine the actual information requirements first.

### 4.2 Shared descriptor architecture

- [ ] Preserve shared immutable structural metadata.
- [ ] Investigate whether compiler-generated layout descriptors can be placed in read-only data sections.
- [ ] Investigate compact descriptor IDs and their resolution mechanisms.
- [ ] Compare direct descriptor pointers against compact IDs.
- [ ] Measure descriptor lookup latency and cache behavior.
- [ ] Avoid global hash-table lookups on ordinary object-access or tracing paths.
- [ ] Establish descriptor lifetime and stability guarantees.
- [ ] Ensure dynamically registered layouts cannot create uncontrolled metadata growth.

The number of structural descriptors should scale with the number of unique compatible physical layouts, not the number of object instances.

**Important:** A compact descriptor ID is not automatically faster than a pointer. An extra table lookup can cost more than the memory it saves.

### 4.3 Move appropriate metadata out of individual objects

Investigate the following alternatives:

- Page-level metadata.
- Allocation-region metadata.
- Side bitmaps.
- Collector-specific marking structures.
- Allocator-maintained allocation-size information.
- Compiler-generated static layout tables.
- Per-region or per-page object indexes.

For each alternative:

- [ ] Measure memory overhead.
- [ ] Measure lookup latency.
- [ ] Measure cache locality.
- [ ] Measure synchronization requirements.
- [ ] Evaluate concurrency implications.
- [ ] Evaluate fragmentation and scalability.

Never move metadata into a side structure solely to make `sizeof(ObjectHeader)` smaller.

The objective is lower total cost, not a smaller number on a `static_assert`.

---

## 5. Investigate collector restructuring

The current collector's intrusive links and per-object metadata are major constraints on reducing header size.

- [ ] Investigate whether marking worklist storage can be redesigned without allocating during collection.
- [ ] Investigate pre-reserved collector scratch storage and its failure-handling requirements.
- [ ] Investigate page-local marking worklists.
- [ ] Investigate bitmap-based marking where appropriate.
- [ ] Investigate whether unindexed-object bookkeeping can become page-level rather than object-level.
- [ ] Investigate whether large-object pages can be identified efficiently without a permanent page pointer in every object.
- [ ] Investigate whether sweep bookkeeping can use page/region structures instead of intrusive per-object links.
- [ ] Preserve safe TLAB publication and allocation semantics.
- [ ] Preserve collector correctness under concurrent mutators and collection.

### Non-negotiable requirements

- No dynamically growing worklist that can unexpectedly fail during critical collection phases.
- No unbounded recursion during graph traversal.
- No unsafe pointer reconstruction.
- No hidden loss of large-object support.
- No unnecessary synchronization in allocation or tracing hot paths.
- No correctness regressions in concurrent collection.

Do not redesign the entire collector solely to obtain an 8-byte header. A collector redesign must independently justify its complexity and performance.

---

## 6. Payload alignment and effective allocation footprint

An 8-byte header does not guarantee an 8-byte allocation overhead.

- [ ] Support payload alignment requirements independently of header size.
- [ ] Investigate 8-byte and 16-byte `max_align_t` targets.
- [ ] Investigate over-aligned types and SIMD-oriented allocations.
- [ ] Measure padding between header and payload.
- [ ] Investigate whether the allocation base can be aligned independently of the metadata word.
- [ ] Evaluate whether allocator size classes erase the savings.
- [ ] Verify array and large-object allocation behavior.

Compare the actual allocation footprint:

`header + alignment padding + payload + allocator overhead + external metadata`

Do not report only `sizeof(ObjectHeader)`.

---

## 7. Array and dynamic object representation

- [ ] Revisit how array lengths are represented.
- [ ] Determine whether logical element count can be derived from allocation metadata in every relevant case.
- [ ] Avoid assuming allocated capacity always equals logical length.
- [ ] Investigate compact array-specific metadata.
- [ ] Investigate whether homogeneous arrays can use shared element-layout descriptors.
- [ ] Preserve efficient indexed access and bounds checking.
- [ ] Investigate whether variable-sized objects require a different representation from fixed-size objects.

Do not introduce an extra pointer chase into every array access just to remove a few bytes from its header.

---

## 8. Performance evaluation

Compare the following conceptual designs:

- [ ] Existing H48 GC header.
- [ ] H32, if a materially better collector architecture makes it viable.
- [ ] An experimental 16-byte GC header, if justified.
- [ ] An experimental 8-byte GC header.
- [ ] Headerless deterministic ownership allocations.
- [ ] Compact shared-ownership representation.

Use a small, targeted benchmark suite rather than an unnecessarily large investigation.

### Required measurements

| Metric | Why it matters |
|---|---|
| Allocation throughput | Hot-path performance |
| Deallocation throughput | Ownership cleanup cost |
| Object traversal | Pointer and descriptor locality |
| Field access | Access-path overhead |
| Array indexing | Metadata lookup overhead |
| GC marking | Collector efficiency |
| GC sweeping | Reclamation efficiency |
| Collection peak memory | Temporary metadata costs |
| Cache misses | Detect indirect-access penalties |
| Effective allocation footprint | Actual memory savings |
| Small-object density | Heap utilization |

Include small objects, medium objects, large objects, arrays and mixed object graphs.

Compare release and debug runtime behavior separately.

**Performance objective:** Optimize total execution performance and memory consumption together. Never accept a slower runtime merely because its headers are smaller.

---

## 9. Architectural compatibility requirements

- [ ] Keep compiler-generated layout information compatible with all management policies.
- [ ] Avoid requiring GC-specific metadata in ownership-first objects.
- [ ] Preserve native AOT compilation.
- [ ] Preserve production/debug runtime semantic consistency.
- [ ] Avoid making ordinary owned-object operations depend on collector initialization.
- [ ] Ensure deterministic destruction remains predictable.
- [ ] Preserve C/C++ interoperability requirements when relevant.
- [ ] Document object-layout and allocation ABI stability requirements.

The architecture must not force future ownership-first memory management to inherit constraints from the current GC-centric implementation.

---

## 10. Decision gate

Do not adopt an 8-byte header merely because it is theoretically possible.

The final decision must answer:

1. What information is genuinely required per object?
2. What information can be shared or derived?
3. What is the total memory cost after external metadata and alignment?
4. What is the latency cost of retrieving metadata?
5. Does the design improve actual workload performance?
6. Does it remain correct under concurrent allocation and collection?
7. Does it simplify or unnecessarily complicate the runtime?
8. Is the result better than a larger header or no header at all?

### Acceptance criteria

- [ ] No regression in memory safety or collector correctness.
- [ ] No hidden allocation-failure path during collection.
- [ ] No unbounded metadata growth.
- [ ] No unacceptable cache-locality regression.
- [ ] Demonstrated improvement in at least one meaningful workload without unacceptable regressions elsewhere.
- [ ] Measured against the existing H48 baseline.
- [ ] Independently validated on relevant alignment targets.
- [ ] Final architecture documented with explicit trade-offs.

---

## 11. Deliverables

- [ ] Updated object-representation architecture document.
- [ ] Ownership-first object representation proposal.
- [ ] GC-specific metadata architecture proposal.
- [ ] 8-byte header feasibility evaluation.
- [ ] Benchmark comparison and effective-footprint measurements.
- [ ] Final implementation decision with rejected alternatives documented.

Suggested locations:

```text
docs/architecture/
    OBJECT_REPRESENTATION.md
    MEMORY_POLICY_LAYOUTS.md

reports/performance/
    post-migration-header-investigation.md
    compact-header-evaluation.md
```

Adapt paths to the repository's existing documentation structure.

---

## 12. Explicitly deferred decisions

Until this investigation is reopened:

- H48 remains the current GC-header baseline.
- H32 is not an implementation target under the current collector design.
- H24 remains rejected.
- H40 remains a possible target-specific optimization, not a universal design.
- No collector redesign is authorized solely to reduce header size.
- No universal 8-byte-header requirement is established.

**Revisit this TODO after deterministic ownership migration is complete and its allocation/deallocation paths are stable.**

---

## Final architectural principle

Nirqoba should not optimize around a particular header size.

It should optimize around the minimum information necessary to manage an object efficiently.

**An owned object should not pay for garbage collection. A GC-managed object should not pay for unnecessary ownership machinery. Shared metadata should not be duplicated per instance. And metadata should never be relocated at the expense of the very performance it was supposed to improve.**