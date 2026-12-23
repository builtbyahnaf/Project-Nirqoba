# 00: Architecture Overview

**Current Release:** `1.1-stable` (LLVM/MLIR 23.1.4, Windows x64 MSVC; Linux x86_64 natively validated)

## 1. Compiler Pipeline

Project Nirqoba implements a staged native compiler built on C++20, MLIR, and LLVM 23.1.4:

```text
Source (.nrqba) + lib/std/*.nrqba + Nirqoba.toml
      |
SourceFile & SourceLocation
      |
Maximally-Munching Lexer
      |
Recursive-Descent Parser (AST)
      |
Semantic & Type Analysis (TypeChecker, SymbolTable, GenericInstantiation)
  - Type checking, trait/impl resolution, OOP visibility
  - Ownership, move, borrow, and lifetime validation
      |
Typed Nirqoba Representation (TIR)
  - SSA value numbering, explicit stack slots, CDMM strategy decisions
  - Escape & lifetime analysis, Drop synthesis, root liveness
  - Relocatable SourceLocation attachment (debug paths only)
      |
TirToMlir Translation
  - Emits Nirqoba MLIR Dialect (`nrq`) + LLVM/Arith/CF/Func dialects
  - Relocatable FileLineColLoc / NameLoc under --debug / --debug-enabled
      |
MLIR Pass Pipeline
  - Canonicalization, CSE, SCCP, bounds-guard lowering, `nrq-to-llvm`,
    `convert-func-to-llvm`, `reconcile-unrealized-casts`
  - `createDIScopeForLLVMFuncOpPass(LineTablesOnly)` under --debug only
      |
LLVM IR Translation (`LLVMEmitter`)
  - Release path: direct `mlir::translateModuleToLLVMIR` (zero DIBuilder overhead)
  - Debug path (`--debug`): `llvm::DIBuilder` canonical `DICompileUnit`,
    `DISubprogram` per function, scoped `!dbg` `DILocation`, `llvm::verifyModule`
      |
LLVM PassBuilder Optimization Pipeline
  - `-O0`..`-O3`, `-Os`, `-Oz`, `--ipo`, `--pgo-*`, `--fast-math`, SIMD vectorization
      |
ObjectEmitter (TargetMachine: portable / native / explicit)
      |
Native COFF Object (.obj)
      |
Linker (lld-link / link.exe) + nirqoba_runtime.lib (or nirqoba_runtime_debug.lib)
  + opt-in static libraries requested via `[build] link_libs` / `--link-lib`
    (nirqoba_sqlite, nirqoba_image, nirqoba_audio, nirqoba_font)
      |
Native Executable (.exe)
```

## 2. Stage Boundaries & Invariants

Each compiler stage has strict ownership and knowledge boundaries:

- **Lexer (`compiler/lib/Frontend/Lexer.cpp`):** Tokenizes UTF-8 source into `std::vector<Token>`. Never throws or exits; emits diagnostics and produces `Invalid` tokens on scan errors.
- **Parser (`compiler/lib/Frontend/Parser.cpp`):** Builds the AST for modules, imports, structs, enums/ADTs, traits, `impl` blocks, generics, functions, closures, `async`/`await`, `attempt` blocks, `extern "C"`, and expressions. Does not resolve types or symbols.
- **Sema (`compiler/lib/Sema/`):** Resolves modules and symbols, monomorphizes generic types/functions/impls lazily, enforces OOP visibility (`public`/`private`), validates `register` non-escaping constraints, checks ownership/moves/borrows, and annotates AST types.
- **TIR (`compiler/lib/TIR/`):** Target-independent typed IR carrying ownership categories, resource domains, lifetime relations, destruction obligations (`Drop` walks), borrow flow, escape analysis, and CDMM placement decisions.
- **MLIR (`nrq` dialect & `compiler/lib/Lowering/`):** Encapsulates high-level Nirqoba semantics before lowering to the MLIR LLVM dialect. Preserves relocatable source locations strictly on debug builds.
- **Backend & Linker (`compiler/lib/Backend/`, `compiler/lib/Driver/`):** `LLVMEmitter` translates MLIR to LLVM IR (attaching verified `DIBuilder` metadata under `--debug`), `Optimization` runs the LLVM PassBuilder pipeline, `ObjectEmitter` emits COFF objects, and `LinkerEnvironment` links against `nirqoba_runtime.lib` (or `nirqoba_runtime_debug.lib` under `--debug-enabled`) and Windows CRT libraries. Opt-in third-party static libraries (`nirqoba_sqlite`, `nirqoba_image`, `nirqoba_audio`, `nirqoba_font`) live beside the runtime libraries and are linked only when a project or the command line asks for them, so a minimal program links none of them.
