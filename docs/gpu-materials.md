# GPU Material System

`lib/gpu/gpu_material.nrqba` adds a backend-independent material layer on top
of the graphics pipeline descriptions in `gpu_pipeline`. It covers material
descriptions and parameters, fingerprinting and equality, shader/layout binding
validation, variant key expansion, a name-keyed `MaterialLibrary`, and a
`MaterialVariantCache` that maps `(material, variant key)` pairs to graphics
pipeline and layout handles.

The material layer is **CPU-only** in `1.129-beta`: it produces
`GraphicsPipelineDesc` values and manages validated metadata, but the Vulkan
backend does not own a separate material object. Callers create graphics
pipelines from the variant descriptions through the existing
`create_graphics_pipeline` path.

The type is named `GpuMaterialDesc` so it does not collide with the asset
layer's `MaterialDesc`/`RuntimeMaterial` in `gpu_asset`.

## Material descriptions

```nq
let GpuMaterialDesc base = material_desc_default(
    "ground", vertex_shader, fragment_shader, layout);
var GpuMaterialDesc mat = base;
let int rc = material_desc_add_param(
    &mat, material_param_float("roughness", 1));
```

`GpuMaterialDesc` fields:

| Field | Meaning |
|---|---|
| `name_hash`, `name_length` | Hashed material name plus length for collision checks |
| `pipeline` | `GraphicsPipelineDesc` used as the base pipeline state |
| `param_count`, `param_bytes` | Number of declared parameters (`<= 8`) and packed byte size (`<= 512`) |
| `params` | Fixed array of `MaterialParameter` descriptors |

`MaterialParameter` records `name_hash`, `name_length`, `kind`
(`GPU_MATERIAL_PARAM_FLOAT`/`INT`/`UINT`), `components` (`1..4`), and the
assigned `offset`/`size`. Parameters are packed in declaration order with
4-byte alignment; `size = components * 4`. Offsets are assigned by
`material_desc_add_param`.

Helpers:

- `material_param_make(name, kind, components)` — builds a descriptor; invalid
  kind or component count produces `size == 0`, which validators reject.
- `material_param_float/int/uint(name, components)` — typed shorthands.
- `material_param_kind_valid`, `material_param_kind_name`,
  `material_param_empty`, `material_param_valid`, `material_param_equal`.
- `material_desc_default(name, vs, fs, layout)`,
  `material_desc_add_param(&desc, param)`, `material_desc_find_param(desc, hash, length)`,
  `material_desc_param_at(desc, index)`, `material_desc_param_offset(desc, hash, length)`,
  `material_desc_name_matches(desc, name)`.
- `validate_material_desc(desc)` — validates the name, pipeline description and
  parameters; returns `GPU_OK` or `GPU_ERR_MATERIAL` (`46`) plus propagated
  pipeline codes. Missing/empty names and duplicate parameter names are
  rejected. Capacity overflow (more than 8 params or more than 512 packed
  bytes) returns `GPU_ERR_MATERIAL`.
- `material_desc_fingerprint(desc)` and `material_desc_equal(a, b)` — 64-bit
  FNV-1a over the ordered fields and packed parameters, independent of struct
  padding.

## Binding and shader validation

`gpu_material` checks that a material's shaders match its declared layout
before a pipeline is created:

- `validate_material_binding(declared_binding, reflected_binding)` — compares
  descriptor type, binding number, count and shader stages.
- `validate_material_shader_bindings(&layout, &shader)` — checks every
  reflected binding against the layout.
- `validate_material_shaders(&layout, &vertex, &fragment)` — both stages;
  returns `Result<bool, ShaderDiagnostic>`.
- `validate_material_with_shaders(desc, &layout, &vertex, &fragment)` —
  descriptor validation followed by both shader checks.

These reuse `ShaderModule.validate_layout` from `gpu_shader` rather than a
second reflection parser.

## Variant keys

A `MaterialVariantKey` selects pipeline state overrides applied on top of the
material's base pipeline:

| Flag | Field |
|---|---|
| `GPU_MATERIAL_VARIANT_CULL` | `cull_mode` |
| `GPU_MATERIAL_VARIANT_BLEND` | `blend_mode` |
| `GPU_MATERIAL_VARIANT_DEPTH_TEST` | `depth_test` |
| `GPU_MATERIAL_VARIANT_DEPTH_WRITE` | `depth_write` |
| `GPU_MATERIAL_VARIANT_DEPTH_COMPARE` | `depth_compare` |
| `GPU_MATERIAL_VARIANT_POLYGON_MODE` | `polygon_mode` |

`GPU_MATERIAL_VARIANT_ALL` is the union of all flags. Builders
`material_variant_set_cull/blend/depth_test/depth_write/depth_compare/polygon_mode(&key, value)`
set the flag and value (invalid values return `GPU_ERR_MATERIAL` and leave the
key unchanged). Other helpers:

- `material_variant_key_default()`, `material_variant_key_clear(&key)`,
  `material_variant_key_valid(key)`, `material_variant_key_equal(a, b)`,
  `material_variant_key_fingerprint(key)`.
- `material_variant_key_apply(key, base)` — returns a new
  `GraphicsPipelineDesc` with enabled overrides applied.
- `material_variant_pipeline(material, key)` and
  `material_variant_desc(material, key)` — material pipeline/description for
  the variant.
- `material_variant_validate(material, key)` — validates both the material and
  the variant key; an invalid key returns `GPU_ERR_MATERIAL` (`46`), an
  invalid resulting variant returns `GPU_ERR_PIPELINE_TARGET` (`36`).
- `material_variant_fingerprint(material, key)` — combines material and key
  fingerprints.

Unset fields are ignored, so two keys that differ only in an unflagged field
compare equal and hash the same.

## `MaterialLibrary`

`MaterialLibrary.create(capacity)` creates a name-keyed registry of validated
materials (`capacity` `1..1024`; outside that range returns
`GPU_ERR_INVALID_ARGUMENT`). Slots are fixed at creation.

| Method | Behavior |
|---|---|
| `add_material(desc, shader_digest) -> int` | Validates `desc` (invalid code propagated; `GPU_ERR_MATERIAL` for material errors); adds a new name or updates an existing one. Same description and digest is a no-op counted in `unchanged_count`. A full library rejects a new name with `GPU_ERR_CAPACITY` (`24`) and never evicts. |
| `lookup(name) -> MaterialRecord` | Returns `{ found, fingerprint, shader_digest, revision, desc }`; increments hit/miss counters. A miss returns `found == false` and a zero record. |
| `contains(name) -> bool` | Name presence without counters. |
| `invalidate_name(name) -> int` | Removes one material; returns 1 if removed, 0 otherwise. |
| `invalidate_shader(shader_digest) -> int` | Removes every material registered with that shader digest and returns the count. Digest `0` means "untracked" and is ignored. |
| `clear()` | Removes all entries and counts them as invalidations. |
| Accessors | `capacity()`, `entry_count()`, `hit_count()`, `miss_count()`, `insert_count()`, `update_count()`, `unchanged_count()`, `invalidation_count()`, `shader_digest_change_count()`. |

Re-registering a name with a changed description or digest replaces the record
and increments its `revision`. If the digest changed, `shader_digest_change_count`
also advances; this is the intended hook for a hot-reloaded shader build.
The caller supplies the digest (for example the combined digest from
`ShaderDependencySet` after `commit()`, or `ShaderModule.words_hash()`).

## `MaterialVariantCache`

`MaterialVariantCache.create(capacity)` maps validated `(material, variant key)`
pairs to `(pipeline, layout)` handles (`capacity` `1..1024`).

| Method | Behavior |
|---|---|
| `lookup(material, key) -> GpuHandle` | Returns the pipeline handle or a null handle on miss. Invalid key or material returns a null handle without scanning. Hit/miss counters and LRU clock update. |
| `contains(material, key) -> bool` | Presence check without counters. |
| `insert(material, key, pipeline, layout) -> int` | Validates the pair via `material_variant_validate` (invalid key `46`, invalid variant `36`); a null pipeline returns `GPU_ERR_PIPELINE_STATE` (`35`). Replaces the same key or takes a free slot; when full, evicts the least-recently used entry (round-robin tie-break) and counts an eviction. |
| `count_for_material(material) -> int` | Number of cached variants for a material. |
| `invalidate_pipeline(pipeline)`, `invalidate_layout(layout)`, `invalidate_material(material)` | Remove affected entries and return the count; a null handle returns `1` (the `GPU_ERR_INVALID_ARGUMENT` value) without changes. |
| `clear()` | Empties the cache. |
| Accessors | `capacity()`, `entry_count()`, `hit_count()`, `miss_count()`, `insert_count()`, `eviction_count()`, `invalidation_count()`. |

`MaterialVariantCache` mirrors `GraphicsPipelineCache` invalidation so callers
can keep both in sync when a pipeline or layout is released. It does not
allocate pipelines: the caller creates a graphics pipeline from
`material_variant_pipeline(material, key)` and inserts the resulting handle.

## End-to-end flow

1. Define the base `GpuMaterialDesc` with its pipeline description and
   parameters; validate with `validate_material_desc` and, when shader modules
   are loaded, `validate_material_with_shaders`.
2. Register it in `MaterialLibrary` alongside the shader digest.
3. For a draw, choose a `MaterialVariantKey`, look it up in
   `MaterialVariantCache`, and on a miss build the variant pipeline
   description with `material_variant_pipeline`, create the graphics pipeline
   through `VulkanGpu.create_graphics_pipeline`, insert the result, and draw.
4. On shader reload, poll `ShaderDependencySet`; when it reports a change,
   re-register affected materials with the new digest, invalidate variants for
   changed materials, and rebuild pipelines as needed.

## Fixtures and example

| Case | Coverage |
|---|---|
| `tests/integration/positive/gpu_material_basics` | Parameter kinds/validation/packing, descriptor validation, fingerprints/equality, shader/layout binding checks, variant key handling. Ships `make_spirv.py` and small `assets/spv/*.spv` files. |
| `tests/integration/positive/gpu_material_library` | `MaterialLibrary` add/update/digest invalidation/full-capacity rejection, `MaterialVariantCache` insert/lookup/evict/invalidate. |
| `examples/gpu_material_library` (CPU-only) | Runnable walkthrough of parameters, library updates, variant keys and cache invalidation. |

## Limits and deferred work

- No backend material objects, pipeline-layout generation from material
  parameters, or automatic descriptor-set population with material parameter
  blocks. Parameter bytes are metadata; the caller packs and uploads uniform
  data.
- No texture/sampler parameter slots; parameters are scalar/vector
  `float`/`int`/`uint` values up to 512 bytes total.
- Variant keys cover six pipeline state fields; shader permutation keys
  (defines/specialization constants) are not expanded automatically.
- `MaterialLibrary` and `MaterialVariantCache` capacities are fixed and bounded
  at 1024 entries.
- No integration with `gpu_asset`'s `.nrmat` parser beyond sharing the
  pipeline description types.
