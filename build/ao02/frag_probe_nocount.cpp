// Same workload as build/ao/frag_probe.cpp but without the refill counter, so a
// runtime revision that predates nrq_gc_tlab_refill_count() can still be timed.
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
  nrq_gc_collect();
  std::printf("live=%llu pages=%zu\n",
              static_cast<unsigned long long>(nrq_gc_get_live_objects()),
              nrq_gc_page_count());

  const auto t0 = std::chrono::steady_clock::now();
  for (size_t index = 0; index < count; ++index) nrq_gc_allocate(bytes, nullptr);
  const auto t1 = std::chrono::steady_clock::now();
  PROCESS_MEMORY_COUNTERS_EX pmc{};
  pmc.cb = sizeof(pmc);
  GetProcessMemoryInfo(GetCurrentProcess(),
                       reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                       sizeof(pmc));
  std::printf("ALLOC_MS %.3f pages=%zu commit=%.1f\n",
              std::chrono::duration<double, std::milli>(t1 - t0).count(),
              nrq_gc_page_count(), pmc.PrivateUsage / (1024.0 * 1024.0));
  for (void* object : kept) nrq_gc_unpin(object);
  nrq_gc_mutator_leave();
  return 0;
}
