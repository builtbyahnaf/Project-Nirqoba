# Phase 0.991-prerelease — LLVM Debug Translation & Factory QA

Release label `0.989-beta` -> `0.991-prerelease`. Transitions the compiler from
feature development into factory quality-check and establishes the foundational
LLVM debug metadata (`!dbg`, `DICompileUnit`, `DISubprogram`, `DILocation`)
translation pipeline while keeping the production release path completely free
of debug-info overhead.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | Added `--debug` flag (`emit_debug_info`) to `CommandLineOptions`, `PipelineOptions`, and CLI driver, distinct from `--debug-enabled` | `compiler/include/nirqoba/CLI/CommandLine.h`, `compiler/include/nirqoba/Driver/CompilationPipeline.h`, `compiler/lib/CLI/Driver.cpp` |
| 2 | Propagated `emit_debug_info` into `translate_tir_to_mlir` and `build_lowering_pipeline`, linking `MLIRLLVMIRTransforms` and scheduling `createDIScopeForLLVMFuncOpPass(LineTablesOnly)` only when `--debug` is active | `compiler/CMakeLists.txt`, `compiler/include/nirqoba/Lowering/TirToMlir.h`, `compiler/lib/Lowering/TirToMlir.cpp`, `compiler/include/nirqoba/Lowering/PassPipeline.h`, `compiler/lib/Lowering/PassPipeline.cpp` |
| 3 | Implemented `LLVMEmitter` using `llvm::DIBuilder` to emit a canonical relocatable `DICompileUnit`, per-function `DISubprogram` nodes, scoped `!dbg` `DILocation` metadata, and `llvm::verifyModule` validation when `--debug` is set, with zero `DIBuilder` work on release builds | `compiler/include/nirqoba/Backend/LLVMEmitter.h`, `compiler/lib/Backend/LLVMEmitter.cpp`, `compiler/CMakeLists.txt` |
| 4 | Wired `translate_mlir_to_llvm_ir` and `emit_debug_info` through `CompilationPipeline` | `compiler/lib/Driver/CompilationPipeline.cpp` |
| 5 | Added unit tests for `--debug` flag parsing, verified LLVM debug metadata emission, and release-mode debug-info isolation | `tests/unit/cli_test.cpp`, `tests/unit/mlir_pipeline_test.cpp` |
| 6 | Added `.nrqba` integration fixtures for `--debug --emit=llvm`, release `--emit=llvm` isolation, and `--debug` build-and-run at `-O2` and `-O0` | `tests/integration/cli/debug_llvm_metadata/`, `tests/integration/cli/release_llvm_no_debug/`, `tests/integration/positive/debug_build_and_run/`, `tests/integration/positive/debug_build_and_run_o0/` |
| 7 | Bumped release label to `0.991-prerelease` and updated release history | `CMakeLists.txt`, `docs/VERSION_LOG.md`, `reports/phase-991.md` |
