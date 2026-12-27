# NVE Compile-Time and Memory Benchmark (`1.163-beta` / `1.171-beta` / `1.181-beta`)

This benchmark compares the candidate compiler (NVE Phase 4 contracts in
`1.163-beta`; Phase 5 rejection engine in `1.171-beta`; Phase 6.1 provenance
coverage closure in `1.181-beta`) against the `1.155-beta` baseline (commit
`1a86180b`) for compilation time and peak process working set. It measures
ordinary code without `verify` blocks plus verification and provenance
corpora of increasing contract/policy/catalog complexity.

Historical and milestone measurements:

- `results.json`: `1.163-beta` candidate versus the `1.155-beta` baseline
  (Phase 4 corpora, median of 7 runs).
- `results-1.171-beta.json`: `1.171-beta` candidate versus the same `1.155-beta`
  baseline (Phase 4 corpora plus the new reject-heavy corpus, median of 11 runs
  with 2 warmups because the shared host showed multi-run timing noise).
- `results-1.181-beta.json`: `1.181-beta` candidate versus the same baseline
  (adds the provenance-heavy corpus of 60 sanitizer helpers and 60 URL-building
  handlers with 180 reviewed sanitizer/component calls).

## Corpora

`run_benchmark.py` generates five fixed source files; SHA-256 digests and
function/obligation counts are recorded in the results JSON.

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
5. **Reject-heavy** (`reject_heavy_program`, added for `1.171-beta`): the same
   function bodies as the contract-heavy corpus, each with two `reject`
   clauses and one standalone `reject { forbid ...; }` clause over a locally
   known constant (360 rejection obligations). All predicates are provably
   false at their clause points, so the corpus measures accepted rejection
   analysis and manifest V3 handling without any runtime code.
6. **Provenance-heavy** (`provenance_heavy_program`, added for `1.181-beta`):
   60 `clean_*` helpers call `sanitize.path_segment` and 60 `handle_*`
   functions call their helper, then build a URL with
   `sanitize.url_path_segment`/`sanitize.url_query_value` and `url.from_parts`
   using dynamic input; `main` calls every handler (121 functions, 180
   reviewed sanitizer/component calls). This exercises interprocedural
   summaries, catalog contracts and per-context sanitizer requirements.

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
- `reject_heavy_program_check` and `reject_heavy_program_build_o2_ir`:
  candidate only.
- `provenance_heavy_program_check` and `provenance_heavy_program_build_o2_ir`:
  candidate only.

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
- Results are written to the path given by `--out` (default
  `benchmarks/nve/results.json`; use `benchmarks/nve/results-1.171-beta.json`
  for the Phase 5 milestone). Values depend on the host, build configuration,
  and background load; treat the JSON as the measured record for that milestone
  on this machine, not as a portable performance guarantee. Single-run host
  noise can exceed small differences (the `1.171-beta` run used 11 repetitions
  and 2 warmups for this reason).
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
  --out benchmarks/nve/results-1.181-beta.json
```

The script exits non-zero if a compiler is missing, a workload fails, or it is
run on a non-Windows host (peak working-set counters are Windows-specific).

## NVE Phase 8.1 memory safety benchmark (`1.189-beta`)

`run_memory_benchmark.py` measures three memory-access programs under `-O2`
with 1,000,000 loop iterations (median of 7 timed runs after one warmup):

1. **unverified** — a function returning a constant index into a fixed array
   with no `verify` clause, so no NVE memory analysis runs and no guard exists.
2. **statically_proven** — the same body inside a `verify runtime` function.
   The constant index is proven in bounds, `runtime_enforced=0`, no guard is
   emitted, and executable size and runtime are compared with unverified.
3. **runtime_guarded** — the same body indexed by an unknown parameter. The
   bounds obligation becomes `runtime_enforced`, one `nrq_nve_guard` call is
   bound to the indexed access, and the guard executes on every call.

For each program the script records the `NIRQOBA_MEMORY_STATS=1` check line
(functions analysed, obligations generated, runtime-enforced count), optimized
IR guard call sites and declarations, executable size, compile wall time, run
wall time, and peak working set. The measured record is
`results-memory-1.189-beta.json`; it is a single-host relative comparison, not
a portable performance guarantee. The statically proven path records
`executable_bytes_delta=0` and zero guard call sites versus unverified, while
the guarded path adds one guard call site and a 7,168-byte executable
difference on Windows x64.

```powershell
python benchmarks/nve/run_memory_benchmark.py `
  --compiler build\msvc-dev\bin\nirqoba.exe `
  --output benchmarks/nve/results-memory-1.189-beta.json --runs 7
```
