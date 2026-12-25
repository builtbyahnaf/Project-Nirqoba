# GPU Limitations (1.129-beta)

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** honest list of what `1.129-beta` does **not** support or has not
validated, complementing [gpu-validation-matrix.md](gpu-validation-matrix.md)
and the GPU section of `TODO.md`. Capabilities marked unavailable were not
tested and are not claimed; unsupported features fail with an explicit status
code rather than silently degrading. Features delivered in `1.125-beta` remain
subject to the limits below.

## Validation and environment limits

| Limit | Detail |
|---|---|
| No validation-layer runs | No Vulkan SDK or validation layers were installed (`VULKAN_SDK` unset). The backend and fixtures never claim layer-clean validation. GPU-assisted validation was not used. |
| No software Vulkan ICD | A software rasterizer was not installed or run; "CPU-only tested" refers to backend-independent policy modules built and executed without Vulkan, not to a software Vulkan backend. |
| Native Linux x86_64 unvalidated | Only Windows x64 was executed. The pure modules do not depend on the platform, but Linux build/run was not performed and is not claimed. |
| Device loss / swapchain loss / OOM not fault-injected | `VK_ERROR_DEVICE_LOST` sets `device_lost` and later calls return `GPU_ERR_BACKEND`; `LOST` transitions presentation state to `GPU_SWAPCHAIN_LOST`. No hardware fault was injected and no automatic recovery exists beyond error propagation. |
| No bundled shader compiler | `glslc`/`glslangValidator` are not bundled or required. Fixtures generate SPIR-V with pure-Python builders or ship tiny committed `.spv` inputs; a toolchain-based shader compile path is not tested. |
| One backend only | Only the Vulkan backend exists (`lib/gpu/gpu_vulkan.nrqba`); no software or alternative backend is declared. |
| Presentation hardware path | Validated only on Windows x64 with an Intel Iris Xe (integrated) device, Vulkan Loader `1.4.313.0`; other Windows GPUs/drivers were not tested. |
| Hardware feature coverage | `VK_EXT_debug_utils`, `VK_EXT_memory_budget`, 4x MSAA (RGBA8 color + D32 depth + resolve), D24S8 depth/stencil, instancing/indirect draws, texture arrays, cubemaps, and mip generation were exercised on the Intel Iris Xe only. Other devices may report different sample counts, color-attachment counts, limits, or extension availability; callers should query `capabilities()`, `device_limits()`, and `format_support()`. |

## Rendering feature limits

| Limit | Detail |
|---|---|
| MSAA is single-color + resolve only | Multisampled pipelines/attachments are supported through `pipeline_desc_set_samples_count` and `create_image_ex` for sample counts `1/2/4/8/16/32/64`, but a graphics pipeline with `samples > 1` requires `color_count == 1` (`GPU_ERR_PIPELINE_TARGET` otherwise), and resolve is exposed only through `begin_offscreen_pass_resolve(color, resolve, depth, ...)`. Swapchain passes and `begin_offscreen_pass`/`begin_offscreen_pass_mrt` do not support samples > 1 (pipeline/pass layout mismatch). Legacy `create_image(ImageDesc)` and `pipeline_desc_set_samples` keep rejecting `samples != 1` with `GPU_ERR_UNSUPPORTED`. |
| MSAA resolve constraints | The resolve target must be a distinct single-sample image with the same format and extents, `GPU_IMAGE_USAGE_COLOR_ATTACHMENT`, and single mip/layer/depth; the multisample color target must have `samples >= 2` and single mip/layer/depth; optional depth must match the color sample count. There is no multi-target MSAA resolve, no depth resolve API, no per-sample shading settings, and no sample-position control. |
| Depth/stencil format support | `D32_SFLOAT` and `D24_UNORM_S8_UINT` are the supported depth formats; stencil testing/writing is configured through `pipeline_desc_set_stencil_state`. The stencil aspect of `D24_UNORM_S8_UINT` is cleared/sampled/copied via the combined aspect, but buffer↔image copies and readbacks use the depth-only aspect; there is no stencil-only readback API. `clear_depth_image` requires `GPU_IMAGE_USAGE_DEPTH_ATTACHMENT` and `GPU_IMAGE_USAGE_TRANSFER_DST`; render-pass depth clears always clear stencil to 0. |
| Color target formats | Pipeline color targets accept `RGBA8_UNORM`, `RGBA8_SRGB`, `BGRA8_UNORM`, `BGRA8_SRGB`, and `RGBA16_SFLOAT`. Other image formats exist for textures/transfer but are not render-target devices for graphics pipelines. |
| No dynamic rendering or secondary command buffers | Rendering goes through cached `VkRenderPass`/`VkFramebuffer` objects and primary per-frame command buffers; `capabilities().has_dynamic_rendering` is false and secondary command buffers are not exposed. |
| Shader stages | Graphics pipelines have exactly one vertex and one fragment stage (`create_graphics_pipeline`); compute pipelines have one compute stage. Both shader modules use entry point `main`. Geometry, tessellation, and mesh shaders are not supported. |
| Graphics pipeline shader/layout validation is still shallow | `create_graphics_pipeline` checks that the handles are live shader modules and a live `GPU_KIND_DESCRIPTOR_LAYOUT`, but it does not compare shader reflection metadata (bindings, push-constant size) against the layout. `validate_shader_interface` checks vertex→fragment interface consistency on the CPU side, and the material layer validates variant keys, but the backend graphics path still relies on native pipeline-creation failure (`GPU_ERR_BACKEND`) or undefined behaviour if the driver accepts mismatches. Compute pipeline creation does check reflected bindings against the descriptor layout. |
| Pipeline requires a descriptor-layout handle | `desc.pipeline_layout` must be a `GPU_KIND_DESCRIPTOR_LAYOUT` even when no descriptor sets are bound; a graphics pipeline layout is built with one descriptor-set layout and one vertex\|fragment push-constant range sized from the device limit (minimum 128 bytes). |
| No descriptor set index > 0 binding | `CommandList` has `CMD_MAX_DESCRIPTOR_SETS = 4` reserved, but `bind_descriptor_set` is only executed for set index 0 at playback; sets above 0 are not bound. |
| Push constants | `push_constants` in a command list requires `0 < bytes <= 128` (`CMD_MAX_PUSH_BYTES`) and a multiple of 4; compute pipeline creation reports the device push-constant limit (minimum 128) and validates the shader block against it. There is no per-pipeline custom push-constant byte range in the command API. |
| Vertex input limits | Max 4 vertex bindings and 8 vertex attributes; vertex attribute validation checks format, binding presence, offset+size ≤ stride, and duplicate locations. Instanced vertex bindings (`GPU_VERTEX_RATE_INSTANCE`), non-zero `first_instance`, and primitive restart are supported. |
| MRT | `begin_offscreen_pass_mrt` exposes up to four color attachments plus optional depth; `GraphicsPipelineDesc` and the render-pass cache accept up to 4 color targets. All color attachments in a pass share the recorded clear color; per-attachment clear colors are not supported. `begin_offscreen_pass` keeps its two-color API. |
| Swapchain passes are color-only | Swapchain render passes have a single color attachment, no depth attachment, no MSAA resolve, and no MRT; `CMD_CLEAR_DEPTH` on a swapchain pass returns `GPU_ERR_UNSUPPORTED`. |
| Offscreen attachment layout after pass | Offscreen pass attachments are left in `COLOR_ATTACHMENT`/`DEPTH_ATTACHMENT` layouts; callers must use an explicit barrier/transition to sample or copy them later (the multipass fixture demonstrates the `SHADER_READ_ONLY` barrier). |
| Conservative pre-barrier for load passes | Non-cleared attachments (offscreen load passes and swapchain load passes) insert a pre-barrier from the tracked layout (or `UNDEFINED`) using conservative stage/access masks rather than minimal per-pass masks. |
| Temporary offscreen framebuffers | Created during playback (one `create_temp_framebuffer` per offscreen pass) and bounded to `VULKAN_GPU_MAX_TEMP_FBS = 16` per frame slot; playback allocates a small attachment array per offscreen pass, which is the only allocation on the playback path. |
| Render-pass cache fixed at 64, no eviction | `VULKAN_GPU_RENDER_PASS_CACHE_CAPACITY = 64`; when full, new render passes fail with `GPU_ERR_CAPACITY` (entries are not evicted or LRU-replaced). |
| Pipeline cache fixed at 128, round-robin | `VULKAN_GPU_PIPELINE_CACHE_CAPACITY = 128` (graphics and compute caches separately); eviction is round-robin (cycling `next_evict`), not LRU. Releasing a pipeline invalidates its entry; releasing a descriptor layout invalidates all entries built from it; releasing a shader invalidates entries referencing its handle. |
| Pipeline/pass target layout equality | A bound graphics pipeline's `RenderTargetLayout` must exactly equal the pass layout (color count/formats, depth format, samples); mismatch fails at bind with `GPU_ERR_PIPELINE_TARGET`. |
| Copy granularity | Buffer/image copies and uploads/readbacks cover the base mip level and base layer only (except `generate_mipmaps` and `readback_image_mip`, which generate/read a chosen mip and optional layer range), tightly packed, with image offset `{0,0,0}`. Sub-rect upload/copy helpers for individual array layers or mip levels are not provided through the command list. |
| Subresource views and mipmaps | `create_image_view_ex` supports 2D/2D-array/cube/cube-array/3D views with mip/layer ranges. `generate_mipmaps` is blit-based, works on single-slice color 2D/array/cube images with `mip_levels > 1`, requires `TRANSFER_SRC` and `TRANSFER_DST` usage and format blit support (`blit_src`/`blit_dst`, else `GPU_ERR_UNSUPPORTED`), and rejects depth and 3D images. `readback_image_mip` reads one mip over a layer range from a 2D/array/cube image (depth != 1 and 3D images are rejected as unsupported), requires `TRANSFER_SRC` usage and an exact byte count. |
| Texture arrays, cubemaps, 3D images | `capabilities().supports_texture_arrays` and `supports_cubemaps` report true when images/views/sampling paths exist; `supports_3d_images` follows graphics/compute queue availability rather than a probed 3D-image feature bit. 3D images can be created/sampled but there is no 3D rendering or readback helper beyond `readback_image`/copy for single-slice data. |
| Transient aliasing not implemented in the backend allocator | Render-graph plans report lifetime intervals and alias slots, but the Vulkan backend creates a distinct native resource per handle; it does not alias physical memory between transient resources. |

## Command recording and playback limits

| Limit | Detail |
|---|---|
| Fixed command-list capacity | `CommandList.create(capacity)` accepts `1..4096` ops; payload capacity is `capacity * 128` bytes (all push constants and debug labels share it). Recording fails with `GPU_ERR_CAPACITY` when full; lists do not grow implicitly. No allocations occur while recording. |
| Record-time failure does not change state | A record-time validation failure records `CommandDiagnostic` and returns the status while the list stays `RECORDING`; the caller must call `invalidate(code)` (→ `INVALID`) or `reset()`. |
| Viewport/scissor must follow pipeline bind | `bind_graphics_pipeline` (and vertex/index bind) resets viewport/scissor/vertex/index/descriptor flags; a draw requires pipeline, viewport, scissor, and vertex buffer bound in that order. |
| Descriptor/pipeline layout match | Descriptor sets bound at playback must have been created from the bound pipeline's layout handle (only set index 0 is bound); mismatches fail during playback. |
| Single active frame and slot | `execute_command_list` requires an active frame in `RECORDING` state, the list in `READY`, and no stored slot error; otherwise `GPU_ERR_FRAME_STATE` or `GPU_ERR_COMMAND_STATE` with no list mutation. |
| Failed playback requires `abort_frame` | On a playback failure the slot error is stored, the list is invalidated at the failing op, frame layouts are restored, and the frame remains `RECORDING`. `end_frame()` returns the stored error without submitting; the caller must call `abort_frame()` before starting another frame. |
| Caller owns `mark_complete` | Playback marks a list `SUBMITTED` and does not move it to `COMPLETE`; after waiting the slot, the caller must call `list.mark_complete()` before `reset()`/`begin()` can reuse it. |
| Touched handles capped at 128 per slot | Every handle used by executed lists (including descriptor-set references, transfer targets, and the swapchain for swapchain passes) is tracked per slot, deduplicated, capped at `VULKAN_GPU_MAX_TOUCHED = 128`; exceeding the cap fails execution. Releasing a touched resource while the slot references it returns `GPU_ERR_IN_FLIGHT`. |
| Indirect draws/dispatch | Indirect buffers must carry `GPU_BUFFER_USAGE_INDIRECT` and 4-byte-aligned offsets; draw strides default to 16 (draw) / 20 (indexed) and must be valid multiples of 4. Draw/dispatch counts stored in the buffer are not CPU-validated—invalid GPU-side counts can produce undefined results or driver errors. |
| Recorded barrier playback | `CMD_OP_BARRIER` is only valid outside passes; playback rejects queue ownership transfers or differing source/destination queues with `GPU_ERR_UNSUPPORTED` (those remain available through `apply_barrier`/`apply_barriers`). An image barrier's old layout must match the tracked layout or be `UNDEFINED`. |
| Timestamp capacity | Each frame slot records at most four timestamp pairs (`VULKAN_GPU_TIMESTAMPS_PER_FRAME = 8` queries); a fifth pair fails playback with `GPU_ERR_CAPACITY`. Timestamps are raw device ticks (no nanosecond conversion), require query-pool support (`timestamp_enabled()`), and `read_timestamps` must be called after submission while the slot is not recording; `max_pairs` smaller than the recorded count returns `GPU_ERR_CAPACITY`. |
| Debug labels | Labels are limited to 1..64 UTF-8 bytes (`CMD_MAX_DEBUG_LABEL_BYTES`) and nesting depth 8 (`CMD_MAX_DEBUG_LABEL_DEPTH`). Without `VK_EXT_debug_utils` they are recorded and validated but replay as no-ops. |

## Compute, materials, memory, and shader limits

| Limit | Detail |
|---|---|
| Compute pipeline validation split | `validate_compute_pipeline_shader` checks the compute entry, push block vs device limit, workgroup size (when `LocalSize` is present; `LocalSizeId` is not evaluated), specialization constants/overrides, and `desc.push_constant_bytes` equality; descriptor-layout binding checks happen only inside native pipeline creation. `create_compute_pipeline` (legacy signature) does not take overrides or use the cache; `create_compute_pipeline_with_desc` does both. |
| Compute dispatch | `dispatch_compute_async` rejects zero group counts (`GPU_ERR_INVALID_ARGUMENT`), groups beyond device dispatch limits (`GPU_ERR_DEVICE_LIMIT`), layout/set mismatches (`GPU_ERR_DESCRIPTOR_BINDING`), and push-size mismatches (`GPU_ERR_INVALID_ARGUMENT`). Indirect dispatch counts are not CPU-validated. |
| Material system is CPU-only | `gpu_material.nrqba` provides `GpuMaterialDesc`, `MaterialParameter`, `MaterialVariantKey`, `MaterialLibrary`, and `MaterialVariantCache`; there is no backend material creation, binding, or draw API. Variants validate and expand to graphics pipeline descriptions that the caller creates; `MaterialLibrary` does not evict when full, `MaterialVariantCache` replaces entries round-robin. |
| Memory planning is CPU-only | The backend allocates one native allocation per resource plus staging buffers and tracks `memory_stats()` (live/peak/cumulative bytes and counts, heap sizes, and `VK_EXT_memory_budget` figures when available). `gpu_memory.MemoryPool`, `RetirementQueue`, and budget plans are pure planners and are not wired into the backend allocator. `GPU_ERR_MEMORY_BUDGET` is a defined status code but is not returned by the backend; budget fits/overruns are reported by `MemoryBudgetPlan` fields. |
| Memory budget extension is optional | `has_driver_budget` is true only when `VK_EXT_memory_budget` is enabled and the query succeeds with a positive budget; without it the driver budget/usage fields are zero and only heap sizes are available. |
| Shader dependency tracking and hot reload are caller-side | `ShaderDependencySet` does not read files when paths are registered; `poll()` re-reads all files and leaves the committed baseline intact on failure. `ShaderHotReloader.load()` is the only parser path: a disabled reloader returns `GPU_ERR_HOT_RELOAD` detail 1, parse failure returns detail 2 and keeps the previous digest/revision, and read failures return `GPU_ERR_SHADER_IO`. Rebuilding pipelines from a reloaded module is left to the caller. |
| Shader interface validation scope | `validate_shader_interface(vertex, fragment)` checks location presence and component counts between vertex outputs and fragment inputs (and requires both entry points); it does not validate types beyond component counts or reflection against a pipeline layout. |
| Pipeline caches can be invalidated by shader release | Releasing a shader handle calls `invalidate_shader` on both graphics and compute caches before destroying the module; standalone caches also invalidate entries by shader handle. Caches are not persisted to disk. |

## Presentation limits

| Limit | Detail |
|---|---|
| Windows-only surface path | Presentation is implemented through `VK_KHR_win32_surface` and `gpu_win32.create_surface`; X11/Wayland/macOS surfaces are not implemented. `gpu_win32` requires the consuming project to depend on both `gpu` and `win32`. |
| One active swapchain | Creating a second swapchain while one is active returns `GPU_ERR_DEPENDENCY`; release the existing swapchain first. `VULKAN_GPU_MAX_SWAPCHAIN_IMAGES = 16` caps images per swapchain. |
| Single pending acquisition | `PresentationState` tracks one acquired image at a time (`has_acquired()`); acquire/present counters and state transitions are for one swapchain with one image in acquisition per frame slot. |
| No automatic swapchain recreation | `begin_frame` blocks/returns `GPU_ERR_SWAPCHAIN_MINIMIZED` while minimized and `GPU_ERR_SWAPCHAIN_OUT_OF_DATE` when the swapchain is out of date after acquire/resize. The caller must call `request_resize`/`swapchain_resize`/`swapchain_recreate` at a safe point (no frame mid-record, no acquired image) and retry. |
| `swapchain_recreate` requires full quiescence | Returns `GPU_ERR_FRAME_IN_FLIGHT` while an image is acquired/pending; waits all frames and device idle before replacing native objects (old objects retired only after the replacement succeeds). |
| Present-mode and format fallbacks | Unsupported present modes fall back to FIFO and unsupported formats fall back to available surface formats via `resolve_swapchain_config`; the application discovers the actual config through `swapchain_config`. |
| Device loss | Only flagging (`device_lost`, `GPU_ERR_BACKEND`) and `GPU_SWAPCHAIN_LOST` state are implemented; no device recreation/recovery. |

## Frame orchestration limits

| Limit | Detail |
|---|---|
| Frames in flight | `1..4` slots (`GPU_FRAME_MAX_IN_FLIGHT = 4`), default 2 (`GPU_FRAME_DEFAULT_IN_FLIGHT`). `set_frames_in_flight` is rejected with `GPU_ERR_FRAME_IN_FLIGHT` while a frame is open, unwaited submitted work exists, or resources/framelocals are bound. |
| Per-slot capacities | `VULKAN_GPU_FRAME_RESOURCE_CAPACITY = 32` resources and 32 framelocals per slot, 16 temporary framebuffers, 128 touched handles, 4 timestamp pairs; exceeding these fails with `GPU_ERR_CAPACITY`. |
| Waited slot bookkeeping | A waited slot keeps its in-flight flag until the next `begin_frame()` reclaims it and increments `frame_reusable_count`; `frame_in_flight_count` counts only submitted, unwaited slots. |
| Headless frames | Headless mode uses the same scheduler/command buffer/fence lifecycle without image acquisition; presentation accessors report no acquired image. |
| No scene engine/editor/game framework | The layer is deliberately limited to recording, pipelines, materials-as-policy, swapchains/surfaces, and frame orchestration. There is no entity/scene manager, renderer framework, editor, or automatic asset hot-reload pipeline on top of it. |
| Render graph integration | The render graph remains a planner: it orders passes and plans barriers, but it does not automatically record `CommandList` ops or create render passes/pipelines. Callers execute pass bodies in plan order and use `apply_render_graph_plan` (or record barriers in a list) themselves. |

## Deferred work

Tracked in the GPU section of `TODO.md`; not part of `1.129-beta`:

- Multi-target MSAA resolve, depth MSAA resolve, swapchain/MSAA, and
  sample-position/per-sample shading controls.
- Stencil-only readback and stencil aspect copy helpers.
- Dynamic rendering, secondary command buffers, descriptor set index > 0,
  more than four MRT attachments, per-attachment clear colors, swapchain depth
  attachments.
- Sub-rect/subresource upload and copy helpers for individual mip levels or
  array layers beyond `generate_mipmaps`/`readback_image_mip`.
- Transient resource memory aliasing in the backend allocator and wiring
  `MemoryPool`/`RetirementQueue`/budget plans into the backend.
- A backend material/binding API (materials remain a CPU-side library and
  variant cache).
- Non-Windows surface/presentation paths (X11/Wayland) and a software backend.
- Vulkan validation-layer CI runs and a software Vulkan ICD test environment.
- Hardware fault-injection tests for device loss, swapchain loss, and OOM;
  device-loss recovery/recreation.
- Linux x86_64 validation for the GPU layer.
- A GLSL/HLSL compiler or shader toolchain (shaders remain SPIR-V inputs).
- Geometry/tessellation/mesh shaders and `LocalSizeId` workgroup evaluation.
- Timestamp nanosecond conversion and GPU timestamp calibration.
