# System Programming Foundations Benchmark

This benchmark measures the Windows system-programming APIs added in V2
Micro-Phase 1. It is deliberately separate from the compiler and runtime tests:
it records wall-clock times on the current machine rather than asserting them.

## Workloads

- **Filesystem streaming vs whole-file read**: writes an 8 MiB file in 64 KiB
  chunks with `fs.File.write_bytes`, reads it back in 64 KiB chunks with
  `read_chunk`, and compares that with `fs.read_bytes` loading the whole file.
- **Recursive traversal**: builds a tree of 25 package directories with 12
  files each (300 entries) and times `fs.walk`.
- **Glob traversal**: times one `**/*.nrqba` query, a three-pattern
  `glob_many` request that shares one directory-listing cache, and 20 rounds of
  `glob_many` versus 20 rounds of three separate `glob.glob` calls.
- **Path normalization**: times 20,000 lexical `path.normalize` calls on a path
  with spaces, `.`/`..`, repeated separators and a drive prefix.

## Run

```powershell
python benchmarks/system_foundations/run_benchmark.py
```

The compiler defaults to `build/msvc-dev/bin/nirqoba.exe`. Override it with
`--compiler`. The script writes `benchmarks/system_foundations/results.json`
and prints the parsed metrics. The benchmark cleans its temporary directory and
returns a nonzero exit code if any step fails or cleanup fails.

## Interpretation notes

Milliseconds are whole milliseconds from `time.monotonic_ms`; a single call can
report `0` when a phase finishes in less than one millisecond, so repeated
rounds are used for the glob cache comparison. Results depend on the machine,
disk and Windows filter cache. Treat `results.json` as the measured baseline for
this phase, not as a portable performance contract.
