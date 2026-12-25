# Synchronization

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** implemented in `lib/gpu/gpu_sync.nrqba` and enforced on the device
by `lib/gpu/gpu_vulkan.nrqba`. Validated on Windows x64 in `1.117-beta` by the
CPU-only fixture `tests/integration/positive/gpu_sync_planning` (300 expected
output lines) and on a real GPU by
`tests/integration/projects/gpu_vulkan_sync_graph` (10 invalid barrier shapes,
barrier/transition/atomic-rejection checks) and
`tests/integration/projects/gpu_vulkan_compute`. `1.129-beta` uses the same
barrier vocabulary for recorded barrier ops, subresource/mip/depth-stencil
range barriers, and mipmap generation, exercised by
`gpu_vulkan_command_ops`, `gpu_vulkan_cubemap_mips`, and
`gpu_vulkan_depth_stencil`. Vulkan validation layers were not available in the
validation environment, so barrier correctness is verified by expected
execution results and CPU-side validator fixtures, not by layer diagnostics.
Native Linux validation was not run.

## Vocabulary

Pipeline stages (`GPU_STAGE_*`): `TOP` `0x01`, `VERTEX` `0x02`, `FRAGMENT`
`0x04`, `COMPUTE` `0x08`, `TRANSFER` `0x10`, `COLOR_ATTACHMENT` `0x20`, `HOST`
`0x40`, `BOTTOM` `0x80`. `GPU_STAGE_ALL = 0xFF` accepts any computable stage
mask.

Access bits (`GPU_ACCESS_*`): `NONE` `0x00`, `SHADER_READ` `0x01`,
`SHADER_WRITE` `0x02`, `COLOR_WRITE` `0x04`, `DEPTH_WRITE` `0x08`,
`TRANSFER_READ` `0x10`, `TRANSFER_WRITE` `0x20`, `HOST_READ` `0x40`,
`HOST_WRITE` `0x80`. `GPU_ACCESS_ALL = 0xFF`; `GPU_ACCESS_ALL_WRITES =
0xAE` covers every write bit.

Hazard classification (`GPU_HAZARD_*`):

| Value | Name | Meaning |
|---:|---|---|
| 0 | `GPU_HAZARD_NONE` | No barrier needed |
| 1 | `GPU_HAZARD_RAW` | Read after write |
| 2 | `GPU_HAZARD_WAR` | Write after read |
| 3 | `GPU_HAZARD_WAW` | Write after write |
| 4 | `GPU_HAZARD_LAYOUT` | Image layout change without a stronger hazard |
| 5 | `GPU_HAZARD_QUEUE` | Queue change without a stronger hazard |
| 6 | `GPU_HAZARD_INITIAL` | First use of an image leaving `UNDEFINED` |

Queue classes: `GPU_QUEUE_GRAPHICS` (1), `GPU_QUEUE_COMPUTE` (2),
`GPU_QUEUE_TRANSFER` (3).

## Barriers

```nirqoba
public struct SyncBarrier {
    public GpuHandle resource;
    public int from_step;
    public int to_step;
    public bool image;
    public uint32 src_stage;
    public uint32 dst_stage;
    public uint32 src_access;
    public uint32 dst_access;
    public int old_layout;
    public int new_layout;
    public int src_queue;
    public int dst_queue;
    public bool queue_transfer;
    public int hazard;
}
```

### Shape validation (`validate_barrier_shape`)

Returns `GPU_OK` (0), `GPU_ERR_SYNC_BARRIER` (15), or `GPU_ERR_SYNC_REDUNDANT`
(27), in this order:

1. Null `resource` → 15.
2. Invalid `src_stage` or `dst_stage` → 15.
3. `src_access` or `dst_access` containing bits outside `GPU_ACCESS_ALL` → 15.
4. **Image:** `old_layout` and `new_layout` must be valid layouts. **Buffer:**
   both layouts must be `GPU_LAYOUT_UNDEFINED`, else 15.
5. **Queue transfer:** both queues valid and different, else 15.
   **No queue transfer:** `src_queue == dst_queue`, else 15.
6. `barrier_is_redundant(barrier)` → 27.

### Redundancy (`barrier_is_redundant`)

A barrier is redundant only when all of the following hold: it is not a queue
transfer, it does not change an image layout, it touches no write access bit
(neither source nor destination), `src_stage == dst_stage`, and `src_access ==
dst_access`. A WAW barrier between two compute dispatches is therefore never
redundant even though its stage/access masks match, and any layout change or
queue transfer is meaningful by definition.

### Coverage (`barrier_covers(required, supplied)`)

`supplied` covers `required` when:

- same resource handle and same image/buffer kind;
- `supplied.src_stage` and `dst_stage` are supersets of the required masks;
- `supplied.src_access` and `dst_access` are supersets of the required masks;
- for images, `old_layout` and `new_layout` match exactly;
- if the required barrier is a queue transfer, `supplied` is also a queue
  transfer between the same source and destination queues;
- otherwise `supplied` is not a queue transfer and has the same `dst_queue`.

Extra stage/access coverage is allowed; a different layout or a missing queue
transfer is not.

## The tracker (`SyncTracker`)

`SyncTracker.create(capacity)` allocates per-handle state slots (a capacity
below 2 is raised to 2). Tracked state per handle:

```nirqoba
public struct AccessState {
    public GpuHandle resource;
    public bool active;
    public bool image;
    public int layout;
    public uint32 write_stage;
    public uint32 write_access;
    public int write_queue;
    public uint32 read_stages;
    public uint32 read_access;
    public int read_queue;
    public int last_step;
    public uint32 state_generation;
    public int access_count;
}
```

An access is described by `AccessDesc`:

```nirqoba
public struct AccessDesc {
    public GpuHandle resource;
    public bool image;
    public int layout;
    public uint32 stage;
    public uint32 access;
    public int queue;
    public int step;
}
```

`access_desc_valid` requires a non-null handle, valid stage/access/queue, and —
for images — a valid layout other than `UNDEFINED`. Buffers ignore `layout`
because they have none.

### Planning an access (`plan_access`)

`plan_access(desc)` returns `Result<SyncTransition, int>` and updates tracked
state on success. `SyncTransition` is `{ barrier_needed, hazard, barrier }`.

- Registry-level errors: tracker shut down → `GPU_ERR_INVALID_HANDLE` (2);
  invalid descriptor → `GPU_ERR_INVALID_ARGUMENT` (1); handle index outside the
  tracker → `GPU_ERR_INVALID_HANDLE` (2).
- The generated barrier (when needed) is re-checked with
  `validate_barrier_shape`; a failure is returned instead of committing the
  state.
- A handle is **fresh** when it has no state or when its generation changed
  since the state was recorded (slot reuse). On first use:
  - **Image:** always needs a barrier: `src_stage = GPU_STAGE_TOP`,
    `src_access = NONE`, `old_layout = UNDEFINED`, `new_layout = desired`,
    hazard `INITIAL` (6). An image's first use always transitions from
    `UNDEFINED`, even if the access asks for `GENERAL`.
  - **Buffer:** no barrier, hazard `NONE` (0).
- On later accesses, state updates:
  - **Write:** `WAW` against a previous write (source = previous write
    stage/access); `WAR` against previous reads (source = read stages, access
    `NONE`); if neither and layout or queue changed, a barrier is still needed
    from `GPU_STAGE_TOP`.
  - **Read:** `RAW` against a previous write (source = write stage/access);
    read-after-read needs nothing unless layout or queue changes.
  - **Queue change:** when the tracked queue differs from `desc.queue`, the
    hazard becomes `QUEUE` (5) if no stronger hazard was set, the source queue
    is the previously recorded write queue (or read queue when there were
    reads), and `queue_transfer = true` with `dst_queue = desc.queue`.
  - **Layout change:** when an image's layout differs from the tracked layout,
    the hazard becomes `LAYOUT` (4) if no stronger one was set, and
    `old_layout`/`new_layout` are filled from tracked and desired layouts.
  - `dst_stage`/`dst_access`/`dst_queue` are the access's stage/access/queue;
    `from_step` records the previously tracked step and `to_step` the access
    step. `barrier_needed == false` returns `GPU_HAZARD_NONE` without
    allocating.
- State update rules after a barrier: a write clears read tracking and records
  the new write stage/access/queue; a read following a write replaces read
  tracking with the current read, while reads without an intervening write
  accumulate read stages and access bits with bitwise OR. `last_step`,
  `access_count`, and `state_generation` advance.

Access that needs no barrier returns `barrier_needed == false` and
`GPU_HAZARD_NONE`.

### Validating a supplied barrier (`validate_sequence`)

`validate_sequence(desc, supplied)` checks a caller's barrier against the same
planned transition **without mutating tracker state**:

| Situation | Return |
|---|---|
| Tracker shut down / handle invalid / descriptor invalid | 2 / 2 / 1 |
| No barrier is required for this access | `GPU_ERR_SYNC_REDUNDANT` (27), `redundant_rejections` incremented |
| Supplied barrier is shape-redundant | 27, `redundant_rejections` incremented |
| Supplied barrier has any other shape error | that error (normally 15), `incompatible_rejections` incremented |
| Supplied barrier does not cover the required transition | `GPU_ERR_SYNC_BARRIER` (15), `incompatible_rejections` incremented |
| Covers the transition | `GPU_OK` |

Counters and accessors: `tracked_count()`, `barrier_count()`,
`initial_transition_count()`, `redundant_rejections()`,
`incompatible_rejections()`, `state(handle)`, `forget(handle)` (returns true if
state existed), `capacity()`, `shutdown()` (returns the number of active
tracked slots), `is_shutdown()`.

`state(handle)` returns `GPU_ERR_INVALID_HANDLE` for an untracked handle.

## Backend enforcement (Vulkan)

The Vulkan backend never trusts a barrier blindly:

- `apply_barrier(barrier)` and `apply_barriers(list)` validate every barrier in
  the call against `validate_barrier_shape` and against the image's current
  layout (or the layout established earlier in the same batch via a per-call
  overlay array). **Any** invalid entry makes the whole call fail with the
  first failing status (for example 15 or 27) and nothing is applied; image
  layouts remain unchanged.
- A barrier whose `old_layout` does not match the resource's current (or
  overlaid) layout is rejected with `GPU_ERR_SYNC_BARRIER` (15). A barrier
  referencing a stale or released resource handle returns the registry status.
- Valid barriers are grouped by destination queue family and submitted with
  source/destination stage and access masks translated by `vk_stage_mask_for`
  and `vk_access_mask_for`; queue transfers become ownership release/acquire
  barriers when the source and destination families differ. Image layout
  transitions use `vk_layout_for`.
- `transition_image(image, new_layout)` rejects `GPU_LAYOUT_UNDEFINED` as a
  destination and returns `GPU_ERR_SYNC_REDUNDANT` (27) when the image is
  already in `new_layout`.
- `apply_render_graph_plan(plan)` applies the plan's barriers through the same
  validated batch path.
- `image_layout(handle)` returns the tracked layout (`Result<int, int>`).
- Every submission (uploads, readbacks, barrier batches, dispatches) advances
  the backend timeline by one and records resource in-flight serials, so a
  resource used by work that applied a barrier is retired only after that work
  completes.

Failure is never downgraded: a rejected barrier returns its status to the
caller and the backend does not fall back to an unfenced submission.

### Recorded barriers and subresource ranges (`1.129-beta`)

`CommandList.barrier(SyncBarrier)` records `CMD_OP_BARRIER` and applies the
same `validate_barrier_shape` checks at record time; barriers are only allowed
outside an active render pass (`GPU_ERR_COMMAND_SEQUENCE` otherwise). During
playback the backend rebuilds the `SyncBarrier`, validates its shape again,
rejects queue transfers or differing source/destination queues with
`GPU_ERR_UNSUPPORTED`, requires an image barrier's `old_layout` to match the
current tracked layout (or be `UNDEFINED`), records the native barrier, and
updates the playback layout overlay. If playback fails later, the overlay is
discarded so no layout change survives a failed list. `GPU_ACCESS_TRANSFER_READ`
(`0x10`) participates in the same access masks (for blit/copy sources and
per-mip readbacks).

Backend-only helpers that generate mipmap and readback work
(`generate_mipmaps`, `readback_image_mip`, depth-stencil clear) record range
barriers with explicit `base_mip`/`mip_count`/`base_layer`/`layer_count` and
use the combined depth+stencil aspect for `D24_UNORM_S8_UINT` in clears and
barriers, while buffer↔image copies use the depth-only aspect.

### The 10 invalid-barrier cases in `gpu_vulkan_sync_graph`

The real-GPU fixture exercises shape validation on the device-facing path:

1. null resource handle → 15;
2. invalid source stage → 15;
3. unknown access bit → 15;
4. buffer barrier with non-`UNDEFINED` layout → 15;
5. queue transfer with equal queues → 15;
6. queue transfer with an invalid queue class → 15;
7. non-transfer barrier with differing queues → 15;
8. redundant barrier (identical non-write stages/accesses) → 27;
9. image barrier with invalid layout → 15;
10. image barrier whose `old_layout` mismatches the tracked layout → 15.

It also checks that a batch containing one invalid barrier is rejected atomically
(returns 15 and leaves the image layout at 5), that a valid mixed
buffer/image/view/cross-queue batch returns 0, that a redundant image
transition returns 27, that `transition_image` to the current layout returns
27, and that a barrier on a stale handle returns 5.

## Example flow

```nirqoba
let SyncTracker tracker = match SyncTracker.create(16) {
    Result.Ok(SyncTracker t) => t,
    Result.Err(int err) => { return; }
};

// First write to a buffer: no barrier.
let AccessDesc write0 = AccessDesc {
    resource: buf, image: false, layout: 0,
    stage: GPU_STAGE_COMPUTE, access: GPU_ACCESS_SHADER_WRITE,
    queue: GPU_QUEUE_COMPUTE, step: 1
};
// Transition from compute write to transfer read gets a RAW barrier.
let AccessDesc read1 = AccessDesc {
    resource: buf, image: false, layout: 0,
    stage: GPU_STAGE_TRANSFER, access: GPU_ACCESS_TRANSFER_READ,
    queue: GPU_QUEUE_TRANSFER, step: 2
};
let SyncTransition t0 = match tracker.plan_access(write0) {
    Result.Ok(SyncTransition t) => t,
    Result.Err(int err) => { return; }
};
let SyncTransition t1 = match tracker.plan_access(read1) {
    Result.Ok(SyncTransition t) => t,
    Result.Err(int err) => { return; }
};
// t1.barrier_needed is true, t1.hazard == GPU_HAZARD_RAW,
// and t1.barrier.queue_transfer is true (compute -> transfer).
```

## Limits

- The tracker models one tracked write (stage/access/queue) plus aggregated
  reads per handle; it does not retain a full history of accesses.
- Layout tracking is per handle index and cleared by `forget` or a generation
  change.
- `GPU_STAGE_ALL` (`0xFF`) is the widest stage mask accepted; vendor-specific
  stage bits above `0xFF` are outside this vocabulary.
- Recorded `CMD_OP_BARRIER` playback only supports same-queue barriers; queue
  ownership transfers remain available through `apply_barrier`/
  `apply_barriers`.
- Timeline and queue-ordering bookkeeping lives in `gpu_sync.SyncTimeline` and
  the Vulkan timeline semaphore; see
  [gpu-queues-and-timelines.md](gpu-queues-and-timelines.md).
- Per-frame GPU timestamps (`begin_timestamp`/`end_timestamp` in a command
  list, `read_timestamps` after `wait_slot`) are described in
  [gpu-memory-and-transfers.md](gpu-memory-and-transfers.md) and
  [gpu-execution-and-presentation.md](gpu-execution-and-presentation.md).

## Related guides

- [gpu-render-graph.md](gpu-render-graph.md)
- [gpu-queues-and-timelines.md](gpu-queues-and-timelines.md)
- [gpu-diagnostics.md](gpu-diagnostics.md)
