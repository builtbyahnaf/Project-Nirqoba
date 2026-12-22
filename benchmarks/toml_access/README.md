# Typed TOML Access Benchmark

This benchmark measures the typed TOML configuration access and diagnostic
helpers added in V2 Micro-Phase 19. It parses one fixed in-memory project
manifest once, then repeats lookup and validation work against that parsed
document. The manifest is generated from fixed loops and is 2,508 bytes: package
metadata, toolchain fields, server/TLS tables, 20 inline dependency tables, 12
`[[target]]` array-of-table entries, a release profile and environment keys.

## Workloads

- **Lookup (500 rounds):** required lookups for `package.name`,
  `package.version`, `package.edition`, `package.authors`, `toolchain.compiler`
  and `toolchain.target`, then iteration over every dependency table with
  required `version` and optional `path`/`optional` lookups.
- **Nested (300 rounds):** `server.host`, `server.port`, nested
  `server.tls.enabled`, iteration over all 12 `[[target]]` elements with
  `element_table` and required fields, then `profile.release.opt_level` and
  `debug`.
- **Diagnostic (500 rounds):** one wrong-type optional lookup
  (`server` requested as an integer), one missing required key, and
  `format_diagnostic` for each error.

Each phase computes a checksum over the returned values or formatted diagnostic
lengths/positions, so a phase fails if a lookup stops returning the expected
data. Timings come from `time.monotonic_ms` and are whole milliseconds.

## Run

```powershell
python benchmarks/toml_access/run_benchmark.py
```

The compiler defaults to `build/msvc-dev/bin/nirqoba.exe`. Override it with
`--compiler`. The script writes `benchmarks/toml_access/results.json` and
prints the parsed metrics. It returns a nonzero exit code if compilation fails
or any phase reports `*_ok` other than `1`.

## Recorded baseline (`1.078-beta`, Windows x64, RelWithDebInfo)

Measured on `win32` with `build/msvc-dev/bin/nirqoba.exe`:

| Phase | Rounds | Time | Checksum |
|---|---:|---:|---:|
| Lookup (package, toolchain, 20 dependencies) | 500 | 26 ms | 149500 |
| Nested (server/TLS, 12 targets, release profile) | 300 | 7 ms | 2518500 |
| Diagnostic (wrong type, missing key, formatting) | 500 | 3 ms | 5571500 |

`manifest_bytes = 2508`, and `parse_ok`, `lookup_ok`, `nested_ok` and
`diagnostic_ok` were all `1`. Whole-millisecond timing means short phases can
round coarsely, and results depend on the machine and build configuration;
treat `results.json` as the measured baseline for this phase, not as a portable
performance contract. Memory usage is not measured here: the runtime does not
expose a stable allocation counter for this benchmark, and cleanup is covered
by `tests/memory_model/std_toml_typed_cleanup/`.
