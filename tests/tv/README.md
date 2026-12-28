# NVE Phase 10 translation-validation tests

These suites exercise the independent translation-validation tooling added in
`1.217-beta`. They are standalone Python scripts outside the CMake unit-test
binary because they drive `nirqoba.exe`, `nirqoba-tv-gen.exe` and
`nirqoba-tv-check.exe` as separate processes.

- `run_tv_cli_tests.py` builds canonical `NVE-TRANSFORM-V1` bundles directly in
  Python and qualifies the checker's positive, tampering, behavior, ABI,
  resource-limit and generator paths without using the compiler.
- `run_tv_compiler_tests.py` compiles the four NVE integration fixtures with the
  real compiler, captures every emitted artifact (AST, TIR, MLIR, raw LLVM,
  optimized LLVM, COFF object and PE executable), builds the six-boundary chain
  with `nirqoba-tv-gen` and runs adversarial mutations against those real
  outputs.
- `run_tv_tests.py` runs the suites (or one with `--suite`) against binaries in
  `--bin-dir` (default `build/msvc-dev/bin`).

Example:

```
python tests/tv/run_tv_tests.py
```

The bundles are evidence records checked by the independent TV kernel; a
`Proven` result establishes that the independent checker accepted the supplied
transformation evidence for the supported subset, not that the compiler or its
semantics are formally verified end to end.
