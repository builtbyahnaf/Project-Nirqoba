// Local diagnostic probe (not part of the build, not committed).
// Times the managed allocation path, deferred publication, and reports the
// process's committed memory next to the heap's usable page capacity.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <windows.h>
#include <psapi.h>

#include "nirqoba/runtime/gc.h"

int main(int argc, char** argv) {
  const size_t count = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 1000000;
  const int rounds = argc > 2 ? std::atoi(argv[2]) : 5;
  const bool rooted = argc > 3 && std::string(argv[3]) == "rooted";
  nrq_gc_mutator_enter();
  nrq_gc_disable();
  if (std::getenv("NRQ_PROBE_NONGEN")) nrq_gc_set_generational(0);
  void* slot = nullptr;
  size_t offset = 0;
  nrq_gc_root_register_typed(&slot, sizeof(void*), &offset, 1);
  nrq_gc_allocate_array_typed_rooted(&slot, 1, 24, &offset, 1);
  nrq_gc_collect();
  for (int round = 0; round < rounds; ++round) {
    auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < count; ++i) {
      if (rooted)
        nrq_gc_allocate_array_typed_rooted(&slot, 1, 24, &offset, 1);
      else
        slot = nrq_gc_allocate_array_typed(1, 24, &offset, 1);
    }
    auto t1 = std::chrono::steady_clock::now();
    nrq_gc_collect();
    auto t2 = std::chrono::steady_clock::now();
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    GetProcessMemoryInfo(GetCurrentProcess(),
                         reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                         sizeof(pmc));
    std::printf(
        "ALLOC_MS %.3f COLLECT_MS %.3f PAGES %zu COMMIT_MB %.1f PEAK_WS_MB %.1f\n",
        std::chrono::duration<double, std::milli>(t1 - t0).count(),
        std::chrono::duration<double, std::milli>(t2 - t1).count(),
        nrq_gc_page_count(), pmc.PrivateUsage / (1024.0 * 1024.0),
        pmc.PeakWorkingSetSize / (1024.0 * 1024.0));
  }
  nrq_gc_mutator_leave();
  return 0;
}
