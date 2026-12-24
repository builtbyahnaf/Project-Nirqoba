# GPU Resource & Rendering Architecture

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** introduced in `1.117-beta`. The backend-independent layers are
validated on Windows x64 by CPU-only fixtures; the Vulkan backend is validated
on Windows x64 against a real Intel Iris Xe device (see
[gpu-validation-matrix.md](gpu-validation-matrix.md)). Native Linux x86_64
validation was not run for this milestone, and no Vulkan SDK, validation layers,
or GLSL compiler were installed in the validation environment. See
[gpu-limitations.md](gpu-limitations.md) and `TODO.md` for what is not claimed.

This document explains how Nirqoba's GPU foundation is organised: which modules
exist under `lib/gpu/`, what each one owns, how they depend on each other, how
the Vulkan backend is isolated, and which decisions shape the rest of the
guides in this series.

## Goals

The `1.117-beta` milestone builds a GPU foundation that is:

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

## Layer map

| Module | Lines | Responsibility | Depends on a backend? |
|---|---:|---|---|
| `lib/gpu/gpu_types.nrqba` | 350 | Handles, status codes, kinds, states, usage/format/layout/stage/access/shader/descriptor/queue vocabulary, descriptor structs, validation helpers, Vulkan value translation | No |
| `lib/gpu/gpu_resource.nrqba` | 626 | `ResourceRegistry`: generation-tagged slots, lifecycle states, dependencies, in-flight serials, retirement, reclamation, shutdown, leak counters | No |
| `lib/gpu/gpu_descriptor.nrqba` | 699 | `DescriptorLayout`, `DescriptorPool`, binding declarations, FNV-1a layout signatures, set allocation batching, write validation shared by every backend | No |
| `lib/gpu/gpu_sync.nrqba` | 943 | Hazard vocabulary, barrier shape/redundancy/coverage checks, `SyncTracker`, `SyncTimeline` | No |
| `lib/gpu/gpu_graph.nrqba` | 1203 | `RenderGraph`, dependency inference, deterministic topological order, barrier planning, lifetimes, transient aliasing, diagnostics | No (uses `SyncTracker`) |
| `lib/gpu/gpu_asset.nrqba` | 2282 | `AssetRegistry` (image/mesh/material metadata), OBJ and `.nrmat` parsers, `UploadQueue` | No (uses `gpu_sync`) |
| `lib/gpu/gpu_shader.nrqba` | 2142 | SPIR-V validation and reflection, `ShaderModule`, `ShaderCache`, optional GLSL toolchain wrapper | No (probes external tools only when asked) |
| `lib/gpu/gpu_vulkan.nrqba` | 5207 | Headless Vulkan instance/device, queues, command rings, timeline, native resources, transfer, descriptors, compute pipelines and dispatch | Yes (Vulkan) |
| `lib/gpu/gpu.nrqba` | 24 | Documentation facade for the `gpu` package | No |
| `lib/gpu/Nirqoba.toml` | — | Package manifest (`gpu` 1.117.0) | — |

Line counts are from the `1.117-beta` tree and are given only to convey relative
size.

## Dependency direction

```
                     gpu_types  (vocabulary + value translation)
                    /    |    \        \
        gpu_resource  gpu_sync  gpu_descriptor
             |          |  \          |
        gpu_descriptor  |   gpu_graph |
             \          |      |      /
              \      gpu_asset    /
               \        |        /
                ---- gpu_vulkan ----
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
- `gpu_vulkan` is the only module that imports Vulkan bindings; it reuses
  `vulkan_types` from `lib/vulkan/types.nrqba` and the low-level loader from
  `lib/vulkan/vulkan.nrqba`, then adds its own dispatch table for the extended
  entry points it needs.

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
to a different resource. Status codes are stable integers `0..32`; they are
listed in [gpu-diagnostics.md](gpu-diagnostics.md).

Concept types in `gpu_types`:

- **Buffer usage bits** (`GPU_BUFFER_USAGE_*`), **image usage bits**
  (`GPU_IMAGE_USAGE_*`), **formats** (`GPU_FORMAT_*`, seven concrete formats
  plus `UNKNOWN`), **layouts** (`GPU_LAYOUT_*`), **stages** (`GPU_STAGE_*`),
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

## Vulkan backend isolation

`lib/gpu/gpu_vulkan.nrqba` contains everything that names Vulkan:

- A self-contained dispatch table (`GpuVkInstance`, `GpuVkDevice`) for the
  extended entry points the backend needs (buffers, images, views, samplers,
  memory, descriptors, shader modules, pipeline layouts, compute pipelines,
  command pools and buffers, semaphores, fences). Its function-pointer types are
  prefixed (`GpuPFN_*`) so they never collide with loader aliases.
- Headless instance bootstrap, physical-device selection (discrete GPU
  preferred, else device 0), one queue per available class (graphics, compute,
  transfer), per-queue command pools with 4-deep command-buffer rings, and one
  internal timeline semaphore.
- Native creation and destruction for buffers, images, image views, samplers,
  descriptor layouts/pools/sets, shader modules, and compute pipelines, all
  recorded in one `ResourceRegistry` with slots holding both public metadata
  and native handles.
- Upload/readback through host-coherent staging buffers executed on the
  transfer queue, barrier application (including queue-ownership transfers and
  layout overlays), compute dispatch, and ordered shutdown.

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
- Layout signatures, reflection hashes, plan signatures, asset hashes, and
  cache keys use 64-bit FNV-1a over explicitly ordered bytes/words, never over
  struct padding.
- `RenderGraph` picks the lowest ready pass id in Kahn's algorithm, so a graph
  always produces the same order, barrier list, and signature.

## Build and package integration

- `lib/gpu` is on the compiler's default module search path, so
  `import gpu_types;` and friends resolve without extra flags.
- `lib/gpu/Nirqoba.toml` declares the `gpu` package (`gpu` version `1.117.0`),
  its facade module `gpu.nrqba`, dependencies on `vulkan` (`../vulkan`) and
  `image` (`../std/image`), and `link_libs = ["vulkan-1", "nirqoba_image"]`.
- The low-level Vulkan vocabulary lives in `lib/vulkan/types.nrqba`, extended in
  this release with the aliases, constants, and structs the backend needs.
- `CMakeLists.txt` carries the release label `1.117-beta`.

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
| GPU fixture result | 5 of 5 passed (`requires_vulkan`) |
| CPU-only GPU fixtures | 8 of 8 passed |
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
- [gpu-examples.md](gpu-examples.md)
- [gpu-validation-matrix.md](gpu-validation-matrix.md)
- [gpu-diagnostics.md](gpu-diagnostics.md)
- [gpu-limitations.md](gpu-limitations.md)
