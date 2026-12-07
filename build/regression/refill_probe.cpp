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

// Same shape as the benchmark's make_node: rooted allocation, pin handoff,
// caller unpin.
__declspec(noinline) void* make_node(void** root, int64_t value) {
  const size_t offset = 0;
  void* object = nrq_gc_allocate_array_typed_rooted(root, 1, sizeof(Node), &offset, 1);
  static_cast<Node*>(object)->value = value;
  void* transferred = nrq_gc_pin_transfer(object);
  nrq_gc_unpin(transferred);
  return transferred;
}
}  // namespace

int main() {
  nrq_gc_disable();
  nrq_gc_mutator_enter();
  void* root = nullptr;
  const size_t offset = 0;
  nrq_gc_root_register_typed(&root, sizeof(void*), &offset, 1);

  const uint64_t refill_before = nrq_gc_tlab_refill_count();
  const uint64_t reuse_before = nrq_gc_span_reuse_count();
  const double start = now_ms();
  for (size_t i = 0; i < kCount; ++i) {
    void* node = make_node(&root, static_cast<int64_t>(i));
    root = node;
    if ((i & 4095) == 0) checksum += 1;
  }
  const double elapsed = now_ms() - start;

  const uint64_t refill_after = nrq_gc_tlab_refill_count();
  const uint64_t reuse_after = nrq_gc_span_reuse_count();
  const nrq_gc_allocation_facts facts = nrq_gc_get_allocation_facts();
  nrq_gc_allocation_profile profile{};
  nrq_gc_get_allocation_profile(sizeof(Node), &profile);

  std::printf("alloc                %10.3f ms  %8.2f ns/op\n", elapsed,
              elapsed * 1.0e6 / static_cast<double>(kCount));
  std::printf("tlab refills         %10llu  (%.3f per object)\n",
              static_cast<unsigned long long>(refill_after - refill_before),
              static_cast<double>(refill_after - refill_before) / kCount);
  std::printf("span reuse           %10llu\n",
              static_cast<unsigned long long>(reuse_after - reuse_before));
  std::printf("header bytes         %10zu (instance %zu, shared %zu)\n",
              facts.object_header_bytes, facts.object_instance_bytes,
              facts.object_shared_bytes);
  std::printf("span bytes           %10zu  objects/refill %zu  slack %zu\n",
              profile.span_bytes, profile.objects_per_refill,
              profile.page_slack_bytes);
  std::printf("pages                %10zu  recycled %zu\n", nrq_gc_page_count(),
              nrq_gc_recycled_page_count());
  nrq_gc_root_unregister(&root);
  nrq_gc_mutator_leave();
  return 0;
}
