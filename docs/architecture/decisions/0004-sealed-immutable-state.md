# ADR 0004: Sealed Immutable State and Unified Security Ownership

- **Status:** Accepted
- **Date:** 2026-12-29
- **Release:** `1.231-beta` (S0 Security Foundations and Architectural
  Reconciliation; S1 Sealed Immutable State)

## Context

The language already distinguishes `const` bindings, non-owning read-only
borrows (`readonly T&`), and tracked mutable working values with lazy
copy-on-write (`T working = readonly source`). NVE provides the existing
compile-time verification, provenance, capability, resource, concurrency,
constant-time, proof/translation-validation, FFI-trust, and dependency-trust
subsystems. Security documentation also contained stale milestone headers and
implicit assumptions about where guarantees are enforced.

S1 needed permanent post-initialization immutability without adding a parallel
ownership model, per-object metadata, hidden allocation, locks, or runtime
checks. The design also had to remain compatible with existing `const`,
`readonly T&`, copy-on-write working values, and the standard library.

## Decision

1. **`seal` is a semantic extension of the existing ownership/borrow system.**
   AST, parser, Sema, generic instantiation, comptime checks, and symbol state
   track sealed declarations and one-time transitions. Sealed state is merged
   with existing conditional ownership (`sealed` means sealed on at least one
   live path; `definitely_sealed` means every live path completed a seal).
2. **Compile-time enforcement is primary.** Sema rejects mutation, moves or
   copies of non-copyable sealed values, escaping addresses/borrows, mutable
   container operations, closure capture, callback/async handoff, mutable or
   escaping borrow parameters, unsupported types, partial initialization, and
   invalid transitions. Diagnostics use `NRQ3071` with binding/path context;
   closure capture keeps `NRQ3043`; existing immutable-borrow diagnostics keep
   their legacy codes for compatible behavior.
3. **Sealed state is represented in TIR as an explicit marker with no runtime
   semantics.** The TIR verifier independently enforces sealed-storage
   invariants across the CFG, derived pointers, field/index paths, borrows,
   calls, returns, and generated cleanup. MLIR preserves the marker as a no-op
   and records `nirqoba.sealed_slots`; LLVM and optimization/LTO stages contain
   no sealed metadata or runtime checks.
4. **Existing immutable-borrow hardening is scoped to sealed-derived aliases
   where legacy standard-library code depends on raw address extraction.**
   Writes through immutable borrows and returned immutable borrows remain
   rejected for all explicit immutable borrows. Raw address extraction and
   pointer-field handoff from ordinary non-sealed borrows remain legacy
   behavior; sealed-derived borrows are marked and cannot be addressed,
   extracted as pointer/owning fields, passed to mutable/raw-pointer
   parameters, indirectly called, sent through channels, or passed to `extern`.
   An immutable borrow parameter of sealed state is allowed only when the
   callee's checked effect summary has no write or escape effect for it.
5. **NVE remains the owner of verification infrastructure.** Seal is
   integrated into existing NVE verifiers (memory-safety, provenance, static
   verification, FFI trust defaults) as ordinary no-op/state operations rather
   than a competing verifier. No new verification subsystem or manifest format
   is introduced.
6. **Guarantee boundaries are explicit.** `seal` is a local-binding guarantee.
   `const`, `readonly T&`, and tracked working values keep their existing
   semantics. C code or unsupported raw-pointer paths that never receive sealed
   state through the checked language boundary are outside the guarantee.
   Non-sealed legacy immutable-borrow raw-pointer FFI behavior is documented
   as legacy, not as sealed safety. Linux and Debug qualification remain
   deferred/unsupported.

## Consequences

- No per-object metadata, hidden allocation, locks, or runtime checks are
  added; the focused sealed/non-sealed comparison produced byte-identical LLVM
  IR and object code and identical executable size.
- Existing `const`, `readonly T&`, copy-on-write working, generic, closure,
  FFI, and container regression suites continue to pass on Windows x64
  `RelWithDebInfo`.
- Rules are checked after generic instantiation and across module boundaries.
  Sealable types are intentionally restricted to layouts whose state can be
  made transitively immutable; strings, pointers, references, views, ADTs,
  closures, channels, tasks, and borrowed/reference-bearing or dynamic-array
  struct fields are rejected.
- Array views over sealed storage are rejected; sealed dynamic arrays support
  `.length`, `.capacity`, and indexed reads.
- Defense-in-depth TIR verification catches hand-built or transformed IR that
  writes a sealed slot after `Seal`; generated cleanup may only null a sealed
  slot after generated destruction for that slot in the same basic block.

## Alternatives rejected

- **Runtime guards or per-object sealed flags:** adds object overhead and
  runtime checks for a property fully decidable at compile time.
- **A separate sealed ownership system:** duplicates ownership, move, and
  destruction rules and risks divergent semantics.
- **Allowing any `&sealed` borrow:** permits mutation through mutable borrows,
  pointers, containers, callbacks, and FFI.
- **Allowing methods on sealed receivers:** language methods use mutable `self`
  contracts; immutable operations are exposed through plain reads and
  immutable borrow functions.
- **Blanket rejection of legacy address extraction from all immutable
  borrows:** broke existing standard-library FFI read paths; scoped instead to
  sealed-derived aliases and checked callee effects.
