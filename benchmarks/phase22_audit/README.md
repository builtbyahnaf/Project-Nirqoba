# Phase 22 audit benchmarks

`run_benchmark.py` generates deterministic workloads in a temporary directory and
writes one JSON result file. It covers the paths optimized or evaluated in the
`1.089-psi` audit:

- `sema_if_600_locals_250_ifs`: `nirqoba check` on one function with 600 live
  locals and 250 sequential `if`/`else` statements (branch symbol-state cost).
- `module_graph_34_check` and `module_graph_130_check`: `nirqoba check` on the
  generated multi-module graphs (import lookup and canonicalization cost).
- `large_source_16mib_check`: `nirqoba check` on a 16 MiB source file (source
  read cost).
- `string_from_int_400k`: 400,000 `string.from_int` calls covering boundaries and
  pseudo-random values, printing checksum and `time.cycles()`.
- `alloc_loop_20k_arrays` and `array_traversal_1m_x5`: the existing
  `pre_mmm_baseline` array programs, used as controls.

Usage:

```sh
python benchmarks/phase22_audit/run_benchmark.py \
  --compiler build/msvc-dev/bin/nirqoba.exe \
  --out build/phase22_audit_results.json
```

Use `--compiler-rounds` and `--runtime-reps` to increase sample counts. Results
are specific to the host, compiler configuration, and filesystem cache; compare
builds on the same machine in the same session. The checked-in `results.json` is
the Windows x64 RelWithDebInfo run recorded for `1.089-psi`; the `1.091-psi`
baseline/current comparison using the same runner is recorded in
`docs/VERSION_LOG_v2.md`.
