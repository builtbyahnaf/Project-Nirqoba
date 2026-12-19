# Standard I/O and Process Execution Benchmark

This benchmark measures V2 Micro-Phase 6 facilities on the current machine. It
records wall-clock times and byte-count checks instead of asserting pretested
thresholds.

## Workloads

The benchmark program is compiled once and executed in three modes:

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

Small and large phases include an unmeasured warm-up, and every phase checks
that each write returned success and that captured byte counts match. The
benchmark writes `io_stdout_unbuffered_direct_writes=1` and
`io_stderr_unbuffered_direct_writes=1` to record that the measured API issues
direct OS writes rather than buffered flush cycles. There is no explicit flush
API for standard-stream writes.

## Run

```powershell
python benchmarks/io_process/run_benchmark.py
```

The compiler defaults to `build/msvc-dev/bin/nirqoba.exe`; override with
`--compiler`. The script writes `benchmarks/io_process/results.json` and prints
the metrics. It fails with a nonzero exit status if compilation fails, any
correctness flag is zero, or a byte-count check does not match.

## Interpretation notes

Milliseconds use `time.monotonic_ms`, so very fast phases can round to `0`.
Throughput is derived from the recorded bytes and milliseconds; results depend
on the machine, filesystem, antivirus/filter drivers, and process creation
costs. `results.json` is the measured baseline for this phase, not a portable
performance contract. The benchmark does not claim improvements over another
implementation; the pre-phase baseline used Win32 FFI directly from application
code.
