import io
p='runtime/src/gc.cpp'
s=io.open(p,encoding='utf-8',newline='').read()
nl = '\r\n' if '\r\n' in s else '\n'
def j(lines): return nl.join(lines)
blocks = []
blocks.append(j([
"// Reservation space returned to its page at a safepoint, which is what turns an",
"// abandoned slab tail from stranded bytes into reusable free space.",
"uint64_t tlab_tail_reclaimed_bytes_total = 0;",
""]))
blocks.append(j([
"  uint64_t tlab_tail_reclaimed_bytes = 0;",
]))
blocks.append(j([
"// Returns the unused end of this thread's reservation to its page. The space was",
"// charged to the page when the reservation was taken and nothing was ever",
"// published in it, so at a safepoint it is ordinary free space again: leaving it",
"// charged kept most of a slab unusable until the whole page was recycled, which",
"// is the one cost a larger reservation would otherwise not pay for.",
"//",
"// Callers hold gc_mutex and this mutator is parked or finished. The cursor is",
"// cleared so the tail is never released twice.",
"void release_tlab_tail_locked(MutatorState& mutator) {",
"  if (mutator.tlab_page && mutator.tlab_cursor &&",
"      mutator.tlab_end > mutator.tlab_cursor) {",
"    const size_t offset =",
"        static_cast<size_t>(mutator.tlab_cursor - mutator.tlab_page->storage);",
"    const size_t span = static_cast<size_t>(mutator.tlab_end - mutator.tlab_cursor);",
"    mutator.tlab_tail_reclaimed_bytes =",
"        saturated_add(mutator.tlab_tail_reclaimed_bytes, span);",
"    release_span_locked(*mutator.tlab_page, offset, span);",
"  }",
"  mutator.tlab_page = nullptr;",
"  mutator.tlab_cursor = nullptr;",
"  mutator.tlab_end = nullptr;",
"}",
"",
]))
blocks.append(j([
"  // The unused end of each live reservation is the same argument one level",
"  // closer: it holds no published object, so at this safepoint it is free space",
"  // and the next reservation in that page can use it.",
"  for (MutatorState* mutator : mutators)",
"    if (mutator) release_tlab_tail_locked(*mutator);",
]))
blocks.append(j([
"    release_tlab_tail_locked(thread_mutator);",
]))
blocks.append(j([
"    tlab_tail_reclaimed_bytes_total = saturated_add(",
"        tlab_tail_reclaimed_bytes_total,",
"        thread_mutator.tlab_tail_reclaimed_bytes);",
]))
blocks.append(j([
"uint64_t nrq_gc_tlab_tail_reclaimed_bytes(void) {",
"  HeapLockGuard lock(gc_mutex);",
"  uint64_t total = tlab_tail_reclaimed_bytes_total;",
"  for (const MutatorState* mutator : mutators)",
"    if (mutator) total = saturated_add(total, mutator->tlab_tail_reclaimed_bytes);",
"  return total;",
"}",
"",
]))
for b in blocks:
    assert s.count(b)==1, b[:60]
    s = s.replace(b,'',1)
io.open(p,'w',encoding='utf-8',newline='').write(s)

p='runtime/include/nirqoba/runtime/gc.h'
s=io.open(p,encoding='utf-8',newline='').read()
nl = '\r\n' if '\r\n' in s else '\n'
b = nl.join([
"// Reservation space actually returned to its page at a safepoint. With the",
"// stranded total above, this is what a reservation size decision is judged on:",
"// waste that comes back is a delay, waste that does not is a leak.",
"uint64_t nrq_gc_tlab_tail_reclaimed_bytes(void);",
])
assert s.count(b)==1
s = s.replace(b,'',1)
io.open(p,'w',encoding='utf-8',newline='').write(s)
print('u3 stripped')
