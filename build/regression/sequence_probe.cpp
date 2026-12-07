#define NOMINMAX
#include "nirqoba/runtime/gc.h"

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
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
struct Node { void* next; int64_t value; };
constexpr size_t kCount = 1'000'000;
volatile int64_t checksum;

void* g_sink;

void report(const char* mode, double elapsed) {
  std::printf("%-14s %10.3f ms  %8.2f ns/op\n", mode, elapsed,
              elapsed * 1.0e6 / static_cast<double>(kCount));
}

// The exact call sequence the 0.371 compiler emits for make_node plus its
// caller, but as a single loop so every part can be switched off.
double run(const char* mode) {
  void* root = nullptr;
  void* extra = nullptr;
  const size_t offset = 0;
  nrq_gc_root_register_typed(&root, sizeof(void*), &offset, 1);
  nrq_gc_root_register_typed(&extra, sizeof(void*), &offset, 1);
  nrq_gc_mutator_enter();

  const bool frame = std::strstr(mode, "noframe") == nullptr;
  const bool alloc = std::strstr(mode, "noalloc") == nullptr;
  const bool pin = std::strstr(mode, "nopin") == nullptr;
  const bool stores = std::strstr(mode, "nostore") == nullptr;

  const double start = now_ms();
  for (size_t i = 0; i < kCount; ++i) {
    uint64_t marker = 0;
    void* slot = nullptr;
    if (frame) {
      marker = nrq_gc_root_frame_begin();
      nrq_gc_root_register_typed(&slot, sizeof(void*), &offset, 1);
    }
    void* object = static_cast<Node*>(root);
    if (alloc) {
      object = frame
                   ? nrq_gc_allocate_array_typed_rooted(&slot, 1, sizeof(Node),
                                                        &offset, 1)
                   : nrq_gc_allocate_array_typed(1, sizeof(Node), &offset, 1);
      static_cast<Node*>(object)->value = static_cast<int64_t>(i);
    }
    void* transferred = object;
    if (pin) transferred = nrq_gc_pin_transfer(object);
    if (frame) nrq_gc_root_frame_end(marker);
    if (pin) nrq_gc_unpin(transferred);
    if (stores) {
      nrq_gc_root_store(&root, transferred);
      if (root) nrq_gc_root_store(&static_cast<Node*>(root)->next, nullptr);
      nrq_gc_safepoint();
    }
    g_sink = transferred;
  }
  const double elapsed = now_ms() - start;
  nrq_gc_mutator_leave();
  nrq_gc_root_unregister(&extra);
  nrq_gc_root_unregister(&root);
  return elapsed;
}
}  // namespace

int main() {
  nrq_gc_disable();
  const char* modes[] = {"full", "noframe", "noalloc", "nopin", "nostore"};
  for (const char* mode : modes) {
    double best = 1e18;
    for (int sample = 0; sample < 3; ++sample) {
      nrq_gc_collect();
      best = std::min(best, run(mode));
    }
    report(mode, best);
  }
  return 0;
}
