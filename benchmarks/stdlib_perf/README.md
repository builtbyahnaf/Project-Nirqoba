# Standard library hot-path benchmark

`main.nrqba` measures JSON parsing, indexed access, mutation, serialization,
checked serialization (`try_stringify`), and SHA-256/SHA-512 one-shot,
incremental and digest-hex paths. Each workload performs an untimed warmup and
emits a microsecond timing plus a checksum. The checksum must stay identical
across revisions so a run that skipped or changed work is rejected.

## Workloads

- `json_small_object_parse_us`, `json_small_array_parse_us`: repeated parsing
  of compact documents with a handful of nodes.
- `json_wide_parse_us`: one 512-key object parse including a lookup.
- `json_at_us`, `json_key_at_us`, `json_value_at_us`: pseudo-random positional
  access across a 512-entry object.
- `json_array_at_us`: pseudo-random positional access across a 1024-entry array.
- `json_mutation_us`: remove every key, re-add them, then update 128 keys, on a
  512-key object.
- `json_numeric_stringify_us`, `json_escaped_stringify_us`: compact serialization
  of mixed integer/float values and of strings containing quotes, backslashes,
  control characters and multi-byte UTF-8.
- `json_try_stringify_valid_us`, `json_try_stringify_invalid_us`: checked
  serialization of a finite document and of a document containing NaN.
- `sha256_blocks_us`, `sha512_blocks_us`: one-shot hashing of a 256 KiB buffer.
- `sha256_incremental_us`, `sha512_incremental_us`: 64 updates of 4 KiB chunks.
- `hash_digest_hex_us`: converting a finished digest to hexadecimal.

## Paired A/B runner

`run_paired.py` materializes `lib/std` for both revisions with `git archive`
(or uses the current working tree for `worktree`), builds the benchmark once
per side, then runs alternating baseline/candidate sessions. It validates every
checksum, discards warmup sessions, and records the raw per-session metrics,
medians, min/max/mean/stdev, paired deltas, win counts and speedups.

```powershell
python benchmarks/stdlib_perf/run_paired.py `
    --baseline-rev 5d0b6a38 `
    --candidate-rev worktree `
    --sessions 6 --warmup 1 `
    --out benchmarks/stdlib_perf/results-paired.json
```

The default baseline is the 1.1-stable source commit `5d0b6a38`. `--compiler`
defaults to `build/msvc-dev/bin/nirqoba.exe`; pass the native Linux compiler on
Linux. Timings are wall-clock microseconds and the host is shared, so use
several sessions and compare paired medians rather than single runs.
