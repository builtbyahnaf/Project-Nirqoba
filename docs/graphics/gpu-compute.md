# GPU Compute

This guide covers the compute pipeline path added in `1.129-beta`:
backend-independent compute pipeline descriptions, reflection-driven validation,
specialization constants, the compute pipeline cache, direct and indirect
dispatch, and the fixture/example coverage for each part.

The pure declarations live in `lib/gpu/gpu_pipeline.nrqba`; execution lives in
`lib/gpu/gpu_vulkan.nrqba`. Compute reuses the existing `ResourceRegistry`,
`DescriptorLayout`, shader reflection (`gpu_shader.ShaderModule`) and command
recording (`gpu_command.CommandList`); no separate compute abstraction was
introduced.

## Describing a compute pipeline

```nq
import gpu_pipeline;

var ComputePipelineDesc desc = compute_pipeline_desc_default(shader, layout);
desc.push_constant_bytes = 16;
let int rc = compute_pipeline_add_spec_override(&desc, 3 as uint32, 64 as uint32);
```

`ComputePipelineDesc` fields:

| Field | Meaning |
|---|---|
| `shader` | Compute shader module handle (`GPU_KIND_SHADER`) |
| `pipeline_layout` | Descriptor/push-constant layout handle |
| `push_constant_bytes` | `0..128` (and `<= limits.push_constant_limit` at creation) |
| `spec_override_count` | Number of specialization constant overrides, at most `GPU_PIPELINE_MAX_SPEC_OVERRIDES` (16) |
| `spec_overrides` | Fixed array of `ShaderSpecOverride { spec_id, value }` |

Helpers:

- `compute_pipeline_desc_default(shader, layout)` — zero push constants, no
  overrides.
- `compute_pipeline_add_spec_override(&desc, spec_id, value)` — appends an
  override; a duplicate `spec_id` returns `GPU_ERR_SPECIALIZATION` (`48`) and
  a full array returns `GPU_ERR_CAPACITY` (`24`), leaving the description
  unchanged.
- `validate_compute_pipeline_desc(desc)` — pure validation: null shader or
  layout handle returns `GPU_ERR_PIPELINE_SHADER` (`37`), push constant bytes
  outside `0..65536` return `GPU_ERR_PIPELINE_STATE` (`35`), more than 16
  overrides or duplicate override ids return `GPU_ERR_SPECIALIZATION` (`48`).
- `validate_compute_pipeline_shader(&meta, entry_name, desc, &limits)` — returns
  `Result<bool, ShaderDiagnostic>`. It validates the descriptor itself, the
  push constant limit, the reflected compute entry point (missing entry or
  non-compute execution model produces `GPU_ERR_PIPELINE_SHADER`), reflected
  push constant block size against the device limit and against
  `desc.push_constant_bytes` (mismatch → `GPU_ERR_INVALID_ARGUMENT`), the
  reflected `LocalSize` against workgroup limits (`GPU_ERR_DEVICE_LIMIT`
  `45`), duplicate specialization ids, and the overrides against the reflected
  specialization constants (`GPU_ERR_SPECIALIZATION`). It does not compare
  descriptor bindings with a layout; that happens at creation.
- `compute_pipeline_desc_fingerprint(desc)` / `compute_pipeline_desc_equal(a, b)`
  — deterministic 64-bit key including shader, layout, push constant bytes and
  every override in order.

## Creating a compute pipeline (Vulkan backend)

Three entry points, all returning `result.Result<GpuHandle, int>`:

1. `create_compute_pipeline(shader_handle, meta, layout_handle, entry_name, push_constant_bytes)` —
   the pre-1.129 signature. Kept compatible: no specification overrides and no
   cache lookup.
2. `create_compute_pipeline_native(shader_handle, meta, layout_handle, entry_name, push_constant_bytes, &overrides)` —
   the low-level builder used by the other two. Accepts a
   `list.List<ShaderSpecOverride>`; more than 16 overrides returns
   `GPU_ERR_SPECIALIZATION`. (It is declared `private` in the `VulkanGpu`
   class; external callers use the two public wrappers below.)
3. `create_compute_pipeline_with_desc(meta, entry_name, desc)` — validates the
   description, consults `ComputePipelineCache`, builds and inserts on a miss.

All paths validate before native creation:

- `meta.words_hash()` must match the digest recorded when `shader_handle` was
  created (otherwise `GPU_ERR_SHADER_FORMAT`);
- `push_constant_bytes` must equal the reflected push constant block size (or
  both zero) and fit `push_constant_limit()` (mismatch →
  `GPU_ERR_INVALID_ARGUMENT`, over limit → `GPU_ERR_CAPACITY` / descriptor
  limit codes);
- entry point exists and is a compute entry (`GLCompute`),
- reflected `LocalSize` respects device workgroup limits
  (`GPU_ERR_DEVICE_LIMIT`),
- duplicate specialization ids and overrides that do not match reflected
  constants fail with `GPU_ERR_SPECIALIZATION`,
- every reflected binding must target descriptor set 0 and match a declared
  layout binding in kind, count and stage bits
  (`GPU_ERR_DESCRIPTOR_BINDING` / `GPU_ERR_DESCRIPTOR_TYPE`).

Overrides are translated to `VkSpecializationMapEntry`/`VkSpecializationInfo`
with a fixed local buffer of 16 entries; the backend does not allocate during
pipeline creation for this step.

### Compute pipeline cache

`ComputePipelineCache` in `gpu_pipeline` mirrors `GraphicsPipelineCache`:

- `create(capacity)` — capacity `1..1024` (0/negative/over-limit →
  `GPU_ERR_INVALID_ARGUMENT`), fixed slots, round-robin eviction on insert when
  full.
- `insert(desc, pipeline, layout)` — validates the descriptor, records
  `(fingerprint, desc, pipeline, layout)`; replacing the same key updates the
  handles.
- `lookup(desc)` / `contains(desc)` — deterministic matching via
  `compute_pipeline_desc_equal`.
- `invalidate_pipeline(handle)`, `invalidate_layout(handle)`,
  `invalidate_shader(handle)` — drop affected entries; a null handle returns
  `GPU_ERR_INVALID_ARGUMENT` (`1`).
- `clear()`, `entry_count()`, `capacity()`, `hit_count()`, `miss_count()`,
  `insert_count()`, `eviction_count()`, `invalidation_count()`.

`VulkanGpu` exposes `compute_pipeline_cache_entries()`,
`compute_pipeline_cache_hit_count()`, `compute_pipeline_cache_miss_count()` and
`compute_pipeline_cache_insert_count()`. The backend invalidates the cache
when a compute pipeline, pipeline layout or shader module is released; the
shader-release hook calls `invalidate_shader` with the released handle.

The cache is keyed on the full description including specialization
overrides, so two pipelines that differ only in an override value are distinct
entries. A cache hit returns a fresh handle generation for the same native
pipeline.

## Dispatching

Direct submission (the asynchronous form returns a status code and writes the
submission serial):

```nq
var uint64 serial = 0 as uint64;
var ptr uint8 push = ...;
let int rc = gpu.dispatch_compute_async(
    pipeline, set, groups_x, groups_y, groups_z, push, push_size, &serial);
if (rc == GPU_OK) {
    rc = gpu.wait_timeline(serial, VK_WAIT_INFINITE);
}
```

- `dispatch_compute_async(pipeline, set, gx, gy, gz, push_data, push_size, &out_serial) -> int` —
  submits on the compute queue's command ring. Any group count of `0` returns
  `GPU_ERR_INVALID_ARGUMENT`; a count above the device dispatch limit returns
  `GPU_ERR_DEVICE_LIMIT`; a descriptor set whose layout differs from the
  pipeline's returns `GPU_ERR_DESCRIPTOR_BINDING`; `push_size` must equal the
  pipeline's push constant bytes. The pipeline and set are marked in use for
  the submission serial with rollback on failure. `dispatch_compute` submits
  and waits for the serial.
- `dispatch_compute_indirect_async(pipeline, set, buffer, offset, push_data, push_size, &out_serial) -> int` —
  requires a `GPU_KIND_BUFFER` handle with `GPU_BUFFER_USAGE_INDIRECT`, an
  offset that is a multiple of 4 and `offset + 12 <= buffer.size`, plus the
  same layout and push-size checks. The buffer is marked in use for the
  submission and rolled back on failure. The 12-byte record is the standard
  three little-endian `uint32` group counts, read on the device.
- `supports_indirect_dispatch()` reports whether the backend resolved
  `vkCmdDispatchIndirect`.

Command-list dispatch (`gpu_command.CommandList`) is also available:

- `list.dispatch(gx, gy, gz)`, `list.dispatch_indirect(buffer, offset)` —
  validated against the bound compute pipeline, the `INDIRECT` usage and the
  buffer bounds at record time and again during playback.
- `list.begin_timestamp()` / `end_timestamp()` and debug labels are described in
  [gpu-execution-and-presentation.md](gpu-execution-and-presentation.md).

## Capability discovery

`VulkanGpu.capabilities()` reports compute-related fields:

| Field | Source |
|---|---|
| `has_compute` / `supports_compute` | A compute queue family exists |
| `supports_indirect_dispatch` | `vkCmdDispatchIndirect` resolved |
| `supports_specialization_constants` | Always `true` (core Vulkan 1.0) |
| `supports_indirect_draw` | `vkCmdDrawIndirect`/`vkCmdDrawIndexedIndirect` resolved |
| `supports_timestamps` | Per-frame-slot timestamp query pools were created |

Device limits (workgroup sizes, push constant limit, sampled/storage limits)
come from `device_limits()` / `format_support()` and are enforced at pipeline
creation and dispatch time rather than only being reported.

## Workgroup sizing

The compute entry point's `LocalSize` execution mode is reflected into
`ShaderModule.workgroup_size()`. `validate_workgroup(&limits)` checks the
reflected size against `GpuDeviceLimits` (per-axis and total invocation
limits, `GPU_ERR_DEVICE_LIMIT`), and returns `GPU_ERR_SHADER_FORMAT` for a
zero-sized axis. When no `LocalSize` decoration was reflected, the check
accepts the module as-is; this release does not evaluate `LocalSizeId`
workgroup sizes derived from specialization constants.

Dispatch-time group counts are checked with the same device limits
(`GPU_ERR_DEVICE_LIMIT`), while group counts inside an indirect dispatch record
are read on the device and are not validated on the CPU.

## Fixtures and examples

| Case | What it verifies |
|---|---|
| `tests/integration/positive/gpu_pipeline_basics` | Pure compute descriptor defaults, overrides, validation, fingerprints, shader validation |
| `tests/integration/positive/gpu_pipeline_cache` | `ComputePipelineCache` insert/lookup/evict/invalidate/invalidate_shader |
| `tests/integration/projects/gpu_vulkan_compute` (hardware) | Compute pipeline with specialization overrides, cache counters, dispatch and readback |
| `tests/integration/projects/gpu_pipeline_compute` (CPU) | Compute pipeline fixtures using the CPU-side checks |
| `tests/integration/projects/gpu_shader_reflection`, `gpu_shader_hot_reload`, `gpu_shader_tooling` (CPU) | Reflection, workgroup metadata, dependency polling and cache invalidation |
| `examples/gpu_compute_dispatch` (hardware) | Computes `seed + index` for 8 invocations and reads back the results |

`examples/gpu_compute_dispatch` is the smallest runnable program: it creates a
compute pipeline from a generated SPIR-V shader, uploads an input buffer,
binds a descriptor set, dispatches and checks the result. The hardware fixture
additionally exercises specialization override application and cache counters.

## Limits and deferred work

- No compute-specific descriptor set index; descriptor set index 0 only, as for
  graphics.
- No storage-image write tests beyond the existing `supports_storage_images`
  reporting, and no dedicated compute-queue presentation path.
- Workgroup size derived from specialization constants (`LocalSizeId`) is not
  evaluated.
- No persistent pipeline cache blobs (`VkPipelineCache` serialization) on disk.
- No asynchronous host-visible readback overlap beyond the existing wait/fence
  helpers.
