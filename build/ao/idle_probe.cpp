// Local diagnostic (not part of the build): what the heap still holds after it
// stops allocating, and what a later wave costs.
#include <cstdio>

#include <windows.h>
#include <psapi.h>

#include "nirqoba/runtime/gc.h"

static double private_mb() {
  PROCESS_MEMORY_COUNTERS_EX pmc{};
  pmc.cb = sizeof(pmc);
  GetProcessMemoryInfo(GetCurrentProcess(),
                       reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                       sizeof(pmc));
  return pmc.PrivateUsage / (1024.0 * 1024.0);
}

void report(const char* tag) {
  std::printf("%-22s pages=%zu recycled=%zu commit=%.1f MB\n", tag,
              nrq_gc_page_count(), nrq_gc_recycled_page_count(), private_mb());
}

int main() {
  nrq_gc_disable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  nrq_gc_collect();
  report("start");
  for (int index = 0; index < 1000000; ++index) nrq_gc_allocate(48, nullptr);
  report("wave");
  nrq_gc_collect();
  report("after collect 1");
  nrq_gc_collect();
  report("after collect 2");
  for (int index = 0; index < 1000000; ++index) nrq_gc_allocate(48, nullptr);
  report("wave again");
  nrq_gc_collect();
  nrq_gc_collect();
  report("idle again");
  return 0;
}
