// Local diagnostic (not part of the build): the AO-06 quantities. A churn
// workload allocates a wave, drops it, and collects, so every round both strands
// reservation tails and hands reclaimed runs back out.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <windows.h>
#include <psapi.h>

#include "nirqoba/runtime/gc.h"

namespace {
double committed_mb() {
  PROCESS_MEMORY_COUNTERS_EX pmc{};
  pmc.cb = sizeof(pmc);
  GetProcessMemoryInfo(GetCurrentProcess(),
                       reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));
  return pmc.PrivateUsage / (1024.0 * 1024.0);
}
double peak_ws_mb() {
  PROCESS_MEMORY_COUNTERS_EX pmc{};
  pmc.cb = sizeof(pmc);
  GetProcessMemoryInfo(GetCurrentProcess(),
                       reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));
  return pmc.PeakWorkingSetSize / (1024.0 * 1024.0);
}
}  // namespace

int main(int argc, char** argv) {
  const int rounds = argc > 1 ? std::atoi(argv[1]) : 6;
  const size_t count = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 100000;
  const size_t bytes = argc > 3 ? std::strtoull(argv[3], nullptr, 10) : 64;
  const bool mix = argc > 4 ? std::atoi(argv[4]) != 0 : true;
  nrq_gc_mutator_enter();
  nrq_gc_set_generational(1);
  nrq_gc_set_threshold(static_cast<size_t>(1) << 30);
  size_t offset = 0;
  void* slot = nullptr;
  nrq_gc_root_register_typed(&slot, sizeof(void*), &offset, 1);
  nrq_gc_collect();

  for (int round = 0; round < rounds; ++round) {
    const uint64_t refills_before = nrq_gc_tlab_refill_count();
    const uint64_t tail_before = nrq_gc_tlab_tail_bytes();
    const uint64_t reused_before = nrq_gc_reused_span_bytes();
    const uint64_t reclaimed_before = nrq_gc_tlab_tail_reclaimed_bytes();
    const uint64_t allocated_before = nrq_gc_get_allocated_bytes();
    const auto start = std::chrono::steady_clock::now();
    for (size_t index = 0; index < count; ++index) {
      // A fifth of the objects are ten times larger, so a slab serves a mixed
      // number of objects and the tail distribution is not degenerate.
      const size_t payload = (mix && index % 5 == 0) ? bytes * 10 : bytes;
      if (!nrq_gc_allocate(payload, nullptr)) return 1;
    }
    const auto finish = std::chrono::steady_clock::now();
    const uint64_t allocated_delta =
        nrq_gc_get_allocated_bytes() - allocated_before;
    const uint64_t reused_delta = nrq_gc_reused_span_bytes() - reused_before;
    slot = nullptr;
    nrq_gc_collect();
    std::printf(
        "R%d ALLOC_MS %.3f refills=%llu tail=%llu max_tail=%llu runs=%zu "
        "pages_with_runs=%zu reused=%llu alloc=%llu reclaimed=%llu pages=%zu "
        "commit=%.1f peak=%.1f\n",
        round + 1, std::chrono::duration<double, std::milli>(finish - start).count(),
        static_cast<unsigned long long>(nrq_gc_tlab_refill_count() - refills_before),
        static_cast<unsigned long long>(nrq_gc_tlab_tail_bytes() - tail_before),
        static_cast<unsigned long long>(nrq_gc_tlab_tail_max_bytes()),
        nrq_gc_free_run_count(), nrq_gc_page_with_runs_count(),
        static_cast<unsigned long long>(reused_delta),
        static_cast<unsigned long long>(allocated_delta),
        static_cast<unsigned long long>(nrq_gc_tlab_tail_reclaimed_bytes() -
                                        reclaimed_before),
        nrq_gc_page_count(), committed_mb(), peak_ws_mb());
  }
  nrq_gc_mutator_leave();
  return 0;
}
