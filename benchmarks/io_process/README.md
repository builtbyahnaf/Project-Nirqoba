# Standard I/O and Process Execution Benchmark

This benchmark measures the standard-stream and process-execution facilities on
the current machine. It records wall-clock times, byte-count checks, and
Windows peak working-set measurements instead of asserting pretested
thresholds.

## Workloads

The benchmark program is compiled once and executed in six modes:

- **`io-write` (stdout throughput)**: standard output is redirected to a file
  while metrics are written to stderr. It measures 20,000 calls of 16 bytes
  (320,000 bytes), 256 calls of 64 KiB (16 MiB), and 50,000 one-byte repeated
  writes (50,000 bytes); total payload written in the mode is 16,690,000 bytes.
- **`io-stderr` (stderr throughput)**: standard error is redirected to a file
  while metrics are written to stdout. It repeats the same small, large and
  repeated write workloads.
- **`process`**: invokes the benchmark executable itself in child modes:
  - 40 runs of a child that exits with code 17 (process startup and exit-code
    propagation).
  - 40 runs capturing small stdout/stderr through `process.Command.run()`.
  - 10 runs capturing 512 KiB on stdout and 512 KiB on stderr simultaneously
    (10 MiB per stream in total) through `run()`.
- **`capture-memory`**: 6 runs capturing 2 MiB on stdout and 2 MiB on stderr
  per run (12,582,912 bytes per stream total) through `run()`; all output is
  held in memory for each completed run.
- **`stream-memory`**: 6 runs of the same 2 MiB-per-stream child, with stdout
  and stderr opened via `stdio_stream()` and drained incrementally with
  `read_stream_bytes` (16 KiB chunks). Unread bytes spill to a runtime spool
  file, so parent memory stays bounded by the chunk window rather than total
  output.
- **`file-memory`**: 6 runs of the same 2 MiB-per-stream child, with
  `redirect_stdout` and `redirect_stderr` writing output files directly (no
  parent-side output buffering); after each run the benchmark checks the file
  sizes match 2 MiB per stream.

Small and large phases include an unmeasured warm-up, and every phase checks
that each write returned success and that captured byte counts match. The
benchmark writes `io_stdout_unbuffered_direct_writes=1` and
`io_stderr_unbuffered_direct_writes=1` to record that the measured API issues
direct OS writes rather than buffered flush cycles. There is no explicit flush
API for standard-stream writes.

For each memory mode, the Python runner opens a query handle to the benchmark
process and records `PeakWorkingSetSize` with `GetProcessMemoryInfo`
(`process_<mode>_peak_working_set_bytes`). This measurement is Windows-only;
other platforms omit the peak fields but still validate timings and byte counts.

## Run

```powershell
python benchmarks/io_process/run_benchmark.py --compiler build/msvc-dev/bin/nirqoba.exe
```

The compiler defaults to `build/msvc-dev/bin/nirqoba.exe`; override with
`--compiler` (relative paths are resolved from the current directory). The
script writes `benchmarks/io_process/results.json` and prints the metrics. It
fails with a nonzero exit status if compilation fails, any correctness flag is
zero, a byte-count check does not match, or (on Windows) a peak working-set
measurement is missing.

## Recorded results (`1.075-beta`, Windows x64)

Snapshot from `results.json` on one Windows machine:

| Metric | Value |
|---|---:|
| `io_stdout_small_ms` (20,000 × 16 B) | 62 |
| `io_stdout_large_ms` (256 × 64 KiB) | 8 |
| `io_stdout_repeat_ms` (50,000 × 1 B) | 149 |
| `io_stderr_small_ms` (20,000 × 16 B) | 58 |
| `io_stderr_large_ms` (256 × 64 KiB) | 16 |
| `io_stderr_repeat_ms` (50,000 × 1 B) | 138 |
| `process_startup_ms` (40 runs) | 1515 |
| `process_capture_small_ms` (40 runs) | 1476 |
| `process_capture_large_ms` (10 runs) | 429 |
| `process_capture_memory_ms` (6 runs) | 322 |
| `process_capture_memory_peak_working_set_bytes` | 22,618,112 |
| `process_stream_memory_ms` (6 runs) | 382 |
| `process_stream_memory_peak_working_set_bytes` | 11,997,184 |
| `process_file_memory_ms` (6 runs) | 275 |
| `process_file_memory_peak_working_set_bytes` | 11,866,112 |

All modes validated their expected byte counts (12,582,912 bytes per stream for
each memory mode) and returned `*_ok=1`.

## Interpretation notes

Milliseconds use `time.monotonic_ms`, so very fast phases can round to `0`.
Throughput is derived from the recorded bytes and milliseconds; results depend
on the machine, filesystem, antivirus/filter drivers, process creation costs,
and spool file I/O. `results.json` is a measured baseline for this phase, not a
portable performance contract. The benchmark does not claim improvements over
another implementation; the pre-phase baseline used Win32 FFI directly from
application code.

The memory comparison is the useful part of the Phase 18 measurements:
in-memory `run()` capture peaks near 22.6 MiB while streamed and file-redirected
modes peak near 12 MiB for the same total output, reflecting that mode 3 only
holds bounded chunks/spool state and mode 4 does not buffer output in the
parent at all. Peak working-set numbers are process-wide, single-run
observations and include the benchmark executable's own baseline memory.
