// Focused BO-05 boundary probe.
//
// This file is evidence for the BO-05 investigation, not part of the shipped
// runtime or compiler. It links the production runtime archive exactly as
// generated code does (external calls, no LTO) and measures the per-entry cost
// of the root-protocol calls that remain on the Stress Test 2 build path.
//
// It deliberately does not allocate inside the timed loops: allocation is a
// heap operation, not a call-boundary cost, and the BO-05 question is what the
// call boundary itself costs after BO-01/BO-02.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "nirqoba/runtime/gc.h"

extern "C" void nrq_boundary_noop(void* a, void* b);

namespace {

volatile std::uint64_t g_sink = 0;

// Two-slot pointer frame matching the shape the compiler emits for a
// two-reference activation. descriptor[0] = slot count, descriptor[1] = total
// words, then (object size, reference count, offsets...) per slot.
const std::size_t kDescriptor[8] = {2, 8, 8, 1, 0, 8, 1, 0};

template <typename Body>
double measure(const char* label, std::uint64_t iterations, Body body) {
  const std::uint64_t warmup = iterations / 10;
  for (std::uint64_t i = 0; i < warmup; ++i) body(i);
  const auto start = std::chrono::steady_clock::now();
  for (std::uint64_t i = 0; i < iterations; ++i) body(i);
  const auto end = std::chrono::steady_clock::now();
  const double ns = std::chrono::duration<double, std::nano>(end - start).count();
  const double per = ns / static_cast<double>(iterations);
  std::printf("%-28s %10.3f ns/op  (%llu ops)\n", label, per,
              static_cast<unsigned long long>(iterations));
  return per;
}

}  // namespace

int main() {
  nrq_gc_disable();

  void* root0 = nullptr;
  void* root1 = nullptr;
  void* slots[2] = {&root0, &root1};
  void* store_slot = nullptr;
  // Register a one-word pointer root, the form the compiler uses for a managed
  // local; the typed entry requires a non-empty descriptor.
  const std::size_t pointer_offset = 0;
  nrq_gc_root_register_typed(&store_slot, sizeof(void*), &pointer_offset, 1);

  // A real managed object for the pin/unpin pair. It is never collected because
  // automatic collection is disabled and this probe never calls collect.
  void* object = nrq_gc_allocate_array_typed(1, 24, nullptr, 0);

  nrq_gc_mutator_enter();

  measure("noop call", 20000000, [](std::uint64_t i) {
    nrq_boundary_noop(reinterpret_cast<void*>(i), nullptr);
  });

  measure("frame_open + frame_end", 5000000, [&](std::uint64_t) {
    const std::uint64_t marker = nrq_gc_root_frame_open(slots, 2, kDescriptor);
    nrq_gc_root_frame_end(marker);
  });

  measure("frame_begin + frame_end", 5000000, [&](std::uint64_t) {
    const std::uint64_t marker = nrq_gc_root_frame_begin();
    nrq_gc_root_frame_end(marker);
  });

  measure("split begin+register+end", 5000000, [&](std::uint64_t) {
    const std::uint64_t marker = nrq_gc_root_frame_begin();
    nrq_gc_root_register_frame_static(slots, 2, kDescriptor);
    nrq_gc_root_frame_end(marker);
  });

  // Alternate two distinct non-null values so the "same referent" early return
  // in nrq_gc_root_store does not run.
  void* value_a = object;
  void* value_b = reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(object) + 8);
  measure("root_store (alternating)", 20000000, [&](std::uint64_t i) {
    nrq_gc_root_store(&store_slot, (i & 1) ? value_b : value_a);
  });

  measure("pin_transfer + unpin", 20000000, [&](std::uint64_t) {
    void* pinned = nrq_gc_pin_transfer(object);
    nrq_gc_unpin(pinned);
  });

  // Leaf activation minus allocation: open, publish, transfer, release, end.
  measure("leaf protocol (no alloc)", 5000000, [&](std::uint64_t i) {
    const std::uint64_t marker = nrq_gc_root_frame_open(slots, 2, kDescriptor);
    nrq_gc_root_store(&root0, (i & 1) ? value_b : value_a);
    void* pinned = nrq_gc_pin_transfer((i & 1) ? value_b : value_a);
    nrq_gc_unpin(pinned);
    nrq_gc_root_frame_end(marker);
  });

  // Internal activation minus allocation and recursion: three publishes, two
  // handoffs, frame open/end. This is the remaining per-node protocol cost.
  measure("node protocol (no alloc)", 3000000, [&](std::uint64_t i) {
    const std::uint64_t marker = nrq_gc_root_frame_open(slots, 2, kDescriptor);
    nrq_gc_root_store(&root0, (i & 1) ? value_b : value_a);
    nrq_gc_root_store(&root1, (i & 1) ? value_a : value_b);
    nrq_gc_root_store(&root1, (i & 1) ? value_b : value_a);
    void* first = nrq_gc_pin_transfer((i & 1) ? value_a : value_b);
    nrq_gc_unpin(first);
    void* second = nrq_gc_pin_transfer((i & 1) ? value_b : value_a);
    nrq_gc_unpin(second);
    nrq_gc_root_frame_end(marker);
  });

  nrq_gc_root_unregister(&store_slot);
  nrq_gc_mutator_leave();
  g_sink = 1;
  return 0;
}
