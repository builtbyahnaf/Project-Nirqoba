# Phase 0.989-beta — Environment Integration & TIR Source Locations

Release label `0.987-beta` -> `0.989-beta`. Adds the standard process
environment surface (`lib/std/env.nrqba`), CLI argument forwarding for
`nirqoba run` and `nirqoba test`, AST-to-TIR source location propagation with
compiler-generated markers, and debug-only relocatable Rust-style diagnostics
and fix suggestions while keeping the release path flagship-level fast.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | Implemented Win32 `nrq_env_has` and `nrq_env_exit` and wired `env_windows.cpp` into runtime CMake | `runtime/include/nirqoba/runtime/env.h`, `runtime/src/env_windows.cpp`, `runtime/CMakeLists.txt` |
| 2 | Classified `nrq_env_exit` (`noreturn`) and `nrq_env_has` in runtime attributes | `compiler/include/nirqoba/Lowering/RuntimeAttributes.h` |
| 3 | Allowed contextual `var` as function declaration name and qualified callee for `env.var` | `compiler/lib/Frontend/Parser.cpp` |
| 4 | Added Sema + MLIR lowering for `env.has`, `env.variable`, `env.argument_table`, and `env.exit` with `import env;` stdlib override | `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/Lowering/TirToMlir.cpp` |
| 5 | Added `lib/std/env.nrqba` (`args() -> List<string_owned>`, `var(string) -> Result<string_owned, int>`, `exit(int)`) | `lib/std/env.nrqba` |
| 6 | Forwarded post-script and `--` arguments in `nirqoba run` and `nirqoba test` | `compiler/lib/CLI/Driver.cpp` |
| 7 | Added `relocatable_source_path`, `Op::compiler_generated`, `Function::location`, and ambient `LocationScope` inheritance in TIR | `compiler/include/nirqoba/Diagnostics/SourceLocation.h`, `compiler/lib/Diagnostics/DiagnosticEngine.cpp`, `compiler/include/nirqoba/TIR/IR.h`, `compiler/lib/TIR/Builder.cpp` |
| 8 | Enabled relocatable TIR and MLIR `FileLineColLoc`/`NameLoc` emission strictly on `--debug-enabled`, keeping release builds location-free | `compiler/lib/TIR/Printing.cpp`, `compiler/lib/Lowering/TirToMlir.cpp`, `compiler/lib/Driver/CompilationPipeline.cpp` |
| 9 | Added debug-only relocatable Rust-style diagnostic rendering with contextual `= help:` fix suggestions | `compiler/include/nirqoba/Diagnostics/`, `compiler/lib/Diagnostics/DiagnosticRenderer.cpp`, `compiler/lib/Driver/CompilationPipeline.cpp` |
| 10 | Added `env` injection in `tests/run_tests.py`, 4 C++ unit tests, and 6 `.nrqba` integration fixtures | `tests/run_tests.py`, `tests/unit/`, `tests/integration/` |
| 11 | Bumped release label to `0.989-beta` | `CMakeLists.txt`, `docs/VERSION_LOG.md` |
