// The provenance lanes that existed before this test say whether an object was
// offered to the marker and whether it was accepted; both are written by the
// resolution that follows a reference read. That leaves the state a missing edge
// most often lives in unobservable: the marker traced the parent and read a null
// field, so there was never an edge to offer. The two lanes added here record what
// the tracer actually read, on the parent, for the cycle it read it in.
//
// The lanes only exist while NRQ_GC_VISIT_TRACK is set, so the test is a no-op
// without it and the campaign is what sets it.

#include "test_harness.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "nirqoba/runtime/gc.h"

namespace {

struct Cell {
  void* child;
  uint64_t stamp;
};

struct Pair {
  void* first;
  uint64_t first_stamp;
  void* second;
  uint64_t second_stamp;
};

const size_t kChildOffset[] = {0};
const size_t kPairOffsets[] = {0, 16};

const nrq_object_layout* cell_layout() {
  static const nrq_object_layout* layout = [] {
    return nrq_gc_layout_intern(sizeof(Cell), 0, nullptr, kChildOffset, 1);
  }();
  return layout;
}

const nrq_object_layout* pair_layout() {
  static const nrq_object_layout* layout = [] {
    return nrq_gc_layout_intern(sizeof(Pair), 0, nullptr, kPairOffsets, 2);
  }();
  return layout;
}

template <typename T>
T* allocate(const nrq_object_layout* layout) {
  auto* object = static_cast<T*>(nrq_gc_allocate_layout(layout));
  if (!object) {
    std::fprintf(stderr, "NRQ_TEST_ALLOCATION_FAILED\n");
    std::abort();
  }
  std::memset(object, 0, sizeof(T));
  return object;
}

// Bit 10: the tracer read a null reference field on this object. Bit 11: it read a
// non-null one. Both come from the cycle that just ended.
constexpr int kSawNullField = 1024;
constexpr int kSawEdge = 2048;

}  // namespace

TEST(GcTraceProvenanceTest, TracerRecordsTheFieldValueItReadOnTheParent) {
  if (std::getenv("NRQ_GC_VISIT_TRACK") == nullptr) {
    std::fprintf(stderr,
                 "NRQ_TRACE_PROVENANCE no-op: set NRQ_GC_VISIT_TRACK to record\n");
    return;
  }

  nrq_gc_disable();
  nrq_gc_set_threshold(static_cast<size_t>(64) << 20);
  nrq_gc_collect();

  auto* slot = new void*(nullptr);
  nrq_gc_root_register(slot);

  // Traced with a null field: the marker walked the parent and found no edge.
  Cell* parent = allocate<Cell>(cell_layout());
  parent->stamp = 1;
  nrq_gc_root_store(slot, parent);
  nrq_gc_collect();
  const int null_state = nrq_gc_debug_object_state(parent);
  std::fprintf(stderr, "NRQ_TRACE_PROVENANCE null_field state=%d\n", null_state);
  ASSERT_EQ((null_state & kSawNullField) != 0, true);
  ASSERT_EQ((null_state & kSawEdge) != 0, false);

  // The edge is installed before the next trace: now the same parent must report
  // a non-null field, and the child stays reachable through it.
  Cell* child = allocate<Cell>(cell_layout());
  child->stamp = 2;
  void* value = child;
  nrq_gc_root_copy(parent, &value, sizeof(value));
  nrq_gc_root_store(slot, parent);
  nrq_gc_collect();
  const int edge_state = nrq_gc_debug_object_state(parent);
  std::fprintf(stderr, "NRQ_TRACE_PROVENANCE edge state=%d child=%d\n",
               edge_state, nrq_gc_pointer_is_managed(child));
  ASSERT_EQ((edge_state & kSawEdge) != 0, true);
  ASSERT_EQ(nrq_gc_pointer_is_managed(child), 1);

  // Two reference fields, one empty and one set, on one object: the lanes are per
  // observation, so both bits are set rather than one standing in for the record.
  auto* pair = allocate<Pair>(pair_layout());
  pair->first_stamp = 3;
  pair->second_stamp = 4;
  void* second = allocate<Cell>(cell_layout());
  pair->second = second;
  nrq_gc_root_store(slot, pair);
  nrq_gc_collect();
  const int pair_state = nrq_gc_debug_object_state(pair);
  std::fprintf(stderr, "NRQ_TRACE_PROVENANCE pair state=%d\n", pair_state);
  ASSERT_EQ((pair_state & kSawNullField) != 0, true);
  ASSERT_EQ((pair_state & kSawEdge) != 0, true);
  ASSERT_EQ(nrq_gc_pointer_is_managed(second), 1);

  nrq_gc_root_unregister(slot);
  delete slot;
  nrq_gc_collect();
  nrq_gc_collect();
  nrq_gc_enable();
  nrq_gc_set_threshold(1024 * 1024);
}
