# Compile-Time Evaluation Benchmark

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This directory measures V2 Micro-Phase 12 (`1.039-beta`): compile-time
evaluation, data transformation and the ordinary-compile impact of moving work
to compile time. It uses the existing compiler, runtime and `time.cycles()`
builtin.

## Run

```powershell
python benchmarks/comptime/run_benchmark.py --runs 7
```

The runner alternates between two `nirqoba build ... -O2` invocations and times
each complete compiler process with `time.perf_counter()`. It warms both
sources first, then repeats `--runs` measured compilations of each source. It
also runs the generated executable repeatedly, checks the deterministic
checksum and output fields, compares them with the ordinary baseline program,
and writes `results.json`.

## Workload

`main.nrqba` uses `comptime` functions to build, insertion-sort and reverse two
64-entry integer tables, collect a struct summary over the table, and evaluate
module-level `static_assert` checks over the folded results, including
introspection builtins. `baseline.nrqba` performs the same runtime loop from
hard-coded tables and constants, so the compile-time measurement isolates the
cost of executing and transforming the tables at compile time. Both programs
read the tables in a 500,000-iteration loop timed with `time.cycles()`.

| Work | Detail |
|---|---|
| `folded_table_lookup_cycles` | 500,000 indexed reads from two folded 64-entry tables |
| Compile-time work | 64-entry generation + insertion sort + reversal + struct summary + static assertions + introspection |
| Compile comparison | Full compiler invocation, `-O2`, warm process cache, alternating order |
| Deterministic checksum | `668786`, identical across all runs and the baseline |
| Deterministic output | `iterations=500000`, `table_size=64`, `table_sum=2035311`, `table_evens=27`, `int_size=8` |

## Measured Baseline

Environment recorded in `results.json`:

- Compiler: `build/msvc-dev/bin/nirqoba.exe`, target label `1.039-beta`
- Configuration: `RelWithDebInfo`, benchmark compile flag `-O2`
- Platform: `Windows-11-10.0.26300-SP0`
- Runs: 7 compile repetitions and 7 runtime runs per source
- Timers: `time.perf_counter()` for compilation, `time.cycles()` for runtime

| Metric | Median | Min | Max | Notes |
|---|---:|---:|---:|---|
| Comptime-heavy compile time | 222.420 ms | 211.773 ms | 227.320 ms | `main.nrqba` |
| Ordinary baseline compile time | 205.746 ms | 201.054 ms | 220.543 ms | `baseline.nrqba`, hard-coded tables |
| Compile-time delta | 16.674 ms | - | - | `1.0810x` the baseline median |
| Folded table lookup | 32,917,795 cycles | 29,900,731 | 33,841,819 | 65.8356 cycles / iteration |

The compile-time delta is the median total process cost of compiling the
comptime-heavy program minus the median total process cost of compiling the
equivalent hard-coded program; both include compiler startup and output
writing. The same 64-element folded tables are materialized by the ordinary
baseline as well, so the delta reflects the added compile-time function
execution, sorting, reversal, summary and assertion work rather than the cost
of lowering folded arrays in general.

No universal speedup or fixed overhead is claimed. Compile and cycle counts
vary with host scheduling, file cache and CPU frequency; the raw samples are
kept in `results.json`.
