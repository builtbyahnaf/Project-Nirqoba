# Phase 0.992-prerelease: FFI Hardening, ANSI Escapes, Linker Flags & TUI Stdlib Groundwork

Release label `0.991-prerelease` -> `0.992-prerelease`. Resolves two critical
C++ compiler bugs (variadic FFI signature leakage and CDMM ownership of raw
`extern "C"` pointer returns), extends the lexer and CLI linker interface, and
adds foundational synchronous timing, local-state PRNG, and Win32 terminal
modules to `lib/std/`.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | Fixed variadic FFI call-site state leak by propagating `external_fixed_parameter_count` and constructing `var_callee_type` per call site | `compiler/include/nirqoba/Frontend/Ast.h`, `compiler/include/nirqoba/TIR/IR.h`, `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/TIR/Builder.cpp`, `compiler/lib/Lowering/TirToMlir.cpp` |
| 2 | Fixed CDMM ownership misclassification for raw pointers returned from `extern "C"` functions so they default to unowned raw pointers | `compiler/lib/Sema/TypeChecker.cpp` |
| 3 | Added `\e` (`0x1B`) and `\xNN` hex escape sequences in string and character literals | `compiler/lib/Frontend/Lexer.cpp` |
| 4 | Added `--link-lib <name>` and `--link-arg <arg>` CLI flags and wired them into the system linker invocation | `compiler/include/nirqoba/CLI/CommandLine.h`, `compiler/include/nirqoba/Driver/CompilationPipeline.h`, `compiler/lib/CLI/Driver.cpp`, `compiler/lib/Driver/CompilationPipeline.cpp` |
| 5 | Added synchronous `time.sleep_ms(int32)` wrapper with async `task.sleep` contrast docstring | `lib/std/time.nrqba` |
| 6 | Added local-state PCG32 `random.Rng` PRNG class | `lib/std/random.nrqba` |
| 7 | Scaffolded Win32 Console API + ANSI/TrueColor `terminal.Terminal` module with raw mode, ANSI flushing, and non-blocking `poll_key()` | `lib/std/terminal.nrqba` |
| 8 | Added 3 new C++ unit tests and 7 new `.nrqba` integration regression fixtures | `tests/unit/lexer_test.cpp`, `tests/unit/cli_test.cpp`, `tests/integration/positive/` |
| 9 | Bumped release label to `0.992-prerelease` and updated `VERSION_LOG.md` | `CMakeLists.txt`, `docs/VERSION_LOG.md`, `reports/phase-992.md` |
