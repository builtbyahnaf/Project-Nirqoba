// Decision gate for the hazard the publication path documents: an object
// published during a sweep whose referent's page is already behind the cursor.
//
// The hazard presumes the referent is live while the only path to it runs
// through an object the collector cannot see. Under this runtime's ownership
// rules that is not a live object: an unpublished object is not a root, and a
// mutator registers what it keeps reachable. The two halves below are the same
// sequence - same pages, same sweep position, same newborn, same plain store -
// and they differ in exactly one thing: whether the referent is rooted before the
// cycle's snapshot.
//
//   rooted   -> marked by the snapshot, kept by the sweep, still named by the
//               published newborn afterwards.
//   unrooted -> unmarked, reclaimed by the per-object sweep, and the newborn's
//               reference names storage the collector had already released.
//
// So what protects a referent here is its registration, not the fact that a
// later publication would trace it. The documented case is therefore not a
// reachable-object defect, and retention is not supported for it.

#include "test_harness.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "nirqoba/runtime/gc.h"

namespace {

struct Cell {
  void* child;
  uint64_t stamp;
};

const size_t kChildOffset[] = {0};
constexpr int kFillerBefore = 16384;
constexpr int kFillerAfter = 8192;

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

struct CycleResult {
  nrq_gc_page_state page{};
  int managed = 0;
  void* newborn = nullptr;
};

// Parks through the snapshot and then acts while the sweep is running, so the
// newborn is created after the transition pass and its reference is only traced
// at publication. The page state is read last so nothing labels a phase it no
// longer belongs to.
CycleResult run_cycle(Cell* referent, void* referent_slot) {
  CycleResult result;
  std::atomic<bool> go{false};
  std::thread collector([&go] {
    while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
    nrq_gc_collect();
  });

  nrq_gc_mutator_enter();
  go.store(true, std::memory_order_release);
  int phase = nrq_gc_debug_phase();
  bool started = phase != 0;
  for (int spin = 0; spin < 20000000; ++spin) {
    phase = nrq_gc_debug_phase();
    if (phase != 0) started = true;
    if (phase == 3) break;
    if (started && phase == 0) break;
    nrq_gc_safepoint();
    std::this_thread::yield();
  }
  Cell* newborn = allocate_cell(9000);
  newborn->child = referent;
  result.newborn = newborn;
  nrq_gc_mutator_leave();
  collector.join();

  (void)referent_slot;
  nrq_gc_debug_page_state(referent, &result.page);
  result.managed = nrq_gc_pointer_is_managed(referent);
  return result;
}

}  // namespace

TEST(GcPublicationReachabilityTest, RootingNotPublicationIsWhatKeepsAReferent) {
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_set_threshold(static_cast<size_t>(64) << 20);
  nrq_gc_collect();

  auto* filler_slot = new void*(nullptr);
  auto* rooted_slot = new void*(nullptr);
  auto* unrooted_slot = new void*(nullptr);
  nrq_gc_root_register(filler_slot);
  nrq_gc_root_register(rooted_slot);
  nrq_gc_root_register(unrooted_slot);

  Cell* filler = allocate_cell(1);
  nrq_gc_root_store(filler_slot, filler);
  for (int index = 1; index < kFillerBefore; ++index) {
    Cell* cell = allocate_cell(static_cast<uint64_t>(index) + 1);
    cell->child = filler;
    filler = cell;
  }
  nrq_gc_root_store(filler_slot, filler);

  Cell* rooted = allocate_cell(7001);
  nrq_gc_root_store(rooted_slot, rooted);
  Cell* unrooted = allocate_cell(7002);
  nrq_gc_root_store(unrooted_slot, unrooted);

  for (int index = 0; index < kFillerAfter; ++index) {
    Cell* cell = allocate_cell(static_cast<uint64_t>(index) + 20000);
    cell->child = filler;
    filler = cell;
  }
  nrq_gc_root_store(filler_slot, filler);

  // Age both referents without promoting them, so the sweep below decides about
  // young objects that were not born in its cycle.
  nrq_gc_collect_minor();

  const CycleResult rooted_result = run_cycle(rooted, rooted_slot);
  std::fprintf(stderr,
               "NRQ_REACHABILITY case=rooted managed=%d resolves=%d startbit=%d "
               "live=%llu young=%llu newborn=%p\n",
               rooted_result.managed, rooted_result.page.resolves,
               rooted_result.page.start_bit,
               static_cast<unsigned long long>(rooted_result.page.live_objects),
               static_cast<unsigned long long>(rooted_result.page.young_objects),
               rooted_result.newborn);
  ASSERT_EQ(rooted_result.managed, 1);
  ASSERT_EQ(static_cast<Cell*>(rooted_result.newborn)->child,
            static_cast<void*>(rooted));
  ASSERT_EQ(rooted->stamp, uint64_t{7001});

  // The second referent loses its registration only; nothing else changes.
  nrq_gc_root_store(unrooted_slot, nullptr);
  nrq_gc_root_unregister(unrooted_slot);

  const CycleResult unrooted_result = run_cycle(unrooted, nullptr);
  std::fprintf(stderr,
               "NRQ_REACHABILITY case=unrooted managed=%d resolves=%d "
               "startbit=%d live=%llu young=%llu newborn=%p\n",
               unrooted_result.managed, unrooted_result.page.resolves,
               unrooted_result.page.start_bit,
               static_cast<unsigned long long>(unrooted_result.page.live_objects),
               static_cast<unsigned long long>(unrooted_result.page.young_objects),
               unrooted_result.newborn);
  ASSERT_EQ(unrooted_result.managed, 0);
  ASSERT_EQ(unrooted_result.page.resolves, 0);
  ASSERT_EQ(unrooted_result.page.start_bit, 0);
  ASSERT_EQ(unrooted_result.page.retired, 0);

  // The release belongs to the per-object path of a full cycle, recorded with the
  // state the collector had: unmarked, not born in that cycle.
  nrq_gc_sweep_record history[256];
  const size_t recorded = nrq_gc_sweep_history(history, 256);
  bool found = false;
  for (size_t entry = 0; entry < recorded; ++entry) {
    if (history[entry].address != unrooted) continue;
    found = true;
    ASSERT_EQ(history[entry].marked, 0);
    ASSERT_EQ(history[entry].born, 0);
    ASSERT_EQ(history[entry].full, 1);
    ASSERT_EQ(history[entry].whole_page, 0);
  }
  ASSERT_TRUE(found);

  nrq_gc_root_unregister(rooted_slot);
  nrq_gc_root_unregister(filler_slot);
  delete filler_slot;
  delete rooted_slot;
  delete unrooted_slot;

  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_set_generational(0);
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);
}
