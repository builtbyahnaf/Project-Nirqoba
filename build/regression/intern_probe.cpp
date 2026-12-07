#define NOMINMAX
#include "nirqoba/runtime/gc.h"

#include <cstdio>
#include <cstdint>
#include <windows.h>

namespace {
double now_ms() {
  static LARGE_INTEGER frequency{};
  static bool initialized = false;
  if (!initialized) {
    QueryPerformanceFrequency(&frequency);
    initialized = true;
  }
  LARGE_INTEGER counter{};
  QueryPerformanceCounter(&counter);
  return static_cast<double>(counter.QuadPart) * 1000.0 /
         static_cast<double>(frequency.QuadPart);
}
constexpr size_t kCount = 1'000'000;
const size_t kOffset = 0;
volatile const void* sink;
}  // namespace

int main() {
  // Warm both shapes: one is the object layout (payload 16), the other the
  // pointer-root layout (payload 8). These are the two the benchmark alternates.
  sink = nrq_gc_layout_intern(sizeof(void*) * 2, 0, nullptr, &kOffset, 1);
  sink = nrq_gc_layout_intern(sizeof(void*), sizeof(void*), nullptr, &kOffset, 1);

  for (int sample = 0; sample < 3; ++sample) {
    double start = now_ms();
    for (size_t i = 0; i < kCount; ++i)
      sink = nrq_gc_layout_intern(sizeof(void*) * 2, 0, nullptr, &kOffset, 1);
    double elapsed = now_ms() - start;
    std::printf("%-34s %8.2f ns/op\n", "intern hit, object shape",
                elapsed * 1.0e6 / kCount);

    start = now_ms();
    for (size_t i = 0; i < kCount; ++i)
      sink = nrq_gc_layout_intern(sizeof(void*), sizeof(void*), nullptr,
                                  &kOffset, 1);
    elapsed = now_ms() - start;
    std::printf("%-34s %8.2f ns/op\n", "intern hit, root shape",
                elapsed * 1.0e6 / kCount);

    start = now_ms();
    for (size_t i = 0; i < kCount; ++i) {
      sink = nrq_gc_layout_intern(sizeof(void*) * 2, 0, nullptr, &kOffset, 1);
      sink = nrq_gc_layout_intern(sizeof(void*), sizeof(void*), nullptr,
                                  &kOffset, 1);
    }
    elapsed = now_ms() - start;
    std::printf("%-34s %8.2f ns/pair\n", "alternating the two shapes",
                elapsed * 1.0e6 / kCount);
  }
  return 0;
}
