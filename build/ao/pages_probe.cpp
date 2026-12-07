// Local diagnostic (not part of the build): follows the unit test's shape and
// prints the page and span counters after each step.
#include <cstdio>

#include "nirqoba/runtime/gc.h"

void report(const char* tag) {
  std::printf("%-24s pages=%zu recycled=%zu span_reuse=%llu live=%llu\n", tag,
              nrq_gc_page_count(), nrq_gc_recycled_page_count(),
              static_cast<unsigned long long>(nrq_gc_span_reuse_count()),
              static_cast<unsigned long long>(nrq_gc_get_live_objects()));
}

int main() {
  nrq_gc_disable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  nrq_gc_collect();
  report("start");
  for (int index = 0; index < 2048; ++index) nrq_gc_allocate(48, nullptr);
  report("wave 1");
  nrq_gc_collect();
  report("after collect");
  for (int index = 0; index < 1024; ++index) nrq_gc_allocate(48, nullptr);
  report("wave 2");
  return 0;
}
