# GPU Limitations (1.125-beta)

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** honest list of what `1.125-beta` does **not** support or has not
validated, complementing [gpu-validation-matrix.md](gpu-validation-matrix.md)
and the GPU section of `TODO.md`. Capabilities marked unavailable were not
tested and are not claimed; unsupported features fail with an explicit status
code rather than silently degrading.

## Validation and environment limits

| Limit | Detail |
|---|---|
| No validation-layer runs | No Vulkan SDK or validation layers were installed (`VULKAN_SDK` unset). The backend and fixtures never claim layer-clean validation. |
| No software Vulkan ICD | A software rasterizer was not installed or run; "CPU-only tested" refers to backend-independent policy modules built and executed without Vulkan, not to a software Vulkan backend. |
| Native Linux x86_64 unvalidated | Only Windows x64 was executed. The pure modules do not depend on the platform, but Linux build/run was not performed and is not claimed. |
| Device loss / swapchain loss / OOM not fault-injected | `VK_ERROR_DEVICE_LOST` sets `device_lost` and later calls return `GPU_ERR_BACKEND`; `LOST` transitions presentation state to `GPU_SWAPCHAIN_LOST`. No hardware fault was injected and no automatic recovery exists beyond error propagation. |
| No bundled shader compiler | `glslc`/`glslangValidator` are not bundled or required. Fixtures generate SPIR-V with pure-Python builders; a toolchain-based shader compile path is not tested. |
| One backend only | Only the Vulkan backend exists (`lib/gpu/gpu_vulkan.nrqba`); no software or alternative backend is declared. |
| Presentation hardware path | Validated only on Windows x64 with an Intel Iris Xe (integrated) device, Vulkan Loader `1.4.313.0`; other Windows GPUs/drivers were not tested. |

## Rendering feature limits

| Limit | Detail |
|---|---|
| No multisampling | `ImageDesc.samples != 1` and `GraphicsPipelineDesc.samples != 1` are rejected (`GPU_ERR_UNSUPPORTED`); render passes and swapchain images are sample count 1. |
| Depth format limited to `D32_SFLOAT` | No stencil formats and no combined depth-stencil attachments; `pipeline_desc_set_depth_target` accepts only `D32_SFLOAT` (or `UNKNOWN`). Depth compare/test/write are supported for D32. |
| Color target formats | Pipeline color targets accept only `RGBA8_UNORM`, `RGBA8_SRGB`, `BGRA8_UNORM`, and `BGRA8_SRGB`. Other image formats exist for textures/transfer but are not render-target devices for graphics pipelines. |
| No dynamic rendering or secondary command buffers | Rendering goes through cached `VkRenderPass`/`VkFramebuffer` objects and primary per-frame command buffers; secondary command buffers are not exposed. |
| Shader stages | Graphics pipelines have exactly one vertex and one fragment stage (`create_graphics_pipeline`); both shader modules use entry point `main`. Geometry, tessellation, and mesh shaders are not supported. |
| Graphics pipeline shader/layout validation is shallow | `create_graphics_pipeline` checks that the handles are live shader modules and a live `GPU_KIND_DESCRIPTOR_LAYOUT`, but it does not compare shader reflection metadata (stage, entry point, bindings, push-constant size) against the pipeline description or layout. Mismatches surface only as native pipeline-creation failure (`GPU_ERR_BACKEND`) or undefined behaviour if the driver accepts them. |
| Pipeline requires a descriptor-layout handle | `desc.pipeline_layout` must be a `GPU_KIND_DESCRIPTOR_LAYOUT` even when no descriptor sets are bound; a graphics pipeline layout is built with one descriptor-set layout and one 128-byte vertex\|fragment push-constant range. |
| No descriptor set index > 0 binding | `CommandList` has `CMD_MAX_DESCRIPTOR_SETS = 4` reserved, but `bind_descriptor_set` is only executed for set index 0 at playback; sets above 0 are not bound. |
| Push constants fixed at 128 bytes | Vertex\|fragment push-constant range is fixed to 128 bytes; `push_constants` requires `0 < bytes <= 128` and a multiple of 4. No per-pipeline custom range layout. |
| Vertex input limits | Max 4 vertex bindings and 8 vertex attributes; vertex attribute validation checks format, binding presence, offset+size ≤ stride, and duplicate locations. |
| MRT API capped at 2 attachments | `GraphicsPipelineDesc` and the render-pass cache accept up to 4 color targets, but `begin_offscreen_pass` exposes only `color0` and optional `color1`; playback validates only those two, so more than 2 simultaneous render targets is not reachable through the command API. |
| One clear color for all MRT attachments | All color attachments in a pass share the recorded clear color (the first clear color value loop); per-attachment distinct clear colors are not supported. |
| Swapchain passes are color-only | Swapchain render passes have a single color attachment, no depth attachment and no MSAA; `CMD_CLEAR_DEPTH` on a swapchain pass returns `GPU_ERR_UNSUPPORTED`. Offscreen passes support optional D32 depth. |
| Offscreen attachment layout after pass | Offscreen pass attachments are left in `COLOR_ATTACHMENT`/`DEPTH_ATTACHMENT` layouts; callers must use an explicit barrier/transition to sample or copy them later (the multipass fixture demonstrates the `SHADER_READ_ONLY` barrier). |
| Conservative pre-barrier for load passes | Non-cleared attachments (offscreen load passes and swapchain load passes) insert a pre-barrier from the tracked layout (or `UNDEFINED`) using conservative stage/access masks rather than minimal per-pass masks. |
| Temporary offscreen framebuffers | Created during playback (one `create_temp_framebuffer` per offscreen pass) and bounded to `VULKAN_GPU_MAX_TEMP_FBS = 16` per frame slot; playback allocates a small attachment array per offscreen pass, which is the only allocation on the playback path. |
| Render-pass cache fixed at 64, no eviction | `VULKAN_GPU_RENDER_PASS_CACHE_CAPACITY = 64`; when full, new render passes fail with `GPU_ERR_CAPACITY` (entries are not evicted or LRU-replaced). |
| Pipeline cache fixed at 128, round-robin | `VULKAN_GPU_PIPELINE_CACHE_CAPACITY = 128`; eviction is round-robin (cycling `next_evict`), not LRU. Releasing a pipeline invalidates its entry; releasing a descriptor layout invalidates all entries built from it. |
| Pipeline/pass target layout equality | A bound graphics pipeline's `RenderTargetLayout` must exactly equal the pass layout (color count/formats, depth format, samples); mismatch fails at bind with `GPU_ERR_PIPELINE_TARGET`. |
| Copy granularity | Buffer/image copies and uploads/readbacks cover the base mip level and base layer only, tightly packed, with image offset `{0,0,0}`. Multi-mip, array-layer, cube, or sub-rect upload/copy helpers are not provided. |
| Transient aliasing not implemented in the backend allocator | Render-graph plans report lifetime intervals and alias slots, but the Vulkan backend creates a distinct native resource per handle; it does not alias physical memory between transient resources. |

## Command recording and playback limits

| Limit | Detail |
|---|---|
| Fixed command-list capacity | `CommandList.create(capacity)` accepts `1..4096` ops; payload capacity is `capacity * 128` bytes (all push constants share it). Recording fails with `GPU_ERR_CAPACITY` when full; lists do not grow implicitly. No allocations occur while recording. |
| Record-time failure does not change state | A record-time validation failure records `CommandDiagnostic` and returns the status while the list stays `RECORDING`; the caller must call `invalidate(code)` (→ `INVALID`) or `reset()`. |
| Viewport/scissor must follow pipeline bind | `bind_graphics_pipeline` (and vertex/index bind) resets viewport/scissor/vertex/index/descriptor flags; a draw requires pipeline, viewport, scissor, and vertex buffer bound in that order. |
| Descriptor/pipeline layout match | Descriptor sets bound at playback must have been created from the bound pipeline's layout handle (only set index 0 is bound); mismatches fail during playback. |
| Single active frame and slot | `execute_command_list` requires an active frame in `RECORDING` state, the list in `READY`, and no stored slot error; otherwise `GPU_ERR_FRAME_STATE` or `GPU_ERR_COMMAND_STATE` with no list mutation. |
| Failed playback requires `abort_frame` | On a playback failure the slot error is stored, the list is invalidated at the failing op, frame layouts are restored, and the frame remains `RECORDING`. `end_frame()` returns the stored error without submitting; the caller must call `abort_frame()` before starting another frame. |
| Caller owns `mark_complete` | Playback marks a list `SUBMITTED` and does not move it to `COMPLETE`; after waiting the slot, the caller must call `list.mark_complete()` before `reset()`/`begin()` can reuse it. |
| Touched handles capped at 128 per slot | Every handle used by executed lists (including descriptor-set references and the swapchain for swapchain passes) is tracked per slot, deduplicated, capped at `VULKAN_GPU_MAX_TOUCHED = 128`; exceeding the cap fails execution. Releasing a touched resource while the slot references it returns `GPU_ERR_IN_FLIGHT`. |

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
| Per-slot capacities | `VULKAN_GPU_FRAME_RESOURCE_CAPACITY = 32` resources and 32 framelocals per slot, 16 temporary framebuffers, 128 touched handles; exceeding these fails with `GPU_ERR_CAPACITY`. |
| Waited slot bookkeeping | A waited slot keeps its in-flight flag until the next `begin_frame()` reclaims it and increments `frame_reusable_count`; `frame_in_flight_count` counts only submitted, unwaited slots. |
| Headless frames | Headless mode uses the same scheduler/command buffer/fence lifecycle without image acquisition; presentation accessors report no acquired image. |
| No scene engine/editor/game framework | The layer is deliberately limited to recording, graphics pipelines, swapchains/surfaces, and frame orchestration. There is no material/shader graph system, entity/scene manager, renderer framework, editor, or asset hot-reload pipeline on top of it. |
| Render graph integration | The render graph remains a planner: it orders passes and plans barriers, but it does not automatically record `CommandList` ops or create render passes/pipelines. Callers execute pass bodies in plan order and use `apply_render_graph_plan` (or record barriers in a list) themselves. |

## Deferred work

Tracked in the GPU section of `TODO.md`; not part of `1.125-beta`:

- Multisampled pipelines/attachments and MSAA resolve.
- Stencil formats and combined depth-stencil attachments.
- Dynamic rendering, secondary command buffers, descriptor set index > 0,
  more than two MRT attachments through the command API, per-attachment clear
  colors, swapchain depth attachments.
- mipmap/array/cube image creation upload helpers and view/copy sub-rect APIs.
- Transient resource memory aliasing in the backend allocator.
- Non-Windows surface/presentation paths (X11/Wayland) and a software backend.
- Vulkan validation-layer CI runs and a software Vulkan ICD test environment.
- Hardware fault-injection tests for device loss, swapchain loss, and OOM;
  device-loss recovery/recreation.
- Linux x86_64 validation for the GPU layer.
- A GLSL/HLSL compiler or shader toolchain (shaders remain SPIR-V inputs).
