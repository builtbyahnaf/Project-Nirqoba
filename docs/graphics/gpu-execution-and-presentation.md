# GPU Execution and Presentation

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** introduced in `1.125-beta` and extended in `1.129-beta` (compute
pipelines/dispatch, indirect draws, 4-target MRT, MSAA resolve, depth/stencil,
fill/clear/copy/blit operations, timestamps and debug labels). Backend-independent
recording, pipeline, presentation, and frame policy modules (`gpu_command`,
`gpu_pipeline`, `gpu_presentation`, `gpu_frame`, plus the `1.129-beta` `gpu_util`
helpers) are validated by CPU-only fixtures on Windows x64. The Vulkan
graphics/presentation path is validated on Windows x64 against a real Intel Iris
Xe device; native Linux x86_64 validation was not run, no Vulkan validation
layers were installed, and the Win32 surface path is Windows-only. See
[gpu-validation-matrix.md](gpu-validation-matrix.md),
[gpu-limitations.md](gpu-limitations.md), and `TODO.md`.

This guide describes the layer that turns the `1.117-beta` GPU foundation
(resources, descriptors, synchronization, render graph, shaders) into recorded
graphics/compute work, offscreen rendering, window presentation, and multi-frame
orchestration. No scene engine, editor, or game framework is part of this layer:
the API records command lists, creates graphics and compute pipelines, manages a
surface/swapchain, and drives frames. Related guides:
[gpu-compute.md](gpu-compute.md), [gpu-advanced-rendering.md](gpu-advanced-rendering.md),
[gpu-shader-pipelines.md](gpu-shader-pipelines.md), and
[gpu-memory-and-transfers.md](gpu-memory-and-transfers.md).

## Layer overview

| Module | Role | Backend? |
|---|---|---|
| `lib/gpu/gpu_command.nrqba` | `CommandList`: fixed-capacity op/payload recording (ops `1..32`), state machine, record-time validation, diagnostics | No |
| `lib/gpu/gpu_pipeline.nrqba` | `GraphicsPipelineDesc`, `ComputePipelineDesc`, `RenderTargetLayout`, validation, `GraphicsPipelineCache`, `ComputePipelineCache`, shader/layout checks | No |
| `lib/gpu/gpu_presentation.nrqba` | `SurfaceCaps`, `SwapchainConfig`, format/present-mode/extent resolution, `PresentationState` | No |
| `lib/gpu/gpu_frame.nrqba` | `FrameScheduler`, `FrameResources` (slots, frames in flight, per-slot resources) | No |
| `lib/gpu/gpu_util.nrqba` | Range/region/staging/mip/timestamp/diagnostic planning helpers | No |
| `lib/gpu/gpu_win32.nrqba` | `create_surface(gpu, window)` adapting `win32.NativeWindow` | win32 + Vulkan |
| `lib/gpu/gpu_vulkan.nrqba` | Graphics/compute pipelines, render-pass cache, command playback, swapchain/surface lifecycle, frame lifecycle, resolution, timestamps, presentation | Vulkan |

The pure modules never mention Vulkan types. The Vulkan backend reuses them
(`CommandList` for playback, `GraphicsPipelineCache`/`ComputePipelineCache` for
cache statistics, `PresentationState`/`SwapchainConfig` for swapchain policy,
`FrameScheduler`/`FrameResources` for frame state) rather than keeping parallel
bookkeeping.

## Command recording (`gpu_command`)

`CommandList.create(capacity)` accepts `1..4096`; a capacity outside that range
returns `GPU_ERR_INVALID_ARGUMENT`. Each list owns one fixed op array and one
8-bit payload buffer, so recording writes into preallocated storage; playback
does not allocate per operation.

### State machine

| State | Meaning | Valid transitions |
|---|---|---|
| `CMD_STATE_NEW` (0) | Created, never recorded | `begin()` -> `RECORDING` |
| `CMD_STATE_RECORDING` (1) | Open for recording | `end()` -> `READY`; `invalidate(code)` -> `INVALID`; `reset()` -> `NEW` |
| `CMD_STATE_READY` (2) | Recording complete, ready to submit | `mark_submitted()` -> `SUBMITTED`; `reset()` -> `NEW`; `invalidate` |
| `CMD_STATE_SUBMITTED` (3) | Executed by the backend | `mark_complete()` -> `COMPLETE`; `reset()` -> `NEW` |
| `CMD_STATE_COMPLETE` (4) | GPU work finished | `reset()` -> `NEW` |
| `CMD_STATE_INVALID` (5) | A record-time error or explicit invalidation occurred | `reset()` -> `NEW`; `invalidate(code)` keeps it invalid |

A record-time validation failure does **not** flip the state by itself: it
records a `CommandDiagnostic` (`code`, `state`, `op_count`, `error_op`,
`operation`) and returns the status code, leaving the list `RECORDING`. The
caller either calls `invalidate(code)` (marking the list `INVALID`) or
`reset()`s it. `state()`, `op_count()`, `payload_size()`, `pass_active()`,
`pass_is_swapchain()`, `timestamp_open()`, `debug_label_depth()`, `last_error()`,
`error_op_index()`, `error_operation()`, `diagnostic()`, `op_at(index)`,
`payload_offset(op)`, `payload_byte(offset)`, `capacity()`, `is_empty()`, and
`full()` expose list contents for tests and tooling.

### Operations

Operations are numbered `CMD_OP_*` `1..32` (`1..18` from `1.125-beta`,
`19..32` added in `1.129-beta`):

| Op | Recording call | Record-time requirements |
|---|---|---|
| 1 | `begin_swapchain_pass(r,g,b,a, depth, clear_flags)` | No pass active; optional `CMD_CLEAR_COLOR`/`CMD_CLEAR_DEPTH`; any other flag bit rejected |
| 2 | `begin_offscreen_pass(color0, color1, depth, r,g,b,a, clear_depth, clear_flags)` | No pass active; `color0` non-null; `CMD_CLEAR_DEPTH` requires a depth handle |
| 3 | `end_pass()` | Pass active |
| 4 | `bind_graphics_pipeline(pipeline)` | Pass active; non-null handle; resets viewport/scissor/vertex/index/descriptor flags |
| 5 | `bind_compute_pipeline(pipeline)` | No pass active; non-null handle |
| 6 | `bind_descriptor_set(set, set_index)` | Graphics pipeline bound in a pass, or compute pipeline bound outside a pass; `set_index` in range |
| 7 | `push_constants(data, bytes)` | Graphics or compute pipeline bound; `0 < bytes <= CMD_MAX_PUSH_BYTES` (128), multiple of 4; payload capacity available |
| 8 | `set_viewport(ViewportDesc)` | Graphics pipeline bound in a pass; width/height > 0; depth range valid |
| 9 | `set_scissor(x, y, width, height)` | Graphics pipeline bound in a pass; non-negative origin, positive size |
| 10 | `bind_vertex_buffer(buffer, binding)` | Graphics pipeline bound in a pass; `binding < 4`; non-null buffer; resets `index_bound` |
| 11 | `bind_index_buffer(buffer, index_type)` | Graphics pipeline bound in a pass; `CMD_INDEX_UINT16` or `CMD_INDEX_UINT32`; non-null buffer |
| 12 | `draw(vertex_count, instance_count, first_vertex, first_instance)` | Pass + graphics pipeline + viewport + scissor + vertex buffer bound; `vertex_count > 0` |
| 13 | `draw_indexed(index_count, instance_count, first_index, vertex_offset, first_instance)` | As draw, plus index buffer bound; `index_count > 0` |
| 14 | `dispatch(x, y, z)` | No pass active; compute pipeline bound; `x,y,z > 0` |
| 15 | `copy_buffer(src, dst, src_offset, dst_offset, size)` | No pass active; non-null handles; `size > 0` |
| 16 | `copy_buffer_to_image(buffer, image, w,h,d, buffer_offset)` | No pass active; non-null handles; extents > 0 |
| 17 | `copy_image_to_buffer(image, buffer, w,h,d, buffer_offset)` | No pass active; non-null handles; extents > 0 |
| 18 | `barrier(SyncBarrier)` | No pass active; barrier resource non-null |
| 19 | `dispatch_indirect(buffer, offset)` | No pass active; compute pipeline bound; non-null buffer; `offset % 4 == 0` |
| 20 | `draw_indirect(buffer, offset, draw_count, stride)` | Draw state (pass, graphics pipeline, viewport, scissor, vertex buffer); non-null buffer; `draw_count > 0`; `offset % 4 == 0`; `stride` is `0` (default 16) or `>= 16` and a multiple of 4 |
| 21 | `draw_indexed_indirect(buffer, offset, draw_count, stride)` | As op 20 plus index buffer bound; `stride` is `0` (default 20) or `>= 20` and a multiple of 4 |
| 22 | `fill_buffer(buffer, offset, size, value)` | No pass active; non-null buffer; `size > 0`; offset and size multiples of 4 |
| 23 | `clear_color_image(image, r,g,b,a)` | No pass active; non-null image |
| 24 | `clear_depth_image(image, depth, stencil)` | No pass active; non-null image; `stencil <= 255` |
| 25 | `copy_image(src, dst, w,h,d, src_x,src_y,src_z, dst_x,dst_y,dst_z)` | No pass active; non-null handles; extents > 0 |
| 26 | `blit_image(src, dst, src_x0,src_y0,src_x1,src_y1, dst_x0,dst_y0,dst_x1,dst_y1, filter)` | No pass active; non-null handles; filter `CMD_FILTER_NEAREST` or `CMD_FILTER_LINEAR`; positive source and destination extents |
| 27 | `begin_timestamp()` | No pass active; no timestamp pair already open (`GPU_ERR_COMMAND_SEQUENCE`) |
| 28 | `end_timestamp()` | A timestamp pair is open |
| 29 | `begin_debug_label(utf8, bytes)` | Non-null UTF-8 bytes; `1..CMD_MAX_DEBUG_LABEL_BYTES` (64); nesting depth `< CMD_MAX_DEBUG_LABEL_DEPTH` (8); payload capacity |
| 30 | `end_debug_label()` | Nesting depth > 0 |
| 31 | `begin_offscreen_pass_mrt(color0, color1, color2, color3, depth, r,g,b,a, clear_depth, clear_flags)` | No pass active; `color0` non-null; up to four color attachments; `CMD_CLEAR_DEPTH` requires a depth handle |
| 32 | `begin_offscreen_pass_resolve(color, resolve, depth, r,g,b,a, clear_depth, clear_flags)` | No pass active; `color` and `resolve` non-null; optional depth |

`CommandOp` holds the opcode, up to five handles (`a..e`), integer/unsigned
words, four extra integer words (`x0..x3`), and six float words (including clear
color/depth and viewport depth range). Push constants and debug labels copy into
the payload buffer and are addressed by offset. The public `command_state_name`,
`command_op_name`, and `command_op` constants make diagnostics readable in tests
without importing Vulkan.

Supported limits: `CMD_MAX_PUSH_BYTES = 128`, `CMD_MAX_DESCRIPTOR_SETS = 4`
(set-index range reserved for future multi-set layouts; playback binds set
index 0 only), max four vertex bindings, debug labels of up to 64 bytes nested
up to 8 deep.

Playback rules for the `1.129-beta` ops (see "Playback validation summary"):

- Indirect draw/dispatch buffers must carry `GPU_BUFFER_USAGE_INDIRECT`;
  offsets must be 4-byte aligned; draw buffers need `draw_count * stride` bytes
  from the offset. Draw/dispatch counts stored in the indirect buffer are read
  by the GPU and are **not** CPU-validated.
- `fill_buffer` requires `GPU_BUFFER_USAGE_TRANSFER_DST`, 4-byte offset/size,
  and in-bounds range.
- `clear_color_image` requires `GPU_IMAGE_USAGE_TRANSFER_DST`, a non-depth
  format, and the image in `TRANSFER_DST` or `GENERAL` layout; it clears all mip
  levels and layers.
- `clear_depth_image` requires `GPU_IMAGE_USAGE_DEPTH_ATTACHMENT` **and**
  `GPU_IMAGE_USAGE_TRANSFER_DST`, a depth format, `stencil <= 255` (and stencil
  0 for depth-only formats), and the image in `DEPTH_ATTACHMENT` or `GENERAL`
  layout; it clears all mip levels/layers.
- `copy_image` requires `TRANSFER_SRC`/`TRANSFER_DST` usage, equal formats,
  in-bounds sub-rectangles, and source/destination in
  `TRANSFER_SRC`/`GENERAL` and `TRANSFER_DST`/`GENERAL` layouts; it copies the
  base mip/base layer.
- `blit_image` requires `TRANSFER_SRC`/`TRANSFER_DST` usage, non-depth formats
  that are equal or both in the RGBA8 UNORM/SRGB family or both in the BGRA8
  UNORM/SRGB family, in-bounds rectangles, and the same layouts as `copy_image`.
- Timestamp pairs use the current frame slot's per-slot query pool (four pairs
  per frame); an excess pair fails playback with `GPU_ERR_CAPACITY`. The seed
  is 8 queries per slot (`VULKAN_GPU_TIMESTAMPS_PER_FRAME = 8`), i.e. four
  begin/end pairs.
- Debug labels are copied into the payload at record time and into a per-slot
  NUL-terminated buffer at playback; with `VK_EXT_debug_utils` they become
  `vkCmdBeginDebugUtilsLabelEXT`/`vkCmdEndDebugUtilsLabelEXT`, otherwise they
  are recorded as no-ops.

## Graphics pipelines (`gpu_pipeline`)

`GraphicsPipelineDesc` is created with
`pipeline_desc_default(vertex_shader, fragment_shader, pipeline_layout)` and
extended with helpers:

- `pipeline_desc_add_binding(&desc, VertexBindingDesc{binding, stride,
  input_rate})` — up to `GPU_PIPELINE_MAX_VERTEX_BINDINGS` (4); rate is
  `GPU_VERTEX_RATE_VERTEX` or `GPU_VERTEX_RATE_INSTANCE`; stride > 0.
- `pipeline_desc_add_attribute(&desc, VertexAttributeDesc{location, binding,
  format, offset})` — up to `GPU_PIPELINE_MAX_VERTEX_ATTRIBUTES` (8); binding id
  must exist; format must be valid and byte size non-zero.
- `pipeline_desc_add_color_target(&desc, format)` — up to
  `GPU_PIPELINE_MAX_COLOR_TARGETS` (4); color target formats are
  `GPU_FORMAT_RGBA8_UNORM`, `GPU_FORMAT_RGBA8_SRGB`, `GPU_FORMAT_BGRA8_UNORM`,
  `GPU_FORMAT_BGRA8_SRGB`, and `GPU_FORMAT_RGBA16_SFLOAT`.
- `pipeline_desc_set_depth_target(&desc, format)` — `GPU_FORMAT_D32_SFLOAT`,
  `GPU_FORMAT_D24_UNORM_S8_UINT`, or `GPU_FORMAT_UNKNOWN`.
- `pipeline_desc_set_samples(&desc, samples)` — only `1` is supported;
  `samples != 1` validates to `GPU_ERR_UNSUPPORTED` (legacy contract).
- `pipeline_desc_set_samples_count(&desc, samples)` — `1.129-beta`
  multisample-capable setter accepting `1/2/4/8/16/32/64` (invalid count
  returns `GPU_ERR_PIPELINE_STATE`).
- `pipeline_desc_set_color_blend(&desc, target_index, mode)` — per-target blend
  mode (`GPU_BLEND_REPLACE/ALPHA/ADDITIVE/PREMULTIPLIED`); turns on
  per-target blending. `pipeline_desc_effective_blend(desc, target_index)`
  resolves the mode that applies to a target (falls back to `blend_mode` when
  per-target blending is off).
- `pipeline_desc_set_stencil_state(&desc, enabled, front, back)` — stencil
  test/ops (`StencilOpState{compare, fail_op, pass_op, depth_fail_op,
  compare_mask, write_mask, reference}`; `stencil_op_default()` provides a
  keep/always state).
- `pipeline_desc_set_primitive_restart(&desc, enabled)` — primitive restart flag.

Defaults: topology `TRIANGLE_LIST`, cull mode `NONE`, front face `CCW`, polygon
mode `FILL`, depth compare `LESS`, depth test/write off, blend mode `REPLACE`,
blend per-target flag off, stencil test off, primitive restart off.
`validate_graphics_pipeline_desc` returns `GPU_ERR_INVALID_ARGUMENT`,
`GPU_ERR_CAPACITY`, `GPU_ERR_UNSUPPORTED`, `GPU_ERR_PIPELINE_STATE`,
`GPU_ERR_PIPELINE_TARGET`, or `GPU_ERR_PIPELINE_SHADER` for the corresponding
invalid field. `validate_pipeline_target` checks that a pipeline's render
target layout matches a pass layout (`render_target_layouts_equal` compares
color count, per-target formats, depth format, and samples).
`render_target_layout_default`, `render_target_layout_color`,
`render_target_layout_color_depth` build common layouts.
`validate_render_target_layout` accepts valid sample counts and rejects a layout
with neither a color nor a depth target (`GPU_ERR_PIPELINE_TARGET`).

### Compute pipeline descriptions (`gpu_pipeline`)

`ComputePipelineDesc{shader, pipeline_layout, push_constant_bytes,
spec_override_count, spec_overrides[16]}` is built with
`compute_pipeline_desc_default(shader, layout)` and:
`compute_pipeline_add_spec_override(&desc, spec_id, value)` (up to
`GPU_PIPELINE_MAX_SPEC_OVERRIDES = 16`; duplicate id returns
`GPU_ERR_SPECIALIZATION`; full returns `GPU_ERR_CAPACITY`).
`validate_compute_pipeline_desc` returns `GPU_ERR_PIPELINE_SHADER` for a null
shader/layout, `GPU_ERR_PIPELINE_STATE` for push bytes outside `0..65536`, and
`GPU_ERR_SPECIALIZATION` for more than 16 overrides or duplicate ids.
`compute_pipeline_desc_fingerprint`/`compute_pipeline_desc_equal` identify a
description for caching. `validate_compute_pipeline_shader(borrow ptr
ShaderModule meta, entry_name, desc, limits)` checks the compute entry point,
reflected push-constant block size against `desc.push_constant_bytes` and the
device limit, reflected workgroup size against the device limits (when the
module exposes `LocalSize`), reflected specialization constants (unknown id
detail 2, duplicate id detail 3 → `GPU_ERR_SPECIALIZATION`), and specialization
override validity. It does not check descriptor-layout bindings; that check is
performed when the native compute pipeline is created. See
[gpu-compute.md](gpu-compute.md).

A `ComputePipelineCache` mirrors `GraphicsPipelineCache` (capacity `1..1024`,
round-robin replacement): `lookup`, `contains`, `insert`, `invalidate_pipeline`,
`invalidate_layout`, `invalidate_shader`, `clear`, and counters. Both caches'
`invalidate_shader(GpuHandle)` removes every entry referencing a released
shader handle (null handle returns `GPU_ERR_INVALID_ARGUMENT` and changes
nothing; otherwise returns the removed entry count).

`create_graphics_pipeline(desc)` on `VulkanGpu`:

1. Validates the description and looks the normalized description up in the
   backend's `GraphicsPipelineCache` keyed by description; a hit returns the
   existing handle and increments `pipeline_cache_hit_count()`.
2. Gets or creates the native render pass for `desc.targets` (no clear flags,
   offscreen) through the render-pass cache, then creates a pipeline layout
   with one descriptor set layout derived from `desc.pipeline_layout`
   (a `GPU_KIND_DESCRIPTOR_LAYOUT` handle) and one vertex|fragment push
   constant range sized from the device limit (minimum 128 bytes).
3. Creates a native graphics pipeline with dynamic viewport and scissor, the
   requested sample count (MSAA sample counts above 1 require a single color
   target; other combinations return `GPU_ERR_PIPELINE_TARGET`, and unsupported
   color/depth sample counts return `GPU_ERR_UNSUPPORTED`), the triangle input
   topology, rasterization (cull/front face/polygon/primitive restart),
   depth-stencil state (depth and optional stencil test/write), and per-target
   blend attachment state, records a `GPU_KIND_PIPELINE` registry slot, and
   inserts the cache entry (`pipeline_cache_insert_count()`).

The backend keeps counters `pipeline_cache_entries()`,
`pipeline_cache_hit_count()`, `pipeline_cache_miss_count()`,
`pipeline_cache_insert_count()`, `pipeline_cache_eviction_count()`, and
`pipeline_cache_invalidation_count()`, plus the matching
`compute_pipeline_cache_*` accessors. The capacity is
`VULKAN_GPU_PIPELINE_CACHE_CAPACITY = 128`.

Cache lifetime integration:

- `release_resource(pipeline_handle)` destroys the native pipeline and calls
  `invalidate_pipeline` on the cache.
- `release_resource(shader_handle)` calls `invalidate_shader` on both the
  graphics and compute pipeline caches before destroying the shader module.
- `release_resource(layout_handle)` for a descriptor layout invalidates every
  cache entry created from that layout.
- `GraphicsPipelineCache` and `ComputePipelineCache` are also usable standalone
  on the CPU for policy tests: `lookup`, `contains`, `insert`,
  `invalidate_pipeline`, `invalidate_layout`, `invalidate_shader`, `clear`, and
  the counters above. When a cache is full, the next entry in round-robin
  eviction order is replaced (`eviction_count`). It is not an LRU cache.

## Vulkan command playback (`execute_command_list`)

`VulkanGpu.execute_command_list(borrow ptr CommandList list)` submits one
recorded list into the current frame slot's per-frame command buffer.

### Preconditions and failure semantics

- A frame must be active (`begin_frame()` succeeded) and the current slot must
  be in `GPU_FRAME_SLOT_RECORDING`.
- The list must be in `CMD_STATE_READY`; otherwise the call returns
  `GPU_ERR_COMMAND_STATE` (33) and does not mutate the list.
- A slot that already recorded a failed list (`frame_error[slot] != GPU_OK`)
  rejects further lists with that stored error.

Playback validates every operation before recording the corresponding Vulkan
call, working against an **overlay** of the slot's image layouts and a local
touched-handle set so a failed list cannot corrupt the slot's committed state.
On a validation failure the backend restores the overlay, sets
`frame_error[slot]`, invalidates the list at the failing op index
(`invalidate_at(status, index, op)`), and returns the status. The frame stays
`RECORDING`: the caller must call `abort_frame()` (or otherwise end the frame
with an explicit failure path) before starting another frame. `abort_frame()`
clears the slot error.

On success the overlay is committed, the list is marked `SUBMITTED`, and the
frame remains open for more lists. The backend does **not** automatically move
a list to `COMPLETE`: after waiting for the slot (`wait_slot`) the caller must
call `list.mark_complete()` before `list.reset()`/`begin()` can reuse it.

### Playback validation summary

- Render passes: offscreen pass requires `color0` to be a color-attachment
  image (non-zero extents, `GPU_IMAGE_USAGE_COLOR_ATTACHMENT`); optional
  `color1` must be a same-sized color-attachment image; optional depth must be
  `GPU_FORMAT_D32_SFLOAT` or `GPU_FORMAT_D24_UNORM_S8_UINT`,
  `GPU_IMAGE_USAGE_DEPTH_ATTACHMENT`, and the same extents. `CMD_CLEAR_DEPTH`
  without a depth attachment is `GPU_ERR_INVALID_ARGUMENT`. A swapchain pass
  requires an acquired image in the frame slot and rejects `CMD_CLEAR_DEPTH`
  (`GPU_ERR_UNSUPPORTED`). All color attachments share the recorded clear color;
  a depth attachment uses the recorded clear depth value (stencil clear value
  is 0).
- `begin_offscreen_pass_mrt` validates `color0..color3` (at least one, each a
  same-sized color-attachment image) and optional depth; more than four color
  attachments cannot be recorded. `begin_offscreen_pass_resolve` validates the
  multisample color target (`samples >= 2`, mip/array/depth single, color
  attachment usage), the resolve target (single-sample, same format and
  extents, `GPU_IMAGE_USAGE_COLOR_ATTACHMENT`, distinct handle from the color
  target), and optional depth (same sample count as the color target, depth
  attachment usage). Resolve targets must be sample count 1. The resolve target
  transitions from its tracked layout (or `UNDEFINED`) to `COLOR_ATTACHMENT`
  before the pass; the render pass includes a resolve attachment.
- Attachment layouts: clear passes start from `UNDEFINED`; load passes insert
  a pre-barrier from the tracked layout (or `UNDEFINED`) to
  `COLOR_ATTACHMENT`/`DEPTH_ATTACHMENT` before the pass. Offscreen pass final
  layouts are `COLOR_ATTACHMENT`/`DEPTH_ATTACHMENT`; swapchain pass final
  layout is `PRESENT_SRC_KHR` and is recorded as the swapchain image's layout.
- Pipeline binding: a bound graphics pipeline must have been created from a
  descriptor layout matching the bound layout handle, and its target layout
  must equal the pass layout (`GPU_ERR_PIPELINE_TARGET` at
  `CMD_OP_BIND_GRAPHICS_PIPELINE` when a BGRA pipeline is used with an RGBA
  pass, for example).
- Descriptors/push constants: only descriptor set index 0 is bound; the set
  must have been created from the pipeline's layout handle. Push constants are
  limited to 128 bytes and must be a multiple of 4.
- Geometry: viewport width/height must be positive, depth range valid; scissor
  origin non-negative, size positive; vertex binding index < 4 on a
  `GPU_BUFFER_USAGE_VERTEX` buffer; index buffer `GPU_BUFFER_USAGE_INDEX`;
  draw requires bound pipeline/viewport/scissor/vertex; indexed draw also
  requires an index buffer. Indirect draws additionally require a
  `GPU_BUFFER_USAGE_INDIRECT` buffer, `draw_count > 0`, 4-byte aligned offset,
  stride defaults of 16 (draw) / 20 (indexed), valid stride, and the indirect
  payload range in bounds.
- Compute: dispatch requires compute pipeline bound, no pass active, non-zero
  group counts; group counts above the device dispatch limits return
  `GPU_ERR_DEVICE_LIMIT`. Dispatch indirect requires a
  `GPU_BUFFER_USAGE_INDIRECT` buffer, 4-byte aligned offset, and at least 12
  bytes from the offset; the group counts it holds are not CPU-validated.
- Copies/transfers: only outside passes; buffers/images must have the required
  `TRANSFER_SRC`/`TRANSFER_DST` usage; ranges are bounds-checked; image copies
  require the image's tracked layout to be `TRANSFER_SRC`/`TRANSFER_DST` or
  `GENERAL` as appropriate. `fill_buffer` requires `TRANSFER_DST`; image
  clears require `TRANSFER_DST`; `clear_depth_image` also requires
  `DEPTH_ATTACHMENT`. `copy_image` needs equal formats; `blit_image` rejects
  depth formats and requires compatible (equal or same-family RGBA8/BGRA8)
  formats and a valid filter.
- Barriers: only outside passes; playback rejects barriers inside a pass
  (`GPU_ERR_COMMAND_SEQUENCE`), queue transfers or differing source/destination
  queues (`GPU_ERR_UNSUPPORTED`), and requires an image barrier's old layout to
  match the tracked layout or be `UNDEFINED`. Layout changes commit only when
  the whole list succeeds; a failed list discards the overlay.
- Timestamps and debug labels: timestamp pairs use the slot's query pool (at
  most four pairs per frame; `GPU_ERR_CAPACITY` beyond that;
  `GPU_ERR_UNSUPPORTED` when timestamp pools/calls are unavailable). Debug
  labels are validated against payload bounds and require the per-slot label
  buffer (`GPU_ERR_OUT_OF_MEMORY` if it could not be allocated); without
  `VK_EXT_debug_utils` they are no-ops.
- Touched handles: every handle used by the list (including descriptor-set
  references, transfer targets, and the swapchain for swapchain passes) is
  added to the slot's touched-handle array, deduplicated and capped at
  `VULKAN_GPU_MAX_TOUCHED = 128` per slot. Releasing a touched resource while a
  frame slot still references it is rejected with `GPU_ERR_IN_FLIGHT`;
  touched handles are cleared when the slot is reclaimed.

Render passes are cached per `(RenderTargetLayout, clear_flags, swapchain)`
with `VULKAN_GPU_RENDER_PASS_CACHE_CAPACITY = 64` entries. Offscreen framing
supports up to four color attachments through `begin_offscreen_pass_mrt`, a
single-color MSAA resolve pass through `begin_offscreen_pass_resolve`, and an
optional D32 or D24S8 depth attachment; `begin_offscreen_pass` keeps its
`color0`/optional `color1` API. Temporary framebuffers for offscreen passes are
created during playback (bounded to `VULKAN_GPU_MAX_TEMP_FBS = 16` per slot)
and destroyed when the slot is reclaimed or the backend shuts down.

## Surfaces and swapchains

Presentation support is negotiated at `VulkanGpu.create`:

- Instance creation attempts `VK_KHR_surface` plus `VK_KHR_win32_surface`.
  If either extension is unavailable (or its function pointers are missing),
  the backend creates a zero-extension headless instance instead and marks
  `has_surface_ext`/`has_win32_surface_ext` false.
- Device creation enables `VK_KHR_swapchain` only when the surface extensions
  are present; if it is unavailable the device is created without it and
  `has_swapchain_ext` is false.
- Debug labels use `VK_EXT_debug_utils` when available (optional extension
  fallback); `has_debug_utils_ext` reports whether the extension was enabled.
- `supports_presentation()` is true only when all surface/swapchain pieces are
  available and the device/instance are valid. Headless compute/resource
  functionality remains available in all cases.

Public surface/swapchain methods:

| Call | Behavior |
|---|---|
| `create_win32_surface(hinstance, hwnd)` | Creates `VkSurfaceKHR` via the negotiated Win32 surface entry point, allocates a `GPU_KIND_SURFACE` slot. Returns `GPU_ERR_UNSUPPORTED` without the extensions, `GPU_ERR_INVALID_ARGUMENT` for null handles, `GPU_ERR_SURFACE` on native failure. |
| `surface_caps(surface)` | Queries present support, current extent, min/max/max-image extents, min/max/clamped image counts, supported formats (up to `GPU_SURFACE_MAX_FORMATS = 8`), and present modes (up to `GPU_SURFACE_MAX_PRESENT_MODES = 8`) into a `SurfaceCaps`. If the graphics queue family cannot present, the call still succeeds and sets `caps.present_supported = false`. Returns `GPU_ERR_SURFACE` only when the native `get_surface_support`/`get_surface_capabilities` calls fail, and `GPU_ERR_UNSUPPORTED` when the surface extension is unavailable. |
| `create_swapchain(surface, width, height, format, present_mode, image_count)` | Resolves the request against `SurfaceCaps` through `resolve_swapchain_config` (preferring BGRA/RGBA formats and FIFO for `GPU_PRESENT_MODE_AUTO`), creates the native swapchain, image views, clear/load framebuffers, and present semaphores, and records a `GPU_KIND_SWAPCHAIN` slot. Only one active swapchain is allowed at a time; creating a second while one is active returns `GPU_ERR_DEPENDENCY` (release the existing swapchain first). On native build failure the half-created slot is dropped and the error returned. |
| `swapchain_config(swapchain)` | Returns the resolved `SwapchainConfig` (width, height, format, present mode, image count, usage). |
| `swapchain_recreate(swapchain, width, height, format, present_mode, image_count)` | Rebuilds an existing swapchain from fresh surface capabilities, retiring old native objects only after the replacement is created. Resolves a pending frame resize when one is queued. Returns `GPU_OK` or an error status: configuration errors propagated from `resolve_swapchain_config`, `GPU_ERR_FRAME_IN_FLIGHT` while an image is acquired/pending, errors from `wait_all_frames`/`wait_idle`, `GPU_ERR_SURFACE` when fresh surface queries fail, `GPU_ERR_BACKEND` on native swapchain or render-pass failure (or device-lost mapping), `GPU_ERR_CAPACITY` when the driver returns more than 16 images, `GPU_ERR_SWAPCHAIN` when the image query fails, `GPU_ERR_OUT_OF_MEMORY`, and `GPU_ERR_INVALID_HANDLE` for a stale or non-swapchain handle. |
| `swapchain_resize(swapchain, width, height)` | Rebuilds preserving the recorded format/present mode/image count requests. |
| `release_resource(swapchain)` | Refused with `GPU_ERR_IN_FLIGHT` while a frame slot's touched set includes the swapchain. On success clears the active frame swapchain and marks the presentation state destroyed. |

`PresentationState` records acquire/present/recreate/out-of-date/suboptimal/
minimized counts and exposes them on `VulkanGpu`:
`presentation_state()`, `presentation_width()`, `presentation_height()`,
`presentation_format()`, `presentation_present_mode()`,
`presentation_image_count()`, `presentation_has_acquired()`,
`presentation_acquire_count()`, `presentation_present_count()`,
`presentation_recreate_count()`, `presentation_out_of_date_count()`,
`presentation_suboptimal_count()`, `presentation_minimized_count()`, and
`presentation_needs_recreate()`. Acquire results `OUT_OF_DATE`, `SUBOPTIMAL`,
`MINIMIZED`, and `LOST` transition the state (`GPU_SWAPCHAIN_ACTIVE`,
`SUBOPTIMAL`, `OUT_OF_DATE`, `MINIMIZED`, `LOST`, `DESTROYED`) and are surfaced
as `GPU_ERR_SWAPCHAIN_OUT_OF_DATE` (40), `GPU_ERR_SWAPCHAIN_SUBOPTIMAL` (41),
`GPU_ERR_SWAPCHAIN_MINIMIZED` (44), or `GPU_ERR_SWAPCHAIN` (39). No
device-loss recovery beyond marking `device_lost` and `GPU_SWAPCHAIN_LOST` is
claimed. Swapchain passes remain single-sample color-only and do not support
`CMD_CLEAR_DEPTH` or MSAA resolve.

### Win32 bridge (`gpu_win32`)

```nrqba
import gpu_win32;
import win32;

let result.Result<GpuHandle, int> surface = gpu_win32.create_surface(&gpu, &window);
```

`gpu_win32.create_surface(gpu, window)` checks `supports_presentation()`,
validates `window.is_valid()` and a non-null `HWND`, obtains
`HINSTANCE` via `user32.GetModuleHandleA(nullptr)`, and delegates to
`gpu.create_win32_surface(hinst, hwnd)`. It adapts the existing
`win32.NativeWindow`; there is no competing window system. Projects using this
module must depend on both `gpu` and `win32`.

## Frame orchestration

`VulkanGpu` owns a `FrameScheduler` (`GPU_FRAME_MAX_IN_FLIGHT = 4` slots,
default `GPU_FRAME_DEFAULT_IN_FLIGHT = 2`) and `FrameResources` (up to
`VULKAN_GPU_FRAME_RESOURCE_CAPACITY = 32` resources and 32 framelocals per
slot). Per-slot state includes the slot state (`IDLE`, `RECORDING`, `SUBMITTED`,
`PRESENTED`), in-flight and waited flags, frame serial, last error, command
buffer, fence, acquire semaphore, submit serial, acquired swapchain image
index, layout overlay, touched handles, temporary framebuffers, and a per-slot
GPU timestamp query pool and debug label buffer.

| Call | Behavior |
|---|---|
| `begin_frame() -> Result<int,int>` | Waits for the next slot's previous submission (fence), reclaims slot resources and touched handles, resets fence/command buffer, acquires a swapchain image when a swapchain is active, and returns the slot index. Headless frames skip acquisition. Blocks/returns an error while minimized or out of date. |
| `end_frame()` | Finishes the current slot's command buffer and submits it to the graphics queue with the acquire/wait and release signals; marks the slot `SUBMITTED` and in flight. |
| `abort_frame()` | Releases the current recording slot without submitting recorded work (releasing any acquired image back to the presentation engine and clearing the slot error) so the application can present an empty frame or retry. |
| `present_frame()` / `present_frame_slot(slot)` | Presents the slot's acquired image on the presentation queue; marks the slot `PRESENTED` and updates `PresentationState` counters. Handles `OUT_OF_DATE`, `SUBOPTIMAL`, and `LOST` results. |
| `wait_slot(slot)` / `wait_slot_timeout(slot, timeout_ns)` | Waits on the slot's fence (infinite or bounded timeout returning `GPU_ERR_IN_FLIGHT` on timeout), refreshes completion, releases per-slot resources/temp framebuffers, and marks the slot waited when it was in flight. |
| `wait_all_frames()` | Waits every submitted slot in turn and returns the first error. |
| `request_resize(width, height)` | Records the new logical size in presentation and scheduler state. Returns `GPU_ERR_SWAPCHAIN_OUT_OF_DATE` when a swapchain is active and needs recreation, or `GPU_OK` for headless resize acceptance. |
| `set_frames_in_flight(count)` | Changes frames in flight (`1..4`). Requires no frame recording, no in-flight submitted work, and no resources bound to any slot; otherwise `GPU_ERR_FRAME_IN_FLIGHT` (43). Resets slot bookkeeping and `next_slot`. |
| `bind_frame_resource(handle)` / `bind_frame_local(handle)` | Associates a resource or framelocal handle with the current recording slot so it is released when the slot is reclaimed. Requires an active frame (`GPU_ERR_FRAME_STATE` otherwise) and capacity (`GPU_ERR_CAPACITY`). |

`FrameScheduler` slot semantics: a waited slot keeps its in-flight flag until
the next `begin_frame()` reclaims it and increments the reusable counter;
`in_flight_count()` counts submitted slots that have not yet been waited, so
`wait_all_frames()` followed by `set_frames_in_flight()` succeeds.

Accessors on `VulkanGpu`: `current_frame_slot()`, `in_frame()`,
`frames_in_flight()`, `frame_in_flight_count()`, `frame_begun_count()`,
`frame_submitted_count()`, `frame_presented_count()`, `frame_aborted_count()`,
`frame_waited_count()`, `frame_reusable_count()`, `frame_resize_count()`,
`frame_last_error()`, `frame_diagnostic()`, `frame_slot_state(slot)`,
`frame_slot_in_flight(slot)`, `frame_slot_was_waited(slot)`,
`frame_slot_serial(slot)`, `frame_slot_error(slot)`,
`frame_swapchain_handle()`, `frame_resource_capacity()`,
`frame_resource_count(slot)`, `frame_resource_at(slot, index)`,
`frame_local_count(slot)`, and `frame_local_at(slot, index)`.

### GPU timestamps and labels (`1.129-beta`)

Each frame slot owns a timestamp query pool and records timestamp pairs
inserted with `begin_timestamp()`/`end_timestamp()` while its list plays back.
After the slot has been submitted (`end_frame`) and is not currently recording,
`read_timestamps(slot, out, max_pairs)` reads the recorded queries with the
Vulkan wait flag and copies `pairs * 2` raw 64-bit device ticks (`begin`, `end`
per pair) into `out`, returning the number of pairs copied (`0` when the slot
recorded none). It returns `GPU_ERR_INVALID_ARGUMENT` for an out-of-range slot
or null/undersized arguments, `GPU_ERR_CAPACITY` when `max_pairs` is smaller
than the number of recorded pairs, `GPU_ERR_FRAME_STATE` when the slot is
currently recording, `GPU_ERR_UNSUPPORTED` when timestamp pools/entry points
are unavailable, and maps native result failures through `note_device_result`.
`timestamp_enabled()` reports whether timestamp pools exist and
`timestamp_pairs(slot)` returns the number of pairs recorded for a slot.
Results remain readable until the slot's next `begin_frame()`. The ticks are raw
counter values; conversion to nanoseconds is not provided.

Debug label ops (`begin_debug_label`/`end_debug_label`) are replayed as
`VK_EXT_debug_utils` command labels when the extension and entry points are
available, and as no-ops otherwise; `has_debug_utils_ext` reports which path is
active. Full timestamp/label details and the fixture are in
[gpu-memory-and-transfers.md](gpu-memory-and-transfers.md) and
[gpu-diagnostics.md](gpu-diagnostics.md).

### Typical multi-frame loop

```nrqba
// One-time setup: instance/device, shaders, descriptor layout/pool/set,
// buffers/images, graphics pipeline, surface, swapchain (optional).

// Loop:
let result.Result<int, int> begun = gpu.begin_frame();
// 1. handle begin errors: GPU_ERR_SWAPCHAIN_MINIMIZED -> wait for restore;
//    GPU_ERR_SWAPCHAIN_OUT_OF_DATE -> swapchain_resize/recreate;
//    GPU_ERR_FRAME_STATE or GPU_ERR_FRAME_IN_FLIGHT -> fix caller state.
// 2. record a CommandList (begin .. end) for offscreen or swapchain output.
// 3. execute_command_list(&list); end_frame(); present_frame();
// 4. Optionally wait_slot(slot) now or let begin_frame wait it on reuse;
//    mark_complete() the list after its slot has been waited, then reset it.
// 5. On a resize event: request_resize(w, h); when no frames are mid-record,
//    swapchain_resize/recreate is applied before presenting again.
```

Failure recovery: if `execute_command_list` fails, the slot's error is stored,
the list is invalidated with the failing op recorded, and the frame stays
open. `end_frame()` returns the stored slot error and does not submit; call
`abort_frame()` to release the slot and (when presentation is active) present
the empty image, then retry with a new list in a later frame. This path is
exercised by `tests/integration/projects/gpu_vulkan_command_validation`.

Headless frames (`begin_frame` with no active swapchain) use the same
scheduler, command buffers, fences, and waits, so offscreen rendering and
compute execution run through the identical frame lifecycle.

## Examples and fixtures

- **Clear and present:** `tests/integration/projects/gpu_win32_clear_present`
  creates a native window, surface, swapchain, records a swapchain pass with
  clear color, presents, resizes, and checks cleanup.
- **Indexed geometry:** `tests/integration/projects/gpu_vulkan_indexed` draws
  an indexed triangle offscreen and verifies pixels.
- **Texture:** `tests/integration/projects/gpu_vulkan_texture` samples an
  uploaded image through a combined image sampler.
- **Offscreen triangle:** `tests/integration/projects/gpu_vulkan_offscreen`.
- **Multiple dependent passes:** `tests/integration/projects/gpu_vulkan_multipass`
  renders a textured quad into an offscreen target, then draws that target in a
  second pass.
- **Depth testing:** `tests/integration/projects/gpu_vulkan_depth`.
- **MRT:** `tests/integration/projects/gpu_vulkan_mrt` renders to two color
  attachments with distinct fragment outputs and verifies both readbacks;
  `gpu_vulkan_command_ops` exercises the 4-target `begin_offscreen_pass_mrt`
  path and the transfer/timestamp ops.
- **Resize/recreation and multi-frame:** `tests/integration/projects/gpu_win32_multiframe`
  runs three frames in flight, resizes, reuses slots, and verifies counters;
  `gpu_win32_swapchain` is the minimal surface/swapchain smoke fixture.
- **Failure cleanup:** `tests/integration/projects/gpu_vulkan_command_validation`
  verifies record-time diagnostics, playback target mismatch, `abort_frame`,
  retry rendering, and leak-free shutdown.
- **Pipeline cache:** `tests/integration/projects/gpu_vulkan_pipeline_cache`
  verifies cache hits/misses/inserts/invalidations against real pipeline
  creation and rendering, including shader invalidation.
- **Compute:** `tests/integration/projects/gpu_vulkan_compute`,
  `gpu_vulkan_advanced_pipeline`, and `gpu_vulkan_command_ops` cover compute
  pipelines with descriptions/specialization overrides, indirect dispatch and
  draw commands.
- **1.129 rendering fixtures:** `gpu_vulkan_instancing`,
  `gpu_vulkan_texture_array_cube`, `gpu_vulkan_cubemap_mips`,
  `gpu_vulkan_depth_stencil`, `gpu_vulkan_msaa_resolve`,
  `gpu_vulkan_timestamps_labels`, `gpu_vulkan_capabilities`, and
  `gpu_vulkan_memory_stats`.
- **CPU policy:** `tests/integration/positive/gpu_command_recording`,
  `gpu_command_diagnostics`, `gpu_pipeline_basics`, `gpu_pipeline_cache`,
  `gpu_presentation_policy`, `gpu_frame_scheduler`, `gpu_device_limits`,
  `gpu_util_plans`, `gpu_memory_plans`, `gpu_material_basics`,
  `gpu_material_library`, and `gpu_shader_dependency`.
- **Runnable examples:** nine `examples/gpu_*` projects (see
  [gpu-examples.md](gpu-examples.md)).

See [gpu-validation-matrix.md](gpu-validation-matrix.md) for exact expected
results and [gpu-diagnostics.md](gpu-diagnostics.md) for error codes and
diagnostic structs.

## Boundaries

Still not supported in `1.129-beta`: multisampling on swapchain or MRT passes
(MSAA is single-color + resolve only), multi-target MSAA resolve, dynamic
rendering, secondary command buffers, descriptor set index > 0 binding, more
than four MRT attachments, per-attachment clear colors, swapchain depth
attachments, transient memory aliasing in the backend allocator, validation-layer
runs, native Linux validation, and device-loss recovery beyond error
propagation. Multisampling (`samples > 1` via `pipeline_desc_set_samples_count`
and `create_image_ex` with `begin_offscreen_pass_resolve`), stencil testing
with `D24_UNORM_S8_UINT`, four-target MRT via `begin_offscreen_pass_mrt`,
indirect draws/dispatch, GPU timestamps, debug labels, subresource/cube/array
views, mipmap generation, per-mip readback, and compute pipeline descriptions
with specialization overrides are now implemented (with the limits described
above and in [gpu-limitations.md](gpu-limitations.md) and `TODO.md`).
