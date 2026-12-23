# Runtime Concurrency Benchmark

Paired A/B benchmark of the C ABI runtime's synchronization, atomic, future,
cancellation and thread primitives. It exists to measure the cost of runtime
hardening changes against the previous release without relying on language-level
benchmarks, which include compiler and scheduler variance.

This is separate from `benchmarks/concurrency/`, which measures the language
runtime's task and loopback TCP paths.

## Workloads

`runtime_benchmark.cpp` links only against the public C ABI and prints one
`metric ns_per_op` line per workload, a checksum, and `benchmark_done`. The
runner requires the checksum to match on both sides so mismatched behavior is
not silently reported as a speedup. Metrics report nanoseconds per operation,
per round trip, or per rendezvous as named:

| Area | Metric |
| --- | --- |
| Mutex | `mutex.create_destroy`, `mutex.lock_unlock`, `mutex.contended_two_threads` |
| RW lock | `rwlock.read_lock_unlock`, `rwlock.write_lock_unlock` |
| Condition variable | `condvar.pingpong_round_trip`, `condvar.notify_one_no_waiters`, `condvar.notify_all_no_waiters`, `condvar.notify_one_pingpong_round_trip` |
| Semaphore | `semaphore.acquire_release`, `semaphore.pingpong_round_trip` |
| Barrier | `barrier.two_threads_rendezvous` |
| Once | `once.enter_finish_destroy` |
| Atomics | `atomic.load_store_relaxed`, `atomic.fetch_add_relaxed`, `atomic.compare_exchange_seq_cst`, `atomic.release_acquire_pair` |
| Future | `future.create_complete_destroy`, `future.create_then_complete_destroy` |
| Cancellation | `cancel.create_cancel_destroy` |
| Thread | `thread.spawn_join` |

Single-threaded metrics are loops in the calling thread. Contended mutex and
two-thread ping-pong metrics run the other thread while the calling thread
times its own half of the work, so each round trip includes both wakeups. The
three notify metrics cover notification cost with no waiters and a single
waiter ping-pong using `notify_one`; they extend the original 18 metrics to 21
without renaming any existing metric.

## Method

- `run_benchmark.py` compiles `runtime_benchmark.cpp` once against a baseline
  runtime library and once against the candidate library, using the same
  compiler and flags: MSVC `cl /std:c++20 /O2 /MD /EHsc /DNDEBUG
  /DNRQ_RUNTIME_DEBUG_ENABLED=0`, linked with the runtime's standard Windows
  system libraries; Linux uses `$CXX -std=c++20 -O2 -DNDEBUG
  -DNRQ_RUNTIME_DEBUG_ENABLED=0 -pthread` with the same benchmark source.
- One discarded warmup session per side (configurable with `--warmup`) runs
  before the timed sessions. Each timed session runs both prebuilt binaries
  back-to-back in alternating order (A then B, or B then A) and records one
  sample per metric per side plus the full raw per-session data.
- The runner validates the exact 21-metric set, finite positive values, and a
  checksum identical across warmup and timed sessions; `--expect-checksum` can
  pin a known-good checksum. The report gives each side's median, IQR, MAD,
  standard deviation and range, paired deltas, paired ratio spread, the ratio
  of medians (`B/A`), and A/B/tie session counts.
- Linux pinning defaults to two CPUs on distinct physical cores when topology
  is discoverable (`--cpus` overrides, `--no-pin` disables). Windows affinity is
  best-effort via `SetProcessAffinityMask`.
- Host OS/kernel/CPU/RAM/load average, git state, compiler/version/flags,
  library SHA-256 digests and optional `--baseline-config`/`--candidate-config`
  labels are recorded. Differing config labels are rejected. The report lists
  caveats (busy host, unpinned, identical libraries, unpinned checksum) so a
  noisy run is not presented as a confirmed speedup or regression.
- Run on an otherwise idle/dedicated host; the benchmark itself is not run in
  parallel with builds or test suites. Treat a result as evidence only when
  repeated alternating sessions agree: inspect dispersion, paired deltas and
  win counts instead of a single median ratio.

## Result (`9cdce858` baseline vs `263691c9`)

Windows x64, `Windows-11-10.0.26300-SP0`, Intel64 Family 6 Model 154, 12
logical CPUs. Toolchain: MSVC `14.51.36231`, LLVM/MLIR `23.1.4`, Windows SDK
`10.0.26100.0`. Both libraries are `RelWithDebInfo` (`windows-msvc-dev`) builds;
the baseline library was built from a clean detached worktree at `9cdce858`.
8 sessions; checksum matched across all sessions. Raw data, including every
per-session sample and both library SHA-256 digests, is in `results.json`.

| Metric (ns/op) | Baseline median | Candidate median | B/A | Sessions A/B faster |
| --- | ---: | ---: | ---: | ---: |
| `atomic.compare_exchange_seq_cst` | 8.23 | 8.52 | 1.036 | 2/6 |
| `atomic.fetch_add_relaxed` | 6.03 | 6.09 | 1.010 | 4/4 |
| `atomic.load_store_relaxed` | 3.49 | 3.54 | 1.014 | 3/5 |
| `atomic.release_acquire_pair` | 3.56 | 3.46 | 0.972 | 5/3 |
| `barrier.two_threads_rendezvous` | 711.64 | 708.87 | 0.996 | 4/4 |
| `cancel.create_cancel_destroy` | 234.41 | 249.07 | 1.063 | 3/5 |
| `condvar.pingpong_round_trip` | 2510.29 | 2706.15 | 1.078 | 1/7 |
| `future.create_complete_destroy` | 233.83 | 236.01 | 1.009 | 2/6 |
| `future.create_then_complete_destroy` | 214.53 | 219.01 | 1.021 | 3/5 |
| `mutex.contended_two_threads` | 214.75 | 238.27 | 1.110 | 4/4 |
| `mutex.create_destroy` | 92.63 | 94.29 | 1.018 | 4/4 |
| `mutex.lock_unlock` | 122.87 | 124.79 | 1.016 | 4/4 |
| `once.enter_finish_destroy` | 185.82 | 203.72 | 1.096 | 1/7 |
| `rwlock.read_lock_unlock` | 77.29 | 80.49 | 1.041 | 3/5 |
| `rwlock.write_lock_unlock` | 74.28 | 74.63 | 1.005 | 3/5 |
| `semaphore.acquire_release` | 115.49 | 110.95 | 0.961 | 4/4 |
| `semaphore.pingpong_round_trip` | 939.93 | 951.58 | 1.012 | 4/4 |
| `thread.spawn_join` | 74085.75 | 76513.55 | 1.033 | 2/6 |

Notes on reading these numbers:

- Runs are noisy on this shared desktop host: single-session sample ranges span
  tens of percent, and A/B win counts are split on several metrics whose median
  ratios look large (e.g. `mutex.contended_two_threads`, `once`,
  `thread.spawn_join`). Those deltas are not treated as confirmed regressions.
- `condvar.pingpong_round_trip` was slower than baseline in all three
  8-session runs taken during `1.093-psi` (median ratios 1.195, 1.253 and
  1.078; 0/8, 0/8 and 1/7 session wins). The cost is the per-waiter wake
  introduced so `notify_one` selects one waiter instead of waking every
  waiter on a shared condition variable. This is a deliberate correctness
  trade-off, not noise, and remains a candidate for a lower-overhead waiter
  wake design in `1.095-psi`.
- Two earlier runs (`build/results-pre-perf.json` for the pre-optimization
  `4588f71b` tree and `build/perf-recheck.json` for the worktree before the
  final commit label) showed larger regressions in cancellation
  (1.099x) and future create/complete (1.060x) plus continuation futures
  (1.172x); the hot-path optimization commit `263691c9` brought those back to
  single-digit deltas. Those artifacts are under the git-ignored `build/` and
  are not part of the committed result.

## Usage

```powershell
# Build the candidate and baseline libraries first (RelWithDebInfo).
.\scripts\build.ps1 -Configuration RelWithDebInfo -Target nirqoba_runtime

$env:PYTHONIOENCODING='utf-8'
python benchmarks\runtime_concurrency\run_benchmark.py `
  --baseline-lib 'C:\path\to\baseline\build\msvc-dev\lib\nirqoba_runtime.lib' `
  --baseline-rev 9cdce858 `
  --candidate-rev 263691c9 `
  --sessions 8 `
  --out benchmarks\runtime_concurrency\results.json
```

Options: `--candidate-lib` defaults to
`build/msvc-dev/lib/nirqoba_runtime.lib`; `--work-dir` defaults to
`benchmarks/runtime_concurrency/build` (git-ignored); `--warmup N` sets
discarded warmup sessions (default 1); `--cpus 0,2` pins explicitly (Linux
default auto-selects distinct physical cores), `--no-pin` disables pinning;
`--baseline-config`/`--candidate-config` label and must match when both are
given; `--expect-checksum N` pins the expected work checksum; `--timeout S`
sets the per-binary timeout; use `--sessions N` for a shorter smoke run
(`--sessions 2` was used while developing the runner).

## Platform limits

The recorded result below is Windows x64 only and predates the three
`condvar.notify_*` metrics (it used the original 18-metric harness). The runner
has a Linux branch (compiles with `$CXX`, default `c++`, `-std=c++20 -O2
-DNDEBUG -DNRQ_RUNTIME_DEBUG_ENABLED=0 -pthread`); it has been smoke-checked on
Linux for compilation/output/metric validation, but no Linux paired A/B
performance numbers are claimed here.
