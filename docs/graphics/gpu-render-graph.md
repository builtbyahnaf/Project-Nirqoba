# Render Graph

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** implemented in `lib/gpu/gpu_graph.nrqba` and applied to Vulkan by
`VulkanGpu.apply_render_graph_plan` in `lib/gpu/gpu_vulkan.nrqba`. Validated on
Windows x64 in `1.117-beta` by the CPU-only fixture
`tests/integration/positive/gpu_render_graph` (519 expected output lines) and on
a real GPU by `tests/integration/projects/gpu_vulkan_sync_graph` (3-pass,
3-resource graph with 2 RAW edges, 4 barriers, 3 lifetimes, 0 aliases, plan
applied to the device) and `gpu_vulkan_example`. Native Linux validation was not
run.

## Model

A render graph is built by declaring resources, passes, and the accesses each
pass performs. Compilation validates every declaration, infers hazard edges,
orders passes deterministically, replays every access through a `SyncTracker`,
and produces a `RenderGraphPlan` that contains only CPU metadata plus
`SyncBarrier` values. Compilation never talks to a backend.

### Declarations

```nirqoba
public struct GraphResource {
    public GpuHandle handle;
    public bool image;
    public bool transient;
    public int format;
    public uint32 usage;
    public uint64 size;
    public int alias_group;
    public int initial_layout;
    public uint32 initial_stage;
    public uint32 initial_access;
    public int initial_queue;
}

public struct GraphPass {
    public int kind;   // GRAPH_PASS_GRAPHICS | COMPUTE | TRANSFER
    public int queue;  // GPU_QUEUE_GRAPHICS | COMPUTE | TRANSFER
}

public struct GraphAccess {
    public uint32 pass;
    public uint32 resource;
    public int mode;     // GRAPH_ACCESS_READ | GRAPH_ACCESS_WRITE
    public int layout;
    public uint32 stage;
    public uint32 access;
}
```

`GraphResource` validation (`graph_resource_valid`, checked by `add_resource`):

- Non-null handle, `size > 0`.
- The same handle may not be declared twice (`GPU_ERR_INVALID_ARGUMENT`).
- **Image:** at least one known image usage bit, no unknown bits, a known
  format, format/usage compatibility (`image_format_supports_usage`), and a
  valid `initial_layout`.
- **Buffer:** `format == GPU_FORMAT_UNKNOWN`, `initial_layout ==
  GPU_LAYOUT_UNDEFINED`, at least one known buffer usage bit, no unknown bits.
- If `initial_stage != 0`, then `initial_stage` and `initial_access` must be
  valid and `initial_queue` must be a valid queue class.

Pass validation (`add_pass`): kind must be `GRAPH_PASS_GRAPHICS`,
`GRAPH_PASS_COMPUTE`, or `GRAPH_PASS_TRANSFER`, and queue must be valid;
otherwise `GPU_ERR_GRAPH_INVALID_PASS` (18). Capacity overflow returns
`GPU_ERR_CAPACITY` (24).

`RenderGraph.create(resource_capacity, pass_capacity, access_capacity,
dependency_capacity)` requires all four capacities `>= 1` (else
`GPU_ERR_INVALID_ARGUMENT`), with resource/pass up to `65535` and access/
dependency up to `1048576` (else `GPU_ERR_CAPACITY`).

### Accesses

`pass_read(pass_id, resource_id, layout, stage, access)` and
`pass_write(...)` add one `GraphAccess` each and return `Result<bool, int>`:

| Condition | Status |
|---|---|
| Pass id out of range | `GPU_ERR_GRAPH_INVALID_PASS` (18) |
| Resource id out of range | `GPU_ERR_GRAPH_UNDEFINED` (17) |
| Pass already declares an access to this resource | `GPU_ERR_GRAPH_INVALID_PASS` (18) |
| Capacity exhausted | `GPU_ERR_CAPACITY` (24) |
| Access fails `validate_graph_access` | `GPU_ERR_GRAPH_INVALID_PASS` (18) |

`validate_graph_access(resource, access)` requires:

- `mode` is `GRAPH_ACCESS_READ` or `GRAPH_ACCESS_WRITE`; a write mode must carry
  a write access bit and a read mode must not.
- Valid stage and access masks.
- **Buffers:** layout must be `GPU_LAYOUT_UNDEFINED`; color/depth write bits are
  rejected; write accesses need `STORAGE` (shader write) or `TRANSFER_DST`
  (transfer write) usage; read accesses need `UNIFORM|STORAGE|VERTEX|INDEX`
  (shader read) or `TRANSFER_SRC` (transfer read) usage.
- **Images:** layout must be valid and not `UNDEFINED`.
  - `COLOR_WRITE` requires `COLOR_ATTACHMENT` layout, color-attachment usage,
    and a color-target format.
  - `DEPTH_WRITE` requires `DEPTH_ATTACHMENT` layout, depth usage, and a depth
    format.
  - `SHADER_WRITE` requires `GENERAL` layout, storage usage, and a
    storage-capable format (`R32_UINT`, `R32_SFLOAT`, `RGBA32_SFLOAT` only).
  - `SHADER_READ` requires `SHADER_READ_ONLY` or `GENERAL` layout and
    sampled-or-storage usage.
  - `TRANSFER_READ` requires `TRANSFER_SRC` layout and usage;
    `TRANSFER_WRITE` requires `TRANSFER_DST` layout and usage.

`add_dependency(before_pass, after_pass)` adds an explicit ordering edge
(`GRAPH_EDGE_EXPLICIT`). Out-of-range pass ids → `GPU_ERR_GRAPH_INVALID_PASS`
(18); a self-edge → `GPU_ERR_GRAPH_CYCLE` (16); capacity overflow →
`GPU_ERR_CAPACITY` (24).

## Compilation

`compile()` returns `Result<RenderGraphPlan, int>`. It performs, in order:

1. **Structural checks.** No resources, passes, or accesses →
   `GPU_ERR_GRAPH_INVALID_PASS` (18). A declared resource never used →
   `GPU_ERR_GRAPH_UNDEFINED` (17) with `diagnostic()` pointing at that resource.
   A declared pass with no accesses → `GPU_ERR_GRAPH_INVALID_PASS` (18) with
   `diagnostic().pass` set to that pass.
2. **Automatic hazard edges.** For each resource, passes are scanned in pass-id
   order; each access is connected to the previous pass that touched the same
   resource:

   | Previous | Current | Edge |
   |---|---|---|
   | write | write | `GRAPH_EDGE_WAW` (3) |
   | write | read | `GRAPH_EDGE_RAW` (1) |
   | read | write | `GRAPH_EDGE_WAR` (2) |
   | read | read | none |

   Explicit dependencies are appended after the automatic edges. Edge arrays are
   sized from `access_count + dep_count + 2`.
3. **Deterministic order.** Kahn's algorithm with the highest priority given to
   the lowest ready pass id. If fewer than all passes can be emitted, the graph
   contains a cycle: `compile()` sets `diagnostic()` to
   `{ code: GPU_ERR_GRAPH_CYCLE, pass: <smallest remaining pass>, detail:
   <remaining count> }`, fills the cycle list (`cycle_count()`,
   `cycle_pass_at(i)` for `0 <= i < cycle_count()`; out-of-range returns
   `GPU_ERR_INVALID_ARGUMENT`), and returns `GPU_ERR_GRAPH_CYCLE` (16).
4. **External producer state.** For each resource with `initial_stage != 0`, the
   tracker is seeded with `{ layout: initial_layout (images) / UNDEFINED
   (buffers), stage: initial_stage, access: initial_access, queue:
   initial_queue, step: 0 }`. The first in-graph access then synchronizes
   against the external producer instead of being treated as first use. A
   rejected seed maps to `GPU_ERR_SYNC_BARRIER` (15) with the tracker's status
   in `diagnostic().detail`.
5. **Barrier planning and lifetimes.** Accesses are replayed in execution order
   (step `1..pass_count`) through a `SyncTracker`. Each planned barrier is
   appended to the plan and counted in `hazard_count(hazard)`. A tracker
   failure maps to `GPU_ERR_GRAPH_HAZARD` (26) with the underlying status in
   `diagnostic().detail`. First/last use, access/read/write counts, and
   lifetime length (`last - first + 1`, or `0` for unused) are recorded per
   resource.
6. **Transient aliasing.** Resources with `transient == true`,
   `alias_group > 0`, and identical kind (image/buffer), format, group, and
   size share an alias slot when their lifetimes do not overlap: a slot may be
   reused only when `slot_free_at < first_use_step`. New slots are numbered up
   to 64. `ResourceLifetime.alias_slot` records the chosen slot (`-1` when not
   eligible) and `alias_resource` records the first resource that occupied the
   same slot when this resource reuses it (`-1` for the first occupant).
7. **Plan signature.** FNV-1a 64-bit over the ordered passes, edges, barriers
   (resource index, `to_step`, stage/access masks, old/new layout, hazard), and
   lifetimes (`first_use_step`, `last_use_step`, `alias_slot`).
8. **Success.** `diagnostic()` is cleared and `compile_count()` increments.
   Failed compilations leave `compile_count()` unchanged.

## The compiled plan

`RenderGraphPlan` accessors:

| Method | Meaning |
|---|---|
| `pass_count()`, `pass_id_at(index)`, `pass_at(index)` | Execution order and descriptors |
| `edge_count()`, `edge_at(index)` | Inferred and explicit edges |
| `barrier_count()`, `barrier_at(index)` | Planned `SyncBarrier`s in execution order |
| `lifetime_count()`, `lifetime_at(index)` | Per-resource `ResourceLifetime` |
| `aliased_resource_count()` | Resources that reuse a slot occupied by another |
| `alias_slot_count()` | Slot count assigned |
| `hazard_count(hazard)` | Barriers planned for one `GPU_HAZARD_*` value |
| `plan_signature()` | Stable FNV-1a signature of the plan |

`ResourceLifetime` fields: `resource_id`, `handle`, `image`, `transient`,
`first_use_step`, `last_use_step`, `lifetime_length`, `access_count`,
`read_count`, `write_count`, `alias_group`, `alias_slot`, `alias_resource`.

`GraphDiagnostic` fields: `code`, `pass`, `resource`, `related_pass`, `detail`.
`diagnostic()` returns the last failure diagnostic (or an all-zero diagnostic
after a successful compile).

## Applying a plan on Vulkan

`VulkanGpu.apply_render_graph_plan(borrow ptr RenderGraphPlan plan)` applies the
plan's barrier list through the same validated path as `apply_barriers`: every
barrier is shape-checked and matched against current/overlaid image layouts
first (atomic rejection), then barriers are grouped by destination queue family
and executed. The backend does not re-order passes; the caller executes pass
bodies in `pass_id_at(0..pass_count-1)` order.

In `gpu_vulkan_sync_graph`, a 3-pass/3-resource graph yields 2 RAW edges,
4 barriers (1 INITIAL, 2 RAW, 1 QUEUE), 3 lifetimes, and 0 aliased resources;
applying the plan returns `0` and leaves the image in `GPU_LAYOUT_SHADER_READ_ONLY`
(5). Compiling the same graph twice produces equal signatures and
`compile_count() == 2`.

## Determinism

- Automatic edge selection, ordering, barrier planning, alias slot assignment,
  and hashing are pure functions of the declaration order and pass ids.
- The lowest-ready-pass-id tie break makes the order independent of heap
  layout or hash iteration.
- The plan signature can be used by callers to detect declaration changes
  between compiles.

## Limits and deferred work

- Transient aliasing is metadata only: the plan records slots and occupants,
  but neither the CPU layer nor the Vulkan backend allocates or sub-allocates
  physical memory from alias slots. Real-GPU validation of aliasing therefore
  does not occur; aliasing is covered by the CPU fixture.
- Alias coloring has a fixed limit of 64 slots; resources beyond that receive
  `alias_slot == -1` and are not aliased.
- Access validation requires `GENERAL` + storage-capable format for compute
  storage writes; write-only compute images in other layouts are rejected by
  design.
- Only the pass kinds `GRAPHICS`, `COMPUTE`, and `TRANSFER` exist. Graphics
  passes are declarable and participate in ordering/barriers, but the Vulkan
  backend has no graphics pipeline, so only compute/transfer work can be
  executed after applying the plan.
- One access per pass and resource: a pass cannot declare both a read and a
  write of the same resource.
- `compile()` on an empty or partially declared graph fails explicitly rather
  than producing an empty plan.

## Related guides

- [gpu-synchronization.md](gpu-synchronization.md)
- [gpu-queues-and-timelines.md](gpu-queues-and-timelines.md)
- [gpu-limitations.md](gpu-limitations.md)
- [gpu-diagnostics.md](gpu-diagnostics.md)
