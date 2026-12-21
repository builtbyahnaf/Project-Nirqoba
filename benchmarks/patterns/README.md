# Recursive Pattern Matching Benchmark

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This directory measures V2 Micro-Phase 11 (`1.035-beta`): pattern matching and
destructuring on typed values. It times dense integer `switch` cases, range,
OR and guard `match` arms, nested variant matching with payload projection,
struct destructuring in a loop, and aggregate struct/tuple pattern tests. It
uses only the existing compiler, runtime and `time.cycles()` builtin.

## Run

```powershell
python benchmarks/patterns/run_benchmark.py --runs 7
```

The runner compiles `main.nrqba` with `-O2`, runs it repeatedly, checks the
deterministic checksum, normalizes cycle counts per iteration (the nested ADT
workload uses its own iteration count), and writes `results.json`.

## Workload

`main.nrqba` uses 500,000 iterations for the integer, range, destructuring and
aggregate workloads, and 200,000 iterations for the nested variant workload
(each iteration constructs the `Option<Option<int>>` value before matching it
so the match cannot be hoisted out of the loop). Every workload is timed with
`time.cycles()` around the language loop only.

| Workload | Work |
|---|---|
| `switch_dense_cycles` | 500,000 `switch` evaluations over 8 contiguous literal cases |
| `match_range_or_cycles` | 500,000 `match` evaluations over inclusive ranges, OR alternatives and a guard |
| `match_nested_adt_cycles` | 200,000 matches on a freshly built `Option<Option<int>>` with a projected payload |
| `destructure_struct_cycles` | 500,000 struct destructuring bindings in a loop |
| `aggregate_match_cycles` | 500,000 combined struct and tuple `match` evaluations with literals and a guard |

## Measured Baseline

Environment recorded in `results.json`:

- Compiler: `build/msvc-dev/bin/nirqoba.exe`, target label `1.035-beta`
- Configuration: `RelWithDebInfo`, benchmark compile flag `-O2`
- Platform: `Windows-11-10.0.26300-SP0`
- Runs: 7, timer: `time.cycles()`

| Metric | Median cycles | Min | Max | Cycles / iteration |
|---|---:|---:|---:|---:|
| Dense literal `switch` | 271,975 | 261,621 | 281,618 | 0.5440 |
| Range / OR / guard `match` | 1,502,391 | 1,428,121 | 1,517,689 | 3.0048 |
| Nested variant `match` | 111,345 | 110,817 | 112,332 | 0.5567 |
| Struct destructuring | 170,824 | 166,873 | 171,135 | 0.3416 |
| Struct + tuple `match` | 170,678 | 168,527 | 172,837 | 0.3414 |

Derived values from `results.json` (ratios compare cycles per iteration, so the
different nested iteration count is normalized):

- Range / OR / guard vs dense `switch`: `5.5240x`. The chain evaluates ordered
  range bounds, OR alternatives and the guard through short-circuit branch
  tests, so it does more work per call than a contiguous literal switch.
- Nested variant vs dense `switch`: `1.0235x`. Matching the nested tags and
  projecting the payload is comparable to the dense switch on a per-iteration
  basis, including constructing the variant in each iteration.
- Struct destructuring vs dense `switch`: `0.6281x`; aggregate struct/tuple
  match vs dense `switch`: `0.6276x`. Both loops do fewer generated branch
  tests than the dense switch workload while projecting the same local value.
- Checked checksum: `226021625000`, identical across all runs.

No universal speedup is claimed. Cycle counts vary with host scheduling and
CPU frequency; the raw samples are kept in `results.json`.
