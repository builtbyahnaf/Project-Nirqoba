# GPU Diagnostics and Error Codes

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** `1.125-beta` adds status codes `33..44`, `CommandDiagnostic`, and
`FrameDiagnostic` on top of the `1.117-beta` vocabulary `0..32`. All error codes
are stable integers declared in `lib/gpu/gpu_types.nrqba`. Validation notes for
these diagnostics live in [gpu-validation-matrix.md](gpu-validation-matrix.md).

Every GPU operation that can fail returns an `int` status (or
`Result<T, int>`); `0` is success. Diagnostics are plain structs with no
backend types, so they can be asserted in CPU-only tests as well as inspected
after a Vulkan call.

## Status codes

### Success and handle/argument errors (`0..10`)

| Code | Constant | Meaning |
|---|---|---|
| 0 | `GPU_OK` | Operation succeeded. |
| 1 | `GPU_ERR_INVALID_ARGUMENT` | A caller-supplied value failed validation (out-of-range capacity, size, count, null data where required, invalid descriptor/sampler parameter, bad push-constant length, etc.). |
| 2 | `GPU_ERR_INVALID_HANDLE` | Handle refers to no live slot of the expected kind, or the backend has been shut down. |
| 3 | `GPU_ERR_STALE_HANDLE` | Handle's generation no longer matches the slot (the slot was freed and possibly reused). |
| 4 | `GPU_ERR_DOUBLE_RELEASE` | The resource was already released. |
| 5 | `GPU_ERR_USE_AFTER_RELEASE` | The resource was released and cannot be used. |
| 6 | `GPU_ERR_IN_FLIGHT` | Resource or slot is still in use, or a wait timed out (`wait_slot_timeout`, `wait_timeline`). |
| 7 | `GPU_ERR_DEPENDENCY` | Another resource depends on this one, or a conflicting object exists (for example creating a second active swapchain). |
| 8 | `GPU_ERR_LEAK` | Live/retired resources remain where none are allowed. |
| 9 | `GPU_ERR_OUT_OF_MEMORY` | Host-side allocation failed. |
| 10 | `GPU_ERR_UNSUPPORTED` | Feature not supported by this backend/build (missing surface/swapchain extensions, multisampling `samples != 1`, unsupported format, missing host-coherent memory, etc.). |

### Descriptor, sync, graph, asset, shader, backend (`11..32`)

| Code | Constant | Meaning |
|---|---|---|
| 11 | `GPU_ERR_DESCRIPTOR_TYPE` | Descriptor binding/write type mismatch. |
| 12 | `GPU_ERR_DESCRIPTOR_FORMAT` | Image format not valid for the descriptor binding. |
| 13 | `GPU_ERR_DESCRIPTOR_USAGE` | Resource usage flags do not permit the descriptor binding (for example no `SAMPLED` usage). |
| 14 | `GPU_ERR_DESCRIPTOR_BINDING` | Binding number/index/set does not match the layout or pipeline layout; also used by compute dispatch when pipeline and set layout handles disagree. |
| 15 | `GPU_ERR_SYNC_BARRIER` | Malformed barrier (stage/access/layout/queue combination). |
| 16 | `GPU_ERR_GRAPH_CYCLE` | Render graph has a dependency cycle. |
| 17 | `GPU_ERR_GRAPH_UNDEFINED` | Render graph references an undefined resource or pass. |
| 18 | `GPU_ERR_GRAPH_INVALID_PASS` | Render graph pass declaration is invalid. |
| 19 | `GPU_ERR_ASSET_FORMAT` | Asset bytes/format invalid. |
| 20 | `GPU_ERR_ASSET_IO` | Asset I/O failure. |
| 21 | `GPU_ERR_SHADER_FORMAT` | SPIR-V bytes invalid or reflection metadata (`words_hash`/`word_count`) mismatch. |
| 22 | `GPU_ERR_SHADER_TOOLCHAIN` | Shader toolchain unavailable/unsupported operation. |
| 23 | `GPU_ERR_BACKEND` | Native backend/driver failure, device loss, or no usable Vulkan device. |
| 24 | `GPU_ERR_CAPACITY` | Fixed capacity exceeded (registry, cache, touched handles, frame resources, swapchain images, pipeline bindings/attributes). |
| 25 | `GPU_ERR_QUEUE` | Queue class unavailable or queue-family operation failed. |
| 26 | `GPU_ERR_GRAPH_HAZARD` | Render graph detected an unresolved hazard. |
| 27 | `GPU_ERR_SYNC_REDUNDANT` | Barrier/transition is redundant (for example transitioning an image to its current layout). |
| 28 | `GPU_ERR_ASSET_CONFLICT` | Conflicting asset registration/state. |
| 29 | `GPU_ERR_ASSET_STATE` | Asset job in the wrong state. |
| 30 | `GPU_ERR_ASSET_UPLOAD` | Asset upload failure. |
| 31 | `GPU_ERR_SHADER_IO` | Shader file read/write failure. |
| 32 | `GPU_ERR_SHADER_CACHE` | Shader/reflection cache failure. |

### Execution and presentation (`33..44`, added in `1.125-beta`)

| Code | Constant | Meaning |
|---|---|---|
| 33 | `GPU_ERR_COMMAND_STATE` | Command list is not in the state the call requires (for example `end()` outside `RECORDING`, or playback of a non-`READY` list). |
| 34 | `GPU_ERR_COMMAND_SEQUENCE` | Operation is invalid in the current pass/pipeline state (draw outside a pass, pipeline bind inside a pass mismatch, descriptor bind without a pipeline, op inside an active pass where forbidden, and so on). Record-time and playback both use this code. |
| 35 | `GPU_ERR_PIPELINE_STATE` | Invalid graphics pipeline state (bad topology/cull/front-face/polygon/blend/compare value, vertex binding/attribute mismatch, duplicate binding/location, attribute exceeds stride, wrong descriptor-layout kind). |
| 36 | `GPU_ERR_PIPELINE_TARGET` | Render-target layout mismatch or invalid target declaration (color/depth format unsupported, depth test/write without depth format, count mismatch, or pipeline targets differing from the pass layout at playback). |
| 37 | `GPU_ERR_PIPELINE_SHADER` | Null or invalid shader/layout handle for a graphics pipeline (shader stage mismatch or missing entry point at backend creation). |
| 38 | `GPU_ERR_SURFACE` | Native surface query/creation failed (`get_surface_support`, `get_surface_capabilities`, `vkCreateWin32SurfaceKHR`, or rebuild surface queries). |
| 39 | `GPU_ERR_SWAPCHAIN` | Native swapchain failure or invalid swapchain state (create/rebuild failure, image query failure, invalid acquired image index). |
| 40 | `GPU_ERR_SWAPCHAIN_OUT_OF_DATE` | Swapchain is out of date after acquire/present/resize and must be recreated/resized before presenting again. |
| 41 | `GPU_ERR_SWAPCHAIN_SUBOPTIMAL` | Image was acquired/presented but the swapchain is suboptimal; recreate when convenient. Treated as presentable (`present_frame` returns `GPU_OK` or this code). |
| 42 | `GPU_ERR_FRAME_STATE` | Frame lifecycle call in the wrong state (no active frame, call while not `RECORDING`, slot not in the expected state, calling `execute_command_list` without a frame). |
| 43 | `GPU_ERR_FRAME_IN_FLIGHT` | Frames-in-flight change or swapchain rebuild is refused because a frame is active, submitted work is unwaited, resources are bound to a slot, or an image is acquired/pending. |
| 44 | `GPU_ERR_SWAPCHAIN_MINIMIZED` | Window/swapchain minimized (extent zero); wait for restore and treat the frame as skipped. |

## Diagnostic structs

### `CommandDiagnostic` (`gpu_command`)

```nrqba
public struct CommandDiagnostic {
    public int code;        // status code of the failure (0 when none)
    public int state;       // CMD_STATE_* at the time of the diagnostic
    public int op_count;    // operations recorded so far
    public int error_op;    // op index that failed (-1 when none)
    public int operation;   // CMD_OP_* of the failing call (0 when none)
}
```

Obtain it with `list.diagnostic()` after storing the call in a local
(`let CommandDiagnostic d = list.diagnostic();`). Scalar accessors are also
available: `last_error()`, `error_op_index()`, `error_operation()`.
`command_state_name(d.state)` and `command_op_name(d.operation)` produce the
strings used in the fixtures (`"recording"`, `"draw"`, `"bind_graphics_pipeline"`,
…).

Record-time failures set the diagnostic and leave the list in `RECORDING` so
the caller can inspect it; call `list.invalidate(code)` to move to `INVALID`
or `list.reset()` to discard. Playback failures additionally invalidate the
list at the failing op index (`invalidate_at(code, index, op)`) and store the
status in the frame slot.

Command list states (`command_state_name`):

| Value | Constant | Name |
|---|---|---|
| 0 | `CMD_STATE_NEW` | `"new"` |
| 1 | `CMD_STATE_RECORDING` | `"recording"` |
| 2 | `CMD_STATE_READY` | `"ready"` |
| 3 | `CMD_STATE_SUBMITTED` | `"submitted"` |
| 4 | `CMD_STATE_COMPLETE` | `"complete"` |
| 5 | `CMD_STATE_INVALID` | `"invalid"` |

Operations (`CMD_OP_*` 1..18, `command_op_name`): `begin_swapchain_pass`,
`begin_offscreen_pass`, `end_pass`, `bind_graphics_pipeline`,
`bind_compute_pipeline`, `bind_descriptor_set`, `push_constants`,
`set_viewport`, `set_scissor`, `bind_vertex_buffer`, `bind_index_buffer`,
`draw`, `draw_indexed`, `dispatch`, `copy_buffer`, `copy_buffer_to_image`,
`copy_image_to_buffer`, `barrier`.

### `FrameDiagnostic` (`gpu_frame`)

```nrqba
public struct FrameDiagnostic {
    public int code;               // scheduler last_error
    public int step;               // GPU_FRAME_STEP_*
    public int slot;               // current/affected slot (-1 when none)
    public int frames_in_flight;   // configured frames in flight
    public bool in_frame;          // a frame is currently open
    public bool resize_pending;    // request_resize is waiting to be applied
}
```

`VulkanGpu.frame_diagnostic()` returns the scheduler's snapshot;
`frame_last_error()` returns its `code`; per-slot queries are
`frame_slot_state(slot)`, `frame_slot_in_flight(slot)`,
`frame_slot_was_waited(slot)`, `frame_slot_serial(slot)`, and
`frame_slot_error(slot)`. `frame_step_name(step)` gives `"set_config"`,
`"begin_frame"`, `"end_frame"`, `"present_frame"`, `"abort_frame"`, `"resize"`,
`"wait_slot"`, or `"none"`.

Frame slot states (`GPU_FRAME_SLOT_*`):

| Value | Constant | Meaning |
|---|---|---|
| 0 | `GPU_FRAME_SLOT_IDLE` | Slot is free. |
| 1 | `GPU_FRAME_SLOT_RECORDING` | `begin_frame` selected this slot; command lists may be executed into it. |
| 2 | `GPU_FRAME_SLOT_SUBMITTED` | `end_frame` submitted the slot's command buffer. |
| 3 | `GPU_FRAME_SLOT_PRESENTED` | `present_frame` presented the acquired image (in-flight flag remains until waited). |

Frame steps (`GPU_FRAME_STEP_*`, `frame_step_name`): `NONE` (0),
`SET_CONFIG` (1, `"set_config"`), `BEGIN` (2, `"begin_frame"`), `END` (3,
`"end_frame"`), `PRESENT` (4, `"present_frame"`), `ABORT` (5, `"abort_frame"`),
`RESIZE` (6, `"resize"`), `WAIT` (7, `"wait_slot"`).

### Presentation names (`gpu_presentation`)

- `present_mode_name(mode)`: `0` `"immediate"`, `1` `"mailbox"`, `2` `"fifo"`,
  `-1` `"auto"`, otherwise `"invalid"`.
- `swapchain_state_name(state)`: `0` `"active"`, `1` `"suboptimal"`,
  `2` `"out_of_date"`, `3` `"minimized"`, `4` `"lost"`, `5` `"destroyed"`,
  otherwise `"unknown"`.
- `SurfaceCaps.present_supported` is false when the graphics queue family
  cannot present on the surface; `surface_caps` still succeeds (`GPU_ERR_SURFACE`
  is reserved for native query failures).

### Other diagnostics

`GraphDiagnostic{code, pass, resource, related_pass, detail}` from
`RenderGraph.compile`, and `AssetDiagnostic{code, kind, key_hash, line, detail}`
from the asset registry, remain unchanged from `1.117-beta`.

## Pipeline diagnostics

`validate_graphics_pipeline_desc` and the `pipeline_desc_*` helpers report:

| Code | Typical cause |
|---|---|
| `GPU_ERR_PIPELINE_SHADER` (37) | Null vertex/fragment shader or null pipeline layout handle. |
| `GPU_ERR_PIPELINE_STATE` (35) | Invalid topology/cull/front-face/polygon/blend/compare; binding id ≥ 4, zero stride, bad input rate, duplicate binding; attribute format unknown/depth, binding not declared, offset+size exceeds stride, duplicate location; attribute/binding count over max; wrong descriptor-layout kind at backend creation. |
| `GPU_ERR_PIPELINE_TARGET` (36) | Color format outside RGBA8/BGRA8 UNORM/SRGB; depth format not `D32_SFLOAT`; no color and no depth target; color count > 4; depth test/write without depth format; pipeline layout differing from pass layout at bind. |
| `GPU_ERR_UNSUPPORTED` (10) | `samples != 1`. |
| `GPU_ERR_CAPACITY` (24) | More than 4 bindings or 8 attributes. |

At playback, a pipeline bound in a pass whose target layout differs from the
pass layout fails with `GPU_ERR_PIPELINE_TARGET` at
`CMD_OP_BIND_GRAPHICS_PIPELINE`, and the list's `error_op`/`error_operation`
identify the bind.

## Failure-handling recipes

- **Record-time validation failure.** Read `list.diagnostic()` for
  `code/state/op_count/error_op/operation`. The list is still `RECORDING`;
  call `list.invalidate(code)` (state becomes `INVALID`) or `list.reset()`,
  then fix the recording call.
- **Playback failure (`execute_command_list != GPU_OK`).** The slot error is
  stored (`frame_slot_error(slot)`, `frame_last_error()`), the list is
  invalidated at the failing op, and the frame remains `RECORDING` with slot
  layouts restored. `end_frame()` returns the stored error without submitting.
  Call `abort_frame()` to release the slot (presenting an empty image when one
  was acquired) and clear the error, then retry in a new frame. See
  `tests/integration/projects/gpu_vulkan_command_validation`.
- **Non-`READY` list or no active frame.** `execute_command_list` returns
  `GPU_ERR_COMMAND_STATE` (33) or `GPU_ERR_FRAME_STATE` (42) without mutating
  the list.
- **Resize.** `request_resize(w, h)` returns `GPU_ERR_SWAPCHAIN_MINIMIZED` (44)
  for zero dimensions, `GPU_ERR_SWAPCHAIN_OUT_OF_DATE` (40) when a swapchain
  is active and recreation is needed, or `GPU_OK` headless. Recreate/resize
  when no frame is mid-record and no image is acquired; `swapchain_recreate`
  resolves the pending resize on success.
- **Acquire/present results.** `begin_frame` blocks/returns
  `GPU_ERR_SWAPCHAIN_MINIMIZED` while minimized and `GPU_ERR_SWAPCHAIN_OUT_OF_DATE`
  when the swapchain must be rebuilt. `present_frame` returns `GPU_OK` or
  `GPU_ERR_SWAPCHAIN_SUBOPTIMAL` (41) for successful presentations that should
  be followed by recreation; `OUT_OF_DATE`/`LOST` surface as `40`/`39` and mark
  `presentation_needs_recreate()`.
- **Changing frames in flight.** `set_frames_in_flight(count)` returns
  `GPU_ERR_FRAME_IN_FLIGHT` (43) while a frame is open, submitted work has not
  been waited (`frame_in_flight_count() > 0`), or resources/framelocals are
  bound to a slot. Wait all frames first; `wait_all_frames()` clears the
  in-flight count. See `tests/integration/projects/gpu_win32_multiframe`.
- **Releasing resources.** `release_resource` returns `GPU_ERR_IN_FLIGHT` (6)
  while a frame slot's touched set references the handle; wait the slot or
  finish the frame first. Releasing a swapchain also clears the active frame
  swapchain on success.
- **Pipeline cache.** Releasing a pipeline calls `invalidate_pipeline` and
  releasing a descriptor layout invalidates every entry built from it;
  `pipeline_cache_invalidation_count()` lets tests confirm the link between
  resource lifetime and cache entries (see
  `tests/integration/projects/gpu_vulkan_pipeline_cache`).
- **Device loss / missing presentation support.** Native failures pass through
  `note_device_result`; `VK_ERROR_DEVICE_LOST` sets `device_lost`,
  `is_device_lost()` reports true, and later calls return `GPU_ERR_BACKEND`
  (23). When surface/swapchain extensions were not negotiated,
  `supports_presentation()` is false and surface/swapchain calls return
  `GPU_ERR_UNSUPPORTED` (10). Neither path has hardware fault injection or
  recovery in this milestone.

## Related fixtures

- `tests/integration/positive/gpu_command_diagnostics` — record-time and
  playback-style diagnostics without a GPU.
- `tests/integration/projects/gpu_vulkan_command_validation` — record-time
  diagnostics, invalidate, execute invalid list, pipeline target mismatch,
  `abort_frame`, retry rendering, cleanup (hardware).
- `tests/integration/projects/gpu_vulkan_pipeline_cache` — cache counters and
  invalidation on release (hardware).
- `tests/integration/projects/gpu_win32_multiframe` — frame-in-flight rejection
  and resize/recovery (hardware, Windows).
- `tests/integration/positive/gpu_frame_scheduler`,
  `gpu_presentation_policy`, `gpu_pipeline_basics`, `gpu_pipeline_cache` — CPU
  policy coverage for the same codes.
