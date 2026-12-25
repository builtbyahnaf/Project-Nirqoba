# Advanced Rendering (`1.129-beta`)

This guide covers the rendering features added in `1.129-beta` on top of the
`1.125-beta` graphics path: instanced and indirect draws, multiple render
targets, multisample rendering with resolve, depth/stencil attachments,
per-target blending, primitive restart, texture arrays, cubemaps, subresource
views, mipmap generation, timestamps, debug labels, and capability discovery.

Everything reuses the existing `GraphicsPipelineDesc`, `CommandList`,
`VulkanGpu.create_graphics_pipeline`, render-pass cache and frame lifecycle.
The only new pipeline-state builders are the helpers listed below; the legacy
`bind_graphics_pipeline`, `draw` and `begin_offscreen_pass` calls keep their
`1.125-beta` behavior.

## Pipeline state additions

`GraphicsPipelineDesc` gained these fields (all default to the 1.125 behavior):

| Field | Purpose |
|---|---|
| `use_per_target_blend`, `blend_modes[4]` | Per-color-target blend mode |
| `stencil_test`, `stencil_front`, `stencil_back` | Depth/stencil state (`StencilOpState`) |
| `primitive_restart` | Enable primitive restart for strip topologies |

Builders in `gpu_pipeline`:

- `pipeline_desc_set_color_blend(&desc, target_index, mode)` — selects a blend
  mode (`GPU_BLEND_REPLACE`/`ALPHA`/`ADDITIVE`/`PREMULTIPLIED`) for one color
  target and enables per-target blending. An out-of-range index or invalid
  mode leaves the description unchanged and returns the validation code.
- `pipeline_desc_set_stencil_state(&desc, enabled, front, back)` — installs
  stencil compare/operations for both faces (`stencil_op_default()` provides
  `ALWAYS`/`KEEP` with masks `255`).
- `pipeline_desc_set_primitive_restart(&desc, enabled)` — records the restart
  flag; it is only meaningful for strip topologies and is rejected for list
  topologies during validation.
- `pipeline_desc_set_samples_count(&desc, samples)` — accepts `1`, `2`, `4`,
  `8`, `16`, `32`, `64`; any other value returns `GPU_ERR_PIPELINE_STATE`
  (`35`). The older `pipeline_desc_set_samples(&desc, samples)` helper keeps its
  `1.125-beta` contract and returns `GPU_ERR_UNSUPPORTED` (`10`) for any
  sample count other than `1`.

`validate_render_target_layout` accepts the new sample counts, rejects an
empty layout (`color_count == 0` with `GPU_FORMAT_UNKNOWN` depth) with
`GPU_ERR_PIPELINE_TARGET` (`36`), and returns the same code for mismatched
layouts. Fingerprints and equality comparisons include the new fields, so
pipelines that differ only in stencil or per-target blend state are distinct
cache entries.

At creation the backend maps the description to the native pipeline:
per-target `VkPipelineColorBlendAttachmentState` entries, `VkStencilOpState`
for both faces, `primitiveRestartEnable`, and `rasterizationSamples` derived
from the render-target layout. A pipeline whose `samples > 1` must have exactly
one color target and must match the pass's sample count; the color format must
support that sample count and the depth format must support it as well
(`GPU_ERR_UNSUPPORTED` / `GPU_ERR_PIPELINE_TARGET` otherwise).

## Instancing and indirect draws

- `list.draw(vertex_count, instance_count, first_vertex, first_instance)` —
  `instance_count` draws the same vertices once per instance and
  `first_instance` offsets the built-in `InstanceIndex`; `InstanceIndex` and
  vertex `InstanceRate` input bindings work as in Vulkan.
- `list.draw_indexed(index_count, instance_count, first_index, vertex_offset, first_instance)`.
- `list.draw_indirect(buffer, offset, draw_count, stride)` and
  `list.draw_indexed_indirect(buffer, offset, draw_count, stride)` — the buffer
  must be a `GPU_KIND_BUFFER` created with `GPU_BUFFER_USAGE_INDIRECT`;
  `draw_count * stride` bytes starting at `offset` (stride at least 16 for
  indirect draws and 20 for indexed indirect draws, or zero for tightly packed)
  must fit in the buffer. Validation happens at record time and again during
  playback (`GPU_ERR_INVALID_ARGUMENT`/command codes).
- `supports_indirect_draw` in `GpuCapabilities` reports whether both
  `vkCmdDrawIndirect` and `vkCmdDrawIndexedIndirect` were resolved.

Instanced and indirect draws are verified on hardware by
`tests/integration/projects/gpu_vulkan_instancing` (direct instancing,
non-zero `first_instance`, one indirect command and a two-command indirect
buffer with offset and stride) and `examples/gpu_instancing`.

## Multiple render targets

- `list.begin_offscreen_pass_mrt(color0, color1, color2, color3, depth, r, g, b, a, clear_depth, clear_flags)`
  begins an offscreen pass with 2 to 4 color attachments (contiguous from
  `color0`; `color3` requires `color2`) and an optional depth/stencil
  attachment. Up to four color targets match `GraphicsPipelineDesc.targets`
  (four formats) and the device's `max_color_attachments`.
- A single shared clear color applies to all attachments when
  `CMD_CLEAR_COLOR` is set; `CMD_CLEAR_DEPTH` clears the depth attachment.
- Pipelines with one to four color targets are created by
  `pipeline_desc_add_color_target`; a pipeline with `samples > 1` and more than
  one color target is rejected at creation.

The `1.125-beta` two-target `begin_offscreen_pass` remains available
unchanged. Hardware coverage: `tests/integration/projects/gpu_vulkan_mrt` and
`examples/gpu_mrt` (four targets with distinct clear/draw colors).

## Multisample rendering and resolve

- `list.begin_offscreen_pass_resolve(color, resolve, depth, r, g, b, a, clear_depth, clear_flags)`
  begins a single-color offscreen pass with `samples >= 2` on `color` and an
  explicit single-sample `resolve` target. At pass end the multisampled color
  is resolved into `resolve` by the render pass's resolve attachment.
  Requirements checked at record time and playback: `resolve` must be a
  different image with `GPU_IMAGE_USAGE_COLOR_ATTACHMENT`, sample count 1,
  the same format, width and height as `color`, and a single mip/layer/depth
  of 1. `color` must have `samples >= 2` and a single mip/layer/depth. An
  optional `depth` attachment must match the color target's sample count and
  have a depth format.
- Color images with `samples > 1` are created with
  `VulkanGpu.create_image_ex(desc, image_flags)`; the legacy `create_image`
  keeps its `1.125-beta` single-sample contract (`GPU_ERR_UNSUPPORTED` for
  `samples != 1`).
- `capabilities()` reports `supports_multisample` (`max_samples >= 2`) and
  `max_samples`, queried from `vkGetPhysicalDeviceImageFormatProperties` for
  `RGBA8_UNORM` with color-attachment usage (clamped to at least 1). On the
  validation GPU `max_samples` is 8.
- `format_max_samples(format, usage)` and `query_image_format_props` expose
  the same query for callers.

Render passes with `samples != 1` are only created for single-color resolve
passes; swapchain passes, the multi-target offscreen pass and passes without a
resolve target reject `samples > 1` (`GPU_ERR_PIPELINE_TARGET` /
record-time validation). The resolve attachment is initialized and stored in
`COLOR_ATTACHMENT_OPTIMAL`, and playback inserts the barrier for its previous
layout. The resolve target is read back with the ordinary `readback_image`.

Hardware coverage: `tests/integration/projects/gpu_vulkan_msaa_resolve` and
`examples/gpu_msaa_resolve` (4x color + 4x `D32_SFLOAT` depth + 1x resolve,
depth-tested triangles, clear-only resolve pass).

## Depth/stencil

- `GPU_FORMAT_D24_UNORM_S8_UINT` is supported alongside `D32_SFLOAT` for depth
  attachments. Render passes and framebuffers attach the combined
  depth+stencil aspect; load/store ops are set for both aspects.
- `list.clear_depth_image(image, depth, stencil)` clears a depth/stencil image
  through a transfer-queue clear; the image must have
  `GPU_IMAGE_USAGE_DEPTH_ATTACHMENT | GPU_IMAGE_USAGE_TRANSFER_DST`.
- Stencil state is configured with `pipeline_desc_set_stencil_state`. The
  comparison and operations use the same `GPU_COMPARE_*` and
  `GPU_STENCIL_OP_*` vocabulary; `StencilOpState` carries masks and reference.
- Copy helpers (`copy_image_to_buffer`, `copy_buffer_to_image`, barriers) use
  the depth aspect for depth/stencil formats. `readback_image`/`readback_image_mip`
  reject depth images with `GPU_ERR_UNSUPPORTED`; there is no stencil readback.
- Render-pass clears of the depth attachment use the supplied `clear_depth`
  value; the stencil clear value is `0`.

Hardware coverage: `tests/integration/projects/gpu_vulkan_depth_stencil` and
`examples/gpu_depth_stencil` (near/far triangles with depth test/write, a
24-bit depth readback, and a transfer clear of depth with stencil 7).

## Texture arrays, cubemaps and 3D images

- `VulkanGpu.create_image_ex(desc, image_flags)` accepts `array_layers`,
  `mip_levels`, `samples` (1/2/4/8/16/32/64) and the flag
  `GPU_IMAGE_FLAG_CUBE_COMPATIBLE` (`0x1`). Width/height/mip/layer limits are
  checked against the device limits and the queried image format properties;
  beyond those limits returns `GPU_ERR_DEVICE_LIMIT`, unsupported
  format/usage/sample combinations return `GPU_ERR_UNSUPPORTED`. A 3D image
  (`depth > 1`) must have a single array layer and sample count 1.
- `VulkanGpu.create_image_view_ex(ImageViewDesc)` creates a subresource view:
  `{ image, view_type, base_mip, mip_count, base_layer, layer_count }`.
  `image_view_desc_default(image)` selects a 2D view of mip 0, layer 0, count 1;
  `image_view_desc_set_type/mips/layers` adjust it. View types are
  `GPU_VIEW_TYPE_2D`, `2D_ARRAY`, `CUBE`, `CUBE_ARRAY`, `3D`:
  - `2D`: `depth == 1`, exactly one layer;
  - `2D_ARRAY`: `depth == 1`;
  - `CUBE`: cube-compatible image, square, six layers starting at a multiple of
    6;
  - `CUBE_ARRAY`: cube-compatible, layer count a non-zero multiple of 6,
    starting at a multiple of 6;
  - `3D`: `depth > 1`, one layer at base 0.
  `image_view_desc_valid_for_image` performs the same checks on the CPU; the
  backend returns `GPU_ERR_INVALID_ARGUMENT` for invalid ranges.
- `VulkanGpu.generate_mipmaps(image) -> int` regenerates mips 1..N-1 from mip 0
  with per-level blits (linear filter when the format supports linear
  filtering, nearest otherwise). It requires `mip_levels > 1`, a colour format,
  `depth == 1`, and `GPU_IMAGE_USAGE_TRANSFER_SRC | GPU_IMAGE_USAGE_TRANSFER_DST`;
  the format must support blit source and destination
  (`format_support().blit_src`/`blit_dst`, else `GPU_ERR_UNSUPPORTED`). The
  image ends in `SHADER_READ_ONLY` when it has sampled usage, otherwise
  `TRANSFER_SRC`; the handle is marked in use for the transfer submission.
- `VulkanGpu.readback_image_mip(image, mip_level, base_layer, layer_count, out, byte_count)`
  reads one mip across a layer range of a colour image with
  `GPU_IMAGE_USAGE_TRANSFER_SRC`. `depth != 1` is rejected with
  `GPU_ERR_UNSUPPORTED`; the byte count must equal the exact mip slice size.
  The image layout is committed as `TRANSFER_SRC`.
- `supports_texture_arrays` and `supports_cubemaps` report `true`;
  `supports_3d_images` reports whether a graphics or compute queue exists.

Hardware coverage:
`tests/integration/projects/gpu_vulkan_texture_array_cube` (sampling a
two-layer array and a six-face cubemap in shaders),
`tests/integration/projects/gpu_vulkan_cubemap_mips` and
`examples/gpu_cubemap_mips` (upload/mip generation/readback checks and view
validation).

## Capability discovery summary

`VulkanGpu.capabilities()` returns `GpuCapabilities`:

| Field | Meaning |
|---|---|
| `has_graphics`/`has_compute`/`has_transfer`/`has_swapchain` | Queue/extension presence |
| `has_timeline_semaphores` | Timeline semaphores available |
| `has_debug_labels` | `VK_EXT_debug_utils` enabled and debug-label commands resolved |
| `has_memory_budget` | `VK_EXT_memory_budget` enabled and memory properties 2 available |
| `has_dynamic_rendering` | Always `false` in this release |
| `supports_compute` | A compute queue exists |
| `supports_instancing` | A graphics queue exists |
| `supports_indirect_dispatch` | `vkCmdDispatchIndirect` resolved |
| `supports_indirect_draw` | `vkCmdDrawIndirect` and `vkCmdDrawIndexedIndirect` resolved |
| `supports_specialization_constants` | Always `true` (core Vulkan 1.0) |
| `supports_timestamps` | Timestamp query pools created |
| `supports_texture_arrays` / `supports_cubemaps` | `true` |
| `supports_3d_images` | Graphics or compute queue exists |
| `supports_storage_images` | `RGBA32_SFLOAT` supports storage-image usage |
| `supports_multisample`, `max_samples` | From image format properties for `RGBA8_UNORM` + color attachment |
| `max_color_attachments` | Real device `maxFragmentOutputAttachments` |

Device limits and per-format support are available through `device_limits()`
and `format_support(format)` (`GpuFormatSupport` gained `blit_src` and
`blit_dst`). `push_constant_limit()` returns the real
`maxPushConstantsSize` (clamped to at least 128).

## Presentation and command interactions

- The swapchain path remains color-only, single-sample, and uses the existing
  `begin_swapchain_pass`/`present_frame` flow.
- Indexed draws, viewport/scissor and push constants are unchanged; descriptor
  set index 0 is still the only bound set.
- `fill_buffer`, `clear_color_image`, `clear_depth_image`, `copy_image` and
  `blit_image` are transfer-queue operations recorded into a command list and
  replayed in order; the target/source handles must have the corresponding
  transfer usage bits.

## Fixtures and examples

| Case | Coverage |
|---|---|
| `positive/gpu_pipeline_basics` | New pipeline fields, per-target blend, stencil validation, sample counts, primitive restart |
| `positive/gpu_command_recording`, `gpu_command_diagnostics` | New command ops, record-time validation, diagnostics |
| `projects/gpu_vulkan_advanced_pipeline` | Per-target blend, stencil, primitive restart, MSAA gate on hardware |
| `projects/gpu_vulkan_instancing` | Instanced and indirect draws on hardware |
| `projects/gpu_vulkan_texture_array_cube` | Array and cubemap sampling on hardware |
| `projects/gpu_vulkan_cubemap_mips` | Subresource views, mip generation, mip readback |
| `projects/gpu_vulkan_msaa_resolve` | 4x MSAA color + depth, resolve, clear-only resolve |
| `projects/gpu_vulkan_depth_stencil` | D24S8 depth+stencil rendering and depth clear |
| `projects/gpu_vulkan_timestamps_labels` | Timestamps and debug labels on hardware |
| `projects/gpu_vulkan_memory_stats`, `gpu_vulkan_capabilities` | Capability and memory statistics reporting |
| `examples/gpu_instancing`, `gpu_mrt`, `gpu_depth_stencil`, `gpu_cubemap_mips`, `gpu_msaa_resolve` | Runnable examples |

## Limits and deferred work

- MSAA supports one color attachment with an explicit resolve target; no
  multisampled swapchain images, no multisampled MRT, no
  `VK_EXT_multisampled_render_to_single_sampled`.
- Stencil is attached and configured but not readable back, and render-pass
  stencil clears use value 0.
- Viewport/scissor are single dynamic states; no layered rendering or
  multiview.
- `readback_image_mip` handles a single mip of a colour, non-3D image;
  depth/3D/stencil readback is unavailable.
- Mipmap generation uses blit chains; no `VK_KHR_maintenance` mip helpers and
  no compressed formats (the format vocabulary has none).
- Geometry, tessellation and mesh shaders, dynamic rendering, secondary command
  buffers and conservative rasterization remain unsupported.
