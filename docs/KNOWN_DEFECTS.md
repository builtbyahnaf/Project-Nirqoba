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

### Gate

`GcThreadStressTest`, 500 consecutive runs, `NRQ_GC_VERIFY_MARKS` unset and visit
tracking unset, on the RelWithDebInfo build.

**Current status: not met.** 2 failures in 500 runs on the tree as it stands.
`nirqoba_unit_tests` 541/541 and `tests/run_tests.py` 744/744 are green, so the
remaining defect is a flakiness risk in the concurrency stress test, not in the
compiler's functional behaviour.
