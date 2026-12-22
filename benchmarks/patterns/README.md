# Recursive Pattern Matching Benchmark

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This directory measures V2 Micro-Phase 11 (`1.035-beta`) pattern matching and
destructuring, extended in V2 Micro-Phase 14 (`1.051-beta`) with the
statement-form `match`. It times dense integer `switch` cases, range, OR and
guard `match` arms, nested variant matching with payload projection, struct
destructuring in a loop, aggregate struct/tuple pattern tests, and a `match`
statement with block arms. It uses only the existing compiler, runtime and
`time.cycles()` builtin.

## Run

```powershell
python benchmarks/patterns/run_benchmark.py --runs 7
```

The runner compiles `main.nrqba` with `-O2`, runs it repeatedly, checks the
deterministic checksum, normalizes cycle counts per iteration (the nested ADT
workload uses its own iteration count), and writes `results.json`.

## Workload

`main.nrqba` uses 500,000 iterations for the integer, range, destructuring,
aggregate and match-statement workloads, and 200,000 iterations for the nested
variant workload (each iteration constructs the `Option<Option<int>>` value
before matching it so the match cannot be hoisted out of the loop). Every
workload is timed with `time.cycles()` around the language loop only.

| Workload | Work |
|---|---|
| `switch_dense_cycles` | 500,000 `switch` evaluations over 8 contiguous literal cases |
| `match_range_or_cycles` | 500,000 `match` evaluations over inclusive ranges, OR alternatives and a guard |
| `match_nested_adt_cycles` | 200,000 matches on a freshly built `Option<Option<int>>` with a projected payload |
| `destructure_struct_cycles` | 500,000 struct destructuring bindings in a loop |
| `aggregate_match_cycles` | 500,000 combined struct and tuple `match` evaluations with literals and a guard |
| `match_statement_cycles` | 500,000 statement-form `match` evaluations with block arms, ranges, OR alternatives and a guard |

## Measured Baseline

Environment recorded in `results.json`:

- Compiler: `build/msvc-dev/bin/nirqoba.exe`, target label `1.051-beta`
- Configuration: `RelWithDebInfo`, benchmark compile flag `-O2`
- Platform: `Windows-11-10.0.26300-SP0`
- Runs: 7, timer: `time.cycles()`

| Metric | Median cycles | Min | Max | Cycles / iteration |
|---|---:|---:|---:|---:|
| Dense literal `switch` | 191,778 | 186,755 | 199,624 | 0.3836 |
| Range / OR / guard `match` | 989,901 | 988,804 | 996,292 | 1.9798 |
| Nested variant `match` | 77,447 | 75,580 | 80,459 | 0.3872 |
| Struct destructuring | 114,482 | 114,371 | 116,031 | 0.2290 |
| Struct + tuple `match` | 116,285 | 116,240 | 128,909 | 0.2326 |
| Statement-form `match` | 986,923 | 986,760 | 1,727,387 | 1.9738 |

Derived values from `results.json` (ratios compare cycles per iteration, so the
different nested iteration count is normalized):

- Range / OR / guard vs dense `switch`: `5.1617x`. The chain evaluates ordered
  range bounds, OR alternatives and the guard through short-circuit branch
  tests, so it does more work per call than a contiguous literal switch.
- Nested variant vs dense `switch`: `1.0096x`. Matching the nested tags and
  projecting the payload is comparable to the dense switch on a per-iteration
  basis, including constructing the variant in each iteration.
- Statement-form `match` vs dense `switch`: `5.1462x`. Its block arms lower as
  scoped branches with no result slot, close to the expression match that tests
  the same ranges, OR alternatives and guard.
- Struct destructuring vs dense `switch`: `0.5970x`; aggregate struct/tuple
  match vs dense `switch`: `0.6064x`. Both loops do fewer generated branch
  tests than the dense switch workload while projecting the same local value.
- Checked checksum: `226030734375`, identical across all runs.

No universal speedup is claimed. Cycle counts vary with host scheduling and
CPU frequency; the raw samples are kept in `results.json`.
