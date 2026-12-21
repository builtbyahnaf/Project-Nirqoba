# Source-Aware Readonly Benchmark

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This directory measures V2 Micro-Phase 10 (`1.029-beta`): zero-copy
`readonly T&` reads, clean tracked-working reads, copy-on-write (COW) first
write and commit, and the private-buffer memory bound. It uses only the
existing compiler, runtime and `time.cycles()` builtin.

## Run

```powershell
python benchmarks/readonly/run_benchmark.py --runs 7
```

The runner compiles `main.nrqba` with `-O2`, runs it repeatedly, checks the
deterministic checksum, and writes `results.json`. It also rejects a run when
the metrics show a leaked handle, leaked private bytes, a clean working copy,
or more than one array-sized private buffer during COW rounds.

## Workload

`main.nrqba` uses a 256-element `int[256]` local array (2048 bytes; Nirqoba
`int` is 64-bit). Every workload is timed with `time.cycles()` around the
language loop only.

| Workload | Work |
|---|---|
| `direct_read_cycles` | 1,000,000 direct source array reads |
| `readonly_borrow_cycles` | 1,000,000 reads through `readonly int[256]&` |
| `working_clean_read_cycles` | 1,000,000 reads through a clean tracked working value |
| `cow_commit_rounds_cycles` | 500 rounds: create working value, first write (one lazy copy), commit back to source |

## Measured Baseline

Environment recorded in `results.json`:

- Compiler: `build/msvc-dev/bin/nirqoba.exe`, target label `1.029-beta`
- Configuration: `RelWithDebInfo`, benchmark compile flag `-O2`
- Platform: `Windows-11-10.0.26300-SP0`
- Runs: 7, timer: `time.cycles()`

| Metric | Median cycles | Min | Max |
|---|---:|---:|---:|
| Direct reads | 625,414 | 625,379 | 760,811 |
| `readonly T&` borrow reads | 635,568 | 625,377 | 760,847 |
| Clean working reads | 1,459,735 | 1,360,736 | 4,590,824 |
| COW + commit, 500 rounds | 226,043 | 214,445 | 329,928 |

Derived values from `results.json`:

- `readonly T&` borrow vs direct reads: `1.0162x` (the same generated access;
  no tracking runtime call; the ratio reflects host scheduling noise between
  runs).
- Clean working reads vs direct reads: `2.3340x`. The clean working value
  shares source bytes and owns zero private bytes, but each access resolves
  through the runtime handle (`nrq_ro_read_ptr`) instead of a plain local
  pointer.
- COW + commit: `452.09` cycles per round for a 2,048-byte array, including
  handle creation, one 2,048-byte copy, one commit copy, handle destruction and
  source version bump.
- Memory: `clean_peak_owned_bytes = 0`,
  `cow_peak_owned_bytes = 2048` (exactly one private array),
  `live_handles_after = 0`, `live_owned_bytes_after = 0`.
- Checked checksum: `3156181255`.

No universal speedup is claimed. Cycle counts vary with host scheduling and
CPU frequency; the raw samples are kept in `results.json`. A larger C++ runtime
test (`tests/unit/readonly_runtime_test.cpp`) checks sharing and COW for a
1 MiB buffer.
