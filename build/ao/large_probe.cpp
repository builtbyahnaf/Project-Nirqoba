// Local diagnostic (not part of the build): times allocation of objects larger
// than a GC page, which take the large-page path rather than a page slot.
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include <windows.h>
#include <psapi.h>

#include "nirqoba/runtime/gc.h"

int main(int argc, char** argv) {
  const size_t count = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 2000;
  const size_t bytes = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 100000;
  const int rounds = argc > 3 ? std::atoi(argv[3]) : 3;
  nrq_gc_mutator_enter();
  nrq_gc_disable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  size_t offset = 0;
  void* slot = nullptr;
  nrq_gc_root_register_typed(&slot, sizeof(void*), &offset, 1);
  nrq_gc_collect();
  for (int round = 0; round < rounds; ++round) {
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t index = 0; index < count; ++index)
      nrq_gc_allocate_array_typed_rooted(&slot, 1, bytes, &offset, 1);
    const auto t1 = std::chrono::steady_clock::now();
    nrq_gc_collect();
    const auto t2 = std::chrono::steady_clock::now();
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    GetProcessMemoryInfo(GetCurrentProcess(),
                         reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                         sizeof(pmc));
    std::printf("ALLOC_MS %.3f COLLECT_MS %.3f PAGES %zu COMMIT_MB %.1f\n",
                std::chrono::duration<double, std::milli>(t1 - t0).count(),
                std::chrono::duration<double, std::milli>(t2 - t1).count(),
                nrq_gc_page_count(), pmc.PrivateUsage / (1024.0 * 1024.0));
  }
  nrq_gc_mutator_leave();
  return 0;
}
