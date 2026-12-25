# GPU Examples

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** the `lib/gpu` examples live in `tests/integration/projects` as
runnable fixture projects and are validated in `1.125-beta` as described in
[gpu-validation-matrix.md](gpu-validation-matrix.md). There is no separate
`examples/` directory and no scene engine/editor framework; each example is a
small self-contained project usable as a starting point.

## How examples are organized and run

Every GPU example fixture has the same layout:

```
tests/integration/projects/<name>/
  Nirqoba.toml      # package + bin; depends on ../../../../lib/gpu (+ win32 for Win32 examples)
  src/main.nrqba    # the program
  make_spirv.py     # optional pure-Python SPIR-V generator (pre_run) -> assets/spv/*.spv
  .gitignore        # ignores generated assets/
  expect.json       # mode project_run, requires_vulkan/platforms, pre_run, exact expect_stdout
```

Run an individual example from the repository root with the test runner:

```
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "projects/gpu_vulkan_offscreen"
```

The runner executes `pre_run` commands (for example
`python make_spirv.py`) with `{python}` substituted, builds the project with the
compiler, runs the binary, and compares stdout exactly against `expect_stdout`.
Hardware examples carry `"requires_vulkan": true`; the Win32 presentation
examples also carry `"platforms": ["win32"]`. On a machine without a Vulkan ICD
(or off Windows for Win32 fixtures) the runner skips these cases; a skip is
never reported as a pass.

SPIR-V is generated locally by each fixture's own pure-Python builder, so no
`glslc`/`glslangValidator` installation is needed and no generated `.spv` files
are committed. The generated shaders can be inspected/validated with
`spirv-val`/`spirv-dis` from a local SPIR-V toolchain (the validation
environment did this manually; the fixtures do not depend on it).

CPU-only examples (policy tests under `tests/integration/positive/gpu_*` and
the CPU project fixtures `gpu_asset_mesh_material`, `gpu_asset_pipeline`,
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

### Hardware execution examples (`gpu_vulkan_*`)

| Example | Demonstrates | Key APIs |
|---|---|---|
| `gpu_vulkan_offscreen` | Minimal offscreen triangle, cached graphics pipeline, pixel verification | `CommandList` (7 ops), `create_graphics_pipeline`, `begin_offscreen_pass` + `CMD_CLEAR_COLOR`, `draw`, `readback_image` |
| `gpu_vulkan_indexed` | Indexed quad from 4 vertices / 6 uint16 indices | `bind_index_buffer`, `draw_indexed`, `CMD_INDEX_UINT16` |
| `gpu_vulkan_texture` | 4×4 texture sampled through a combined image sampler | `create_sampler`, `create_descriptor_layout/pool/set`, `update_descriptor_set`, `upload_image`, `bind_descriptor_set` |
| `gpu_vulkan_depth` | Depth test + write (`LESS`, clear 1.0), near triangle survives far triangle; color and depth readback | D32 image, `pipeline_desc_set_depth_target`, `depth_test`/`depth_write`, depth image readback |
| `gpu_vulkan_multipass` | Two dependent passes with a `COLOR_ATTACHMENT -> SHADER_READ_ONLY` barrier; second pass samples the first target | two pipelines, barrier op, combined image sampler, intermediate + final readback |
| `gpu_vulkan_mrt` | Two color attachments with distinct fragment outputs; shared clear color; both read back | `begin_offscreen_pass(image0, image1, ...)`, dual-output fragment SPIR-V (`OP_VECTOR_SHUFFLE`), `readback_image` on both |
| `gpu_vulkan_command_validation` | Record-time diagnostics, invalidation, invalid playback, pipeline target mismatch, `abort_frame`, retry render | `CommandDiagnostic`, `invalidate`, `execute_command_list` failure path, `frame_slot_error`, `abort_frame` |
| `gpu_vulkan_pipeline_cache` | Cache hit/miss/insert/invalidation counters tied to real pipeline lifetime | `create_graphics_pipeline` twice, release + recreate, `pipeline_cache_*` accessors |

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
| `gpu_vulkan_compute` | Compute pipeline from reflected SPIR-V, storage-buffer descriptor, dispatch, readback |
| `gpu_vulkan_resources` | Buffer memory hints, invalid descriptions, image views, dependency ordering, capacity boundaries |
| `gpu_vulkan_sync_graph` | Render-graph compilation/determinism, invalid barrier shapes, atomic batch rejection, cross-queue batches, plan application |
| `gpu_vulkan_lifetime_stress` | Churn of 1350 resources across all kinds, deferred retirement/reclamation, in-flight guards, shutdown counts |
| `gpu_vulkan_example` | End-to-end compute example: graph-synced compute shader writes `seed + index`, readback, CPU verification, release diagnostics |

### CPU-only examples

| Example | Demonstrates |
|---|---|
| `positive/gpu_command_recording`, `positive/gpu_command_diagnostics` | `CommandList` op/payload storage, all operations, state transitions, record-time diagnostics, invalidation |
| `positive/gpu_pipeline_basics`, `positive/gpu_pipeline_cache` | `GraphicsPipelineDesc` helpers/validation and cache policy (round-robin eviction, invalidation) |
| `positive/gpu_presentation_policy` | `SurfaceCaps` selection helpers, swapchain config resolution, `PresentationState` transitions/counters |
| `positive/gpu_frame_scheduler` | `FrameScheduler`/`FrameResources` transitions, counters, resize, diagnostics |
| `positive/gpu_types_basics`, `gpu_resource_lifetime`, `gpu_descriptor_validation`, `gpu_sync_planning`, `gpu_render_graph` | Type vocabulary, lifetime/retirement, descriptor validation, sync planning, render-graph compilation |
| `projects/gpu_asset_mesh_material`, `gpu_asset_pipeline`, `gpu_shader_tooling` | Asset parsing/registry/upload job state and SPIR-V validation/reflection/cache tooling without a GPU |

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
  releasing a pipeline invalidates its cache entry and that recreating the same
  description takes a miss and returns a new handle.

See [gpu-diagnostics.md](gpu-diagnostics.md) for the codes and
[gpu-limitations.md](gpu-limitations.md) for what the examples intentionally do
not cover.
