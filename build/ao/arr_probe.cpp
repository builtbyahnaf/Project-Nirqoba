#include "nirqoba/runtime/gc.h"
#include <chrono>
#include <cstdio>
#include <vector>
struct Elem { void* a; void* b; unsigned long long c; };
static void trace_elem(void* o, size_t bytes, nrq_gc_visit_fn visit, void* ctx) {
  auto* e = static_cast<Elem*>(o);
  visit(e->a, ctx);
  (void)bytes;
}
int main() {
  nrq_gc_enable();
  nrq_gc_set_threshold(1ull << 42);
  const size_t offsets[] = {0, 8};
  const int rounds = 3, n = 300000;
  double best = 1e9;
  for (int r = 0; r < rounds; ++r) {
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) {
      void* p = nrq_gc_allocate_array_typed(4, sizeof(Elem), offsets, 2);
      if (!p) return 1;
    }
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    if (ms < best) best = ms;
    std::printf("round %d %.2f ms\n", r, ms);
  }
  std::printf("best %.2f ms for %d arrays\n", best, n);
  return 0;
}
