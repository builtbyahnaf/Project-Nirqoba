# GPU material library example

A CPU-only tour of the backend-independent material layer (`gpu_material`):
packed material parameters, validation and fingerprints, `MaterialLibrary`
registration/update/invalidation, and `MaterialVariantKey` overrides expanded
into graphics pipeline descriptions and cached in `MaterialVariantCache`.

No graphics device is created, so this example runs on CPU-only hosts.

## Run

From this directory:

```powershell
nirqoba run
```

It ends with `material_example_ok` and exit code 0. The source is
`src/main.nrqba`; synthetic `GpuHandle` values stand in for shader, layout and
pipeline handles because the material layer only compares and stores them.
