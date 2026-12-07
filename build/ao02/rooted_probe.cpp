// AO-02 rooted-allocation probe (out of tree, investigation only).
//
// Opens one compiler-shaped pointer-root frame and then times the rooted
// allocation entry into the same slot. It isolates the per-allocation cost of
// the entry point after the frame is already published, so the difference
// between the validated and trusted variants is the slot-membership lookup.
#include <chrono>
#include <cstdint>
#include <cstdio>

#include "nirqoba/runtime/gc.h"

namespace {

volatile std::uint64_t g_sink = 0;

template <typename Body>
double measure(const char* label, std::uint64_t iterations, Body body) {
  const std::uint64_t warmup = iterations / 10;
  for (std::uint64_t i = 0; i < warmup; ++i) body(i);
  const auto start = std::chrono::steady_clock::now();
  for (std::uint64_t i = 0; i < iterations; ++i) body(i);
  const auto end = std::chrono::steady_clock::now();
  const double ns = std::chrono::duration<double, std::nano>(end - start).count();
  const double per = ns / static_cast<double>(iterations);
  std::printf("%-24s %10.3f ns/op  (%llu ops)\n", label, per,
              static_cast<unsigned long long>(iterations));
  return per;
}

}  // namespace

int main() {
  nrq_gc_disable();

  void* slot = nullptr;
  void* slots[1] = {&slot};
  // One pointer-root slot: slot count, total words, object size, refs, offset.
  const std::size_t descriptor[5] = {1, 4, sizeof(void*), 1, 0};

  nrq_gc_mutator_enter();
  const std::uint64_t marker = nrq_gc_root_frame_open(slots, 1, descriptor);

  measure("rooted alloc", 3000000, [&](std::uint64_t) {
    void* object =
        nrq_gc_allocate_array_typed_rooted(&slot, 1, 16, nullptr, 0);
    g_sink += reinterpret_cast<std::uintptr_t>(object);
  });

  nrq_gc_root_frame_end(marker);
  nrq_gc_mutator_leave();
  std::printf("sink %llu\n", static_cast<unsigned long long>(g_sink));
  return 0;
}
