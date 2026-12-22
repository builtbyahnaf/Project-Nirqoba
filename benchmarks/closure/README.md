# Closure Capture and Invocation Benchmark

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This directory measures V2 Micro-Phase 16 (`1.064-beta`): the compile-time,
code-size and runtime cost of closures that capture values by value and by
mutable cell, compared with a direct hand-written baseline that passes the same
values explicitly.

## Run

```powershell
python benchmarks/closure/run_benchmark.py --runs 7
```

The runner alternates between two `nirqoba build ... -O2` invocations and times
each complete compiler process with `time.perf_counter()`. It warms both
sources first, then repeats `--runs` measured compilations of each source. It
also runs both generated executables repeatedly, checks their deterministic
checksums and output fields, records executable byte sizes, and writes
`results.json`.

## Workload

`main.nrqba` creates three immutable value captures (`a = 11`, `b = 22`,
`c = 33`) and one mutable cell capture (`counter = 0`). Four closures are
created: three read an immutable capture and add their argument, and one
updates `counter` and returns it. The loop runs 200,000 iterations, invoking all
four closures each iteration (800,000 invocations total) and accumulating the
results modulo `1,000,003`. `baseline.nrqba` writes the equivalent arithmetic
with explicit function parameters for the immutable values and a caller-owned
counter for the mutable capture.

| Work | Detail |
|---|---|
| `capture_invocation_cycles` | 200,000 iterations over four closures or direct calls |
| Capture modes | 3 immutable by-value captures, 1 mutable cell capture |
| Invocations per run | 800,000 |
| Compile comparison | Full compiler invocation, `-O2`, warm process cache, alternating order |
| Deterministic checksum | `31962`, identical across all runs and the baseline |
| Deterministic output | `iterations=200000`, `closures=4` |

## Measured Baseline

Environment recorded in `results.json`:

- Compiler: `build/msvc-dev/bin/nirqoba.exe`, target label `1.064-beta`
- Configuration: `RelWithDebInfo`, benchmark compile flag `-O2`
- Platform: `Windows-11-10.0.26300-SP0`
- Runs: 7 compile repetitions and 7 runtime runs per source
- Timers: `time.perf_counter()` for compilation, `time.cycles()` for runtime

| Metric | Median | Min | Max | Notes |
|---|---:|---:|---:|---|
| Closure compile time | 180.578 ms | 175.649 ms | 190.401 ms | `main.nrqba` |
| Direct baseline compile time | 155.037 ms | 146.579 ms | 165.878 ms | `baseline.nrqba` |
| Compile-time delta | 25.541 ms | - | - | `1.1647x` the baseline median |
| Generated executable size | 207,872 bytes | - | - | Baseline: 122,368 bytes (`1.6987x`) |
| Closure workload runtime | 4,600,602 cycles | 4,342,250 | 4,755,355 | 800,000 closure invocations |
| Baseline workload runtime | 2,754,901 cycles | 2,611,617 | 2,931,192 | 800,000 direct calls/inline counter updates |
| Cycles per invocation | 5.7508 | - | - | Baseline: 3.4436 |

The compile-time delta is the median total process cost of compiling the
closure workload minus the median total process cost of compiling the direct
baseline; both include compiler startup and output writing. The executable-size
and runtime differences include the closure environment/cell setup and
indirect invocation paths exercised by this workload. These numbers describe
this capture/invocation benchmark on this machine and build only; no universal
closure cost or speedup is claimed.
