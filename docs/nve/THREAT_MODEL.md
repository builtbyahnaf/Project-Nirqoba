# NVE Threat Model (`1.175-beta`)

This document states what NVE `1.175-beta` protects, what it explicitly does
not protect, and the assumptions behind the static verification, contract and
rejection-policy pipeline. The protection scope is the NVE Phase 5 milestone
(`1.171-beta`); `1.175-beta` is a compiler-correctness maintenance update
that keeps unreachable-clause markers and non-root-module closure link symbols
intact through TIR lowering.

## Scope

NVE `1.175-beta` is a **strict static verification** release with function
contracts and the Phase 5 **static rejection engine**. It proves `require`,
`assert`, `ensure`, `invariant` and negative `reject`/`forbid` conditions
written in `verify { ... }` and `reject { ... }` blocks at compile time over a
conservative integer/boolean/nullability/length and tracked-state-path domain,
checks postconditions on every applicable successful return, and rejects
compilation whenever a reachable obligation is not discharged. A rejection
predicate must be **provably false**; a proven-true forbidden predicate is a
compile-time contradiction (`NRQ3051`, category `forbidden_state`).
Function-entry `require` obligations that cannot be established from the body
are recorded as trust `Assumed` and must be discharged by direct callers; they
are never counted as proofs, and rejection clauses never get that exemption.
There is no runtime enforcement, runtime/hybrid rejection policy, provenance or
taint component.

## Assets

1. **Soundness of acceptance.** A program that compiles must have every
   non-assumed `verify` obligation statically proven, every call-site
   precondition discharged, and no contract/invariant silently weakened. An
   assumption must remain visibly distinct from a proof.
2. **Diagnostic integrity.** Failures must report the stable code, original
   location/expression, proof status, failure category, inferred values,
   explanation and actionable guidance without collapsing distinct failure kinds
   (including rejected forbidden states vs contradicted assertions vs unproven
   proofs vs unsupported predicates).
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
| Source frontend | `.nrqba` text, including malformed `verify`/`reject` blocks, huge nesting, weird identifiers, misplaced `ensure`/`invariant`/`forbid`, nested `old()`, `result` misuse, unsupported clauses/modes/policies | Can write arbitrary source, try to smuggle later-phase syntax (`runtime`, `hybrid`, `assume`, conditional or operation-form rejection), use `verify`/`reject` as identifiers, place blocks in async/comptime functions, or exploit parser recovery |
| Verification engine | Typed AST with expressions the engine does not model (pointers, mutable-reference field access, dynamic indices, external/impure calls, aliasing, unsupported control flow, overflow) | Can attempt to obtain a proof — or a vacuous rejection proof — from an unsupported expression, a side-effecting call, an unverified summary, a stale or contract-incomplete summary, a mismatched `old()` path, a branch/loop without sufficient facts, an unsupported/unknown predicate under negation, or an unreachable path |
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
| T2 | Later-phase syntax silently accepted or approximated | Parser/sema reject `verify runtime`, `verify hybrid`, `reject runtime/hybrid`, `forbid runtime/hybrid`, conditional `reject/forbid ... if|when`, operation-form `reject`, `forbid` in `verify` and `assume` with `NRQ2022`; `ensure`/`invariant` are accepted only in their valid placements, otherwise `NRQ3049`; `old()`/`result` restrictions, including in reject clauses, are enforced in Sema | `negative/nve_verify_mode_*`, `negative/nve_verify_clause_*`, `negative/nve_reject_mode_*`, `negative/nve_reject_conditional_*`, `negative/nve_reject_forbid_in_verify_*`, `nve_contract_old_*_invalid`, `nve_reject_old_invalid`, `nve_reject_result_invalid` |
| T3 | Non-boolean, comptime, async or mis-scoped contract bypasses verification | `check_verify` rejects non-`bool` conditions and comptime/async contexts with `NRQ3049`; placement rules classify `ensure`/`invariant` scopes; async rejection runs on the pre-coroutine AST (including nested blocks) | `negative/nve_verify_non_bool_condition`, `nve_verify_async_*`, `nve_verify_comptime_function`, `nve_contract_object_invariant` / placement fixtures |
| T4 | Side effects duplicated or verification conditions executed; `old()` copies large objects | The verifier is a pure static analysis over the AST and never calls user functions at runtime; `old()` reads a shallow abstract `State` snapshot; TIR emits no runtime code for `VerifyObligation`; emitted programs print only their own output | `NveStaticVerifier.*`, `positive/nve_verify_runtime_nonevaluation`, runtime fixtures at `-O0`/`-O2`/debug |
| T5 | Unsupported/unknown value silently widens into a proof through mutation, merges, aliasing or contract refinement | `VarState` carries unsupported category/reason through assignments, path writes, eval and branch joins; pointer writes invalidate address-taken facts (`mutation_invalidated`); pointer/mutable-ref contract access is unsupported; unknown arithmetic yields `Top` with overflow/divzero reasons | `nve_verify_adversarial_assert_after_unsupported`, `nve_verify_unsupported_merge_propagation`, `nve_contract_alias_pointer_write`, `nve_contract_mutable_ref_unsupported`, unproven overflow/divzero fixtures |
| T6 | Arithmetic overflow/underflow/division-by-zero hidden by algebra or wrapping in a contract | Interval arithmetic checks every representable input; any possible wrap or zero divisor makes the relation unproven with category `overflow` or `division_by_zero`; narrow casts that may truncate are unproven | `NveIntegerDomain.*`, `nve_verify_adversarial_overflow_rewrite`, `nve_verify_unproven_overflow_*`, `nve_contract_overflow_postcondition` |
| T7 | Function summary lies, is stale after a definition/contract change, or hides an unproven obligation | Summaries cover only pure scalar user functions with bodies, reject externs/comptime/pointers/aggregates/impure operations, are validated by definition/dependency fingerprints with dependent invalidation, and become unusable when a contract/invariant is not proven on every return; unusable summaries cannot discharge call-site preconditions | `nve_verify_unsupported_impure_summary`, `nve_contract_call_site_summary_unusable_pre/post`, `SummaryCacheReusedAndInvalidated`, `SummaryCacheInvalidationCascadesToDependents`, `SummaryUnusableWhenContractNotProvenForArguments` |
| T8 | Obligations, contract identity, scope, trust or rejection records removed, reordered or altered in TIR/MLIR/LLVM | TIR verifier checks table/marker pairing and contract metadata (`NRQ3053`); canonical manifest `NVE-MANIFEST-V3` (adds obligation kind `reject`; same 24-field layout) with FNV-1a digest and percent-encoded fields is re-derived and compared at TIR, MLIR translation, MLIR optimization, MLIR lowering, LLVM translation and LLVM optimization/LTO. `1.175-beta` also emits metadata-only markers before block terminators for verification statements after `return`/`break`/`continue` and preserves generated module-prefixed link symbols for non-root-module closures, closing two paths that previously dropped or mismatched obligations | `NveTirIntegrity.*`, `NveVerificationIR.*`, `CallSiteObligationsSurviveLowering`, `nve_verify_unreachable_clauses`/`_o2`, `nve_verify_closure_nonroot_module`/`_o2`, `NveRejection.ManifestRoundTripAndTamper`, `negative/nve_reject_consistency_*` |
| T9 | Build mode or optimization level changes acceptance | Verification completes before lowering; the same static result is used for `check`, `build`, `run`, release/debug and `-O0`/`-O2`; manifest persists in optimized IR | `positive/nve_verify_runtime_*`, `positive/nve_contract_consistency_*`, `negative/nve_contract_consistency_*_contradicted` |
| T10 | Diagnostics hide why a proof failed or mislead a fix | Each failure carries a stable code (`NRQ3050`/`NRQ3051`/`NRQ3052`), location, original expression, proof status, failure category, rule, inferred values, explanation and suggestion; contradicted vs unproven vs unsupported use distinct codes | `NveStaticVerifier.*`, diagnostic assertions throughout negative fixtures |
| T11 | Programs without `verify` blocks break, gain spurious failures, or pay contract-processing cost | Empty manifest is always emitted and checked; contract collection, scope frames, deferred contract state and entry snapshots are skipped for functions with no clauses; programs without obligations compile and run normally with no runtime NVE behaviour | `positive/nve_verify_no_obligations`, `OrdinaryFunctionRecordsNoContractObligations`, `benchmarks/nve/results.json` |
| T12 | Malformed manifests accepted or compared loosely | `decode_manifest` checks header version (`NVE-MANIFEST-V3`), digest, 24-field count and percent-decoding; `compare_manifests` reports missing/extra/changed; tampered manifests are rejected | `NveVerificationIR.ManifestDetectsTamperingAndMalformedInput`, `CompareManifestsReportsMissingExtraChanged` |
| T13 | An assumed precondition or assumed-dependent proof is presented as proven, or a callee precondition is skipped by its caller | Entry `require` that is unproven is recorded `Unproven` with trust `Assumed` and category `assumed_precondition`; proofs depending on it — including reject proofs — inherit trust `Assumed`; direct call sites discharge function-scope preconditions and record call-site obligations sharing the clause `contract_id`; callee-local preconditions are internal, not caller assumptions; method/receiver and indirect calls are explicitly documented as not discharged at the call site and remain `Assumed` | `AssumedPreconditionPropagatesTrustToDependentProof`, `CallSitePreconditionProvenAndLinkedToClause`, `CallSitePreconditionContradictedAtCaller`, `CallSiteSkipsCalleeLocalPrecondition`, `nve_contract_call_site_local_precondition_fail` |
| T14 | A postcondition or invariant is checked on only one return path or against mutated state using stale entry facts | `ensure` and object invariants are deferred and merged over every applicable successful return path; loop/scoped invariant checks cover base/preservation/break/exit and abrupt exits; `old()` reads an immutable entry snapshot while bare names read the current path state | `PostconditionProvenOnEveryReturnPath`, `PostconditionContradictedOnOneReturnPath`, `ObjectInvariantCheckedOnEveryReturn`, `LoopInvariantBasePreservationAndBreak`, `ScopedInvariantCheckedAtDeclarationAndExit`, `nve_contract_*_fail` |
| T15 | A forbidden state is silently accepted, downgraded to a warning, or admitted as an entry assumption | Rejection subjects are never added to the assumed-precondition fact set; a true forbidden predicate is `Contradicted` category `forbidden_state` (`NRQ3051`); unknown/unsupported predicates fail closed (`NRQ3050`/`NRQ3052`); summary use is blocked unless every reject clause is `Proven`; accepted rejection leaves state refined with `P=false` and emits zero runtime code | `NveRejection.*`, `negative/nve_reject_unproven`, `negative/nve_reject_mutation_contradicted`, `negative/nve_reject_standalone_contradicted`, `negative/nve_reject_loop_unproven` |
| T16 | Unsupported/negated rejection predicate is inverted into a proof, or a forbidden predicate evaluated after mutation/aliasing uses stale facts | `reject_outcome_for` inverts `Proven`/`Contradicted` only, never `Unsupported`/`Unproven`; predicate wrapper rejects unsupported categories; mutation, alias/pointer writes and branch joins update or invalidate state before rejection checks; `if`/`when` conditional policies are rejected with `NRQ2022` rather than partially modeled | `NveRejection.UnsupportedFailClosed`, `NveRejection.MutationInvalidatesAndContradicts`, `negative/nve_reject_alias_pointer_write_unproven`, `negative/nve_reject_conditional_unsupported`, `negative/nve_reject_unsupported_external` |
| T17 | Rejection clauses bypass scope, type, async/comptime or pipeline integrity rules | Reject/forbid conditions must be `bool`; placement follows local `require`/`assert` (`FunctionScope`/`Loop`/`ScopedBlock`); `old()`/`result` are rejected in reject clauses (`NRQ3049`); async/comptime blocks are rejected before transforms; obligation kind `reject` round-trips through TIR/MLIR/LLVM under `NVE-MANIFEST-V3` tamper checks (`NRQ3053`) | `negative/nve_reject_{type_not_bool,old_invalid,result_invalid,async_context,comptime_context,consistency_*}`, `NveRejection.*` |

## Explicit non-goals and limits

- **No runtime enforcement.** NVE `1.175-beta` never inserts checks. A condition
  that cannot be proven statically — and a forbidden predicate that cannot be
  proven false — is a compile-time error, not a runtime check or rejection.
- **No runtime, hybrid or conditional rejection policy.** Rejection is static
  only; `reject runtime/hybrid`, `forbid runtime/hybrid`, conditional
  `reject/forbid ... if|when` and operation-form `reject` are rejected with
  `NRQ2022`, not approximated. No policy engine, allow-list/deny-list runtime
  enforcement or counterexample witness is produced.
- **No provenance or taint tracking (Phase 6)**, security
  policies/capabilities/effects, `assume`, or external proof certificates.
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
- **Windows x64 only.** Linux is not validated for `1.175-beta`; macOS is out
  of scope. `TODO_FOR_LINUX.md` records the deferred work. The `1.175-beta`
  Windows x64 qualification passes 91/91 `Nve` unit tests and 143/143 `nve_*`
  integration fixtures (51 positive, 92 negative), including the two
  unreachable-clause marker fixtures and non-root-module closure fixtures.
- **Residual risk:** a defect in the verifier's modeling of an expression,
  contract scoping/caching, or the integrity checks is a correctness bug, not a
  designed bypass; unit, integration, adversarial and integrity tests are the
  current evidence.
