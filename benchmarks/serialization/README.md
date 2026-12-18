# Serialization Foundations Benchmark

This benchmark measures the pure-Nirqoba TOML and JSON implementations added
in V2 Micro-Phase 2. It generates every input in memory from fixed loops, so
the workloads are reproducible without fixture files.

## Workloads

- **JSON nested**: one object with 300 nested item objects (number, string,
  boolean, float and array fields). Parse, compact serialize and 2-space pretty
  serialize are timed separately.
- **JSON numeric-heavy**: an array of 2,000 integers, fractional numbers and
  exponent-form numbers.
- **JSON string-heavy**: an object with 250 keys whose values contain escaped
  quotes, escaped newlines and Unicode text.
- **TOML nested**: 150 packages, each with a table and a nested `.meta` table.
- **TOML numeric-heavy**: 1,500 keys with decimal integers, hexadecimal
  integers and exponent-form floats.
- **TOML string-heavy**: 300 keys with quoted strings containing escapes and
  Unicode text.

Each measurement repeats the operation (10 rounds for JSON, 5 for TOML) and
reports whole milliseconds from `time.monotonic_ms`, plus a checksum of parsed
node counts or serialized byte lengths. Parse and serialize phases run
independently; no result is reused between timings except the document parsed
before the serialize phase.

## Run

```powershell
python benchmarks/serialization/run_benchmark.py
```

The compiler defaults to `build/msvc-dev/bin/nirqoba.exe`. Override it with
`--compiler`. The script writes `benchmarks/serialization/results.json` and
prints the parsed metrics. It returns a nonzero exit code if a workload fails.

## Interpretation notes

Milliseconds are whole milliseconds, so a single operation can round to `0`.
The checksums verify that every round processed the same data. Memory usage is
not measured here: the runtime does not expose a stable allocation counter for
this benchmark, and the node-pool ownership model is validated by the unit,
integration and memory-model suites instead. Results depend on the machine and
build configuration; treat `results.json` as the measured baseline for this
phase, not as a portable performance contract.
