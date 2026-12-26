# Native Input Benchmark

This benchmark measures the input primitives added in `1.167-beta` through the
public `lib/std/input.nrqba` module. It records wall-clock times on the current
machine rather than asserting them, and it runs the same validation checks as
the integration fixtures (`roundtrip_ok`, `lifecycle_ok`, no unexpected
overflow, and no leaked sources at exit).

## Workloads

- **Terminal parser feeding**: feeds 64 `ESC [ A` (Up arrow) sequences per round
  for 400 rounds and drains the queue in 64-event batches. This measures the
  incremental terminal parser plus queue enqueue/dequeue cost.
- **Batched reading**: fills a 1024-event queue from one prebuilt text chunk per
  round for 100 rounds and drains it through a caller-owned 64-event buffer.
  This measures steady-state feed plus batched read throughput.
- **Single-event round trip**: 10,000 iterations of feeding one `ESC [ A`
  sequence, reading one event into caller-owned storage and checking that it is
  `KEY_UP`.
- **Overflow cost**: fills a source to its 1024-event capacity, then feeds 4096
  more text events to measure the drop path. The benchmark verifies that all
  4096 are dropped, the sequence still advances to 5120 and no phase other than
  this one overflows. Because drops are counted rather than queued, the feed
  call stays cheap under overflow (about 25 ns per byte in the recorded
  baseline on the reference machine).
- **Source lifecycle**: 2000 create/destroy cycles of a terminal source, which
  includes allocating the fixed 1024-event queue per source.
- **Window message decoding**: on Windows, feeds 1024 `WM_MOUSEMOVE` messages per
  round for 200 rounds and drains them. On other platforms `window_available` is
  0 and the phase is skipped. This measures the Win32 message decoder through
  `nrq_input_window_feed`; no real window or message pump is involved.
- **Fixed footprint**: records `sizeof(Event)` (80 bytes), the queue capacity
  (1024 events) and the resulting per-source queue size (81,920 bytes).

## Run

```powershell
python benchmarks/input/run_benchmark.py
```

The compiler defaults to `build/msvc-dev/bin/nirqoba.exe`. Override it with
`--compiler`. The script validates the correctness invariants, computes
derived per-event metrics, writes `benchmarks/input/results.json` and prints
the full result.

## Interpretation notes

- `metrics` are the raw integer values emitted by `main.nrqba`; the derived
  per-event numbers live under `derived_metrics`. Both are stored in
  `results.json`.
- The input queue is a fixed ring allocated per source; steady-state event flow
  reuses it and performs no per-event heap allocation. The lifecycle workload
  reflects the one-time allocation and release of that ring plus registry
  bookkeeping.
- Timings include the Nirqoba benchmark loop and stdlib call overhead, not just
  runtime code. They also depend on the machine, CPU frequency scaling and
  Windows scheduling. Treat `results.json` as the measured baseline for this
  phase on this machine, not as a portable performance contract.
- `input` is feed-driven: `feed`/`window_feed` decode bytes or messages that
  the caller already read from the OS. The benchmark measures parsing, queueing
  and reading, not the latency of the Win32 console or `ReadFile` calls that
  deliver those bytes.
