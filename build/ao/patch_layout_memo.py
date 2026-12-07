import io

def edit(path, pairs):
    raw = io.open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n')
    for old, new in pairs:
        if s.count(old) != 1:
            raise SystemExit('%s: %d matches for %r' % (path, s.count(old), old[:160]))
        s = s.replace(old, new, 1)
    io.open(path, 'w', encoding='utf-8', newline='').write(
        s.replace('\n', '\r\n') if crlf else s)
    print('patched', path)

edit('runtime/include/nirqoba/runtime/gc.h', [
    ('size_t nrq_gc_layout_count(void);',
     '''size_t nrq_gc_layout_count(void);
// Per-thread hit and miss counts for the typed-allocation layout memo. They are
// diagnostics for tests and benchmarks; the memo itself stores no extra state.
uint64_t nrq_gc_layout_memo_hits(void);
uint64_t nrq_gc_layout_memo_misses(void);'''),
])

edit('runtime/src/gc.cpp', [
    ('''struct LayoutMemo {
  const nrq_object_layout* layout = nullptr;
};
thread_local LayoutMemo layout_memo;

bool layout_memo_matches(const LayoutMemo& memo, size_t bytes,
                         size_t element_size, nrq_gc_trace_fn trace,
                         const size_t* offsets, size_t count) {
  const nrq_object_layout* layout = memo.layout;
  if (!layout) return false;''',
     '''struct LayoutMemo {
  // Four entries cover the interleaved shapes a typed workload uses without
  // letting a rarely seen layout evict the hot one after a single pass.
  static constexpr size_t kCapacity = 4;
  const nrq_object_layout* layouts[kCapacity] = {};
  size_t next = 0;
};
thread_local LayoutMemo layout_memo;
thread_local uint64_t layout_memo_hits = 0;
thread_local uint64_t layout_memo_misses = 0;

bool layout_memo_matches(const nrq_object_layout* layout, size_t bytes,
                         size_t element_size, nrq_gc_trace_fn trace,
                         const size_t* offsets, size_t count) {
  if (!layout) return false;'''),
    ('''  const size_t payload_bytes = element_size;
  const size_t element_bytes = element_size == bytes ? 0 : element_size;
  if (layout_memo_matches(layout_memo, bytes, element_size, trace, offsets,
                          count))
    return layout_memo.layout;
  const nrq_object_layout* layout = nrq_gc_layout_intern(
      payload_bytes, element_bytes, trace, offsets, count);
  if (layout) layout_memo.layout = layout;
  return layout;''',
     '''  const size_t payload_bytes = element_size;
  const size_t element_bytes = element_size == bytes ? 0 : element_size;
  for (size_t index = 0; index < LayoutMemo::kCapacity; ++index) {
    const nrq_object_layout* cached = layout_memo.layouts[index];
    if (cached && layout_memo_matches(cached, bytes, element_size, trace,
                                      offsets, count)) {
      ++layout_memo_hits;
      return cached;
    }
  }
  ++layout_memo_misses;
  const nrq_object_layout* layout = nrq_gc_layout_intern(
      payload_bytes, element_bytes, trace, offsets, count);
  if (layout) {
    layout_memo.layouts[layout_memo.next] = layout;
    layout_memo.next = (layout_memo.next + 1) % LayoutMemo::kCapacity;
  }
  return layout;'''),
    ('''size_t nrq_gc_layout_count(void) {''',
     '''uint64_t nrq_gc_layout_memo_hits(void) { return layout_memo_hits; }

uint64_t nrq_gc_layout_memo_misses(void) { return layout_memo_misses; }

size_t nrq_gc_layout_count(void) {'''),
])

edit('tests/unit/gc_test.cpp', [
    ('''  ASSERT_EQ(nrq_gc_layout_count(), shared);
}

TEST(GcTest, InstancesOfOneRecordShareOneDescriptor) {''',
     '''  ASSERT_EQ(nrq_gc_layout_count(), shared);
}

TEST(GcTest, LayoutMemoHitsMultipleLayoutsAndEvictsRoundRobin) {
  // Typed workloads interleave several shapes. Four entries must all be
  // searched, each hit must avoid interning, and the fifth distinct shape must
  // evict the oldest slot in round-robin order rather than the newest.
  nrq_gc_disable();
  struct Four { void* a; void* b; void* c; void* d; };
  const size_t t1[] = {offsetof(Four, a)};
  const size_t t2[] = {offsetof(Four, a), offsetof(Four, b)};
  const size_t t3[] = {offsetof(Four, a), offsetof(Four, b), offsetof(Four, c)};
  const size_t t4[] = {offsetof(Four, a), offsetof(Four, b), offsetof(Four, c),
                       offsetof(Four, d)};
  const size_t t5[] = {offsetof(Four, b)};

  const uint64_t hits_before = nrq_gc_layout_memo_hits();
  const uint64_t misses_before = nrq_gc_layout_memo_misses();
  void* objects[5] = {
      nrq_gc_allocate_array_typed(1, sizeof(Four), t1, 1),
      nrq_gc_allocate_array_typed(1, sizeof(Four), t2, 2),
      nrq_gc_allocate_array_typed(1, sizeof(Four), t3, 3),
      nrq_gc_allocate_array_typed(1, sizeof(Four), t4, 4),
      nrq_gc_allocate_array_typed(1, sizeof(Four), t5, 1),
  };
  for (void* object : objects) ASSERT_NE(object, nullptr);
  ASSERT_EQ(nrq_gc_layout_memo_misses() - misses_before, uint64_t{5});

  const nrq_object_layout* layouts[5];
  for (size_t index = 0; index < 5; ++index)
    layouts[index] = nrq_gc_object_layout(objects[index]);
  for (size_t i = 0; i < 5; ++i) {
    ASSERT_NE(layouts[i], nullptr);
    for (size_t j = i + 1; j < 5; ++j) ASSERT_TRUE(layouts[i] != layouts[j]);
  }

  // All four cached shapes hit, including the ones behind the first entry.
  const uint64_t hits_after_fill = nrq_gc_layout_memo_hits();
  void* again[4] = {
      nrq_gc_allocate_array_typed(1, sizeof(Four), t1, 1),
      nrq_gc_allocate_array_typed(1, sizeof(Four), t2, 2),
      nrq_gc_allocate_array_typed(1, sizeof(Four), t3, 3),
      nrq_gc_allocate_array_typed(1, sizeof(Four), t4, 4),
  };
  for (void* object : again) ASSERT_NE(object, nullptr);
  ASSERT_EQ(nrq_gc_layout_memo_hits() - hits_after_fill, uint64_t{4});
  for (size_t index = 0; index < 4; ++index)
    ASSERT_TRUE(nrq_gc_object_layout(again[index]) == layouts[index]);

  // t1 was inserted first, so t5 evicted it. Reusing t1 must miss and intern the
  // same descriptor again, then hit on the following call.
  const uint64_t misses_before_evicted = nrq_gc_layout_memo_misses();
  const uint64_t hits_before_evicted = nrq_gc_layout_memo_hits();
  void* evicted = nrq_gc_allocate_array_typed(1, sizeof(Four), t1, 1);
  ASSERT_NE(evicted, nullptr);
  ASSERT_EQ(nrq_gc_layout_memo_misses() - misses_before_evicted, uint64_t{1});
  ASSERT_TRUE(nrq_gc_object_layout(evicted) == layouts[0]);
  void* rehit = nrq_gc_allocate_array_typed(1, sizeof(Four), t1, 1);
  ASSERT_NE(rehit, nullptr);
  ASSERT_EQ(nrq_gc_layout_memo_hits() - hits_before_evicted, uint64_t{1});
  ASSERT_TRUE(nrq_gc_object_layout(rehit) == layouts[0]);

  // The evicted shape was reinserted in t2's slot, so t2 now misses and must
  // still produce a descriptor with its own offsets, not the reused slot's.
  const uint64_t misses_before_b = nrq_gc_layout_memo_misses();
  void* b_again = nrq_gc_allocate_array_typed(1, sizeof(Four), t2, 2);
  ASSERT_NE(b_again, nullptr);
  ASSERT_EQ(nrq_gc_layout_memo_misses() - misses_before_b, uint64_t{1});
  const nrq_object_layout* b_layout = nrq_gc_object_layout(b_again);
  ASSERT_TRUE(b_layout == layouts[1]);
  ASSERT_EQ(b_layout->reference_count, uint32_t{2});
  ASSERT_EQ(b_layout->reference_offsets[0], uint32_t{0});
  ASSERT_EQ(b_layout->reference_offsets[1], uint32_t{8});
}

TEST(GcTest, InstancesOfOneRecordShareOneDescriptor) {'''),
])

print('layout memo patch complete')
