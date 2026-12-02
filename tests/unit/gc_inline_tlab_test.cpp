// Tests for Upgrade Upsilon (inline TLAB fast path) and Upgrade Phi
// (compact single-element arrays). Covers H0/H8/H16 representations, TLAB
// refill & exhaustion, recycled-page zeroing, alignment, collection triggers,
// TLAB retirement on mutator leave, debug event gate parity, and concurrency.

#include "test_harness.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

#include "nirqoba/runtime/alloc_hint.h"
#include "nirqoba/runtime/allocator.h"
#include "nirqoba/runtime/gc.h"
#include "nirqoba/runtime/gc_debug.h"
#include "nirqoba/runtime/gc_inline.h"

namespace {

constexpr uint32_t kArrayCompactPlan =
    NRQ_ALLOC_PLAN_ARRAY | NRQ_ALLOC_PLAN_REPEATED |
    NRQ_ALLOC_PLAN_REPR_BITS(NRQ_ALLOC_REPR_COMPACT);
constexpr uint32_t kArrayExtendedPlan =
    NRQ_ALLOC_PLAN_ARRAY | NRQ_ALLOC_PLAN_REPEATED |
    NRQ_ALLOC_PLAN_REPR_BITS(NRQ_ALLOC_REPR_EXTENDED);

size_t align_span(size_t header_bytes, size_t payload_bytes) {
  const size_t raw = header_bytes + payload_bytes;
  return (raw + NRQ_GC_INLINE_SPAN_ALIGNMENT - 1) &
         ~size_t{NRQ_GC_INLINE_SPAN_ALIGNMENT - 1};
}

struct TreeNode24 {
  void* left;
  void* right;
  uint64_t value;
};
static_assert(sizeof(TreeNode24) == 24);

void* allocate_h8_with_fallback(void** root_slot, size_t payload_bytes,
                                const size_t* ref_offsets, size_t ref_count,
                                void** site_cache, uint32_t& site_id,
                                size_t& fast_hits, size_t& slow_hits) {
  const size_t span = align_span(8, payload_bytes);
  if (site_id != 0) {
    if (void* fast = nrq_gc_inline_try_allocate_h8(site_id, payload_bytes, span,
                                                   root_slot)) {
      ++fast_hits;
      return fast;
    }
  }
  ++slow_hits;
  void* slow = nrq_gc_allocate_array_planned(root_slot, 1, payload_bytes,
                                             ref_offsets, ref_count, site_cache,
                                             kArrayCompactPlan);
  if (slow && site_id == 0 && *site_cache) {
    site_id = nrq_gc_layout_id(
        static_cast<const nrq_object_layout*>(*site_cache));
  }
  return slow;
}

void* allocate_h16_with_fallback(void** root_slot, uint32_t count,
                                 size_t element_size,
                                 const size_t* ref_offsets, size_t ref_count,
                                 void** site_cache, uint32_t& site_id,
                                 size_t& fast_hits, size_t& slow_hits) {
  const size_t payload_bytes = static_cast<size_t>(count) * element_size;
  const size_t span = align_span(16, payload_bytes);
  if (site_id != 0) {
    if (void* fast = nrq_gc_inline_try_allocate_h16(
            site_id, count, payload_bytes, span, root_slot)) {
      ++fast_hits;
      return fast;
    }
  }
  ++slow_hits;
  void* slow = nrq_gc_allocate_array_planned(root_slot, count, element_size,
                                             ref_offsets, ref_count, site_cache,
                                             kArrayExtendedPlan);
  if (slow && site_id == 0 && *site_cache) {
    site_id = nrq_gc_layout_id(
        static_cast<const nrq_object_layout*>(*site_cache));
  }
  return slow;
}

}  // namespace

TEST(GcInlineTlabTest, SupportsH0H8H16InlineRepresentations) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();

  nrq_gc_mutator_enter();
  void* root_h0 = nullptr;
  void* root_h8 = nullptr;
  void* root_h16 = nullptr;
  nrq_gc_root_register(&root_h0);
  nrq_gc_root_register(&root_h8);
  nrq_gc_root_register(&root_h16);

  // H0 fixed record (64 bytes <= 256).
  void* h0_cache = nullptr;
  void* first_h0 =
      nrq_gc_allocate_planned(&root_h0, 64, nullptr, 0, &h0_cache, 0);
  ASSERT_NE(first_h0, nullptr);
  ASSERT_NE(h0_cache, nullptr);
  const size_t h0_slot = align_span(0, 64);
  void* fast_h0 =
      nrq_gc_inline_try_allocate_h0(h0_cache, 64, h0_slot, &root_h0);
  ASSERT_NE(fast_h0, nullptr);
  ASSERT_EQ(root_h0, fast_h0);
  // While still inside the TLAB, pending objects are invisible to the collector.
  ASSERT_EQ(nrq_gc_object_representation(fast_h0),
            static_cast<int32_t>(NRQ_GC_REPR_AUTO));
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_object_representation(fast_h0),
            static_cast<int32_t>(NRQ_GC_REPR_HEADERLESS));
  ASSERT_EQ(nrq_gc_object_header_size(fast_h0), size_t{0});

  // H8 compact 1-element array with managed references.
  const size_t tree_refs[2] = {0, sizeof(void*)};
  void* h8_cache = nullptr;
  uint32_t h8_id = 0;
  size_t h8_fast = 0;
  size_t h8_slow = 0;
  void* first_h8 = allocate_h8_with_fallback(
      &root_h8, sizeof(TreeNode24), tree_refs, 2, &h8_cache, h8_id, h8_fast,
      h8_slow);
  ASSERT_NE(first_h8, nullptr);
  ASSERT_NE(h8_id, uint32_t{0});
  void* fast_h8 = allocate_h8_with_fallback(
      &root_h8, sizeof(TreeNode24), tree_refs, 2, &h8_cache, h8_id, h8_fast,
      h8_slow);
  ASSERT_NE(fast_h8, nullptr);
  ASSERT_EQ(h8_fast, size_t{1});
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_object_representation(fast_h8),
            static_cast<int32_t>(NRQ_GC_REPR_COMPACT));
  ASSERT_EQ(nrq_gc_object_header_size(fast_h8), size_t{8});
  const nrq_object_layout* h8_layout = nrq_gc_object_layout(fast_h8);
  ASSERT_NE(h8_layout, nullptr);
  ASSERT_TRUE((h8_layout->flags & NRQ_OBJECT_LAYOUT_ARRAY) != 0);

  // H16 extended multi-element array (cannot share TLAB cursor with H8 simultaneously;
  // verify it works once H16 TLAB is active).
  const size_t elem_refs[1] = {0};
  void* h16_cache = nullptr;
  uint32_t h16_id = 0;
  size_t h16_fast = 0;
  size_t h16_slow = 0;
  void* first_h16 = allocate_h16_with_fallback(
      &root_h16, 4, sizeof(void*) * 2, elem_refs, 1, &h16_cache, h16_id,
      h16_fast, h16_slow);
  ASSERT_NE(first_h16, nullptr);
  ASSERT_NE(h16_id, uint32_t{0});
  // Flush any prior slab tail and verify H16 takes the inline TLAB.
  nrq_gc_collect();
  void* second_h16 = allocate_h16_with_fallback(
      &root_h16, 4, sizeof(void*) * 2, elem_refs, 1, &h16_cache, h16_id,
      h16_fast, h16_slow);
  ASSERT_NE(second_h16, nullptr);
  void* fast_h16 = allocate_h16_with_fallback(
      &root_h16, 4, sizeof(void*) * 2, elem_refs, 1, &h16_cache, h16_id,
      h16_fast, h16_slow);
  ASSERT_NE(fast_h16, nullptr);
  ASSERT_EQ(h16_fast, size_t{1});
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_object_representation(fast_h16),
            static_cast<int32_t>(NRQ_GC_REPR_EXTENDED));
  ASSERT_EQ(nrq_gc_object_header_size(fast_h16), size_t{16});

  // Wire a child inside H8 and H16, drop stack roots for children, and ensure
  // tracing keeps all rooted graphs intact across minor and major collections.
  auto* node = static_cast<TreeNode24*>(fast_h8);
  node->left = fast_h0;
  node->value = 0x123456789abcdef0ull;
  auto** h16_words = static_cast<void**>(fast_h16);
  h16_words[0] = fast_h8;
  root_h0 = nullptr;
  root_h8 = nullptr;

  nrq_gc_collect_minor();
  nrq_gc_collect();

  ASSERT_EQ(nrq_gc_object_representation(fast_h16),
            static_cast<int32_t>(NRQ_GC_REPR_EXTENDED));
  ASSERT_EQ(static_cast<TreeNode24*>(fast_h8)->value, 0x123456789abcdef0ull);
  ASSERT_EQ(static_cast<TreeNode24*>(fast_h8)->left, fast_h0);

  nrq_gc_root_unregister(&root_h16);
  nrq_gc_root_unregister(&root_h8);
  nrq_gc_root_unregister(&root_h0);
  nrq_gc_mutator_leave();
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_enable();
}

TEST(GcInlineTlabTest, RefillsExhaustedTlabAndZeroesRecycledPayloads) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_mutator_enter();

  void* root = nullptr;
  void* temp = nullptr;
  nrq_gc_root_register(&root);
  nrq_gc_root_register(&temp);

  const size_t tree_refs[2] = {0, sizeof(void*)};
  void* site_cache = nullptr;
  uint32_t site_id = 0;
  size_t fast_hits = 0;
  size_t slow_hits = 0;

  const uint64_t refills_before = nrq_gc_tlab_refill_count();
  // 5000 x 32B = 160 KB spans > 2 full 64 KiB TLABs.
  for (size_t i = 0; i < 5000; ++i) {
    void* obj = allocate_h8_with_fallback(&temp, sizeof(TreeNode24), tree_refs, 2,
                                          &site_cache, site_id, fast_hits,
                                          slow_hits);
    ASSERT_NE(obj, nullptr);
    auto* node = static_cast<TreeNode24*>(obj);
    // Dirty payload bytes with non-zero patterns so recycled space must zero.
    ASSERT_EQ(node->left, nullptr);
    ASSERT_EQ(node->right, nullptr);
    ASSERT_EQ(node->value, uint64_t{0});
    node->value = 0xdeadbeefcafebabeull ^ i;
    if (i % 128 == 0) {
      node->left = root;
      root = obj;
    }
  }
  temp = nullptr;
  ASSERT_TRUE(fast_hits > 4900);
  ASSERT_TRUE(nrq_gc_tlab_refill_count() > refills_before + 1);

  // Collect dead dirty objects so subsequent refills reuse dirty reclaimed runs.
  nrq_gc_collect();
  nrq_gc_collect();

  for (size_t i = 0; i < 4500; ++i) {
    void* obj = allocate_h8_with_fallback(&temp, sizeof(TreeNode24), tree_refs, 2,
                                          &site_cache, site_id, fast_hits,
                                          slow_hits);
    ASSERT_NE(obj, nullptr);
    auto* node = static_cast<TreeNode24*>(obj);
    ASSERT_EQ(node->left, nullptr);
    ASSERT_EQ(node->right, nullptr);
    ASSERT_EQ(node->value, uint64_t{0});
  }

  nrq_gc_root_unregister(&temp);
  nrq_gc_root_unregister(&root);
  nrq_gc_mutator_leave();
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_enable();
}

TEST(GcInlineTlabTest, PreservesAlignmentAndExactAccountingAcrossPayloadSizes) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_mutator_enter();

  void* root = nullptr;
  nrq_gc_root_register(&root);

  const uint64_t base_bytes = nrq_gc_get_allocated_bytes();
  const uint64_t base_live = nrq_gc_get_live_objects();
  uint64_t expected_added_bytes = 0;
  uint64_t expected_added_objects = 0;

  const size_t sizes[] = {1, 5, 13, 17, 24, 25, 33, 64};
  for (const size_t payload_bytes : sizes) {
    void* cache = nullptr;
    uint32_t site_id = 0;
    size_t fast_hits = 0;
    size_t slow_hits = 0;
    for (int rep = 0; rep < 8; ++rep) {
      void* obj = allocate_h8_with_fallback(
          &root, payload_bytes, nullptr, 0, &cache, site_id, fast_hits,
          slow_hits);
      ASSERT_NE(obj, nullptr);
      ASSERT_EQ(reinterpret_cast<uintptr_t>(obj) % NRQ_GC_INLINE_SPAN_ALIGNMENT,
                uintptr_t{0});
      const auto* bytes = static_cast<const uint8_t*>(obj);
      for (size_t b = 0; b < payload_bytes; ++b) ASSERT_EQ(bytes[b], uint8_t{0});
      expected_added_bytes += payload_bytes;
      ++expected_added_objects;
    }
    ASSERT_TRUE(fast_hits > 0);
  }

  // Pending fast-path allocations must already be visible in GC stats.
  ASSERT_EQ(nrq_gc_get_allocated_bytes(), base_bytes + expected_added_bytes);
  ASSERT_EQ(nrq_gc_get_live_objects(), base_live + expected_added_objects);

  nrq_gc_root_unregister(&root);
  nrq_gc_mutator_leave();
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_enable();
}

TEST(GcInlineTlabTest, TriggersCollectionRetirementAndDebugAllocationGate) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();

  bool failed = false;
  std::thread worker([&]() {
    nrq_gc_mutator_enter();
    void* root = nullptr;
    void* temp = nullptr;
    nrq_gc_root_register(&root);
    nrq_gc_root_register(&temp);

    const size_t tree_refs[2] = {0, sizeof(void*)};
    void* site_cache = nullptr;
    uint32_t site_id = 0;
    size_t fast_hits = 0;
    size_t slow_hits = 0;

    // Prime H8 TLAB and site ID.
    root = allocate_h8_with_fallback(&root, sizeof(TreeNode24), tree_refs, 2,
                                     &site_cache, site_id, fast_hits, slow_hits);
    if (!root || site_id == 0) failed = true;

    // Enable debug allocation events: inline path must step aside so every
    // allocation emits an allocation debug event.
    nrq_gc_debug_set_event_mask(NRQ_GC_EVENT_ALLOCATION);
    if (nrq_gc_inline_try_allocate_h8(site_id, sizeof(TreeNode24),
                                      align_span(8, sizeof(TreeNode24)),
                                      &temp) != nullptr) {
      failed = true;
    }
    nrq_gc_debug_set_event_mask(0);
    nrq_gc_event drained[64];
    while (nrq_gc_debug_drain_events(drained, 64) != 0) {}

    // Set a tight threshold and enable automatic collection: allocations must
    // trigger automatic collection through the gate/accounting-batch protocol.
    const uint64_t collections_before = nrq_gc_get_collection_count();
    nrq_gc_set_threshold(32 * 1024);
    nrq_gc_enable();
    for (size_t i = 0; i < 4000 && !failed; ++i) {
      temp = allocate_h8_with_fallback(&temp, sizeof(TreeNode24), tree_refs, 2,
                                       &site_cache, site_id, fast_hits,
                                       slow_hits);
      if (!temp) failed = true;
    }
    if (nrq_gc_get_collection_count() <= collections_before) failed = true;

    // Leaving mutator must retire TLAB and block subsequent inline allocation.
    nrq_gc_root_unregister(&temp);
    nrq_gc_root_unregister(&root);
    nrq_gc_mutator_leave();
    if (nrq_gc_fast_tls.tlab_kind !=
        static_cast<uint32_t>(NRQ_GC_INLINE_KIND_NONE)) {
      failed = true;
    }
    if (nrq_gc_inline_try_allocate_h8(site_id, sizeof(TreeNode24),
                                      align_span(8, sizeof(TreeNode24)),
                                      nullptr) != nullptr) {
      failed = true;
    }
  });
  worker.join();
  ASSERT_FALSE(failed);

  nrq_gc_set_adaptive(1);
  nrq_gc_collect();
  nrq_gc_collect();
}

TEST(GcInlineTlabTest, ConcurrentThreadsUseIndependentInlineTlabsAcrossGc) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_set_threshold(64 * 1024);
  nrq_gc_enable();

  constexpr size_t kThreads = 4;
  constexpr size_t kIterations = 2500;
  std::atomic<bool> failed{false};
  std::atomic<size_t> total_fast_hits{0};
  std::atomic<size_t> finished_workers{0};
  std::vector<std::thread> workers;
  workers.reserve(kThreads);

  for (size_t tid = 0; tid < kThreads; ++tid) {
    workers.emplace_back([&, tid]() {
      nrq_gc_mutator_enter();
      void* head = nullptr;
      void* tmp = nullptr;
      nrq_gc_root_register(&head);
      nrq_gc_root_register(&tmp);

      const size_t tree_refs[2] = {0, sizeof(void*)};
      void* cache = nullptr;
      uint32_t site_id = 0;
      size_t fast_hits = 0;
      size_t slow_hits = 0;

      for (size_t i = 0; i < kIterations; ++i) {
        tmp = allocate_h8_with_fallback(&tmp, sizeof(TreeNode24), tree_refs, 2,
                                        &cache, site_id, fast_hits, slow_hits);
        if (!tmp) {
          failed.store(true);
          break;
        }
        auto* node = static_cast<TreeNode24*>(tmp);
        if (node->value != 0 || node->left != nullptr) {
          failed.store(true);
          break;
        }
        node->value = (tid << 32) | i;
        if ((i % 32) == 0) {
          nrq_gc_root_store(&node->left, head);
          nrq_gc_root_store(&head, tmp);
        }
        if ((i % 250) == 0) nrq_gc_safepoint();
      }

      // Walk retained chain to verify every retained object stayed intact.
      size_t chain_len = 0;
      for (void* cur = head; cur != nullptr;) {
        auto* node = static_cast<TreeNode24*>(cur);
        if ((node->value >> 32) != tid) {
          failed.store(true);
          break;
        }
        ++chain_len;
        cur = node->left;
      }
      if (chain_len != (kIterations + 31) / 32) failed.store(true);

      total_fast_hits.fetch_add(fast_hits);
      nrq_gc_root_unregister(&tmp);
      nrq_gc_root_unregister(&head);
      nrq_gc_mutator_leave();
      finished_workers.fetch_add(1, std::memory_order_release);
    });
  }

  while (finished_workers.load(std::memory_order_acquire) < kThreads) {
    nrq_gc_safepoint();
    std::this_thread::yield();
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_FALSE(failed.load());
  ASSERT_TRUE(total_fast_hits.load() > kThreads * (kIterations / 2));

  nrq_gc_set_adaptive(1);
  nrq_gc_collect();
  nrq_gc_collect();
}

TEST(GcInlineTlabTest, InlineConfigPackedStateAndTransitionsAreConsistent) {
  static_assert(sizeof(NrqGcInlineConfig) == 24,
                "NrqGcInlineConfig must stay 24 bytes");
  static_assert(offsetof(NrqGcInlineConfig, packed_state) == 0,
                "packed_state must be at offset 0");
  static_assert(offsetof(NrqGcInlineConfig, accounting_batch) == 8,
                "accounting_batch must be at offset 8");
  static_assert(offsetof(NrqGcInlineConfig, store_barrier) == 16,
                "store_barrier must be at offset 16");

  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_collect();
  nrq_gc_collect();

  auto read_packed = []() {
    return std::atomic_ref<uint64_t>(nrq_gc_inline_config.packed_state)
        .load(std::memory_order_acquire);
  };
  auto read_batch = []() {
    return std::atomic_ref<size_t>(nrq_gc_inline_config.accounting_batch)
        .load(std::memory_order_relaxed);
  };

  // Idle, generational enabled, debug alloc disabled.
  uint64_t packed = read_packed();
  ASSERT_EQ(nrq_gc_inline_unpack_gate(packed), uint32_t{0});
  ASSERT_EQ(nrq_gc_inline_unpack_initial_state(packed),
            uint32_t{NRQ_GC_STATE_YOUNG});

  // Toggling generational updates initial_state and store_barrier atomically without setting gate.
  auto read_store_barrier = []() {
    return std::atomic_ref<uint32_t>(nrq_gc_inline_config.store_barrier)
        .load(std::memory_order_acquire);
  };
  nrq_gc_set_generational(0);
  packed = read_packed();
  ASSERT_EQ(nrq_gc_inline_unpack_gate(packed), uint32_t{0});
  ASSERT_EQ(nrq_gc_inline_unpack_initial_state(packed), uint32_t{0});
  ASSERT_EQ(read_store_barrier(), uint32_t{0});

  nrq_gc_set_generational(1);
  packed = read_packed();
  ASSERT_EQ(nrq_gc_inline_unpack_gate(packed) &
                static_cast<uint32_t>(NRQ_GC_INLINE_GATE_ALLOC_MASK),
            uint32_t{0});
  ASSERT_NE(nrq_gc_inline_unpack_gate(packed) &
                static_cast<uint32_t>(NRQ_GC_INLINE_GATE_STORE_BARRIER_BIT),
            uint32_t{0});
  ASSERT_EQ(nrq_gc_inline_unpack_initial_state(packed),
            uint32_t{NRQ_GC_STATE_YOUNG});
  ASSERT_EQ(read_store_barrier(), uint32_t{1});

  // Lowering threshold below kAccountingBatchBytes shrinks batch.
  const size_t default_batch = read_batch();
  ASSERT_TRUE(default_batch >= 1024);
  nrq_gc_set_threshold(512);
  ASSERT_EQ(read_batch(), size_t{512});

  // Enabling debug allocation sets only DEBUG_ALLOC_BIT (on alloc mask) while preserving initial_state.
  nrq_gc_debug_set_event_mask(NRQ_GC_EVENT_ALLOCATION);
  packed = read_packed();
  ASSERT_EQ(nrq_gc_inline_unpack_gate(packed),
            uint32_t{NRQ_GC_INLINE_GATE_DEBUG_ALLOC_BIT |
                     NRQ_GC_INLINE_GATE_STORE_BARRIER_BIT});
  ASSERT_EQ(nrq_gc_inline_unpack_initial_state(packed),
            uint32_t{NRQ_GC_STATE_YOUNG});

  nrq_gc_set_generational(0);
  packed = read_packed();
  ASSERT_EQ(nrq_gc_inline_unpack_gate(packed),
            uint32_t{NRQ_GC_INLINE_GATE_DEBUG_ALLOC_BIT});
  ASSERT_EQ(nrq_gc_inline_unpack_initial_state(packed), uint32_t{0});

  nrq_gc_debug_set_event_mask(0);
  nrq_gc_event drained[64];
  while (nrq_gc_debug_drain_events(drained, 64) != 0) {}

  nrq_gc_set_generational(1);
  nrq_gc_set_adaptive(1);
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_enable();
}

TEST(GcInlineTlabTest, ConcurrentConfigMutationsStayRaceFreeWithInlineTlab) {
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_set_threshold(4096);
  nrq_gc_enable();

  constexpr size_t kWorkers = 4;
  constexpr size_t kItersPerWorker = 3000;
  std::atomic<bool> stop_controller{false};
  std::atomic<bool> failed{false};
  std::atomic<size_t> total_fast_hits{0};
  std::atomic<size_t> finished_workers{0};

  // Controller thread repeatedly mutates generational mode, threshold, enable,
  // debug allocation gate, and triggers explicit collections while mutators run.
  std::thread controller([&]() {
    size_t step = 0;
    while (!stop_controller.load(std::memory_order_acquire)) {
      switch (step % 6) {
        case 0:
          nrq_gc_set_generational(0);
          break;
        case 1:
          nrq_gc_set_generational(1);
          break;
        case 2:
          nrq_gc_set_threshold(512);
          break;
        case 3:
          nrq_gc_set_threshold(64 * 1024);
          break;
        case 4:
          nrq_gc_debug_set_event_mask(NRQ_GC_EVENT_ALLOCATION);
          break;
        case 5: {
          nrq_gc_debug_set_event_mask(0);
          nrq_gc_event drained[64];
          while (nrq_gc_debug_drain_events(drained, 64) != 0) {}
          break;
        }
      }
      if ((step % 4) == 0) nrq_gc_collect_minor();
      ++step;
      std::this_thread::yield();
    }
  });

  std::vector<std::thread> workers;
  workers.reserve(kWorkers);
  for (size_t tid = 0; tid < kWorkers; ++tid) {
    workers.emplace_back([&, tid]() {
      nrq_gc_mutator_enter();
      void* h8_head = nullptr;
      void* h16_tmp = nullptr;
      void* h0_tmp = nullptr;
      nrq_gc_root_register(&h8_head);
      nrq_gc_root_register(&h16_tmp);
      nrq_gc_root_register(&h0_tmp);

      const size_t tree_refs[2] = {0, sizeof(void*)};
      void* h8_cache = nullptr;
      uint32_t h8_id = 0;
      void* h16_cache = nullptr;
      uint32_t h16_id = 0;
      void* h0_cache = nullptr;
      size_t fast_hits = 0;
      size_t slow_hits = 0;

      for (size_t i = 0; i < kItersPerWorker; ++i) {
        if ((i % 7) == 0) {
          // Exercise H0 inline path under config transitions.
          if (!h0_cache) {
            h0_tmp = nrq_gc_allocate_planned(&h0_tmp, 64, nullptr, 0, &h0_cache,
                                             0);
          } else {
            h0_tmp = nrq_gc_inline_try_allocate_h0(
                h0_cache, 64, align_span(0, 64), &h0_tmp);
            if (h0_tmp) {
              ++fast_hits;
            } else {
              ++slow_hits;
              h0_tmp = nrq_gc_allocate_planned(&h0_tmp, 64, nullptr, 0,
                                               &h0_cache, 0);
            }
          }
          if (!h0_tmp) {
            failed.store(true);
            break;
          }
        } else if ((i % 5) == 0) {
          h16_tmp = allocate_h16_with_fallback(
              &h16_tmp, 2, sizeof(void*) * 2, tree_refs, 1, &h16_cache, h16_id,
              fast_hits, slow_hits);
          if (!h16_tmp) {
            failed.store(true);
            break;
          }
        } else {
          void* node_ptr = allocate_h8_with_fallback(
              &h8_head, sizeof(TreeNode24), tree_refs, 2, &h8_cache, h8_id,
              fast_hits, slow_hits);
          if (!node_ptr) {
            failed.store(true);
            break;
          }
          auto* node = static_cast<TreeNode24*>(node_ptr);
          if (node->left != nullptr || node->right != nullptr ||
              node->value != 0) {
            failed.store(true);
            break;
          }
          node->value = (tid << 32) | i;
          if ((i % 64) == 0) {
            // Link a small retained spine; drop old tail occasionally.
            node->left = h0_tmp;
            nrq_gc_root_store(&h8_head, node_ptr);
          }
        }
        if ((i % 128) == 0) nrq_gc_safepoint();
      }

      total_fast_hits.fetch_add(fast_hits);
      nrq_gc_root_unregister(&h0_tmp);
      nrq_gc_root_unregister(&h16_tmp);
      nrq_gc_root_unregister(&h8_head);
      nrq_gc_mutator_leave();
      finished_workers.fetch_add(1, std::memory_order_release);
    });
  }

  while (finished_workers.load(std::memory_order_acquire) < kWorkers) {
    nrq_gc_safepoint();
    std::this_thread::yield();
  }
  stop_controller.store(true, std::memory_order_release);
  controller.join();
  for (std::thread& worker : workers) worker.join();

  nrq_gc_debug_set_event_mask(0);
  nrq_gc_event drained[64];
  while (nrq_gc_debug_drain_events(drained, 64) != 0) {}

  ASSERT_FALSE(failed.load());
  ASSERT_TRUE(total_fast_hits.load() > 0);

  nrq_gc_set_generational(1);
  nrq_gc_set_adaptive(1);
  nrq_gc_collect();
  nrq_gc_collect();
}

TEST(GcInlineTlabTest, PinTransferFastSlotAndFallbackPreserveObjectsAcrossCollections) {
  nrq_gc_mutator_enter();
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();

  void* site_cache = nullptr;
  uint32_t site_id = 0;
  size_t fast_hits = 0;
  size_t slow_hits = 0;
  void* tmp_slot = nullptr;
  nrq_gc_root_register(&tmp_slot);
  const size_t baseline = nrq_gc_get_live_objects();
  ASSERT_EQ(nrq_gc_fast_tls.transfer_pin_fast, nullptr);

  void* first = allocate_h8_with_fallback(
      &tmp_slot, sizeof(TreeNode24), nullptr, 0, &site_cache, site_id,
      fast_hits, slow_hits);
  ASSERT_TRUE(first != nullptr);
  ASSERT_EQ(nrq_gc_pin_transfer(first), first);
  ASSERT_EQ(nrq_gc_fast_tls.transfer_pin_fast, first);

  // Second concurrent transfer pin while `transfer_pin_fast` is occupied must
  // overflow cleanly to the buffered delta list without displacing `first`.
  void* second = allocate_h8_with_fallback(
      &tmp_slot, sizeof(TreeNode24), nullptr, 0, &site_cache, site_id,
      fast_hits, slow_hits);
  ASSERT_TRUE(second != nullptr);
  ASSERT_EQ(nrq_gc_pin_transfer(second), second);
  ASSERT_EQ(nrq_gc_fast_tls.transfer_pin_fast, first);
  nrq_gc_root_store(&tmp_slot, nullptr);

  nrq_gc_collect();
  // Cycle preparation drains `transfer_pin_fast` into `pinned_objects` and clears it.
  ASSERT_EQ(nrq_gc_fast_tls.transfer_pin_fast, nullptr);
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 2);

  nrq_gc_unpin(first);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline + 1);

  nrq_gc_unpin(second);
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);

  nrq_gc_root_unregister(&tmp_slot);
  nrq_gc_set_adaptive(1);
  nrq_gc_mutator_leave();
}

TEST(GcInlineTlabTest, TlabDiagClassifiesInlineHitsRefillsAndFallbackReasons) {
  nrq_gc_mutator_enter();
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();

  nrq_gc_reset_tlab_diag_facts();
  nrq_gc_set_tlab_diag(1);

  void* site_cache = nullptr;
  uint32_t site_id = 0;
  size_t fast_hits = 0;
  size_t slow_hits = 0;
  void* root_slot = nullptr;
  nrq_gc_root_register(&root_slot);

  for (int i = 0; i < 4000; ++i) {
    void* p = allocate_h8_with_fallback(
        &root_slot, sizeof(TreeNode24), nullptr, 0, &site_cache, site_id,
        fast_hits, slow_hits);
    ASSERT_TRUE(p != nullptr);
  }

  const nrq_gc_tlab_diag_facts facts = nrq_gc_get_tlab_diag_facts();
  nrq_gc_set_tlab_diag(0);
  nrq_gc_root_unregister(&root_slot);

  ASSERT_TRUE(facts.inline_fast_hits > uint64_t{3500});
  ASSERT_TRUE(facts.slow_planned_calls >= uint64_t{1});
  ASSERT_TRUE(facts.reason_cold_site_init >= uint64_t{1});
  ASSERT_TRUE(facts.refill_count >= uint64_t{1});

  nrq_gc_reset_tlab_diag_facts();
  const nrq_gc_tlab_diag_facts cleared = nrq_gc_get_tlab_diag_facts();
  ASSERT_EQ(cleared.slow_planned_calls, uint64_t{0});
  ASSERT_EQ(cleared.refill_count, uint64_t{0});

  nrq_gc_set_adaptive(1);
  nrq_gc_mutator_leave();
}

// The inline bump is a bounds-checked cursor. When the slab runs out the fast
// path must decline instead of writing past its end, the runtime entry point
// must still serve the request, and the refilled slab must serve the next
// inline request. Every object either path returns is aligned and distinct.
TEST(GcInlineTlabTest, ExhaustedH0SlabDeclinesThenResumesAfterTheSlowPath) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();

  nrq_gc_mutator_enter();
  void* root = nullptr;
  nrq_gc_root_register(&root);

  constexpr size_t kPayload = 64;
  const size_t kSlot = align_span(0, kPayload);
  void* cache = nullptr;
  void* first = nrq_gc_allocate_planned(&root, kPayload, nullptr, 0, &cache, 0);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(cache, nullptr);

  std::vector<void*> objects;
  objects.push_back(first);
  size_t declines = 0;
  bool declined = false;
  bool resumed_after_decline = false;
  for (int step = 0; step < 4000; ++step) {
    void* object = nrq_gc_inline_try_allocate_h0(cache, kPayload, kSlot, &root);
    if (object == nullptr) {
      ++declines;
      declined = true;
      // The documented fallback: the runtime entry point serves the request the
      // exhausted slab declined instead of writing past the slab's end.
      object = nrq_gc_allocate_planned(&root, kPayload, nullptr, 0, &cache, 0);
      ASSERT_NE(object, nullptr);
      ASSERT_EQ(root, object);
    } else if (declined) {
      resumed_after_decline = true;
    }
    ASSERT_NE(object, nullptr);
    const uintptr_t address = reinterpret_cast<uintptr_t>(object);
    ASSERT_EQ(address & (NRQ_GC_INLINE_SPAN_ALIGNMENT - 1), uintptr_t{0});
    std::memset(object, 0, kPayload);
    objects.push_back(object);
  }
  // Four thousand 64-byte objects cannot fit one slab, so the boundary was
  // crossed at least once and the fallback was exercised.
  ASSERT_TRUE(declines >= size_t{1});
  // The slab is refilled rather than abandoned: an inline request succeeds again
  // after a decline.
  ASSERT_TRUE(resumed_after_decline);

  // Addresses are distinct while the objects are live.
  std::vector<void*> sorted = objects;
  std::sort(sorted.begin(), sorted.end());
  ASSERT_TRUE(std::adjacent_find(sorted.begin(), sorted.end()) ==
              sorted.end());

  // Everything but the last object is unreachable after the collection and is
  // reclaimed; the rooted one keeps its payload.
  auto* last = static_cast<unsigned char*>(objects.back());
  const unsigned char marker = 0x5a;
  last[0] = marker;
  nrq_gc_collect();
  ASSERT_TRUE(nrq_gc_get_live_objects() >= uint64_t{1});
  ASSERT_EQ(static_cast<unsigned char*>(objects.back())[0], marker);

  nrq_gc_root_unregister(&root);
  nrq_gc_mutator_leave();
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_enable();
}

// KD-002 regression: registering shared-field tables for unpublished H0 TLAB
// objects must resolve the headerless page table instead of falling back to
// per-object hash-map entries, and clamped H0 windows must trigger automatic
// collection cleanly without double-counting unflushed bytes.
TEST(GcInlineTlabTest, UnpublishedH0TlabObjectsUsePageSharedFieldTable) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();
  const size_t regs_before = nrq_gc_shared_field_registrations();

  nrq_gc_mutator_enter();
  void* root = nullptr;
  nrq_gc_root_register(&root);

  constexpr size_t kPayload = 16;
  const size_t kSlot = align_span(0, kPayload);
  static const size_t kSharedOffsets[1] = {8};
  void* cache = nullptr;

  size_t fast_hits = 0;
  size_t slow_hits = 0;
  for (size_t i = 0; i < 10000; ++i) {
    void* obj = nrq_gc_inline_try_allocate_h0(cache, kPayload, kSlot, &root);
    if (obj) {
      ++fast_hits;
    } else {
      ++slow_hits;
      obj = nrq_gc_allocate_planned(&root, kPayload, nullptr, 0, &cache, 0);
      ASSERT_NE(obj, nullptr);
    }
    nrq_gc_register_shared_fields(obj, kSharedOffsets, 1);
  }

  ASSERT_TRUE(fast_hits > size_t{9500});
  ASSERT_TRUE(slow_hits < size_t{500});
  // Only the interned SharedTable entry should be added — never 10,000
  // per-object entries in `registry.fields`.
  const size_t regs_after = nrq_gc_shared_field_registrations();
  ASSERT_TRUE(regs_after <= regs_before + 2);

  // Verify clamped H0 windows fire automatic collection promptly on tight
  // thresholds.
  const uint64_t collections_before = nrq_gc_get_collection_count();
  nrq_gc_set_threshold(32 * 1024);
  nrq_gc_enable();
  for (size_t i = 0; i < 6000; ++i) {
    void* obj = nrq_gc_inline_try_allocate_h0(cache, kPayload, kSlot, &root);
    if (!obj) {
      obj = nrq_gc_allocate_planned(&root, kPayload, nullptr, 0, &cache, 0);
      ASSERT_NE(obj, nullptr);
    }
  }
  ASSERT_TRUE(nrq_gc_get_collection_count() > collections_before);

  nrq_gc_root_unregister(&root);
  nrq_gc_mutator_leave();
  nrq_gc_set_adaptive(1);
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_enable();
}

// KD-002 regression: sustained H0 TLAB allocation achieves >99.9% inline
// fast-path hit ratio with minimal refills and cleanly reclaims all garbage.
TEST(GcInlineTlabTest, H0TlabSustainedChurnAchievesHighInlineHitRatio) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  nrq_gc_mutator_enter();
  void* root = nullptr;
  nrq_gc_root_register(&root);

  constexpr size_t kPayload = 16;
  const size_t kSlot = align_span(0, kPayload);
  void* cache = nullptr;

  void* first = nrq_gc_allocate_planned(&root, kPayload, nullptr, 0, &cache, 0);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(cache, nullptr);
  ASSERT_EQ(nrq_gc_fast_tls.h0_fast_layout, cache);
  ASSERT_EQ(nrq_gc_fast_tls.h0_slot_bytes, kSlot);

  // Sustained 40,000 x 16B = 640 KiB burst: 10 full 64 KiB pages, so slow
  // refills stay well under 32 (>99.9% inline hits).
  size_t fast_hits = 0;
  size_t slow_hits = 0;
  for (size_t i = 0; i < 40000; ++i) {
    void* obj = nrq_gc_inline_try_allocate_h0(cache, kPayload, kSlot, &root);
    if (obj) {
      ++fast_hits;
    } else {
      ++slow_hits;
      obj = nrq_gc_allocate_planned(&root, kPayload, nullptr, 0, &cache, 0);
      ASSERT_NE(obj, nullptr);
    }
    auto* words = static_cast<uint64_t*>(obj);
    words[0] = i;
    words[1] = i ^ 0xA5A5A5A5A5A5A5A5ull;
  }
  ASSERT_TRUE(fast_hits > size_t{39950});
  ASSERT_TRUE(slow_hits < size_t{32});

  root = nullptr;
  nrq_gc_root_unregister(&root);
  nrq_gc_mutator_leave();
  nrq_gc_collect();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);
  nrq_gc_enable();
}

// Phase 0.961-beta: H0 all_dead whole-page shared_table fast sweep must release
// every non-null shared_ptr stored in deferred TLAB pending_starts runs while
// leaving null slots untouched.
TEST(GcInlineTlabTest, H0AllDeadSharedTableFastSweepReleasesPendingRunTargets) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  nrq_gc_mutator_enter();
  void* root = nullptr;
  nrq_gc_root_register(&root);

  constexpr size_t kPayload = 16;
  const size_t kSlot = align_span(0, kPayload);
  const size_t kSharedOffset = 8;
  void* cache = nullptr;

  std::vector<void*> shared_targets;
  shared_targets.reserve(1024);

  constexpr size_t kTotal = 8192;
  for (size_t i = 0; i < kTotal; ++i) {
    void* obj = nrq_gc_inline_try_allocate_h0(cache, kPayload, kSlot, &root);
    if (!obj) {
      obj = nrq_gc_allocate_planned(&root, kPayload, nullptr, 0, &cache, 0);
      ASSERT_NE(obj, nullptr);
    }
    nrq_gc_register_shared_fields(obj, &kSharedOffset, 1);
    auto* bytes = static_cast<unsigned char*>(obj);
    uint64_t tag = i;
    std::memcpy(bytes, &tag, sizeof(tag));
    void* field = nullptr;
    if ((i % 8) == 0) {
      void* target = nrq_memory_shared_allocate(16, 8);
      ASSERT_NE(target, nullptr);
      // Retain once for the test harness so we can inspect refcount 2 -> 1.
      nrq_memory_shared_retain(target);
      ASSERT_EQ(nrq_memory_shared_count(target), uint64_t{2});
      shared_targets.push_back(target);
      field = target;
    }
    std::memcpy(bytes + kSharedOffset, &field, sizeof(field));
  }

  root = nullptr;
  nrq_gc_root_unregister(&root);
  nrq_gc_mutator_leave();

  // Full collection retires every H0 page via the all_dead shared_table path.
  nrq_gc_collect();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);

  for (void* target : shared_targets) {
    ASSERT_EQ(nrq_memory_shared_count(target), uint64_t{1});
    nrq_memory_shared_release(target);
  }
  nrq_gc_enable();
}

// Phase 0.961-beta: H0 all_dead shared_table fast sweep on a page containing
// both prior-cycle freed holes, Cycle-1 materialized survivors (`object_starts`),
// and Cycle-2 deferred TLAB runs (`pending_starts`) must drop each live slot's
// shared target exactly once and never double-release prior-cycle holes.
TEST(GcInlineTlabTest, H0AllDeadSharedTableFastSweepSkipsPriorCycleHoles) {
  nrq_gc_disable();
  nrq_gc_set_generational(0);
  nrq_gc_collect();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  nrq_gc_mutator_enter();
  constexpr size_t kPayload = 16;
  const size_t kSlot = align_span(0, kPayload);
  const size_t kSharedOffset = 8;
  void* cache = nullptr;

  constexpr size_t kSurvivors = 64;
  std::vector<void*> roots(kSurvivors, nullptr);
  for (void*& slot : roots) nrq_gc_root_register(&slot);
  void* scratch = nullptr;
  nrq_gc_root_register(&scratch);

  std::vector<void*> dead_cycle1_targets;
  std::vector<void*> survivor_cycle1_targets;
  std::vector<void*> cycle2_targets;

  // Cycle 1: interleave surviving and dying H0 slots on the same page so Cycle 1
  // creates real freed holes next to materialized `object_starts` survivors.
  for (size_t i = 0; i < kSurvivors * 2; ++i) {
    void* obj = nrq_gc_inline_try_allocate_h0(cache, kPayload, kSlot, &scratch);
    if (!obj) {
      obj = nrq_gc_allocate_planned(&scratch, kPayload, nullptr, 0, &cache, 0);
      ASSERT_NE(obj, nullptr);
    }
    nrq_gc_register_shared_fields(obj, &kSharedOffset, 1);
    void* target = nrq_memory_shared_allocate(16, 8);
    ASSERT_NE(target, nullptr);
    nrq_memory_shared_retain(target);
    ASSERT_EQ(nrq_memory_shared_count(target), uint64_t{2});
    std::memcpy(static_cast<unsigned char*>(obj) + kSharedOffset, &target,
                sizeof(target));
    if ((i & 1) == 0) {
      roots[i / 2] = obj;
      survivor_cycle1_targets.push_back(target);
    } else {
      dead_cycle1_targets.push_back(target);
    }
  }
  scratch = nullptr;

  // Cycle 1 reclaims odd slots (creating holes) while even slots survive.
  nrq_gc_collect();
  for (void* target : dead_cycle1_targets) {
    // Dropped from 2 -> 1 by Cycle 1. Keep our test-harness hold (refcount = 1)
    // across Cycle 2 so any erroneous double-release of the hole would free or
    // drop it to 0.
    ASSERT_EQ(nrq_memory_shared_count(target), uint64_t{1});
  }
  for (void* target : survivor_cycle1_targets) {
    ASSERT_EQ(nrq_memory_shared_count(target), uint64_t{2});
  }

  // Cycle 2: allocate fresh deferred TLAB objects into the same H0 layout, then
  // drop ALL roots so every page hits `all_dead` with mixed `object_starts` +
  // `pending_starts` + prior-cycle holes.
  for (size_t i = 0; i < 256; ++i) {
    void* obj = nrq_gc_inline_try_allocate_h0(cache, kPayload, kSlot, &scratch);
    if (!obj) {
      obj = nrq_gc_allocate_planned(&scratch, kPayload, nullptr, 0, &cache, 0);
      ASSERT_NE(obj, nullptr);
    }
    nrq_gc_register_shared_fields(obj, &kSharedOffset, 1);
    void* target = nrq_memory_shared_allocate(16, 8);
    ASSERT_NE(target, nullptr);
    nrq_memory_shared_retain(target);
    std::memcpy(static_cast<unsigned char*>(obj) + kSharedOffset, &target,
                sizeof(target));
    cycle2_targets.push_back(target);
  }
  scratch = nullptr;
  for (void*& slot : roots) slot = nullptr;
  for (void*& slot : roots) nrq_gc_root_unregister(&slot);
  nrq_gc_root_unregister(&scratch);
  nrq_gc_mutator_leave();

  nrq_gc_collect();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);

  // Prior-cycle dead targets must still sit cleanly at refcount 1 (never double-dropped).
  for (void* target : dead_cycle1_targets) {
    ASSERT_EQ(nrq_memory_shared_count(target), uint64_t{1});
    nrq_memory_shared_release(target);
  }
  // Cycle-1 survivors and Cycle-2 objects must each have dropped exactly 2 -> 1.
  for (void* target : survivor_cycle1_targets) {
    ASSERT_EQ(nrq_memory_shared_count(target), uint64_t{1});
    nrq_memory_shared_release(target);
  }
  for (void* target : cycle2_targets) {
    ASSERT_EQ(nrq_memory_shared_count(target), uint64_t{1});
    nrq_memory_shared_release(target);
  }
  nrq_gc_set_generational(1);
  nrq_gc_enable();
}

// Phase 0.961-beta: H0 all_dead shared_table fast sweep handles structs with
// multiple shared_ptr fields (`table.count > 1`).
TEST(GcInlineTlabTest, H0AllDeadSharedTableFastSweepHandlesMultiFieldTables) {
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  nrq_gc_mutator_enter();
  void* root = nullptr;
  nrq_gc_root_register(&root);

  constexpr size_t kPayload = 24;
  const size_t kSlot = align_span(0, kPayload);
  const size_t kOffsets[2] = {8, 16};
  void* cache = nullptr;

  std::vector<void*> targets;
  targets.reserve(512);
  for (size_t i = 0; i < 256; ++i) {
    void* obj = nrq_gc_inline_try_allocate_h0(cache, kPayload, kSlot, &root);
    if (!obj) {
      obj = nrq_gc_allocate_planned(&root, kPayload, nullptr, 0, &cache, 0);
      ASSERT_NE(obj, nullptr);
    }
    nrq_gc_register_shared_fields(obj, kOffsets, 2);
    void* a = nrq_memory_shared_allocate(16, 8);
    void* b = nrq_memory_shared_allocate(16, 8);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    nrq_memory_shared_retain(a);
    nrq_memory_shared_retain(b);
    auto* bytes = static_cast<unsigned char*>(obj);
    std::memcpy(bytes + 8, &a, sizeof(a));
    std::memcpy(bytes + 16, &b, sizeof(b));
    targets.push_back(a);
    targets.push_back(b);
  }

  root = nullptr;
  nrq_gc_root_unregister(&root);
  nrq_gc_mutator_leave();

  nrq_gc_collect();
  nrq_gc_collect();
  ASSERT_EQ(nrq_gc_get_live_objects(), baseline);

  for (void* target : targets) {
    ASSERT_EQ(nrq_memory_shared_count(target), uint64_t{1});
    nrq_memory_shared_release(target);
  }
  nrq_gc_enable();
}
