# NVE Compile-Time and Memory Benchmark (`1.163-beta`)

This benchmark compares the `1.163-beta` candidate compiler (NVE Phase 4:
contracts, `old()`, invariants, and compositional summaries) against the
`1.155-beta` baseline (commit `1a86180b`) for compilation time and peak process
working set. It measures ordinary code without `verify` blocks plus three
verification corpora of increasing contract complexity.

## Corpora

`run_benchmark.py` generates four fixed source files; SHA-256 digests and
function/obligation counts are recorded in `results.json`.

1. **Ordinary** (`baseline_program`): 120 scalar functions with arithmetic,
   branches, mutation, and constant-bounded loops, plus `main`. No `verify`
   blocks.
2. **Verified** (`verified_program`): the same function bodies with proven
   `require`/`assert` clauses (361 obligations including call sites). Because
   the bodies match the ordinary corpus, its cost is directly comparable.
3. **Contract-heavy** (`contract_heavy_program`): the same function bodies with
   `require x == i`, `assert a == ...`, `ensure old(x) == i`, `ensure x == i`,
   and `ensure a == a` clauses (630 obligations including call sites).
4. **Call-heavy** (`call_heavy_program`): 60 loop-free contract-bearing
   `leaf_*` functions and 60 `mid_*` functions that call them. `main` calls
   every `mid_*` twice, so callee summaries are computed once and reused across
   call sites (540 obligations including call sites).

The same generated source is used for every compiler and repetition.

## Workloads

- `baseline_program_check` and `baseline_program_build_o2_ir`: measured for both
  compilers; the difference is the overhead of the NVE-capable compiler on code
  without `verify` blocks.
- `verified_program_check` and `verified_program_build_o2_ir`: candidate only.
- `contract_heavy_program_check` and `contract_heavy_program_build_o2_ir`:
  candidate only.
- `call_heavy_program_check` and `call_heavy_program_build_o2_ir`: candidate
  only.

The `check` workload is `nirqoba check <source>`. The build workload is
`nirqoba build <source> --out-dir <tmp> --emit=llvm-raw -O2`. The baseline
compiler predates NVE and cannot compile the verification corpora.

## Method

- One warmup run is discarded, then seven timed runs are recorded per compiler
  and workload.
- Wall time is measured with `time.perf_counter()` around the child process;
  the reported value is the median of the timed runs, with min and max kept in
  `results.json`.
- Peak working set is the maximum `PeakWorkingSetSize` reported by
  `GetProcessMemoryInfo` while the child is alive (sampled every 1 ms), in MiB.
  Both the median and the overall peak across samples are recorded.
- stdout is written to a temporary file; for `build --emit=llvm-raw` its SHA-256
  is recorded to check that repeated runs emit the same IR.
- Results are written to `benchmarks/nve/results.json`. Values depend on the
  host, build configuration, and background load; treat `results.json` as the
  measured record for this milestone on this machine, not as a portable
  performance guarantee. Single-run host noise can exceed small differences.
- Soundness is never traded for performance: verification skips contract
  processing for code without `verify` blocks, but every obligation in a
  contract-bearing function is still discharged or reported.

## Build and run

Build the baseline compiler from `1a86180b` in a separate worktree, then from
the repository root:

```powershell
python benchmarks/nve/run_benchmark.py `
  --baseline ..\nirqoba-baseline-1155\build\msvc-dev\bin\nirqoba.exe `
  --candidate build\msvc-dev\bin\nirqoba.exe `
  --out benchmarks/nve/results.json
```

The script exits non-zero if a compiler is missing, a workload fails, or it is
run on a non-Windows host (peak working-set counters are Windows-specific).
