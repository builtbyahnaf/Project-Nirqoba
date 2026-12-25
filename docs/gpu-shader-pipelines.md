# GPU Shaders and Pipeline Caching (`1.129-beta`)

This guide covers the shader and pipeline work added in `1.129-beta`:
reflection of compute workgroups and specialization constants, vertex/fragment
interface validation, compute pipeline descriptions and the compute pipeline
cache, shader-aware cache invalidation, shader dependency tracking, and the
hot-reload foundations built on them. All of this is pure CPU work in
`lib/gpu/gpu_shader.nrqba` and `lib/gpu/gpu_pipeline.nrqba` unless noted; it is
used by the Vulkan backend at pipeline creation and resource release.

## Shader reflection additions

`ShaderModule` (from `parse_spirv_words`/file loaders) now reflects and
validates more compute metadata:

- `ShaderWorkgroupSize { x, y, z }` via `workgroup_size()` and
  `has_workgroup_size()`. `validate_workgroup(&limits)` checks the reflected
  `LocalSize` against `GpuDeviceLimits`: zero axes produce
  `GPU_ERR_SHADER_FORMAT`, sizes beyond the device limits produce
  `GPU_ERR_DEVICE_LIMIT` (`45`). Modules without a reflected `LocalSize` pass.
- `ShaderSpecConstantInfo` via `spec_constant_count()`,
  `spec_constant_at(index)`, `find_spec_constant(spec_id)`.
  `ShaderSpecOverride { spec_id, value }` carries an override value
  (`SHADER_SPEC_SCALAR`/`SHADER_SPEC_BOOL` kinds).
  - `validate_spec_constants()` rejects duplicate `SpecId` decorations with
    `GPU_ERR_SPECIALIZATION` (`48`, detail 1).
  - `validate_spec_overrides(&overrides)` rejects overrides that name an
    unknown constant (detail 2) or repeat an id (detail 3), both with
    `GPU_ERR_SPECIALIZATION` (`48`).
  - `spec_constant_signature()` returns a 64-bit signature over the reflected
    constants for cache keys.
- Interface validation:
  `validate_shader_interface(&vertex, &fragment) -> Result<bool, ShaderDiagnostic>`
  checks that every non-builtin vertex output with a `Location` is consumed by
  a fragment input at the same location with the same component count. Unused
  fragment inputs are allowed. Errors use `GPU_ERR_SHADER_INTERFACE` (`49`)
  with detail codes: 1 missing fragment input, 2 component count mismatch,
  3 no vertex entry point, 4 no fragment entry point.

Existing reflection (`binding_count`, `binding_at`, `io_count`, `io_at`,
`has_push_constant`, `push_constant_size`, `validate_layout`,
`validate_entry`, `words_hash`) is unchanged. `gpu_material` builds on it:
`validate_material_shaders` runs `validate_shader_interface` and then compares
reflected bindings with the descriptor layout.

## Pipeline descriptions and caches

`GraphicsPipelineDesc` gained per-target blend, stencil and primitive-restart
fields (see [gpu-advanced-rendering.md](gpu-advanced-rendering.md)).
`ComputePipelineDesc` is new (see [gpu-compute.md](gpu-compute.md)).
`pipeline_desc_*` and `compute_pipeline_desc_*` fingerprints and equality
include every field, including the 16 specialization overrides.

Both caches share the same shape:

| API | `GraphicsPipelineCache` | `ComputePipelineCache` |
|---|---|---|
| `create(capacity)` | Capacity `1..1024` | Capacity `1..1024` |
| `insert(desc, pipeline, layout)` | Validates the description and stores/replaces | Same for `ComputePipelineDesc` |
| `lookup(desc)` / `contains(desc)` | FNV-1a fingerprint + full equality | Same |
| `invalidate_pipeline(handle)` | Drops entries using that pipeline | Same |
| `invalidate_layout(handle)` | Drops entries using that layout | Same |
| `invalidate_shader(handle)` | Drops entries whose vertex or fragment shader is that handle | Drops entries whose compute shader is that handle |
| `clear()` | Empties the cache | Empties the cache |
| Counters | `entry_count`, `capacity`, `hit_count`, `miss_count`, `insert_count`, `eviction_count`, `invalidation_count` | Same |

The invalidation methods return the number of entries removed; a null handle
returns `1` (`GPU_ERR_INVALID_ARGUMENT`) and changes nothing. `invalidate_shader`
was added in `1.129-beta` to both caches.

Backend integration: when a shader module is released through
`release_resource`, the backend's slot destruction calls
`invalidate_shader(slot.self_handle)` on both the graphics and compute caches
before destroying the native module. Pipeline and layout release paths already
invalidate their caches, and the compute cache is likewise consulted and
populated by `create_compute_pipeline_with_desc`.

The hardware fixture `tests/integration/projects/gpu_vulkan_pipeline_cache`
includes a `shader_invalidation` section that releases a fragment shader handle
and confirms the graphics cache drops its entries and counts the invalidations.

## Shader dependency tracking

`ShaderDependencySet` in `gpu_shader` tracks a shader artifact together with
its include files as one dependency set:

- `ShaderDependencySet.create(capacity)` — capacity `1..64`, else
  `GPU_ERR_INVALID_ARGUMENT`.
- `add_file(path) -> Result<int, int>` — registers a file path and returns its
  index. Repeated paths (same hash and length) return the existing index
  without duplicating. Empty paths return `GPU_ERR_INVALID_ARGUMENT`; a full
  set returns `GPU_ERR_CAPACITY` (`24`). Files are not read at registration.
- `poll() -> ShaderDependencyStatus` re-reads every registered file and
  combines their content digests with `shader_dependency_digest`. Status fields:
  `io_ok`, `changed`, `io_error`, `failed_index`, `changed_index`,
  `file_count`, `total_bytes`, `digest`, `baseline_digest`, `revision`,
  `change_count`. On any read failure `io_ok` is false, `failed_index` names
  the file, per-file digests and the baseline are left untouched (so a
  transient error is not reported as a change), and `failure_count` advances.
  `changed` is true when no baseline exists yet or the combined digest differs
  from `baseline_digest`; it stays true until `commit()`. `changed_index` is
  the first file whose digest differs from its baseline (or 0 before any
  baseline), `-1` when unchanged.
- `commit() -> int` accepts the last successful poll as the baseline. It
  returns 1 when the combined digest changed (advancing `revision` and
  `change_count`) and 0 otherwise or when there is no successful poll.
- Accessors: `capacity()`, `file_count()`, `baseline_digest()`, `last_digest()`,
  `has_baseline()`, `has_poll()`, `revision()`, `poll_count()`,
  `failure_count()`, `change_count()`, `last_io_error()`, and per-file
  `file_digest(index)`, `file_baseline_digest(index)`,
  `file_byte_size(index)` (out-of-range indices return 0 / `-1`).

`ShaderDependencySet` is the caller-side half of hot reload. A typical loop:

1. Poll the set each frame or when a file notification arrives.
2. If `io_ok && changed`: recompile or reload the SPIR-V, recreate the shader
   module and affected pipelines, re-register materials with the new digest,
   and invalidate stale entries (the caches drop entries for released shader
   handles automatically).
3. Call `commit()` once the new build is accepted, so the next poll reports
   unchanged.

`ShaderHotReloader` (added in `1.129-beta`) handles single-file polling:
`create(path)`, `poll() -> ShaderReloadStatus`, `load()`, `set_enabled`,
`loaded`, `revision`, `loaded_digest`, counters and `last_diagnostic`. Reloading
uses `GPU_ERR_HOT_RELOAD` (`50`): detail 1 when the reloader is disabled, and
detail 2 as a fallback when parsing yields no module; a file read failure maps
to `GPU_ERR_SHADER_IO`. A failed reload keeps the previous loaded digest and
revision and advances the failure counters.

## Shader cache

`ShaderCache` (`ShaderCacheKey`, `ShaderCacheEntry`) is unchanged: keys derive
from source/artifact bytes and options, entries store the reflected module and
digest, insertion is bounded by capacity, and `invalidate`/`contains`/`clear`/
`shutdown` manage entries. `ShaderModule.words_hash()` and the module's
`binding_signature()`/`spec_constant_signature()` remain deterministic FNV-1a
values suitable for cache keys and material shader digests.

## Status codes

| Code | Name | Used for |
|---:|---|---|
| 45 | `GPU_ERR_DEVICE_LIMIT` | Dispatch/workgroup/image dimensions beyond device limits |
| 46 | `GPU_ERR_MATERIAL` | Invalid material description, parameter, variant key |
| 47 | `GPU_ERR_MEMORY_BUDGET` | Defined reservation for caller-side budget rejection; `gpu_memory` planners report `fits`/`over_budget` booleans instead and the backend does not return this code yet |
| 48 | `GPU_ERR_SPECIALIZATION` | Duplicate/unknown/malformed specialization constants and overrides |
| 49 | `GPU_ERR_SHADER_INTERFACE` | Vertex/fragment interface mismatches |
| 50 | `GPU_ERR_HOT_RELOAD` | Reloader state parse failures |

## Fixtures and example

| Case | Coverage |
|---|---|
| `tests/integration/projects/gpu_shader_reflection` (CPU) | Reflection metadata, workgroup size, specialization constants, interface validation details, spv parsing |
| `tests/integration/projects/gpu_shader_hot_reload` (CPU) | `ShaderHotReloader` polling, baseline retention on failure, error codes |
| `tests/integration/projects/gpu_shader_tooling` (CPU) | External tool probing and cache keys without requiring `glslc` |
| `tests/integration/positive/gpu_shader_dependency` (CPU) | `ShaderDependencySet` lifecycle, added dependency, missing file, empty set, and `invalidate_shader` on both pipeline caches |
| `tests/integration/positive/gpu_pipeline_basics`, `positive/gpu_pipeline_cache` (CPU) | New pipeline fields, compute cache and invalidation APIs |
| `tests/integration/projects/gpu_vulkan_pipeline_cache` (hardware) | Graphics pipeline cache behavior plus shader-handle invalidation |
| `tests/integration/projects/gpu_vulkan_compute` (hardware) | Specialization overrides and compute cache counters |
| `examples/gpu_shader_tools` (CPU) | Runnable dependency polling, missing-file handling and cache invalidation |

## Limits and deferred work

- Shader dependencies are polled by the caller; there is no file-watcher
  thread or background reload service.
- The dependency set tracks at most 64 files per set and hashes file contents
  on every poll.
- No automatic include-graph discovery: the caller registers include files.
- No pipeline recompilation is performed by the library; it only invalidates
  caches and reports changes, leaving shader tool invocation, module recreation
  and pipeline rebuilds to the caller.
- The graphics pipeline creation path validates shader-layout bindings at the
  backend; the pure `GraphicsPipelineDesc` validation does not carry shader
  reflection, so callers that want pre-flight checks use `gpu_material`'s
  shader validation helpers or `ShaderModule.validate_layout`.
- `gpu_util`, `gpu_memory` planners and `MaterialLibrary` are not yet wired
  into automatic backend behavior.
