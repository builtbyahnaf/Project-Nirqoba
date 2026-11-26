// A full cycle promotes every young survivor, and the remembered set is emptied
// for each of them as the sweep reaches it. What has to survive that boundary is
// the reachability the cycle relied on: a young chain published through one root
// slot is traced once, promoted as a unit, and after the cycle the root slot
// names only the head. A minor collection then never traces the old links, so the
// chain stays intact only if promotion and the end-of-cycle remembered-set
// compaction agree about every object on it.
//
// This covers the ordinary shape - children that survive the full cycle with
// their parent and are old afterwards - and it is deliberately single threaded:
// the same statement sequence must produce the same classification every run.

#include "test_harness.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "nirqoba/runtime/gc.h"

namespace {

struct Cell {
  void* child;     // offset 0, described as a reference
  uint64_t stamp;  // offset 8
};

const size_t kChildOffset[] = {0};
constexpr int kChainDepth = 4;
constexpr uint64_t kBaseStamp = 100;

const nrq_object_layout* cell_layout() {
  static const nrq_object_layout* layout = [] {
    return nrq_gc_layout_intern(sizeof(Cell), 0, nullptr, kChildOffset, 1);
  }();
  return layout;
}

Cell* allocate_cell(uint64_t stamp) {
  auto* cell = static_cast<Cell*>(nrq_gc_allocate_layout(cell_layout()));
  if (!cell) {
    std::fprintf(stderr, "NRQ_TEST_ALLOCATION_FAILED\n");
    std::abort();
  }
  cell->stamp = stamp;
  cell->child = nullptr;
  return cell;
}

// Every link of the chain, from the head down, must still be collector storage
// carrying the stamp it was written with. A reclaimed link reads either as
// unmanaged storage or as a reused slot with a different stamp.
void assert_chain_intact(Cell* const (&chain)[kChainDepth]) {
  for (int index = kChainDepth - 1; index >= 0; --index) {
    ASSERT_EQ(nrq_gc_pointer_is_managed(chain[index]), 1);
    ASSERT_EQ(chain[index]->stamp, kBaseStamp + static_cast<uint64_t>(index));
    if (index != 0) ASSERT_EQ(chain[index]->child, chain[index - 1]);
  }
}

}  // namespace

TEST(GcMajorPromotionTest, FullCyclePromotesAYoungChainAndTheNextMinorKeepsIt) {
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_set_threshold(static_cast<size_t>(64) << 20);
  nrq_gc_collect();

  auto* root_slot = new void*(nullptr);
  nrq_gc_root_register(root_slot);

  Cell* chain[kChainDepth]{};
  for (int index = 0; index < kChainDepth; ++index) {
    chain[index] = allocate_cell(kBaseStamp + static_cast<uint64_t>(index));
    if (index != 0) chain[index]->child = chain[index - 1];
  }
  // One publication for the whole chain: the root slot names the head, and every
  // other link is reachable only through the link above it.
  nrq_gc_root_store(root_slot, chain[kChainDepth - 1]);
  nrq_gc_mutator_enter();
  nrq_gc_safepoint();
  nrq_gc_mutator_leave();

  const uint64_t live_before = nrq_gc_get_live_objects();
  nrq_gc_collect();

  for (int index = 0; index < kChainDepth; ++index) {
    const int state = nrq_gc_debug_object_state(chain[index]);
    ASSERT_TRUE(state >= 0);
    // The young bit is gone: a full cycle promotes every survivor it keeps.
    ASSERT_EQ(state & 16, 0);
  }
  ASSERT_TRUE(nrq_gc_get_live_objects() <= live_before);

  // A minor collection follows. The chain is old now, so nothing but the root
  // slot and the remembered set can reach it, and the root slot names the head.
  nrq_gc_collect_minor();
  assert_chain_intact(chain);
  ASSERT_EQ(*root_slot, static_cast<void*>(chain[kChainDepth - 1]));

  // The same sequence again over the links that are now old: a full cycle that
  // keeps them, then a minor that must not disturb them.
  nrq_gc_collect();
  nrq_gc_collect_minor();
  assert_chain_intact(chain);

  nrq_gc_root_unregister(root_slot);
  delete root_slot;

  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_set_generational(0);
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);
}
