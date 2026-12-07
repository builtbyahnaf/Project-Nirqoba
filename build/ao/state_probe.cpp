#include "nirqoba/runtime/gc.h"
#include <cstdio>
struct Node { void* a; void* b; };
static void trace_node(void*, size_t, nrq_gc_visit_fn, void*) {}
int main() {
  nrq_gc_enable();
  std::printf("generational=%d\n", nrq_gc_is_generational());
  void* slot = nrq_gc_allocate(sizeof(Node), trace_node);
  std::printf("fresh 0x%02x managed=%d\n", nrq_gc_object_state_bits(slot),
              nrq_gc_pointer_is_managed(slot));
  nrq_gc_root_register(&slot);
  nrq_gc_collect();
  std::printf("after1 0x%02x managed=%d\n", nrq_gc_object_state_bits(slot),
              nrq_gc_pointer_is_managed(slot));
  nrq_gc_collect();
  std::printf("after2 0x%02x\n", nrq_gc_object_state_bits(slot));
  nrq_gc_root_unregister(reinterpret_cast<void**>(&slot));
  nrq_gc_collect();
  std::printf("afterfree 0x%02x managed=%d\n", nrq_gc_object_state_bits(slot),
              nrq_gc_pointer_is_managed(slot));
  return 0;
}
