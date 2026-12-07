#include "nirqoba/runtime/gc.h"
#include <stdio.h>
#include <windows.h>
#include <psapi.h>
static void run(size_t payload, size_t count) {
  nrq_gc_enable();
  nrq_gc_set_threshold(1ull << 40);
  static void* slots[100000];
  for (size_t i = 0; i < count; ++i) {
    slots[i] = nrq_gc_allocate(payload, nullptr);
    nrq_gc_root_register(&slots[i]);
    if (i % 64 == 63) nrq_gc_root_unregister(&slots[i]); /* keep every 64th rooted */
  }
  (void)slots;
  PROCESS_MEMORY_COUNTERS pmc{};
  GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
  nrq_gc_allocation_facts facts = nrq_gc_get_allocation_facts();
  printf("payload=%zu count=%zu header=%zu pages=%zu commit=%.2f MB (%.2fx payload)\n",
         payload, count, facts.object_header_bytes, nrq_gc_page_count(),
         pmc.PagefileUsage / 1048576.0,
         (double)pmc.PagefileUsage / (double)(payload * count));
  for (size_t i = 0; i < count; ++i)
    if (i % 64 != 63) nrq_gc_root_unregister(&slots[i]);
}
int main() {
  run(64, 100000);
  run(8, 100000);
  run(4096, 20000);
  return 0;
}
