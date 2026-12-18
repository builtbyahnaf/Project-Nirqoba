# Hashing Benchmark

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This directory measures the V2 Micro-Phase 3 hashing module
(`lib/std/hash.nrqba`). The benchmark is reproducible and runs on Windows x64
with the existing `nirqoba` compiler and standard library. It adds no external
dependencies.

## Run

```powershell
python benchmarks/hashing/run_benchmark.py
```

The runner builds `main.nrqba` with `-O2` and writes `results.json`. It checks
input sizes, iteration counts, loop checksums and the expected SHA-256 and
SHA-512 digests (computed independently with Python `hashlib`) before recording
results.

## Workload

One fixed input pattern is used everywhere:

```text
byte[i] = (i * 37 + 11) % 256
```

| Workload | Input | Iterations | Total bytes hashed |
|---|---:|---:|---:|
| Small one-shot | 64 bytes | 1000 | 64,000 |
| Medium one-shot | 65,536 bytes | 16 | 1,048,576 |
| Large one-shot | 1,048,576 bytes | 4 | 4,194,304 |
| Incremental | 256 updates of 4,096 bytes | 2 | 2,097,152 |
| File hashing | 1,048,576-byte temporary file | 4 | 4,194,304 |

- Small, medium and large runs time one-shot `sha256` / `sha512` calls. Each
  call allocates and releases a context, so the small result includes context
  lifecycle overhead. Digest values have no heap text allocation, so they add
  only value copies.
- The incremental run times context creation, 256 `update` calls of 4 KiB, and
  `finalize`, repeated twice.
- File runs time `sha256_file_with_buffer` / `sha512_file_with_buffer` over a
  temporary file with the same 1 MiB payload. The timed region includes file
  open, chunk reads, hashing, chunk-list cleanup and close.
- `results.json` derives filesystem overlap by subtracting the in-memory 1 MiB
  one-shot latency from the file latency for the same payload and iteration
  count.

## Measured Baseline

Environment recorded by `results.json`:

- Compiler: `build/msvc-dev/bin/nirqoba.exe`, `Nirqoba version 1.008-beta`
- Configuration: `RelWithDebInfo`, benchmark compile flag `-O2`
- Platform: `win32`, AMD64
- CPU: `Intel64 Family 6 Model 154 Stepping 4, GenuineIntel`
- Logical CPUs: 12
- Measured at: 2026-12-18 (UTC)

| Workload | Algorithm | Time (us) | Throughput (MiB/s) | Latency (us/hash) |
|---|---|---:|---:|---:|
| Small, 64 B x 1000 | SHA-256 | 716 | 85.25 | 0.716 |
| Small, 64 B x 1000 | SHA-512 | 373 | 163.63 | 0.373 |
| Medium, 64 KiB x 16 | SHA-256 | 4,936 | 202.59 | 308.500 |
| Medium, 64 KiB x 16 | SHA-512 | 2,619 | 381.83 | 163.688 |
| Large, 1 MiB x 4 | SHA-256 | 19,099 | 209.44 | 4,774.75 |
| Large, 1 MiB x 4 | SHA-512 | 9,098 | 439.66 | 2,274.50 |
| Incremental, 4 KiB x 256 x 2 | SHA-256 | 9,193 | 217.56 | - |
| Incremental, 4 KiB x 256 x 2 | SHA-512 | 4,009 | 498.88 | - |
| File, 4 KiB buffer x 4 | SHA-256 | 35,773 | 111.82 | 8,943.25 |
| File, 16 KiB buffer x 4 | SHA-256 | 23,318 | 171.54 | 5,829.50 |
| File, 64 KiB buffer x 4 | SHA-256 | 24,833 | 161.08 | 6,208.25 |
| File, 4 KiB buffer x 4 | SHA-512 | 14,197 | 281.75 | 3,549.25 |
| File, 64 KiB buffer x 4 | SHA-512 | 16,879 | 236.98 | 4,219.75 |

Separated filesystem and streaming overhead for the 1 MiB payload:

| Workload | Overhead vs in-memory one-shot (us/hash) |
|---|---:|
| SHA-256, 4 KiB buffer | 4,168.50 |
| SHA-256, 16 KiB buffer | 1,054.75 |
| SHA-256, 64 KiB buffer | 1,433.50 |
| SHA-512, 4 KiB buffer | 1,274.75 |
| SHA-512, 64 KiB buffer | 1,945.25 |

The file overhead numbers are derived differences, not a separate filesystem
microbenchmark. They include open, read, copy into `List<uint8>`, cleanup and
close costs. Run-to-run variance on a shared machine can make these differences
move; the raw timings in `results.json` are the source of truth.

On this machine the portable SHA-512 path measured higher throughput than the
portable SHA-256 path. The SHA-256 implementation keeps 32-bit words in `uint64`
storage and masks after each arithmetic step, while SHA-512 uses native 64-bit
wrapping arithmetic. Both remain portable baselines; no SHA instruction-set
acceleration is used.

## Notes

- Throughput uses MiB/s (1 MiB = 1,048,576 bytes).
- Latency is total time divided by iterations.
- The benchmark checks the last digest values against independent Python
  `hashlib` results for the large and incremental inputs.
- No hardware acceleration is enabled or claimed for this baseline.
- To compare a change, run the same command on the same machine and check the
  raw values in `results.json`.
