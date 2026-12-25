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

## Recorded paired results: `1.151-beta` vs `1.147-beta` (Windows x64)

`results-1.151-beta-windows-x64.json` records six timed sessions after one
warmup, alternating baseline and candidate, with every checksum matched. The
baseline is commit `81e6c3b2` (`1.147-beta`) and its `lib/std` tree; the
candidate is this worktree. Both benchmark binaries were built by the same
candidate compiler (`-O2`, `--warnings=none`) with only the standard-library
module path differing, so the comparison isolates the `1.151-beta` stdlib
changes (plus any code-layout effects they induce). The host is shared and
timings are wall-clock microseconds.

The table shows the paired median in microseconds, the candidate median's
improvement over the baseline median (negative means slower), and how many of
the six sessions the candidate won. The acceptance thresholds documented in
`docs/memory-model/hmmm-performance.md` are: a confirmed win is at least a 5%
median improvement with at least 4/6 session wins; a confirmed regression is at
least a 5% median worsening with at most 2/6 session wins.

| Metric | Baseline (µs) | Candidate (µs) | Improvement | Candidate wins |
| --- | ---: | ---: | ---: | ---: |
| `hash_digest_hex_us` | 2094.0 | 1746.0 | 16.6% | 6/6 |
| `json_array_at_us` | 69.00 | 68.00 | 1.4% | 2/6 |
| `json_at_us` | 66.00 | 75.00 | -13.6% | 0/6 |
| `json_escaped_stringify_us` | 240162.0 | 214143.0 | 10.8% | 5/6 |
| `json_key_at_us` | 321.5 | 335.0 | -4.2% | 1/6 |
| `json_mutation_us` | 19289.0 | 20411.5 | -5.8% | 1/6 |
| `json_numeric_stringify_us` | 74686.0 | 77775.0 | -4.1% | 2/6 |
| `json_small_array_parse_us` | 31555.0 | 33052.5 | -4.7% | 1/6 |
| `json_small_object_parse_us` | 39938.0 | 41792.0 | -4.6% | 2/6 |
| `json_try_stringify_invalid_us` | 726.5 | 748.0 | -3.0% | 2/6 |
| `json_try_stringify_valid_us` | 53000.0 | 53850.0 | -1.6% | 4/6 |
| `json_value_at_us` | 58.50 | 60.00 | -2.6% | 0/6 |
| `json_wide_parse_us` | 62540.0 | 63164.5 | -1.0% | 2/6 |
| `sha256_blocks_us` | 20248.0 | 20914.0 | -3.3% | 2/6 |
| `sha256_incremental_us` | 13532.0 | 13801.5 | -2.0% | 3/6 |
| `sha512_blocks_us` | 12787.0 | 13341.0 | -4.3% | 0/6 |
| `sha512_incremental_us` | 8470.0 | 8424.5 | 0.5% | 3/6 |

The raw JSON retains per-session timings, medians, min/max/mean/stdev, paired
deltas, speedups and checksums.

Interpretation:

- **Confirmed wins:** `hash_digest_hex_us` (`+16.6%`, `6/6`) and
  `json_escaped_stringify_us` (`+10.8%`, `5/6`). The escaped-string path now
  copies plain segments directly into the builder with
  `string_builder.append_range` instead of allocating an intermediate slice per
  segment. The digest-to-hex win reproduces the earlier `1.102-beta` observation.
- **Confirmed regressions:** `json_at_us` (`-13.6%`, `0/6`) and
  `json_mutation_us` (`-5.8%`, `1/6`). Positional access methods (`at`,
  `key_at`, `value_at`) and `as_int` were not edited in this milestone, so the
  access-regression cause is most likely whole-module code layout/inlining
  changes after adding the new JSON paths; this is an observed tradeoff and a
  follow-up optimization limit, not hidden or claimed as noise. Mutation now
  also pays the shared-policy hint update and the per-removal shrink check;
  the 512-entry mutation object stays at the 1024-slot shrink floor, so it does
  not shrink/regrow during the workload. Both are recorded in
  `docs/TODO.md` and should be revisited with code-size/inlining profiling.
- **Flat/noise:** everything else is below the 5% threshold or has split win
  counts. In particular, `json_try_stringify_valid_us` (`-1.6%`, `4/6`) and
  `json_try_stringify_invalid_us` (`-3.0%`, `2/6`) do not establish a checked
  serialization speedup; the one-pass strict path removes the old full
  validation pass for clean parsed documents, but the paired result is flat on
  this host. SHA-256/SHA-512 block and incremental metrics are mixed
  (`sha512_blocks_us` loses `0/6` but the median change is `-4.3%`, below the
  regression threshold; incremental SHA-512 is `+0.5%`, `3/6`). The SHA
  implementation was not changed and no SHA speedup is claimed.
- **Shrink policy:** this run includes the `INDEX_SHRINK_MIN_CAPACITY = 1024`
  floor. Indices of 1024 slots or fewer are never shrunk, so the 512-entry
  benchmark object does not incur clear/repopulate churn; larger indices shrink
  after removals when live entries fall below `capacity / 64`. The 2500-key
  `std_json_index_invariants` fixture exercises the shrink-to-floor path.
- **Scope limits:** these are shared-host Windows x64 observations, not
  universal performance claims. No new synthetic allocation-throughput,
  fragmentation, peak-memory or multithread-allocator harness was added in this
  milestone; HMMM/CDMM evidence also relies on the existing
  `benchmarks/phase5_arena/` and `benchmarks/aor/phase7/` baselines. Native
  Linux validation is deferred in `TODO_FOR_LINUX.md`; no Linux benchmark claim
  is made here.

## Recorded paired results: `1.155-beta` vs `1.151-beta` (Windows x64)

`results-1.155-beta-windows-x64.json` records six timed sessions after one
warmup, alternating baseline and candidate, with every checksum matched. The
baseline is commit `fae67d81` (`1.151-beta`) and its `lib/std` tree; the
candidate is this worktree. Both benchmark binaries were built by the same
candidate compiler (`-O2`, `--warnings=none`) with only the standard-library
module path differing. At benchmark time the candidate's `lib/std/json.nrqba`
matched the tree committed as `941649db`; later commits in this pass are tests
and documentation only. The host is shared and timings are wall-clock
microseconds.

The table shows the paired median in microseconds, the candidate median's
improvement over the baseline median (negative means slower), and how many of
the six sessions the candidate won. The acceptance thresholds documented in
`docs/memory-model/hmmm-performance.md` are: a confirmed win is at least a 5%
median improvement with at least 4/6 session wins; a confirmed regression is at
least a 5% median worsening with at most 2/6 session wins.

| Metric | Baseline (us) | Candidate (us) | Improvement | Candidate wins |
| --- | ---: | ---: | ---: | ---: |
| `hash_digest_hex_us` | 1740.5 | 1739.0 | 0.1% | 4/6 |
| `json_array_at_us` | 68.0 | 68.0 | 0.0% | 2/6 |
| `json_at_us` | 75.5 | 75.5 | 0.0% | 2/6 |
| `json_escaped_stringify_us` | 217586.5 | 213897.0 | 1.7% | 5/6 |
| `json_key_at_us` | 331.5 | 333.5 | -0.6% | 2/6 |
| `json_mutation_us` | 20134.5 | 20779.0 | -3.2% | 3/6 |
| `json_numeric_stringify_us` | 77217.5 | 75262.5 | 2.5% | 4/6 |
| `json_small_array_parse_us` | 31665.0 | 31836.0 | -0.5% | 4/6 |
| `json_small_object_parse_us` | 40886.0 | 41126.5 | -0.6% | 2/6 |
| `json_try_stringify_invalid_us` | 738.0 | 741.5 | -0.5% | 2/6 |
| `json_try_stringify_valid_us` | 53382.0 | 52711.5 | 1.3% | 3/6 |
| `json_value_at_us` | 60.0 | 59.0 | 1.7% | 4/6 |
| `json_wide_parse_us` | 64061.0 | 61924.5 | 3.3% | 4/6 |
| `sha256_blocks_us` | 20542.5 | 20207.5 | 1.6% | 3/6 |
| `sha256_incremental_us` | 13253.0 | 13607.0 | -2.7% | 3/6 |
| `sha512_blocks_us` | 12966.5 | 12956.0 | 0.1% | 3/6 |
| `sha512_incremental_us` | 8433.0 | 8396.0 | 0.4% | 3/6 |

The raw JSON retains per-session timings, medians, min/max/mean/stdev, paired
deltas, speedups and checksums.

Interpretation:

- **No confirmed win or regression.** Every metric's median delta is within
  `-3.2%` to `+3.3%`, and no metric combines a 5% delta with the required win
  count. No speedup is claimed for this milestone; the JSON changes are
  correctness-neutral hot-path maintenance.
- **Targeted regressions from `1.151-beta` cleared:** `json_at_us` is flat
  (`0.0%`, `2/6`) instead of the previous confirmed `-13.6%` / `0/6`
  regression, and `json_mutation_us` is `-3.2%` with `3/6` wins instead of the
  previous `-5.8%` / `1/6` regression, so neither crosses the confirmed
  regression threshold. `json_array_at_us` is also flat (`0.0%`, `2/6`).
- **What changed in `lib/std/json.nrqba`:** only the removal hot path inlines
  the shrink precondition before calling `index_shrink(capacity)`; the
  `INDEX_SHRINK_MIN_CAPACITY = 1024` floor is unchanged, and `at`/`as_int`
  keep their original bodies. An exploratory variant that also inlined the
  `at`/`as_int` bounds and kind checks was rejected before this record because
  a six-session run showed `json_array_at_us` worsening to `-15.4%` with `0/6`
  wins; isolation runs pointed at the inlined `at` body, and reverting the
  accessor changes restored array access to flat. The mutation delta is within
  noise, so the inline precondition is not claimed as a speedup.
- **SHA and other JSON paths:** unchanged code; all SHA block/incremental and
  parse/serialize metrics are flat or split-win within noise. In particular,
  the earlier `hash_digest_hex_us` and `json_escaped_stringify_us` wins seen at
  `1.151-beta` are not reproduced against this baseline because both sides now
  contain that code.
- **Scope limits:** shared-host Windows x64 observations, not universal
  performance claims. No synthetic allocation-throughput, fragmentation,
  peak-memory or multithread-allocator harness was added. Native Linux
  validation and any Linux benchmark remain deferred in `TODO_FOR_LINUX.md`.
