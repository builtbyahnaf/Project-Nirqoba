# Phase 20 Tooling Benchmark

This benchmark measures the two V2 Micro-Phase 20 deliverables with real
workloads on Windows x64 (`RelWithDebInfo`):

- **TOML file loading (`main.nrqba`):** a generated 8,962-byte manifest with
  package metadata, 100 inline dependency tables and 32 `[[target]]` entries is
  loaded from disk 100 times; a missing-file path and a malformed TOML path are
  each exercised 500 times. Each round validates the returned data, error
  classification and formatted error length with a checksum.
- **Module dependency resolution (`run_benchmark.py`):** a generated project
  with 32 layered modules plus `shared` and `main` (34 source files, 97 import
  edges, including repeated diamond imports of `shared` and repeated root
  imports) is checked 5 times after one untimed warm-up, then run once to
  confirm the compiled program executes. `check` measures the compiler's full
  module discovery, dependency ordering, parse, semantic analysis and
  diagnostic pass.

## Run

```powershell
python benchmarks/phase20_tooling/run_benchmark.py
```

The compiler defaults to `build/msvc-dev/bin/nirqoba.exe`; override it with
`--compiler`. The script writes `benchmarks/phase20_tooling/results.json` and
prints the metrics. It exits nonzero if compilation, a TOML phase, a module
check or the module run fails.

## Recorded baseline (`1.082-beta`, Windows x64, RelWithDebInfo)

Measured on `win32` with `build/msvc-dev/bin/nirqoba.exe`:

| Workload | Rounds | Result | Time |
|---|---:|---|---:|
| TOML `load_file` of 8,962-byte manifest | 100 | checksum 14500, ok | 2,821 ms |
| TOML missing-file error path + format | 500 | checksum 82000, ok | 18 ms |
| TOML malformed-file parse error + format | 500 | checksum 1054000, ok | 41 ms |
| Module graph `check` (34 files, 97 edges) | 5 | ok; median 52.82 ms | 265.04 ms total |

The module graph's minimum was 51.27 ms and maximum 55.45 ms across the five
measured runs; the one-run compiled program also exited 0. Timings are
whole-millisecond for the in-program TOML phases and wall-clock milliseconds
around the compiler process for the module graph. They depend on the machine,
build configuration and filesystem cache, so `results.json` is the measured
baseline for this phase rather than a portable performance contract.
