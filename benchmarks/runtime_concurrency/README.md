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

## Result (`1.095-psi` Linux x86_64, paired against `1.091-psi` and `1.093-psi`)

Native Linux x86_64 host: Zorin OS 18.2, Linux 7.0.0-44-generic, 12th Gen
Intel Core i5-1235U, 4 logical CPUs, GCC/G++ 13.3.0, LLVM/MLIR 23.1.4. All
three runtime libraries were `RelWithDebInfo` builds; the benchmark harness was
compiled identically against each side with
`-std=c++20 -O2 -DNDEBUG -DNRQ_RUNTIME_DEBUG_ENABLED=0 -pthread`. Each run used
1 discarded warmup session, 6 timed sessions alternating A/B and B/A, CPU
pinning to auto-selected distinct physical cores (`[0, 1]`), 21 metrics per
session, and identical work checksums across all runs (`8304861834426496932`).
Full per-session samples, dispersion (median/IQR/MAD/stdev/range), paired
deltas, host metadata and library SHA-256 digests are in the committed raw
files:

- `results-1.095-linux-vs-1.091.json` — A `9cdce858` (`1.091-psi`,
  sha256 `f9be080e...d23d`), B `230b5aca` (`1.095-psi`,
  sha256 `98ad2e3a...f833`)
- `results-1.095-linux-vs-1.093.json` — A `86b95573` (`1.093-psi`,
  sha256 `fe225d87...9323`), B `230b5aca` (`1.095-psi`,
  sha256 `98ad2e3a...f833`)

The host was not fully idle: start load averages were `1.63` and `1.19` on 4
logical CPUs, and several metrics show wide IQRs and split win counts. Treat
deltas as observations from repeated paired sessions, not as universal
performance claims.

### vs `1.091-psi` (6 sessions)

| Metric (ns/op) | A med | A IQR | B med | B IQR | B/A | A/B wins |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `atomic.compare_exchange_seq_cst` | 9.92 | 0.92 | 10.49 | 1.21 | 1.057 | 1/5 |
| `atomic.fetch_add_relaxed` | 11.10 | 0.91 | 10.80 | 0.43 | 0.974 | 3/3 |
| `atomic.load_store_relaxed` | 13.34 | 0.65 | 13.67 | 0.65 | 1.025 | 2/4 |
| `atomic.release_acquire_pair` | 12.10 | 0.61 | 12.98 | 1.07 | 1.073 | 2/4 |
| `barrier.two_threads_rendezvous` | 27755.16 | 5802.86 | 31514.91 | 12838.68 | 1.135 | 1/5 |
| `cancel.create_cancel_destroy` | 321.60 | 72.07 | 362.10 | 39.89 | 1.126 | 2/4 |
| `condvar.notify_all_no_waiters` | 79.52 | 7.07 | 91.97 | 10.21 | 1.157 | 0/6 |
| `condvar.notify_one_no_waiters` | 61.14 | 6.06 | 57.43 | 6.45 | 0.939 | 2/4 |
| `condvar.notify_one_pingpong_round_trip` | 57935.41 | 16726.90 | 58080.69 | 6787.30 | 1.003 | 4/2 |
| `condvar.pingpong_round_trip` | 57088.63 | 7091.51 | 47554.48 | 28733.95 | 0.833 | 4/2 |
| `future.create_complete_destroy` | 378.61 | 84.22 | 319.48 | 38.74 | 0.844 | 4/2 |
| `future.create_then_complete_destroy` | 288.64 | 13.40 | 303.92 | 13.16 | 1.053 | 2/4 |
| `mutex.contended_two_threads` | 278.17 | 37.52 | 262.50 | 43.78 | 0.944 | 3/3 |
| `mutex.create_destroy` | 54.40 | 9.94 | 59.47 | 2.53 | 1.093 | 2/4 |
| `mutex.lock_unlock` | 58.69 | 4.50 | 72.66 | 5.46 | 1.238 | 1/5 |
| `once.enter_finish_destroy` | 288.83 | 3.59 | 292.11 | 53.75 | 1.011 | 2/4 |
| `rwlock.read_lock_unlock` | 125.77 | 20.24 | 133.93 | 14.57 | 1.065 | 2/4 |
| `rwlock.write_lock_unlock` | 130.41 | 10.48 | 123.81 | 9.45 | 0.949 | 4/2 |
| `semaphore.acquire_release` | 186.62 | 20.81 | 203.77 | 19.15 | 1.092 | 3/3 |
| `semaphore.pingpong_round_trip` | 34236.71 | 19766.44 | 29298.47 | 26284.51 | 0.856 | 4/2 |
| `thread.spawn_join` | 122123.38 | 19867.69 | 133883.61 | 21063.59 | 1.096 | 2/4 |

### vs `1.093-psi` (6 sessions)

| Metric (ns/op) | A med | A IQR | B med | B IQR | B/A | A/B wins |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `atomic.compare_exchange_seq_cst` | 8.22 | 0.21 | 7.69 | 1.05 | 0.936 | 4/2 |
| `atomic.fetch_add_relaxed` | 9.10 | 0.65 | 8.88 | 0.77 | 0.976 | 4/2 |
| `atomic.load_store_relaxed` | 10.76 | 1.39 | 10.35 | 1.11 | 0.962 | 4/2 |
| `atomic.release_acquire_pair` | 10.20 | 0.29 | 9.69 | 0.96 | 0.950 | 4/2 |
| `barrier.two_threads_rendezvous` | 22653.94 | 1396.65 | 22217.38 | 1009.44 | 0.981 | 2/4 |
| `cancel.create_cancel_destroy` | 268.32 | 14.50 | 273.67 | 33.87 | 1.020 | 2/4 |
| `condvar.notify_all_no_waiters` | 47.65 | 4.20 | 82.54 | 14.49 | 1.732 | 1/5 |
| `condvar.notify_one_no_waiters` | 48.01 | 2.91 | 52.54 | 11.33 | 1.095 | 2/4 |
| `condvar.notify_one_pingpong_round_trip` | 45620.19 | 2346.44 | 46937.47 | 10192.00 | 1.029 | 3/3 |
| `condvar.pingpong_round_trip` | 42981.50 | 7301.77 | 47686.32 | 7957.71 | 1.109 | 1/5 |
| `future.create_complete_destroy` | 256.45 | 27.78 | 255.65 | 12.23 | 0.997 | 3/3 |
| `future.create_then_complete_destroy` | 252.50 | 30.71 | 232.55 | 27.38 | 0.921 | 4/2 |
| `mutex.contended_two_threads` | 208.93 | 39.83 | 219.87 | 12.41 | 1.052 | 4/2 |
| `mutex.create_destroy` | 49.78 | 6.25 | 47.06 | 3.62 | 0.945 | 4/2 |
| `mutex.lock_unlock` | 56.07 | 5.47 | 53.80 | 4.59 | 0.959 | 5/1 |
| `once.enter_finish_destroy` | 245.71 | 32.82 | 244.50 | 25.27 | 0.995 | 2/4 |
| `rwlock.read_lock_unlock` | 106.52 | 7.14 | 102.72 | 2.22 | 0.964 | 4/2 |
| `rwlock.write_lock_unlock` | 100.07 | 11.90 | 97.99 | 4.92 | 0.979 | 4/2 |
| `semaphore.acquire_release` | 149.13 | 6.04 | 162.61 | 17.26 | 1.090 | 2/4 |
| `semaphore.pingpong_round_trip` | 38806.99 | 8068.13 | 39328.07 | 6896.05 | 1.013 | 2/4 |
| `thread.spawn_join` | 79664.45 | 18419.08 | 81018.94 | 15971.58 | 1.017 | 3/3 |

Condvar notes: the per-thread `CondvarWaiter` design is retained for exact
`notify_one`, `notify_all` and no-lost-notification semantics; candidate
shared-resource designs were slower and less fair on Linux. `1.095-psi` adds
publication-time classification (`notified_at < deadline` under the condvar
state lock) and a debug notify hook for deterministic late-waiter tests. The
Linux runs show high condvar ping-pong dispersion on this shared host (IQRs of
thousands to tens of thousands of ns) and mixed wins; `notify_all_no_waiters`
was slower than `1.093-psi` in this run (`A/B 1/5`), so it is recorded as an
observed cost/regression candidate to recheck on an idle host, not hidden.
Correctness and exact-one notification were not traded for speed.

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

```sh
# Linux example (serial; build baseline/candidate RelWithDebInfo libraries first).
python3 benchmarks/runtime_concurrency/run_benchmark.py \
  --baseline-lib /path/to/baseline/lib/libnirqoba_runtime.a \
  --baseline-rev 86b95573 \
  --candidate-lib build/linux-1095/lib/libnirqoba_runtime.a \
  --candidate-rev 230b5aca \
  --baseline-config RelWithDebInfo \
  --candidate-config RelWithDebInfo \
  --sessions 6 --warmup 1 \
  --out benchmarks/runtime_concurrency/results-1.095-linux-vs-1.093.json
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

## Result (`1.098-psi` Linux x86_64, paired against `1.095-psi`)

Native Linux x86_64 host: Zorin OS 18.2, Linux 7.0.0-44-generic, 12th Gen
Intel Core i5-1235U, 4 logical CPUs, GCC/G++ 13.3.0, LLVM/MLIR 23.1.4. Both
runtime libraries were `RelWithDebInfo` builds compiled with identical
`-std=c++20 -O2 -DNDEBUG -DNRQ_RUNTIME_DEBUG_ENABLED=0 -pthread` flags. The
run used 1 discarded warmup session and 6 timed sessions alternating A/B and
B/A with CPU pinning to auto-selected distinct cores `[0, 1]`. The 21-metric
work checksum matched across all sessions (`8304861834426496932`).

- A `0aab1cd5` (`1.095-psi`, sha256 `fd4ef8ab...4187d5`)
- B `ae6867bd` (`1.098-psi`, sha256 `3025f7cb...e9b6ad3`)

Raw per-session samples, dispersion, paired deltas, host metadata and digests
are in `results-1.098-linux-vs-1.095.json`.

| Metric (ns/op) | A med | B med | B/A | A/B wins |
| --- | ---: | ---: | ---: | ---: |
| `atomic.compare_exchange_seq_cst` | 6.43 | 6.80 | 1.058 | 1/5 |
| `atomic.fetch_add_relaxed` | 7.56 | 7.79 | 1.030 | 3/3 |
| `atomic.load_store_relaxed` | 8.71 | 8.80 | 1.011 | 2/4 |
| `atomic.release_acquire_pair` | 8.23 | 8.68 | 1.055 | 3/3 |
| `barrier.two_threads_rendezvous` | 15496.93 | 16821.01 | 1.085 | 1/5 |
| `cancel.create_cancel_destroy` | 218.32 | 214.69 | 0.983 | 2/4 |
| `condvar.notify_all_no_waiters` | 61.27 | 61.47 | 1.003 | 3/3 |
| `condvar.notify_one_no_waiters` | 38.93 | 38.06 | 0.978 | 2/4 |
| `condvar.notify_one_pingpong_round_trip` | 33942.24 | 33000.85 | 0.972 | 4/2 |
| `condvar.pingpong_round_trip` | 33623.22 | 33319.10 | 0.991 | 3/3 |
| `future.create_complete_destroy` | 212.02 | 228.28 | 1.077 | 0/6 |
| `future.create_then_complete_destroy` | 186.54 | 202.16 | 1.084 | 1/5 |
| `mutex.contended_two_threads` | 185.64 | 185.85 | 1.001 | 4/2 |
| `mutex.create_destroy` | 39.12 | 38.14 | 0.975 | 4/2 |
| `mutex.lock_unlock` | 42.03 | 42.01 | 1.000 | 5/1 |
| `once.enter_finish_destroy` | 190.59 | 190.09 | 0.997 | 2/4 |
| `rwlock.read_lock_unlock` | 86.74 | 82.66 | 0.953 | 5/1 |
| `rwlock.write_lock_unlock` | 86.35 | 80.24 | 0.929 | 4/2 |
| `semaphore.acquire_release` | 119.28 | 120.60 | 1.011 | 1/5 |
| `semaphore.pingpong_round_trip` | 30986.93 | 31296.87 | 1.010 | 3/3 |
| `thread.spawn_join` | 48043.15 | 47807.24 | 0.995 | 3/3 |

The shared host was not idle (start load average `1.13`), and the runner did
not have a pinned expected checksum. Most metrics are close to parity with
mixed win counts; the `future.create_complete_destroy` and
`future.create_then_complete_destroy` medians were higher in all or five of
six sessions respectively, recorded as observed deltas to recheck on an idle
host rather than a confirmed regression. No `1.098-psi` runtime-concurrency
change targeted those futures.

## Platform limits

The `1.093-psi` Windows x64 result above predates the three `condvar.notify_*`
metrics (it used the original 18-metric harness). The `1.095-psi` Linux x86_64
result uses the 21-metric harness, CPU pinning, warmup, dispersion and raw
sessions; it was run on a shared host with elevated load, so its deltas carry
the stated noise caveat. Windows x64 was not built, tested or benchmarked for
`1.095-psi` on the Linux validation host.
