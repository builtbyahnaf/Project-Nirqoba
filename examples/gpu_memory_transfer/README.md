# GPU memory and transfer planning example

A CPU-only tour of the backend-independent planning helpers in `gpu_util` and
`gpu_memory`:

- transfer range validation and image region sizing,
- a 64x64 RGBA8 mip-chain plan,
- a staging chunk plan for a 1000-byte upload,
- a budget plan built from `GpuMemoryStats` (driver budget, reserve, fit
  checks),
- the first-fit `MemoryPool` suballocator (allocation, fragmentation,
  rejected request, reset),
- the deferred `RetirementQueue` keyed by GPU timeline serials.

No graphics device is created, so this example runs on CPU-only hosts. The
Vulkan backend currently allocates one native allocation per resource; these
planners are provided for callers that want to pre-size pools, batch uploads
against a budget or model deferred reclamation.

## Run

From this directory:

```powershell
nirqoba run
```

It ends with `memory_transfer_example_ok` and exit code 0. The source is
`src/main.nrqba`.
