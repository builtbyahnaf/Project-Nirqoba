# GPU Examples

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** reflects `1.129-beta`. `lib/gpu` has two example locations:

- `tests/integration/projects/gpu_*` and `tests/integration/positive/gpu_*`:
  small fixture projects validated by the test runner, as described in
  [gpu-validation-matrix.md](gpu-validation-matrix.md).
- `examples/gpu_*`: standalone runnable examples added in `1.129-beta` that
  cover compute dispatch, material libraries, instancing, 4-target MRT, depth/
  stencil, cubemaps/mipmaps, MSAA resolve, memory/transfer planning, and shader
  tooling. Run each from its own directory with `nirqoba run`.

There is no scene engine/editor framework; every example is a small
self-contained project usable as a starting point.

## How examples are organized and run

Every GPU fixture has the same layout:

```
tests/integration/projects/<name>/
  Nirqoba.toml      # package + bin; depends on ../../../../lib/gpu (+ win32 for Win32 examples)
  src/main.nrqba    # the program
  make_spirv.py     # optional pure-Python SPIR-V generator (pre_run) -> assets/spv/*.spv
  .gitignore        # ignores generated assets/
  expect.json       # mode project_run, requires_vulkan/platforms, pre_run, exact expect_stdout
```

Run an individual fixture from the repository root with the test runner:

```
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "projects/gpu_vulkan_offscreen"
```

The full `1.129-beta` GPU sweep is:

```
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "gpu" --timeout 300
```

On Windows x64 with an Intel Iris Xe this reported **49 selected, 49 passed,
0 failed, 0 skipped** (17 `positive/gpu_*`, 26 hardware `projects/gpu_*` and 6
CPU-only `projects/gpu_*`). A skip is never reported as a pass.

Standalone examples have this layout:

```
examples/<name>/
  Nirqoba.toml      # package + bin; depends on ../../lib/gpu
  src/main.nrqba    # the program
  README.md         # purpose, expected output, run instructions
  make_spirv.py     # optional pure-Python SPIR-V builder
  assets/...        # small committed SPIR-V inputs (checked in; regenerate with make_spirv.py)
```

Run one from inside its directory so the manifest is found:

```
cd examples/gpu_compute_dispatch
nirqoba run
```

Hardware examples exit cleanly with `gpu_unavailable` and a status code when
the machine has no Vulkan device, so they still compile and run on CPU-only
hosts. CPU-only examples (no device created) end with their `*_ok` marker even
without Vulkan.

The runner executes `pre_run` commands (for example `python make_spirv.py`)
with `{python}` substituted, builds the project with the compiler, runs the
binary, and compares stdout exactly against `expect_stdout`. Hardware examples
carry `"requires_vulkan": true`; the Win32 presentation examples also carry
`"platforms": ["win32"]`. On a machine without a Vulkan ICD (or off Windows for
Win32 fixtures) the runner skips these cases.

Most fixtures generate SPIR-V locally with their own pure-Python builder, so no
`glslc`/`glslangValidator` installation is needed and no generated `.spv` files
are committed. New `1.129-beta` fixtures `gpu_material_basics` and
`gpu_shader_dependency` ship tiny committed 180-byte `.spv` inputs instead of a
generator, and the `examples/gpu_*` projects commit their small `.spv` assets
(also reproducible with their `make_spirv.py` where present). Generated shaders
can be inspected/validated with `spirv-val`/`spirv-dis` from a local SPIR-V
toolchain (the validation environment did this manually; fixtures and examples
do not depend on it).

CPU-only examples (policy tests under `tests/integration/positive/gpu_*` and
the CPU project fixtures `gpu_asset_mesh_material`, `gpu_asset_pipeline`,
`gpu_pipeline_compute`, `gpu_shader_hot_reload`, `gpu_shader_reflection`, and
`gpu_shader_tooling`) use `mode: build_and_run` or a project without
`requires_vulkan` and need neither a GPU nor Vulkan.

## Basic recording pattern

The offscreen example (`tests/integration/projects/gpu_vulkan_offscreen`) is
the smallest full graphics path. In outline:

```nrqba
import result;
import list;
import fs;
import gpu_types;
import gpu_descriptor;
import gpu_shader;
import gpu_pipeline;
import gpu_command;
import gpu_vulkan;

// 1. Device
let result.Result<VulkanGpu, int> made = VulkanGpu.create(64);
// ... match Result.Ok(VulkanGpu gpu) ...

// 2. Shaders: parse/reflect SPIR-V, then create the native module
let result.Result<ShaderModule, ShaderDiagnostic> parsed =
    load_shader_module_file("assets/spv/quad.vert.spv");
let result.Result<list.List<uint8>, int> raw = read_bytes("assets/spv/quad.vert.spv");
// create_shader_module(&meta, &shader_bytes) -> GpuHandle (repeat for quad.frag.spv)

// 3. Descriptor layout (required by create_graphics_pipeline even if unused)
let result.Result<DescriptorLayout, int> layout_made = DescriptorLayout.create(4);
// layout.add_binding(DescriptorBinding { ... }) -> create_descriptor_layout(&layout)

// 4. Vertex buffer (VERTEX | TRANSFER_DST) filled on the CPU and upload_buffer(...)
//    and an offscreen image (COLOR_ATTACHMENT | TRANSFER_SRC, 64x64 RGBA8 UNORM)

// 5. Graphics pipeline
var GraphicsPipelineDesc pipe = pipeline_desc_default(vert_shader, frag_shader, set_layout);
pipeline_desc_add_binding(&pipe, VertexBindingDesc {
    binding: 0 as uint32, stride: 32 as uint32, input_rate: GPU_VERTEX_RATE_VERTEX
});
pipeline_desc_add_attribute(&pipe, VertexAttributeDesc {
    location: 0 as uint32, binding: 0 as uint32,
    format: GPU_FORMAT_RGBA32_SFLOAT, offset: 0 as uint32
});
pipeline_desc_add_attribute(&pipe, VertexAttributeDesc {
    location: 1 as uint32, binding: 0 as uint32,
    format: GPU_FORMAT_RGBA32_SFLOAT, offset: 16 as uint32
});
pipeline_desc_add_color_target(&pipe, GPU_FORMAT_RGBA8_UNORM);
// create_graphics_pipeline(pipe) -> GpuHandle

// 6. Frame + command list
// begin_frame() -> Result<int, int> (slot)
let result.Result<CommandList, int> list_made = CommandList.create(16);
// list.begin() -> begin_offscreen_pass(image, color1=null, depth=null, r,g,b,a, depth, CMD_CLEAR_COLOR)
// bind_graphics_pipeline(pipeline) -> set_viewport -> set_scissor ->
// bind_vertex_buffer(vbuf, 0) -> draw(3, 1, 0, 0) -> end_pass -> end
// execute_command_list(&list) -> end_frame() -> wait_slot(slot) -> list.mark_complete()

// 7. readback_image(image, pixels, 16384), verify pixels, release every handle,
//    then gpu.shutdown() and check it returns 0 live resources.
```

The expected output of that fixture includes the frame slot, the seven
recorded ops, the readback status, `checks 5`, cleanup release codes, `live
resource count 0`, `shutdown 0`, and `offscreen_ok`.

Key convention: `execute_command_list` requires an active frame and a `READY`
list; `end_frame` submits; `wait_slot` waits and releases slot resources; then
`list.mark_complete()` moves the list to `COMPLETE` so it can be reset/reused.

## Example catalogue

### Standalone examples added in `1.129-beta` (`examples/gpu_*`)

| Example | Validation | Demonstrates | Output marker |
|---|---|---|---|
| `examples/gpu_compute_dispatch` | Hardware | Reflect a compute shader, storage buffer + descriptor set, 8 invocations with a push-constant seed, readback and CPU verification; exits `gpu_unavailable` without a GPU | `compute_example_ok` |
| `examples/gpu_material_library` | CPU-only | `GpuMaterialDesc` registration, parameters, `MaterialLibrary` lookup/revision/invalidation, `MaterialVariantCache` variant lookup/eviction/invalidation | `material_example_ok` |
| `examples/gpu_instancing` | Hardware | Instanced vertex buffer, instanced draw with non-zero `first_instance`, indirect draw, readback checks | `instancing_example_ok` |
| `examples/gpu_mrt` | Hardware | 4-target offscreen MRT pass with distinct fragment outputs, shared clear, `pipeline_desc 4`, discovery (`max_color_attachments`, `has_dynamic_rendering`), 8 checks | `mrt_example_ok` |
| `examples/gpu_depth_stencil` | Hardware | D24S8 depth-stencil attachment, depth test/write, depth readback, `clear_depth_image` frame (7 + 4 checks) | `depth_stencil_example_ok` |
| `examples/gpu_cubemap_mips` | Hardware | Cubemap-compatible image, `CUBE` view, blit-based mip generation, per-mip/per-layer readback (6 + 7 checks) | `cubemap_mips_example_ok` |
| `examples/gpu_msaa_resolve` | Hardware | Capability queries, legacy `samples != 1` rejection (`10`), 4× MSAA color+depth with resolve and a cleared resolve pass (4 + 2 checks) | `msaa_resolve_example_ok` |
| `examples/gpu_memory_transfer` | CPU-only | `gpu_util`/`gpu_memory` planning: transfer validation, mip chain, staging chunks, budget plan from `GpuMemoryStats`, `MemoryPool`, `RetirementQueue` | `memory_transfer_example_ok` |
| `examples/gpu_shader_tools` | CPU-only | `ShaderDependencySet` dedupe/capacity/poll/commit/missing-file failure, `GraphicsPipelineCache`/`ComputePipelineCache` `invalidate_shader(handle)` (null → 1) and reinsert | `shader_tools_example_ok` |

### Hardware execution fixtures (`projects/gpu_vulkan_*`)

| Fixture | Demonstrates | Key APIs |
|---|---|---|
| `gpu_vulkan_offscreen` | Minimal offscreen triangle, cached graphics pipeline, pixel verification | `CommandList` (7 ops), `create_graphics_pipeline`, `begin_offscreen_pass` + `CMD_CLEAR_COLOR`, `draw`, `readback_image` |
| `gpu_vulkan_indexed` | Indexed quad from 4 vertices / 6 uint16 indices | `bind_index_buffer`, `draw_indexed`, `CMD_INDEX_UINT16` |
| `gpu_vulkan_texture` | 4×4 texture sampled through a combined image sampler | `create_sampler`, `create_descriptor_layout/pool/set`, `update_descriptor_set`, `upload_image`, `bind_descriptor_set` |
| `gpu_vulkan_depth` | Depth test + write (`LESS`, clear 1.0), near triangle survives far triangle; color and depth readback | D32 image, `pipeline_desc_set_depth_target`, `depth_test`/`depth_write`, depth image readback |
| `gpu_vulkan_multipass` | Two dependent passes with a `COLOR_ATTACHMENT -> SHADER_READ_ONLY` barrier; second pass samples the first target | two pipelines, barrier op, combined image sampler, intermediate + final readback |
| `gpu_vulkan_mrt` | Two color attachments with distinct fragment outputs; shared clear color; both read back | `begin_offscreen_pass(image0, image1, ...)`, dual-output fragment SPIR-V (`OP_VECTOR_SHUFFLE`), `readback_image` on both |
| `gpu_vulkan_command_validation` | Record-time diagnostics, invalidation, invalid playback, pipeline target mismatch, `abort_frame`, retry render | `CommandDiagnostic`, `invalidate`, `execute_command_list` failure path, `frame_slot_error`, `abort_frame` |
| `gpu_vulkan_pipeline_cache` | Cache hit/miss/insert/invalidation counters tied to real pipeline lifetime; `shader_invalidation` section | `create_graphics_pipeline` twice, release + recreate, `pipeline_cache_*` accessors |
| `gpu_vulkan_capabilities` (1.129) | Device limits and `capabilities()` discovery, format support incl. blit bits, `create_image_ex` rejection paths | `capabilities`, `device_limits`, `format_support`, `create_image_ex` |
| `gpu_vulkan_advanced_pipeline` (1.129) | Per-target blend, stencil state shaping, primitive restart, MSAA pipeline gate, cached handles, two-target blending by readback | `pipeline_desc_set_color_blend`, `pipeline_desc_set_stencil_state`, `pipeline_desc_set_primitive_restart`, `pipeline_desc_set_samples` gate |
| `gpu_vulkan_command_ops` (1.129) | 4-target MRT, transfer pass (fill/copy/blit), direct indirect draw, indexed indirect draw, compute dispatch, error cases | `begin_offscreen_pass_mrt`, `fill_buffer`, `copy_image`, `blit_image`, indirect draw ops, `dispatch_compute_async` |
| `gpu_vulkan_instancing` (1.129) | Instanced draw, non-zero `first_instance`, single and multi-command indirect draws (offset 8, stride 24) | instanced vertex binding, `draw_indirect`, `draw_indexed_indirect` |
| `gpu_vulkan_texture_array_cube` (1.129) | 2-layer array view sampled on 64×64 halves; 6-face `CUBE` view sampled in 3×2 cells | `create_image_view_ex`, array/cube sampling |
| `gpu_vulkan_depth_stencil` (1.129) | D24S8 attachment, depth test/write, depth readback, `clear_depth_image` on a transfer-capable depth image | D24S8 image, depth/stencil attachment, `clear_depth_image` |
| `gpu_vulkan_cubemap_mips` (1.129) | Cubemap-compatible images, mip generation for array/cube, per-mip/per-layer readback, subresource view validation | `GPU_IMAGE_FLAG_CUBE_COMPATIBLE`, `generate_mipmaps`, `readback_image_mip`, `ImageViewDesc` |
| `gpu_vulkan_msaa_resolve` (1.129) | Capability queries, legacy `samples != 1` rejection (`10`), 4× MSAA color/depth/resolve, second cleared resolve pass | `create_image_ex`, `pipeline_desc_set_samples_count`, `begin_offscreen_pass_resolve` |
| `gpu_vulkan_memory_stats` (1.129) | `GpuMemoryStats` before/after allocations, staging upload, release/shutdown; `VK_EXT_memory_budget` reporting and balance invariants | `memory_stats`, `has_memory_budget` |
| `gpu_vulkan_timestamps_labels` (1.129) | Per-slot timestamp pools and `read_timestamps` (ordered pairs, invalid slot/capacity, mid-recording rejection), debug label capability, command diagnostics | `begin_timestamp`/`end_timestamp`, `read_timestamps`, `timestamp_enabled`, debug label ops |
| `gpu_vulkan_compute` (extended, 1.129) | Compute pipeline creation with specialization overrides and `ComputePipelineCache` counters in addition to dispatch/readback | `create_compute_pipeline_with_desc`, spec overrides, cache counters |
| `gpu_vulkan_resources` (updated, 1.129) | `create_image_ex` and image-view validation expectations | `create_image_ex`, `ImageViewDesc` validation |

### Hardware presentation examples (`gpu_win32_*`, Windows only)

| Example | Demonstrates | Key APIs |
|---|---|---|
| `gpu_win32_swapchain` | Surface/swapchain smoke: capabilities, creation, single-swapchain/dependency checks, recreate/resize, teardown | `win32.NativeWindow`, `gpu_win32.create_surface`, `surface_caps`, `create_swapchain`, `swapchain_config`, `swapchain_recreate`, `swapchain_resize` |
| `gpu_win32_clear_present` | Swapchain clear + draw recorded in a list, presented, window resized, resized frame presented | swapchain pass (`begin_swapchain_pass`), `present_frame`, `request_resize`, acquire/present counters 2/2 |
| `gpu_win32_multiframe` | 3 frames in flight, resource binding, frame-count change rejection, wait-all, resize to 400×300, slot reuse | `set_frames_in_flight`, `bind_frame_resource`, `begin_frame`/`end_frame`/`present_frame`, `wait_all_frames`, `frame_in_flight_count` |

For the presentation loop shape, see the "Typical multi-frame loop" in
[gpu-execution-and-presentation.md](gpu-execution-and-presentation.md). The
short version: `begin_frame()` (handle minimized/out-of-date), record into a
`CommandList`, `execute_command_list`, `end_frame()`, `present_frame()`; wait
the slot before reusing its list, call `mark_complete`, and handle resize via
`request_resize` + `swapchain_resize`/`swapchain_recreate` at a quiescent point.

### 1.117 foundation examples (`gpu_vulkan_*`)

| Example | Demonstrates |
|---|---|
| `gpu_vulkan_sync_graph` | Render-graph compilation/determinism, invalid barrier shapes, atomic batch rejection, cross-queue batches, plan application |
| `gpu_vulkan_lifetime_stress` | Churn of 1350 resources across all kinds, deferred retirement/reclamation, in-flight guards, shutdown counts |
| `gpu_vulkan_example` | End-to-end compute example: graph-synced compute shader writes `seed + index`, readback, CPU verification, release diagnostics |

### CPU-only examples

| Example | Demonstrates |
|---|---|
| `positive/gpu_command_recording`, `positive/gpu_command_diagnostics` | `CommandList` op/payload storage, all operations, state transitions, record-time diagnostics, invalidation |
| `positive/gpu_pipeline_basics`, `positive/gpu_pipeline_cache` | `GraphicsPipelineDesc` helpers/validation, compute pipeline desc/specialization validation, both caches (round-robin eviction, invalidation, `invalidate_shader`) |
| `positive/gpu_presentation_policy` | `SurfaceCaps` selection helpers, swapchain config resolution, `PresentationState` transitions/counters |
| `positive/gpu_frame_scheduler` | `FrameScheduler`/`FrameResources` transitions, counters, resize, diagnostics |
| `positive/gpu_types_basics`, `gpu_resource_lifetime`, `gpu_descriptor_validation`, `gpu_sync_planning`, `gpu_render_graph` | Type vocabulary, lifetime/retirement, descriptor validation, sync planning, render-graph compilation |
| `positive/gpu_device_limits` (1.129) | `GpuDeviceLimits` defaults/clamping and `GpuCapabilities`/format-support vocabulary (36 expected lines) |
| `positive/gpu_util_plans` (1.129) | Transfer range/region validation, mip-chain, staging, timestamp and diagnostic planning helpers (425-line `gpu_util`) |
| `positive/gpu_memory_plans` (1.129) | `MemoryBudgetPlan`, `MemoryFragmentation`, first-fit `MemoryPool` split/coalesce, `RetirementQueue` reclamation (691-line `gpu_memory`) |
| `positive/gpu_material_basics`, `gpu_material_library` (1.129) | `GpuMaterialDesc`, parameter validation, variant key/fingerprint/expansion, `MaterialLibrary` and `MaterialVariantCache` policy (1195-line `gpu_material`; ships committed 180-byte `.spv`) |
| `positive/gpu_shader_dependency` (1.129) | `ShaderDependencySet` registration/poll/commit, changed-index reporting, `validate_shader_interface`, `ShaderHotReloader` status paths (ships committed 180-byte `.spv`) |
| `projects/gpu_asset_mesh_material`, `gpu_asset_pipeline`, `gpu_shader_tooling` | Asset parsing/registry/upload job state and SPIR-V validation/reflection/cache tooling without a GPU |
| `projects/gpu_pipeline_compute`, `gpu_shader_hot_reload`, `gpu_shader_reflection` (1.129) | Pure compute pipeline policy, dependency/hot-reload status paths, and shader reflection/interface checks without a GPU |

## Failure and recovery examples

- **Invalid list / failed playback:** `gpu_vulkan_command_validation` shows the
  full cycle: record-time failure diagnostics, explicit `invalidate`, playback
  of an invalid list (`GPU_ERR_COMMAND_STATE` 33), pipeline/pass target mismatch
  (`GPU_ERR_PIPELINE_TARGET` 36 at pipeline bind), `end_frame` returning the
  stored error without submitting, `abort_frame` clearing the error and
  releasing the acquired image, and a retry frame that renders correctly.
- **Resize and frame-count changes:** `gpu_win32_multiframe` rejects
  `set_frames_in_flight` with `GPU_ERR_FRAME_IN_FLIGHT` (43) while work is in
  flight, then succeeds after `wait_all_frames`; `gpu_win32_clear_present`
  exercises resizing and re-presenting.
- **Pipeline cache invalidation:** `gpu_vulkan_pipeline_cache` confirms that
  releasing a pipeline invalidates its cache entry, releasing a shader drops
  entries through `invalidate_shader`, and recreating the same description
  takes a miss and returns a new handle. `examples/gpu_shader_tools` shows the
  same invalidation on both graphics and compute caches.
- **Shader dependency polling:** `examples/gpu_shader_tools` and
  `positive/gpu_shader_dependency` show a missing file reporting `io_ok` false
  with a failed index while the committed baseline stays intact.

See [gpu-diagnostics.md](gpu-diagnostics.md) for the codes and
[gpu-limitations.md](gpu-limitations.md) for what the examples intentionally do
not cover.
