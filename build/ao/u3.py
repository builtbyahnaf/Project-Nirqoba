import io
p='runtime/src/gc.cpp'
s=io.open(p,encoding='utf-8',newline='').read()
nl = '\r\n' if '\r\n' in s else '\n'
def j(lines): return nl.join(lines)

# per-mutator + global reclaimed counters
old = "uint64_t tlab_tail_max_bytes_total = 0;"
assert s.count(old)==1
s = s.replace(old, old + nl + j([
"// Reservation space returned to its page at a safepoint, which is what turns an",
"// abandoned slab tail from stranded bytes into reusable free space.",
"uint64_t tlab_tail_reclaimed_bytes_total = 0;",
]), 1)

old = j([
"  uint64_t tlab_tail_bytes = 0;",
"  uint64_t tlab_tail_max_bytes = 0;",
"};",
])
assert s.count(old)==1
s = s.replace(old, j([
"  uint64_t tlab_tail_bytes = 0;",
"  uint64_t tlab_tail_max_bytes = 0;",
"  uint64_t tlab_tail_reclaimed_bytes = 0;",
"};",
]), 1)

# release helper, placed next to install_tlab
anchor = j([
"// Installs a new thread-local cursor, accounting whatever the thread is giving",
])
assert s.count(anchor)==1
helper = j([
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
])
s = s.replace(anchor, helper + anchor, 1)

# cycle boundary: publish, return tails, return spare runs
old = j([
"  // Every reserved-but-unused run goes back to its page here, before the",
"  // generation stamp moves and before the reclaimer decides which pages are",
"  // empty. A page can only be recycled once all of its space is either published",
"  // or recorded as free, and a run sitting on a mutator's list is neither.",
"  for (MutatorState* mutator : mutators)",
"    if (mutator) flush_spare_runs_locked(*mutator);",
])
assert s.count(old)==1
s = s.replace(old, j([
"  // Every reserved-but-unused run goes back to its page here, before the",
"  // generation stamp moves and before the reclaimer decides which pages are",
"  // empty. A page can only be recycled once all of its space is either published",
"  // or recorded as free, and a run sitting on a mutator's list is neither.",
"  for (MutatorState* mutator : mutators)",
"    if (mutator) flush_spare_runs_locked(*mutator);",
"  // The unused end of each live reservation is the same argument one level",
"  // closer: it holds no published object, so at this safepoint it is free space",
"  // and the next reservation in that page can use it.",
"  for (MutatorState* mutator : mutators)",
"    if (mutator) release_tlab_tail_locked(*mutator);",
]), 1)

# thread leave
old = j([
"    flush_spare_runs_locked(thread_mutator);",
"    tlab_tail_bytes_total =",
])
assert s.count(old)==1
s = s.replace(old, j([
"    flush_spare_runs_locked(thread_mutator);",
"    release_tlab_tail_locked(thread_mutator);",
"    tlab_tail_bytes_total =",
]), 1)

old = j([
"    if (thread_mutator.tlab_tail_max_bytes > tlab_tail_max_bytes_total)",
"      tlab_tail_max_bytes_total = thread_mutator.tlab_tail_max_bytes;",
])
assert s.count(old)==1
s = s.replace(old, j([
"    if (thread_mutator.tlab_tail_max_bytes > tlab_tail_max_bytes_total)",
"      tlab_tail_max_bytes_total = thread_mutator.tlab_tail_max_bytes;",
"    tlab_tail_reclaimed_bytes_total = saturated_add(",
"        tlab_tail_reclaimed_bytes_total,",
"        thread_mutator.tlab_tail_reclaimed_bytes);",
]), 1)

# getter
anchor = j([
"size_t nrq_gc_free_run_count(void) {",
])
assert s.count(anchor)==1
getter = j([
"uint64_t nrq_gc_tlab_tail_reclaimed_bytes(void) {",
"  HeapLockGuard lock(gc_mutex);",
"  uint64_t total = tlab_tail_reclaimed_bytes_total;",
"  for (const MutatorState* mutator : mutators)",
"    if (mutator) total = saturated_add(total, mutator->tlab_tail_reclaimed_bytes);",
"  return total;",
"}",
"",
])
s = s.replace(anchor, getter + anchor, 1)
io.open(p,'w',encoding='utf-8',newline='').write(s)
print('u3 gc.cpp done')
