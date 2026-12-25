# GPU shader dependency and cache tools example

A CPU-only tour of the shader hot-reload foundations and pipeline caches:

- `ShaderDependencySet` registers `assets/a.spv` and `assets/b.spv`, dedupes
  repeated paths, rejects a third file over capacity, polls the combined
  digest, commits a baseline and sees the next poll as unchanged.
- A dependency on a missing file reports `io_ok` false with a failed index
  while keeping the committed baseline intact, so a transient read error does
  not count as a shader change.
- `GraphicsPipelineCache` and `ComputePipelineCache` drop every entry that
  references a released shader handle through `invalidate_shader`, reject a
  null handle with `GPU_ERR_INVALID_ARGUMENT`, and accept the rebuilt pipeline
  again under the same descriptor key.

No graphics device is created, so this example runs on CPU-only hosts. The
dependency set is the caller-side half of hot reload: poll it between frames,
recompile and recreate pipelines on change, then commit the new baseline.

## Run

From this directory:

```powershell
nirqoba run
```

It ends with `shader_tools_example_ok` and exit code 0. The source is
`src/main.nrqba`; `assets/a.spv` and `assets/b.spv` are the small SPIR-V
files whose digests are tracked.
