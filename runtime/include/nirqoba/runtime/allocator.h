// Selectable explicit allocators used by `memory.allocate<T>`.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NrqAllocatorKind {
  NRQ_ALLOCATOR_GENERAL = 0,
  NRQ_ALLOCATOR_POOL = 1,
  NRQ_ALLOCATOR_ARENA = 2,
  NRQ_ALLOCATOR_STACK = 3,
  NRQ_ALLOCATOR_SLAB = 4,
  NRQ_ALLOCATOR_BUDDY = 5,
  NRQ_ALLOCATOR_FREE_LIST = 6,
  NRQ_ALLOCATOR_TLSF = 7,
  NRQ_ALLOCATOR_CUSTOM = 8
} NrqAllocatorKind;

typedef void* (*NrqCustomAllocateFn)(void* context, size_t bytes,
                                     size_t alignment);
typedef void (*NrqCustomDeallocateFn)(void* context, void* pointer,
                                      size_t bytes, size_t alignment);
typedef void (*NrqCustomAllocatorDestroyFn)(void* context);

// The runtime serializes callbacks per allocator instance, outside the global
// registry lock for allocation work. Callbacks must not re-enter APIs on the
// same allocator and must pair each pointer with its original size and
// alignment. The runtime copies this table at registration time.
typedef struct NrqCustomAllocatorVTable {
  void* context;
  NrqCustomAllocateFn allocate;
  NrqCustomDeallocateFn deallocate;
  NrqCustomAllocatorDestroyFn destroy;
} NrqCustomAllocatorVTable;

// Report produced by `memory.profiler.capture()`.
//
// The first nine fields describe counters accumulated since
// `nrq_memory_profiler_start`. The remaining fields answer the Phase 6.9
// profiling requirements: region occupancy (free bytes, largest single request
// a region can still serve, and the fragmentation estimate derived from the
// difference), the allocation-size distribution, and the bytes currently held
// by each allocator kind.
//
// Region occupancy is sampled at capture time and can only describe allocators
// whose free space is enumerable (pool, slab, arena, stack, buddy, free-list
// and TLSF). The general-purpose and custom allocators report zero because
// inspecting their backing heaps would require non-portable heap walking; zero
// therefore means "not measurable", not "no free space".
//
// `fragmentation_bytes` is an estimate: free bytes that cannot serve the
// largest single request. It is not a percentage and it ignores virtual
// address-space fragmentation outside the runtime's regions.
typedef struct NrqMemoryProfile {
  uint64_t current_bytes;
  uint64_t total_bytes;
  uint64_t peak_bytes;
  uint64_t allocations;
  uint64_t deallocations;
  uint64_t gc_allocated_bytes;
  uint64_t gc_collected_bytes;
  uint64_t gc_collections;
  uint64_t gc_live_objects;
  uint64_t free_bytes;
  uint64_t fragmentation_bytes;
  uint64_t largest_free_block;
  uint64_t largest_allocation;
  uint64_t allocations_le_64;
  uint64_t allocations_le_256;
  uint64_t allocations_le_1024;
  uint64_t allocations_le_4096;
  uint64_t allocations_le_65536;
  uint64_t allocations_gt_65536;
  uint64_t general_bytes;
  uint64_t pool_bytes;
  uint64_t arena_bytes;
  uint64_t stack_bytes;
  uint64_t slab_bytes;
  uint64_t buddy_bytes;
  uint64_t free_list_bytes;
  uint64_t tlsf_bytes;
  uint64_t custom_bytes;
} NrqMemoryProfile;

// `capacity` is the fixed region size for arena, stack, buddy, free-list, and
// TLSF allocators; it is the largest object size for pool and slab allocators.
void* nrq_allocator_create(NrqAllocatorKind kind, size_t capacity);
void* nrq_allocator_create_custom(const NrqCustomAllocatorVTable* callbacks);
int32_t nrq_allocator_destroy(void* allocator);
// Resets allocator storage only when it has no live allocations and no
// allocation operation is in flight. Returns zero without invalidating live
// owners when the allocator is busy.
int32_t nrq_allocator_reset(void* allocator);
// Bulk arena/pool reset and destruction. Unlike `nrq_allocator_reset`, these
// invalidate live allocations belonging to the region and release its backing
// storage without running per-object destructors. Compiler-side arena checking
// rejects a reset/destroy while a value or borrow is still live; the runtime
// still refuses when an allocation operation is in flight.
int32_t nrq_arena_reset(void* allocator);
int32_t nrq_arena_destroy(void* allocator);
int32_t nrq_memory_allocator_kind(uint64_t allocator_handle);
void* nrq_memory_get_allocator(void);
void* nrq_memory_use_allocator(void* allocator);
void* nrq_memory_allocate(size_t bytes, size_t alignment);
void* nrq_memory_allocate_array(size_t count, size_t element_size,
                                size_t alignment);
// Allocates a contiguous array from a specific explicit allocator handle.
// The returned storage is registered with that allocator, so the normal
// owned-array release path returns it to the same allocator domain.
void* nrq_memory_allocate_array_from(void* allocator, size_t count,
                                     size_t element_size, size_t alignment);
void nrq_memory_array_bounds_check(uint64_t index, uint64_t length);
// Cold failure path used by optimized inline bounds checks. Never returns.
#ifdef __cplusplus
[[noreturn]]
#endif
void nrq_memory_array_bounds_fail(void);
void nrq_memory_array_range_check(uint64_t start, uint64_t count, uint64_t length);
void* nrq_memory_shared_allocate(size_t bytes, size_t alignment);
// Shared allocation whose storage contains managed references. The descriptor
// is registered as a GC root and is removed on the final shared release. The
// registration lives in the collector's global root table, so it outlives the
// allocating activation and the final release can remove it from any thread.
// `object_size` must not exceed `bytes`; the described region is zeroed before
// it becomes a root, because a block recycled from the thread cache still holds
// its previous owner's bytes. Returns null when the descriptor is out of range.
void* nrq_memory_shared_allocate_rooted(size_t bytes, size_t alignment,
                                        size_t object_size,
                                        const size_t* reference_offsets,
                                        size_t reference_count);
void* nrq_memory_shared_retain(void* pointer);
int32_t nrq_memory_shared_release(void* pointer);

// Registers one field teardown for a shared payload. `context` uses the same
// encoding the arena and pool registries use (the field's pointer word with the
// release kind in the three low bits), so one destructor reads it and nothing
// crosses the boundary as a function pointer.
//
// The record is consumed by the payload's final release, which is the only release
// that frees the storage: a release that merely decrements the count leaves the
// fields alone, because another owner still reads them. Returns one when the record
// was made, zero when the payload or context is null.
int32_t nrq_memory_shared_register_teardown(void* object, void* context);
// Registers the payload's own destructor. The final release runs it before the
// field teardowns it also holds, so a `Drop` implementation is the last code that
// sees the payload whole. A release that only decrements the count leaves it
// alone, because another owner still reads the payload.
// The payload's destructor travels as an opaque context, the same shape the
// field teardown registration takes, so both records read the same way.
int32_t nrq_memory_shared_register_drop(void* object, void* drop);
uint64_t nrq_memory_shared_count(void* pointer);
void* nrq_memory_allocate_from(void* allocator, size_t bytes, size_t alignment);
// Arena fast path: bump allocation without a per-object ownership record. The
// value cannot be released individually; reset/destroy owns its whole lifetime.
// Pool allocations continue to use the registered path because release needs
// the allocator identity.
void* nrq_arena_allocate(void* allocator, size_t bytes, size_t alignment);
void nrq_memory_deallocate_checked(void* pointer);
// Resizes an explicit allocation, preserving the allocator identity and the
// alignment recorded at allocation time. Contents survive up to the smaller of
// the old and new sizes. A null result means the request failed and the
// original allocation is still valid and owned by the caller; `bytes == 0`
// releases the allocation and also returns null. A null pointer behaves like a
// fresh allocation from the active allocator. The runtime stops with a
// diagnostic when the pointer is not a live explicit allocation.
void* nrq_memory_reallocate(void* pointer, size_t bytes);
// Process-wide default for explicit allocations made without a per-allocation
// handle. Thread-local selection still takes precedence, and a handle of zero
// restores the general-purpose default. Both return the previous handle.
void* nrq_memory_set_default_allocator(void* allocator);
void* nrq_memory_get_default_allocator(void);
void nrq_memory_profiler_start(void);
void nrq_memory_profiler_stop(void);
NrqMemoryProfile nrq_memory_profiler_capture(void);
void nrq_memory_profiler_capture_into(NrqMemoryProfile* output);
uint64_t nrq_memory_profiler_get_current_bytes(void);
uint64_t nrq_memory_profiler_get_total_bytes(void);
uint64_t nrq_memory_profiler_get_peak_bytes(void);
uint64_t nrq_memory_profiler_get_allocations(void);
uint64_t nrq_memory_profiler_get_deallocations(void);
uint64_t nrq_memory_profiler_get_gc_allocated_bytes(void);
uint64_t nrq_memory_profiler_get_gc_collected_bytes(void);
uint64_t nrq_memory_profiler_get_gc_collections(void);
uint64_t nrq_memory_profiler_get_gc_live_objects(void);
uint64_t nrq_memory_allocator_free_bytes(uint64_t allocator_handle);
uint64_t nrq_memory_allocator_fragmentation_bytes(uint64_t allocator_handle);
void* nrq_memory_secure_allocate(size_t bytes, size_t alignment);
// Copies `bytes` bytes from a live tracked secure source into a fresh tracked
// secure allocation with `alignment`. A null source, zero byte count or failed
// allocation returns null; an invalid, non-secure, shared, oversized or racing
// source stops with a runtime diagnostic. The source is unchanged.
void* nrq_memory_secure_duplicate(const void* source, size_t bytes,
                                  size_t alignment);
void nrq_memory_secure_zero(void* pointer, size_t bytes);
void nrq_memory_secure_release(void* pointer);
uint64_t nrq_memory_available_bytes(void);
void* nrq_memory_map_file(const char* path, int32_t writable);
int32_t nrq_memory_unmap_file(void* address);
uint64_t nrq_memory_mapping_size(void* address);
int32_t nrq_memory_mapping_read(void* address, size_t offset, size_t bytes,
                                void* output);
int32_t nrq_memory_mapping_write(void* address, size_t offset, size_t bytes,
                                 const void* input);

#ifdef __cplusplus
}
#endif
