# Macro Phase 15 — Closures and First-Class Functions

**Version:** `0.847-beta` (Phase 15)
**Baseline:** `803fc8d2` (`0.831-beta`, Macro Phase 14)
**Date:** 29 November 2026

## 1. Deliverables

| Step | Deliverable | Status |
|---|---|---|
| 1 | Lexing, parsing, AST for anonymous functions (`fn(...) -> R { ... }` and `|...| -> R { ... }`), function/closure types (`fn(T) -> R`, `ptr fn(...) -> R`, `ptr function`), `ClosureExpr`, and indirect calls | **Delivered** |
| 2 | Capture detection across nested scopes, synthesized `ClosureEnv_N`, shared CDMM cells for mutated captures, and implicit body function rewrite with leading `env` parameter | **Delivered** |
| 3 | Fat-pointer lowering `{ code_ptr, env_ptr }`, CDMM lifetime classification (Arena for non-escaping closures/cells, GC for escaping closures/cells), trampoline emission, and indirect call lowering | **Delivered** |
| 4 | Capture-free closures and named functions degrading to raw C-FFI function pointers (`ptr function` / `ptr fn(...) -> R`), with compile-time rejection of capturing closures in FFI positions | **Delivered** |
| 5 | Unit and integration fixtures for all cases, full green suites, and version bump to `0.847-beta` | **Delivered** |

## 2. Implementation Summary

### Frontend and Type System
* `TypeKind::Function` in `Common/Type.h` and `Common/Type.cpp` represents first-class
  function signatures with 16-byte, 8-byte-aligned `{ ptr code_ptr, ptr env_ptr }`
  layout; offset `+8` (`env_ptr`) is registered as a GC-traced pointer slot.
* `Parser.cpp` accepts `fn(args) -> ret { body }` (both `name: type` and `type name`
  parameter forms) and `|args| -> ret { body }` / `|| { body }`, function type
  annotations (`fn(T) -> R`, `ptr fn(T) -> R`, `ptr function`), and postfix indirect
  calls on arbitrary expressions.

### Semantic Analysis and Capture Rewrite
* `TypeChecker.cpp` tracks enclosing frames and active closures to resolve free variables
  and classify captures as by-value (unmutated) or boxed (mutated `var`/parameter).
* Immutable `let` captures cannot be mutated inside a closure.
* Each closure synthesizes `ClosureEnv_N` in the struct table and rewrites its body into
  an implicit `__nrq_closure_N(ptr ClosureEnv_N __env, ...)` function; capture-free
  closures also synthesize a C-ABI entry point `__nrq_closure_N_c(...)` when degraded to
  a C function pointer.
* Passing a capturing closure where a C function pointer is required is rejected with
  `NRQ3040`.

### TIR, CDMM Lifetimes, and MLIR Lowering
* Added `OpKind::ClosureNew`, `OpKind::FunctionRef`, and `OpKind::CallIndirect` to TIR
  (`IR.h`, `IR.cpp`, `Printing.cpp`, `Verifier.cpp`, `Builder.cpp`).
* `LifetimeAnalysis.cpp` classifies `closure.alloc_env` and `closure.alloc_cell` sites,
  models acyclic environment-to-cell containment without falsely triggering cyclic-graph
  escapes, and prevents call-site arena ABI rewriting on address-taken functions.
* `TirToMlir.cpp` lowers `ClosureNew` and `FunctionRef` via internal `LLVM::LLVMFuncOp`
  trampolines (`LLVM::AddressOfOp`), lowers `CallIndirect` via indirect `LLVM::CallOp`,
  routes unclaimed closure allocations to `nrq_gc_allocate_planned` with `__cell_*`
  reference offset tables, and keeps non-escaping closure environments and cells in
  bounded frame arenas.
* `PassPipeline.cpp` guards `MarkTailCallsPass` against indirect `LLVM::CallOp` calls
  with no static callee attribute.

## 3. Verification

* **Unit suite:** `575/575` passed (including parser, sema, and CDMM lifetime tests for
  closures and FFI degradation).
* **Integration suite:** `822/822` passed (including `closure_non_escaping_arena`,
  `closure_escaping_gc`, `closure_capture_mutation`, `closure_ffi_qsort`,
  `closure_nested_and_first_class`, `closure_capturing_to_ffi`, and
  `closure_immutable_capture_mutation`).
* **Compiler version:** `nirqoba --version` reports `0.847-beta (Phase 15)`.
* **Tree status:** Clean and ready for Macro Phase 16 (Algebraic Data Types).
