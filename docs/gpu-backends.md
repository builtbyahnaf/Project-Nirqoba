# GPU Backends

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** the Vulkan backend was introduced in `1.117-beta`, extended in
`1.125-beta` with graphics pipelines, render passes, command playback,
surface/swapchain presentation (Windows/Win32), and multi-frame orchestration,
and extended in `1.129-beta` with compute pipeline descriptions/specialization
overrides, capability discovery, instancing and indirect draws, MRT, MSAA with
resolve, depth/stencil, subresource and cube/array views, mipmap generation,
memory statistics, timestamps, and debug labels. It is validated on Windows x64
against a real Intel Iris Xe device; CPU-only layers are validated on Windows
x64 without a GPU. No other backend exists in this release, no Vulkan validation
layers or software Vulkan ICD were available in the validation environment, and
native Linux x86_64 validation was not run. See
[gpu-validation-matrix.md](gpu-validation-matrix.md) and
[gpu-limitations.md](gpu-limitations.md).

## What a backend is responsible for

Everything in `lib/gpu` except `gpu_vulkan.nrqba` (and the thin `gpu_win32`
bridge) is backend-independent. A backend owns the native objects and the
execution path; the pure modules describe what must happen:

| Concern | Pure layer | Backend |
|---|---|---|
| Object identity | `ResourceRegistry` slots, generations, states, dependencies, in-flight serials | Stores a native handle/token per slot via `set_native` |
| Erasing | `retire` / `reclaim` decisions and counts | Waits for the completion point and destroys the native object |
| Descriptors | `DescriptorLayout` bindings/signature, `DescriptorPool` set slots, `validate_descriptor_write` rules | Native layout/pool/sets, descriptor writes, pipeline layout objects |
| Synchronization | `SyncTracker` barriers, hazard classification, redundancy/coverage checks | Converts `SyncBarrier` to native stage/access masks and layout/queue transfers |
| Render graph | `RenderGraph` → `RenderGraphPlan` (order, edges, barriers, lifetimes) | Applies the plan's barriers and runs passes in plan order |
| Assets | `AssetRegistry` metadata, `UploadQueue` job state machine | Transfers bytes into native buffers/images on a timeline |
| Shaders | `gpu_shader` SPIR-V validation, reflection, layout/push-constant checks, cache | Creates shader modules, pipeline layouts, pipelines from validated data |
| Command recording | `CommandList`: op/payload arrays, state machine, record-time validation, diagnostics | `execute_command_list` validates and records playback into the frame command buffer |
| Graphics pipelines | `GraphicsPipelineDesc`, target layouts, MSAA/MRT/blend/stencil validation, `GraphicsPipelineCache` | Native render passes, pipeline layouts, graphics pipelines, cache invalidation on pipeline/layout/shader release |
| Compute pipelines | `ComputePipelineDesc`, specialization overrides, `ComputePipelineCache` | Native compute pipelines, specialization constant entries, direct and indirect dispatch |
| Views and mipmaps | `ImageViewDesc` validation, `image_mip_dimension`, format support flags | Subresource/cube/array views, blit-based mipmap generation, per-mip readback |
| Memory | `gpu_util`, `gpu_memory` planners, `GpuMemoryStats` consistency helper | Per-resource native allocations, memory statistics and optional `VK_EXT_memory_budget` reporting |
| Presentation policy | `SurfaceCaps`, `SwapchainConfig`, format/mode/extent resolution, `PresentationState` | Native surface/swapchain creation, acquire/present, recreation, resize handling |
| Frames | `FrameScheduler` slots/frames-in-flight counters, `FrameResources` per-slot handles | Per-frame command buffers/fences/semaphores, waits, per-slot touched handles and cleanup |

The backend must never silently relax a check that the pure layer can make, and
must surface native failures as explicit status codes.

## The Vulkan backend (`lib/gpu/gpu_vulkan.nrqba`)

### Module layout

- `VulkanGpu` is the public driver object. Create it with
  `VulkanGpu.create(capacity)`; `capacity` must be between `32` and `4096`
  inclusive, otherwise `GPU_ERR_INVALID_ARGUMENT` is returned.
- `GpuVkInstance` and `GpuVkDevice` are public low-level wrappers around the
  extended dispatch table (`GpuPFN_*` function pointer types). They are loaded
  from a `vulkan_types.VkInstance` and a `vulkan_types.VkDevice` and are mostly
  of interest to the backend itself and to tests. They cover buffers, images,
  views, samplers, memory and memory properties, descriptors, shader modules,
  pipeline layouts, compute and graphics pipelines, specialization constants,
  command pools/buffers, fences, semaphores, surfaces, swapchains, render
  passes, framebuffers, draw/render-pass commands, indirect draws/dispatch,
  blit/copy/fill, timestamp query pools, debug utils labels/messenger, and
  debug marker fallbacks. Wrappers whose function pointer is missing return
  `VK_ERROR_EXTENSION_NOT_PRESENT` (swapchain/render-pass/framebuffer/graphics
  pipeline calls) or are no-ops (draw/barrier command calls).
- Helpers `vk_layout_for`, `vk_stage_mask_for`, `vk_access_mask_for`,
  `vk_shader_stage_mask_for`, `vk_aspect_for_format`, `surface_format_to_gpu`,
  `vk_present_mode_for`, `gpu_present_mode_from_vk`, and `queue_class_index`
  convert the shared vocabulary to and from Vulkan values; render-pass helpers
  and `render_target_layouts_equal` support pipeline/pass target matching.
  `GpuVkPhysicalDeviceLimitsPrefix` locates the physical-device limits block
  (offset 296) without copying the full Vulkan struct.
- The backend owns a render-pass cache (keyed by render-target layout, clear
  flags, and swapchain flag, capacity `64`, no eviction), a
  `GraphicsPipelineCache` and a `ComputePipelineCache` (capacity `128` each,
  round-robin eviction), device limits cached in `device_limits_cache`, fixed
  swapchain arrays (up to `16` images), an `@repr(C)
  GpuWin32SurfaceCreateInfo`, per-frame-slot timestamp query pools and debug
  label buffers, and the frame/playback state (`frame_error`, per-slot command
  buffers, fences, acquire semaphores, layout overlays, touched handles,
  temporary framebuffers).

### Instance and device bootstrap

The backend creates its own `VkInstance` and `VkDevice`:

1. Resolve `vkCreateInstance` with `vulkan.vkGetInstanceProcAddr(nullptr, ...)`;
   enumerate instance extension properties and enable portability awareness only
   when the extension is present.
2. On Windows, instance creation also attempts `VK_KHR_surface` +
   `VK_KHR_win32_surface` (and the required WIN32 surface entry point). If either
   extension or its function pointers is unavailable, it falls back to a
   zero-extension headless instance and clears `has_surface_ext` /
   `has_win32_surface_ext`.
3. Enumerate physical devices, read properties (including the limits block),
   queue-family properties, and memory properties. `adapter_info()` exposes the
   result as `GpuAdapterInfo`: `api_version`, `driver_version`, `vendor_id`,
   `device_id`, `device_type`, `device_name`, `has_graphics/compute/transfer`,
   the selected `graphics_family/compute_family/transfer_family`, and
   `push_constant_limit`. Device creation also enables `VK_EXT_debug_utils`
   when available (optional, with the older debug marker fallback) and
   `VK_EXT_memory_budget` when available; `capabilities()` reports the enabled
   features (`has_debug_labels`, `has_memory_budget`, `supports_timestamps`,
   `supports_indirect_dispatch`, `supports_compute`, `supports_multisample`,
   `max_samples`, `max_color_attachments`, `supports_texture_arrays`,
   `supports_cubemaps`, `supports_3d_images`, `has_dynamic_rendering: false`).
   `device_limits()` returns the cached `GpuDeviceLimits`.
4. Device selection prefers a discrete GPU (`deviceType == 2`) and otherwise
   uses device `0`. This is why an integrated GPU is reported on machines
   without a discrete adapter.
5. Queue families are chosen for graphics, compute, and transfer. `queue_family`
   for an invalid class returns `-1`; `has_queue` reports availability.
   `VulkanGpu.create` fails with `GPU_ERR_BACKEND` if no usable Vulkan device
   can be created (for example when no Vulkan ICD is installed). When the
   surface extensions are active, device creation also requests
   `VK_KHR_swapchain`; if it is missing, `has_swapchain_ext` is false and
   `supports_presentation()` returns false.
6. Each selected queue gets a command pool and a 4-slot command-buffer ring
   (`VULKAN_GPU_RING_SLOTS = 4`), so up to four submissions can be in flight per
   queue before the ring wraps. Frame orchestration adds
   `GPU_FRAME_MAX_IN_FLIGHT = 4` per-slot command buffers, fences, and acquire
   semaphores.
7. One internal timeline semaphore serializes completion and retirement. Every
   synchronous backend operation that submits work (upload, readback, barrier
   apply, dispatch) advances the timeline by one.

`push_constant_limit` is reported from device properties; the guaranteed minimum
of 128 bytes is used as the documented floor because Vulkan's
`minPushConstantRange` is not exposed as a scalar property in this binding.
Pipelines with larger push-constant blocks are rejected during creation when
they exceed the limit. Graphics pipelines use one fixed 128-byte vertex|fragment
push-constant range.

### Queues and sharing

When more than one queue family is selected, buffers and images are created with
concurrent sharing across those families. This avoids hidden ownership handoffs
for backend transfers: cross-queue ordering and layout changes go through the
explicit `SyncBarrier` path (including `queue_transfer` barriers), which the
backend applies as real ownership-release/acquire pairs when
`src_queue != dst_queue`.

### Resource model

`VulkanGpu` keeps one slot array alongside its `ResourceRegistry`. A slot stores
the public `ResourceInfo` (kind, state, size, usage, format, extents, mip/array
counts, samples, memory hint) and the native handles needed to use or destroy the
object (plus surface/swapchain, pipeline, and render-pass fields added in
`1.125-beta`). Native handles are also mirrored to the registry as opaque `uint64`
tokens for diagnostics.

Supported public creation calls:

| Call | Notes |
|---|---|
| `create_buffer(BufferDesc)` | Validates with `buffer_desc_valid`; allocates `VkBuffer` + memory according to `memory_hint` (`DEVICE`, `HOST_VISIBLE`, `HOST_COHERENT`, `READBACK`). |
| `create_image(ImageDesc)` | Validates with `image_desc_valid`; keeps the pre-1.129 contract: `samples != 1` returns `GPU_ERR_UNSUPPORTED`. 3D images (`depth > 1`) must have `array_layers == 1`. Unsupported format → `GPU_ERR_UNSUPPORTED`. |
| `create_image_ex(ImageDesc, uint32 image_flags)` | Extended creation: queries `vkGetPhysicalDeviceImageFormatProperties`, supports sample counts `1/2/4/8/16/32/64` (validated against the device's format support; unsupported → `GPU_ERR_UNSUPPORTED`, dimensions/mips/layers beyond limits → `GPU_ERR_DEVICE_LIMIT`), and accepts `GPU_IMAGE_FLAG_CUBE_COMPATIBLE`. Unknown flags or `depth > 1 && array_layers != 1` → `GPU_ERR_INVALID_ARGUMENT`. |
| `create_image_view(GpuHandle image)` | Creates a 2D/array view over an image slot; the aspect (color vs depth) is derived from the GPU format. |
| `create_image_view_ex(ImageViewDesc)` | Creates a subresource view: `GPU_VIEW_TYPE_2D`, `2D_ARRAY`, `CUBE`, `CUBE_ARRAY`, `3D` over base mip/mip count/base layer/layer count, validated by `image_view_desc_valid_for_image` (2D requires depth 1 and one layer; 2D_ARRAY depth 1; 3D requires depth > 1 and one layer at base 0; CUBE requires a cube-compatible square image with 6 layers and base % 6 == 0; CUBE_ARRAY requires a cube-compatible image with layers a multiple of 6 and base % 6 == 0). |
| `generate_mipmaps(GpuHandle image)` | Blit-based mip chain generation for color 2D/array/cube images with `mip_levels > 1`: requires blit support on the format (`GPU_ERR_UNSUPPORTED` otherwise), rejects depth images (`GPU_ERR_UNSUPPORTED`), transitions each level and leaves the image `SHADER_READ_ONLY` when sampled or `TRANSFER_SRC` otherwise. |
| `readback_image_mip(image, mip, base_layer, layer_count, out, byte_count)` | Reads one mip level over a range of array layers from a 2D/array/cube image (depth != 1 → `GPU_ERR_UNSUPPORTED`); requires exact byte count and `TRANSFER_SRC` usage. |
| `query_image_format_props` / `format_max_samples` | Capability helpers used by `create_image_ex`/capabilities; `format_max_samples` reports the maximum sample count supported for a format/usage. |
| `create_sampler(SamplerDesc)` | Validates filter/address modes and `max_lod >= 0`. |
| `create_fence(bool signaled)` | Native fence tracked as `GPU_KIND_FENCE`. |
| `create_binary_semaphore()` / `create_timeline_semaphore(initial)` | Signaled/waited through `signal_semaphore`, `wait_semaphore`, `semaphore_value`. |
| `create_descriptor_layout(borrow ptr DescriptorLayout)` | Up to `VULKAN_GPU_MAX_DESC_BINDINGS = 16` bindings per layout. |
| `create_descriptor_pool(layout_handle, max_sets)` | Native pool bound to one layout signature. |
| `allocate_descriptor_set(pool_handle)` / `free_descriptor_set(set)` | Allocates/frees one native set and updates the registry. |
| `update_descriptor_set(set, DescriptorWrite)` | Writes a buffer, storage image, combined image sampler (image + sampler), or sampler binding; validated against the layout and resource usage. |
| `create_shader_module(borrow ptr ShaderModule, spv_bytes)` | Re-parses the byte stream and requires `words_hash` and `word_count` to match the supplied reflection metadata, otherwise `GPU_ERR_SHADER_FORMAT` (21). Module bytes must be at least 20 bytes and a multiple of 4. |
| `create_compute_pipeline(shader, meta, layout, entry, push_constant_bytes)` | Legacy direct creation (no cache/overrides): requires shader digest match, `push_constant_bytes == meta.push_constant_size()`, push-constant limit compliance, a reflected entry point for compute, and reflected bindings that match the layout (set 0, kind, count, stages). |
| `create_compute_pipeline_with_desc(meta, entry, desc)` | Validates `ComputePipelineDesc` (null shader/layout → 37, push bytes outside 0..65536 → 35, more than 16 overrides or duplicate ids → 48), checks the shader (entry, push block, workgroup, spec constants/overrides), looks up the `ComputePipelineCache`, and creates/caches the native pipeline. |
| `dispatch_compute_indirect_async(pipeline, set, buffer, offset, push_data, push_size, &serial)` | Records `vkCmdDispatchIndirect` from an `INDIRECT` buffer (offset % 4 == 0, `offset + 12 <= size`; the 12-byte argument is read on the device, not validated on the CPU). |
| `create_graphics_pipeline(GraphicsPipelineDesc)` | Validates the description, returns a cached handle on hit, otherwise gets/creates the native render pass through the render-pass cache (MSAA single-color resolve supported), creates a pipeline layout (one descriptor-set layout + 128-byte vertex\|fragment push range) and a native graphics pipeline with dynamic viewport/scissor, per-target blend, optional stencil, primitive restart, specialization constants, records a `GPU_KIND_PIPELINE` slot, and inserts into the cache. Rejects `samples > 1` with more than one color attachment (`GPU_ERR_PIPELINE_TARGET`) and unsupported sample counts/formats (`GPU_ERR_UNSUPPORTED`). |
| `create_win32_surface(hinstance, hwnd)` | Creates `VkSurfaceKHR` via the negotiated Win32 entry point and allocates a `GPU_KIND_SURFACE` slot. |
| `create_swapchain(surface, w, h, format, mode, count)` | Resolves a `SwapchainConfig` from `SurfaceCaps`, creates the native swapchain, image views, clear/load framebuffers, and present semaphores, records a `GPU_KIND_SWAPCHAIN` slot. Only one active swapchain is allowed (`GPU_ERR_DEPENDENCY` otherwise). |

### Upload, readback, barriers, and compute

- **Staging.** Transfers use host-coherent staging buffers. On a device without
  host-coherent memory the transfer path returns `GPU_ERR_UNSUPPORTED`.
- `upload_buffer(handle, data, byte_count)` requires a buffer with
  `GPU_BUFFER_USAGE_TRANSFER_DST`, a non-zero `byte_count` not exceeding the
  buffer size, and `data != nullptr`. Work is recorded and submitted on the
  transfer queue, then waited before returning.
- `readback_buffer(handle, out, byte_count)` requires
  `GPU_BUFFER_USAGE_TRANSFER_SRC` and copies into staging memory.
- `upload_image(handle, data, byte_count)` requires
  `GPU_IMAGE_USAGE_TRANSFER_DST` and `byte_count == image_byte_size(...)`.
  The image transitions from its current layout (treating `UNDEFINED` as the
  initial layout) to `TRANSFER_DST` for the copy and remains in
  `TRANSFER_DST` afterwards. Only the base mip level and base layer are copied.
- `readback_image(handle, out, byte_count)` requires the matching usage and
  leaves the image in `TRANSFER_SRC`.
- `transition_image(image, new_layout)` rejects `GPU_LAYOUT_UNDEFINED` as a
  destination and a transition to the current layout with
  `GPU_ERR_SYNC_REDUNDANT` (27).
- `apply_barrier(barrier)` and `apply_barriers(list)` validate every barrier
  against an overlay of image layouts before applying any of them. An invalid
  barrier anywhere in the list makes the whole call fail atomically with the
  first failure code (for example `GPU_ERR_SYNC_BARRIER` 15 or
  `GPU_ERR_SYNC_REDUNDANT` 27), leaving `image_layout` untouched. Barriers are
  grouped by destination queue family for submission.
- `apply_render_graph_plan(plan)` applies the barriers stored in a compiled
  plan using the same validated path; it does not re-order or re-schedule
  passes.
- `dispatch_compute_async(pipeline, set, x, y, z, push_data, push_size, &serial)`
  checks that the pipeline and the set were created from compatible layout
  handles (otherwise `GPU_ERR_DESCRIPTOR_BINDING` 14), that `push_size` matches
  the pipeline's declared push-constant size (`GPU_ERR_INVALID_ARGUMENT`), and
  that `x`, `y`, `z` are non-zero (`GPU_ERR_INVALID_ARGUMENT`); group counts
  beyond the device dispatch limits return `GPU_ERR_DEVICE_LIMIT` (45). It
  marks pipeline and set in use under the returned serial (with rollback on
  failure). `dispatch_compute(...)` is the same call followed by
  `wait_timeline(serial, VK_WAIT_INFINITE)`. The indirect variant is described
  in the resource table above.
- `wait_timeline(value, timeout_ns)` waits on the internal timeline semaphore.
  It returns `GPU_OK`, `GPU_ERR_IN_FLIGHT` (6) on timeout, or
  `GPU_ERR_BACKEND` (23) for a device or driver error, and updates resource
  completion for drained work.
- `wait_idle()` waits for the device to be idle.

### Graphics execution and presentation (`1.125-beta`)

- **Command playback.** `CommandList` (in `gpu_command`) records
  `CMD_OP_*` 1..32 into fixed op/payload arrays with record-time validation
  (`1..18` from `1.125-beta`; `19..32` added in `1.129-beta` for instanced/
  indirect draws, fill/clear/copy/blit, MRT, MSAA resolve, timestamps, and
  debug labels).
  `execute_command_list(list)` requires an active frame in `RECORDING` state, a
  `READY` list, and no stored slot error; it validates each operation against a
  layout overlay and touched-handle set so failures do not corrupt slot state.
  On failure it sets the slot error, invalidates the list at the failing op, and
  returns the status (the caller must `abort_frame`); the layout overlay is
  discarded on failure. On success it commits the overlay, marks the list
  `SUBMITTED`, and leaves completion to the caller (`mark_complete` after
  waiting). Playback binds descriptor set index 0 only, enforces pipeline
  target-layout equality (`GPU_ERR_PIPELINE_TARGET` at pipeline bind), accepts
  up to 4 color attachments in an offscreen MRT pass (`color0..3`, shared clear
  color), optional D32 or D24S8 depth, single-color MSAA resolve
  (`begin_offscreen_pass_resolve`), instanced and indirect draws, fill/clear/
  copy/blit operations, timestamps, debug labels, barriers, and vertex/index
  buffer usage, and deduplicates touched handles up to `128` per slot.
  Offscreen framebuffers are created during playback
  (`VULKAN_GPU_MAX_TEMP_FBS = 16` per slot) and destroyed when the slot is
  reclaimed or on shutdown.
- **Render-pass caching.** `get_or_create_renderpass(layout, clear_flags,
  swapchain, &rp)` caches up to `64` native render passes keyed by
  `(RenderTargetLayout, clear_flags, swapchain)`. Offscreen passes support up
  to 4 color attachments and an optional D32 or D24S8 depth attachment; MSAA
  passes require a single color attachment and add a resolve attachment and
  subpass resolve target. Swapchain passes are color-only with sample count 1.
  Clear passes start from `UNDEFINED`; load passes use
  `COLOR_ATTACHMENT`/`DEPTH_STENCIL_ATTACHMENT_OPTIMAL` initial layouts;
  final layouts are `COLOR_ATTACHMENT`/`DEPTH_ATTACHMENT` offscreen and
  `PRESENT_SRC_KHR` for swapchain passes.
- **Pipeline cache.** `create_graphics_pipeline` consults the
  `GraphicsPipelineCache` before creating native objects and reports
  `pipeline_cache_entries/hit_count/miss_count/insert_count/eviction_count/invalidation_count`.
  Releasing a pipeline invalidates its entry; releasing a descriptor layout
  invalidates every entry created from that layout; releasing a shader module
  calls `invalidate_shader` on both the graphics and compute caches before the
  native module is destroyed. Eviction is round-robin, not LRU. The compute
  cache works the same way through `create_compute_pipeline_with_desc`.
- **Timestamps and labels.** Each frame slot owns a timestamp query pool
  (`VULKAN_GPU_TIMESTAMPS_PER_FRAME = 8` queries, 4 pairs); `begin_timestamp`/
  `end_timestamp` record pairs, `read_timestamps(slot, out, max_pairs)` returns
  nanos after `wait_slot`, and `timestamp_enabled()`/`timestamp_pairs(slot)`
  report state. When the debug-utils extension (or fallback) is present,
  `begin_debug_label`/`end_debug_label` (64-byte label limit, depth 8) emit
  labels through the same per-slot mechanism and `has_debug_labels` reports it.
- **Memory statistics.** `memory_stats()` returns `GpuMemoryStats` over
  per-resource native allocations plus heap totals and optional driver
  budget/usage from `VK_EXT_memory_budget`. The backend does not yet
  suballocate through `gpu_memory` pools.
- **Surface and swapchain.** `surface_caps` queries present support (setting
  `caps.present_supported` false when the graphics queue cannot present),
  extents, image-count bounds, formats, and present modes; native query
  failures return `GPU_ERR_SURFACE`. `swapchain_config` returns the resolved
  config. `swapchain_recreate`/`swapchain_resize` rebuild from fresh
  capabilities, wait all frames and device idle, create the replacement first,
  and destroy old objects only after success; errors include `GPU_ERR_SURFACE`,
  `GPU_ERR_FRAME_IN_FLIGHT` (image acquired/pending), `GPU_ERR_CAPACITY`
  (>16 images), `GPU_ERR_SWAPCHAIN`, `GPU_ERR_BACKEND`, and
  `GPU_ERR_OUT_OF_MEMORY`. `release_resource(swapchain)` is refused with
  `GPU_ERR_IN_FLIGHT` while a slot's touched set references it.
- **Frame orchestration.** `VulkanGpu` nests a `FrameScheduler` (default 2
  frames in flight, up to `GPU_FRAME_MAX_IN_FLIGHT = 4`) and `FrameResources`
  (32 resources + 32 framelocals per slot). `begin_frame` waits the next slot's
  fence, reclaims its resources/touched handles/temp framebuffers, acquires an
  image when a swapchain is active (blocking/erroring while minimized or out of
  date), and returns the slot. `end_frame` ends and submits the slot's command
  buffer with acquire/wait and release semaphores (or returns the stored slot
  error without submitting). `abort_frame` releases the slot without submitting
  recorded work (presenting an empty image when one was acquired) and clears
  the slot error. `present_frame`/`present_frame_slot` present the acquired
  image and update `PresentationState` counters. `wait_slot`,
  `wait_slot_timeout`, `wait_all_frames`, `request_resize`,
  `set_frames_in_flight`, and `bind_frame_resource`/`bind_frame_local` manage
  the rest of the lifecycle. Headless frames skip image acquisition and use the
  same scheduler, command buffers, fences, and waits.
- **Win32 bridge.** `gpu_win32.create_surface(gpu, window)` checks presentation
  support, validates the `win32.NativeWindow` handle, obtains `HINSTANCE`, and
  calls `gpu.create_win32_surface`; it adds no window system of its own.
- **Validation.** The backend integrates with the existing render graph,
  sync planning, and resource registry rather than duplicating dependency
  analysis. See [gpu-execution-and-presentation.md](gpu-execution-and-presentation.md)
  for the full guide.

### Retirement and destruction order

- `release_resource(handle)` destroys a non-retired resource immediately when
  allowed by the registry; a handle referenced by a frame slot's touched set is
  refused with `GPU_ERR_IN_FLIGHT` (6). Releasing a pipeline or descriptor
  layout also updates the pipeline cache, and releasing a shader module
  invalidates graphics/compute cache entries that used it. `retire_resource(handle,
  retire_serial)` marks a slot retired and defers native destruction;
  `reclaim(completed_serial)` destroys and frees retired slots whose retirement
  serial is at or below the actual completed timeline value (the serial is
  clamped by the refreshed completion point, so a caller cannot force
  reclamation of unfinished work).
- `release_resource(swapchain)` clears the active frame swapchain and marks the
  presentation state destroyed. `shutdown()` waits for the device to be idle and
  then destroys in dependency order: temporary framebuffers, swapchains and
  their images/views/framebuffers/semaphores, surfaces, descriptor sets,
  pipelines, shader modules, image views, images, buffers, samplers, fences,
  semaphores, descriptor pools, descriptor layouts, command pools, the
  render-pass cache, frame fences/acquire semaphores/command buffers, the ring
  pools, the internal timeline semaphore, the device, and the instance. It
  returns the number of registry slots dropped (live + retired). A second
  `shutdown()` returns `0`; post-shutdown calls return `GPU_ERR_INVALID_HANDLE`
  (2).
- **Device loss.** Native failures pass through `note_device_result`; a
  `VK_ERROR_DEVICE_LOST` result sets the `device_lost` flag, after which
  operations return `GPU_ERR_BACKEND` (23) and `is_device_lost()` reports true.
  Present results `OUT_OF_DATE`, `SUBOPTIMAL`, `MINIMIZED`, and `LOST` transition
  presentation state and surface as `GPU_ERR_SWAPCHAIN_OUT_OF_DATE` (40),
  `GPU_ERR_SWAPCHAIN_SUBOPTIMAL` (41), `GPU_ERR_SWAPCHAIN_MINIMIZED` (44), or
  `GPU_ERR_SWAPCHAIN` (39). No device-loss recovery beyond this flag/error
  propagation is claimed, and these paths were not fault-injected on hardware.

### What the backend does not do

- **MSAA scope:** MSAA is limited to a single color attachment resolved through
  `begin_offscreen_pass_resolve`; MRT passes, offscreen passes without resolve,
  and swapchain passes reject `samples > 1`. Depth/stencil attachments are
  supported (`D32_SFLOAT` and `D24_UNORM_S8_UINT`), but stencil aspects are
  cleared with 0 and read/copied through the depth aspect only; there is no
  stencil readback API.
- **Other rendering gaps:** no dynamic rendering, secondary command buffers, or
  descriptor set index > 0 binding; no per-attachment clear colors (MRT shares
  one clear color); no geometry/tessellation/mesh shader stages; entry point is
  fixed to `main`; graphics pipeline creation does not validate reflected
  shader bindings against the descriptor layout (mismatches surface as native
  pipeline creation failure), while compute creation does check bindings.
- **Surfaces/presentation:** no non-Windows surface creation
  (`VK_KHR_win32_surface` only) and no more than one active swapchain for frame
  presentation; swapchain passes are color-only with no depth attachment.
- **Memory:** no transient memory aliasing and no backend suballocation
  (`gpu_util`/`gpu_memory` planners and `MemoryPool`/`RetirementQueue` are
  CPU-side models only; each buffer/image/staging buffer owns one native
  allocation). `gpu_material` is also CPU-only — there is no backend material
  creation/binding API.
- **Views/uploads:** image view creation checks `ImageViewDesc` metadata
  (`image_view_desc_valid_for_image`), but does not re-check descriptor usage
  at write time. Uploads cover the base mip and base layer only (single-mip/
  single-layer tightly packed copies with offset `{0,0,0}`); mip-level copies
  beyond generation are limited to `readback_image_mip`. Mipmap generation uses
  blit and requires format blit support.
- **Tooling:** no validation-layer integration or automated validation-layer
  runs; no shader compiler (`glslc`/`glslangValidator`) is bundled — fixtures
  generate SPIR-V with their own pure-Python builders. `GPU_ERR_MEMORY_BUDGET`
  is defined but not currently returned by the backend; shader hot reload is
  driven by the caller (`ShaderDependencySet`/`ShaderHotReloader`).
- **Scope:** no scene engine, editor, game framework, or backend material
  system on top of this layer.

## Writing another backend

A future backend (for example a software or console backend) is expected to:

1. Depend only on `gpu_types`, `gpu_resource`, `gpu_descriptor`, `gpu_sync`,
   `gpu_graph`, `gpu_asset`, `gpu_shader`, `gpu_command`, `gpu_pipeline`,
   `gpu_presentation`, `gpu_frame`, and (optionally) `gpu_util`, `gpu_memory`,
   `gpu_material`; keep its own native type imports private to its module.
2. Store native handles in `ResourceRegistry` slots (or an equivalent slot
   table keyed by `GpuHandle`) and honour `READY`/`IN_USE`/`RETIRED`/`FREED`
   transitions, dependency blocking, in-flight serials, and `reclaim` semantics.
3. Reuse `validate_descriptor_write` so descriptor type/format/usage/binding
   errors match the CPU pool exactly.
4. Convert `SyncBarrier` values to its own stage/access model rather than
   inventing a parallel barrier vocabulary, and reject barriers that
   `validate_barrier_shape` / `SyncTracker` reject.
5. Accept a `RenderGraphPlan` and execute its pass order and barriers, or at
   least apply its barrier list.
6. Reuse `CommandList` for recorded work, `GraphicsPipelineCache` and
   `ComputePipelineCache` for pipeline reuse, `PresentationState`/
   `SwapchainConfig` for swapchain policy, and `FrameScheduler`/`FrameResources`
   for frame state instead of building parallel bookkeeping.
7. Report capability limits through explicit status codes (for example
   `GPU_ERR_UNSUPPORTED`) instead of emulating silently.

No second backend exists in `1.129-beta`, and none is declared in the package
manifest beyond `vulkan`.

## CPU-only builds

A program that imports only the pure modules (`gpu_types`, `gpu_resource`,
`gpu_descriptor`, `gpu_sync`, `gpu_graph`, `gpu_asset`, `gpu_shader`,
`gpu_command`, `gpu_pipeline`, `gpu_presentation`, `gpu_frame`, `gpu_util`,
`gpu_memory`, `gpu_material`) builds and runs without linking Vulkan and
without a GPU. `gpu_vulkan` links against `vulkan-1`
through the package manifest; `VulkanGpu.create` returns `GPU_ERR_BACKEND` when
no Vulkan runtime is available, and graphics/presentation calls return
`GPU_ERR_UNSUPPORTED` when the required device extensions are unavailable.
`gpu_win32` additionally requires the `win32` package. Fixtures that need a GPU
are marked `requires_vulkan` and are skipped by the test runner on machines
without a Vulkan ICD; a skip is never reported as a pass.
