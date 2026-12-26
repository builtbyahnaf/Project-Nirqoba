# NVE Milestone 1.163-beta: Contracts, Invariants, and State Verification

Release label `1.159-beta` -> `1.163-beta`. Branch `main`, starting commit
`8833efb8 docs(nve): record NVE limitations in deferral TODO`. Target: Windows
x64 (`x86_64-pc-windows-msvc`). Numeric project version remains `0.431.0`.

## Summary

This milestone implements **NVE Phase 4** on top of the strict static
verification foundation from `1.159-beta`, without starting Phase 5:

- `verify { ... }` accepts `require`, `assert`, `ensure` and `invariant`
  clauses with `old(...)` and `result` expressions.
- Function preconditions are checked at their declaration point; an unproven
  entry precondition is recorded as trust `Assumed` and must be discharged by
  callers. Direct non-method call sites discharge callee function-scope
  preconditions and record traceable call-site obligations.
- Postconditions are proven on every applicable successful return path,
  including early/multiple returns, branch merges and mutations.
- Loop invariants (base, preservation, `break`, exit), scoped invariants
  (declaration, normal exit, abrupt exits) and object-state invariants on
  `self` methods are checked.
- `old()` reads a shallow abstract snapshot of the entry state for trackable
  state paths; it never copies runtime objects.
- Pointer writes invalidate address-taken facts; pointer/mutable-reference field
  access and external/impure calls in contracts fail closed.
- Compositional summaries are fingerprinted, invalidated with dependents, and
  unusable as proof sources when a contract/invariant is not proven on every
  path.
- Verification metadata is extended to `NVE-MANIFEST-V2` (contract identity,
  scope and trust) and checked across TIR, MLIR and LLVM.
- Overhead controls keep clause-free functions on the ordinary path and reuse
  summaries/preconditions; benchmarks cover four corpora.

Deliberately **not** implemented (Phase 5+): `verify runtime`, `verify hybrid`,
`assume`, `reject` and the rejection engine, runtime enforcement, provenance/
taint tracking, security policies/capabilities/effects, proof certificates,
verified lowering, advanced concurrency/termination/liveness reasoning,
SMT/theorem proving, and cross-module summary persistence. HMMM + CDMM,
deterministic ownership and the existing compiler/runtime architecture are
unchanged.

## Environment and starting point

- Starting commit: `8833efb8` (`docs(nve): record NVE limitations in deferral
  TODO`) on `main`.
- Baseline compiler for benchmarks: `1.155-beta`, built from `1a86180b` in a
  separate worktree (`..\nirqoba-baseline-1155`).
- Candidate compiler: `Nirqoba version 1.163-beta`, built on Windows 11
  (`Windows-11-10.0.26300-SP0`) with MSVC and LLVM/MLIR `23.1.4`.
- Only the release label in the root `CMakeLists.txt` changed
  (`1.159-beta` -> `1.163-beta`); numeric project version remains `0.431.0`.
- Pre-existing unrelated worktree changes (`compiler/lib/CLI/Driver.cpp`,
  `docs/compiler/cli.md`, `tests/unit/cli_test.cpp`, and the existing Altair
  entries in `docs/TODO.md`) were preserved untouched and are not part of this
  milestone's commits.

## Phase 0: Reconnaissance findings

The Phase 4 start audited the `1.159-beta` verification stack before changing
code:

- **Where contracts belong.** `TypeChecker::check_verify` is the single place
  that validates `verify` block placement, condition type, async/comptime
  contexts, and `old()`/`result` usage. It was extended in place rather than
  introducing a parallel semantic pass.
- **How obligations flow.** Sema produces verification sites; TIR stores an
  obligation table/markers; `TirToMlir` attaches per-function and module
  attributes; `LLVMEmitter` emits named metadata `nirqoba.nve`; the
  `CompilationPipeline` compares an expected canonical manifest at every stage.
  Phase 4 extends these existing records rather than adding a second channel.
- **What the static verifier could express.** The Phase 3 `StaticVerifier`
  tracked scalar ranges/truth/nullability/literal lengths and path-indexed
  fields with branch refinement and conservative loop widening. Phase 4 adds
  contract state paths, deferred return checks, entry snapshots, invariant
  checking and summaries on top of that abstract state.
- **Key gaps found and resolved:**
  - contract clauses beyond `require`/`assert` were rejected;
  - no entry-state snapshot or deferred per-return checking existed;
  - call sites did not discharge callee preconditions;
  - summaries had no contract completeness signal;
  - obligation records had no contract identity/scope/trust fields.
- **Boundaries kept:** no runtime verification code, no rejection engine, no
  changes to HMMM/CDMM or ownership semantics, and no new dependencies.
