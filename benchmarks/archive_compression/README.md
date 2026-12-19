# Archive, Compression and Import Compile-Time Benchmark

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This directory measures the V2 Micro-Phase 4 archive module
(`lib/std/archive.nrqba`), the compression module (`lib/std/compression.nrqba`)
and compile-time unqualified import resolution (`NRQ3042` work in semantic
analysis). The benchmark is reproducible, uses only the existing compiler and
standard library, and adds no external runtime dependency. Python is used by
the harness to validate checksums and to measure compiler invocation time.

## Run

```powershell
python benchmarks/archive_compression/run_benchmark.py
```

The runner:

1. Compiles `main.nrqba` with `-O2` and runs it in a temporary output directory.
2. Parses metric-name / metric-value lines from the program.
3. Verifies input sizes, iteration counts, compressed lengths, archive sizes
   and checksum relationships against independent Python expectations
   (`zlib.crc32` for the generated payload).
4. Verifies the streaming GZIP file round trip writes the expected bytes.
5. Generates 24 synthetic modules with 3 public functions each and measures
   `nirqoba check` for an unqualified-import program and a qualified alias
   program, taking the median of 5 runs.
6. Writes `results.json` with timings, throughput, compressed sizes, import
   compile timings, hardware, compiler version and configuration.

## Workloads

- **Payload:** 65,536 bytes and a 4,096-byte subset, generated from the fixed
  phrase `nirqoba archive compression payload block ` repeated cyclically.
  The pattern is deterministic and highly compressible.
- **CRC-32:** 50 one-shot checksums over the 64 KiB payload.
- **DEFLATE:** 20 deflate operations and 20 inflate operations on the 64 KiB
  payload; 20 each on the 4 KiB subset.
- **GZIP:** 10 in-memory compress/decompress operations on the 64 KiB payload;
  10 each on the 4 KiB subset.
- **ZIP:** 5 create operations, 10 parse-and-read operations and 3 extract
  operations on a single 64 KiB entry in a nested `payload/bench.bin` path.
- **TAR:** 10 create operations, 20 parse-and-read operations and 5 extract
  operations on the same single entry.
- **Directory workload:** ZIP creation and extraction of 4 files (two files in
  each of two directories, `alpha/` and `beta/`), 2 iterations.
- **Streaming GZIP file compression:** 3 iterations on a temporary 64 KiB file
  using 4 KiB and 64 KiB chunk sizes, plus 3 file decompression iterations and
  a full byte comparison of the restored file.
- **Import compile time:** 24 modules, 3 public functions per module (72
  exported functions), comparing unqualified imports (`import gen_mod_N;`) with
  qualified alias imports (`import gen_mod_N as mN;` plus `mN.f(...)`).

## Measured Baseline

Environment recorded by `results.json` on 2026-12-19 (UTC):

- Compiler: `build/msvc-dev/bin/nirqoba.exe` (`Nirqoba version 1.008-beta` at
  measurement time; release label is bumped to `1.011-beta` separately)
- Configuration: `RelWithDebInfo`, benchmark compile flag `-O2`
- Platform: `win32`, AMD64
- CPU: `Intel64 Family 6 Model 154 Stepping 4, GenuineIntel`
- Logical CPUs: 12

### 64 KiB in-memory and archive workloads

| Workload | Iterations | Time (us) | Time per operation (us) | Throughput (MiB/s) | Size (bytes) |
|---|---:|---:|---:|---:|---:|
| CRC-32 | 50 | 6,244 | 124.88 | 500.48 | - |
| DEFLATE compress | 20 | 5,141 | 257.05 | 243.14 | 584 |
| DEFLATE inflate | 20 | 1,818 | 90.90 | 687.57 | - |
| GZIP compress | 10 | 3,568 | 356.80 | 175.17 | 602 |
| GZIP decompress | 10 | 2,349 | 234.90 | 266.07 | - |
| ZIP create | 5 | 2,159 | 431.80 | 144.74 | 716 |
| ZIP parse and read entry | 10 | 2,142 | 214.20 | 291.78 | - |
| ZIP extract | 3 | 5,853 | 1,951.00 | 32.04 | - |
| TAR create | 10 | 3,322 | 332.20 | 188.14 | 67,072 |
| TAR parse and read entry | 20 | 7,478 | 373.90 | 167.16 | - |
| TAR extract | 5 | 8,393 | 1,678.60 | 37.23 | - |

Compression ratios on the fixed payload:

| Payload | DEFLATE output | DEFLATE ratio | GZIP output | GZIP ratio |
|---|---:|---:|---:|---:|
| 4,096 bytes | 78 bytes | 52.5:1 | 96 bytes | 42.7:1 |
| 65,536 bytes | 584 bytes | 112.2:1 | 602 bytes | 108.9:1 |

### 4 KiB small-payload baseline

| Workload | Iterations | Time (us) | Time per operation (us) | Throughput (MiB/s) |
|---|---:|---:|---:|---:|
| DEFLATE compress | 20 | 467 | 23.35 | 167.29 |
| DEFLATE inflate | 20 | 112 | 5.60 | 697.55 |
| GZIP compress | 10 | 436 | 43.60 | 89.59 |
| GZIP decompress | 10 | 150 | 15.00 | 260.42 |

### Directory workload (4 files, 2 directories, 4 KiB each)

| Workload | Iterations | Time (us) | Time per operation (us) | Throughput (MiB/s) | Archive size (bytes) |
|---|---:|---:|---:|---:|---:|
| ZIP create | 2 | 426 | 213.00 | 73.36 | 738 |
| ZIP extract | 2 | 4,002 | 2,001.00 | 7.81 | - |

### GZIP file streaming versus whole-buffer operations

| Workload | Iterations | Time (us) | Time per operation (us) | Throughput (MiB/s) | Output size (bytes) |
|---|---:|---:|---:|---:|---:|
| Whole-buffer GZIP compress (64 KiB) | 10 | 3,568 | 356.80 | 175.17 | 602 |
| Streaming file compress, 4 KiB chunks | 3 | 33,478 | 11,159.33 | 5.60 | 1,536 |
| Streaming file compress, 64 KiB chunks | 3 | 2,062 | 687.33 | 90.93 | 602 |
| File decompression (loads file, writes one output) | 3 | 1,353 | 451.00 | 138.58 | 65,536 |

The 4 KiB streaming path creates 16 GZIP members for the 64 KiB file, so the
output is larger and per-member overhead dominates. The 64 KiB path creates one
member and matches the whole-buffer compressed size. Streaming file compression
reduces peak memory to one chunk plus its compressed member; the decompression
helper is not streaming and materializes the expanded file in memory.

### Import compile-time behavior

| Program | Modules | Exported functions | Repetitions | Median (ms) | Minimum (ms) |
|---|---:|---:|---:|---:|---:|
| Unqualified imports | 24 | 72 | 5 | 33.338 | 32.433 |
| Qualified alias imports | 24 | 72 | 5 | 34.281 | 32.423 |

The first unqualified sample was 115.547 ms (cold start / OS cache effect);
the median and minimum are close to the qualified baseline. In this run
unqualified resolution measured a ratio of 0.972 against qualified alias
imports, so the benchmark does not claim a compile-time speedup. Import
resolution is compile-time only: generated code contains direct references to
the resolved declarations and adds no runtime module lookups.

## Methodology Notes

- Throughput uses MiB/s (`1 MiB = 1,048,576 bytes`). Archive create and extract
  throughput uses expanded input bytes; directory throughput uses 4 files times
  4 KiB per archive.
- Extraction timings include preflight validation/decoding, destination
  directory creation, file writes and cleanup between iterations; they include
  filesystem overhead.
- Memory consumption is not measured with a profiler in this harness. Peak
  memory properties are documented in `docs/compression.md` and
  `docs/archive.md` and backed by the streaming implementation and bounded
  decoding limits.
- Run-to-run variance on a shared machine can change individual timings. The
  raw values in `results.json` are the source of truth.
- Test inputs are generated deterministically by the program and checked by the
  harness; no benchmark result is hand-edited.
- To compare a change, run the same command on the same machine and compare the
  raw `results.json` metrics.
