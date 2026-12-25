# Resources and Descriptors

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** implemented in `lib/gpu/gpu_types.nrqba`,
`lib/gpu/gpu_descriptor.nrqba`, and the Vulkan resource/descriptor methods of
`lib/gpu/gpu_vulkan.nrqba`; extended in `1.129-beta` with extended image
creation, subresource/cube/array views, mipmap generation, per-mip readback,
and capability/format-support queries. Validated on Windows x64 by the CPU-only
fixtures `tests/integration/positive/gpu_descriptor_validation` (52 expected
output lines) and `gpu_types_basics`, and on a real GPU by
`tests/integration/projects/gpu_vulkan_resources`,
`gpu_vulkan_sync_graph`, `gpu_vulkan_compute`, `gpu_vulkan_lifetime_stress`,
`gpu_vulkan_example`, `gpu_vulkan_capabilities`, `gpu_vulkan_cubemap_mips`,
and `gpu_vulkan_texture_array_cube`. Native Linux validation was not run.
See [gpu-advanced-rendering.md](gpu-advanced-rendering.md) for the `1.129-beta`
view/mip/MSAA details.

## Buffer, image, and sampler descriptions

`BufferDesc`, `ImageDesc`, and `SamplerDesc` in `gpu_types.nrqba` are plain
structs with no backend fields:

```nirqoba
public struct BufferDesc {
    public uint64 size;
    public uint32 usage;
    public int memory_hint;
}

public struct ImageDesc {
    public uint32 width;
    public uint32 height;
    public uint32 depth;
    public uint32 mip_levels;
    public uint32 array_layers;
    public int format;
    public uint32 usage;
    public uint32 samples;
}

public struct SamplerDesc {
    public int min_filter;
    public int mag_filter;
    public int address_u;
    public int address_v;
    public int address_w;
    public float max_lod;
}
```

### Supported usage bits

| Buffer usage | Bit | Image usage | Bit |
|---|---:|---|---:|
| `GPU_BUFFER_USAGE_VERTEX` | `0x01` | `GPU_IMAGE_USAGE_SAMPLED` | `0x01` |
| `GPU_BUFFER_USAGE_INDEX` | `0x02` | `GPU_IMAGE_USAGE_STORAGE` | `0x02` |
| `GPU_BUFFER_USAGE_UNIFORM` | `0x04` | `GPU_IMAGE_USAGE_COLOR_ATTACHMENT` | `0x04` |
| `GPU_BUFFER_USAGE_STORAGE` | `0x08` | `GPU_IMAGE_USAGE_DEPTH_ATTACHMENT` | `0x08` |
| `GPU_BUFFER_USAGE_TRANSFER_SRC` | `0x10` | `GPU_IMAGE_USAGE_TRANSFER_SRC` | `0x10` |
| `GPU_BUFFER_USAGE_TRANSFER_DST` | `0x20` | `GPU_IMAGE_USAGE_TRANSFER_DST` | `0x20` |
| `GPU_BUFFER_USAGE_INDIRECT` | `0x40` | | |

### Formats and layouts

| Format | Bytes/pixel | Storage-capable | Depth | Color target |
|---|---:|:---:|:---:|:---:|
| `GPU_FORMAT_UNKNOWN` (0) | 0 | — | — | — |
| `GPU_FORMAT_RGBA8_UNORM` (1) | 4 | no | no | yes |
| `GPU_FORMAT_RGBA8_SRGB` (2) | 4 | no | no | yes |
| `GPU_FORMAT_BGRA8_UNORM` (3) | 4 | no | no | yes |
| `GPU_FORMAT_R32_UINT` (4) | 4 | yes | no | no |
| `GPU_FORMAT_R32_SFLOAT` (5) | 4 | yes | no | no |
| `GPU_FORMAT_RGBA32_SFLOAT` (6) | 16 | yes | no | no |
| `GPU_FORMAT_D32_SFLOAT` (7) | 4 | no | yes | no |
| `GPU_FORMAT_BGRA8_SRGB` (8) | 4 | no | no | yes |
| `GPU_FORMAT_RG32_SFLOAT` (9) | 8 | no | no | no |
| `GPU_FORMAT_RGB32_SFLOAT` (10) | 12 | no | no | no |
| `GPU_FORMAT_D24_UNORM_S8_UINT` (11) | 4 | no | yes (stencil) | no |
| `GPU_FORMAT_RGBA16_SFLOAT` (12) | 8 | no | no | yes |

Layouts: `GPU_LAYOUT_UNDEFINED` (0), `GENERAL` (1), `COLOR_ATTACHMENT` (2),
`DEPTH_ATTACHMENT` (3), `SHADER_READ_ONLY` (4), `TRANSFER_SRC` (5),
`TRANSFER_DST` (6), `PRESENT` (7).

Image usage rules from `image_format_supports_usage`:

- `GPU_FORMAT_UNKNOWN` supports no usage.
- Depth formats (`D32_SFLOAT`, `D24_UNORM_S8_UINT`) support only `SAMPLED`,
  `DEPTH_ATTACHMENT`, `TRANSFER_SRC`, and `TRANSFER_DST`;
  `format_has_stencil` identifies `D24_UNORM_S8_UINT`.
- Every other known format accepts any combination of the six image usage
  bits. Only the three storage-capable formats may be used with
  `SHADER_WRITE` accesses in the render graph and with storage descriptors.
- `format_is_hdr` covers `RGBA16_SFLOAT`, `RGBA32_SFLOAT`, and
  `RGB32_SFLOAT`.

Image flags: `GPU_IMAGE_FLAG_CUBE_COMPATIBLE` (`0x1`) is passed to
`create_image_ex` for cubemap/cube-array sources. View types are
`GPU_VIEW_TYPE_2D` (0), `2D_ARRAY` (1), `CUBE` (2), `CUBE_ARRAY` (3), and `3D`
(4).

`ImageViewDesc` selects a subresource view:

```nirqoba
public struct ImageViewDesc {
    public GpuHandle image;
    public int view_type;
    public uint32 base_mip;
    public uint32 mip_count;
    public uint32 base_layer;
    public uint32 layer_count;
}
```

`image_view_desc_default(image)` creates a 2D view of mip 0, layer 0 (one mip,
one layer); `image_view_desc_set_type`, `image_view_desc_set_mips`, and
`image_view_desc_set_layers` adjust it. `image_view_desc_valid_for_image`
checks mip/layer ranges and view-shape rules: `2D` requires `depth == 1` and one
layer; `2D_ARRAY` requires `depth == 1`; `3D` requires `depth > 1`, one layer at
base 0; `CUBE` requires a cube-compatible square image with exactly 6 layers
starting at a multiple of 6; `CUBE_ARRAY` requires a cube-compatible image with
a multiple of 6 layers starting at a multiple of 6.

### Validation helpers

- `buffer_desc_valid(desc)` — size non-zero, at least one known usage bit, no
  unknown usage bits.
- `image_desc_valid(desc)` — non-zero width/height/depth/mip_levels/
  array_layers/samples, at least one known usage bit, no unknown usage bits,
  and format/usage compatibility.
- `image_desc_valid_for_limits(desc, limits)` — the above plus 2D/3D/array
  dimension and mip-count checks against `GpuDeviceLimits`
  (`image_mip_count(width, height, depth)`).
- `image_mip_dimension(base, level)` — the dimension of a mip level.
- `image_byte_size(desc)` — `width * height * depth * bytes_per_pixel *
  array_layers`; zero for unknown formats. `mip_levels` is not included.
- `format_byte_size`, `format_is_depth`, `format_has_stencil`,
  `format_is_color_target`, `format_is_storage_capable`, `format_is_hdr`,
  `format_is_srgb`.

The CPU registry (`ResourceRegistry.create_buffer/create_image`) applies these
validators and returns `GPU_ERR_INVALID_ARGUMENT` (1) on failure. The Vulkan
backend applies them first, then adds device constraints (known format,
`array_layers == 1` for 3D images) and returns `GPU_ERR_UNSUPPORTED` (10) for
an unmapped format. `create_image(ImageDesc)` keeps the pre-1.129 contract:
`samples != 1` returns `GPU_ERR_UNSUPPORTED`. `create_image_ex(ImageDesc,
image_flags)` supports sample counts `1/2/4/8/16/32/64` (validated through
`vkGetPhysicalDeviceImageFormatProperties`; an unsupported count or format
returns `GPU_ERR_UNSUPPORTED`, dimensions/mips/layers beyond device limits
return `GPU_ERR_DEVICE_LIMIT` (45), unknown flags or `depth > 1` with
`array_layers != 1` return `GPU_ERR_INVALID_ARGUMENT`).

`VulkanGpu.format_support(format)` returns `GpuFormatSupport`: `supported`,
`buffer_vertex`, `linear_filter`, `sampled_image`, `storage_image`,
`color_attachment`, `depth_attachment`, `blend`, `transfer_src`,
`transfer_dst`, `blit_src`, and `blit_dst`. `format_usage_supported(format,
usage)` checks the usage bits against that support.

## Descriptor layouts

A `DescriptorLayout` is an ordered binding declaration independent of any
backend handle.

```nirqoba
public struct DescriptorBinding {
    public uint32 binding;
    public int kind;
    public uint32 count;
    public uint32 stages;
}
```

`descriptor_binding_valid` accepts only:

- a known kind: `GPU_DESCRIPTOR_UNIFORM_BUFFER` (1),
  `GPU_DESCRIPTOR_STORAGE_BUFFER` (2), `GPU_DESCRIPTOR_SAMPLED_IMAGE` (3),
  `GPU_DESCRIPTOR_STORAGE_IMAGE` (4), `GPU_DESCRIPTOR_SAMPLER` (5),
  `GPU_DESCRIPTOR_COMBINED_IMAGE_SAMPLER` (6);
- `count == 1` — descriptor arrays are rejected with
  `GPU_ERR_DESCRIPTOR_BINDING` (14) in this version;
- at least one of `GPU_SHADER_VERTEX | GPU_SHADER_FRAGMENT | GPU_SHADER_COMPUTE`,
  and no other stage bits.

`DescriptorLayout` API:

| Method | Result |
|---|---|
| `create(capacity)` | Capacity `1..4096`; else `GPU_ERR_INVALID_ARGUMENT` |
| `add_binding(binding)` | Rejects invalid bindings and duplicate binding numbers with `GPU_ERR_DESCRIPTOR_BINDING` (14); capacity overflow → `GPU_ERR_CAPACITY` (24); mixes binding number, kind, count, and stages into the signature one byte lane at a time |
| `binding_count()`, `binding_at(index)`, `binding_unchecked(index)`, `find_binding(number)` | Accessors; `find_binding` returns `-1` when absent |
| `signature()` | FNV-1a 64-bit signature over added bindings in declaration order |
| `compatible_with(other)` | Same binding numbers, kinds, counts, and stages, regardless of the order they were added |

`layout_signature` values are stable across runs because they never hash struct
padding or host-endian multi-byte values.

## Descriptor pools and sets

```nirqoba
public struct DescriptorWrite {
    public uint32 binding;
    public int kind;
    public GpuHandle resource;
    public GpuHandle sampler;
    public uint64 offset;
    public uint64 range;
}
```

`DescriptorPool.create(borrow ptr DescriptorLayout layout, int max_sets)`
copies the layout's bindings and signature, allocates `max_sets` set slots
(`1..1048576`, else `GPU_ERR_INVALID_ARGUMENT`), and rejects a layout with no
bindings (`GPU_ERR_DESCRIPTOR_BINDING`).

Set handles are generation-tagged:

- `allocate_set()` returns the lowest free slot with the next generation
  (`GPU_ERR_CAPACITY` when full).
- `allocate_batch(count)` allocates `count` sets atomically: any failure rolls
  every set allocated by that call back, leaving the pool as it was. `count <= 0`
  is `GPU_ERR_INVALID_ARGUMENT`; asking for more than the free capacity is
  `GPU_ERR_CAPACITY`.
- `release_set(handle)` frees the slot; releasing a freed slot returns
  `GPU_ERR_DOUBLE_RELEASE` (4).
- `set_status(handle)` returns `GPU_OK`, `GPU_ERR_STALE_HANDLE` (3) for an old
  generation, `GPU_ERR_USE_AFTER_RELEASE` (5) for a freed slot, or
  `GPU_ERR_INVALID_HANDLE` (2).
- `reset()` frees every slot but keeps the pool usable; handles issued before
  the reset report `GPU_ERR_USE_AFTER_RELEASE` until their slot is allocated
  again. Returns the number of released sets.
- `shutdown()` resets and marks the pool unusable; returns the released count.
  A second call returns `0`.

### Writing descriptors

`update_set(borrow ptr ResourceRegistry registry, GpuHandle set, DescriptorWrite write)`
validates the write through the shared `validate_descriptor_write` function and
records it. Re-writing a binding replaces its previous value, keeping binding
order deterministic. `write_count`, `update_count`, `binding_written`,
`write_at`, `applied_writes`, `rejected_writes`, `allocated_sets`,
`total_allocations`, `peak_sets`, and `reuse_count` expose the pool's state.

Shared validation rules (`validate_descriptor_write`, used by both the CPU pool
and the Vulkan backend):

| Condition | Status |
|---|---|
| `write.kind != binding.kind` | `GPU_ERR_DESCRIPTOR_TYPE` (11) |
| Null `write.resource` | `GPU_ERR_INVALID_HANDLE` (2) |
| Resource handle stale / released / unknown | `handle_status` result (3 / 5 / 2) |
| Binding has no draw/compute stage bits | `GPU_ERR_DESCRIPTOR_BINDING` (14) |
| Buffer descriptor targeting a non-buffer resource | `GPU_ERR_DESCRIPTOR_TYPE` (11) |
| Uniform buffer without `GPU_BUFFER_USAGE_UNIFORM`, or storage buffer without `GPU_BUFFER_USAGE_STORAGE` | `GPU_ERR_DESCRIPTOR_USAGE` (13) |
| `offset >= buffer.size`, or non-zero `range > size - offset` | `GPU_ERR_DESCRIPTOR_USAGE` (13) |
| Image descriptor targeting neither `GPU_KIND_IMAGE` nor `GPU_KIND_IMAGE_VIEW` | `GPU_ERR_DESCRIPTOR_TYPE` (11) |
| Sampled / combined image on an image without `GPU_IMAGE_USAGE_SAMPLED` | `GPU_ERR_DESCRIPTOR_USAGE` (13) |
| Storage image on an image without `GPU_IMAGE_USAGE_STORAGE` | `GPU_ERR_DESCRIPTOR_USAGE` (13) |
| Storage image on a format that is not storage-capable | `GPU_ERR_DESCRIPTOR_FORMAT` (12) |
| Combined image sampler with null sampler | `GPU_ERR_DESCRIPTOR_TYPE` (11) |
| Combined image sampler with stale/released sampler handle | `handle_status` result |
| Combined image sampler whose sampler handle is not `GPU_KIND_SAMPLER` | `GPU_ERR_DESCRIPTOR_TYPE` (11) |
| Sampler descriptor whose resource is not `GPU_KIND_SAMPLER` | `GPU_ERR_DESCRIPTOR_TYPE` (11) |
| Write binding number not declared by the layout (pool check) | `GPU_ERR_DESCRIPTOR_BINDING` (14) |
| Set handle stale / released / unknown | `set_status` result (3 / 5 / 2) |

Image-view resources are accepted for image descriptors; the view's usage is not
re-checked at write time in this version (see
[gpu-limitations.md](gpu-limitations.md)).

## Vulkan backend mapping

`VulkanGpu` exposes the backend counterparts:

| Call | Behaviour |
|---|---|
| `create_buffer(BufferDesc)` | Validates, creates `VkBuffer` + memory for the requested hint, records slot + native token |
| `create_image(ImageDesc)` | Validates, rejects `samples != 1` with `GPU_ERR_UNSUPPORTED` (10), creates `VkImage` + memory |
| `create_image_ex(ImageDesc, image_flags)` | Extended creation with sample counts up to device support and `GPU_IMAGE_FLAG_CUBE_COMPATIBLE`; checks limits and format support (see above) |
| `create_image_view(image)` | Creates a view and records a dependency on the image (release image first → `GPU_ERR_DEPENDENCY` 7) |
| `create_image_view_ex(ImageViewDesc)` | Subresource/cube/array/3D view validated by `image_view_desc_valid_for_image`; records a dependency on the image |
| `generate_mipmaps(image)` | Blit-based mip chain generation for color 2D/array/cube images with `mip_levels > 1`; rejects depth images and formats without blit support (`GPU_ERR_UNSUPPORTED`), leaves the image `SHADER_READ_ONLY` when sampled or `TRANSFER_SRC` otherwise |
| `readback_image_mip(image, mip, base_layer, layer_count, out, byte_count)` | Reads one mip level over a layer range from a 2D/array/cube image (exact byte count, `TRANSFER_SRC` usage) |
| `format_support(format)` / `format_usage_supported(format, usage)` | Queries `GpuFormatSupport` flags (including blit bits) and usage support |
| `create_sampler(SamplerDesc)` | Validates filter (`GPU_FILTER_NEAREST`/`GPU_FILTER_LINEAR`), address mode (`GPU_ADDRESS_*`), `max_lod >= 0`; creates `VkSampler` |
| `create_descriptor_layout(borrow ptr DescriptorLayout)` | Native `VkDescriptorSetLayout`; up to `VULKAN_GPU_MAX_DESC_BINDINGS = 16` bindings |
| `create_descriptor_pool(layout_handle, max_sets)` | Native `VkDescriptorPool` bound to the layout handle |
| `allocate_descriptor_set(pool_handle)` | Native set allocation recorded as `GPU_KIND_DESCRIPTOR_SET` |
| `update_descriptor_set(registry, set, write)` | Runs `validate_descriptor_write` and writes the native descriptor |
| `free_descriptor_set(set)` | Frees the native set and updates the registry |
| `release_resource(handle)` / `retire_resource(handle, serial)` / `reclaim(serial)` | Registry lifecycle with native destruction |

Translation helpers in `gpu_types` (`format_to_vulkan`,
`buffer_usage_to_vulkan`, `image_usage_to_vulkan`, `layout_to_vulkan`) map the
shared vocabulary to Vulkan numeric values; the Vulkan backend's
`vk_layout_for`, `vk_stage_mask_for`, and `vk_access_mask_for` do the same for
barriers.

Resources are created with concurrent sharing across the selected queue families
when more than one exists, so backend transfers do not rely on implicit
ownership handoffs. Explicit cross-queue barriers are still validated and
applied (see [gpu-synchronization.md](gpu-synchronization.md)).

## Example

```nirqoba
let DescriptorLayout layout = match DescriptorLayout.create(2) {
    Result.Ok(DescriptorLayout l) => l,
    Result.Err(int err) => { return; }
};
let bool added = match layout.add_binding(DescriptorBinding {
    binding: 0 as uint32,
    kind: GPU_DESCRIPTOR_STORAGE_BUFFER,
    count: 1 as uint32,
    stages: GPU_SHADER_COMPUTE
}) { case Result.Ok(bool ok): { ok; } case Result.Err(int e): { false; } };

let DescriptorPool pool = match DescriptorPool.create(&layout, 4) {
    Result.Ok(DescriptorPool p) => p,
    Result.Err(int err) => { return; }
};
let GpuHandle set = match pool.allocate_set() {
    Result.Ok(GpuHandle h) => h,
    Result.Err(int err) => { return; }
};
let int status = match pool.update_set(&registry, set, DescriptorWrite {
    binding: 0 as uint32,
    kind: GPU_DESCRIPTOR_STORAGE_BUFFER,
    resource: storage_buffer,
    sampler: handle_null(),
    offset: 0 as uint64,
    range: 0 as uint64
}) { case Result.Ok(bool ok): { 0; } case Result.Err(int e): { e; } };
```

(The fixture sources under `tests/integration/` are the authoritative compilable
examples; the snippet above mirrors their idioms.)

## Fixture evidence

- `gpu_descriptor_validation` (CPU): binding validation, layout signatures and
  order-independent compatibility, pool allocation/batch rollback, every
  `validate_descriptor_write` failure class, re-write replacement, reset and
  shutdown, stats counters — 52 expected lines, all passing.
- `gpu_vulkan_resources` (real GPU): buffer hints, invalid buffer/image
  descriptions (`GPU_ERR_UNSUPPORTED` 10 for multisampling and storage usage on
  a non-storage format where applicable), image view creation, view/image
  dependency ordering (7, 0, 0), capacity boundaries (`VulkanGpu.create(31)`
  and `(4097)` → 1; capacity 32 holds 31 resources and rejects the 32nd with
  24).
- `gpu_vulkan_sync_graph` (real GPU): storage buffer and storage image
  descriptors exercised through graph barriers on `R32_SFLOAT` 4×4 image.
- `gpu_vulkan_compute` (real GPU): one storage-buffer binding at set 0,
  binding 0, compute stage.
- `gpu_vulkan_capabilities` (real GPU): capability/limit and format-support
  discovery.
- `gpu_vulkan_cubemap_mips` and `gpu_vulkan_texture_array_cube` (real GPU):
  subresource views, cube-compatible images, mip generation, per-mip readback,
  and sampling array/cube views.

## Related guides

- [gpu-ownership-and-lifetime.md](gpu-ownership-and-lifetime.md)
- [gpu-render-graph.md](gpu-render-graph.md)
- [gpu-synchronization.md](gpu-synchronization.md)
- [gpu-advanced-rendering.md](gpu-advanced-rendering.md)
- [gpu-diagnostics.md](gpu-diagnostics.md)
