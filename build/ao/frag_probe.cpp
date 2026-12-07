// Local diagnostic (not part of the build): creates a heap where every page keeps a
// few live objects, so reclaimed runs are short, then times a second allocation wave
// and counts slab refills.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <windows.h>
#include <psapi.h>

#include "nirqoba/runtime/gc.h"

int main(int argc, char** argv) {
  const size_t count = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 200000;
  const size_t bytes = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 64;
  nrq_gc_mutator_enter();
  nrq_gc_disable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  size_t offset = 0;
  void* slot = nullptr;
  nrq_gc_root_register_typed(&slot, sizeof(void*), &offset, 1);
  nrq_gc_collect();

  std::vector<void*> kept;
  kept.reserve(count / 4);
  const auto w0 = std::chrono::steady_clock::now();
  for (size_t index = 0; index < count; ++index) {
    void* object = nrq_gc_allocate(bytes, nullptr);
    if (!object) {
      std::printf("allocation failed\n");
      return 1;
    }
    if (index % 4 == 0) {
      nrq_gc_pin(object);
      kept.push_back(object);
    }
  }
  const auto w1 = std::chrono::steady_clock::now();
  nrq_gc_collect();
  std::printf("WAVE1_MS %.3f", std::chrono::duration<double, std::milli>(w1 - w0).count());
  const uint64_t refills_after_collect = nrq_gc_tlab_refill_count();
  std::printf(" ", 0); std::printf("live=%llu pages=%zu refills=%llu\n",
              static_cast<unsigned long long>(nrq_gc_get_live_objects()),
              nrq_gc_page_count(),
              static_cast<unsigned long long>(refills_after_collect));

  // Second wave into the fragmented heap. It cannot reuse the short runs for a
  // whole slab, so this is where refill cost shows up.
  const auto t0 = std::chrono::steady_clock::now();
  for (size_t index = 0; index < count; ++index) nrq_gc_allocate(bytes, nullptr);
  const auto t1 = std::chrono::steady_clock::now();
  PROCESS_MEMORY_COUNTERS_EX pmc{};
  pmc.cb = sizeof(pmc);
  GetProcessMemoryInfo(GetCurrentProcess(),
                       reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                       sizeof(pmc));
  std::printf("ALLOC_MS %.3f refills=%llu new_refills=%llu pages=%zu commit=%.1f\n",
              std::chrono::duration<double, std::milli>(t1 - t0).count(),
              static_cast<unsigned long long>(nrq_gc_tlab_refill_count()),
              static_cast<unsigned long long>(nrq_gc_tlab_refill_count() -
                                              refills_after_collect),
              nrq_gc_page_count(), pmc.PrivateUsage / (1024.0 * 1024.0));
  for (void* object : kept) nrq_gc_unpin(object);
  nrq_gc_mutator_leave();
  return 0;
}
