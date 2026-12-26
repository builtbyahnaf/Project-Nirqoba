# NVE Threat Model (`1.163-beta`)

This document states what NVE `1.163-beta` protects, what it explicitly does
not protect, and the assumptions behind the static verification and contract
pipeline.

## Scope

NVE `1.163-beta` is a **strict static verification** milestone with function
contracts. It proves `require`, `assert`, `ensure` and `invariant` conditions
written in `verify { ... }` blocks at compile time over a conservative
integer/boolean/nullability/length and tracked-state-path domain, checks
postconditions on every applicable successful return, and rejects compilation
whenever a reachable obligation is not discharged. Function-entry `require`
obligations that cannot be established from the body are recorded as trust
`Assumed` and must be discharged by direct callers; they are never counted as
proofs. There is no runtime enforcement, rejection engine, provenance or taint
component.

## Assets

1. **Soundness of acceptance.** A program that compiles must have every
   non-assumed `verify` obligation statically proven, every call-site
   precondition discharged, and no contract/invariant silently weakened. An
   assumption must remain visibly distinct from a proof.
2. **Diagnostic integrity.** Failures must report the stable code, original
   location/expression, proof status, failure category, inferred values,
   explanation and actionable guidance without collapsing distinct failure kinds.
3. **Source/runtime equivalence of verification metadata.** The obligation set,
   including `contract_id`, `contract_scope` and trust classification, recorded
   from analysis must be preserved through TIR, MLIR and LLVM IR.
4. **No unintended runtime behaviour.** Verification conditions, `old()`
   snapshots and call-site checks must never be evaluated at runtime or
   evaluated twice; `old()` must not copy runtime objects.
5. **Existing language guarantees.** HMMM + CDMM memory management,
   deterministic ownership, and existing compile/runtime diagnostics remain in
   force.

## Trust boundaries and adversaries

| Boundary | Untrusted input | Adversary capability |
|---|---|---|
| Source frontend | `.nrqba` text, including malformed `verify` blocks, huge nesting, weird identifiers, misplaced `ensure`/`invariant`, nested `old()`, `result` misuse, unsupported clauses/modes | Can write arbitrary source, try to smuggle later-phase syntax (`runtime`, `hybrid`, `assume`, `reject`), use `verify` as an identifier, place `verify` in async/comptime functions, or exploit parser recovery |
| Verification engine | Typed AST with expressions the engine does not model (pointers, mutable-reference field access, dynamic indices, external/impure calls, aliasing, unsupported control flow, overflow) | Can attempt to obtain a proof from an unsupported expression, a side-effecting call, an unverified summary, a stale or contract-incomplete summary, a mismatched `old()` path, or a branch/loop without sufficient facts |
| Contract boundary | Callee preconditions, postconditions, invariants and caller arguments | A caller may omit or weaken a precondition; a callee may assume its precondition inside its body or hide an unproven postcondition on one return path; method/indirect calls may bypass call-site discharge |
| Middle-end / backend | TIR, MLIR and LLVM IR produced by the compiler | A compiler defect or pass that drops, reorders or mutates verification table entries/markers/metadata, including contract metadata, must not silently remove or weaken obligations |
| Platform/build | Windows x64 host toolchain, optimization levels (`-O0`, `-O2`), debug/release modes | Configuration-dependent behaviour must not change verification results |

Out of scope as adversaries: a malicious compiler binary, tampered toolchain,
malicious OS/hardware, or a programmer who edits generated IR by hand. The
integrity checks detect internal stage mismatches, not an attacker with full
control of the compiler executable.

## Threats and mitigations

| # | Threat | Mitigation | Evidence |
|---|---|---|---|
| T1 | Unknown or unsupported condition is treated as true | Four proof states only (`Proven`, `Contradicted`, `Unproven`, `Unsupported`) plus separate trust (`Verified`, `Assumed`, `External`); any non-`Proven` obligation other than a recorded entry assumption produces an error and fails compilation; unsupported never becomes an assumption | `NveStaticVerifier.*`, `negative/nve_verify_unproven_*`, `negative/nve_verify_unsupported_*`, `negative/nve_contract_*` |
| T2 | Later-phase syntax silently accepted or approximated | Parser/sema reject `verify runtime`, `verify hybrid`, `assume`, `reject` with `NRQ2022`; `ensure`/`invariant` are accepted only in their valid placements, otherwise `NRQ3049`; `old()`/`result` restrictions are enforced in Sema | `negative/nve_verify_mode_*`, `negative/nve_verify_clause_*`, `negative/nve_contract_ensure_*`, `nve_contract_malformed_ensure`, `nve_contract_old_*_invalid` |
| T3 | Non-boolean, comptime, async or mis-scoped contract bypasses verification | `check_verify` rejects non-`bool` conditions and comptime/async contexts with `NRQ3049`; placement rules classify `ensure`/`invariant` scopes; async rejection runs on the pre-coroutine AST (including nested blocks) | `negative/nve_verify_non_bool_condition`, `nve_verify_async_*`, `nve_verify_comptime_function`, `nve_contract_object_invariant` / placement fixtures |
| T4 | Side effects duplicated or verification conditions executed; `old()` copies large objects | The verifier is a pure static analysis over the AST and never calls user functions at runtime; `old()` reads a shallow abstract `State` snapshot; TIR emits no runtime code for `VerifyObligation`; emitted programs print only their own output | `NveStaticVerifier.*`, `positive/nve_verify_runtime_nonevaluation`, runtime fixtures at `-O0`/`-O2`/debug |
| T5 | Unsupported/unknown value silently widens into a proof through mutation, merges, aliasing or contract refinement | `VarState` carries unsupported category/reason through assignments, path writes, eval and branch joins; pointer writes invalidate address-taken facts (`mutation_invalidated`); pointer/mutable-ref contract access is unsupported; unknown arithmetic yields `Top` with overflow/divzero reasons | `nve_verify_adversarial_assert_after_unsupported`, `nve_verify_unsupported_merge_propagation`, `nve_contract_alias_pointer_write`, `nve_contract_mutable_ref_unsupported`, unproven overflow/divzero fixtures |
| T6 | Arithmetic overflow/underflow/division-by-zero hidden by algebra or wrapping in a contract | Interval arithmetic checks every representable input; any possible wrap or zero divisor makes the relation unproven with category `overflow` or `division_by_zero`; narrow casts that may truncate are unproven | `NveIntegerDomain.*`, `nve_verify_adversarial_overflow_rewrite`, `nve_verify_unproven_overflow_*`, `nve_contract_overflow_postcondition` |
| T7 | Function summary lies, is stale after a definition/contract change, or hides an unproven obligation | Summaries cover only pure scalar user functions with bodies, reject externs/comptime/pointers/aggregates/impure operations, are validated by definition/dependency fingerprints with dependent invalidation, and become unusable when a contract/invariant is not proven on every return; unusable summaries cannot discharge call-site preconditions | `nve_verify_unsupported_impure_summary`, `nve_contract_call_site_summary_unusable_pre/post`, `SummaryCacheReusedAndInvalidated`, `SummaryCacheInvalidationCascadesToDependents`, `SummaryUnusableWhenContractNotProvenForArguments` |
| T8 | Obligations, contract identity, scope or trust removed, reordered or altered in TIR/MLIR/LLVM | TIR verifier checks table/marker pairing and contract metadata (`NRQ3053`); canonical manifest `NVE-MANIFEST-V2` with FNV-1a digest and percent-encoded fields (24 per record) is re-derived and compared at TIR, MLIR translation, MLIR optimization, MLIR lowering, LLVM translation and LLVM optimization/LTO | `NveTirIntegrity.*`, `NveVerificationIR.*`, `CallSiteObligationsSurviveLowering` |
| T9 | Build mode or optimization level changes acceptance | Verification completes before lowering; the same static result is used for `check`, `build`, `run`, release/debug and `-O0`/`-O2`; manifest persists in optimized IR | `positive/nve_verify_runtime_*`, `positive/nve_contract_consistency_*`, `negative/nve_contract_consistency_*_contradicted` |
| T10 | Diagnostics hide why a proof failed or mislead a fix | Each failure carries a stable code (`NRQ3050`/`NRQ3051`/`NRQ3052`), location, original expression, proof status, failure category, rule, inferred values, explanation and suggestion; contradicted vs unproven vs unsupported use distinct codes | `NveStaticVerifier.*`, diagnostic assertions throughout negative fixtures |
| T11 | Programs without `verify` blocks break, gain spurious failures, or pay contract-processing cost | Empty manifest is always emitted and checked; contract collection, scope frames, deferred contract state and entry snapshots are skipped for functions with no clauses; programs without obligations compile and run normally with no runtime NVE behaviour | `positive/nve_verify_no_obligations`, `OrdinaryFunctionRecordsNoContractObligations`, `benchmarks/nve/results.json` |
| T12 | Malformed manifests accepted or compared loosely | `decode_manifest` checks header version (`NVE-MANIFEST-V2`), digest, 24-field count and percent-decoding; `compare_manifests` reports missing/extra/changed; tampered manifests are rejected | `NveVerificationIR.ManifestDetectsTamperingAndMalformedInput`, `CompareManifestsReportsMissingExtraChanged` |
| T13 | An assumed precondition or assumed-dependent proof is presented as proven, or a callee precondition is skipped by its caller | Entry `require` that is unproven is recorded `Unproven` with trust `Assumed` and category `assumed_precondition`; proofs depending on it inherit trust `Assumed`; direct call sites discharge function-scope preconditions and record call-site obligations sharing the clause `contract_id`; callee-local preconditions are internal, not caller assumptions; method/receiver and indirect calls are explicitly documented as not discharged at the call site and remain `Assumed` | `AssumedPreconditionPropagatesTrustToDependentProof`, `CallSitePreconditionProvenAndLinkedToClause`, `CallSitePreconditionContradictedAtCaller`, `CallSiteSkipsCalleeLocalPrecondition`, `nve_contract_call_site_local_precondition_fail` |
| T14 | A postcondition or invariant is checked on only one return path or against mutated state using stale entry facts | `ensure` and object invariants are deferred and merged over every applicable successful return path; loop/scoped invariant checks cover base/preservation/break/exit and abrupt exits; `old()` reads an immutable entry snapshot while bare names read the current path state | `PostconditionProvenOnEveryReturnPath`, `PostconditionContradictedOnOneReturnPath`, `ObjectInvariantCheckedOnEveryReturn`, `LoopInvariantBasePreservationAndBreak`, `ScopedInvariantCheckedAtDeclarationAndExit`, `nve_contract_*_fail` |

## Explicit non-goals and limits

- **No runtime enforcement.** NVE `1.163-beta` never inserts checks. A condition
  that cannot be proven statically is a compile-time error, not a runtime check
  or rejection.
- **No provenance or taint tracking**, security policies/capabilities/effects,
  `assume`, `reject`, Phase 5 rejection engine, or external proof certificates.
- **No memory-safety proof.** Pointer dereferences, dynamic indexing, mutable
  reference field access, object ownership, borrowing, allocation lifetimes and
  aggregate contents not represented as tracked state paths are rejected as
  unsupported in obligations rather than modelled. Mutation through pointers
  invalidates local facts conservatively.
- **No deep or arbitrary `old()`.** `old()` is limited to trackable state paths
  at function entry and reads a shallow abstract snapshot; nested `old()`,
  `result` inside `old()`, and copying arbitrary expressions or heap objects are
  rejected.
- **Limited compositionality.** Summaries are pure-scalar, per compilation unit,
  fingerprinted and invalidated; method/receiver and indirect calls do not
  discharge preconditions at call sites, and recursive calls are not
  summarised. Unproven contracts make a summary unusable rather than being
  trusted.
- **No cross-function invariant or loop-invariant inference.** Explicit loop,
  scoped and object-state invariants are checked; dynamic loops generally leave
  values unknown unless the domain can establish the invariant. Termination,
  liveness and concurrency reasoning are absent.
- **Nullability and string/array length support is deliberately narrow.**
  `@Nullable` nullness is not yet refined by guards, fixed-array `.length` is a
  type error (`NRQ3015`), and variable `.length` is unproven; string literal
  `.length` is proven.
- **FFI and external functions are unverified.** Any call with no body is
  `unsupported/unverified_call` unless it is a recognised builtin with an exact
  model; external/impure calls in contract paths are unsupported.
- **Windows x64 only.** Linux is not validated for this milestone; macOS is out
  of scope. `TODO_FOR_LINUX.md` records the deferred work.
- **Residual risk:** a defect in the verifier's modeling of an expression,
  contract scoping/caching, or the integrity checks is a correctness bug, not a
  designed bypass; unit, integration, adversarial and integrity tests are the
  current evidence.
