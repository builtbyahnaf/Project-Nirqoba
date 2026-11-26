# Known Defects

Defects that are understood well enough to describe, measured well enough to
bound, and not yet fixed. Each entry records the symptom as the tooling reports
it, what was tried and rejected, what remains unknown, and what the current
mitigation is. An entry leaves this file only when a fix is verified by the gate
the entry itself states.

---

## KD-001: Headerless mark-loss race (cycle - 1 newborns)

**Status:** open, unmitigated. A conservative retention workaround met the stress
gate but stalled `nirqoba_unit_tests`; it was reverted (see Mitigation).
**First observed:** Phase 14w, before `0.695-beta`
**Affects:** full collections only. Minor collections have never shown it.
**Rate:** between 1 in 125 and 1 in 500 runs of `GcThreadStressTest` depending on
the sample; the true rate is a few tenths of a percent. Two independent 500-run
campaigns put it at 4/500 before any mitigation and 2/500 after the publication
trace change in `5f3d249`.

### Symptom

`GcThreadStressTest.MixedAllocationUnderConcurrentCollection` fails on
`failure.stamp_mismatch`, having walked its cell chain and found a cell whose
stamp is no longer the one it wrote. The collector's own record for the cell it
freed is the evidence:

```
NRQ_FREED cell=... cycle=32 born=0 marked=0 whole_page=0 kind=0 layout=16
          live=41 gen=0 full=1 mark_word=50000000 bit=26 pagemarks=2
          seen=0 pushed=0 pending=0 after=0 clears=39 site=2
          nokids=0 below=0 bornep=31 bornnow=0 brefs=0 bnull=0
```

Read field by field:

- `gen=0 full=1` - a young object reclaimed by a full collection, not by a minor.
- `born=0 marked=0` - it was neither born in the freeing cycle nor marked.
- `seen=0 pushed=0` - the marker was never offered it, so no resolution could
  have rejected it and no mark could have been lost afterwards. It was simply
  never reached.
- `after=0 pending=0` - nothing was enqueued during the sweep and the worklist
  was empty when the sweep started, so this is not a mark that arrived too late.
- `nokids=0 below=0` - the address was inside a managed page and above its
  header; this is not a malformed-pointer report.
- `brefs=0 bnull=0` - the transition's born pass read no reference field at all
  in that cycle, so no newborn was walked at the marking-to-sweep boundary.
- `bornep=31` against `cycle=32` - **the page's birth stamp is one epoch behind
  the cycle that swept it.** The victim was a newborn of the previous cycle.

That last field is the entry's whole thesis: the lost object is always a newborn
of cycle *N-1* that cycle *N* then failed to reach. Every recorded failure, before
and after the publication-trace fix, shows `bornep == cycle - 1`.

### What the record establishes, and what it does not

Established: the reachability analysis at cycle *N*'s snapshot did not contain the
victim, and the object's birth stamp says it had been published and retained a
full cycle earlier. So this is not a publication visibility problem, not a
too-late mark, and not a born-pass gap in the cycle that frees the object.

Not established: **whether the mutator dropped the object from its roots between
cycles, or the collector's root enumeration missed a registered slot.** Those two
have different owners (test/host code versus collector) and different repairs, and
no instrument built so far separates them. The `NRQ_HOP` chain walk cannot: it
reports the chain as it stands at failure time, after a later cycle's prepare has
cleared the per-cycle provenance bits, so it attributes lanes from a different
instant. Any future attribution has to sample "was this object reachable from a
registered root at the snapshot" *during* the snapshot, not afterwards.

### Attempted and rejected

Each of these was implemented, measured, and reverted because the measurement did
not support it. The numbers are failure counts over the stated run counts.

| Attempt | Result |
| --- | --- |
| Deferred TLAB publication to cycle end | 3/520, no change |
| Marks held until cycle end | 1/150, no change |
| Root-store barrier region rework | 2/500, no change |
| Born-object marking at allocation ("allocation is black") | 200/200, no gain |
| Born-pass drain of the leftover worklist | 2/260, no change |
| All-phase publication tracing (tracing in `Preparing` too) | 37/300, regression |
| Structural traversal audits, preemption-window checks | no reproducible failure |

Two further attempts were retracted rather than kept:

- **Major-promotion asymmetry.** `sweep_object`'s major branch does not call
  `remember_children_locked()` where the minor branch does. Measurement showed a
  child written before publication is marked and promoted with its parent, so the
  asymmetry cannot produce this signature. Not applied.
- **"Premature reclamation at marking".** Reported from a diagnostic that read the
  phase tag before the object state; the two came from different instants. The
  sweep had reclaimed an object that was legitimately unreachable. Retracted.

Kept, because they are contract-correct even though neither moved the rate:
`publish_one_range_locked` and the single-object publication path now trace
published objects during `Marking` as well as `Sweeping` (`5f3d249`), and the
trace-time field provenance lanes exist behind `NRQ_GC_VISIT_TRACK` (`cc168f5`).

### Mitigation: attempted, measured, rejected

A conservative retention rule was implemented at the marking-to-sweep transition:
for every page whose birth stamp was one or two cycles behind the active cycle,
each live object was marked (`retain_previous_cycle_newborns_locked`), so that the
cohort of recent newborns survived the cycle that would otherwise reclaim part of
it. Two generations rather than one were covered because two post-publication-fix
failures showed `bornep == cycle - 2` on pages that had received no births since.

What the measurement said:

- **The stress gate passed.** 500 consecutive `GcThreadStressTest` runs, zero
  failures, against 2 failures in 500 for the same tree without it.
- **The suite did not.** With the rule in place `nirqoba_unit_tests` stalls at
  `GcTest.RootStoreSynchronizesConcurrentMutationAndCollection` (the 66th test):
  it reached 65 passes in 115 s and then made no further progress in the next
  150 s. That test passes in under a second both with and without the rule when run
  alone, so the stall depends on state accumulated by the preceding tests, not on
  the rule misfiring in that one test.
- **Two implementation variants were tried before abandoning it.** Draining the
  worklist the retention created made it worse (draining after mutators resume can
  absorb barrier work without bound); shading children instead of marking objects
  removed that, and the stall remained; removing the shading as well left the stall.

A change that meets the flakiness gate by making the collector stop making progress
in an existing test is not a mitigation, so the rule was reverted and the tree
returned to `5f3d249` behaviour. KD-001 stays open.

### Temporary workaround, verbatim

The reverted code is kept here so it can be reapplied without re-deriving it. It
is safe for the stress test and unsafe for the suite (see above), so it belongs
behind a build or runtime switch if it is ever used again, never unconditional.

```cpp
// Called at the marking-to-sweep transition, immediately after
// mark_born_references_locked(), before the first sweep slice.
void retain_previous_cycle_newborns_locked() {
  if (active_collection_is_minor) return;   // full cycles only: the loss is
                                            // recorded only with full=1, and a
                                            // minor's page-level survivor test
                                            // reads marked_young_objects.
  const uint64_t epoch = active_cycle_epoch;
  if (epoch < 2) return;
  for (auto& entry : gc_pages) {
    GcPage* const page = entry.get();
    if (!page || page->live_objects == 0) continue;
    if (page->born_epoch == 0 || page->born_epoch + 2 < epoch) continue;
    const uint64_t* const start_bits = start_bits_for_scan_locked(*page);
    if (!start_bits) continue;
    for (size_t word = 0; word < page->object_start_words; ++word) {
      uint64_t bits = start_bits[word];
      while (bits != 0) {
        const unsigned index = static_cast<unsigned>(std::countr_zero(bits));
        bits &= bits - 1;
        const ObjectRef object{
            page->storage + (word * 64 + index) * kObjectStartAlignment, page};
        if (object_marked(object)) continue;
        set_object_marked(object, true);
      }
    }
  }
}
```

Three details are load-bearing and each was got wrong once:

1. **Do not push marks onto the worklist.** `trace_children(object,
   mark_reference_value, nullptr)` enqueues, and `pending_at_sweep_start` then
   records a promise the sweep never keeps. Draining afterwards is worse: it runs
   after `resume_mutators()`, so a mutator's barrier work refills the worklist and
   the drain loop absorbs it without bound. If children must be reached, use a
   shade-only callback that calls `set_object_marked` and never `mark_value_locked`.
2. **Do not shade children at all** unless the cost is measured. Every shaded
   reference is a `find_object_locked` under the heap lock; that variant was slower
   and stalled the suite just the same.
3. **Full cycles only.** Marking young objects during a minor invalidates the
   `marked_young_objects == 0` half of the whole-page survivor test.

Measured: 500 consecutive `GcThreadStressTest` runs with this in place, 0 failures,
against 2 in 500 without. `nirqoba_unit_tests` reached 65 passes and then stopped
making progress at `GcTest.RootStoreSynchronizesConcurrentMutationAndCollection`.

### When this is reopened

The workaround treats the symptom: it keeps a cohort alive one extra cycle, which
is enough for the mutator to publish the object, but it never answers why the
snapshot did not contain it. A fix round should not start from the collector.

1. **Instrument the snapshot, not the aftermath.** The decisive missing datum is
   "was this object reachable from a registered root at the instant the snapshot
   was taken". Sample it *during* `prepare_cycle_locked` (root slot to object,
   object to page bit) and stamp the sample with the cycle. Anything read after
   the cycle is a different instant - that mistake produced the retracted
   "premature reclamation at marking" finding in 14w.3.
2. **Separate the two candidate causes with one bit.** If the victim's snapshot
   bit is clear, the mutator did not have the object in a registered slot at that
   instant: look at the host code's root discipline (the stress test's own chain
   window between `allocate` and `nrq_gc_root_copy` is exactly such a window) and
   at whether `nrq_gc_root_store`'s Idle fast path can lag a snapshot. If the bit
   is set, a registered slot held it and `enqueue_roots_locked` missed it: look at
   root enumeration, slot typing, and frame registration.
3. **Reproduce deterministically before changing the collector.** The current
   reproducer is probabilistic at 1 in 250. A test that forces the sequence -
   birth in cycle N, no publication until cycle N's sweep, root store between
   snapshot and marking - is the only thing that can gate a fix. Do not accept a
   test that only observes address reuse, and do not accept a diagnostic whose
   phase label and object-state sample can come from different phases.
4. **Re-measure before trusting any candidate.** Every fix in the table above was
   reverted on measurement; two were retracted after the measurement was shown to
   be invalid. A candidate needs `GcThreadStressTest` 500 runs at 0 failures and
   the full suite (541/541 and 744/744) green *at the same time*, plus a
   production-path timing check against the pre-change binary.
5. **Remove this workaround in the same commit as the fix**, not afterwards. A
   fix verified under retention has not been verified.

### Gate

`GcThreadStressTest`, 500 consecutive runs, `NRQ_GC_VERIFY_MARKS` unset and visit
tracking unset, on the RelWithDebInfo build.

**Current status: not met.** 2 failures in 500 runs on the tree as it stands.
`nirqoba_unit_tests` 541/541 and `tests/run_tests.py` 744/744 are green, so the
remaining defect is a flakiness risk in the concurrency stress test, not in the
compiler's functional behaviour.
