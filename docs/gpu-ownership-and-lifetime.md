# Ownership and Lifetime

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** implemented in `lib/gpu/gpu_types.nrqba` and
`lib/gpu/gpu_resource.nrqba`, validated on Windows x64 by the CPU-only fixtures
`tests/integration/positive/gpu_resource_lifetime` (49 expected output lines)
and `tests/integration/positive/gpu_types_basics`, and on a real GPU by
`tests/integration/projects/gpu_vulkan_resources`,
`tests/integration/projects/gpu_vulkan_lifetime_stress`, and
`tests/integration/projects/gpu_vulkan_example` in `1.117-beta`. Native Linux
validation was not run.

## Handle identity

Every GPU object is addressed by a `GpuHandle`:

```nirqoba
public struct GpuHandle {
    public uint32 index;
    public uint32 generation;
}
```

- `index == 0` is the null handle (`handle_null()`, `handle_is_null()`).
- A registry slot keeps its generation when freed and advances it when the slot
  is allocated again. A handle from a previous occupant of the slot therefore
  reports `GPU_ERR_STALE_HANDLE` (3) instead of aliasing the new resource.
- `handle_equal(a, b)` compares both fields. `ResourceRegistry.create` raises a
  capacity below `2` to `2`, because slot zero is reserved for the null handle.

## Slot lifecycle

```nirqoba
public const int GPU_STATE_UNUSED = 0;
public const int GPU_STATE_READY = 1;
public const int GPU_STATE_IN_USE = 2;
public const int GPU_STATE_RETIRED = 3;
public const int GPU_STATE_FREED = 4;
```

```
UNUSED --create--> READY --mark_in_use--> IN_USE
                    ^                        |
                    +-------complete---------+

READY / IN_USE --release--> FREED   (generation unchanged on the freed slot)
READY / IN_USE --retire(serial)--> RETIRED --reclaim(completed >= serial)--> FREED
IN_USE --complete(completed >= serial)--> READY
```

- `READY` — allocated, no outstanding work recorded.
- `IN_USE` — referenced by submitted work; `in_flight_serial` holds the highest
  serial seen.
- `RETIRED` — logically released, native destruction deferred until
  `retire_serial` has completed.
- `FREED` — slot available for reuse; a handle with the freed slot's current
  generation reports `GPU_ERR_USE_AFTER_RELEASE` (5) until the slot is
  allocated again, at which point the old handle reports
  `GPU_ERR_STALE_HANDLE` (3).

`handle_status(handle)` is the single source of truth:

| Situation | Return |
|---|---|
| Allocated handle in `READY`, `IN_USE`, or `RETIRED` | `GPU_OK` (0) |
| Slot has moved to a newer generation | `GPU_ERR_STALE_HANDLE` (3) |
| Matching slot is `FREED` | `GPU_ERR_USE_AFTER_RELEASE` (5) |
| Index never belonged to this registry, or the null handle, or registry shut down | `GPU_ERR_INVALID_HANDLE` (2) |

## Creating resources

`ResourceRegistry` exposes:

- `create_buffer(BufferDesc desc)` — validates with `buffer_desc_valid`
  (non-zero size, at least one known usage bit, no unknown bits).
- `create_image(ImageDesc desc)` — validates with `image_desc_valid`
  (non-zero width/height/depth/mip/array/samples, known usage, and format/usage
  compatibility through `image_format_supports_usage`).
- `create_object(int kind)` — allocates a metadata-only object for kinds
  `GPU_KIND_IMAGE_VIEW` through `GPU_KIND_DESCRIPTOR_POOL`
  (sampler, descriptor layout/set/pool, shader module, pipeline, fence,
  semaphore, command buffer).

Creation returns `Result<GpuHandle, int>`. Capacity exhaustion returns
`GPU_ERR_CAPACITY` (24). Validation failures return `GPU_ERR_INVALID_ARGUMENT`
(1).

After creation the slot is `READY`. `info(handle)` returns a `ResourceInfo`
snapshot:

| Field | Meaning |
|---|---|
| `handle`, `kind`, `state` | Identity, `GPU_KIND_*`, `GPU_STATE_*` |
| `size`, `usage`, `format` | Buffer bytes / image pixel format |
| `width`, `height`, `depth`, `mip_levels`, `array_layers`, `samples` | Image extent |
| `memory_hint` | `GPU_MEMORY_*` preference |
| `native_token` | Opaque backend value set with `set_native` |
| `in_flight_serial`, `retire_serial` | Submission and retirement tracking |
| `dependency` | The single direct dependency handle, or null |

## Backend tokens

`set_native(handle, token)` associates an opaque 64-bit value with a slot, and
`native_token(handle)` reads it. The registry never interprets the value; the
Vulkan backend stores its native handle here (and in its own slot table). The
token is cleared when the slot is reclaimed or the registry shuts down.

## Dependencies

`add_dependency(dependent, dependency)` declares that `dependent` must remain
alive at least until after `dependency` is gone:

- Only live (ready/in-use/retired) handles can participate; null, stale,
  released, or out-of-range handles are rejected.
- A resource has at most one direct dependency; adding a second returns
  `GPU_ERR_DEPENDENCY` (7).
- Adding a self-dependency or a cycle (walking the dependency chain) returns
  `GPU_ERR_DEPENDENCY` (7).
- `dependent_count(handle)` counts active resources that directly depend on
  `handle`. A non-zero count blocks both `release` and `retire` with
  `GPU_ERR_DEPENDENCY` (7).

Example from the real-GPU resources fixture: an image view depends on its
image. Releasing the image before the view returns `7` (`GPU_ERR_DEPENDENCY`);
releasing the view first returns `0`, after which the image release returns
`0`.

## In-flight work

- `mark_in_use(handle, serial)` moves a `READY` slot to `IN_USE` and records
  the serial; later submissions may raise `in_flight_serial`. `serial == 0`
  returns `GPU_ERR_INVALID_ARGUMENT` (1), and marking a `RETIRED` slot returns
  `GPU_ERR_USE_AFTER_RELEASE` (5).
- `complete(handle, completed_serial)` marks the work drained when
  `completed_serial >= in_flight_serial`, returning the slot to `READY`. While
  work remains outstanding it returns `GPU_ERR_IN_FLIGHT` (6).

## Releasing

`release(handle)` immediately frees a drained resource:

| Check (in order) | Failure status |
|---|---|
| Handle is not valid for this registry | `GPU_ERR_DOUBLE_RELEASE` (4) for a freed slot, `GPU_ERR_STALE_HANDLE` (3) for a stale one, `GPU_ERR_INVALID_HANDLE` (2) otherwise |
| Slot is already `RETIRED` | `GPU_ERR_DOUBLE_RELEASE` (4) |
| Slot is `IN_USE` with outstanding work | `GPU_ERR_IN_FLIGHT` (6) |
| An active resource depends on this one | `GPU_ERR_DEPENDENCY` (7) |

Note the ordering: a resource that is both in flight and depended upon reports
`GPU_ERR_IN_FLIGHT` first. `handle_status` reports
`GPU_ERR_USE_AFTER_RELEASE` (5) for a freed slot, but `release` and `retire`
convert that to `GPU_ERR_DOUBLE_RELEASE` (4) because releasing a handle twice
is the usual way to reach a freed slot. `mark_in_use`, `complete`, `info`, and
`set_native` expose the status directly, so using a released handle there
reports `GPU_ERR_USE_AFTER_RELEASE` (5).

## Retiring and reclaiming

`retire(handle, retire_serial)` is the deferred path for resources that may
still be referenced by submitted work:

- Stale or invalid handle → `GPU_ERR_STALE_HANDLE` (3) or
  `GPU_ERR_INVALID_HANDLE` (2); a freed slot or an already `RETIRED` slot →
  `GPU_ERR_DOUBLE_RELEASE` (4).
- `retire_serial == 0` → `GPU_ERR_INVALID_ARGUMENT` (1).
- `IN_USE` with `in_flight_serial > retire_serial` → `GPU_ERR_IN_FLIGHT` (6);
  a retirement serial at or beyond the in-flight serial is accepted.
- An active dependent → `GPU_ERR_DEPENDENCY` (7).
- Success moves the slot to `RETIRED` and records `retire_serial`, decrements
  `live_count`, increments `retired_count` and `release_count`. The handle
  stays valid (`resource_status` returns `RETIRED`), so a second release or
  retirement is diagnosed as a double release.

`reclaim(completed_serial)` visits every `RETIRED` slot whose `retire_serial`
is at or below `completed_serial`, clears native metadata, marks the slot
`FREED` with the same generation, and returns how many slots were reclaimed.
Retired resources are **not** freed automatically when work completes; the
caller (or the backend, which clamps `completed_serial` to its actual completed
timeline value) must reclaim explicitly. After reclamation the old handle
reports `GPU_ERR_USE_AFTER_RELEASE` until the slot is reused.

On the Vulkan backend, `reclaim` first refreshes the completed timeline from the
internal timeline semaphore so that a caller cannot reclaim work that is still
executing.

## Shutdown and leaks

- `shutdown()` releases every live and retired metadata slot, clears native
  tokens, marks the registry shut down, and returns the number of slots dropped
  (live + retired). A second call returns `0`. Every post-shutdown call that
  needs the registry returns `GPU_ERR_INVALID_HANDLE` (2).
- `is_shutdown()`, `capacity()`, `live_count()`, `retired_count()`,
  `peak_live()`, `total_created()`, `release_count()`, `leak_count()`, and
  `validate_no_leaks()` expose counters for tests and shutdown diagnostics.
  `validate_no_leaks()` returns `GPU_ERR_LEAK` (8) when live or retired slots
  remain and `GPU_OK` otherwise.
- After `shutdown()`, `handle_status` reports `GPU_ERR_INVALID_HANDLE` for every
  handle and `reclaim` returns `0`.

On the Vulkan backend, `shutdown()` waits for the device to be idle and then
destroys native objects in dependency order before dropping the registry slots.
The returned count is the number of registry slots dropped; for example the
lifetime stress fixture ends with five slots dropped (four live plus one
retired) and a second shutdown returning `0`.

## Status codes used by this layer

| Code | Constant | Typical cause |
|---:|---|---|
| 0 | `GPU_OK` | Success |
| 1 | `GPU_ERR_INVALID_ARGUMENT` | Malformed descriptor, bad capacity |
| 2 | `GPU_ERR_INVALID_HANDLE` | Null handle, unknown index, shut-down registry |
| 3 | `GPU_ERR_STALE_HANDLE` | Slot reused since the handle was issued |
| 4 | `GPU_ERR_DOUBLE_RELEASE` | Release/retire of an already released or retired resource |
| 5 | `GPU_ERR_USE_AFTER_RELEASE` | Handle used after its slot was freed |
| 6 | `GPU_ERR_IN_FLIGHT` | Release or early retirement while work is outstanding |
| 7 | `GPU_ERR_DEPENDENCY` | Dependency cycle, second dependency, or releasing a depended-on resource |
| 8 | `GPU_ERR_LEAK` | `validate_no_leaks` with live or retired slots |
| 9 | `GPU_ERR_OUT_OF_MEMORY` | Host allocation failure |
| 24 | `GPU_ERR_CAPACITY` | Registry full |

## Testing notes

- CPU-only: `tests/integration/positive/gpu_resource_lifetime` and
  `gpu_types_basics`.
- Real GPU: `tests/integration/projects/gpu_vulkan_resources` (creation,
  status codes, dependency order, view dependency, hints, capacity bounds,
  shutdown), `gpu_vulkan_lifetime_stress` (buffer/image/view/sampler/fence/
  semaphore churn, deferred retirement, reclamation, in-flight guards, pipeline
  reuse, shutdown counts), and `gpu_vulkan_example` (use-after-release reported
  as `7` by the wrapper's release path, then clean releases).
- The churn section of the lifetime stress fixture creates and destroys 400
  buffers (399 slot reuses, 399 generation changes, 0 errors), 150 images with
  views (150 dependency-guard rejections), 300 samplers, 200 fences, and 150
  semaphores, for `total_created_count == 1350`.

## Related guides

- [gpu-architecture.md](gpu-architecture.md)
- [gpu-resources-and-descriptors.md](gpu-resources-and-descriptors.md)
- [gpu-queues-and-timelines.md](gpu-queues-and-timelines.md)
- [gpu-diagnostics.md](gpu-diagnostics.md)
