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

edit('runtime/src/gc.cpp', [
    ('''size_t layout_bytes_total = 0;
''',
     '''size_t layout_bytes_total = 0;

// The ordinary `void*` root is the one shape used by every slot that holds a
// single managed pointer. Its descriptor is immutable and lives for the process,
// so it needs no intern lookup and its address is a stable identity. It is
// deliberately not in layout_pool: nrq_gc_layout_bytes and layout_bytes_total
// describe pool-owned descriptors and this process-lifetime constant is neither
// charged to them nor counted by nrq_gc_layout_count.
constexpr uint32_t kPointerRootOffset = 0;
const nrq_object_layout kPointerRootLayout{
    static_cast<uint32_t>(sizeof(void*)), 1, 0, &kPointerRootOffset,
    nullptr, nullptr, 0};

// Defined below; the debug build re-proves the static descriptor on each use.
bool layout_is_consistent(const nrq_object_layout& layout);
'''),
    ('''  // Registration runs once per root per frame entry, so it uses the same
  // thread-local memo as allocation: a slot with the layout this thread saw last
  // resolves without the interning lock, and only a genuinely new shape pays for
  // the table. The compiler's tables are module constants, so the memo compares
  // them by pointer.
  if (repeated_count != 0)
''',
     '''  // Exactly one pointer word, one reference at offset zero, no repeated
  // elements and no trace callback: this is the shape the static descriptor
  // describes, so answer before touching the memo. Everything else keeps the
  // existing memo and interning path.
  if (repeated_count == 0 && object_size == sizeof(void*) &&
      reference_count == 1 && reference_offsets &&
      reference_offsets[0] == 0) {
    if constexpr (nirq::runtime_debug_enabled) {
      if (!layout_is_consistent(kPointerRootLayout))
        nrq_runtime_fatal("static pointer-root layout is inconsistent");
    }
    return &kPointerRootLayout;
  }
  // Registration runs once per root per frame entry, so it uses the same
  // thread-local memo as allocation: a slot with the layout this thread saw last
  // resolves without the interning lock, and only a genuinely new shape pays for
  // the table. The compiler's tables are module constants, so the memo compares
  // them by pointer.
  if (repeated_count != 0)
'''),
    ('''size_t nrq_gc_layout_bytes(void) {
  std::lock_guard<std::mutex> lock(layout_mutex);
  return layout_bytes_total;
}
''',
     '''// Pool-owned descriptor bytes only. The static pointer-root descriptor is not
// pool-owned and is not included: it is one process-lifetime constant no matter
// how many root registrations use it.
size_t nrq_gc_layout_bytes(void) {
  std::lock_guard<std::mutex> lock(layout_mutex);
  return layout_bytes_total;
}
'''),
])

tests = '''TEST(GcTest, PointerRootsBypassTheMemoAcrossMoreShapesThanItHolds) {
  // Six distinct record roots thrash the four-entry memo, yet the pointer roots
  // interleaved with them must not add a single memo lookup. The static
  // descriptor answers that shape before the scan.
  nrq_gc_disable();
  nrq_gc_collect();
  const size_t sizes[] = {16, 24, 32, 40, 48, 56};
  std::array<void*, 6> typed_slots{};
  std::array<void*, 6> pointer_slots{};
  const uint64_t lookups_before =
      nrq_gc_layout_memo_hits() + nrq_gc_layout_memo_misses();
  for (size_t index = 0; index < typed_slots.size(); ++index) {
    const size_t offset = 0;
    nrq_gc_root_register_typed(&typed_slots[index], sizes[index], &offset, 1);
    nrq_gc_root_register(&pointer_slots[index]);
  }
  ASSERT_EQ(nrq_gc_layout_memo_hits() + nrq_gc_layout_memo_misses() -
                lookups_before, uint64_t{6});

  // The pointer roots still work: one keeps a managed object alive.
  const uint64_t baseline = nrq_gc_get_live_objects();
  auto* node = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(node, nullptr);
  pointer_slots[0] = node;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);
  pointer_slots[0] = nullptr;

  for (size_t index = 0; index < typed_slots.size(); ++index) {
    nrq_gc_root_unregister(reinterpret_cast<void**>(&pointer_slots[index]));
    nrq_gc_root_unregister(reinterpret_cast<void**>(&typed_slots[index]));
  }
  nrq_gc_collect();
}

TEST(GcTest, EightByteTwoReferenceRootDoesNotUseThePointerRootShortcut) {
  // Same size as a pointer root, but two references: it must take the memo and
  // interning path rather than inherit the one-reference static descriptor.
  nrq_gc_disable();
  nrq_gc_collect();
  void* slot = nullptr;
  const size_t offsets[] = {0, 0};
  const uint64_t lookups_before =
      nrq_gc_layout_memo_hits() + nrq_gc_layout_memo_misses();
  nrq_gc_root_register_typed(&slot, sizeof(void*), offsets, 2);
  ASSERT_EQ(nrq_gc_layout_memo_hits() + nrq_gc_layout_memo_misses() -
                lookups_before, uint64_t{1});
  nrq_gc_root_unregister(reinterpret_cast<void**>(&slot));
}

TEST(GcTest, PointerRootDescriptorIsNotPoolOwned) {
  // Registering the static shape must not grow the descriptor pool or its byte
  // count, and a repeated registration must agree by descriptor identity.
  nrq_gc_disable();
  nrq_gc_collect();
  const nrq_gc_allocation_facts before = nrq_gc_get_allocation_facts();
  std::array<void*, 8> slots{};
  for (void*& slot : slots) nrq_gc_root_register(&slot);
  nrq_gc_root_register(&slots[0]);
  const nrq_gc_allocation_facts after = nrq_gc_get_allocation_facts();
  ASSERT_EQ(after.layout_descriptors, before.layout_descriptors);
  ASSERT_EQ(after.layout_bytes, before.layout_bytes);
  nrq_gc_root_unregister(reinterpret_cast<void**>(&slots[0]));
  for (void*& slot : slots)
    nrq_gc_root_unregister(reinterpret_cast<void**>(&slot));
}

TEST(GcTest, InstancesOfOneRecordShareOneDescriptor) {'''

edit('tests/unit/gc_test.cpp', [
    ('TEST(GcTest, InstancesOfOneRecordShareOneDescriptor) {', tests),
])

edit('docs/VERSION_LOG.md', [
    ('## Version 0.403-beta (working build)', '## Version 0.403-beta'),
    ('## Version 0.401-beta (working build)', '## Version 0.401-beta'),
    ('*Current working build, opened after 0.357-beta.*',
     '*Opened after 0.357-beta.*'),
    ('''  `reports/performance/0.407-layout-memo.md` for method and caveats.

## Version 0.403-beta''',
     '''  `reports/performance/0.407-layout-memo.md` for method and caveats.
- **The one-word pointer root has its own descriptor.** A root of
  `sizeof(void*)` with one reference at offset zero and no trace callback
  resolves to an immutable process-lifetime descriptor before the memo. Other
  root shapes keep the existing memo and interning path, and descriptor identity
  in `add_slot_state` and `is_pointer_root` is unchanged. The descriptor is not
  pool-owned, so it is not counted by `nrq_gc_layout_count` or
  `nrq_gc_layout_bytes`.

## Version 0.403-beta'''),
])

print('pointer-root patch complete')
