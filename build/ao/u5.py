import io
def patch(p, pairs):
    s=io.open(p,encoding='utf-8',newline='').read()
    nl = '\r\n' if '\r\n' in s else '\n'
    for old,new in pairs:
        old=old.replace('\n',nl); new=new.replace('\n',nl)
        assert s.count(old)==1, (p, old[:60], s.count(old))
        s=s.replace(old,new,1)
    io.open(p,'w',encoding='utf-8',newline='').write(s)

patch('runtime/include/nirqoba/runtime/gc.h', [(
"""size_t nrq_gc_object_header_bytes(void);
""",
"""size_t nrq_gc_object_header_bytes(void);
// AO-07 handover: the allocator facts the header and reference-layout work needs
// to reason about a new layout before changing it. These are constants of the
// current implementation, not measurements - the profile below turns them into
// the footprint of one payload size.
struct nrq_gc_allocation_facts {
  // Metadata charged per object, and the alignment every payload pointer keeps.
  size_t object_header_bytes;
  size_t payload_alignment;
  // The ordinary page, which is also the largest thread-local slab.
  size_t page_bytes;
  size_t tlab_bytes;
  // The smallest reclaimed run that is worth handing to a thread.
  size_t tlab_min_slab_bytes;
  // Runs one reservation holds without touching the lock again.
  size_t spare_run_capacity;
};
struct nrq_gc_allocation_facts nrq_gc_allocation_facts(void);
// What one payload size costs in space: the aligned span the allocator stores,
// how many of them an ordinary page holds, the space left at the end of that
// page, and how much a full slab reservation serves before a refill. A payload
// whose span exceeds a page is charged a page of its own. Returns 0 for a
// payload size that cannot be represented.
struct nrq_gc_allocation_profile {
  size_t payload_bytes;
  size_t span_bytes;
  size_t slots_per_page;
  size_t page_slack_bytes;
  size_t objects_per_refill;
  size_t page_bytes;
};
int32_t nrq_gc_allocation_profile(size_t payload_bytes,
                                  struct nrq_gc_allocation_profile* out);
""")])

patch('runtime/src/gc.cpp', [(
"""size_t nrq_gc_object_header_bytes(void) { return sizeof(ObjectHeader); }
""",
"""size_t nrq_gc_object_header_bytes(void) { return sizeof(ObjectHeader); }

nrq_gc_allocation_facts nrq_gc_allocation_facts(void) {
  nrq_gc_allocation_facts facts{};
  facts.object_header_bytes = sizeof(ObjectHeader);
  facts.payload_alignment = kObjectStartAlignment;
  facts.page_bytes = kGcPageBytes;
  facts.tlab_bytes = kGcTlabBytes;
  facts.tlab_min_slab_bytes = kGcTlabMinSlabBytes;
  facts.spare_run_capacity = MutatorState::kSpareRunCapacity;
  return facts;
}

int32_t nrq_gc_allocation_profile(size_t payload_bytes,
                                  nrq_gc_allocation_profile* out) {
  if (!out) return 0;
  if (payload_bytes > SIZE_MAX - sizeof(ObjectHeader) - kObjectStartAlignment)
    return 0;
  const size_t raw_span = sizeof(ObjectHeader) + payload_bytes;
  const size_t span =
      (raw_span + kObjectStartAlignment - 1) & ~(kObjectStartAlignment - 1);
  // A page is at least as large as the span it must hold, exactly as
  // take_span_locked sizes it.
  const size_t capacity = std::max(kGcPageBytes, span);
  const size_t slots = capacity / span;
  nrq_gc_allocation_profile profile{};
  profile.payload_bytes = payload_bytes;
  profile.span_bytes = span;
  profile.slots_per_page = slots;
  profile.page_slack_bytes = capacity - slots * span;
  profile.page_bytes = capacity;
  // A reservation never spans a page boundary, so one slab serves the objects a
  // page holds - or one, when a single object fills the page.
  profile.objects_per_refill = slots;
  *out = profile;
  return 1;
}
""")])
print('u5 api done')
