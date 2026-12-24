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

## Recorded results: `1.102-beta` vs `1.1-stable` (Windows x64)

`results-1.102-beta-windows-x64.json` records three timed sessions after one
warmup, alternating baseline and candidate, on a shared Windows x64 host with
the prebuilt MSVC compiler. The baseline is commit `5d0b6a38` (`1.1-stable`).
The candidate side is the current worktree (`candidate_rev: worktree` and
`candidate_commit: null` in the record); its latest code commit was
`1e0e7520`, and the later commits in this pass are tests and documentation
only. Every checksum matched.

The table shows the paired median in microseconds, the candidate median's
improvement over the baseline median, and how many of the three sessions the
candidate won.

| Metric | Baseline (µs) | Candidate (µs) | Improvement | Candidate wins |
| --- | ---: | ---: | ---: | ---: |
| `json_at_us` | 21061 | 69 | 99.7% | 3/3 |
| `json_key_at_us` | 21563 | 338 | 98.4% | 3/3 |
| `json_value_at_us` | 20895 | 59 | 99.7% | 3/3 |
| `json_array_at_us` | 45672 | 68 | 99.9% | 3/3 |
| `json_wide_parse_us` | 68163 | 60752 | 10.9% | 3/3 |
| `json_small_object_parse_us` | 55702 | 41119 | 26.2% | 3/3 |
| `json_small_array_parse_us` | 32775 | 31576 | 3.7% | 1/3 |
| `json_numeric_stringify_us` | 76431 | 74450 | 2.6% | 3/3 |
| `json_escaped_stringify_us` | 226746 | 229411 | -1.2% | 1/3 |
| `json_mutation_us` | 18528 | 19454 | -5.0% | 1/3 |
| `json_try_stringify_valid_us` | 103175 | 53367 | 48.3% | 3/3 |
| `json_try_stringify_invalid_us` | 21973 | 718 | 96.7% | 3/3 |
| `hash_digest_hex_us` | 20397 | 2148 | 89.5% | 3/3 |
| `sha256_blocks_us` | 21354 | 19912 | 6.8% | 3/3 |
| `sha512_blocks_us` | 14257 | 12696 | 10.9% | 3/3 |
| `sha256_incremental_us` | 13518 | 13240 | 2.1% | 1/3 |
| `sha512_incremental_us` | 8443 | 8783 | -4.0% | 1/3 |

The raw JSON retains per-session timings, medians, min/max/mean/stdev, paired
deltas, speedups and checksums.

Interpretation:

- The consistent, large gains are positional JSON access (`at`, `key_at`,
  `value_at`, array indexing), checked serialization (`try_stringify` valid and
  invalid), and digest-to-hex formatting. These improved in all three sessions.
- One-shot SHA-256/SHA-512 block hashing, wide and small-object parsing, and
  numeric stringification improved in all three sessions, with smaller
  margins. Small-array parsing was only `3.7%` faster and won `1/3` sessions.
- Escaped-string serialization was flat (`-1.2%`, `1/3`), and incremental
  SHA-256/SHA-512 chunk hashing was noisy (`+2.1%` and `-4.0%`, `1/3`); no
  reliable serialization or incremental-hashing speedup is claimed.
- JSON mutation was `5.0%` slower (`1/3` sessions). This is the accepted
  tradeoff for flat child slices that make positional access and sibling
  iteration direct: removing an object entry shifts the later children in that
  container's slice, which is linear in the number of following siblings. See
  `docs/serialization.md`.
- These are shared-host Windows x64 observations, not universal performance
  claims. Native Linux x86_64 was not rerun for this pass (WSL is not installed
  in this environment), so no Linux benchmark claim is made here.
