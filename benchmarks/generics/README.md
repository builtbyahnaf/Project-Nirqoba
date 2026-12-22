# Generic Programming Benchmark

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This directory measures V2 Micro-Phase 13 (`1.047-beta`): the compile-time
and codegen cost of monomorphizing generic declarations compared with the same
runtime work written as concrete hand-written code. It uses the existing
compiler, runtime and `time.cycles()` builtin.

## Run

```powershell
python benchmarks/generics/run_benchmark.py --runs 7
```

The runner alternates between two `nirqoba build ... -O2` invocations and times
each complete compiler process with `time.perf_counter()`. It warms both
sources first, then repeats `--runs` measured compilations of each source. It
also runs both generated executables repeatedly, checks their deterministic
checksums and output fields, records executable byte sizes, and writes
`results.json`.

## Workload

`main.nrqba` defines 16 record types `R0`..`R15`, each with an `impl Score`
and a concrete `score` method. One generic struct (`Box<T>`) and four generic
function templates (`boxed<T>`, `score_of<T> where T: Score`, `chain<T> where
T: Score`, and an overloaded `pick<T>` pair) are instantiated for all 16 types.
`baseline.nrqba` writes the equivalent structs and `score_of_Rk` /
`chain_Rk` / `pick_Rk` functions concretely. Both programs run the same
200,000-iteration loop that mutates every record and accumulates the results
modulo `1,000,003`.

| Work | Detail |
|---|---|
| `compiled_workload_cycles` | 200,000 iterations over 16 record values, generic calls or hand-written calls |
| Generic templates | `Box<T>`, `boxed<T>`, `score_of<T> where T: Score`, `chain<T> where T: Score`, `pick<T>` overload set (unconstrained + bounded) |
| Generic instantiations | 16 per template family |
| Compile comparison | Full compiler invocation, `-O2`, warm process cache, alternating order |
| Deterministic checksum | `93822`, identical across all runs and the baseline |
| Deterministic output | `iterations=200000`, `instantiations=16` |

## Measured Baseline

Environment recorded in `results.json`:

- Compiler: `build/msvc-dev/bin/nirqoba.exe`, target label `1.047-beta`
- Configuration: `RelWithDebInfo`, benchmark compile flag `-O2`
- Platform: `Windows-11-10.0.26300-SP0`
- Runs: 7 compile repetitions and 7 runtime runs per source
- Timers: `time.perf_counter()` for compilation, `time.cycles()` for runtime

| Metric | Median | Min | Max | Notes |
|---|---:|---:|---:|---|
| Generic-heavy compile time | 247.037 ms | 235.013 ms | 276.684 ms | `main.nrqba` |
| Concrete baseline compile time | 213.338 ms | 202.755 ms | 219.224 ms | `baseline.nrqba` |
| Compile-time delta | 33.699 ms | - | - | `1.1580x` the baseline median |
| Generated executable size | 122,880 bytes | - | - | Identical to the baseline (`1.0x`) |
| Generic workload runtime | 7,789,403 cycles | 7,460,051 | 8,035,331 | Hand-written concrete calls replaced by monomorphized generic calls |
| Baseline workload runtime | 7,816,782 cycles | 7,530,851 | 10,237,544 | Hand-written concrete functions |

The compile-time delta is the median total process cost of compiling the
generic-heavy program minus the median total process cost of compiling the
hand-written equivalent; both include compiler startup and output writing. It
reflects monomorphization, generic instantiation and overload-resolution work
for this workload, not a universal cost for generics. The generated executables
have the same byte size and the runtime loop medians are within measurement
noise (the baseline includes a single scheduling outlier; raw samples are kept
in `results.json`). No universal speedup or fixed compile overhead is claimed.
