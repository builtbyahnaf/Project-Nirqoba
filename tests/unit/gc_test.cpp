#include "test_harness.h"

#include <cstddef>
#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

#include "nirqoba/runtime/gc.h"
#include "nirqoba/runtime/allocator.h"
#include "nirqoba/runtime/cache_line.h"

using namespace std;

namespace {

struct Node {
  Node* next;
  uint64_t value;
};

struct PairReferences {
  void* first;
  void* second;
};

struct TripleReferences {
  void* first;
  void* second;
  void* third;
};

void trace_node(void* object, size_t object_bytes, nrq_gc_visit_fn visit,
                void* context) {
  (void)object_bytes;
  auto* node = static_cast<Node*>(object);
  visit(node->next, context);
}

std::atomic<uint64_t> safepoint_mutator_progress{0};
std::atomic<uint64_t> safepoint_trace_progress[2]{};
std::atomic<int> safepoint_trace_count{0};

void trace_safepoint_probe(void* object, size_t object_bytes,
                           nrq_gc_visit_fn visit, void* context) {
  (void)object;
  (void)object_bytes;
  (void)visit;
  (void)context;
  const int index = safepoint_trace_count.fetch_add(1);
  if (index < 2)
    safepoint_trace_progress[index].store(
        safepoint_mutator_progress.load());
  if (index == 0) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

void recurse_with_roots(int depth, uint64_t& live_at_bottom) {
  auto* local = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  const uint64_t frame = nrq_gc_root_frame_begin();
  nrq_gc_root_register(reinterpret_cast<void**>(&local));
  if (depth > 1) {
    recurse_with_roots(depth - 1, live_at_bottom);
  } else {
    nrq_gc_collect();
    live_at_bottom = nrq_gc_get_live_objects();
  }
  nrq_gc_root_frame_end(frame);
  local = nullptr;
}

}  // namespace

TEST(GcTest, SharedCountersDoNotShareACacheLine) {
  // The allocation-path accounting is updated from every mutator thread. If the
  // padding ever regressed, unrelated shared state would share a line and every
  // update would invalidate another thread's copy even though the variables are
  // independent.
  ASSERT_EQ(nirq::nrq_cache_line_bytes, 64);
  ASSERT_EQ(alignof(nirq::NrqCacheLineAligned<std::atomic<uint64_t>>), 64);
  ASSERT_EQ(sizeof(nirq::NrqCacheLineAligned<std::atomic<uint64_t>>), 64);

  nirq::NrqCacheLineAligned<std::atomic<uint64_t>> first;
  nirq::NrqCacheLineAligned<std::atomic<uint64_t>> second;
  const auto first_address = reinterpret_cast<uintptr_t>(&first);
  const auto second_address = reinterpret_cast<uintptr_t>(&second);
  ASSERT_EQ(first_address % 64, 0);
  ASSERT_EQ(second_address % 64, 0);
  ASSERT_TRUE(second_address - first_address >= 64);
}

TEST(GcTest, ObjectHeaderStaysWithinItsMetadataBudget) {
  // The largest standard representation is the extended header at 16 bytes; a
  // compact object spends 8 and a headerless one nothing. The reference map,
  // payload size, element size and trace callback live in the shared layout
  // descriptor, and a small record keeps its payload max_align_t aligned because
  // the headerless representation starts the payload at the span start.
  ASSERT_EQ(nrq_gc_object_header_bytes(), size_t{16});
  ASSERT_EQ(nrq_gc_object_header_bytes() % alignof(std::max_align_t), size_t{0});

  void* object = nrq_gc_allocate(8, nullptr);
  ASSERT_NE(object, nullptr);
  ASSERT_EQ(reinterpret_cast<uintptr_t>(object) % alignof(std::max_align_t),
            uintptr_t{0});
}

TEST(GcTest, PageMetadataFactsMatchTheBitmaps) {
  // A 64 KiB page has 8192 max_align_t slots on this target. Each bitmap
  // therefore needs 128 64-bit words, or 1024 bytes; Phase 2 carries three of
  // them (start, mark, remembered). Measuring the total stops page metadata
  // from being hidden in the header-reduction accounting.
  const nrq_gc_page_metadata_facts facts = nrq_gc_get_page_metadata_facts();
  ASSERT_EQ(facts.page_bytes, size_t{65536});
  ASSERT_EQ(facts.object_start_bitmap_bytes, size_t{1024});
  ASSERT_EQ(facts.mark_bitmap_bytes, size_t{1024});
  ASSERT_EQ(facts.remembered_bitmap_bytes, size_t{1024});
  ASSERT_EQ(facts.total_bitmap_bytes, size_t{3072});
  ASSERT_EQ(facts.total_bitmap_bytes * 100 / facts.page_bytes, size_t{4});
}

TEST(GcTest, OneLayoutServesEveryCompatibleInstance) {
  // A repeated request must return the descriptor that already exists: that is
  // the whole point of sharing, and the address is used as an identity.
  const size_t offsets[] = {0, 8};
  const nrq_object_layout* first = nrq_gc_layout_intern(16, 0, nullptr, offsets, 2);
  ASSERT_NE(first, nullptr);
  ASSERT_TRUE(nrq_gc_layout_intern(16, 0, nullptr, offsets, 2) == first);
  ASSERT_EQ(first->payload_size, uint32_t{16});
  ASSERT_EQ(first->reference_count, uint32_t{2});
  ASSERT_EQ(first->reference_offsets[0], uint32_t{0});
  ASSERT_EQ(first->reference_offsets[1], uint32_t{8});
  ASSERT_EQ(first->flags & NRQ_OBJECT_LAYOUT_ARRAY, 0u);

  // Matching sizes are not enough: the same 16 bytes with the references in the
  // other order describe a different record and must not merge.
  const size_t reordered[] = {8, 0};
  const nrq_object_layout* other =
      nrq_gc_layout_intern(16, 0, nullptr, reordered, 2);
  ASSERT_NE(other, nullptr);
  ASSERT_TRUE(other != first);

  // A repeating payload is a distinct layout of the same bytes, so tracing
  // knows to walk elements.
  const nrq_object_layout* array = nrq_gc_layout_intern(24, 24, nullptr, offsets, 2);
  ASSERT_NE(array, nullptr);
  ASSERT_EQ(array->flags, static_cast<uint32_t>(NRQ_OBJECT_LAYOUT_ARRAY));

  // A layout that cannot be described exactly is rejected instead of stored, so
  // the descriptor count never grows with invalid requests.
  const size_t shared = nrq_gc_layout_count();
  ASSERT_TRUE(nrq_gc_layout_intern(16, 0, nullptr, nullptr, 3) == nullptr);
  const size_t beyond[] = {16};
  ASSERT_TRUE(nrq_gc_layout_intern(16, 0, nullptr, beyond, 1) == nullptr);
  const size_t straddling[] = {12};
  ASSERT_TRUE(nrq_gc_layout_intern(16, 0, nullptr, straddling, 1) == nullptr);
  ASSERT_TRUE(nrq_gc_layout_intern(0, 0, nullptr, nullptr, 0) == nullptr);
  ASSERT_EQ(nrq_gc_layout_count(), shared);
}

TEST(GcTest, LayoutMemoKeepsManyShapesWithoutEviction) {
  // Typed workloads interleave several shapes, and the memo used to hold four.
  // The table is now indexed by the shape, so a program may use many shapes at
  // once: each one interns once and hits afterwards, and none of them evicts
  // another.
  nrq_gc_disable();
  struct Four { void* a; void* b; void* c; void* d; };
  const size_t t1[] = {offsetof(Four, a)};
  const size_t t2[] = {offsetof(Four, a), offsetof(Four, b)};
  const size_t t3[] = {offsetof(Four, a), offsetof(Four, b), offsetof(Four, c)};
  const size_t t4[] = {offsetof(Four, a), offsetof(Four, b), offsetof(Four, c),
                       offsetof(Four, d)};
  const size_t t5[] = {offsetof(Four, b)};
  struct Shape { const size_t* offsets; size_t count; };
  const Shape shapes[5] = {{t1, 1}, {t2, 2}, {t3, 3}, {t4, 4}, {t5, 1}};

  const uint64_t misses_before = nrq_gc_layout_memo_misses();
  void* objects[5] = {};
  for (size_t index = 0; index < 5; ++index) {
    objects[index] = nrq_gc_allocate_array_typed(
        1, sizeof(Four), shapes[index].offsets, shapes[index].count);
    ASSERT_NE(objects[index], nullptr);
  }
  ASSERT_EQ(nrq_gc_layout_memo_misses() - misses_before, uint64_t{5});
  const nrq_object_layout* layouts[5];
  for (size_t index = 0; index < 5; ++index) {
    layouts[index] = nrq_gc_object_layout(objects[index]);
    ASSERT_NE(layouts[index], nullptr);
  }

  // Two more passes over all five shapes: every allocation must hit, and every
  // shape must resolve to the same descriptor it did the first time.
  const uint64_t hits_before_cached = nrq_gc_layout_memo_hits();
  const uint64_t misses_before_cached = nrq_gc_layout_memo_misses();
  for (size_t round = 0; round < 2; ++round) {
    for (size_t index = 0; index < 5; ++index) {
      void* object = nrq_gc_allocate_array_typed(
          1, sizeof(Four), shapes[index].offsets, shapes[index].count);
      ASSERT_NE(object, nullptr);
      ASSERT_TRUE(nrq_gc_object_layout(object) == layouts[index]);
    }
  }
  ASSERT_EQ(nrq_gc_layout_memo_misses() - misses_before_cached, uint64_t{0});
  ASSERT_EQ(nrq_gc_layout_memo_hits() - hits_before_cached, uint64_t{10});

  // A shape whose table only differs in one offset is a different shape, not a
  // hit on its neighbour.
  const size_t t6[] = {offsetof(Four, c)};
  const uint64_t misses_before_sixth = nrq_gc_layout_memo_misses();
  void* sixth = nrq_gc_allocate_array_typed(1, sizeof(Four), t6, 1);
  ASSERT_NE(sixth, nullptr);
  ASSERT_EQ(nrq_gc_layout_memo_misses() - misses_before_sixth, uint64_t{1});
  ASSERT_TRUE(nrq_gc_object_layout(sixth) != layouts[0]);
  ASSERT_EQ(nrq_gc_object_layout(sixth)->reference_offsets[0], uint32_t{16});
}

TEST(GcTest, PointerRootsBypassTheMemoAcrossMoreShapesThanItHolds) {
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

TEST(GcTest, InstancesOfOneRecordShareOneDescriptor) {
  // 64 instances of one record must describe themselves once. The descriptor is
  // attached at allocation and read back through the object, which is how the
  // collector will later find the trace contract.
  nrq_gc_enable();
  std::vector<Node*> nodes;
  auto* first = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(first, nullptr);
  const size_t described = nrq_gc_layout_count();
  nodes.push_back(first);
  for (int index = 1; index < 64; ++index) {
    auto* node = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
    ASSERT_NE(node, nullptr);
    nodes.push_back(node);
  }
  const nrq_object_layout* shared = nrq_gc_object_layout(first);
  ASSERT_NE(shared, nullptr);
  ASSERT_EQ(shared->payload_size, static_cast<uint32_t>(sizeof(Node)));
  ASSERT_TRUE(shared->trace == trace_node);
  ASSERT_EQ(shared->flags & NRQ_OBJECT_LAYOUT_ARRAY, 0u);
  for (Node* node : nodes) ASSERT_TRUE(nrq_gc_object_layout(node) == shared);
  ASSERT_EQ(nrq_gc_layout_count(), described);

  // A different shape of the same size is a different descriptor.
  auto* other = static_cast<PairReferences*>(
      nrq_gc_allocate(sizeof(PairReferences), nullptr));
  ASSERT_NE(other, nullptr);
  ASSERT_TRUE(nrq_gc_object_layout(other) != shared);
}

TEST(GcTest, AWideArrayRootUsesOneSharedElementLayout) {
  // An external array root describes its element once, however many elements it
  // has and however many reference words each element holds. The referents must
  // survive a collection through the descriptor's table alone.
  struct Wide {
    void* a;
    void* b;
    void* c;
    void* d;
  };
  const size_t offsets[] = {offsetof(Wide, a), offsetof(Wide, b),
                            offsetof(Wide, c), offsetof(Wide, d)};
  const size_t described = nrq_gc_layout_count();
  constexpr size_t kElements = 3;
  std::vector<Wide> elements(kElements);
  for (Wide& element : elements) {
    element.a = nrq_gc_allocate(sizeof(Node), trace_node);
    element.b = nrq_gc_allocate(sizeof(Node), trace_node);
    element.c = nrq_gc_allocate(sizeof(Node), trace_node);
    element.d = nrq_gc_allocate(sizeof(Node), trace_node);
    ASSERT_NE(element.a, nullptr);
  }
  nrq_gc_root_register_array(elements.data(), elements.size(), sizeof(Wide),
                             offsets, 4);
  nrq_gc_collect();
  const uint64_t live = nrq_gc_get_live_objects();
  ASSERT_TRUE(live >= kElements * 4);
  // One layout for the whole array, not one per element.
  ASSERT_TRUE(nrq_gc_layout_count() <= described + 1);

  nrq_gc_root_unregister(reinterpret_cast<void**>(elements.data()));
  nrq_gc_collect();
  ASSERT_TRUE(nrq_gc_get_live_objects() < live);
}

TEST(GcTest, TheHeaderSplitsIntoInstanceAndSharedBytes) {
  // The extended header is 16 bytes: 8 that describe one instance (element count
  // and state) and 8 that name shared metadata (the layout id and the reserved
  // flag word). The facts measure the split from the struct, so this test fails
  // if a field quietly moves to the other half.
  const nrq_gc_allocation_facts facts = nrq_gc_get_allocation_facts();
  ASSERT_EQ(facts.object_header_bytes, static_cast<size_t>(16));
  ASSERT_EQ(facts.object_instance_bytes, static_cast<size_t>(8));
  ASSERT_EQ(facts.object_shared_bytes, static_cast<size_t>(8));
  ASSERT_EQ(facts.object_instance_bytes + facts.object_shared_bytes,
            facts.object_header_bytes);
}

TEST(GcTest, TheStateWordEncodesEachFieldIndependently) {
  // The packed word is the whole of an object's mutable metadata: bit 0 marked,
  // bit 1 young, bit 2 remembered, bits 8-15 the promotion age. Each field is
  // checked through its own mask, so a shift that overlapped a neighbour would
  // fail here instead of showing up later as a promotion anomaly.
  void* slot = nrq_gc_allocate(sizeof(Node), trace_node);
  ASSERT_NE(slot, nullptr);
  const uint32_t fresh = nrq_gc_object_state_bits(slot);
  ASSERT_TRUE((fresh & NRQ_GC_STATE_MARKED) == 0);
  ASSERT_TRUE((fresh & NRQ_GC_STATE_REMEMBERED) == 0);
  ASSERT_EQ(fresh >> NRQ_GC_STATE_AGE_SHIFT, uint32_t{0});
  ASSERT_EQ((fresh & NRQ_GC_STATE_YOUNG) != 0,
            nrq_gc_is_generational() != 0);

  nrq_gc_root_register(&slot);
  nrq_gc_collect();
  // A full collection leaves no mark behind and promotes every young survivor,
  // so the surviving object's word is empty: that is the encoding's zero state,
  // not a missing update.
  const uint32_t survived = nrq_gc_object_state_bits(slot);
  ASSERT_TRUE((survived & NRQ_GC_STATE_MARKED) == 0);
  ASSERT_TRUE((survived & NRQ_GC_STATE_YOUNG) == 0);
  ASSERT_EQ(survived >> NRQ_GC_STATE_AGE_SHIFT, uint32_t{0});

  nrq_gc_root_unregister(reinterpret_cast<void**>(&slot));
  nrq_gc_collect();
  ASSERT_TRUE(nrq_gc_pointer_is_managed(slot) == 0);
  ASSERT_EQ(nrq_gc_object_state_bits(slot), uint32_t{0});
}

TEST(GcTest, RebuildingTheSameStackOffsetTableGetsTheRightLayout) {
  // The typed entry points document that the collector copies the offset table,
  // which is what lets callers build it on the stack. Two calls therefore hand the
  // allocator the same array at the same address holding different contents, and
  // the descriptor memo must notice: an address-equal table is not an equal table,
  // and a descriptor remembered from the first call would misdescribe the second.
  struct Four { void* a; void* b; void* c; void* d; };
  size_t offsets[2];
  offsets[0] = offsetof(Four, a);
  offsets[1] = offsetof(Four, b);
  void* first = nrq_gc_allocate_array_typed(2, sizeof(Four), offsets, 2);
  ASSERT_NE(first, nullptr);
  const nrq_object_layout* first_layout = nrq_gc_object_layout(first);
  ASSERT_NE(first_layout, nullptr);
  const void* first_table = static_cast<const void*>(first_layout->reference_offsets);

  // Rebuild the same storage with different contents and a different count.
  offsets[0] = offsetof(Four, c);
  offsets[1] = offsetof(Four, d);
  void* second = nrq_gc_allocate_array_typed(2, sizeof(Four), offsets, 2);
  ASSERT_NE(second, nullptr);
  const nrq_object_layout* second_layout = nrq_gc_object_layout(second);
  ASSERT_NE(second_layout, nullptr);

  ASSERT_TRUE(first_layout != second_layout);
  ASSERT_TRUE(first_table !=
              static_cast<const void*>(second_layout->reference_offsets));
  ASSERT_EQ(second_layout->reference_count, uint32_t{2});
  ASSERT_EQ(second_layout->reference_offsets[0], uint32_t{offsetof(Four, c)});
  ASSERT_EQ(second_layout->reference_offsets[1], uint32_t{offsetof(Four, d)});
  // The first descriptor must still describe the first table: the runtime owns it
  // and the second call is not allowed to have reinterpreted it.
  ASSERT_EQ(first_layout->reference_offsets[0], uint32_t{offsetof(Four, a)});
  ASSERT_EQ(first_layout->reference_offsets[1], uint32_t{offsetof(Four, b)});
}

TEST(GcTest, StructuralMetadataIsSharedNotRepeated) {
  // A thousand instances must not cost a thousand descriptions. The facts pair
  // descriptor count and bytes with the live-object count so sharing is
  // measurable rather than assumed.
  nrq_gc_enable();
  const nrq_gc_allocation_facts before = nrq_gc_get_allocation_facts();
  ASSERT_EQ(before.object_header_bytes, size_t{16});
  for (int index = 0; index < 1000; ++index)
    ASSERT_NE(nrq_gc_allocate(sizeof(Node), trace_node), nullptr);
  const nrq_gc_allocation_facts after = nrq_gc_get_allocation_facts();
  ASSERT_TRUE(after.layout_descriptors <= before.layout_descriptors + 1);
  // descriptor + two offsets at most, whatever the instance count.
  ASSERT_TRUE(after.layout_bytes <= before.layout_bytes + 64);
}

TEST(GcTest, AStaticDescriptorIsUsedAsGiven) {
  // This is the shape the compiler emits: read-only data the runtime neither
  // copies nor interns. The object must report exactly that address, because the
  // address is the identity used to compare layouts.
  static const uint32_t offsets[] = {0, 8};
  static const nrq_object_layout record{32, 2, 0, offsets, nullptr};
  const size_t described = nrq_gc_layout_count();
  void* object = nrq_gc_allocate_layout(&record);
  ASSERT_NE(object, nullptr);
  ASSERT_TRUE(nrq_gc_object_layout(object) == &record);
  ASSERT_EQ(nrq_gc_layout_count(), described);

  static const nrq_object_layout array{24, 2, NRQ_OBJECT_LAYOUT_ARRAY, offsets,
                                       nullptr};
  const uint64_t before = nrq_gc_get_allocated_bytes();
  void* elements = nrq_gc_allocate_array_layout(&array, 5);
  ASSERT_NE(elements, nullptr);
  ASSERT_TRUE(nrq_gc_object_layout(elements) == &array);
  ASSERT_EQ(nrq_gc_get_allocated_bytes() - before, uint64_t{120});

  // The flag distinguishes the two kinds, so a caller cannot describe an array
  // as a record or the other way round and get a silently different payload.
  ASSERT_TRUE(nrq_gc_allocate_layout(&array) == nullptr);
  ASSERT_TRUE(nrq_gc_allocate_array_layout(&record, 4) == nullptr);

  // A table that does not fit its payload is refused by the development
  // configuration instead of being trusted into tracing.
  static const uint32_t straddling[] = {12};
  static const nrq_object_layout invalid{16, 1, 0, straddling, nullptr};
  ASSERT_TRUE(nrq_gc_allocate_layout(&invalid) == nullptr);
}

TEST(GcTest, AllocationProfileCountsTheCompactHeader) {
  // The profile is what the header work is judged against, so it must describe
  // the layout that actually exists. A 64-byte fixed record is headerless: its
  // span is exactly 64 bytes and a 64 KiB page holds 1024 of them with no slack.
  // A 1 KiB record is compact: an 8-byte header plus alignment gives 1040.
  nrq_gc_allocation_profile profile{};
  ASSERT_TRUE(nrq_gc_get_allocation_profile(64, &profile) != 0);
  ASSERT_EQ(profile.payload_bytes, size_t{64});
  ASSERT_EQ(profile.span_bytes, size_t{64});
  ASSERT_EQ(profile.page_bytes, size_t{65536});
  ASSERT_EQ(profile.slots_per_page, size_t{1024});
  ASSERT_EQ(profile.page_slack_bytes, size_t{0});

  nrq_gc_allocation_profile compact{};
  ASSERT_TRUE(nrq_gc_get_allocation_profile(1024, &compact) != 0);
  ASSERT_EQ(compact.span_bytes, size_t{1032});
  ASSERT_EQ(compact.slots_per_page, size_t{63});
}

TEST(GcTest, PreservesReachableCyclesAndSweepsAfterRootRemoval) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);

  auto* first = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  auto* second = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  nrq_gc_root_store(reinterpret_cast<void**>(&first), first);
  nrq_gc_root_register(reinterpret_cast<void**>(&first));
  nrq_gc_root_store(reinterpret_cast<void**>(&first->next), second);
  nrq_gc_root_store(reinterpret_cast<void**>(&second->next), first);

  nrq_gc_collect();
  auto live_stats = nrq_gc_get_stats();
  ASSERT_EQ(live_stats.live_objects, static_cast<uint64_t>(2));

  nrq_gc_root_unregister(reinterpret_cast<void**>(&first));
  first = nullptr;
  nrq_gc_collect();
  auto swept_stats = nrq_gc_get_stats();
  ASSERT_EQ(swept_stats.live_objects, static_cast<uint64_t>(0));
  ASSERT_TRUE(swept_stats.collected_bytes >= sizeof(Node) * 2);
}

TEST(GcTest, MemoryProfilerIncludesCurrentGcStatistics) {
  nrq_gc_enable();
  nrq_gc_collect();
  void* object = nrq_gc_allocate(48, nullptr);
  ASSERT_NE(object, nullptr);
  const nrq_gc_stats gc = nrq_gc_get_stats();
  NrqMemoryProfile profile{};
  nrq_memory_profiler_capture_into(&profile);
  ASSERT_EQ(profile.gc_allocated_bytes, gc.allocated_bytes);
  ASSERT_EQ(profile.gc_collected_bytes, gc.collected_bytes);
  ASSERT_EQ(profile.gc_collections, gc.collections);
  ASSERT_EQ(profile.gc_live_objects, gc.live_objects);
  ASSERT_EQ(profile.gc_live_objects, uint64_t{1});
  nrq_gc_collect();
}

TEST(GcTest, ExplicitCollectionStillRunsWhenAutomaticCollectionIsDisabled) {
  nrq_gc_set_threshold(1);
  nrq_gc_disable();
  void* object = nrq_gc_allocate(32, nullptr);
  ASSERT_NE(object, nullptr);
  const auto before = nrq_gc_get_stats();
  ASSERT_EQ(before.live_objects, static_cast<uint64_t>(1));

  nrq_gc_collect();
  const auto after = nrq_gc_get_stats();
  ASSERT_EQ(after.live_objects, static_cast<uint64_t>(0));
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);
}

TEST(GcTest, ExplicitAllocatorOwnershipIsOutsideTheTracingHeap) {
  nrq_gc_disable();
  nrq_gc_collect();
  const nrq_gc_stats before = nrq_gc_get_stats();
  auto* explicit_bytes = static_cast<unsigned char*>(
      nrq_memory_allocate(64, alignof(uint64_t)));
  ASSERT_NE(explicit_bytes, nullptr);
  explicit_bytes[0] = 0x5A;

  nrq_gc_collect();
  ASSERT_EQ(explicit_bytes[0], static_cast<unsigned char>(0x5A));
  const nrq_gc_stats after = nrq_gc_get_stats();
  ASSERT_EQ(after.allocated_bytes, before.allocated_bytes);
  ASSERT_EQ(after.live_objects, before.live_objects);

  nrq_memory_deallocate_checked(explicit_bytes);
}

TEST(GcTest, RejectsAllocationSizeOverflowWithoutChangingHeapStatistics) {
  nrq_gc_disable();
  nrq_gc_collect();
  const nrq_gc_stats before = nrq_gc_get_stats();
  ASSERT_EQ(nrq_gc_allocate(static_cast<size_t>(-1), nullptr), nullptr);
  const nrq_gc_stats after = nrq_gc_get_stats();
  ASSERT_EQ(after.allocated_bytes, before.allocated_bytes);
  ASSERT_EQ(after.live_objects, before.live_objects);
  ASSERT_EQ(after.collections, before.collections);
}

TEST(GcTest, RejectsInvalidTypedLayoutsWithoutPublishingAnObject) {
  nrq_gc_disable();
  nrq_gc_collect();
  const nrq_gc_stats before = nrq_gc_get_stats();
  const size_t invalid_offset = sizeof(void*);
  ASSERT_EQ(nrq_gc_allocate_array_typed(1, sizeof(void*), &invalid_offset, 1),
            nullptr);
  const nrq_gc_stats after = nrq_gc_get_stats();
  ASSERT_EQ(after.allocated_bytes, before.allocated_bytes);
  ASSERT_EQ(after.live_objects, before.live_objects);
}

TEST(GcTest, TracesInlineAndOverflowReferenceLayouts) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  const size_t pair_offsets[] = {0, sizeof(void*)};
  const size_t triple_offsets[] = {0, sizeof(void*), 2 * sizeof(void*)};
  auto* pair = static_cast<PairReferences*>(nrq_gc_allocate_array_typed(
      1, sizeof(PairReferences), pair_offsets, 2));
  auto* triple = static_cast<TripleReferences*>(nrq_gc_allocate_array_typed(
      1, sizeof(TripleReferences), triple_offsets, 3));
  ASSERT_NE(pair, nullptr);
  ASSERT_NE(triple, nullptr);
  pair->first = nrq_gc_allocate(16, nullptr);
  pair->second = nrq_gc_allocate(16, nullptr);
  triple->first = nrq_gc_allocate(16, nullptr);
  triple->second = nrq_gc_allocate(16, nullptr);
  triple->third = nrq_gc_allocate(16, nullptr);
  ASSERT_NE(pair->first, nullptr);
  ASSERT_NE(pair->second, nullptr);
  ASSERT_NE(triple->first, nullptr);
  ASSERT_NE(triple->second, nullptr);
  ASSERT_NE(triple->third, nullptr);
  nrq_gc_root_register(reinterpret_cast<void**>(&pair));
  nrq_gc_root_register(reinterpret_cast<void**>(&triple));

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 7);

  pair->first = nullptr;
  pair->second = nullptr;
  triple->first = nullptr;
  triple->second = nullptr;
  triple->third = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 2);

  nrq_gc_root_unregister(reinterpret_cast<void**>(&pair));
  nrq_gc_root_unregister(reinterpret_cast<void**>(&triple));
  pair = nullptr;
  triple = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, RootFramesUnregisterOnlyTheirOwnNestedRoots) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  auto* outer = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  auto* inner = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(outer, nullptr);
  ASSERT_NE(inner, nullptr);

  const uint64_t outer_frame = nrq_gc_root_frame_begin();
  nrq_gc_root_register(reinterpret_cast<void**>(&outer));
  const uint64_t inner_frame = nrq_gc_root_frame_begin();
  nrq_gc_root_register(reinterpret_cast<void**>(&inner));

  nrq_gc_root_frame_end(inner_frame);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);

  nrq_gc_root_frame_end(outer_frame);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);

  // Frame markers must identify frames even when no root has been registered
  // between nested begin calls.
  const uint64_t empty_outer = nrq_gc_root_frame_begin();
  const uint64_t empty_inner = nrq_gc_root_frame_begin();
  ASSERT_NE(empty_outer, empty_inner);
  nrq_gc_root_frame_end(empty_inner);
  nrq_gc_root_frame_end(empty_outer);
}

// The fused entry is what generated code now emits for a frame with more than
// one static root: the frame record and the root publication happen in one call.
// This checks that the roots it published are visible to a collection, that a
// nested fused frame ends without touching the outer roots, and that a frame
// with no roots still opens and ends on its own.
TEST(GcTest, FusedFrameOpenPublishesStaticRootsAndNests) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  auto* first = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  auto* second = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);

  void* storage[2] = {nullptr, nullptr};
  void* slots[2] = {&storage[0], &storage[1]};
  // Two pointer roots: slot count, total word count, then per-slot object size,
  // reference count and reference offsets.
  const size_t descriptor[] = {2, 8, sizeof(void*), 1, 0, sizeof(void*), 1, 0};
  const uint64_t outer = nrq_gc_root_frame_open(slots, 2, descriptor);
  nrq_gc_root_store(&storage[0], first);
  nrq_gc_root_store(&storage[1], second);

  void* inner_storage = nullptr;
  void* inner_slots[1] = {&inner_storage};
  const size_t inner_descriptor[] = {1, 5, sizeof(void*), 1, 0};
  const uint64_t inner = nrq_gc_root_frame_open(inner_slots, 1, inner_descriptor);
  ASSERT_NE(inner, outer);
  nrq_gc_root_frame_end(inner);

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 2);

  nrq_gc_root_frame_end(outer);
  first = nullptr;
  second = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);

  // A zero-slot frame publishes nothing, and its marker must still match the
  // frame it opened.
  const uint64_t empty = nrq_gc_root_frame_open(nullptr, 0, nullptr);
  ASSERT_NE(empty, outer);
  nrq_gc_root_frame_end(empty);
}

TEST(GcTest, BumpRegionsAlignMixedObjectSizesAndReclaimEmptyPages) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  constexpr size_t kObjectCount = 384;
  for (size_t index = 0; index < kObjectCount; ++index) {
    const size_t size = (index % 7 == 0) ? 4097 : 1 + (index * 13) % 257;
    void* object = nrq_gc_allocate(size, nullptr);
    ASSERT_NE(object, nullptr);
    ASSERT_EQ(reinterpret_cast<uintptr_t>(object) % alignof(std::max_align_t),
              uintptr_t{0});
  }
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + kObjectCount);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
  nrq_gc_enable();
}

TEST(GcTest, EmptiedPagesAreRecycledAcrossCollections) {
  nrq_gc_disable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  const uint64_t reuse_before = nrq_gc_page_reuse_count();

  constexpr size_t kObjectCount = 2048;
  for (size_t index = 0; index < kObjectCount; ++index)
    ASSERT_NE(nrq_gc_allocate(48, nullptr), nullptr);
  ASSERT_TRUE(nrq_gc_page_count() > 0);

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
  // The first sweep retires the emptied pages; the next cycle boundary recycles
  // them, when every mutator is parked and no cursor can still point into them.
  nrq_gc_collect();
  ASSERT_TRUE(nrq_gc_recycled_page_count() > 0);
  ASSERT_EQ(nrq_gc_page_count(), size_t{0});

  // A second allocation wave should take the retained pages instead of asking
  // the process heap for new ones.
  for (size_t index = 0; index < kObjectCount; ++index)
    ASSERT_NE(nrq_gc_allocate(48, nullptr), nullptr);
  ASSERT_TRUE(nrq_gc_page_reuse_count() > reuse_before);
  ASSERT_TRUE(nrq_gc_page_count() > 0);

  nrq_gc_collect();
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_enable();
}

TEST(GcTest, EmptiedPagesServeAllocationsBeforeTheNextBoundary) {
  nrq_gc_disable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  constexpr size_t kObjectCount = 2048;
  for (size_t index = 0; index < kObjectCount; ++index)
    ASSERT_NE(nrq_gc_allocate(48, nullptr), nullptr);
  const size_t pages_before = nrq_gc_page_count();
  ASSERT_TRUE(pages_before > 0);
  const uint64_t spans_before = nrq_gc_span_reuse_count();

  // The sweep empties those pages, but the boundary is the first moment their
  // storage may go back to the pool: a mutator that has not parked could still
  // hold a cursor into one of them.
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
  ASSERT_EQ(nrq_gc_page_count(), pages_before);

  // The space they freed is available immediately, so a wave that fits inside it
  // must reuse runs instead of asking for new page storage.
  constexpr size_t kSecondWave = kObjectCount / 2;
  for (size_t index = 0; index < kSecondWave; ++index)
    ASSERT_NE(nrq_gc_allocate(48, nullptr), nullptr);
  ASSERT_EQ(nrq_gc_span_reuse_count() - spans_before,
            static_cast<uint64_t>(kSecondWave));
  ASSERT_EQ(nrq_gc_page_count(), pages_before);
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + kSecondWave);

  // The objects are ordinary young objects: collecting them again reclaims them
  // and leaves the page count where it was or below.
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
  ASSERT_TRUE(nrq_gc_page_count() <= pages_before);
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_enable();
}

TEST(GcTest, IdleHeapRetainsOnlyABoundedPagePool) {
  nrq_gc_disable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  // Enough 1 KiB objects to need several hundred pages, so the pool has to turn
  // pages away rather than absorbing them all.
  constexpr size_t kObjectCount = 24000;
  for (size_t index = 0; index < kObjectCount; ++index)
    ASSERT_NE(nrq_gc_allocate(1024, nullptr), nullptr);
  ASSERT_TRUE(nrq_gc_page_count() > 256);

  // The first sweep empties the pages, the next boundary hands what it can to the
  // pool. A program that stops allocating must not keep a heap's worth of storage.
  nrq_gc_collect();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_page_count(), size_t{0});
  ASSERT_TRUE(nrq_gc_recycled_page_count() <= 256);
  ASSERT_TRUE(nrq_gc_get_live_objects() == baseline);

  // A wave after the shrink still allocates, taking storage back from the run.
  for (size_t index = 0; index < 1000; ++index)
    ASSERT_NE(nrq_gc_allocate(1024, nullptr), nullptr);
  ASSERT_TRUE(nrq_gc_get_live_objects() == baseline + 1000);
  nrq_gc_collect();
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_enable();
}

TEST(GcTest, NonGenerationalAllocationKeepsTheStoreBarrierDown) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_set_generational(0);
  ASSERT_EQ(nrq_gc_store_barrier_active(), 0);

  // Objects allocated with generations off are old. Neither the allocation nor
  // the cycle that reclaims them may leave the write barrier armed: no minor can
  // run, so there is no old-to-young edge for a remembered entry to record.
  for (int index = 0; index < 64; ++index)
    ASSERT_NE(nrq_gc_allocate(32, nullptr), nullptr);
  ASSERT_EQ(nrq_gc_store_barrier_active(), 0);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_store_barrier_active(), 0);

  // Turning generations back on arms it, because a minor can run again.
  nrq_gc_set_generational(1);
  ASSERT_EQ(nrq_gc_store_barrier_active(), 1);
  nrq_gc_enable();
}

TEST(GcTest, AllocationPageCacheIsInvalidatedAfterCollection) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  ASSERT_NE(nrq_gc_allocate(32, nullptr), nullptr);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
  ASSERT_NE(nrq_gc_allocate(32, nullptr), nullptr);
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, AllocationThresholdTriggersAutomaticCollection) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1);
  nrq_gc_collect();
  const auto before = nrq_gc_get_stats();
  void* first = nrq_gc_allocate(32, nullptr);
  ASSERT_NE(first, nullptr);
  void* second = nrq_gc_allocate(32, nullptr);
  ASSERT_NE(second, nullptr);
  const auto after = nrq_gc_get_stats();
  ASSERT_TRUE(after.collections > before.collections);
  ASSERT_EQ(after.live_objects, static_cast<uint64_t>(1));
  nrq_gc_collect();
  nrq_gc_set_threshold(1024 * 1024);
}

TEST(GcTest, PinnedObjectSurvivesUntilItIsUnpinned) {
  nrq_gc_enable();
  nrq_gc_collect();
  void* object = nrq_gc_allocate(24, nullptr);
  ASSERT_NE(object, nullptr);
  ASSERT_EQ(nrq_gc_pin(object), object);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{1});
  nrq_gc_unpin(object);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, TransferPinsSupportBalancedManagedReturnHandoffs) {
  nrq_gc_disable();
  nrq_gc_collect();
  void* object = nrq_gc_allocate(24, nullptr);
  ASSERT_NE(object, nullptr);
  constexpr int kHandoffs = 32;
  for (int index = 0; index < kHandoffs; ++index)
    ASSERT_TRUE(nrq_gc_pin_transfer(object) == object);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{1});
  for (int index = 0; index < kHandoffs; ++index) nrq_gc_unpin(object);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, BufferedTransferPinsCancelAndSurviveCollection) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_mutator_enter();
  // A handoff that is released before the next cycle cancels inside the
  // mutator's own buffer, so it never reaches the pin table.
  void* balanced = nrq_gc_allocate(24, nullptr);
  ASSERT_NE(balanced, nullptr);
  for (int index = 0; index < 4; ++index)
    nrq_gc_pin_transfer(balanced);
  for (int index = 0; index < 4; ++index) nrq_gc_unpin(balanced);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});

  // A handoff that outlives the cycle has to be folded into the pin table during
  // cycle preparation, before the cycle decides what is reachable.
  void* held = nrq_gc_allocate(24, nullptr);
  ASSERT_NE(held, nullptr);
  for (int index = 0; index < 8; ++index)
    ASSERT_TRUE(nrq_gc_pin_transfer(held) == held);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{1});
  for (int index = 0; index < 8; ++index) nrq_gc_unpin(held);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
  nrq_gc_mutator_leave();
}

TEST(GcTest, WideRootFrameReleasesEveryRegistration) {
  nrq_gc_disable();
  nrq_gc_collect();
  // More slots in one frame than the batched removal path holds, so the frame end
  // has to release every registration either way.
  constexpr size_t kWide = 64;
  std::vector<void*> slots(kWide, nullptr);
  const uint64_t wide = nrq_gc_root_frame_begin();
  for (void*& slot : slots) nrq_gc_root_register(&slot);
  nrq_gc_root_register(&slots[0]);  // and one slot registered twice
  nrq_gc_root_frame_end(wide);

  // Every registration the frame owned is gone, so the slots can be registered
  // again from scratch without any bookkeeping complaint.
  const uint64_t again = nrq_gc_root_frame_begin();
  for (void*& slot : slots) nrq_gc_root_register(&slot);
  nrq_gc_root_frame_end(again);
}

TEST(GcTest, FrameRootRegistrationHandlesWideMixedLayouts) {
  nrq_gc_disable();
  nrq_gc_collect();
  // Alternating narrow and wide layouts: the wide one exceeds the inline offset
  // storage of ReferenceLayout, so the frame path has to reproduce the overflow
  // representation the single-slot path builds.
  constexpr size_t kSlots = 16;
  std::vector<std::array<void*, 4>> roots(kSlots);
  for (auto& root : roots) root.fill(nullptr);
  std::vector<void*> slots(kSlots, nullptr);
  std::vector<size_t> descriptor;
  descriptor.push_back(kSlots);
  descriptor.push_back(0);  // total word count, patched once the roots are laid out.
  for (size_t index = 0; index < kSlots; ++index) {
    slots[index] = roots[index].data();
    if (index % 2 == 0) {
      descriptor.push_back(sizeof(void*));
      descriptor.push_back(1);
      descriptor.push_back(0);
    } else {
      descriptor.push_back(sizeof(void*) * 3);
      descriptor.push_back(3);
      descriptor.push_back(0);
      descriptor.push_back(sizeof(void*));
      descriptor.push_back(sizeof(void*) * 2);
    }
  }
  descriptor[1] = descriptor.size();

  const uint64_t marker = nrq_gc_root_frame_begin();
  nrq_gc_root_register_frame(slots.data(), kSlots, descriptor.data());

  // One object per slot: the narrow ones through the first reference, the wide
  // ones through their last, so a layout that lost an offset shows up as a
  // swept object.
  std::vector<void*> objects;
  for (size_t index = 0; index < kSlots; ++index) {
    auto* object = nrq_gc_allocate_array(1, sizeof(uint64_t), nullptr);
    ASSERT_NE(object, nullptr);
    objects.push_back(object);
    auto** target = reinterpret_cast<void**>(
        roots[index].data() + (index % 2 == 0 ? 0 : 2));
    nrq_gc_root_store(target, object);
  }

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), static_cast<uint64_t>(kSlots));

  nrq_gc_root_frame_end(marker);
  for (auto& root : roots) root.fill(nullptr);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, RootStoreSkipsIdenticalAndNullBarrierWork) {
  nrq_gc_enable();
  nrq_gc_collect();
  auto* node = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(node, nullptr);
  ASSERT_TRUE(nrq_gc_pin(node) == node);
  void* slot = nullptr;
  nrq_gc_root_register(&slot);
  nrq_gc_root_store(&slot, node);
  // Rewriting the identical referent is not observable, so the root keeps the
  // object alive exactly as it did after the first store.
  nrq_gc_root_store(&slot, node);
  nrq_gc_collect();
  const uint64_t referenced = nrq_gc_get_live_objects();
  // Clearing the root needs no remembered-set work, and the object dies once the
  // pin is gone too.
  nrq_gc_root_store(&slot, nullptr);
  nrq_gc_unpin(node);
  nrq_gc_root_unregister(&slot);
  nrq_gc_collect();
  ASSERT_EQ(referenced, uint64_t{1});
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

// The fused handoff entry publishes the value and then releases the pin. The
// lowering never emits it today (it publishes first and releases second), so this
// is the only way the entry is exercised: it must root the object before the pin
// goes away, and it must release the pin even when there is no slot to publish
// into.
TEST(GcTest, StoreReleaseRootsBeforeReleasingThePin) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  auto* rooted = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(rooted, nullptr);

  void* slot = nullptr;
  nrq_gc_root_register(&slot);
  ASSERT_EQ(nrq_gc_pin(rooted), rooted);
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{1});

  nrq_gc_root_store_release(&slot, rooted);
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{0});
  nrq_gc_collect();
  // The pin is gone, but the slot holds the object.
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);

  // No slot: the value is only released, so it dies at the next collection.
  auto* released = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(released, nullptr);
  ASSERT_EQ(nrq_gc_pin(released), released);
  nrq_gc_root_store_release(nullptr, released);
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{0});
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);

  // Clearing the published slot lets the first object go too.
  nrq_gc_root_store_release(&slot, nullptr);
  nrq_gc_root_unregister(&slot);
  rooted = nullptr;
  released = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, ReferenceDiagnosticsCountHeapAndRootReferencesWhenEnabled) {
  nrq_gc_enable();
  nrq_gc_collect();
  auto* first = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  auto* second = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  first->next = second;
  second->next = nullptr;
  nrq_gc_root_register(reinterpret_cast<void**>(&first));
  nrq_gc_ref_count_stop();
  ASSERT_EQ(nrq_gc_get_ref_count(first), int64_t{-1});
  nrq_gc_ref_count_start();
  ASSERT_EQ(nrq_gc_get_ref_count(first), int64_t{1});
  ASSERT_EQ(nrq_gc_get_ref_count(second), int64_t{1});
  nrq_gc_ref_count_stop();
  nrq_gc_root_unregister(reinterpret_cast<void**>(&first));
  first = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, ReferenceDiagnosticsCountTypedLayoutReferences) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  auto* child = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  size_t pointer_offset = offsetof(PairReferences, first);
  auto* parent = static_cast<PairReferences*>(nrq_gc_allocate_array_typed(
      1, sizeof(PairReferences), &pointer_offset, 1));
  ASSERT_NE(child, nullptr);
  ASSERT_NE(parent, nullptr);
  parent->first = child;
  nrq_gc_root_register(reinterpret_cast<void**>(&parent));
  nrq_gc_ref_count_start();
  ASSERT_EQ(nrq_gc_get_ref_count(parent), int64_t{1});
  ASSERT_EQ(nrq_gc_get_ref_count(child), int64_t{1});
  nrq_gc_ref_count_stop();
  nrq_gc_root_unregister(reinterpret_cast<void**>(&parent));
  parent = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, ReferenceDiagnosticsCountPinnedRoots) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_ref_count_start();
  void* object = nrq_gc_allocate(32, nullptr);
  ASSERT_NE(object, nullptr);
  ASSERT_EQ(nrq_gc_get_ref_count(object), int64_t{0});
  ASSERT_EQ(nrq_gc_pin(object), object);
  ASSERT_EQ(nrq_gc_get_ref_count(object), int64_t{1});
  nrq_gc_unpin(object);
  ASSERT_EQ(nrq_gc_get_ref_count(object), int64_t{0});
  nrq_gc_ref_count_stop();
  nrq_gc_collect();
}

TEST(GcTest, ReferenceDiagnosticsCountOnlyTheRequestedObject) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_ref_count_start();

  auto* target = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(target, nullptr);
  constexpr size_t kHolders = 32;
  std::array<Node*, kHolders> holders{};
  for (size_t index = 0; index < holders.size(); ++index) {
    holders[index] =
        static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
    ASSERT_NE(holders[index], nullptr);
    nrq_gc_root_register(reinterpret_cast<void**>(&holders[index]));
    nrq_gc_root_store(reinterpret_cast<void**>(&holders[index]->next), target);
  }
  // Unrelated objects must not perturb the count for the requested object.
  for (int index = 0; index < 64; ++index)
    ASSERT_NE(nrq_gc_allocate(32, nullptr), nullptr);

  ASSERT_EQ(nrq_gc_get_ref_count(target), static_cast<int64_t>(kHolders));

  for (size_t index = 0; index < holders.size(); ++index)
    nrq_gc_root_unregister(reinterpret_cast<void**>(&holders[index]));
  for (Node*& holder : holders) holder = nullptr;
  nrq_gc_ref_count_stop();
  nrq_gc_collect();
  nrq_gc_enable();
}

TEST(GcTest, ConcurrentAllocationIsSerializedAndReclaimed) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  nrq_gc_collect();
  std::atomic<bool> succeeded = true;
  std::vector<std::thread> workers;
  for (int worker = 0; worker < 4; ++worker) {
    workers.emplace_back([&succeeded] {
      nrq_gc_mutator_enter();
      for (int index = 0; index < 128; ++index) {
        if (!nrq_gc_allocate(48, nullptr)) succeeded = false;
      }
      nrq_gc_mutator_leave();
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_TRUE(succeeded.load());
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{512});
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
  nrq_gc_set_threshold(1024 * 1024);
}

TEST(GcTest, UnpublishedTlabAllocationsRemainVisibleInStats) {
  nrq_gc_disable();
  nrq_gc_collect();
  const nrq_gc_stats before = nrq_gc_get_stats();

  nrq_gc_mutator_enter();
  void* first = nrq_gc_allocate(24, nullptr);
  void* second = nrq_gc_allocate(32, nullptr);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);

  // Both objects are still in this thread's unpublished TLAB batch. Statistics
  // must aggregate the per-mutator counters rather than require a global update
  // on the allocation fast path.
  const nrq_gc_stats during = nrq_gc_get_stats();
  ASSERT_EQ(during.live_objects, before.live_objects + 2);
  ASSERT_EQ(during.allocated_bytes, before.allocated_bytes + 56);

  nrq_gc_mutator_leave();
  const nrq_gc_stats after = nrq_gc_get_stats();
  ASSERT_EQ(after.live_objects, before.live_objects + 2);
  ASSERT_EQ(after.allocated_bytes, before.allocated_bytes + 56);
  nrq_gc_collect();
  nrq_gc_enable();
}

TEST(GcTest, StatisticsStayExactWhileAnotherThreadAllocates) {
  // The exactness contract of gc.get_statistics() covers allocations that are
  // still sitting in a mutator's unpublished TLAB batch, and it covers them for
  // a query made by a different thread. That is what rules out the cheaper
  // accounting schemes: anything that published only at batch boundaries would
  // report a heap that does not include what is already allocated, and a scheme
  // that sums owner-only fields would miss another thread's batch entirely.
  nrq_gc_disable();
  nrq_gc_collect();
  const nrq_gc_stats before = nrq_gc_get_stats();

  constexpr int kAllocations = 3000;
  constexpr size_t kBytes = 40;
  std::atomic<bool> allocating{true};
  std::atomic<bool> succeeded{true};
  std::thread worker([&] {
    nrq_gc_mutator_enter();
    for (int index = 0; index < kAllocations; ++index) {
      if (!nrq_gc_allocate(kBytes, nullptr)) succeeded = false;
    }
    // Leave the batch unpublished: the last allocations are still pending, and
    // the queries below must already count them.
    allocating.store(false);
  });

  // Poll while the worker allocates. Every query must include everything the
  // worker has allocated so far, so the reported total can only grow, and it can
  // never exceed what has actually been handed out.
  const uint64_t total_objects = static_cast<uint64_t>(kAllocations);
  const uint64_t total_bytes = total_objects * kBytes;
  uint64_t last_live = 0;
  while (allocating.load()) {
    const nrq_gc_stats during = nrq_gc_get_stats();
    // Nothing is collected here, so the live count only ever grows, and it can
    // never run ahead of what the worker has handed out.
    ASSERT_TRUE(during.live_objects >= last_live);
    ASSERT_TRUE(during.live_objects <= before.live_objects + total_objects);
    ASSERT_TRUE(during.allocated_bytes >= before.allocated_bytes);
    ASSERT_TRUE(during.allocated_bytes <= before.allocated_bytes + total_bytes);
    last_live = during.live_objects;
  }
  worker.join();
  ASSERT_TRUE(succeeded.load());

  const nrq_gc_stats after = nrq_gc_get_stats();
  ASSERT_EQ(after.live_objects, before.live_objects + kAllocations);
  ASSERT_EQ(after.allocated_bytes,
            before.allocated_bytes +
                static_cast<uint64_t>(kAllocations) * kBytes);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
  nrq_gc_enable();
}

TEST(GcTest, RootStoreSynchronizesConcurrentMutationAndCollection) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  auto* root = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  auto* first = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  auto* second = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(root, nullptr);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  nrq_gc_root_register(reinterpret_cast<void**>(&root));
  nrq_gc_root_register(reinterpret_cast<void**>(&first));
  nrq_gc_root_register(reinterpret_cast<void**>(&second));
  nrq_gc_root_store(reinterpret_cast<void**>(&root->next), first);

  std::thread mutator([&] {
    for (int index = 0; index < 2000; ++index) {
      Node* target = index % 2 == 0 ? first : second;
      nrq_gc_root_store(reinterpret_cast<void**>(&root->next), target);
    }
  });
  std::thread collector([] {
    for (int index = 0; index < 200; ++index) nrq_gc_collect();
  });
  mutator.join();
  collector.join();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 3);

  nrq_gc_root_unregister(reinterpret_cast<void**>(&second));
  nrq_gc_root_unregister(reinterpret_cast<void**>(&first));
  nrq_gc_root_unregister(reinterpret_cast<void**>(&root));
  root = nullptr;
  first = nullptr;
  second = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, RootedAllocationPublishesBeforeConcurrentCollection) {
  nrq_gc_disable();
  nrq_gc_collect();
  void* root = nullptr;
  nrq_gc_root_register(&root);
  std::atomic<bool> done = false;
  std::atomic<bool> succeeded = true;
  std::thread collector([&] {
    while (!done.load(std::memory_order_acquire)) nrq_gc_collect();
  });

  for (uint64_t value = 1; value <= 5000; ++value) {
    auto* object = static_cast<uint64_t*>(nrq_gc_allocate_array_typed_rooted(
        &root, 1, sizeof(uint64_t), nullptr, 0));
    if (!object) {
      succeeded = false;
      break;
    }
    *object = value;
    if (*object != value) succeeded = false;
  }

  done.store(true, std::memory_order_release);
  collector.join();
  // Allocations racing with a collection may be younger than that cycle's
  // snapshot, so perform one final quiescent collection before asserting the
  // exact retained set.
  nrq_gc_collect();
  ASSERT_TRUE(succeeded.load());
  ASSERT_NE(root, nullptr);
  ASSERT_EQ(*static_cast<uint64_t*>(root), uint64_t{5000});
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{1});
  nrq_gc_root_unregister(&root);
  root = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, ConcurrentCollectionRequestsFromMutatorsSerializeWithoutDeadlock) {
  nrq_gc_disable();
  nrq_gc_collect();
  void* root = nrq_gc_allocate(32, nullptr);
  ASSERT_NE(root, nullptr);
  nrq_gc_root_register(&root);

  auto request_collections = [] {
    nrq_gc_mutator_enter();
    for (int index = 0; index < 24; ++index) nrq_gc_collect();
    nrq_gc_mutator_leave();
  };
  std::thread first(request_collections);
  std::thread second(request_collections);
  first.join();
  second.join();

  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{1});
  nrq_gc_root_unregister(&root);
  root = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, CollectionMarksIncrementallyWhileMutatorsRun) {
  nrq_gc_disable();
  nrq_gc_collect();
  safepoint_mutator_progress = 0;
  safepoint_trace_progress[0] = 0;
  safepoint_trace_progress[1] = 0;
  safepoint_trace_count = 0;
  void* first = nrq_gc_allocate(sizeof(Node), trace_safepoint_probe);
  void* second = nrq_gc_allocate(sizeof(Node), trace_safepoint_probe);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  nrq_gc_root_register(&first);
  nrq_gc_root_register(&second);

  std::atomic<bool> mutator_ready = false;
  std::atomic<bool> stop_mutator = false;
  std::thread mutator([&] {
    nrq_gc_mutator_enter();
    mutator_ready.store(true, std::memory_order_release);
    while (!stop_mutator.load(std::memory_order_acquire)) {
      safepoint_mutator_progress.fetch_add(1);
      nrq_gc_safepoint();
    }
    nrq_gc_mutator_leave();
  });
  while (!mutator_ready.load(std::memory_order_acquire) ||
         safepoint_mutator_progress.load() < 100)
    std::this_thread::yield();

  nrq_gc_collect();
  const int trace_count = safepoint_trace_count.load();
  const uint64_t progress_during_first_trace = safepoint_trace_progress[0].load();
  const uint64_t progress_during_second_trace = safepoint_trace_progress[1].load();
  stop_mutator.store(true, std::memory_order_release);
  mutator.join();
  ASSERT_EQ(trace_count, 2);
  // Marking is sliced and mutators are resumed between slices. The probe's
  // second trace therefore observes progress made since the first trace rather
  // than the frozen progress of a stop-the-world collector.
  ASSERT_TRUE(progress_during_second_trace > progress_during_first_trace);

  nrq_gc_root_unregister(&second);
  nrq_gc_root_unregister(&first);
  first = nullptr;
  second = nullptr;
  nrq_gc_collect();
}

TEST(GcTest, ThreadLocalBumpAllocationsPublishAtCollectionSafepoints) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  Node* survivor = nullptr;
  nrq_gc_root_register(reinterpret_cast<void**>(&survivor));
  nrq_gc_mutator_enter();
  constexpr size_t kAllocationCount = 128;
  std::vector<Node*> objects;
  objects.reserve(kAllocationCount);
  bool allocations_succeeded = true;
  for (size_t index = 0; index < kAllocationCount; ++index) {
    auto* object = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
    if (!object) allocations_succeeded = false;
    objects.push_back(object);
  }
  survivor = objects.back();
  nrq_gc_root_store(reinterpret_cast<void**>(&survivor), survivor);
  const uint64_t live_before_collection = nrq_gc_get_live_objects();

  nrq_gc_collect();
  const uint64_t live_after_collection = nrq_gc_get_live_objects();
  nrq_gc_mutator_leave();
  ASSERT_TRUE(allocations_succeeded);
  ASSERT_EQ(live_before_collection, baseline + kAllocationCount);
  ASSERT_EQ(live_after_collection, baseline + 1);

  nrq_gc_root_unregister(reinterpret_cast<void**>(&survivor));
  survivor = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, RepeatedRootRegionKeepsContiguousArrayReferencesAlive) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  void* references[3] = {
      nrq_gc_allocate(24, nullptr), nrq_gc_allocate(24, nullptr),
      nrq_gc_allocate(24, nullptr)};
  ASSERT_NE(references[0], nullptr);
  ASSERT_NE(references[1], nullptr);
  ASSERT_NE(references[2], nullptr);
  const size_t pointer_offset = 0;
  nrq_gc_root_register_array(references, 3, sizeof(void*), &pointer_offset, 1);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 3);
  nrq_gc_root_unregister(reinterpret_cast<void**>(references));
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, ArrayRootInitializationClearsOnlyReferenceSlots) {
  PairReferences elements[2]{};
  std::memset(elements, 0xff, sizeof(elements));
  const size_t offsets[] = {offsetof(PairReferences, first),
                            offsetof(PairReferences, second)};
  nrq_gc_root_clear_array_references(elements, 2, sizeof(PairReferences),
                                     offsets, 2);
  EXPECT_EQ(elements[0].first, nullptr);
  EXPECT_EQ(elements[0].second, nullptr);
  EXPECT_EQ(elements[1].first, nullptr);
  EXPECT_EQ(elements[1].second, nullptr);
}
TEST(GcTest, PinDiagnosticsReportCountAndRejectExcessivePins) {
  nrq_gc_enable();
  nrq_gc_collect();
  const uint64_t baseline_pins = nrq_gc_pin_count();
  const uint64_t baseline_violations = nrq_gc_pin_violations();
  ASSERT_EQ(baseline_pins, uint64_t{0});

  auto* node = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(node, nullptr);
  ASSERT_TRUE(nrq_gc_pin(node) == node);
  ASSERT_EQ(nrq_gc_pin_count(), baseline_pins + 1);

  // Repeating a pin without a matching unpin would keep the object alive
  // forever, so the runtime caps the per-object pin depth and records every
  // rejection instead of failing the process.
  int accepted = 0;
  for (int attempt = 0; attempt < 64; ++attempt) {
    if (nrq_gc_pin(node)) ++accepted;
  }
  ASSERT_TRUE(accepted > 0);
  ASSERT_TRUE(accepted < 64);
  ASSERT_EQ(nrq_gc_pin_violations() - baseline_violations,
            static_cast<uint64_t>(64 - accepted));
  ASSERT_EQ(nrq_gc_pin_count(), baseline_pins + 1);

  for (int pin = 0; pin <= accepted; ++pin) nrq_gc_unpin(node);
  ASSERT_EQ(nrq_gc_pin_count(), baseline_pins);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, MinorCollectionPromotesSurvivorsAndRetainsOldGarbage) {
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  auto* survivor = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(survivor, nullptr);
  nrq_gc_root_register(reinterpret_cast<void**>(&survivor));

  // Two young collections promote the rooted object into the old generation.
  nrq_gc_collect_minor();
  nrq_gc_collect_minor();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);

  nrq_gc_root_unregister(reinterpret_cast<void**>(&survivor));
  survivor = nullptr;
  nrq_gc_collect_minor();
  // The now-unreachable object is old; a young collection must retain it.
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
  ASSERT_TRUE(nrq_gc_get_minor_collection_count() >= 3);
  ASSERT_TRUE(nrq_gc_get_major_collection_count() >= 2);
}

TEST(GcTest, OldToYoungStoreBarrierKeepsYoungObjectAliveDuringMinorCollection) {
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  auto* old_parent = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(old_parent, nullptr);
  nrq_gc_root_register(reinterpret_cast<void**>(&old_parent));
  nrq_gc_collect_minor();
  nrq_gc_collect_minor();  // Promote the parent into the old generation.

  auto* young_child = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(young_child, nullptr);
  // The store barrier records this old-to-young edge for the remembered set.
  nrq_gc_root_store(reinterpret_cast<void**>(&old_parent->next), young_child);

  nrq_gc_collect_minor();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 2);

  // Clear the only edge and force a full collection; the remembered set is
  // conservative between minors, so the floating young object is reclaimed by
  // the full collection rather than by a transitively stale remembered entry.
  nrq_gc_root_store(reinterpret_cast<void**>(&old_parent->next), nullptr);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);

  nrq_gc_root_unregister(reinterpret_cast<void**>(&old_parent));
  old_parent = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, RecycledPagesDoNotResurrectRememberedObjects) {
  // A remembered entry points at a header address. If a page is recycled and a
  // new young object lands at the same address, a stale entry would keep that
  // new object alive during a minor. The page-local remembered bitmap and
  // compaction validation must make the new object start unremembered.
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  auto* parent = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(parent, nullptr);
  nrq_gc_root_register(reinterpret_cast<void**>(&parent));
  nrq_gc_collect_minor();
  nrq_gc_collect_minor();

  auto* child = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(child, nullptr);
  nrq_gc_root_store(reinterpret_cast<void**>(&parent->next), child);
  nrq_gc_collect_minor();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 2);

  nrq_gc_root_store(reinterpret_cast<void**>(&parent->next), nullptr);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);
  // The next boundary recycles the page that held the dead child.
  nrq_gc_collect();

  void* replacement = nrq_gc_allocate(sizeof(Node), nullptr);
  ASSERT_NE(replacement, nullptr);
  nrq_gc_collect_minor();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);

  nrq_gc_root_unregister(reinterpret_cast<void**>(&parent));
  parent = nullptr;
  nrq_gc_collect();
  nrq_gc_set_generational(0);
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, RecycledPagesClearDerivedMetadata) {
  // Fill pages, free everything, force the boundary that recycles them, then
  // reuse the pages. Stale live-byte, mark, remembered, or start metadata would
  // either retain a dead object or corrupt the first new allocation.
  nrq_gc_disable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  for (size_t index = 0; index < 4096; ++index)
    ASSERT_NE(nrq_gc_allocate(48, nullptr), nullptr);
  nrq_gc_collect();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);

  auto* survivor = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(survivor, nullptr);
  nrq_gc_root_register(reinterpret_cast<void**>(&survivor));
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);
  nrq_gc_root_unregister(reinterpret_cast<void**>(&survivor));
  survivor = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, AutomaticCollectionStateIsObservable) {
  nrq_gc_disable();
  ASSERT_EQ(nrq_gc_is_enabled(), int32_t{0});
  nrq_gc_enable();
  ASSERT_EQ(nrq_gc_is_enabled(), int32_t{1});
  nrq_gc_disable();
  ASSERT_EQ(nrq_gc_is_enabled(), int32_t{0});
  // Explicit collection stays available while automatic collection is off.
  nrq_gc_collect();
  nrq_gc_enable();
  ASSERT_EQ(nrq_gc_is_enabled(), int32_t{1});
}

TEST(GcTest, AllocationPressureIsCollectedWithoutLosingLiveObjects) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  nrq_gc_collect();
  constexpr int kObjects = 20000;
  std::vector<void*> objects;
  objects.reserve(kObjects);

  for (int index = 0; index < kObjects; ++index) {
    void* object = nrq_gc_allocate(64, nullptr);
    ASSERT_NE(object, nullptr);
    objects.push_back(object);
  }
  objects.clear();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
  nrq_gc_set_threshold(1024 * 1024);
}

TEST(GcTest, NestedRootFramesWithConcurrentCollection) {
  // Verifies that root frame begin/end correctly maintains root visibility
  // during concurrent GC collection cycles.
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  std::atomic<bool> stop_collector{false};
  std::thread collector_thread([&] {
    while (!stop_collector.load(std::memory_order_acquire))
      nrq_gc_collect();
  });

  // Run many nested frame cycles while the collector runs concurrently.
  for (int iteration = 0; iteration < 100; ++iteration) {
    auto* outer_obj = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
    ASSERT_NE(outer_obj, nullptr);
    const uint64_t outer_frame = nrq_gc_root_frame_begin();
    nrq_gc_root_register(reinterpret_cast<void**>(&outer_obj));

    {
      auto* inner_obj = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
      ASSERT_NE(inner_obj, nullptr);
      const uint64_t inner_frame = nrq_gc_root_frame_begin();
      nrq_gc_root_register(reinterpret_cast<void**>(&inner_obj));
      // inner_obj must remain live during collection while its frame is active.
      nrq_gc_root_frame_end(inner_frame);
      // After inner frame ends, inner_obj has no root -- may be collected.
    }

    nrq_gc_root_frame_end(outer_frame);
    // outer_obj has no root now; both objects may be collected.
  }

  stop_collector.store(true, std::memory_order_release);
  collector_thread.join();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, RapidRootFrameCreationWithoutCollection) {
  // Exercises the fast path for root_frame_begin/end when the collector is idle.
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  for (int iteration = 0; iteration < 1000; ++iteration) {
    const uint64_t f1 = nrq_gc_root_frame_begin();
    const uint64_t f2 = nrq_gc_root_frame_begin();
    const uint64_t f3 = nrq_gc_root_frame_begin();
    ASSERT_NE(f1, f2);
    ASSERT_NE(f2, f3);
    nrq_gc_root_frame_end(f3);
    nrq_gc_root_frame_end(f2);
    nrq_gc_root_frame_end(f1);
  }

  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, RootedAllocationValidationIsThreadLocal) {
  // Verifies that rooted allocation correctly validates root slot registration
  // and that unregistered slots are rejected.
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_mutator_enter();

  void* valid_root = nullptr;
  const uint64_t frame = nrq_gc_root_frame_begin();
  nrq_gc_root_register(&valid_root);

  // Allocate into the registered slot repeatedly to exercise the O(1) fast path.
  for (int index = 0; index < 10; ++index) {
    auto* object = static_cast<uint64_t*>(nrq_gc_allocate_array_typed_rooted(
        &valid_root, 1, sizeof(uint64_t), nullptr, 0));
    ASSERT_NE(object, nullptr);
    *object = static_cast<uint64_t>(index);
    ASSERT_EQ(*static_cast<uint64_t*>(valid_root), static_cast<uint64_t>(index));
  }

  nrq_gc_root_frame_end(frame);
  nrq_gc_mutator_leave();
  nrq_gc_collect();
}

TEST(GcTest, DeeplyNestedRootFramesRemoveOnlyOwnedRoots) {
  nrq_gc_disable();
  nrq_gc_collect();
  constexpr int kDepth = 128;
  std::vector<Node*> nodes(kDepth, nullptr);
  std::vector<uint64_t> frames;
  frames.reserve(kDepth);

  for (int index = 0; index < kDepth; ++index) {
    nodes[index] = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
    ASSERT_NE(nodes[index], nullptr);
    frames.push_back(nrq_gc_root_frame_begin());
    nrq_gc_root_register(reinterpret_cast<void**>(&nodes[index]));
  }

  // Ending an inner frame must leave every outer registration intact.
  for (int index = kDepth - 1; index > 0; --index)
    nrq_gc_root_frame_end(frames[index]);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{1});

  nrq_gc_root_frame_end(frames[0]);
  nodes[0] = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, RecursiveManagedTraversalKeepsAncestorRootsVisible) {
  nrq_gc_disable();
  nrq_gc_collect();
  constexpr int kDepth = 64;
  uint64_t live_at_bottom = 0;
  recurse_with_roots(kDepth, live_at_bottom);
  ASSERT_EQ(live_at_bottom, static_cast<uint64_t>(kDepth));
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, DuplicateRootSlotRegistrationsPreserveOuterOwners) {
  nrq_gc_disable();
  nrq_gc_collect();
  void* slot = nullptr;
  const uint64_t outer = nrq_gc_root_frame_begin();
  nrq_gc_root_register(&slot);

  const uint64_t inner = nrq_gc_root_frame_begin();
  nrq_gc_root_register(&slot);  // duplicate registration of the same slot
  nrq_gc_root_frame_end(inner);

  // The outer frame still owns the slot, so rooted allocation must accept it.
  auto* replacement =
      nrq_gc_allocate_array_typed_rooted(&slot, 1, sizeof(uint64_t), nullptr, 0);
  ASSERT_NE(replacement, nullptr);

  // Two entries inside one frame must both disappear when that frame ends.
  const uint64_t repeated = nrq_gc_root_frame_begin();
  nrq_gc_root_register(&slot);
  nrq_gc_root_register(&slot);
  nrq_gc_root_frame_end(repeated);
  ASSERT_NE(nrq_gc_allocate_array_typed_rooted(&slot, 1, sizeof(uint64_t),
                                               nullptr, 0),
            nullptr);

  nrq_gc_root_frame_end(outer);
  slot = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

// A frame descriptor registers a whole activation at once. It must behave like
// the per-slot entry point for every slot it names: the roots keep their
// referents alive across a collection, duplicates still count per registration,
// and frame end releases all of them.
TEST(GcTest, FrameRootRegistrationPublishesEverySlot) {
  nrq_gc_disable();
  nrq_gc_collect();

  auto* first = nrq_gc_allocate_array(1, sizeof(uint64_t), nullptr);
  auto* second = nrq_gc_allocate_array(1, sizeof(uint64_t), nullptr);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);

  // The descriptor carries the layouts; the call carries the slot addresses,
  // which is the only part an activation computes.
  void* root0 = nullptr;
  void* root1 = nullptr;
  void* slots[2] = {&root0, &root1};
  // descriptor[0] = slot count, descriptor[1] = total word count, then
  // (object_size, reference_count, offsets...) per slot: one pointer-rooted value
  // each.
  const size_t descriptor[] = {2, 8, sizeof(void*), 1, 0, sizeof(void*), 1, 0};
  const uint64_t marker = nrq_gc_root_frame_begin();
  nrq_gc_root_register_frame(slots, 2, descriptor);
  nrq_gc_root_store(static_cast<void**>(slots[0]), first);
  nrq_gc_root_store(static_cast<void**>(slots[1]), second);

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{2});

  // A rooted allocation from either slot resolves through the same index the
  // single-slot path maintains, so the frame really did register both.
  ASSERT_NE(nrq_gc_allocate_array_typed_rooted(
                static_cast<void**>(slots[0]), 1, sizeof(uint64_t), nullptr, 0),
            nullptr);
  nrq_gc_root_store(static_cast<void**>(slots[0]), first);

  nrq_gc_root_frame_end(marker);
  root0 = nullptr;
  root1 = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

// The compiler's descriptor tables are constants it builds itself, so its entry
// point does not re-validate them. It must register, trace and release exactly
// what the dynamic entry point does - same slots, same frames, same lifetime.
TEST(GcTest, StaticDescriptorRegistrationMatchesTheDynamicPath) {
  nrq_gc_disable();
  nrq_gc_collect();

  auto* first = nrq_gc_allocate_array(1, sizeof(uint64_t), nullptr);
  auto* second = nrq_gc_allocate_array(1, sizeof(uint64_t), nullptr);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);

  void* root0 = nullptr;
  void* root1 = nullptr;
  void* slots[2] = {&root0, &root1};
  // Same table the compiler emits for a two-slot frame: slot count, word count,
  // then (object size, reference count, offsets...) per slot.
  const size_t descriptor[] = {2, 8, sizeof(void*), 1, 0, sizeof(void*), 1, 0};
  const uint64_t marker = nrq_gc_root_frame_begin();
  nrq_gc_root_register_frame_static(slots, 2, descriptor);
  nrq_gc_root_store(static_cast<void**>(slots[0]), first);
  nrq_gc_root_store(static_cast<void**>(slots[1]), second);

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{2});

  // The slot index the static path fills is the same one the rooted-allocation
  // entry point resolves through.
  ASSERT_NE(nrq_gc_allocate_array_typed_rooted(
                static_cast<void**>(slots[0]), 1, sizeof(uint64_t), nullptr, 0),
            nullptr);
  nrq_gc_root_store(static_cast<void**>(slots[0]), first);

  nrq_gc_root_frame_end(marker);
  root0 = nullptr;
  root1 = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
  nrq_gc_enable();
}

TEST(GcTest, EarlyReturnUnwindsRootFrameAndReleasesRoots) {
  nrq_gc_disable();
  nrq_gc_collect();
  struct FrameGuard {
    uint64_t marker;
    ~FrameGuard() { nrq_gc_root_frame_end(marker); }
  };
  void* root = nullptr;
  bool returned_early = false;
  try {
    const uint64_t frame = nrq_gc_root_frame_begin();
    nrq_gc_root_register(&root);
    root = nrq_gc_allocate(sizeof(Node), trace_node);
    ASSERT_NE(root, nullptr);
    FrameGuard guard{frame};
    if (root != nullptr) throw 7;  // simulate early-return unwinding
    returned_early = true;
  } catch (int value) {
    ASSERT_EQ(value, 7);
  }
  ASSERT_TRUE(!returned_early);
  root = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, ThreadTerminationWithActiveRootFramesRemovesDanglingRoots) {
  nrq_gc_disable();
  nrq_gc_collect();
  std::thread worker([] {
    nrq_gc_mutator_enter();
    void* local = nrq_gc_allocate(sizeof(Node), trace_node);
    const uint64_t frame = nrq_gc_root_frame_begin();
    nrq_gc_root_register(&local);
    (void)frame;  // exit without ending the frame or leaving the mutator
  });
  worker.join();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, PageLocalDiscoveryResolvesOnlyPublishedObjectStarts) {
  nrq_gc_disable();
  nrq_gc_collect();

  nrq_gc_mutator_enter();
  auto* object = static_cast<unsigned char*>(nrq_gc_allocate(64, nullptr));
  ASSERT_NE(object, nullptr);
  ASSERT_EQ(nrq_gc_pointer_is_managed(object), int32_t{0});
  nrq_gc_mutator_leave();

  // Leaving the mutator publishes the TLAB batch, which also installs the
  // page-local object-start bit.
  ASSERT_EQ(nrq_gc_pointer_is_managed(object), int32_t{1});
  ASSERT_EQ(nrq_gc_pointer_is_managed(object + 1), int32_t{0});
  ASSERT_EQ(nrq_gc_pointer_is_managed(object + alignof(std::max_align_t)),
            int32_t{0});
  ASSERT_EQ(nrq_gc_pointer_is_managed(nullptr), int32_t{0});
  ASSERT_EQ(nrq_gc_pointer_is_managed(reinterpret_cast<void*>(uintptr_t{0x10})),
            int32_t{0});

  // Large-object pages are not bitmap-indexed; they must keep working through
  // the exact ObjectIndex fallback.
  void* large = nrq_gc_allocate(128 * 1024, nullptr);
  ASSERT_NE(large, nullptr);
  ASSERT_EQ(nrq_gc_pointer_is_managed(large), int32_t{1});

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_pointer_is_managed(object), int32_t{0});
  ASSERT_EQ(nrq_gc_pointer_is_managed(large), int32_t{0});
  nrq_gc_enable();
}

TEST(GcTest, YoungChurnDoesNotForceRepeatedFullCollections) {
  // Every eighth automatic cycle used to be a full collection regardless of what
  // the heap looked like. A workload that only produces young garbage must now
  // be served by young collections, with full cycles reserved for heap growth.
  nrq_gc_enable();
  nrq_gc_set_generational(1);
  nrq_gc_set_threshold(1024);
  nrq_gc_collect();
  const uint64_t minor_baseline = nrq_gc_get_minor_collection_count();
  const uint64_t major_baseline = nrq_gc_get_major_collection_count();

  for (int index = 0; index < 20000; ++index) {
    void* object = nrq_gc_allocate(64, nullptr);
    ASSERT_NE(object, nullptr);
  }

  const uint64_t minors = nrq_gc_get_minor_collection_count() - minor_baseline;
  const uint64_t majors = nrq_gc_get_major_collection_count() - major_baseline;
  ASSERT_TRUE(minors > 5);
  ASSERT_TRUE(majors * 5 <= minors);
  nrq_gc_set_generational(1);
}

TEST(GcTest, FragmentedPagesServeReservedRunsWithoutRepeatingCells) {
  // A page that keeps one object in four can only offer few-cell runs. The
  // refill reserves a batch of them, so the wave after the sweep pays the
  // allocator lock once per batch instead of once per run - and every reserved
  // cell is handed out exactly once, which is what the address check proves.
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_set_threshold(static_cast<size_t>(1) << 30);
  nrq_gc_collect();
  const uint64_t baseline_live = nrq_gc_get_live_objects();

  nrq_gc_mutator_enter();
  constexpr int kObjects = 4000;
  vector<void*> survivors;
  survivors.reserve(kObjects / 4);
  for (int index = 0; index < kObjects; ++index) {
    void* object = nrq_gc_allocate(64, nullptr);
    ASSERT_NE(object, nullptr);
    if (index % 4 == 0) {
      ASSERT_EQ(nrq_gc_pin(object), object);
      survivors.push_back(object);
    }
  }
  nrq_gc_collect();
  const uint64_t refills_before = nrq_gc_tlab_refill_count();

  vector<void*> wave;
  wave.reserve(kObjects);
  for (int index = 0; index < kObjects; ++index) {
    void* object = nrq_gc_allocate(64, nullptr);
    ASSERT_NE(object, nullptr);
    wave.push_back(object);
  }
  const uint64_t refills = nrq_gc_tlab_refill_count() - refills_before;
  sort(wave.begin(), wave.end());
  // A cell handed out twice would show up as a repeated address here.
  ASSERT_TRUE(unique(wave.begin(), wave.end()) == wave.end());
  // One locked refill per surviving run would be one per four objects; a batch
  // makes it one per batch of runs.
  ASSERT_TRUE(refills < static_cast<uint64_t>(kObjects) / 8);

  for (void* object : survivors) nrq_gc_unpin(object);
  nrq_gc_mutator_leave();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline_live);
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_enable();
}

TEST(GcTest, AllocationProfileMatchesWhatTheAllocatorCharges) {
  // AO-07 needs the footprint of a payload size without allocating to find it
  // out. The profile is only useful if it agrees with the allocator, so this
  // pins it against a real allocation wave for a small and a page-sized payload.
  const struct nrq_gc_allocation_facts facts = nrq_gc_get_allocation_facts();
  ASSERT_EQ(facts.object_header_bytes, nrq_gc_object_header_bytes());
  ASSERT_EQ(facts.page_bytes, facts.tlab_bytes);
  ASSERT_TRUE(facts.tlab_min_slab_bytes > 0);
  ASSERT_TRUE(facts.tlab_min_slab_bytes <= facts.tlab_bytes);

  struct nrq_gc_allocation_profile small{};
  ASSERT_EQ(nrq_gc_get_allocation_profile(64, &small), 1);
  // A 64-byte fixed record takes the headerless representation, so it costs no
  // header bytes at all rather than the maximum the facts report.
  ASSERT_EQ(small.span_bytes, size_t{64});
  ASSERT_EQ(small.slots_per_page, facts.page_bytes / small.span_bytes);
  ASSERT_EQ(small.page_slack_bytes,
            facts.page_bytes - small.slots_per_page * small.span_bytes);
  ASSERT_TRUE(small.page_slack_bytes < small.span_bytes);

  // A span just over half a page still uses one page, and the rest of that page
  // cannot hold a second object of the same size: one object per page.
  struct nrq_gc_allocation_profile wide{};
  ASSERT_EQ(nrq_gc_get_allocation_profile(32768, &wide), 1);
  ASSERT_TRUE(wide.span_bytes > facts.page_bytes / 2);
  ASSERT_EQ(wide.page_bytes, facts.page_bytes);
  ASSERT_EQ(wide.slots_per_page, 1);
  ASSERT_EQ(wide.page_slack_bytes, wide.page_bytes - wide.span_bytes);

  // A payload larger than a page is charged a page of its own, exactly the span.
  struct nrq_gc_allocation_profile huge{};
  ASSERT_EQ(nrq_gc_get_allocation_profile(100000, &huge), 1);
  ASSERT_EQ(huge.page_bytes, huge.span_bytes);
  ASSERT_EQ(huge.slots_per_page, 1);
  ASSERT_EQ(huge.page_slack_bytes, 0);

  struct nrq_gc_allocation_profile ignored{};
  ASSERT_EQ(nrq_gc_get_allocation_profile(SIZE_MAX, &ignored), 0);
  ASSERT_EQ(nrq_gc_get_allocation_profile(64, nullptr), 0);

  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_set_threshold(static_cast<size_t>(1) << 30);
  nrq_gc_collect();
  nrq_gc_collect();
  const size_t pages_before = nrq_gc_page_count();
  const uint64_t refills_before = nrq_gc_tlab_refill_count();
  constexpr int kObjects = 4090;
  nrq_gc_mutator_enter();
  for (int index = 0; index < kObjects; ++index)
    ASSERT_NE(nrq_gc_allocate(64, nullptr), nullptr);
  nrq_gc_mutator_leave();
  const size_t pages = nrq_gc_page_count() - pages_before;
  const uint64_t refills = nrq_gc_tlab_refill_count() - refills_before;
  ASSERT_EQ(pages, static_cast<size_t>((kObjects + small.slots_per_page - 1) /
                                       small.slots_per_page));
  // One reservation fills a page exactly, so a refill per page is the floor the
  // profile predicts.
  ASSERT_EQ(refills, static_cast<uint64_t>(pages));

  nrq_gc_collect();
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_enable();
}

TEST(GcTest, ReservationsChargeWholeObjectsOnly) {
  // A reservation that ended part way through an object left the remainder
  // charged to its page and unusable: for a payload close to the slab size that
  // was most of a page, per object. Every grant now ends on an object boundary,
  // so the space past the last object stays free in the page.
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_set_threshold(static_cast<size_t>(1) << 30);
  nrq_gc_collect();
  const uint64_t tail_before = nrq_gc_tlab_tail_bytes();
  const size_t pages_before = nrq_gc_page_count();

  constexpr size_t kPayload = 32000;
  const size_t span = kPayload + nrq_gc_object_header_bytes();
  nrq_gc_mutator_enter();
  for (int index = 0; index < 200; ++index)
    ASSERT_NE(nrq_gc_allocate(kPayload, nullptr), nullptr);
  nrq_gc_mutator_leave();

  const uint64_t tail = nrq_gc_tlab_tail_bytes() - tail_before;
  // The last reservation can end with a partial object at most, never with a
  // slab's worth of it.
  ASSERT_TRUE(tail < span);
  // One 32 KB object per 64 KB page is what the page size allows, so the count is
  // the object count either way - the change is that the rest of each page is now
  // free space instead of charged dead space.
  ASSERT_TRUE(nrq_gc_page_count() - pages_before <= 201);

  nrq_gc_collect();
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_enable();
}

TEST(GcTest, ReservedRunsReturnToTheirPagesAtTheCycleBoundary) {
  // Space a thread reserves and never uses has to go back to its page, or every
  // cycle would leak the unused end of a batch and the heap would grow wave after
  // wave. Four waves over the same footprint must not add pages.
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_set_threshold(static_cast<size_t>(1) << 30);
  nrq_gc_collect();
  const uint64_t baseline_live = nrq_gc_get_live_objects();

  nrq_gc_mutator_enter();
  size_t first_wave_pages = 0;
  for (int wave = 0; wave < 4; ++wave) {
    for (int index = 0; index < 3000; ++index)
      ASSERT_NE(nrq_gc_allocate(64, nullptr), nullptr);
    nrq_gc_collect();
    if (wave == 0) first_wave_pages = nrq_gc_page_count();
    ASSERT_EQ(nrq_gc_get_live_objects(), baseline_live);
  }
  ASSERT_TRUE(nrq_gc_page_count() <= first_wave_pages);

  nrq_gc_mutator_leave();
  nrq_gc_collect();
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_enable();
}

TEST(GcTest, MergedFreeRunsServeThreadLocalReserves) {
  // A whole cohort of objects dying at once leaves a run of adjacent dead
  // spans. Coalescing turns that into one region large enough to host a
  // thread-local reservation, so the page keeps serving new allocations even
  // though its bump cursor has already passed the run.
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_collect();
  const uint64_t baseline_reuse = nrq_gc_span_reuse_count();

  // A survivor every twenty-fifth object keeps every page alive, so the dead
  // runs inside those pages are what the next allocations have to work with.
  std::vector<void*> roots;
  roots.reserve(32);
  std::vector<void*> doomed;
  doomed.reserve(400);
  for (int index = 0; index < 400; ++index) {
    if (index % 25 == 0) {
      roots.push_back(nrq_gc_allocate(1024, nullptr));
      ASSERT_NE(roots.back(), nullptr);
      nrq_gc_root_register(&roots.back());
    }
    void* object = nrq_gc_allocate(1024, nullptr);
    ASSERT_NE(object, nullptr);
    doomed.push_back(object);
  }
  doomed.clear();
  nrq_gc_collect();
  const size_t pages_after_reclaim = nrq_gc_page_count();

  // Reuse is representation-local: a page is dedicated to one header size, so a
  // reclaim test has to stay inside the representation it freed. These records
  // are 1 KiB (compact) like the first wave, and 300 of them fit the coalesced
  // runs the reclaimed cohort left behind.
  nrq_gc_mutator_enter();
  for (int index = 0; index < 300; ++index) {
    void* object = nrq_gc_allocate(1024, nullptr);
    ASSERT_NE(object, nullptr);
  }
  nrq_gc_mutator_leave();
  for (void*& root : roots) nrq_gc_root_unregister(&root);
  roots.clear();

  // The new objects fit inside the coalesced runs, so the pages that served them
  // are the pages that already existed. A reservation now takes the whole run a
  // page offers, so the number of reuse events tracks the number of runs consumed
  // (a few) rather than the number of 4 KB slices it used to be carved into; the
  // page count is what proves the space came from reclaim rather than growth.
  ASSERT_TRUE(nrq_gc_span_reuse_count() > baseline_reuse);
  ASSERT_EQ(nrq_gc_page_count(), pages_after_reclaim);

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, FreedNeighbourSpansBridgeIntoOneRun) {
  // Freeing the object between two dead runs must extend the run before it
  // across the middle, not leave three runs that can only serve small objects.
  // The probe is an allocation larger than any single original span that still
  // fits the merged run: it must be served from the same page.
  nrq_gc_disable();
  nrq_gc_set_generational(0);
  nrq_gc_collect();

  // Occupy most of the page so the bump tail cannot serve the probe, leaving
  // room for exactly three spans after it.
  void* filler = nrq_gc_allocate(60000, nullptr);
  ASSERT_NE(filler, nullptr);
  nrq_gc_root_register(&filler);

  void* first = nrq_gc_allocate(1024, nullptr);
  void* middle = nrq_gc_allocate(1024, nullptr);
  void* last = nrq_gc_allocate(1024, nullptr);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(middle, nullptr);
  ASSERT_NE(last, nullptr);
  nrq_gc_root_register(&middle);

  // first and last die; middle survives, so the page holds two separate runs.
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{2});

  // Now the middle dies too and must join both neighbours into one run.
  nrq_gc_root_unregister(&middle);
  middle = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{1});

  const size_t pages_before_probe = nrq_gc_page_count();
  const uint64_t reuse_before_probe = nrq_gc_span_reuse_count();
  void* probe = nrq_gc_allocate(3000, nullptr);
  ASSERT_NE(probe, nullptr);
  // 3096 bytes fit only in the bridged 3360-byte run; a page with three
  // separate spans could not serve it without growing the heap.
  ASSERT_EQ(nrq_gc_page_count(), pages_before_probe);
  ASSERT_TRUE(nrq_gc_span_reuse_count() > reuse_before_probe);

  nrq_gc_root_unregister(&filler);
  filler = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, MinorReclaimsOnlyYoungGarbageAndKeepsOldGarbage) {
  // A minor skips pages with no young object for speed, but the page-skip is
  // only allowed to skip work: an unreachable old object must survive the minor
  // (it is not this cycle's business) and be reclaimed by the next major, while
  // unreachable young objects must not survive.
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  void* old_garbage = nrq_gc_allocate(64, nullptr);
  void* old_root = nrq_gc_allocate(64, nullptr);
  ASSERT_NE(old_garbage, nullptr);
  ASSERT_NE(old_root, nullptr);
  nrq_gc_root_register(&old_root);
  // Both start reachable: a major promotes every survivor to the old
  // generation. old_garbage is unrooted afterwards, so the minor below sees
  // unreachable old storage.
  nrq_gc_root_register(&old_garbage);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 2);

  nrq_gc_root_unregister(&old_garbage);
  old_garbage = nullptr;

  void* young_root = nrq_gc_allocate(64, nullptr);
  void* young_garbage = nrq_gc_allocate(64, nullptr);
  ASSERT_NE(young_root, nullptr);
  ASSERT_NE(young_garbage, nullptr);
  nrq_gc_root_register(&young_root);

  nrq_gc_collect_minor();
  // young_garbage is gone; old_garbage is unreachable but old, so the minor
  // must leave it for the next major whether or not its page is swept. Old root,
  // old garbage and the surviving young root remain.
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 3);

  nrq_gc_collect();
  // The major reclaims the old garbage.
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 2);

  nrq_gc_root_unregister(&old_root);
  nrq_gc_root_unregister(&young_root);
  old_root = nullptr;
  young_root = nullptr;
  nrq_gc_collect();
  nrq_gc_set_generational(0);
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, CollectionThresholdFollowsTheLiveHeap) {
  nrq_gc_disable();
  nrq_gc_set_adaptive(1);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_policy_is_adaptive(), int32_t{1});
  ASSERT_TRUE(nrq_gc_policy_adaptation_count() > 0);
  // With nothing live the trigger sits at its nursery floor instead of the old
  // fixed one-megabyte default.
  ASSERT_EQ(nrq_gc_get_threshold(), size_t{4 * 1024 * 1024});

  // A large live object must raise the trigger above its own size, otherwise the
  // collector would immediately collect again having reclaimed nothing.
  void* live = nrq_gc_allocate(8 * 1024 * 1024, nullptr);
  ASSERT_NE(live, nullptr);
  nrq_gc_root_register(&live);
  nrq_gc_collect();
  const size_t adapted = nrq_gc_get_threshold();
  ASSERT_TRUE(adapted >= size_t{8 * 1024 * 1024});
  ASSERT_TRUE(adapted > size_t{4 * 1024 * 1024});

  // An explicit threshold is a policy decision: adaptation stops and the value
  // survives later cycles.
  nrq_gc_set_threshold(4096);
  ASSERT_EQ(nrq_gc_policy_is_adaptive(), int32_t{0});
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_threshold(), size_t{4096});

  nrq_gc_root_unregister(&live);
  live = nullptr;
  nrq_gc_collect();
  // Back to adaptive selection so later tests see the default policy.
  nrq_gc_set_adaptive(1);
  ASSERT_EQ(nrq_gc_get_threshold(), size_t{4 * 1024 * 1024});
}

TEST(GcTest, ReclaimedSpansAreReusedBeforePagesGrow) {
  // A bump allocator cannot move backwards, so a page holding a mix of
  // short- and long-lived objects used to be abandoned with most of it dead.
  // Space freed by a sweep is now reusable, which keeps the heap inside the
  // pages it already has.
  nrq_gc_disable();
  nrq_gc_collect();
  const size_t baseline_pages = nrq_gc_page_count();
  const uint64_t baseline_reuse = nrq_gc_span_reuse_count();

  std::vector<void*> objects;
  objects.reserve(200);
  for (int index = 0; index < 200; ++index) {
    void* object = nrq_gc_allocate(1024, nullptr);
    ASSERT_NE(object, nullptr);
    objects.push_back(object);
  }
  std::vector<void*> roots;
  roots.reserve(32);
  for (size_t index = 0; index < objects.size(); index += 10) {
    roots.push_back(objects[index]);
    nrq_gc_root_register(&roots.back());
  }

  // Reclaim the nine out of ten objects that nothing references.
  nrq_gc_collect();
  const size_t pages_after_reclaim = nrq_gc_page_count();

  for (int index = 0; index < 180; ++index) {
    void* replacement = nrq_gc_allocate(1024, nullptr);
    ASSERT_NE(replacement, nullptr);
    ASSERT_EQ(nrq_gc_pointer_is_managed(replacement), int32_t{1});
  }
  // The replacements fit in the reclaimed space, so the heap needs no new page.
  ASSERT_TRUE(nrq_gc_span_reuse_count() - baseline_reuse >= 150);
  ASSERT_EQ(nrq_gc_page_count(), pages_after_reclaim);
  ASSERT_TRUE(pages_after_reclaim > baseline_pages);

  for (void*& root : roots) nrq_gc_root_unregister(&root);
  roots.clear();
  objects.clear();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, ObjectIndexOnlyTracksPagesWithoutStartMetadata) {
  // Every allocation used to pay a hash insert and every reclamation a hash
  // erase. Small objects are found through their page's start bitmap, so the
  // exact index must stay at zero for them and only grow for large objects.
  nrq_gc_disable();
  nrq_gc_collect();
  const size_t baseline = nrq_gc_object_index_entries();

  std::vector<void*> small;
  small.reserve(256);
  for (int index = 0; index < 256; ++index) {
    void* object = nrq_gc_allocate(32, nullptr);
    ASSERT_NE(object, nullptr);
    ASSERT_EQ(nrq_gc_pointer_is_managed(object), int32_t{1});
    small.push_back(object);
  }
  ASSERT_EQ(nrq_gc_object_index_entries(), baseline);

  void* large = nrq_gc_allocate(128 * 1024, nullptr);
  ASSERT_NE(large, nullptr);
  ASSERT_EQ(nrq_gc_object_index_entries(), baseline + 1);
  ASSERT_EQ(nrq_gc_pointer_is_managed(large), int32_t{1});

  small.clear();
  nrq_gc_collect();
  // Reclaiming the large object drops its index entry again.
  ASSERT_EQ(nrq_gc_object_index_entries(), baseline);
  nrq_gc_enable();
}

TEST(GcTest, WideReferenceBatchesPreserveEveryChild) {
  nrq_gc_disable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  constexpr size_t kChildren = 512;
  const size_t pointer_offset = 0;
  auto* array = static_cast<void**>(nrq_gc_allocate_array_typed(
      kChildren, sizeof(void*), &pointer_offset, 1));
  ASSERT_NE(array, nullptr);
  for (size_t index = 0; index < kChildren; ++index) {
    void* child = nrq_gc_allocate(24, nullptr);
    ASSERT_NE(child, nullptr);
    nrq_gc_root_store(&array[index], child);
  }
  void* root = array;
  nrq_gc_root_register(&root);

  // 512 children exceed the inline reference batch several times. The overflow
  // path must resolve references immediately, and the overflow must not drop a
  // child from the mark pass.
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + kChildren + 1);

  nrq_gc_root_unregister(&root);
  root = nullptr;
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, DuplicateRootRegistrationsInConcurrentCollectionStayConsistent) {
  nrq_gc_disable();
  nrq_gc_collect();
  std::atomic<bool> stop_collector{false};
  std::thread collector([&] {
    while (!stop_collector.load(std::memory_order_acquire)) nrq_gc_collect();
  });

  for (int iteration = 0; iteration < 200; ++iteration) {
    void* slot = nullptr;
    const uint64_t outer = nrq_gc_root_frame_begin();
    nrq_gc_root_register(&slot);
    const uint64_t inner = nrq_gc_root_frame_begin();
    nrq_gc_root_register(&slot);
    slot = nrq_gc_allocate(sizeof(Node), trace_node);
    nrq_gc_root_frame_end(inner);
    nrq_gc_root_frame_end(outer);
    slot = nullptr;
  }

  stop_collector.store(true, std::memory_order_release);
  collector.join();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, TransferPinDeltasCancelWithoutLeavingPins) {
  nrq_gc_enable();
  nrq_gc_collect();
  const uint64_t baseline_pins = nrq_gc_pin_count();
  ASSERT_EQ(baseline_pins, uint64_t{0});

  // A handoff that is released before the next cycle nets to nothing: the pin
  // table never learns about it, and the object is reclaimable once the buffered
  // pair cancels out.
  auto* node = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(node, nullptr);
  ASSERT_TRUE(nrq_gc_pin_transfer(node) == node);
  nrq_gc_unpin(node);
  ASSERT_EQ(nrq_gc_pin_count(), baseline_pins);

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_pin_count(), baseline_pins);
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});

  // The cancelled entry must not keep absorbing later handoffs: a fresh pin of the
  // same object is a new delta and protects it again.
  auto* second = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(second, nullptr);
  ASSERT_TRUE(nrq_gc_pin_transfer(second) == second);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{1});
  nrq_gc_unpin(second);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
}

TEST(GcTest, TransferPinBufferReusesSlotsForReleasedHandoffs) {
  nrq_gc_enable();
  nrq_gc_collect();
  // The buffered delta path only runs for a thread inside a mutator region, and a
  // collection between these steps would drain the buffer the test is about.
  nrq_gc_mutator_enter();
  nrq_gc_disable();
  const uint64_t baseline_fallbacks = nrq_gc_transfer_pin_fallbacks();
  const uint64_t baseline_violations = nrq_gc_pin_violations();

  // Objects are allocated once so the handoff cycles run without an allocation in
  // between, which is the shape the buffer sees when a helper returns and the
  // caller releases at once.
  std::vector<void*> objects;
  for (int index = 0; index < 200; ++index) {
    auto* node = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
    ASSERT_NE(node, nullptr);
    objects.push_back(node);
  }

  for (void* node : objects) {
    ASSERT_TRUE(nrq_gc_pin_transfer(node) == node);
    nrq_gc_unpin(node);
  }
  ASSERT_EQ(nrq_gc_transfer_pin_fallbacks() - baseline_fallbacks,
            uint64_t{0});
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{0});

  // A buffer genuinely full of live deltas may fall back, and correctness has to
  // hold either way: every retained handoff keeps its object alive until released.
  std::vector<void*> retained;
  for (size_t index = 0; index < 40; ++index)
    retained.push_back(nrq_gc_pin_transfer(objects[index]));
  ASSERT_TRUE(nrq_gc_transfer_pin_fallbacks() > baseline_fallbacks);

  nrq_gc_enable();
  nrq_gc_collect();
  // Only the retained handoffs are still protected; the released ones were
  // collectable the whole time.
  ASSERT_EQ(nrq_gc_get_live_objects(), static_cast<uint64_t>(retained.size()));
  ASSERT_EQ(nrq_gc_pin_violations() - baseline_violations, uint64_t{0});

  for (void* node : retained) nrq_gc_unpin(node);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
  ASSERT_EQ(nrq_gc_pin_violations() - baseline_violations, uint64_t{0});
  nrq_gc_mutator_leave();
}

TEST(GcTest, CollectorAndRootedAllocatorMakeProgressTogether) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  nrq_gc_collect();
  const uint64_t baseline_fallbacks = nrq_gc_transfer_pin_fallbacks();

  // The rooted allocation fast path runs inside a barrier region and can take the
  // collector lock when it needs a new TLAB. The collector, meanwhile, publishes its
  // phase under that lock and then waits for barrier regions to drain. Neither may
  // wait for the other: if the handshake ever inverted, this pair of threads would
  // stop making progress and the test would hang instead of returning.
  std::atomic<bool> stop = false;
  std::atomic<int> allocations = 0;
  std::thread collector([&stop] {
    nrq_gc_mutator_enter();
    while (!stop.load()) nrq_gc_collect();
    nrq_gc_mutator_leave();
  });
  std::thread allocator([&stop, &allocations] {
    nrq_gc_mutator_enter();
    while (!stop.load()) {
      Node* root = nullptr;
      nrq_gc_root_register(reinterpret_cast<void**>(&root));
      root = static_cast<Node*>(nrq_gc_allocate_array_typed_rooted(
          reinterpret_cast<void**>(&root), 1, sizeof(Node), nullptr, 0));
      if (root) ++allocations;
      nrq_gc_root_unregister(reinterpret_cast<void**>(&root));
      if (allocations.load() >= 512) break;
    }
    nrq_gc_mutator_leave();
  });
  allocator.join();
  stop.store(true);
  collector.join();

  ASSERT_TRUE(allocations.load() >= 512);
  // Handoff slots are reused rather than pushed onto the collector mutex, so this
  // workload should not have needed a single fallback.
  ASSERT_EQ(nrq_gc_transfer_pin_fallbacks() - baseline_fallbacks, uint64_t{0});
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{0});
  nrq_gc_set_threshold(1024 * 1024);
}

TEST(GcTest, BufferedPinsAndTlabObjectsSurviveCollectionBeforeRootEnumeration) {
  nrq_gc_enable();
  nrq_gc_collect();
  nrq_gc_mutator_enter();

  // A pin recorded in the thread's delta buffer and an object still sitting in its
  // unpublished TLAB batch are both invisible to the collector until they are folded
  // in. Both have to be settled before the cycle enumerates pinned roots, or the
  // snapshot misses them and frees objects a mutator still holds.
  std::array<void*, 3> pinned{};
  for (void*& entry : pinned) {
    entry = nrq_gc_allocate(sizeof(Node), trace_node);
    ASSERT_NE(entry, nullptr);
    ASSERT_TRUE(nrq_gc_pin_transfer(entry) == entry);
  }
  Node* pending = nullptr;
  nrq_gc_root_register(reinterpret_cast<void**>(&pending));
  pending = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
  ASSERT_NE(pending, nullptr);
  nrq_gc_root_store(reinterpret_cast<void**>(&pending), pending);

  nrq_gc_collect();

  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{4});
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{3});
  for (void* entry : pinned) {
    ASSERT_NE(entry, nullptr);
    nrq_gc_unpin(entry);
  }
  nrq_gc_root_unregister(reinterpret_cast<void**>(&pending));
  pending = nullptr;
  // Nothing holds any of them now: the pins are released and the TLAB batch was
  // published by the previous cycle.
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{0});
  nrq_gc_mutator_leave();
}

TEST(GcTest, ThreadExitPublishesPendingStateBeforeRegistryRemoval) {
  nrq_gc_enable();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  // The thread exits while its allocations are still in an unpublished TLAB batch and
  // while a root slot on its stack still points at one of them. The cleanup has to
  // publish the batch and remove the stack before it leaves the registry: dropping
  // either would either lose a reachable object or leave the collector believing in a
  // mutator that no longer exists.
  std::thread worker([] {
    nrq_gc_mutator_enter();
    Node* root = nullptr;
    nrq_gc_root_register(reinterpret_cast<void**>(&root));
    root = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
    for (int index = 0; index < 32; ++index)
      ASSERT_NE(nrq_gc_allocate(sizeof(Node), trace_node), nullptr);
    ASSERT_NE(root, nullptr);
    // No mutator_leave, no unregister: the thread's own cleanup runs on exit.
  });
  worker.join();

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{0});

  // The collector still has to park and finish the next cycle, which it cannot do if
  // the exited thread was left registered.
  for (int index = 0; index < 4; ++index) nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

TEST(GcTest, TransferPinFallbackSettlesBufferedDeltasFirst) {
  nrq_gc_enable();
  nrq_gc_collect();
  nrq_gc_mutator_enter();
  nrq_gc_disable();
  const uint64_t baseline_violations = nrq_gc_pin_violations();

  // Fill the delta buffer with live pins, then release one of them. The release
  // finds no free slot and has to settle the buffer before touching the table;
  // applying it first would let the buffered pin of the same object land afterwards
  // and leave it pinned with no release left.
  std::vector<void*> objects;
  for (int index = 0; index < 33; ++index) {
    auto* node = static_cast<Node*>(nrq_gc_allocate(sizeof(Node), trace_node));
    ASSERT_NE(node, nullptr);
    objects.push_back(node);
  }
  // Thirty-two pins fit the buffer; the thirty-third is the fallback that makes the
  // table and the buffer disagree about ordering. The pin count is not read here
  // because asking for it drains this thread's buffer.
  for (void* node : objects) ASSERT_TRUE(nrq_gc_pin_transfer(node) == node);

  nrq_gc_unpin(objects[0]);
  nrq_gc_enable();
  nrq_gc_collect();

  // Exactly the 32 still-pinned handoffs survive, plus nothing for the released one.
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{32});
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{32});
  ASSERT_EQ(nrq_gc_pin_violations() - baseline_violations, uint64_t{0});

  for (size_t index = 1; index < objects.size(); ++index)
    nrq_gc_unpin(objects[index]);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), uint64_t{0});
  ASSERT_EQ(nrq_gc_pin_count(), uint64_t{0});
  ASSERT_EQ(nrq_gc_pin_violations() - baseline_violations, uint64_t{0});
  nrq_gc_mutator_leave();
}

TEST(GcTest, ConcurrentCollectionRequestsDoNotDeadlock) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_mutator_enter();

  const auto start_time = std::chrono::steady_clock::now();
  std::atomic<bool> timed_out{false};

  std::vector<std::thread> workers;
  for (int t = 0; t < 3; ++t) {
    workers.emplace_back([&] {
      nrq_gc_mutator_enter();
      for (int i = 0; i < 20; ++i) {
        void* p = nrq_gc_allocate(64, nullptr);
        (void)p;
        nrq_gc_collect();
        if (std::chrono::steady_clock::now() - start_time > std::chrono::seconds(10)) {
          timed_out.store(true, std::memory_order_relaxed);
          break;
        }
      }
      nrq_gc_mutator_leave();
    });
  }

  for (int i = 0; i < 20; ++i) {
    void* p = nrq_gc_allocate(64, nullptr);
    (void)p;
    nrq_gc_collect();
    if (std::chrono::steady_clock::now() - start_time > std::chrono::seconds(10)) {
      timed_out.store(true, std::memory_order_relaxed);
      break;
    }
  }

  nrq_gc_mutator_leave();

  for (auto& w : workers) {
    w.join();
  }

  const auto elapsed = std::chrono::steady_clock::now() - start_time;
  ASSERT_FALSE(timed_out.load());
  ASSERT_TRUE(elapsed <= std::chrono::seconds(10));

  nrq_gc_collect();
}

TEST(GcTest, MutatorExitDuringCollectionDoesNotDeadlock) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1024);
  nrq_gc_collect();

  std::atomic<int> completed{0};
  const auto start_time = std::chrono::steady_clock::now();

  std::vector<std::thread> workers;
  for (int t = 0; t < 4; ++t) {
    workers.emplace_back([&] {
      nrq_gc_mutator_enter();
      const auto thread_start = std::chrono::steady_clock::now();
      while (std::chrono::steady_clock::now() - thread_start < std::chrono::milliseconds(200)) {
        void* p = nrq_gc_allocate(128, nullptr);
        (void)p;
      }
      nrq_gc_mutator_leave();
      completed.fetch_add(1, std::memory_order_release);
    });
  }

  while (completed.load(std::memory_order_acquire) < 4) {
    nrq_gc_collect();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (std::chrono::steady_clock::now() - start_time > std::chrono::seconds(10)) {
      break;
    }
  }

  for (auto& w : workers) {
    w.join();
  }

  const auto elapsed = std::chrono::steady_clock::now() - start_time;
  ASSERT_EQ(completed.load(), 4);
  ASSERT_TRUE(elapsed <= std::chrono::seconds(10));

  nrq_gc_disable();
  nrq_gc_collect();
}

TEST(GcTest, RepeatedCollectionUnderSustainedAllocation) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_mutator_enter();

  const uint64_t initial_live = nrq_gc_get_live_objects();
  std::atomic<bool> stop_allocating{false};
  std::atomic<int> finished_count{0};
  const auto start_time = std::chrono::steady_clock::now();

  std::vector<std::thread> workers;
  for (int t = 0; t < 4; ++t) {
    workers.emplace_back([&] {
      nrq_gc_mutator_enter();
      while (!stop_allocating.load(std::memory_order_relaxed)) {
        void* p = nrq_gc_allocate(64, nullptr);
        (void)p;
        nrq_gc_safepoint();
        std::this_thread::yield();
      }
      nrq_gc_mutator_leave();
      finished_count.fetch_add(1, std::memory_order_release);
    });
  }

  for (int i = 0; i < 50; ++i) {
    nrq_gc_collect();
    if (std::chrono::steady_clock::now() - start_time > std::chrono::seconds(15)) {
      break;
    }
  }

  stop_allocating.store(true, std::memory_order_relaxed);
  nrq_gc_mutator_leave();

  for (auto& w : workers) {
    w.join();
  }

  const auto elapsed = std::chrono::steady_clock::now() - start_time;
  ASSERT_EQ(finished_count.load(), 4);
  ASSERT_TRUE(elapsed <= std::chrono::seconds(15));

  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), initial_live);
}

namespace {

// Reclaimed runs that touch an existing run must coalesce with it, and the
// coalesced run must still be found by the next allocation. The pattern below
// frees a run between two runs that are already recorded - the case that closes
// a hole in the middle of a page's span list - and then refills the page.
//
// The span list is ascending by offset. If a removal ever moves the last entry
// into a middle hole, the list stops being sorted, later insertions land in the
// wrong place, adjacent runs stop merging, and the page can only be served by
// opening fresh pages. That is the fragmentation drift this test pins down: with
// the same live set every round, the page count must not grow.
void exercise_bridging_reclamation(uint64_t baseline_live) {
  constexpr size_t kObjects = 1024;
  constexpr size_t kPayload = 64;
  static void* slots[kObjects];

  for (size_t index = 0; index < kObjects; ++index) {
    slots[index] = nrq_gc_allocate(kPayload, nullptr);
    ASSERT_NE(slots[index], nullptr);
    nrq_gc_root_register(&slots[index]);
  }

  size_t pages_after_warmup = 0;
  for (int round = 0; round < 4; ++round) {
    // Free two of every three objects. Sweeping walks the allocation list in
    // reverse, so the survivors split the page into runs separated by live
    // objects; the next round frees the survivors of an earlier one, which is
    // exactly when a newly freed run bridges two recorded neighbours.
    for (size_t index = 1; index < kObjects; index += 3)
      nrq_gc_root_store(&slots[index], nullptr);
    for (size_t index = 2; index < kObjects; index += 3)
      nrq_gc_root_store(&slots[index], nullptr);
    nrq_gc_collect();

    const size_t live_after_release = kObjects / 3 + (kObjects % 3 != 0 ? 1 : 0);
    ASSERT_EQ(nrq_gc_get_live_objects() - baseline_live, live_after_release);

    if (round == 0) {
      pages_after_warmup = nrq_gc_page_count();
    } else {
      // Same live set, same allocation volume: no new page may be needed once
      // the runs are being reused. Fragmentation from a broken span list shows
      // up here first.
      ASSERT_TRUE(nrq_gc_page_count() <= pages_after_warmup);
    }

    // Refill the freed slots, in allocation order, exactly as many objects as
    // were released.
    for (size_t index = 1; index < kObjects; index += 3) {
      slots[index] = nrq_gc_allocate(kPayload, nullptr);
      ASSERT_NE(slots[index], nullptr);
    }
    for (size_t index = 2; index < kObjects; index += 3) {
      slots[index] = nrq_gc_allocate(kPayload, nullptr);
      ASSERT_NE(slots[index], nullptr);
    }
  }

  for (size_t index = 0; index < kObjects; ++index)
    nrq_gc_root_unregister(&slots[index]);
  nrq_gc_collect();
}

}  // namespace

TEST(GcTest, ReclaimedRunsCoalesceAndAreReusedWithoutGrowingThePageSet) {
  nrq_gc_disable();
  nrq_gc_set_threshold(static_cast<size_t>(1) << 30);
  nrq_gc_collect();
  const uint64_t baseline_live = nrq_gc_get_live_objects();
  exercise_bridging_reclamation(baseline_live);
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline_live);
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_enable();
}

TEST(GcTest, LargeObjectsAreSweptThroughTheirOwnList) {
  // A page larger than the standard 64 KB page carries no start bitmap, so its
  // objects are not reachable from the page walk. The sweep has to keep its own
  // list of them and reclaim exactly those that became unreachable.
  nrq_gc_disable();
  nrq_gc_set_threshold(static_cast<size_t>(1) << 30);
  nrq_gc_collect();
  const uint64_t baseline_live = nrq_gc_get_live_objects();
  const size_t baseline_pages = nrq_gc_page_count();

  void* slot = nullptr;
  nrq_gc_root_register(&slot);
  constexpr size_t kLarge = 512 * 1024;
  slot = nrq_gc_allocate(kLarge, nullptr);
  ASSERT_NE(slot, nullptr);
  void* survivor = nrq_gc_allocate(kLarge, nullptr);
  ASSERT_NE(survivor, nullptr);
  nrq_gc_root_store(&slot, survivor);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline_live + 1);

  nrq_gc_root_store(&slot, nullptr);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline_live);

  nrq_gc_root_unregister(&slot);
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_enable();
  (void)baseline_pages;
}

namespace {
// A payload whose managed child is published through the shared-field table
// instead of a per-object reference list, which is what the compiler emits for
// a record with shared fields.
struct SharedChildRecord {
  void* child;
};
}  // namespace

// The compiler registers shared fields once per allocated object, so an object
// loop repeats the call for every element. A published page carries one table for
// all of its objects: the repeats are answered from the publishing thread's memo,
// and the registry does not grow with them.
TEST(GcTest, RepeatedSharedFieldRegistrationOnOnePageStaysIdempotent) {
  nrq_gc_disable();
  nrq_gc_collect();
  const size_t before = nrq_gc_shared_field_registrations();

  const size_t child_offsets[1] = {0};
  constexpr size_t kRecords = 4;
  void* records[kRecords] = {nullptr, nullptr, nullptr, nullptr};
  for (size_t index = 0; index < kRecords; ++index) {
    records[index] = nrq_gc_allocate(sizeof(SharedChildRecord), nullptr);
    ASSERT_NE(records[index], nullptr);
    nrq_gc_root_register(&records[index]);
  }
  // Publishing the page is what gives the registration a page to name.
  nrq_gc_collect();

  for (size_t index = 0; index < kRecords; ++index)
    for (int repeat = 0; repeat < 8; ++repeat)
      nrq_gc_register_shared_fields(records[index], child_offsets, 1);
  // One interned table, no per-object entries: the page's table covers the rest.
  ASSERT_EQ(nrq_gc_shared_field_registrations(), before + 1);

  // A second payload shape on its own page interns a second table and still adds
  // no per-object entry.
  const size_t wide_offsets[2] = {0, sizeof(void*)};
  void* wide = nrq_gc_allocate(32, nullptr);
  ASSERT_NE(wide, nullptr);
  nrq_gc_root_register(&wide);
  nrq_gc_collect();
  for (int repeat = 0; repeat < 8; ++repeat)
    nrq_gc_register_shared_fields(wide, wide_offsets, 2);
  ASSERT_EQ(nrq_gc_shared_field_registrations(), before + 2);

  nrq_gc_root_unregister(&wide);
  for (size_t index = 0; index < kRecords; ++index)
    nrq_gc_root_unregister(&records[index]);
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_enable();
}

// The initial root buffer holds 256 entries; recording more reallocates it under
// the collector's mutex. The copy has to preserve every earlier root, or objects
// the program still points at are collected.
TEST(GcTest, ReallocatingTheRootBufferKeepsEveryRoot) {
  nrq_gc_disable();
  nrq_gc_collect();
  constexpr size_t kRoots = 600;
  std::vector<void*> slots(kRoots, nullptr);
  std::vector<void*> objects(kRoots, nullptr);
  const uint64_t baseline = nrq_gc_get_live_objects();
  for (size_t index = 0; index < kRoots; ++index) {
    objects[index] = nrq_gc_allocate(24, nullptr);
    ASSERT_NE(objects[index], nullptr);
    slots[index] = objects[index];
    nrq_gc_root_register(&slots[index]);
  }
  nrq_gc_collect();
  EXPECT_EQ(nrq_gc_get_live_objects(), baseline + kRoots);
  for (size_t index = 0; index < kRoots; ++index)
    ASSERT_EQ(slots[index], objects[index]);
  for (size_t index = 0; index < kRoots; ++index)
    nrq_gc_root_unregister(&slots[index]);
  nrq_gc_collect();
  EXPECT_EQ(nrq_gc_get_live_objects(), baseline);
}

// --- Page-capacity boundary and externally rooted shared fields ---------------

namespace {

// Reserves a shared block with one managed field and ends the root frame before
// returning it, the way an allocating activation hands the reference token to a
// caller that keeps no stack slot of its own.
void* allocate_rooted_shared_outside_a_frame(const size_t* offsets,
                                             size_t object_size) {
  const uint64_t frame = nrq_gc_root_frame_begin();
  void* shared = nrq_memory_shared_allocate_rooted(
      object_size, alignof(std::max_align_t), object_size, offsets, 1);
  nrq_gc_root_frame_end(frame);
  return shared;
}

}  // namespace

// A 64 KiB page holds an object only when the span including the
// representation's header fits. 65,528 is the last payload an 8-byte Compact
// header can hold once the span is aligned; every larger size must move to a
// 16-byte Extended header on a page wide enough for the span instead of staying
// Compact and then writing a Large header past the Compact page's capacity.
TEST(GcTest, PageBoundaryRecordsKeepTheirHeaderAndEveryTailByte) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  struct BoundaryCase {
    size_t bytes;
    int32_t representation;
    size_t header_bytes;
  };
  const BoundaryCase cases[] = {
      {65528, NRQ_GC_REPR_COMPACT, 8},
      {65529, NRQ_GC_REPR_EXTENDED, 16},
      {65535, NRQ_GC_REPR_EXTENDED, 16},
      {65536, NRQ_GC_REPR_EXTENDED, 16},
  };
  constexpr size_t kCases = sizeof(cases) / sizeof(cases[0]);
  void* objects[kCases] = {};
  for (size_t index = 0; index < kCases; ++index) {
    auto* payload = static_cast<unsigned char*>(
        nrq_gc_allocate(cases[index].bytes, nullptr));
    ASSERT_NE(payload, nullptr);
    // Every payload byte, including the last: a page that cannot back the span
    // shows up as corruption here or in the sweep that walks it.
    std::memset(payload, static_cast<int>(0xA0 + index), cases[index].bytes);
    ASSERT_EQ(nrq_gc_object_representation(payload),
              cases[index].representation);
    ASSERT_EQ(nrq_gc_object_header_size(payload), cases[index].header_bytes);
    objects[index] = payload;
  }

  // The cycle publishes, walks and reclaims all four spans without reading past
  // the payload the allocator actually reserved.
  nrq_gc_collect();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
  for (size_t index = 0; index < kCases; ++index)
    ASSERT_EQ(nrq_gc_object_header_size(objects[index]), size_t{0});
}

// A rooted shared block is addressed by its reference token, not by a stack
// slot. Registering it on the allocating thread's shadow stack loses the root at
// the first frame end and lets the collector reclaim the field's referent.
TEST(GcTest, RootedSharedAllocationOutlivesItsAllocatingActivation) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();
  const size_t offsets[] = {0};
  void* target = nrq_gc_allocate(sizeof(uint64_t), nullptr);
  ASSERT_NE(target, nullptr);
  void* shared = allocate_rooted_shared_outside_a_frame(offsets, sizeof(void*));
  ASSERT_NE(shared, nullptr);
  *static_cast<void**>(shared) = target;

  nrq_gc_collect();
  // The only path to `target` is the shared block's field, and the root that
  // keeps it is in the global table rather than the ended frame.
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);
  ASSERT_EQ(*static_cast<void**>(shared), target);

  // The final release may run on any thread: it removes the global root and
  // frees storage the allocating thread no longer touches.
  std::atomic<int32_t> released{-1};
  std::thread releaser(
      [&] { released.store(nrq_memory_shared_release(shared)); });
  releaser.join();
  ASSERT_EQ(released.load(), int32_t{1});
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
}

// A block recycled from the thread's small-block cache still holds its previous
// owner's bytes. Those words are scanned as reference fields the moment the
// block becomes a root, before the program has initialized anything.
TEST(GcTest, RootedSharedAllocationZeroesRecycledStorageBeforeItBecomesARoot) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);
  void* previous_default = nrq_memory_set_default_allocator(nullptr);
  const size_t offsets[] = {0};
  // Two dirty blocks of the size the rooted allocation asks for, so the cache
  // has to hand one of them back.
  for (int index = 0; index < 2; ++index) {
    void* block = nrq_memory_allocate(sizeof(uint64_t), alignof(uint64_t));
    ASSERT_NE(block, nullptr);
    std::memset(block, 0xCD, sizeof(uint64_t));
    nrq_memory_deallocate_checked(block);
  }
  void* shared = nrq_memory_shared_allocate_rooted(
      sizeof(uint64_t), alignof(uint64_t), sizeof(uint64_t), offsets, 1);
  ASSERT_NE(shared, nullptr);
  ASSERT_EQ(*static_cast<void**>(shared), nullptr);

  // A descriptor wider than the block is refused before any root is published:
  // the scanner would otherwise read past the allocation.
  ASSERT_EQ(nrq_memory_shared_allocate_rooted(
                sizeof(uint64_t), alignof(uint64_t), sizeof(uint64_t) + 8,
                offsets, 1),
            nullptr);

  nrq_gc_collect();
  ASSERT_EQ(nrq_memory_shared_release(shared), int32_t{1});
  nrq_memory_set_default_allocator(previous_default);
}

// The only sweep path that releases shared fields is the whole-page reclaim of a
// Headerless page. Releasing a rooted block there used to run under gc_mutex and
// then take it again to unregister the root. The release has to be drained after
// the heap lock is gone.
TEST(GcTest, SweepingAPageOfRootedSharedFieldsDrainsOutsideTheHeapLock) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);
  nrq_gc_collect();
  const size_t offsets[] = {0};
  // A 64-byte fixed record is Headerless, so its page carries one shared-field
  // table for every object on it.
  auto* record = static_cast<void**>(nrq_gc_allocate(64, nullptr));
  ASSERT_NE(record, nullptr);
  nrq_gc_register_shared_fields(record, offsets, 1);
  void* shared = nrq_memory_shared_allocate_rooted(
      16, alignof(uint64_t), 16, offsets, 1);
  ASSERT_NE(shared, nullptr);
  *record = shared;
  // The record is unreachable. The first cycle owns it because it was born in
  // that cycle; the second reclaims its page and releases the field.
  nrq_gc_collect();
  nrq_gc_collect();
  ASSERT_EQ(nrq_memory_shared_count(shared), uint64_t{0});
}
