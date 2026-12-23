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

- Compiler: `build/msvc-dev/bin/nirqoba.exe` (`Nirqoba version 1.011-beta`)
- Configuration: `RelWithDebInfo`, benchmark compile flag `-O2`
- Platform: `win32`, AMD64
- CPU: `Intel64 Family 6 Model 154 Stepping 4, GenuineIntel`
- Logical CPUs: 12

### 64 KiB in-memory and archive workloads

| Workload | Iterations | Time (us) | Time per operation (us) | Throughput (MiB/s) | Size (bytes) |
|---|---:|---:|---:|---:|---:|
| CRC-32 | 50 | 6,977 | 139.54 | 447.90 | - |
| DEFLATE compress | 20 | 2,772 | 138.60 | 450.94 | 584 |
| DEFLATE inflate | 20 | 1,779 | 88.95 | 702.64 | - |
| GZIP compress | 10 | 3,850 | 385.00 | 162.34 | 602 |
| GZIP decompress | 10 | 2,252 | 225.20 | 277.53 | - |
| ZIP create | 5 | 2,075 | 415.00 | 150.60 | 716 |
| ZIP parse and read entry | 10 | 2,293 | 229.30 | 272.57 | - |
| ZIP extract | 3 | 3,405 | 1,135.00 | 55.07 | - |
| TAR create | 10 | 3,400 | 340.00 | 183.82 | 67,072 |
| TAR parse and read entry | 20 | 7,990 | 399.50 | 156.45 | - |
| TAR extract | 5 | 5,971 | 1,194.20 | 52.34 | - |

Compression ratios on the fixed payload:

| Payload | DEFLATE output | DEFLATE ratio | GZIP output | GZIP ratio |
|---|---:|---:|---:|---:|
| 4,096 bytes | 78 bytes | 52.5:1 | 96 bytes | 42.7:1 |
| 65,536 bytes | 584 bytes | 112.2:1 | 602 bytes | 108.9:1 |

### 4 KiB small-payload baseline

| Workload | Iterations | Time (us) | Time per operation (us) | Throughput (MiB/s) |
|---|---:|---:|---:|---:|
| DEFLATE compress | 20 | 480 | 24.00 | 162.76 |
| DEFLATE inflate | 20 | 102 | 5.10 | 765.93 |
| GZIP compress | 10 | 1,020 | 102.00 | 38.30 |
| GZIP decompress | 10 | 122 | 12.20 | 320.18 |

### Directory workload (4 files, 2 directories, 4 KiB each)

| Workload | Iterations | Time (us) | Time per operation (us) | Throughput (MiB/s) | Archive size (bytes) |
|---|---:|---:|---:|---:|---:|
| ZIP create | 2 | 806 | 403.00 | 38.77 | 738 |
| ZIP extract | 2 | 6,173 | 3,086.50 | 5.06 | - |

### GZIP file streaming versus whole-buffer operations

| Workload | Iterations | Time (us) | Time per operation (us) | Throughput (MiB/s) | Output size (bytes) |
|---|---:|---:|---:|---:|---:|
| Whole-buffer GZIP compress (64 KiB) | 10 | 3,850 | 385.00 | 162.34 | 602 |
| Streaming file compress, 4 KiB chunks | 3 | 33,319 | 11,106.33 | 5.63 | 1,536 |
| Streaming file compress, 64 KiB chunks | 3 | 3,232 | 1,077.33 | 58.01 | 602 |
| File decompression (loads file, writes one output) | 3 | 1,707 | 569.00 | 109.84 | 65,536 |

The 4 KiB streaming path creates 16 GZIP members for the 64 KiB file, so the
output is larger and per-member overhead dominates. The 64 KiB path creates one
member and matches the whole-buffer compressed size. Streaming file compression
reduces peak memory to one chunk plus its compressed member; the decompression
helper is not streaming and materializes the expanded file in memory.

### Import compile-time behavior

| Program | Modules | Exported functions | Repetitions | Median (ms) | Minimum (ms) |
|---|---:|---:|---:|---:|---:|
| Unqualified imports | 24 | 72 | 5 | 34.560 | 33.073 |
| Qualified alias imports | 24 | 72 | 5 | 33.115 | 31.888 |

The first unqualified sample was 169.858 ms (cold start / OS cache effect);
the remaining samples were 33.130, 35.197, 33.073 and 34.560 ms. The median and
minimum are close to the qualified baseline. In this refreshed run unqualified
resolution measured a ratio of 1.044 against qualified alias imports (about
1.4 ms median overhead, within run-to-run variance; an earlier run measured
0.972). The benchmark does not claim a compile-time speedup. Import resolution
is compile-time only: generated code contains direct references to the
resolved declarations and adds no runtime module lookups.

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

## Measured Result: Linux `1.098-psi`

Native Linux x86_64 run on 2026-12-23 (UTC), Zorin OS 18.2, Linux
7.0.0-44-generic, Intel Core i5-1235U with 4 logical CPUs, GCC/G++ 13.3.0 and
LLVM/MLIR 23.1.4. The compiler was `build/linux-1098/bin/nirqoba`
(`Nirqoba version 1.098-psi`), `RelWithDebInfo`, benchmark compile flag
`-O2`. Raw timings, checksums, workload metadata and all import samples are
in `results-1.098-linux.json`.

| Workload | Time per operation (us) | Throughput (MiB/s) |
|---|---:|---:|
| CRC-32 | 133.46 | 468.31 |
| DEFLATE compress | 175.30 | 356.53 |
| DEFLATE inflate | 43.05 | 1451.80 |
| GZIP compress | 314.70 | 198.60 |
| GZIP decompress | 210.50 | 296.91 |
| ZIP create | 304.40 | 205.32 |
| ZIP parse and read entry | 290.20 | 215.37 |
| ZIP extract | 1462.00 | 42.75 |
| TAR create | 225.70 | 276.92 |
| TAR parse and read entry | 350.90 | 178.11 |
| TAR extract | 1069.20 | 58.46 |
| ZIP directory create | 143.00 | 109.27 |
| ZIP directory extract | 2493.50 | 6.27 |
| GZIP file compress, 4 KiB chunks | 722.00 | 86.57 |
| GZIP file compress, 64 KiB chunks | 488.00 | 128.07 |
| GZIP file decompress | 232.00 | 269.40 |

Import compile medians (24 modules, 72 exported functions, 5 repetitions):
unqualified `6.198 ms`, qualified alias `6.653 ms` (ratio `0.932`); this is
a single run on a shared host and is not a performance claim. Compressed and
archive sizes matched the historical Windows baseline.
