#include "nirqoba/runtime/gc.h"
#include <chrono>
#include <cstddef>
#include <cstdio>

struct L { void* a; void* b; void* c; void* d; };

int main() {
  nrq_gc_disable();
  const size_t o1[] = {offsetof(L, a)};
  const size_t o2[] = {offsetof(L, a), offsetof(L, b)};
  const size_t o3[] = {offsetof(L, c)};
  const size_t o4[] = {offsetof(L, c), offsetof(L, d)};
  const size_t* tables[4] = {o1, o2, o3, o4};
  const size_t counts[4] = {1, 2, 1, 2};
  constexpr int kRounds = 200000;
  const auto start = std::chrono::steady_clock::now();
  for (int round = 0; round < kRounds; ++round) {
    for (int index = 0; index < 4; ++index) {
      void* object = nrq_gc_allocate_array_typed(
          1, sizeof(L), tables[index], counts[index]);
      if (!object) return 2;
    }
  }
  const auto end = std::chrono::steady_clock::now();
  const double ns = std::chrono::duration<double, std::nano>(end - start).count() /
                    (kRounds * 4.0);
  std::printf("%.3f ns/allocation\n", ns);
  return 0;
}
