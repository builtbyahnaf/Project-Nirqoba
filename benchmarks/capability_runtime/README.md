# Runtime Capability Enforcement Benchmark (S2, `1.234-beta`)

Reproducible Windows x64 benchmark for explicit runtime capability mediation.
It measures the direct runtime API next to the runtime-mediated API on the same
machine, build configuration and inputs:

- `env_exists_direct` / `env_exists_mediated` (`env.exists` grant)
- `status_mediated` (registry status lookup)
- `env_read_direct` / `env_read_mediated` (`env.var` grant)
- `fs_read_text_direct` / `fs_read_text_mediated` (`fs.read_text` grant)
- `bind_release` (grant acquisition plus tombstone release)
- 1-thread versus 4-thread mediated `env.exists` throughput (200,000 total
  operations per sample)
- concurrent revocation: 4 worker threads call mediated `env.exists`, then the
  main thread revokes the root and records revoke call time and the worst delay
  until a worker observes the revoked state

Each measured path is warmed up, then sampled 5 times; the reported wall time is
the median of the 5 samples. The benchmark records per-operation:

- wall clock nanoseconds and Windows thread CPU cycles
  (`QueryThreadCycleTime`),
- C++ `operator new` calls (the benchmark replaces global `operator new` /
  `delete`; this counts C++ allocations in the benchmark process and static
  runtime, not C `malloc` buffers returned to callers and not OS allocations),
- process I/O operation deltas from `GetProcessIoCounters` (a coarse count of
  read/write/other I/O operations, not an exact syscall trace).

The deployment allow-list is set to `env.read,env.write,fs.read,fs.write` in a
static initializer before `main` because the NVE runtime snapshot is read once
per process. The benchmark creates and removes one small file in the current
working directory.

## Build

On Windows x64 with the normal MSVC developer build:

```powershell
cmake --build build\msvc-dev --target nirqoba_capability_runtime_bench
```

## Run

Run from a writable directory, for example a temp directory or the repository
root (the temporary file is removed on success):

```powershell
& .\build\msvc-dev\benchmarks\capability_runtime\nirqoba_capability_runtime_bench.exe
```

## Interpretation limits

- This is a shared-host wall-clock benchmark, not a real-time or portable
  performance guarantee. Cycle counts and medians reduce but do not eliminate
  scheduling and frequency-scaling noise; contention and revocation latency are
  especially sensitive to background load.
- File I/O is dominated by the operating system; mediated reads add a second
  file-open/metadata-identity check and one extra C++ allocation in this build.
- The `operator new` hook counts C++ allocations only. C `malloc` output
  buffers (environment values, filesystem text, process output) are not included
  in `cpp_new_per_op`; check the runtime source for those allocations.
- `GetProcessIoCounters` aggregates process-wide I/O; isolated loops keep the
  deltas attributable but they are not a syscall-level profiler.
- The benchmark links the production `nirqoba_runtime` library; the runtime
  capability implementation is qualified on Windows x86_64 only.
