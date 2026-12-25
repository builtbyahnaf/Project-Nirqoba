# GPU Memory and Transfers (`1.129-beta`)

This guide describes the memory architecture work in `1.129-beta`:

- the pure transfer/mip/staging/timestamp/diagnostic helpers in
  `lib/gpu/gpu_util.nrqba`,
- the pure budget, fragmentation, suballocation pool and retirement queue in
  `lib/gpu/gpu_memory.nrqba`,
- the backend memory statistics and budget reporting
  (`VulkanGpu.memory_stats()`, `GpuMemoryStats`),
- how uploads, readbacks, mip generation and staging actually behave in the
  Vulkan backend, and what is intentionally left as a caller-side planner.

## What the Vulkan backend actually does

The backend keeps its pre-1.129 allocation model: each buffer, image and
temporary staging buffer owns one native `VkDeviceMemory` allocation sized
from its `VkMemoryRequirements`. `gpu_util` and `gpu_memory` are
**backend-independent planners**; the backend does not yet suballocate from
`MemoryPool` or size a shared staging budget from `MemoryBudgetPlan`. This is
recorded in `TODO.md`.

Allocations are recorded as they succeed and freed when the resource is
destroyed (directly or during shutdown):

- buffers (`create_buffer`) and images (`create_image`, `create_image_ex`) add
  their `VkMemoryRequirements.size`;
- temporary staging allocations for `upload_buffer`, `upload_image` and
  `generate_mipmaps`/readback paths add and release their allocation size;
- releases during `shutdown()` release every remaining slot allocation.

Allocations that fail binding are rolled back before returning, so the counters
only reflect successful native allocations.

### Memory statistics

`VulkanGpu.memory_stats() -> GpuMemoryStats` returns:

| Field | Source |
|---|---|
| `live_bytes`, `peak_bytes`, `cumulative_bytes`, `freed_bytes` | Backend counters over the allocations above |
| `live_allocations`, `peak_allocations`, `total_allocations` | Allocation counters |
| `heap_count`, `total_heap_bytes`, `device_local_heap_bytes` | `VkPhysicalDeviceMemoryProperties` (up to 16 heaps) |
| `has_driver_budget`, `driver_budget_bytes`, `driver_usage_bytes` | Heap budget/usage from `VK_EXT_memory_budget` when enabled |

`capabilities().has_memory_budget` is true only when the extension was enabled
and `vkGetPhysicalDeviceMemoryProperties2` is available; budget figures are
otherwise zero and `has_driver_budget` is false. `memory_stats_balanced(stats)`
in `gpu_types` is a consistency helper
(`live + freed == cumulative`, `live <= peak`).

The hardware fixture `tests/integration/projects/gpu_vulkan_memory_stats`
verifies the counters across buffer/image creation, staging upload, readback
and release.

## `gpu_util` — transfer and planning helpers

Pure helpers usable without a device. All range validators return `int` 0/1
(not `bool`), so print them directly instead of using them in `?:`:

- Alignment: `is_power_of_two_u64(value)`, `is_aligned_u64(value, alignment)`,
  `align_up_u64(value, alignment)`, `align_down_u64(value, alignment)`,
  `align_up_u32(value, alignment)`. `GPU_UTIL_UINT64_MAX` is the maximum
  `uint64`; `GPU_UTIL_COPY_ALIGNMENT` is `4` (the buffer copy offset alignment
  used by the helpers).
- Buffer transfer ranges: `buffer_copy_range_valid(offset, size, buffer_size)`,
  `buffer_copy_between_valid(src_offset, dst_offset, size, src_size, dst_size)`,
  `buffer_fill_range_valid(offset, size, buffer_size)`,
  `buffer_readback_range_valid(offset, size, buffer_size)`. Copy/fill ranges
  must be 4-byte aligned in offset and size, non-empty and inside the buffer.
- Image regions: `image_region_bytes(width, height, format)`,
  `image_buffer_region_valid(width, height, format, buffer_offset, buffer_size)`.
- Mip planning: `mip_chain_plan(width, height, depth, array_layers, format)`
  returns `MipChainPlan { valid, base_width, base_height, level_count, last_width, last_height, total_bytes, level_bytes[16] }`;
  `mip_level_bytes(width, height, depth, array_layers, format, level)` returns
  one level's byte size and `mip_chain_plan_empty()` the zero plan. The plan
  covers up to 16 levels and all layers.
- Staging plans: `staging_plan(total_bytes, chunk_limit, alignment)` returns
  `StagingPlan { valid, total_bytes, chunk_limit, alignment, chunk_count, last_chunk_bytes }`;
  `staging_chunk_offset(plan, index)` returns the aligned byte offset of a
  chunk. `staging_plan_empty()` returns the zero plan.
- Timestamps: `timestamp_delta(start, end)`, `timestamp_delta_clamped(start, end)`,
  `timestamp_micros(delta_ns)`, `timestamp_millis(delta_ns)`.
- Command diagnostics: `command_diagnostic_ok(diag)`,
  `command_diagnostic_failed(diag)`, `command_diagnostic_has_error_op(diag)`,
  `command_diagnostic_state_name(diag)`, `command_diagnostic_operation_name(diag)`.

The CPU fixture `tests/integration/positive/gpu_util_plans` covers alignment,
range checks, region sizing, mip and staging plans, timestamp math and
diagnostic helpers.

## `gpu_memory` — budget, pool and retirement planners

`memory_validate_alignment(alignment)` returns 0/1 (`alignment` must be a
non-zero power of two); `memory_alloc_size(size, alignment)` returns the
aligned allocation size.

### Budget plans

`MemoryBudgetPlan` fields: `budget_bytes`, `reserved_bytes`, `usable_bytes`,
`used_bytes`, `request_bytes`, `available_bytes`, `projected_peak_bytes`,
`reserve_percent`, `fits`, `over_budget`.

- `memory_reserve_for(budget_bytes, reserve_percent)` computes the reserved
  bytes for a percentage (`0..100`, clamped).
- `memory_budget_plan(budget_bytes, used_bytes, request_bytes, reserve_percent)`
  fills a plan: `usable = budget - reserve`, `available = usable - used` (0
  when used exceeds usable), `fits` when the request is within `available`,
  `over_budget` when `used > budget`.
- `memory_stats_budget_bytes(stats)` / `memory_stats_used_bytes(stats)` prefer
  the driver budget/usage when `has_driver_budget` is set and fall back to
  `total_heap_bytes` / `live_bytes` otherwise;
  `memory_budget_plan_from_stats(stats, request_bytes, reserve_percent)` builds
  a plan from live stats.
- `memory_usage_percent(used_bytes, budget_bytes)` returns whole percent
  (`0..100`, `0` when budget is zero).
- `memory_stats_consistent(stats)` checks counter consistency
  (`live + freed == cumulative`, `live <= peak`, allocation counts).

### Fragmentation

`MemoryFragmentation { free_bytes, largest_free_block, wasted_free_bytes, fragmentation_permille }`
from `memory_fragmentation(free_bytes, largest_free_block)` (and
`memory_fragmentation_empty()`): `wasted_free_bytes` is the free space outside
the largest block and `fragmentation_permille` is that share in thousandths.

### `MemoryPool`

A first-fit linear suballocator over one block, for callers that want to
pre-size a pool and hand out aligned segments:

- `MemoryPool.create(block_bytes, alignment, max_segments)` — `block_bytes > 0`
  and a multiple of `alignment`, `alignment` a non-zero power of two,
  `max_segments` `1..4096`, else `GPU_ERR_INVALID_ARGUMENT`.
- `allocate(size) -> result.Result<uint64, int>` — rounds the request up to the
  pool alignment and returns the segment start offset. A zero size or a
  rounded size larger than the block returns `GPU_ERR_INVALID_ARGUMENT`; a
  request that fits no free segment returns `GPU_ERR_OUT_OF_MEMORY` (`9`); a
  split that would exceed `max_segments` returns `GPU_ERR_CAPACITY` (`24`).
  Failed requests increment `failed_allocations` and leave the pool unchanged.
- `deallocate(offset, size) -> int` — frees an allocation given the same offset
  and requested size used in `allocate`, and coalesces adjacent free
  segments; invalid ranges return an error code.
- `reset()` — returns the pool to one free block of `block_bytes` with no
  active allocations; lifetime counters (`total_allocations`,
  `failed_allocations`) are kept.
- `stats() -> MemoryPoolStats` — `total_bytes`, `alignment`, `used_bytes`,
  `free_bytes`, `largest_free_block`, `segment_count`, `segment_capacity`,
  `active_allocations`, `free_segments`, `total_allocations`,
  `failed_allocations`, `fragmentation_permille`; also scalar accessors for
  the same values.

### `RetirementQueue`

Keyed by GPU timeline serials, modelling deferred destruction:

- `RetirementQueue.create(capacity)` — `1..4096` entries, else
  `GPU_ERR_INVALID_ARGUMENT`.
- `enqueue(serial, bytes) -> int` — records an entry in insertion order
  (out-of-order serials are not sorted); zero bytes returns
  `GPU_ERR_INVALID_ARGUMENT` and a full queue returns `GPU_ERR_CAPACITY`.
- `reclaim(completed_serial) -> uint64` — retires every entry with
  `serial <= completed_serial`, returns the reclaimed bytes and advances
  `reclaimed_count`/`retired_count`.
- `pending_count()`, `pending_bytes()`, `pending_bytes_after(completed_serial)`,
  `pending_oldest_serial()`, `pending_newest_serial()`, `retired_count()`,
  `reclaimed_count()`, `reclaimed_bytes()`, `empty()`, `capacity()`.
- `retirement_ready(entry_serial, completed_serial)` is the plain
  `entry_serial <= completed_serial` check.

The CPU fixture `tests/integration/positive/gpu_memory_plans` covers the
budget, fragmentation, pool and queue behavior.

## Transfers in practice

- **Uploads.** `upload_buffer(buffer, data, size)` and
  `upload_image(image, pixels, size)` create a host-visible staging buffer,
  copy via the transfer queue and wait for completion; the buffer needs
  `GPU_BUFFER_USAGE_TRANSFER_DST`, the image the appropriate transfer usage.
  `upload_image` writes mip 0, layer 0 of a 2D image.
- **Readbacks.** `readback_buffer`, `readback_image` (mip 0, layer 0) and
  `readback_image_mip` use a staging buffer and return exact byte counts;
  images need `GPU_IMAGE_USAGE_TRANSFER_SRC`.
- **Records.** `copy_buffer`, `copy_buffer_to_image`, `copy_image_to_buffer`,
  `copy_image`, `blit_image` and `fill_buffer` can be recorded into a
  `CommandList` and replayed by `execute_command_list`; playlist validation
  checks handle kinds, usage bits, alignments and ranges. See
  [gpu-execution-and-presentation.md](gpu-execution-and-presentation.md) and
  [gpu-resources-and-descriptors.md](gpu-resources-and-descriptors.md).
- **Timestamps.** Every frame slot owns a timestamp query pool with four
  pairs (`VULKAN_GPU_TIMESTAMPS_PER_FRAME = 8` queries). Record
  `list.begin_timestamp()`/`list.end_timestamp()` between operations; after
  `wait_slot(slot)`, `read_timestamps(slot, out, max_pairs)` returns pairs of
  `uint64` nanoseconds (use `timestamp_delta_clamped` to guard against
  reversed or reset counters). `timestamp_enabled()`, `timestamp_pairs(slot)`
  and `capabilities().supports_timestamps` report availability.

## Example

`examples/gpu_memory_transfer` is CPU-only and walks through transfer range
validation, a 64x64 RGBA8 seven-mip chain plan (152908 bytes), a staging plan
for 1000 bytes with a 256-byte chunk limit (four chunks, last 232 bytes), a
budget plan from sample stats, a `MemoryPool` allocation/fragmentation/failure
sequence and a `RetirementQueue` reclaim.

## Limits and deferred work

- No backend suballocation, memory aliasing or pooling: one native allocation
  per buffer/image/staging buffer.
- `MemoryPool`, `MemoryBudgetPlan`, `RetirementQueue` and the staging plans
  are CPU-side planners only; the backend's own staging buffers are allocated
  per transfer.
- Staging transfers are synchronous (`wait` after submit); no persistent
  staging ring, no batched upload queue in the backend (`gpu_asset.UploadQueue`
  remains a planning structure).
- No sparse resources, dedicated-allocation preference controls, or
  defragmentation.
- Memory budget reporting depends on `VK_EXT_memory_budget`; without it the
  budget falls back to total heap size and live backend bytes, which excludes
  other processes' usage.
