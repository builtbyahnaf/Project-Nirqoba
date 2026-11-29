# Macro Phase 15 — Closures and First-Class Functions (slice 15a)

**Version:** unchanged at `0.831-beta` (no bump: the phase is not complete)
**Baseline:** `bf7ac309` (`0.831-beta`, Macro Phase 14)
**Date:** 29 November 2026

## 1. What this phase asked for

| Step | Deliverable | Status in this pass |
|---|---|---|
| 1 | Lexing, parsing, AST for anonymous functions; a function type; a `ClosureExpr` node | **Delivered** |
| 2 | Capture detection, synthesized `ClosureEnv_N`, method rewrite with an env parameter | **Not delivered** |
| 3 | Fat-pointer lowering `{code_ptr, env_ptr}`, CDMM allocation for the environment, call sites | **Not delivered** |
| 4 | Capture-free closures degrading to C function pointers for FFI | **Not delivered** |
| 5 | Integration fixtures for all four cases, version bump to `0.847-beta` | **Partial** (parser tests + one negative fixture; no bump) |

This is an honest partial: the frontend half of Step 1 is in the tree and green, and
Steps 2-4 are specified below against the exact code they have to touch. Nothing was
committed that claims a language feature the compiler cannot run.

## 2. Delivered

### Syntax

`fn` was already a reserved token whose only diagnostic told the user to write
`function` instead. It now parses an anonymous function wherever an expression is
allowed:

```nirqoba
var add = fn (a: int, b: int) -> int { return a + b; };
```

Parameters are `name: type` pairs, separated by commas; `-> T` is optional; the body is
a block. A closure written without a block is rejected with `NRQ3040` and a message that
shows the accepted shape.

### AST

`Expr::Kind::Closure` and `ClosureExpr` hold the written parameter list
(`std::vector<Parameter>`, reusing the declaration's parameter model), the optional
return type, and the body `BlockStmt`. The node is a faithful record of the source: the
implicit function it becomes and the environment it captures are semantic-analysis
results, so they do not live in the AST.

`AstPrinter` renders the node as `fn (a: int, b: int) -> int { ... }`, which is what
`--emit=ast` and the parser diagnostics show.

### Type checking

A closure expression is typed as an error with `NRQ3040`:

```
error[NRQ3040]: closures are not implemented yet: an anonymous function needs its
captured environment and a code pointer, which the Phase 15b lowering adds
```

That is the deliberate boundary: the frontend accepts the syntax and names the missing
piece, instead of miscompiling a closure into something with different lifetime
semantics.

### Tests

* `ParserTest.ClosureExpressionCarriesParametersReturnTypeAndBody` — the AST shape:
  two parameters with their names and types, the return annotation, and the body block.
* `ParserTest.ClosureWithoutABlockIsRejected` — the malformed form is a parse error.
* `negative/closure_not_lowered` — the diagnostic and its exit status, through the real
  driver.

Unit suite: **569/569**. Integration suite: **816/816**.

## 3. Why the rest is a second pass

The remaining work is not a bigger version of Step 1; it is a lowering feature that
touches four layers that currently have no indirect-call or environment concept:

1. **No function type.** `TypeKind` has no function/closure kind, and `TypeData` has no
   signature payload. Adding one ripples through every exhaustive `switch (TypeKind)`
   in `Type.cpp`, `DataLayout.cpp`, `tir_type_to_mlir`, the struct catalog and the
   verifier.
2. **No indirect call in TIR.** `tir::OpKind::Call` carries a `callee` *string*, and
   `TirToMlir` emits `LLVM::CallOp` against a symbol. Calling through a value needs a
   new op (`CallIndirect`, with the callee as an operand) plus its lowering, verifier
   and printer cases.
3. **No function address as a value.** Nothing today produces the address of a
   function; `LLVM::AddressOfOp` would be the lowering for it.
4. **Environment allocation is a lifetime decision.** `ClosureEnv_N` has to be a
   synthesized struct in the catalog (`register_generated_struct` is the existing
   precedent), and its storage must be chosen by the existing analyzer: arena/stack when
   the closure does not escape, collector storage when it does. That is the part with
   the real safety content, and it needs the escape question answered *before* the
   allocation is emitted.

Steps 2-4 are therefore one coherent increment (15b), not three independent ones.

## 4. Plan for 15b (concrete)

| Change | File | Landing point |
|---|---|---|
| `TypeKind::Function` + signature payload, `Type::function_type(params, ret)` | `Common/Type.h`, `Common/Type.cpp` | `TypeData`; every `switch (kind())` |
| Function type spelling `fn (T, T) -> R` in annotations | `Frontend/Parser.cpp` | `parse_type_annotation` |
| Capture analysis: name lookup falls back to enclosing scopes, records captured bindings | `Sema/TypeChecker.cpp` | `check_expression`'s `Closure` case, plus a scope stack alongside `symbols_` |
| Synthesized `ClosureEnv_N` struct + implicit function with a leading `env` parameter | `Sema/TypeChecker.cpp` | `register_generated_struct`, `Program::functions()` append (the async desugaring is the precedent) |
| `ClosureNew` (env allocation + pack `{code, env}`) and `CallIndirect` | `TIR/IR.h`, `TIR/Builder.cpp` | new `OpKind` values |
| `llvm.mlir.addressof`, `inttoptr`, `llvm.call` through a value | `Lowering/TirToMlir.cpp` | the `OpKind::Call` case in `translate_operation` |
| Escape decision for the environment | `Sema/TypeChecker.cpp`, `TIR/LifetimeAnalysis.cpp` | existing escape analysis, extended to the synthesized struct |
| Capture-free closures as plain C function pointers | `Sema`, `Lowering` | skip the environment entirely when the capture list is empty |

The fat pointer should be represented as a two-word value. Two options were considered:
a first-class function type (cleaner diagnostics, bigger type-system ripple) and a
struct `{ code, env }` whose `code` word is an integer address (no new aggregate member
type, but the call site has to cast). 15b should implement the first option, because the
FFI step needs a real function type to tell C what the callback's signature is.

## 5. Repository state

* `nirqoba --version` → `0.831-beta (Phase 14)`: the version is deliberately **not**
  bumped, because `0.847-beta` would claim a closure implementation that does not exist.
* `docs/VERSION_LOG.md` has no Phase 15 entry for the same reason.
* Phase 16 (algebraic data types) should not start until 15b lands: closures and ADTs
  interact through the environment struct (a captured ADT value has to be captured by
  value, and its destructor has to run at closure release), so designing the ADT
  representation first would mean redesigning the environment twice.
