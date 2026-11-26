// Attribution for an object that appears to stop being managed while the
// collector is still marking. The claim under test is that nothing in the
// preparation path releases live storage: publication, TLAB-tail release, spare
// runs and page recycling all preserve an object that the snapshot can still
// reach. The object examined here is deliberately unreachable at the full cycle,
// so the only operation allowed to release it is that cycle's own sweep, through
// the per-object path - never the whole-page path, because the page is full of
// live objects, and never at preparation time.
//
// The phase tag is read after the state it labels. Reading it first is how the
// earlier observation was misread: the tag names a phase that has already moved
// on by the time a second query runs, so an object reclaimed by the sweep looks
// like an object reclaimed during marking.

#include "test_harness.h"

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
constexpr int kFillerBeforeChild = 18432;
constexpr int kFillerAfterChild = 12288;
constexpr uint64_t kChildStamp = 4242;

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

struct Snapshot {
  nrq_gc_page_state page{};
  int managed = 0;
  int phase = 0;
};

// State first, phase last: the phase can advance between the two, and only a
// tag read after the state can be attributed to it.
Snapshot take(void* object) {
  Snapshot out;
  nrq_gc_debug_page_state(object, &out.page);
  out.managed = nrq_gc_pointer_is_managed(object);
  out.phase = nrq_gc_debug_phase();
  return out;
}

void report(const char* tag, void* object, const Snapshot& snapshot) {
  std::fprintf(
      stderr,
      "NRQ_PAGE tag=%s addr=%p phase=%d managed=%d resolves=%d ostate=0x%x "
      "startbit=%d page=%llu live=%llu young=%llu marked=%llu born=%llu "
      "pend=%llu uncommitted=%llu ret=%d sp=%d\n",
      tag, object, snapshot.phase, snapshot.managed, snapshot.page.resolves,
      snapshot.page.object_state, snapshot.page.start_bit,
      static_cast<unsigned long long>(snapshot.page.page_index),
      static_cast<unsigned long long>(snapshot.page.live_objects),
      static_cast<unsigned long long>(snapshot.page.young_objects),
      static_cast<unsigned long long>(snapshot.page.marked_objects),
      static_cast<unsigned long long>(snapshot.page.born_this_cycle),
      static_cast<unsigned long long>(snapshot.page.pending_start_count),
      static_cast<unsigned long long>(snapshot.page.uncommitted_objects),
      snapshot.page.retired, snapshot.page.starts_pending);
}

}  // namespace

TEST(GcPrematureReleaseTest, PreparationKeepsLiveYoungObjectsAndOnlyTheSweepReleasesOne) {
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_set_threshold(static_cast<size_t>(64) << 20);
  nrq_gc_collect();

  auto* child_slot = new void*(nullptr);
  auto* filler_slot = new void*(nullptr);
  nrq_gc_root_register(child_slot);
  nrq_gc_root_register(filler_slot);

  // A rooted chain on the pages before the child, then more of it after: the
  // child shares a full page with live objects, so a whole-page reclamation
  // would have to steal live storage, and the per-object path is the only one
  // that can release just the child.
  Cell* filler = allocate_cell(1);
  nrq_gc_root_store(filler_slot, filler);
  for (int index = 1; index < kFillerBeforeChild; ++index) {
    Cell* cell = allocate_cell(static_cast<uint64_t>(index) + 1);
    cell->child = filler;
    filler = cell;
  }
  nrq_gc_root_store(filler_slot, filler);

  Cell* child = allocate_cell(kChildStamp);
  nrq_gc_root_store(child_slot, child);

  for (int index = 0; index < kFillerAfterChild; ++index) {
    Cell* cell = allocate_cell(static_cast<uint64_t>(index) + 50000);
    cell->child = filler;
    filler = cell;
  }
  nrq_gc_root_store(filler_slot, filler);

  const Snapshot built = take(child);
  report("built", child, built);
  ASSERT_EQ(built.managed, 1);
  ASSERT_EQ(built.page.resolves, 1);
  ASSERT_EQ(built.page.start_bit, 1);
  ASSERT_EQ(built.page.starts_pending, 0);
  ASSERT_EQ(built.page.uncommitted_objects, uint64_t{0});
  ASSERT_EQ(built.page.retired, 0);
  ASSERT_TRUE(built.page.live_objects > 1);
  ASSERT_EQ(built.page.young_objects, built.page.live_objects);

  // A minor ages the child and keeps it: publication is exact, so nothing about
  // the object moved except its age.
  nrq_gc_collect_minor();
  const Snapshot after_minor = take(child);
  report("minor", child, after_minor);
  ASSERT_EQ(after_minor.managed, 1);
  ASSERT_EQ(after_minor.page.resolves, 1);
  ASSERT_EQ(after_minor.page.start_bit, 1);
  ASSERT_EQ((after_minor.page.object_state & 2u) != 0, true);
  ASSERT_EQ((after_minor.page.object_state >> 8) & 0xffu, 1u);
  ASSERT_EQ(after_minor.page.live_objects, built.page.live_objects);
  ASSERT_EQ(after_minor.page.young_objects, after_minor.page.live_objects);
  ASSERT_EQ(after_minor.page.marked_objects, uint64_t{0});
  ASSERT_EQ(after_minor.page.born_this_cycle, uint64_t{0});
  ASSERT_EQ(after_minor.page.retired, 0);

  // The program now keeps the child only to link it into a newborn later, so the
  // snapshot below cannot reach it.
  nrq_gc_root_store(child_slot, nullptr);
  nrq_gc_root_unregister(child_slot);

  std::atomic<bool> go{false};
  std::thread collector([&go] {
    while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
    nrq_gc_collect();
  });
  nrq_gc_mutator_enter();
  go.store(true, std::memory_order_release);

  // Walk the boundaries, sampling while each phase is still current. The loop
  // parks at every safepoint so the snapshot can be taken.
  Snapshot preparing{};
  Snapshot marking{};
  bool saw_preparing = false;
  bool saw_marking = false;
  int last = nrq_gc_debug_phase();
  bool started = last != 0;
  for (int spin = 0; spin < 20000000; ++spin) {
    const int phase = nrq_gc_debug_phase();
    if (phase != 0) started = true;
    if (phase != last) {
      if (phase == 1 && !saw_preparing) {
        preparing = take(child);
        report("preparing", child, preparing);
        saw_preparing = true;
      } else if (phase == 2 && !saw_marking) {
        marking = take(child);
        report("marking", child, marking);
        saw_marking = true;
      }
      last = phase;
    }
    if (started && phase == 0) break;
    nrq_gc_safepoint();
    std::this_thread::yield();
  }
  nrq_gc_mutator_leave();
  collector.join();

  // Preparation must not have released anything: the object is intact up to the
  // point the sweep is allowed to decide.
  if (saw_marking) {
    ASSERT_EQ(marking.page.start_bit, 1);
    ASSERT_EQ(marking.page.live_objects, built.page.live_objects);
    ASSERT_EQ(marking.page.retired, 0);
  }

  const Snapshot after = take(child);
  report("after", child, after);
  ASSERT_EQ(after.page.live_objects, built.page.live_objects - 1);
  ASSERT_EQ(after.page.retired, 0);
  ASSERT_EQ(after.page.resolves, 0);
  ASSERT_EQ(after.managed, 0);

  // The release is recorded, and it says what the collector believed: unmarked,
  // not born in the cycle that freed it, and freed by a full cycle.
  nrq_gc_sweep_record history[256];
  const size_t recorded = nrq_gc_sweep_history(history, 256);
  bool found = false;
  for (size_t entry = 0; entry < recorded; ++entry) {
    if (history[entry].address != child) continue;
    found = true;
    ASSERT_EQ(history[entry].marked, 0);
    ASSERT_EQ(history[entry].born, 0);
    ASSERT_EQ(history[entry].full, 1);
    ASSERT_EQ(history[entry].whole_page, 0);
    ASSERT_TRUE(history[entry].live_objects > 1);
  }
  ASSERT_TRUE(found);

  nrq_gc_root_unregister(filler_slot);
  delete child_slot;
  delete filler_slot;
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_set_generational(0);
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);
}
