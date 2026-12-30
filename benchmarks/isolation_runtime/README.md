# Isolation Runtime Benchmark (S7)

Measures the per-launch cost added by opt-in isolated process creation on
Windows x64, alongside the cost of creating and validating an isolation policy.

## What It Measures

The harness locates the sibling minimal child executable
(`nirqoba_isolation_bench_child.exe`, built from `child.cpp`) and repeatedly
creates, waits for, and frees it. Four spawn cases are timed:

| Case | Mode | Stdio | Policy |
| --- | --- | --- | --- |
| `ordinary_null` | `nrq_process_spawn` | inherited | none |
| `isolated_default_null` | `nrq_process_spawn_isolated` | inherited | default (clear environment, max 1 process, 16 MiB stream cap) |
| `isolated_limits_null` | `nrq_process_spawn_isolated` | inherited | wall 5000 ms, memory 128 MiB, CPU 1000 ms, max 2 processes, 4096 output bytes |
| `isolated_default_capture` | `nrq_process_spawn_isolated` | captured | default policy |

Each timed sample is the full wall-clock time for spawn + wait + free. The
command object is created once per case and reused; the policy object is
created once per case and copied per spawn, matching normal caller usage.
Warmup iterations are discarded. A separate loop measures
`nrq_isolation_policy_create` + `nrq_isolation_policy_validate` +
`nrq_isolation_policy_free` over 2000 iterations.

## Command

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 `
  -Configuration RelWithDebInfo -Target nirqoba_isolation_bench
.\build\msvc-dev\benchmarks\isolation_runtime\nirqoba_isolation_bench.exe
```

Redirect stdout to a file to reproduce `results-1.268-beta.json` (the program
prints a JSON document; write it as UTF-8 without a BOM). The timestamp field
is fixed at the measurement date in the harness.

## Recorded Results (1.268-beta, Windows x64)

From `results-1.268-beta.json` (120 samples per spawn case, 80 for capture):

| Case | min (ms) | p50 (ms) | p95 (ms) | p99 (ms) | max (ms) | mean (ms) |
| --- | --- | --- | --- | --- | --- | --- |
| ordinary_null | 20.94 | 25.36 | 27.81 | 29.91 | 31.62 | 25.27 |
| isolated_default_null | 23.09 | 30.34 | 34.84 | 40.94 | 43.52 | 30.61 |
| isolated_limits_null | 23.59 | 28.65 | 31.70 | 41.30 | 45.88 | 28.99 |
| isolated_default_capture | 21.36 | 29.88 | 42.91 | 52.58 | 52.58 | 30.95 |

Policy create + validate + free mean: 0.000032 ms per iteration.

## Interpretation and Limits

- Process startup dominates the measurement (roughly 25 ms for the null
  child). The isolated delta is the difference between cases on the same host
  in the same run, not an absolute guarantee for other hardware.
- Repeat runs on the same machine showed the isolated delta fluctuating between
  roughly 2.5 ms and 5.3 ms world time for the default policy, likely due to
  scheduler and antivirus noise on the test host. The benchmark reports the
  full distribution so this variance is visible.
- This covers the opt-in isolated path only. Ordinary `nrq_process_spawn` is
  unchanged by S7 and is measured here purely as the baseline.
- Results qualify Windows x64 only. Linux isolation is not compiled or measured
  on this host.
