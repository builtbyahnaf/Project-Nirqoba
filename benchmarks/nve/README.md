# NVE Compile-Time and Memory Benchmark (`1.159-beta`)

This benchmark compares the `1.159-beta` candidate compiler against the
`1.155-beta` baseline (commit `1a86180b`) for compilation time and peak process
working set. It also measures the cost of the static verification engine on a
verified variant of the same deterministic corpus.

## Corpus

`run_benchmark.py` generates a fixed 120-function scalar program with
arithmetic, branches, mutation and constant-bounded loops. The verified variant
adds three proven obligations per function plus one proven obligation in `main`
(361 obligations total). The same generated source is used for every compiler
and repetition; SHA-256 digests of both sources are recorded in `results.json`.

## Workloads

1. `baseline_program_check`: `nirqoba check baseline_program.nrqba`
2. `baseline_program_build_o2_ir`:
   `nirqoba build baseline_program.nrqba --emit=llvm-raw -O2`
3. `verified_program_check`: candidate compiler only
4. `verified_program_build_o2_ir`: candidate compiler only

Workloads 1 and 2 are measured for both compilers; the difference is the
overhead of the NVE-capable compiler on code without `verify` blocks. Workloads
3 and 4 measure the static verifier and manifest/IR emission cost on verified
code. The baseline compiler predates NVE and cannot compile the verified variant.

## Method

- One warmup run is discarded, then seven timed runs are recorded per compiler
  and workload.
- Wall time is measured with `time.perf_counter()` around the child process.
- Peak working set is the maximum `PeakWorkingSetSize` reported by
  `GetProcessMemoryInfo` while the child is alive (sampled every 1 ms), in MiB.
- stdout is written to a temporary file; for `build --emit=llvm-raw` its SHA-256
  is recorded to check that repeated runs emit the same IR.
- Results are written to `benchmarks/nve/results.json`. Values depend on the
  host, build configuration and background load; treat `results.json` as the
  measured record for this milestone on this machine, not as a portable
  performance guarantee. Single-run host noise can exceed small differences.

## Build and run

Build the baseline compiler from `1a86180b` in a separate worktree (for example
`build/baseline-1155/bin/nirqoba.exe`), then:

```powershell
python benchmarks/nve/run_benchmark.py `
  --baseline build/baseline-1155/bin/nirqoba.exe `
  --candidate build/msvc-dev/bin/nirqoba.exe
```

The script exits non-zero if a compiler is missing, a workload fails, or it is
run on a non-Windows host (peak working-set counters are Windows-specific).
