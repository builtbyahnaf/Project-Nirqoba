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


## NVE Phase 8.2 secret-handling benchmark (`1.197-beta`)

`run_secret_benchmark.py` uses only the Python standard library and measures
compile time, runtime and zeroization separately on Windows x64. Each workload
is generated deterministically and compiled with both `-O2` and
`-O2 --ipo=aggressive`; source SHA-256 digests, median/min/max compile and run
times, executable size, optimized-IR call counts, stderr warning counts and
peak working set (`GetProcessMemoryInfo`) are recorded in
`results-secret-1.197-beta.json`. The saved record is a single-host relative
comparison, not a portable performance guarantee.

Compile-time workloads (15 generated functions plus `main`; median of 5
timed runs after 1 warmup):

1. **`ordinary_unannotated`** — arithmetic/branch functions with no `secret`
   module, no secret API and no NVE clauses.
2. **`advisory_secret_sensitive`** — each function calls `secret.classify`
   and passes the value to `print` under the default `advisory` policy. It
   must emit 15 `NRQ4110` warnings, no errors, 0 NVE guard call sites and no
   secret runtime metadata; compilation succeeds with ordinary codegen.
3. **`explicit_compile_analysis`** — each function classifies, declassifies,
   confirms with `require_public` and prints `redact(...)` under
   `--nve-policy=enforce`. It must compile with 0 warnings and 0 guards.
4. **`secret_enforce_rejected`** — the advisory source compiled with
   `--nve-policy=enforce`. It must fail closed with exit 1, `NRQ3060`, no
   `NRQ4110` fallback and no executable produced.

Runtime workloads (median of 7 timed runs after 1 warmup; 2,000,000 guard
iterations or 200,000 allocation iterations):

1. **`statically_proven_guard`** — `verify runtime` with a constant array
   index and a classified string value under enforce policy; the index
   obligation is proven so 0 `nrq_nve_guard` call sites remain.
2. **`runtime_enforced_guard`** — the same bounds obligation with a dynamic
   index; 1 guarded call site performs one NVE guard per call. This is the
   existing Phase 8.1 control, not secret-specific runtime instrumentation.
3. **`ordinary_alloc_release`** — control using
   `memory.allocate`/`memory.deallocate`.
4. **`sensitive_alloc_cleanup`** — `memory.secure_allocate` followed by
   `memory.secure_release`; release zeroes the tracked allocation before
   deallocation.
5. **`zeroization`** — `memory.secure_allocate`, an explicit
   `memory.secure_zero` pass and `memory.secure_release`. Optimized IR
   must retain the `nrq_memory_secure_zero` and `nrq_memory_secure_release`
   calls; the saved record's `zeroization_survives_ir` field checks this for
   both optimization modes.

The final `1.197-beta` RelWithDebInfo run on Windows AMD64 (compiler reports
`Nirqoba version 1.197-beta`; see the JSON for exact per-workload values and
ranges) recorded median compile times of 156.7/158.4 ms ordinary, 156.1/154.6 ms
advisory secret-sensitive and 167.5/173.5 ms explicit compile-time analysis
(`-O2` / `-O2 --ipo=aggressive`). Advisory secret-sensitive compilation emitted
15 `NRQ4110` warnings with 0 errors, 0 guards and 0 secret runtime metadata
bytes; its executable is 145,408 bytes versus 137,216 bytes ordinary because
the workload uses the `secret` module and string/print support, not because
secret runtime instrumentation is emitted. The reject workload fails closed in
38.5/37.9 ms with `NRQ3060`, no `NRQ4110` fallback and no executable. Runtime
medians were 85.9/88.1 ns per iteration for ordinary allocation/release,
234.2/251.5 ns for sensitive allocation/release (automatic zeroization) and
277.2/242.4 ns for sensitive allocation with an additional explicit zeroization
pass; the extra pass delta was noisy (+43.0/-9.2 ns) on this single host.
Optimized IR verification—not the noisy timing delta—is the evidence that the
zeroization calls are retained (`zeroization_survives_ir` true, with
`nrq_memory_secure_allocate`/`nrq_memory_secure_zero`/`nrq_memory_secure_release`
calls present as expected). The separate statically proven and runtime-enforced
guard controls recorded 100.3/100.5 ns and 25.3/25.5 ns per iteration
respectively; they use different payloads (the statically proven workload also
performs classified string work) and are not a direct overhead ratio. These
figures do not imply zero cost or universal zeroization: copies, aliases,
registers, stack spills, allocator caches, temporary buffers, unmodeled
external libraries, the OS and hardware remain outside any erasure claim.

Run the benchmark from the repository root:

```powershell
python benchmarks/nve/run_secret_benchmark.py `
  --compiler build/msvc-dev/bin/nirqoba.exe `
  --output benchmarks/nve/results-secret-1.197-beta.json
```

The script verifies expected outputs and IR-call invariants and exits non-zero
if a workload fails, a warning count or rejection outcome differs, or the
required secure-runtime calls disappear from optimized IR.

## NVE S3 secret ownership/lifecycle benchmark (`1.242-beta`)

`run_secret_benchmark.py` now also records four S3 lifecycle workloads under
`--nve-policy=enforce`, each with the same 200,000-iteration loop structure
(median of 7 timed runs after 1 warmup, both `-O2` and
`-O2 --ipo=aggressive` on Windows x64):

1. **`s3_ordinary_control`** — `memory.allocate`/`memory.deallocate` control
   with no secret API.
2. **`s3_stdlib_acquire_zero_release`** — `secret.acquire`, an explicit
   `secret.zero`, and `secret.release`.
3. **`s3_stdlib_duplicate`** — `secret.acquire`, `secret.duplicate`, an
   explicit `secret.zero` on the copy, and explicit release of both owners.
4. **`s3_ownership_transfer`** — an `owned secure byte*` passed through a
   helper and returned, then explicitly zeroed and released.

The script checks that each secure lifecycle workload retains the expected
optimized-IR `nrq_memory_secure_allocate`/`nrq_memory_secure_zero`/
`nrq_memory_secure_release` call sites (duplicate requires two allocation and
at least two release call sites). It also fixes secure-runtime call counting to
include tail-call forms and leaves process-handle ownership to `Popen`, so
Python 3.12 no longer prints duplicate-close exceptions.

The saved record is `results-secret-1.242-beta.json`
(`Nirqoba version 1.242-beta`, Windows AMD64, generated with defaults:
5 compile runs, 7 runtime runs, 200,000 allocation iterations, 2,000,000 guard
iterations). Median compile times were 160.7/159.7 ms ordinary, 154.6/158.9 ms
advisory secret-sensitive, 167.4/173.4 ms explicit compile-time analysis and
39.1/39.9 ms for the enforce-rejected workload (`-O2` /
`-O2 --ipo=aggressive`). The advisory workload emitted 15 `NRQ4110` warnings
with 0 errors and 0 guards; the rejected workload failed closed with `NRQ3060`,
no `NRQ4110` fallback and no executable. Secure release added
233.0/228.4 ns per iteration over ordinary allocation/release, and the extra
explicit zero pass added 56.9/62.5 ns on this host. For the S3 workloads, the
ordinary control measured 128.0/133.4 ns per iteration; stdlib
acquire/zero/release measured 405.1/413.2 ns (+277.2/+279.8 ns);
duplicate measured 618.4/694.6 ns (+490.5/+561.2 ns); and ownership transfer
measured 420.4/422.0 ns (+273.1/+288.6 ns). All IR retention checks passed.

These are single-host relative measurements, not portable performance
guarantees. They do not imply zero cost or universal erasure: copies, aliases,
registers, stack spills, temporary buffers, allocator caches, external
libraries, the OS and hardware remain outside any erasure claim.

```powershell
python benchmarks/nve/run_secret_benchmark.py `
  --compiler build/msvc-dev/bin/nirqoba.exe `
  --output benchmarks/nve/results-secret-1.242-beta.json
```
