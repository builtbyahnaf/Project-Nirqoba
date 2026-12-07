import io
p='runtime/src/gc.cpp'
s=io.open(p,encoding='utf-8',newline='').read()
nl = '\r\n' if '\r\n' in s else '\n'
block = nl.join([
"// Records the unused remainder of the reservation this thread is leaving behind.",
"// The space stays charged to its page until the page is recycled, so this is the",
"// only measurement of what an abandoned slab costs.",
"void account_tlab_tail(MutatorState& mutator) {",
"  if (!mutator.tlab_cursor || mutator.tlab_end <= mutator.tlab_cursor) return;",
"  const size_t tail = static_cast<size_t>(mutator.tlab_end - mutator.tlab_cursor);",
"  mutator.tlab_tail_bytes = saturated_add(mutator.tlab_tail_bytes, tail);",
"  if (tail > mutator.tlab_tail_max_bytes) mutator.tlab_tail_max_bytes = tail;",
"}",
"",
"// Installs a new thread-local cursor, accounting whatever the thread is giving",
"// up. Every path that starts a reservation goes through here, so a tail is",
"// never replaced without being counted.",
"void install_tlab(MutatorState& mutator, GcPage* page, size_t offset, size_t span) {",
"  account_tlab_tail(mutator);",
"  mutator.tlab_page = page;",
"  mutator.tlab_cursor = page->storage + offset;",
"  mutator.tlab_end = mutator.tlab_cursor + span;",
"  mutator.tlab_generation = gc_page_generation;",
"  thread_allocation_page = page;",
"  thread_allocation_generation = gc_page_generation;",
"}",
"",
])
assert s.count(block)==1, 'helper block'
s = s.replace(block, '', 1)
anchor = nl.join([
"// Returns every run this thread reserved and did not hand out. The caller holds",
])
assert s.count(anchor)==1, 'flush anchor'
s = s.replace(anchor, block + anchor, 1)
io.open(p,'w',encoding='utf-8',newline='').write(s)
print('moved')
