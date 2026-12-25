# GPU Validation Matrix

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** reflects the `1.129-beta` validation pass on Windows x64. This page
separates what was tested on real graphics hardware, what was tested only on the
CPU without a GPU, and what was **not** validated in this environment. Nothing
in the unavailable column is claimed as passing.
See [gpu-limitations.md](gpu-limitations.md) for the matching limitations and
[gpu-diagnostics.md](gpu-diagnostics.md) for the status codes referenced below.

## Environment

| Item | Value |
|---|---|
| Host | Windows x64 |
| Compiler binary | `build/msvc-dev/bin/nirqoba.exe` (MSVC developer build) |
| GPU | Intel(R) Iris(R) Xe Graphics (integrated) |
| Vendor / device id | `0x8086` / `0x46a8` |
| Device API version word | `4211011` |
| Driver version word | `1661872` |
| Vulkan loader | Vulkan Loader `1.4.313.0` (system `vulkan-1.dll`) |
| Vulkan SDK / validation layers | **Not installed** (`VULKAN_SDK` unset) |
| `glslc` / `glslangValidator` | **Not installed** |
| Software Vulkan ICD | **Not present**; no software rasterizer supplement was run |
| `spirv-val` / `spirv-as` / `spirv-dis` | Available only in a local toolchain directory (`D:\Victim of space issue\App setups\msys64\ucrt64\bin\`); fixture SPIR-V was checked with `spirv-val`, but fixtures and tests do not depend on it |
| Native Linux x86_64 | **Not validated** (no Linux toolchain/host was available) |

### What each category means

- **Hardware-tested:** a `project_run` fixture marked `requires_vulkan: true`
  that was executed end to end on the Intel Iris Xe device above and matched its
  expected stdout.
- **CPU-only fixture:** built and run with `mode: build_and_run` (positive tests)
  or `project_run` with no Vulkan requirement; no GPU or Vulkan runtime is
  needed for the backend-independent policy modules.
- **Validation layers unavailable:** no Vulkan validation layers or SDK were
  installed, so no validation-layer run was performed and none is claimed.
- **Fault injection unavailable:** device loss, swapchain loss, and
  out-of-memory paths were not forced on hardware; only their code paths and
  policy tests exist.
- **Compile-time/CPU policy tests:** all backend-independent modules (`gpu_types`,
  `gpu_resource`, `gpu_descriptor`, `gpu_sync`, `gpu_graph`, `gpu_asset`,
  `gpu_shader`, `gpu_command`, `gpu_pipeline`, `gpu_presentation`, `gpu_frame`,
  `gpu_util`, `gpu_memory`, `gpu_material`) are exercised without a GPU by the
  23 CPU-only fixtures below.

## Summary

| Category | Count | Result |
|---|---|---|
| Hardware GPU fixtures (`23 gpu_vulkan_*` + `3 gpu_win32_*`) | 26 | 26 passed |
| CPU-only GPU fixtures (`17 positive/gpu_*` + 6 CPU project fixtures) | 23 | 23 passed |
| All GPU-filtered cases (`--filter "gpu"`, includes the above) | 49 | 49 passed, 0 failed, 0 skipped |
| Vulkan validation-layer runs | 0 | Not available in this environment |
| Software ICD runs | 0 | Not installed |
| Hardware fault-injection runs (device/swapchain loss, OOM) | 0 | Not performed |
| Native Linux x86_64 runs | 0 | Not validated |

All fixture cases in the runs below reported `Skipped: 0`; a skip is never
counted as a pass.

## Hardware fixtures (Windows x64, Intel Iris Xe)

Run with:

```
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "projects/(gpu_vulkan_|gpu_win32_)" --timeout 300
```

### Added in `1.129-beta` (`gpu_vulkan_*`)

| Fixture | What it verifies | Result |
|---|---|---|
| `gpu_vulkan_capabilities` | Device limits and `capabilities()` discovery (`supports_compute`, `supports_3d_images`, `max_color_attachments`, `push_constant_limit`), format support flags including blit bits, and `create_image_ex` rejection of unsupported sample counts and invalid flags. | PASS |
| `gpu_vulkan_advanced_pipeline` | Per-target blend, stencil state shaping, primitive restart, MSAA pipeline gate (samples 4 with 2 color targets rejected `GPU_ERR_PIPELINE_TARGET`), cached pipeline handles, blending of two MRT attachments verified by readback. | PASS |
| `gpu_vulkan_instancing` | Direct instanced draw, non-zero `first_instance`, single indirect draw, and multi-command indirect draw (offset 8, stride 24) with readback checks. | PASS |
| `gpu_vulkan_texture_array_cube` | 4×4 2-layer array view sampled onto 64×64 left/right layers (4/4 checks) and a 6-face cubemap `CUBE` view sampled in 3×2 cells (6/6 checks). | PASS |
| `gpu_vulkan_depth_stencil` | D24S8 depth-stencil attachment with depth test/write, depth readback, and `clear_depth_image` on a transfer-capable depth image (7 + 4 checks). | PASS |
| `gpu_vulkan_cubemap_mips` | Cubemap-compatible images, mipmap generation for 2D array and cube textures, per-mip/per-layer `readback_image_mip`, subresource view validation (2D/array/cube/cube-array/3D), and invalid image/mip requests. | PASS |
| `gpu_vulkan_msaa_resolve` | `caps` queries, legacy `samples != 1` still rejected (`10`), `create_image_ex` MSAA color/depth/resolve creation, 4× MSAA render with resolve (`checks 4`) and a second cleared resolve pass (`clear_checks 2`). | PASS |
| `gpu_vulkan_memory_stats` | `GpuMemoryStats` before/after buffer, image, staging upload, release and shutdown; `VK_EXT_memory_budget` reporting (`has_memory_budget`), heap totals, balance invariants. | PASS |
| `gpu_vulkan_timestamps_labels` | Per-slot timestamp pools and `read_timestamps` (ordered pairs, invalid slot/capacity errors, mid-recording rejection), command diagnostics on capacity errors, debug-label capability, and compute output. | PASS |
| `gpu_vulkan_command_ops` | New command ops in one fixture: 4-target offscreen MRT pass, transfer pass (fill/copy/blit), direct indirect draw, indexed indirect draw, compute dispatch, plus record-time and playback error cases. | PASS |

### Extended in `1.129-beta`

| Fixture | What it verifies | Result |
|---|---|---|
| `gpu_vulkan_compute` | Compute pipeline creation with specialization overrides and `ComputePipelineCache` counters, in addition to dispatch/readback. | PASS |
| `gpu_vulkan_pipeline_cache` | Existing cache semantics plus a `shader_invalidation` section: releasing a shader handle drops cached graphics pipeline entries and counts invalidations. | PASS |
| `gpu_vulkan_resources` | Updated expectations for `create_image_ex` and image view validation. | PASS |

### Execution and offscreen rendering (added in `1.125-beta`)

| Fixture | What it verifies | Result |
|---|---|---|
| `gpu_vulkan_offscreen` | Offscreen 64×64 RGBA8 triangle through a `CommandList` (7 ops) with a cached graphics pipeline; clear color, interpolated center, and three vertex colors verified by readback; 5 checks; leak-free cleanup. | PASS |
| `gpu_vulkan_indexed` | Indexed quad from 4 vertices / 6 uint16 indices via `bind_index_buffer` + `draw_indexed`; covered pixels verified; 4 checks; cleanup. | PASS |
| `gpu_vulkan_texture` | 4×4 texture uploaded, combined image sampler descriptor set, textured quad offscreen, `TRANSFER_DST -> SHADER_READ_ONLY` barrier, sampled colors verified; 5 checks; cleanup. | PASS |
| `gpu_vulkan_depth` | Near red then far green triangle into an offscreen color image with D32 depth attachment (`depth_test` + `depth_write`, compare `LESS`, clear 1.0); overlapping region keeps near red; color and depth images read back and checked (depth aspect verified); 7 checks; cleanup. | PASS |
| `gpu_vulkan_multipass` | Two dependent passes: pass A draws a red quad on blue-cleared intermediate, `COLOR_ATTACHMENT -> SHADER_READ_ONLY` barrier, pass B samples intermediate onto a fullscreen quad; both targets read back (16 ops); 5 checks; cleanup. | PASS |
| `gpu_vulkan_mrt` | One offscreen pass with two 64×64 RGBA8 color attachments; fragment shader second output (`fragColor.gbra` via vector shuffle) verified in attachment 1 while attachment 0 keeps the original color; both share the recorded clear color (9 ops); 10 checks; cleanup. | PASS |
| `gpu_vulkan_command_validation` | Record-time diagnostics (draw before pass etc. → 34 diagnostics observed), explicit `invalidate` → `INVALID`, executing an invalid list → `GPU_ERR_COMMAND_STATE` (33), binding a BGRA pipeline into an RGBA pass → `GPU_ERR_PIPELINE_TARGET` (36), `end_frame` returns stored 36 without submitting, `abort_frame` clears the error, a valid retry frame renders and verifies pixels, leave-free cleanup. | PASS |

### Presentation and frames (`gpu_win32_*`, `platforms: ["win32"]`)

| Fixture | What it verifies | Result |
|---|---|---|
| `gpu_win32_swapchain` | Creates a native window, `gpu` instance with surface/swapchain extensions, Win32 surface via `gpu_win32.create_surface`, `surface_caps` (FIFO present mode, formats), swapchain creation, single-swapchain/dependency enforcement, `swapchain_recreate`/`swapchain_resize`, full teardown; `swapchain_smoke_ok`. | PASS |
| `gpu_win32_clear_present` | Records a swapchain clear + quad draw into a command list, presents (acquire/present counters 1/1), resizes the window/swapchain (resize counters), renders and presents a resized frame (acquire/present 2/2), checks cleanup and shutdown. | PASS |
| `gpu_win32_multiframe` | Configures 3 frames in flight, records/submits/presents three frames without intermediate waits, binds frame resources, verifies `set_frames_in_flight` is rejected with `GPU_ERR_FRAME_IN_FLIGHT` (43) while work is in flight and accepted after `wait_all_frames` (`frame_in_flight_count() == 0`, FIF → 2), resizes to 400×300, reuses slot 0, checks acquire/present 6/6 and cleanup. | PASS |

### 1.117 foundation fixtures re-verified in this cycle

| Fixture | What it verifies | Result |
|---|---|---|
| `gpu_vulkan_compute` | See extended row above. | PASS |
| `gpu_vulkan_resources` | See extended row above. | PASS |
| `gpu_vulkan_sync_graph` | 3-pass/3-resource render graph (2 RAW edges, 4 barriers, 3 lifetimes, 0 aliased), deterministic recompilation, the 10 invalid-barrier cases, atomic batch rejection, cross-queue batch, redundant transitions (27), stale-handle barrier (5), plan application. | PASS |
| `gpu_vulkan_lifetime_stress` | Buffer/image/view/sampler/fence/semaphore churn (1350 resources created; 400 buffers, 150 images with views, 300 samplers, 200 fences, 150 semaphores), deferred retirement/reclamation, in-flight guards, pipeline reuse, shutdown counts. | PASS |
| `gpu_vulkan_example` | End-to-end compute example: render graph sync planning, compute shader writes `seed + index` into a storage buffer, readback through transfer buffer, CPU verification, release diagnostics. | PASS |

### Legacy window path

| Fixture | What it verifies | Result |
|---|---|---|
| `win32_vulkan_3d` | Pre-`lib/gpu` Win32 window + `lib/vulkan` surface/swapchain/pipeline modules. Not selected by the `gpu` filter; kept as a legacy regression check and not a test of `lib/gpu`'s presentation path. | Not included in this run |

## CPU-only fixtures (no GPU or Vulkan runtime required)

Run with:

```
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "positive/gpu_"
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "projects/(gpu_asset_mesh_material|gpu_asset_pipeline|gpu_pipeline_compute|gpu_shader_hot_reload|gpu_shader_reflection|gpu_shader_tooling)"
```

### Positive policy tests (`tests/integration/positive/gpu_*`)

All seventeen are `mode: build_and_run` (the compiler builds the program and
the runner executes it; no `requires_vulkan` flag) and passed in this cycle
(17/17).

| Fixture | Expected stdout lines | Coverage |
|---|---:|---|
| `gpu_types_basics` | 15 | Handle packing/generation, format byte sizes, layout/stage/access constants, conversions. |
| `gpu_resource_lifetime` | 49 | Slot acquisition/release, generations, stale/double-release/use-after-release codes, dependency blocking, retirement/reclamation counts, leak/shutdown counts. |
| `gpu_descriptor_validation` | 52 | Binding/layout signature validation, order-independent compatibility, pool allocation/batch rollback, every `validate_descriptor_write` failure class, re-write replacement, reset/shutdown, stats counters. |
| `gpu_sync_planning` | 300 | Barrier shape validation, hazard classification (RAW/WAR/WAW/layout/queue), redundancy/coverage checks, sync plans, timeline waits/signals, invalid-barrier cases. |
| `gpu_render_graph` | 519 | Pass/resource declarations, dependency ordering (lowest-ready-pass id tie break), cross-pass barriers, lifetimes and transient aliasing slots, compile signatures/determinism, validation diagnostics. |
| `gpu_command_recording` | 38 | `CommandList` op/payload storage, all operation encodings, state transitions through READY/SUBMITTED/COMPLETE/NEW, reset, payload access. |
| `gpu_command_diagnostics` | 83 | Invalid-sequence diagnostics with operation and index tracking, record-time state retention, capacity exhaustion, explicit invalidation, payload offsets/bytes. |
| `gpu_pipeline_basics` | 35 | `GraphicsPipelineDesc` helpers, bindings/attributes, target layouts, validation codes (state/target/shader/unsupported), `validate_pipeline_target`, MSAA sample-count handling. |
| `gpu_pipeline_cache` | 54 | Graphics cache lookup misses/hits, duplicate inserts, capacity eviction, invalidation by pipeline/layout/shader handle, clear, counters. |
| `gpu_presentation_policy` | 42 | `SurfaceCaps` helpers, format/present-mode selection, extent resolution, swapchain config resolution, `PresentationState` counters. |
| `gpu_frame_scheduler` | 60 | `FrameScheduler` slot selection, in-flight/waited flags, begin/end/present/abort/wait transitions, `set_frames_in_flight`, resize, diagnostics, `FrameResources`. |
| `gpu_device_limits` | 36 | Device limit defaults/minimums/validation, compute workgroup/shared-memory helpers, capability defaults, `GPU_ERR_MEMORY_BUDGET` constant value. |
| `gpu_util_plans` | 149 | Alignment helpers, buffer copy/fill/readback range checks, image region sizing, mip-chain plans (2D/array/cube/3D), staging plans, timestamp math, command diagnostic helpers. |
| `gpu_memory_plans` | 373 | Budget plans and reserve/usage math, fragmentation, `MemoryPool` allocation/split/coalesce/capacity/failure/reset, `RetirementQueue` enqueue/reclaim/ordering/limits. |
| `gpu_material_basics` | 305 | `GpuMaterialDesc` validation, parameter layout, `MaterialVariantKey`, material variant validation, shader validation helpers (SPIR-V via `make_spirv.py`). |
| `gpu_material_library` | 204 | `MaterialLibrary` add/lookup/duplicate/update/invalidate by name and shader digest/clear/counters and capacity; `MaterialVariantCache` insert/lookup/LRU eviction/invalidation. |
| `gpu_shader_dependency` | 203 | `ShaderDependencySet` create/add/dedupe/poll/commit/change detection/missing file/errors, `ShaderHotReloader` status, `invalidate_shader` on both pipeline caches (assets generated via `make_spirv.py`). |

### CPU project fixtures (`tests/integration/projects/gpu_*` without `requires_vulkan`)

| Fixture | Coverage | Result |
|---|---|---|
| `gpu_asset_mesh_material` | OBJ mesh/material parsing, validation errors, asset registry metadata, upload job state machine (pre-run generates fixtures with `make_assets.py`). | PASS |
| `gpu_asset_pipeline` | Asset pipeline stages, cache/conflicts, state transitions (pre-run generates fixtures). | PASS |
| `gpu_pipeline_compute` | `ComputePipelineDesc`, specialization overrides, validation/error codes, fingerprints/equality, `ComputePipelineCache` and invalidation, plus new graphics fields (per-target blend, MSAA counts, stencil, D24S8 target, primitive restart). | PASS |
| `gpu_shader_reflection` | Workgroup-size reflection and validation, specialization constants/overrides, `validate_shader_interface` mismatch/missing/extra/no-entry cases (SPIR-V via `make_spirv.py`). | PASS |
| `gpu_shader_hot_reload` | `ShaderHotReloader` polling, initial load, replacement detection, parse-failure retention, disabled reload, missing file, dependency digest. | PASS |
| `gpu_shader_tooling` | SPIR-V container validation, reflection, entry-point/layout/push-constant checks, shader cache (pure-Python SPIR-V generator pre-run). | PASS |

## Commands and results

| Run | Command filter | Cases | Result |
|---|---|---|---|
| All GPU-filtered fixtures | `gpu` | 49 selected | 49 passed, 0 failed, 0 skipped |
| CPU positive GPU tests | `positive/gpu_` | 17 selected | 17 passed, 0 failed, 0 skipped |
| CPU GPU project fixtures | `projects/(gpu_asset_mesh_material|gpu_asset_pipeline|gpu_pipeline_compute|gpu_shader_hot_reload|gpu_shader_reflection|gpu_shader_tooling)` | 6 selected | 6 passed, 0 failed, 0 skipped |
| Hardware GPU fixtures | `projects/(gpu_vulkan_|gpu_win32_)` | 26 selected | 26 passed, 0 failed, 0 skipped |

The full run was executed immediately before writing this page:

```
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "gpu" --timeout 300
```

Result: `runner_exit=0`, `Total: 49 | Passed: 49 | Failed: 0 | Skipped: 0`.

SPIR-V fixture inputs are generated by each fixture's own pure-Python builder
(`make_spirv.py` / `build_shaders.py` via `pre_run`) into an ignored
`assets/spv/` directory; no `glslc`/`glslangValidator` is required. Two fixture
assets (`positive/gpu_material_basics`, `positive/gpu_shader_dependency`) are
committed 180-byte SPIR-V modules.

## Not validated in this environment

| Area | Status | Detail |
|---|---|---|
| Vulkan validation layers | Not run | No Vulkan SDK or layers installed; the backend and fixtures never claim layer-clean validation. |
| Software rasterizer / software Vulkan ICD | Not run | No software ICD installed; "software-tested" here means CPU-only policy modules built and run without Vulkan, not a software Vulkan implementation. |
| Device loss / swapchain loss / OOM recovery | Not fault-injected | `VK_ERROR_DEVICE_LOST` flagging and `GPU_SWAPCHAIN_LOST` transitions exist in code and policy tests, but no hardware fault was injected. |
| Native Linux x86_64 | Not validated | No Linux host/toolchain was available; builds on Linux are expected to compile the CPU-only modules, but this was not executed here and is not claimed. |
| `localhost`/X11/Wayland/macOS presentation | Not implemented | Only `VK_KHR_win32_surface` is implemented. |
| MSAA resolve with MRT, MSAA swapchain/offscreen without resolve, per-attachment clear colors, tessellation/geometry/mesh shaders, dynamic rendering, secondary command buffers, descriptor sets > 0, multiple simultaneous swapchains | Unsupported by design | Rejected with specific codes or documented gaps; see [gpu-limitations.md](gpu-limitations.md). |

## Run notes

- The complete 49-case run above was executed in the same validation cycle as
  this page; every case passed with `Skipped: 0`.
- Fixture output includes pre-existing `warning[NRQ4001]` module-qualification
  warnings from `lib/gpu/gpu_vulkan.nrqba`; these are compiler warnings, not
  test failures, and are filtered from expected stdout comparisons.
- The Win32 fixtures require a desktop session where a native window can be
  created; they are tagged `platforms: ["win32"]` and are skipped on other
  platforms by the runner rather than reported as failures or passes.
- `examples/*` under the repository root were run individually (see
  [gpu-examples.md](gpu-examples.md)); they are separate from the 49 test
  cases above.
