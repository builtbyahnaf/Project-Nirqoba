# GPU Resource & Rendering Architecture

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** introduced in `1.117-beta` (resource/descriptor/sync/graph/shader
foundation and compute backend) and extended in `1.125-beta` (command
recording, graphics pipelines, render passes, offscreen and swapchain
presentation, multi-frame orchestration). The backend-independent layers are
validated on Windows x64 by CPU-only fixtures; the Vulkan backend is validated
on Windows x64 against a real Intel Iris Xe device. Native Linux x86_64
validation was not run, and no Vulkan SDK, validation layers, or GLSL compiler
were installed in the validation environment. See
[gpu-validation-matrix.md](gpu-validation-matrix.md),
[gpu-limitations.md](gpu-limitations.md), and `TODO.md` for what is not
claimed.

This document explains how Nirqoba's GPU foundation is organised: which modules
exist under `lib/gpu/`, what each one owns, how they depend on each other, how
the Vulkan backend is isolated, and which decisions shape the rest of the
guides in this series.

## Goals

The `1.117-beta` and `1.125-beta` milestones build a GPU layer that is:

- **Backend-independent in its public surface.** Handles, descriptors, resource
  metadata, synchronization planning, the render graph, asset metadata, and
  shader reflection never name a Vulkan type. Only `gpu_vulkan.nrqba` does.
- **Explicit about lifetime.** Every GPU object is addressed by a
  generation-tagged `GpuHandle` owned by a registry. Release, retirement,
  in-flight work, and shutdown are validated instead of assumed.
- **Deterministic.** Validation, graph ordering, hazard classification, barrier
  planning, layout signatures, reflection hashes, and cache keys are pure
  functions of declared inputs. The CPU-only layers run without a GPU.
- **Correctness first.** Synchronization or descriptor mistakes are rejected
  with a specific status code rather than silently accepted or downgraded.
- **Reusable by future backends.** The pure layers describe what a backend must
  do; `gpu_vulkan.nrqba` is one implementation of that contract, not a
  privileged part of the vocabulary.
- **Execution without hidden work.** Command lists record backend-independent
  operations into fixed-capacity buffers with no allocation during playback;
  graphics pipelines, render passes, swapchains, and frames are validated
  before submission and failures leave a diagnosable, recoverable state.
- **Presentation through the existing window layer.** Surfaces and swapchains
  are owned by `lib/gpu`; the Win32 bridge adapts the existing
  `win32.NativeWindow` instead of introducing a competing window framework.

## Layer map

| Module | Lines | Responsibility | Depends on a backend? |
|---|---:|---|---|
| `lib/gpu/gpu_types.nrqba` | 381 | Handles, status codes `0..44`, kinds `1..18`, states, usage/format/layout/stage/access/shader/descriptor/queue vocabulary, descriptor structs, validation helpers, Vulkan value translation | No |
| `lib/gpu/gpu_resource.nrqba` | 626 | `ResourceRegistry`: generation-tagged slots, lifecycle states, dependencies, in-flight serials, retirement, reclamation, shutdown, leak counters | No |
| `lib/gpu/gpu_descriptor.nrqba` | 699 | `DescriptorLayout`, `DescriptorPool`, binding declarations, FNV-1a layout signatures, set allocation batching, write validation shared by every backend | No |
| `lib/gpu/gpu_sync.nrqba` | 943 | Hazard vocabulary, barrier shape/redundancy/coverage checks, `SyncTracker`, `SyncTimeline` | No |
| `lib/gpu/gpu_graph.nrqba` | 1203 | `RenderGraph`, dependency inference, deterministic topological order, barrier planning, lifetimes, transient aliasing, diagnostics | No (uses `SyncTracker`) |
| `lib/gpu/gpu_asset.nrqba` | 2282 | `AssetRegistry` (image/mesh/material metadata), OBJ and `.nrmat` parsers, `UploadQueue` | No (uses `gpu_sync`) |
| `lib/gpu/gpu_shader.nrqba` | 2142 | SPIR-V validation and reflection, `ShaderModule`, `ShaderCache`, optional GLSL toolchain wrapper | No (probes external tools only when asked) |
| `lib/gpu/gpu_command.nrqba` | 791 | `CommandList` recording into a fixed-capacity op/payload buffer, state machine (`NEW`/`RECORDING`/`READY`/`SUBMITTED`/`COMPLETE`/`INVALID`), record-time sequence validation, `CommandDiagnostic`, payload access | No |
| `lib/gpu/gpu_pipeline.nrqba` | 779 | `GraphicsPipelineDesc`, vertex bindings/attributes, `RenderTargetLayout`, topology/cull/blend/depth vocabulary, descriptor helpers and validation, `GraphicsPipelineCache` (round-robin eviction, layout invalidation) | No |
| `lib/gpu/gpu_presentation.nrqba` | 515 | `SurfaceCaps`, `SwapchainConfig`, format/present-mode/extent selection, `PresentationState` (acquire/present/resize/minimize/out-of-date tracking) | No |
| `lib/gpu/gpu_frame.nrqba` | 537 | `FrameScheduler` (slots, frames in flight, per-slot state, abort/resize/wait bookkeeping), `FrameResources` (per-slot resource and framelocal tracking) | No |
| `lib/gpu/gpu_win32.nrqba` | 34 | Adapts `win32.NativeWindow` into a `VulkanGpu` surface through the existing window layer (projects also depend on `win32`) | Yes (win32 + Vulkan) |
| `lib/gpu/gpu_vulkan.nrqba` | 10034 | Vulkan instance/device bootstrap with optional surface/swapchain extensions, queues, command rings, timeline, native resources, transfer, descriptors, compute and graphics pipelines, render-pass cache, command-list playback, swapchain/surface management, frame lifecycle and presentation | Yes (Vulkan) |
| `lib/gpu/gpu.nrqba` | 7 | Documentation facade for the `gpu` package | No |
| `lib/gpu/Nirqoba.toml` | — | Package manifest (`gpu` 1.125.0) | — |

Line counts are from the `1.125-beta` tree and are given only to convey relative
size. `gpu_win32` is an optional module inside the package; its `win32` imports
only resolve for projects that also depend on the `win32` package.

## Dependency direction

```
                     gpu_types  (vocabulary + value translation)
                    /    |    \        \          \
        gpu_resource  gpu_sync  gpu_descriptor  gpu_command  gpu_presentation
             |          |  \          |             |
        gpu_descriptor  |   gpu_graph |         gpu_pipeline
             \          |      |      /             |
              \      gpu_asset    /               gpu_frame
               \        |        /                   |
                ---- gpu_vulkan  <------------------+
                        |
                    gpu_win32  (also imports win32)
```

Concretely:

- `gpu_types` imports nothing from the GPU layer.
- `gpu_resource`, `gpu_sync`, and `gpu_descriptor` depend only on `gpu_types`
  (plus `result` and `memory` from the standard library).
- `gpu_descriptor` adds `validate_descriptor_write`, which takes a
  `ResourceRegistry` and is shared by the CPU pool and the Vulkan backend.
- `gpu_graph` builds on `gpu_sync` (`SyncTracker`, `SyncBarrier`, stage/access
  helpers) and `gpu_types`.
- `gpu_asset` builds on `gpu_sync` (first-use transitions for staged uploads)
  and reads image files through the standard-library `image` package.
- `gpu_shader` is deliberately standalone: it needs `gpu_descriptor` only for
  `ShaderModule.validate_layout`.
- `gpu_command` records operations using only `gpu_types` (handles, viewport
  and barrier values, `GPU_ERR_COMMAND_*`) and has no Vulkan dependency.
- `gpu_pipeline` depends on `gpu_types` for pipeline and render-target
  descriptions, validation, and the CPU pipeline cache.
- `gpu_presentation` and `gpu_frame` depend only on `gpu_types`; they model
  swapchain policy, frames in flight, and per-slot resources without touching a
  surface or queue.
- `gpu_vulkan` is the only module that imports Vulkan bindings; it reuses
  `vulkan_types` from `lib/vulkan/types.nrqba` and the low-level loader from
  `lib/vulkan/vulkan.nrqba`, then adds its own dispatch table for the extended
  entry points it needs (now including surface/swapchain, render pass,
  framebuffer, graphics pipeline, and draw commands).
- `gpu_win32` imports `gpu_vulkan` and the existing `win32` package to bridge a
  `win32.NativeWindow` into a surface; it is the only GPU module that touches a
  windowing API.

The existing `vulkan.VulkanInstance` and `vulkan.VulkanDevice` classes were left
unchanged: their layouts are constructed explicitly by existing fixtures and
their `is_complete()` checks expect the original pointers. The GPU backend
bootstraps its own instance and device through `vkGetInstanceProcAddr` and
`vkGetDeviceProcAddr`, so it does not need the surface/swapchain entry points
the legacy wrapper requires.

## Shared vocabulary (`gpu_types`)

`GpuHandle` is a `{ index, generation }` pair. Index `0` is the null handle.
The generation advances whenever a slot is reused, which lets the registry tell
a repeated release of the same handle apart from a handle whose slot now belongs
to a different resource. Status codes are stable integers `0..44`: the
`1.117-beta` vocabulary `0..32` plus execution/presentation codes `33..44`
(`GPU_ERR_COMMAND_STATE` through `GPU_ERR_SWAPCHAIN_MINIMIZED`). They are
listed in [gpu-diagnostics.md](gpu-diagnostics.md).

Concept types in `gpu_types`:

- **Buffer usage bits** (`GPU_BUFFER_USAGE_*`), **image usage bits**
  (`GPU_IMAGE_USAGE_*`), **formats** (`GPU_FORMAT_*`, ten concrete formats
  including `RGBA8`/`BGRA8` UNORM/SRGB, `R32`/`RG32`/`RGB32`/`RGBA32` float,
  `R32_UINT`, and `D32_SFLOAT`, plus `UNKNOWN`), **layouts** (`GPU_LAYOUT_*`),
  **stages** (`GPU_STAGE_*`),
  **access bits** (`GPU_ACCESS_*`), **shader stages** (`GPU_SHADER_*`),
  **descriptor kinds** (`GPU_DESCRIPTOR_*`), **queue classes**
  (`GPU_QUEUE_*`), **memory hints** (`GPU_MEMORY_*`), and **sampler filter /
  address modes** (`GPU_FILTER_*`, `GPU_ADDRESS_*`).
- Descriptor structs: `BufferDesc`, `ImageDesc`, `SamplerDesc`, `ViewportDesc`.
- Validation helpers: `buffer_desc_valid`, `image_desc_valid`,
  `format_byte_size`, `format_is_depth`, `format_is_color_target`,
  `format_is_storage_capable`, `format_is_srgb`, `image_format_supports_usage`,
  `image_byte_size`, and `handle_null`/`handle_is_null`/`handle_equal`.
- Backend value translation: `format_to_vulkan`, `buffer_usage_to_vulkan`,
  `image_usage_to_vulkan`, `layout_to_vulkan`. These are plain numeric mappings
  and do not reference any Vulkan type.

Only `GPU_FORMAT_R32_UINT`, `GPU_FORMAT_R32_SFLOAT`, and
`GPU_FORMAT_RGBA32_SFLOAT` are storage-capable, and depth formats accept only
sampled, depth-attachment, and transfer usage. These constraints are enforced in
the descriptor layer and in render-graph access validation.

## Ownership and lifetime model

`ResourceRegistry` owns only CPU metadata per slot:

```
UNUSED -> READY -> IN_USE -> READY
                  READY / IN_USE -> RETIRED -> FREED (generation advances on reuse)
                  READY -> FREED (direct release when drained)
```

- A backend stores its native handle as an opaque 64-bit token through
  `set_native` and never interprets it in the registry.
- At most one direct dependency per resource; chains are walked so a dependency
  cycle is rejected before it is recorded, and any live dependent blocks
  release/retire with `GPU_ERR_DEPENDENCY`.
- In-flight work is tracked per resource as the highest submitted serial.
  `release` refuses while work is outstanding (`GPU_ERR_IN_FLIGHT`); `retire`
  records a retirement serial and waits for `reclaim(completed_serial)` to free
  the slot.
- A retired handle stays valid (status `RETIRED`) until reclaimed, so a second
  release is diagnosed as `GPU_ERR_DOUBLE_RELEASE`, and a slot freed by
  reclamation reports `GPU_ERR_USE_AFTER_RELEASE` until it is reused, after
  which the old handle reports `GPU_ERR_STALE_HANDLE`.
- `shutdown()` drops every live and retired slot and returns the count; a
  second call returns `0`.

The full transition table, status codes, and examples live in
[gpu-ownership-and-lifetime.md](gpu-ownership-and-lifetime.md).

## Synchronization and render-graph planning

`gpu_sync` keeps two pure components:

- `SyncTracker` remembers the last write/read stage, access, queue, layout, and
  step for one handle and turns the next `AccessDesc` into a `SyncTransition`
  with a hazard classification (`NONE`, `RAW`, `WAR`, `WAW`, `LAYOUT`, `QUEUE`,
  `INITIAL`) and an optional `SyncBarrier`. `validate_sequence` checks a
  caller-supplied barrier against the same expectation without mutating state.
- `SyncTimeline` tracks per-queue `submitted` / `completed` values so callers
  can poll, bookkeep waits, and validate cross-queue dependencies without
  sleeping inside the library.

`gpu_graph` replays a graph's accesses in execution order through a
`SyncTracker`, so the barriers a `RenderGraphPlan` carries are produced by the
same rules a manual caller would get. Graph compilation is pure CPU work; a
backend applies the resulting barriers through `apply_render_graph_plan`.

Details: [gpu-render-graph.md](gpu-render-graph.md),
[gpu-synchronization.md](gpu-synchronization.md), and
[gpu-queues-and-timelines.md](gpu-queues-and-timelines.md).

## Asset and shader layers stay outside the runtime

- **Assets.** `AssetRegistry` stores source metadata (kind, hashed key, byte
  size, FNV-1a content digest) separately from runtime metadata (decoded
  pixel layout, mesh layout, material parameters). Source bytes are not kept.
  GPU resource ownership remains in `ResourceRegistry`; `UploadQueue` stages
  jobs that refer to caller-owned `GpuHandle`s, plans their first-use barrier,
  and tracks staged/submitted/completed/failed/cancelled state against a
  timeline value.
- **Shaders.** `gpu_shader` parses and validates SPIR-V, reflects entry
  points, descriptor bindings, stage I/O, and push-constant blocks, checks
  reflected bindings against a `DescriptorLayout`, computes deterministic cache
  keys, and wraps `glslc` / `glslangValidator` only when the caller asks. No
  SPIR-V parser path requires an external tool, and no GLSL compilation is
  claimed when no tool is installed.

Details: [gpu-assets.md](gpu-assets.md) and [gpu-shaders.md](gpu-shaders.md).

## Execution and presentation layer (`1.125-beta`)

On top of the foundation the `1.125-beta` milestone adds four CPU-side policy
modules and the matching Vulkan implementation:

- **Command recording (`gpu_command`).** `CommandList.create(capacity)` owns a
  fixed-capacity op array and a byte payload buffer. Recording calls encode
  begin/end pass (swapchain or offscreen, with optional color/depth clear),
  graphics/compute pipeline bind, descriptor-set bind, push constants,
  viewport, scissor, vertex/index buffer bind, draw, draw-indexed, dispatch,
  buffer/image copies, and barriers. Record-time validation enforces pass and
  pipeline state, supported ranges, and payload limits; the first failure
  records a `CommandDiagnostic` (`code`, `state`, `op_count`, `error_op`,
  `operation`) and leaves the list `RECORDING` until the caller calls
  `invalidate(code)` or `reset()`. Lists move
  `NEW -> RECORDING -> READY -> SUBMITTED -> COMPLETE`, with `reset()` allowed
  from `COMPLETE`/`INVALID` (or after explicit `invalidate`).
- **Graphics pipelines (`gpu_pipeline`).** `GraphicsPipelineDesc` describes
  vertex shader/fragment shader/descriptor layout, vertex bindings (4) and
  attributes (8), input topology, cull mode, front face, polygon mode, depth
  test/write and compare, blend mode, and a `RenderTargetLayout` of up to four
  color targets and an optional depth target, with samples. Validation rejects
  unsupported formats, mismatched counts, and `samples != 1` with specific
  codes. `GraphicsPipelineCache` keys validated descriptions, counts hits,
  misses, inserts, evictions, and invalidations, and is informed by the backend
  when a pipeline or descriptor layout is released.
- **Presentation policy (`gpu_presentation`).** `SurfaceCaps` captures surface
  formats, present modes, extent bounds, and image-count bounds.
  `preferred_surface_format`, `select_surface_format`, `resolve_present_mode`,
  `resolve_extent`, and `resolve_swapchain_config` make deterministic choices.
  `PresentationState` tracks acquired/presented/resized/minimized/out-of-date
  state and counters without calling Vulkan.
- **Frame orchestration (`gpu_frame`).** `FrameScheduler` owns up to
  `GPU_FRAME_MAX_IN_FLIGHT` (4) slots with configurable frames in flight
  (default 2), validates begin/end/present/abort/wait/resize transitions, and
  keeps counters and diagnostics. `FrameResources` tracks the handles bound to
  each slot as per-frame resources or framelocals so they can be released when
  the slot is reclaimed.

The Vulkan backend implements the execution side: `create_graphics_pipeline`
(cached, with native render pass and pipeline layout), `execute_command_list`
(validated playback with layout overlays and per-frame touched-resource
tracking), `create_win32_surface`/`create_swapchain`/`swapchain_recreate`/
`swapchain_resize` (surface/swapchain lifecycle), `begin_frame`/`end_frame`/
`abort_frame`/`present_frame`/`wait_slot`/`wait_all_frames`/`request_resize`/
`set_frames_in_flight` (frame lifecycle with acquire, submit, present, fence
waits, and resize-aware recreation), and `bind_frame_resource`/
`bind_frame_local` (per-frame resource registration). `gpu_win32` bridges
`win32.NativeWindow` into this path. See
[gpu-execution-and-presentation.md](gpu-execution-and-presentation.md).

## Vulkan backend isolation

`lib/gpu/gpu_vulkan.nrqba` contains everything that names Vulkan:

- A self-contained dispatch table (`GpuVkInstance`, `GpuVkDevice`) for the
  extended entry points the backend needs (buffers, images, views, samplers,
  memory, descriptors, shader modules, pipeline layouts, compute and graphics
  pipelines, command pools and buffers, semaphores, fences, surfaces,
  swapchains, render passes, framebuffers, and draw/render-pass commands). Its
  function-pointer types are prefixed (`GpuPFN_*`) so they never collide with
  loader aliases.
- Instance/device bootstrap that negotiates `VK_KHR_surface` + platform surface
  extension (currently `VK_KHR_win32_surface`) and `VK_KHR_swapchain` when
  available, and falls back to a headless core-only instance/device otherwise.
  `supports_presentation()` reports whether the surface path is usable.
- Physical-device selection (discrete GPU preferred, else device 0), one queue
  per available class (graphics, compute, transfer), per-queue command pools
  with 4-deep command-buffer rings, and one internal timeline semaphore.
  Separate per-frame command buffers, fences, and acquire semaphores
  (`GPU_FRAME_MAX_IN_FLIGHT = 4` slots) drive the frame lifecycle.
- Native creation and destruction for buffers, images, image views, samplers,
  descriptor layouts/pools/sets, shader modules, compute and graphics
  pipelines, surfaces, swapchains, cached render passes, temporary offscreen
  framebuffers, all recorded in one `ResourceRegistry` with slots holding both
  public metadata and native handles.
- Upload/readback through host-coherent staging buffers executed on the
  transfer queue, barrier application (including queue-ownership transfers and
  layout overlays), compute dispatch, graphics command-list playback, and
  ordered shutdown.

The backend surface and its constraints are described in
[gpu-backends.md](gpu-backends.md).

## Determinism and allocation model

- All long-lived state lives in caller-owned objects with explicit capacities
  (`ResourceRegistry.create(capacity)`, `DescriptorPool.create(layout, max_sets)`,
  `RenderGraph.create(...)`, `AssetRegistry.create(capacity)`, etc.). Capacity
  bounds are validated and return `GPU_ERR_INVALID_ARGUMENT` or
  `GPU_ERR_CAPACITY` rather than growing implicitly.
- Operation-time scratch memory is allocated per call (for example barrier
  overlays or barrier copies) and freed before returning; graph barriers and
  plan arrays are owned by the plan.
- Command recording (`CommandList`) allocates one op array and one payload
  array at creation; every `record` call writes into them, and playback
  (`execute_command_list`) performs no allocation on the recording path. The
  only per-pass allocation during playback is the temporary framebuffer
  attachment array for offscreen passes (`create_temp_framebuffer`), bounded by
  `VULKAN_GPU_MAX_TEMP_FBS = 16` per frame slot.
- Frame, pipeline-cache, render-pass-cache, touched-resource, and swapchain
  arrays have fixed compile-time capacities (`32` frame resources per slot,
  `128` pipeline cache entries, `64` cached render passes, `128` touched
  handles per slot, `16` swapchain images, `4` frames in flight).
- Layout signatures, reflection hashes, plan signatures, asset hashes, and
  cache keys use 64-bit FNV-1a over explicitly ordered bytes/words, never over
  struct padding.
- `RenderGraph` picks the lowest ready pass id in Kahn's algorithm, so a graph
  always produces the same order, barrier list, and signature.

## Build and package integration

- `lib/gpu` is on the compiler's default module search path, so
  `import gpu_types;` and friends resolve without extra flags.
- `lib/gpu/Nirqoba.toml` declares the `gpu` package (`gpu` version `1.125.0`),
  its facade module `gpu.nrqba`, dependencies on `vulkan` (`../vulkan`) and
  `image` (`../std/image`), and `link_libs = ["vulkan-1", "nirqoba_image"]`.
  Projects that use `gpu_win32` must also depend on the `win32` package.
- The low-level Vulkan vocabulary lives in `lib/vulkan/types.nrqba`, extended in
  these releases with the aliases, constants, and structs the backend needs
  (surface/swapchain, render pass, framebuffer, graphics pipeline, and draw
  command structs). `lib/vulkan/swapchain.nrqba` and `lib/vulkan/pipeline.nrqba`
  remain the legacy modules used by older fixtures; the supported presentation
  and graphics path for new code is `lib/gpu`.
- `CMakeLists.txt` carries the release label `1.125-beta`.

## Validation environment

| Item | Value |
|---|---|
| Platform | Windows x64 (MSVC developer build, `build/msvc-dev/bin/nirqoba.exe`) |
| Loader | Vulkan Loader `1.4.313.0` (system `vulkan-1.dll`) |
| GPU | Intel(R) Iris(R) Xe Graphics (integrated) |
| Vendor / device id | `0x8086` / `0x46a8` |
| Device API version word | `4211011` |
| Driver version word | `1661872` |
| Vulkan SDK / validation layers | Not installed |
| `glslc` / `glslangValidator` | Not installed (`VULKAN_SDK` unset) |
| Hardware GPU fixtures | 16 of 16 `requires_vulkan` fixtures passed (13 `gpu_vulkan_*`, 3 `gpu_win32_*`) — see the validation matrix |
| CPU-only GPU fixtures | 14 of 14 passed (11 `positive/gpu_*`, 3 CPU project fixtures) |
| Software rasterizer supplement | Not used; no software Vulkan ICD was installed in the validation environment |
| Compile-time/CPU policy tests | Used to validate all backend-independent modules without a GPU |
| `spirv-val` / `spirv-as` / `spirv-dis` | Available only in a local toolchain directory (`D:\Victim of space issue\App setups\msys64\ucrt64\bin\`); the fixture SPIR-V was checked with `spirv-val`, but fixtures do not depend on it |
| Native Linux x86_64 | Not validated for this milestone |

The exact fixture inventory and what each one covers are in
[gpu-validation-matrix.md](gpu-validation-matrix.md).

## Related guides

- [gpu-backends.md](gpu-backends.md)
- [gpu-ownership-and-lifetime.md](gpu-ownership-and-lifetime.md)
- [gpu-resources-and-descriptors.md](gpu-resources-and-descriptors.md)
- [gpu-render-graph.md](gpu-render-graph.md)
- [gpu-synchronization.md](gpu-synchronization.md)
- [gpu-queues-and-timelines.md](gpu-queues-and-timelines.md)
- [gpu-assets.md](gpu-assets.md)
- [gpu-shaders.md](gpu-shaders.md)
- [gpu-stdlib.md](gpu-stdlib.md)
- [gpu-execution-and-presentation.md](gpu-execution-and-presentation.md)
- [gpu-examples.md](gpu-examples.md)
- [gpu-validation-matrix.md](gpu-validation-matrix.md)
- [gpu-diagnostics.md](gpu-diagnostics.md)
- [gpu-limitations.md](gpu-limitations.md)
