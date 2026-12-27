# Opt-In NVE Policy Benchmark (1.193-beta)

This harness measures the compiler-only NVE policy, advisory security warnings,
compile-time analysis, statically proven clauses, runtime-enforced clauses and
hybrid clauses separately. It was added with the `1.193-beta` opt-in NVE
policy work; it does not compare an older compiler binary.

The harness records only measured values on the host where it runs. It never
fabricates a row for an unavailable tool or unmeasured configuration.

## Scenarios

| Row | Source shape | What it exercises |
|---|---|---|
| `ordinary_unverified` | Import-free hot loop; no NVE clauses, no modeled sensitive sink | Ordinary compilation baseline. |
| `ordinary_advisory` | Same hot loop plus a cold uncalled function with `fs.remove_file(input())` | Default advisory policy emits `NRQ4105` (plus unrelated `NRQ4001`) with no runtime guard. Imports `fs`, so compile-time delta also includes standard-module parsing. |
| `compile_time_analysis` | Same hot loop plus a cold function using `sanitize.path_segment(evil_source())` into `fs.remove_file` | Provenance analysis with a reviewed sanitizer; no security warning and no runtime instrumentation. Imports `fs` and `sanitize`, so compile-time delta includes module parsing. |
| `statically_proven` | Import-free hot loop calling a function with `verify runtime { assert limit == 10; }` | Explicit clause proven at compile time; zero guard call sites; one manifest record. |
| `runtime_enforced` | Import-free hot loop calling a function with `verify runtime { assert value > 0; }` | Explicit unresolved runtime clause; one `nrq_nve_guard` call site executes per call. |
| `hybrid` | Import-free hot loop calling a function with `verify hybrid` containing one proven and one unresolved clause | Hybrid resolution: one proven obligation and one runtime guard; two manifest records. |

The hot loop runs 1,000,000 iterations of `total = total + work(1)` and prints
`2000000`. `check` results measure compiler analysis/warning work without
code generation; `build` results measure full compile/link output.

## Matrix coverage and unmeasured rows

| Matrix row | Status |
|---|---|
| Ordinary unverified | Measured for every configuration file. |
| Ordinary with advisories | Measured for every configuration file. |
| Compile-time-only NVE analysis | Measured via the `check` timings and `compile_time_analysis` scenario. |
| Statically proven | Measured for every configuration file. |
| Runtime-enforced | Measured for every configuration file. |
| Hybrid | Measured for every configuration file. |
| Release / LTO | Measured with the Release compiler; the backend already performs whole-program LTO, and `--ipo=aggressive` is recorded as the aggressive whole-program optimization configuration. |
| NCA overhead | **Unmeasured.** NCA is a separate repository and only its advisory integration contract (`docs/nca/INTEGRATION.md`) exists here; no NCA binary is available to run. |

## Measurements

For every scenario and timed run (one warmup discarded, then `--runs` timed
runs, default 7):

- `check` and `build` wall time with `time.perf_counter()` around the child
  process; median, min and max are recorded.
- Peak compiler working set from Windows `GetProcessMemoryInfo`
  (`PeakWorkingSetSize`) on a process handle retained after exit; median and
  maximum across timed runs are recorded. Unavailable on non-Windows hosts.
- Executable size in bytes.
- Optimized `--emit=llvm` IR metrics: `nrq_nve_guard` call sites and
  declarations, `nrq_nve_reject_guard` call sites, `NVE-MANIFEST` markers and
  versions, the manifest record count (for example `[0]` for ordinary code
  and `[1]` for `runtime_enforced`), `!nirqoba.nve` module metadata nodes and
  optimized IR bytes.
- Executable runtime wall time (median/min/max) and loop throughput in
  iterations per second, plus one peak working-set measurement.
- Advisory stderr summary: security-warning line count, `NRQ4105` presence,
  absence of `NRQ3060` and the `nve-policy:` summary line.

Relative deltas use `ordinary_unverified` within the same compiler
configuration. Compile-time and runtime costs are reported separately. These
are single-host measurements; no universal overhead claim follows from them.

## Recorded result files

- `results-windows-relwithdebinfo-1.193-beta.json` — RelWithDebInfo compiler,
  `-O2`.
- `results-windows-release-1.193-beta.json` — Release compiler, `-O2`.
- `results-windows-release-ipo-aggressive-1.193-beta.json` — Release compiler,
  `-O2 --ipo=aggressive`.

Each file embeds the host platform, compiler path, compiler SHA-256 and size,
exact argument forms and methodology notes.

## Build and run

From the repository root on Windows:

```powershell
python benchmarks/nve_policy/run_benchmark.py `
  --compiler build\msvc-dev\bin\nirqoba.exe `
  --output benchmarks/nve_policy/results-windows-relwithdebinfo-1.193-beta.json `
  --runs 7 --configuration-label "RelWithDebInfo compiler, -O2"

python benchmarks/nve_policy/run_benchmark.py `
  --compiler build\msvc-release\bin\nirqoba.exe `
  --output benchmarks/nve_policy/results-windows-release-1.193-beta.json `
  --runs 7 --configuration-label "Release compiler, -O2"

python benchmarks/nve_policy/run_benchmark.py `
  --compiler build\msvc-release\bin\nirqoba.exe `
  --extra-compile-arg=--ipo=aggressive `
  --output benchmarks/nve_policy/results-windows-release-ipo-aggressive-1.193-beta.json `
  --runs 7 --configuration-label "Release compiler, -O2 --ipo=aggressive (whole-program LTO backend)"
```

The script uses only Python's standard library. Temporary sources and outputs
are created under `benchmarks/nve_policy/.run_*` so standard-library module
resolution matches normal Nirqoba builds, and are removed on exit unless
`--keep-temp` is passed.
