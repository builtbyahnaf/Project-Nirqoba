# NVE Threat Model (`1.202-beta`)

This document states what NVE `1.193-beta` protects, what it explicitly does
not protect, and the assumptions behind the static verification, contract,
rejection-policy, provenance/taint, Phase 7 runtime-enforcement, Phase 8.1
memory-safety, Phase 8.2 secret handling and Phase 8.3 capability security
pipeline. The protection scope is the NVE Phase 5 milestone (`1.171-beta`),
the `1.175-beta` compiler-correctness maintenance update, NVE Phase 6
(provenance and taint engine) introduced in `1.178-beta`, NVE Phase 6.1
(standard-library sink coverage closure) in `1.181-beta`, NVE Phase 7
(runtime enforcement engine) in `1.185-beta`, NVE Phase 8.1 (memory-safety
integration) in `1.189-beta`, the compiler-only opt-in policy, security
advisory catalog and fixed runtime rejection event in `1.193-beta`, Phase
8.2 secret handling in `1.197-beta`, and Phase 8.3 capability security in
`1.202-beta`.

## Scope

NVE `1.193-beta` retains **strict static verification** for static-mode clauses
with function contracts, the Phase 5 **static rejection engine**, and the
Phase 6 **compile-time provenance and taint engine**, and the Phase 7
**runtime enforcement engine**. Static-mode proofs, contracts and negative
rejection behave exactly as before; NVE is opt-in and ordinary code needs no
annotation or runtime support.

Phase 7 adds explicit `verify runtime`/`verify hybrid` and
`reject runtime`/`reject hybrid` clause-point predicates for `require`,
`assert` and `reject`/`forbid`. Every runtime/hybrid clause is still checked
by the static engine first: a statically proven clause emits no guard, a
contradicted clause still fails compilation (`NRQ3051`), and an unresolved
clause becomes `RuntimeEnforced`. `require`/`assert` emit a mandatory
`nrq_nve_guard` call that fails closed with deterministic `NRQ3061` diagnostics
and exit code 70 when policy configuration is invalid, the guard budget or
deadline is exhausted, or the predicate does not hold. Explicit runtime
`reject`/`forbid` instead call the non-fatal `nrq_nve_reject_guard`, emit only
the fixed `NRQ_NVE: Operation rejected.` event and branch to a safe zero/void
return without terminating the process (`1.193-beta`). Runtime helper
predicates cover named capability/policy/trust-boundary/provenance allow-lists
and resource limits; `provenance("label")` is an allow-list lookup, not
runtime taint tracking. Runtime/hybrid `ensure`, `invariant` and `assume`,
conditional/operation-form rejection and runtime taint tracking remain absent.

Phase 6 remains a compile-time-only provenance/taint analysis with no runtime
metadata or taint propagation. Phase 7 does not alter the Phase 6 algebra; it
adds clause-point runtime checks and deployment policy helpers as a separate
layer. For `1.185-beta`, `NVE-MANIFEST-V4` recorded `RuntimeEnforced`
obligations (24-field layout); `1.189-beta` upgraded the manifest to
`NVE-MANIFEST-V5` and it is compared at every stage.

`1.193-beta` makes NVE opt-in at the compiler level. Ordinary valid code needs
no NVE annotation and receives no runtime guard, metadata or verification
entry. Modeled provenance flows are advisory `NRQ4100`-`NRQ4110` security
warnings by default (`advisory` policy); the root manifest `[nve] policy` or
`--nve-policy=enforce` selects fail-closed `NRQ3060` errors. The policy never
weakens explicit `verify`/`reject` clauses and has no source-level opt-out
marker. Advisory warnings carry a structured limits disclosure and an exact
AI-agent directive and never auto-edit source, insert guards or enable NVE.

In `1.189-beta`, Phase 8.1 adds `nve::MemorySafetyVerifier`
(`compiler/include/nirqoba/NVE/MemorySafety.h`,
`compiler/lib/NVE/MemorySafety.cpp`) to `TypeChecker::run_static_verification`
after `StaticVerifier` and `ProvenanceEngine` for functions that already carry
an NVE verification record (verify clauses). It appends eight `memory_*`
obligation kinds and the `static_bound` field in `NVE-MANIFEST-V5` (25 fields
total, appending after the V4 24-field record) and binds eligible
runtime-enforced nullability and static-bounds guards directly to the
protected TIR operations. Secret/erasure was added in Phase 8.2
(`1.197-beta`) and capability authority checking in Phase 8.3
(`1.202-beta`); broader effect inference and
resource/`budget`/`deadline`/`tmr<T>` integration remain absent.

## Assets

1. **Soundness of acceptance and enforcement.** In static mode, a program
   that compiles must have every non-assumed `verify` obligation statically
   proven, every call-site precondition discharged, and no contract/invariant
   silently weakened. An assumption must remain visibly distinct from a proof.
   In runtime/hybrid mode, every unresolved clause must remain guarded at its
   clause point and fail closed if the guard cannot establish compliance;
   statically proven clauses remain free of runtime checks.
2. **Diagnostic integrity.** Failures must report the stable code, original
   location/expression, proof status, failure category, inferred values,
   explanation and actionable guidance without collapsing distinct failure kinds
   (including rejected forbidden states vs contradicted assertions vs unproven
   proofs vs unsupported predicates).
3. **Source/runtime equivalence of verification metadata.** The obligation set,
   including `contract_id`, `contract_scope`, trust classification and
   `RuntimeEnforced` proof state, recorded from analysis must be preserved
   through TIR, MLIR and LLVM IR.
4. **No unintended runtime behaviour.** Static verification conditions, `old()`
   snapshots and call-site checks must never be evaluated at runtime or
   evaluated twice; `old()` must not copy runtime objects. A runtime-enforced
   condition must be evaluated exactly once at its clause point and its result
   must reach a guard that optimization/LTO cannot remove, duplicate, hoist or
   weaken.
5. **Existing language guarantees.** HMMM + CDMM memory management,
   deterministic ownership, and existing compile/runtime diagnostics remain in
   force.
6. **Soundness of provenance acceptance.** A value reaching a sensitive sink
   without the reviewed sanitizer guarantee for that exact context must be
   reported or made visible; unknown/missing/unsupported information must never
   erase taint or grant safety. Under the default `advisory` policy a confirmed
   modeled flow must produce a dedicated `NRQ4100`-`NRQ4110` warning with the
   exact AI-agent directive and limits, never silently disappear and never be
   downgraded below the warning it is.
7. **No provenance overhead in emitted programs.** Provenance facts are
   compiler analysis state only; no runtime metadata, hidden allocation,
   duplicate runtime pass, new TIR obligation or manifest table entry is
   introduced. Phase 7's `provenance(label)` runtime helper is a separate
   allow-list predicate and does not add per-value taint metadata.
8. **Fail-closed runtime policy and resources.** Missing or malformed runtime
   configuration, unavailable policies, guard-budget exhaustion and deadline
   expiry must never be treated as success; resource/configuration failures
   override predicate categories without losing clause identity/location.
9. **Secret-free deterministic runtime diagnostics.** A fatal `require`/
   `assert` guard failure must report condition kind/text, source location,
   obligation identity, failure category, function and context without
   printing runtime operand values or secrets, and must terminate
   deterministically. An explicit runtime rejection must emit exactly the fixed
   `NRQ_NVE: Operation rejected.` event, with no operation name, location,
   condition, operand, secret, stack or attacker-controlled text, must not
   execute the protected operation, and must leave the process running.
10. **Policy is not a guarantee.** `advisory` must not be presented as safe and
    `enforce` must not be presented as whole-program security. Only explicit
    supported NVE obligations provide the specific guarantees they state;
    compilation success alone certifies nothing.
11. **Soundness of capability authorization.** In a capability-active
    compilation, no non-entry function may perform or delegate a modeled
    capability-requiring operation outside its module ceiling or declared
    `@requires`, and no token use may succeed beyond the token's statically
    guaranteed authority (including attenuated, revoked, unknown, non-token,
    smuggled, returned, captured or joined values). Unknown external authority
    must remain conservative (`ffi.call` / `call.unknown`). Capability checks
    must never add runtime metadata, guards or weaken existing provenance,
    secret, memory or explicit `verify` behavior, and ordinary unannotated
    code must remain unaffected.

## Trust boundaries and adversaries

| Boundary | Untrusted input | Adversary capability |
|---|---|---|
| Source frontend | `.nrqba` text, including malformed `verify`/`reject` blocks, huge nesting, weird identifiers, misplaced `ensure`/`invariant`/`forbid`, nested `old()`, `result` misuse, unsupported clauses/modes/policies | Can write arbitrary source, try to smuggle later-phase syntax (`runtime`, `hybrid`, `assume`, conditional or operation-form rejection), use `verify`/`reject` as identifiers, place blocks in async/comptime functions, or exploit parser recovery |
| Verification engine | Typed AST with expressions the engine does not model (pointers, mutable-reference field access, dynamic indices, external/impure calls, aliasing, unsupported control flow, overflow) | Can attempt to obtain a proof — or a vacuous rejection proof — from an unsupported expression, a side-effecting call, an unverified summary, a stale or contract-incomplete summary, a mismatched `old()` path, a branch/loop without sufficient facts, an unsupported/unknown predicate under negation, or an unreachable path |
| Contract boundary | Callee preconditions, postconditions, invariants and caller arguments | A caller may omit or weaken a precondition; a callee may assume its precondition inside its body or hide an unproven postcondition on one return path; method/indirect calls may bypass call-site discharge |
| Middle-end / backend | TIR, MLIR and LLVM IR produced by the compiler | A compiler defect or pass that drops, reorders or mutates verification table entries/markers/metadata, including contract metadata, must not silently remove or weaken obligations |
| Platform/build | Windows x64 host toolchain, optimization levels (`-O0`, `-O2`), debug/release modes | Configuration-dependent behaviour must not change verification results |
| Provenance engine | Typed AST, source/sink classifications, reviewed sanitizer catalog, function summaries, closure shapes and external/FFI contracts | Can attempt to route untrusted data to a sensitive sink through indirect calls, aliases, containers, closures, branches/loops, `attempt`/defer, cross-module calls, FFI or missing summaries; can confuse sanitizer contexts, use arbitrary functions/transforms as fake sanitizers, smuggle SQL via string concatenation, or exploit unknown provenance |
| Sanitizer library and catalog | `lib/std/sanitize.nrqba` implementations and reviewed catalog contracts | A sanitizer that does not actually escape its context, or a catalog entry treating a transform/user function as a sanitizer, would grant false safety |
| Runtime configuration | Environment variables `NIRQOBA_NVE_CAPABILITIES`, `NIRQOBA_NVE_POLICIES`, `NIRQOBA_NVE_TRUST_BOUNDARIES`, `NIRQOBA_NVE_PROVENANCE`, `NIRQOBA_NVE_MAX_GUARDS`, `NIRQOBA_NVE_DEADLINE_MS` | Deployment configuration can omit lists, be malformed, be changed after startup, name a different label, or set tight/exhausted limits; an attacker may try to make an unconfigured check pass or reset the policy snapshot |
| Runtime guard and helper ABI | Optimized IR/LLVM, `nrq_nve_guard`, `nrq_nve_reject_guard`, `lib/std/nve.nrqba` helpers, concurrent threads | A compiler optimization/LTO defect could remove or weaken a guard; a program could call a similarly named user function, misuse helper return values, race guard counters or bypass the budget/deadline; a guard is only a clause-point predicate and cannot prevent check-use races on mutable shared memory. The reject guard has no metadata parameters and branches through the compiler-generated safe return path |
| Runtime diagnostics | Violating guard metadata and process exit | A failure message could leak operand values/secrets, omit the category/obligation/location, run user cleanup unpredictably or produce a non-deterministic exit path |
| Capability declarations and tokens | `@capability`/`@requires` annotations, `Capability` tokens, catalog operation names, closures/thunks, indirect targets and FFI boundaries | Can attempt to exceed the module ceiling, omit `@requires`, escalate through a declaration, call a requiring callee from an unannotated caller, attenuate upward, use a revoked/empty/unknown/non-token value, smuggle authority through struct fields, containers, returns, captures, alias overwrites, branches or conditional joins, use a computed capability name, call unresolved indirect targets or FFI without the conservative capability, or exploit unmodeled standard-library functions |

Out of scope as adversaries: a malicious compiler binary, tampered toolchain,
malicious OS/hardware, or a programmer who edits generated IR by hand. The
integrity checks detect internal stage mismatches, not an attacker with full
control of the compiler executable.

## Threats and mitigations

| # | Threat | Mitigation | Evidence |
|---|---|---|---|
| T1 | Unknown or unsupported condition is treated as true | Five proof states (`Proven`, `Contradicted`, `Unproven`, `Unsupported`, `RuntimeEnforced`) plus separate trust (`Verified`, `Assumed`, `External`). Static mode still fails compilation for any non-`Proven` obligation other than a recorded entry assumption. Runtime/hybrid mode converts unresolved clauses to `RuntimeEnforced` (never a proof) and emits a mandatory guard; unsupported never becomes an assumption or a static proof | `NveStaticVerifier.*`, `NveRuntimeMode.*`, `negative/nve_verify_unproven_*`, `negative/nve_verify_unsupported_*`, `negative/nve_contract_*` |
| T2 | Unsupported runtime/hybrid syntax silently accepted or approximated | `verify runtime|hybrid` accepts only `require`/`assert`/`reject` clause-point guards; `reject runtime|hybrid { forbid ...; }` is accepted as standalone rejection. `ensure`/`invariant` in runtime/hybrid blocks, `assume`, conditional `reject/forbid ... if|when`, operation-form `reject`, bare `reject runtime/hybrid` without a block, and `forbid` inside `verify` are rejected with `NRQ2022`. Other `ensure`/`invariant` placement rules still use `NRQ3049`; `old()`/`result` restrictions apply including reject clauses | `negative/nve_verify_mode_*` (static-only cases), `negative/nve_runtime_*` (unsupported constructs/modes), `negative/nve_verify_clause_*`, `negative/nve_reject_conditional_*`, `negative/nve_reject_forbid_in_verify_*`, `nve_contract_old_*_invalid`, `nve_reject_old_invalid`, `nve_reject_result_invalid` |
| T3 | Non-boolean, comptime, async or mis-scoped contract bypasses verification | `check_verify` rejects non-`bool` conditions and comptime/async contexts with `NRQ3049`; placement rules classify `ensure`/`invariant` scopes; async rejection runs on the pre-coroutine AST (including nested blocks) | `negative/nve_verify_non_bool_condition`, `nve_verify_async_*`, `nve_verify_comptime_function`, `nve_contract_object_invariant` / placement fixtures |
| T4 | Side effects duplicated or verification conditions executed; `old()` copies large objects | Static verification is a pure analysis over the AST; `old()` reads a shallow abstract `State` snapshot; static `VerifyObligation` emits no runtime code. In runtime/hybrid mode only `RuntimeEnforced` clauses evaluate their condition exactly once at the clause point and pass the bool to `nrq_nve_guard`; proven clauses are eliminated without evaluating the condition | `NveStaticVerifier.*`, `NveRuntimeMode.*`, `positive/nve_verify_runtime_nonevaluation`, `positive/nve_runtime_guard_side_effect_once`, `positive/nve_runtime_guard_static_elimination`, runtime fixtures at `-O0`/`-O2`/debug |
| T5 | Unsupported/unknown value silently widens into a proof through mutation, merges, aliasing or contract refinement | `VarState` carries unsupported category/reason through assignments, path writes, eval and branch joins; pointer writes invalidate address-taken facts (`mutation_invalidated`); pointer/mutable-ref contract access is unsupported; unknown arithmetic yields `Top` with overflow/divzero reasons | `nve_verify_adversarial_assert_after_unsupported`, `nve_verify_unsupported_merge_propagation`, `nve_contract_alias_pointer_write`, `nve_contract_mutable_ref_unsupported`, unproven overflow/divzero fixtures |
| T6 | Arithmetic overflow/underflow/division-by-zero hidden by algebra or wrapping in a contract | Interval arithmetic checks every representable input; any possible wrap or zero divisor makes the relation unproven with category `overflow` or `division_by_zero`; narrow casts that may truncate are unproven | `NveIntegerDomain.*`, `nve_verify_adversarial_overflow_rewrite`, `nve_verify_unproven_overflow_*`, `nve_contract_overflow_postcondition` |
| T7 | Function summary lies, is stale after a definition/contract change, or hides an unproven obligation | Summaries cover only pure scalar user functions with bodies, reject externs/comptime/pointers/aggregates/impure operations, are validated by definition/dependency fingerprints with dependent invalidation, and become unusable when a contract/invariant is not proven on every return; unusable summaries cannot discharge call-site preconditions | `nve_verify_unsupported_impure_summary`, `nve_contract_call_site_summary_unusable_pre/post`, `SummaryCacheReusedAndInvalidated`, `SummaryCacheInvalidationCascadesToDependents`, `SummaryUnusableWhenContractNotProvenForArguments` |
| T8 | Obligations, contract identity, scope, trust, proof state or rejection records removed, reordered or altered in TIR/MLIR/LLVM | TIR verifier checks table/marker pairing and contract metadata (`NRQ3053`); canonical manifest `NVE-MANIFEST-V5` (25-field layout, appending memory obligations and `static_bound` after the V4 24-field record) with FNV-1a digest and percent-encoded fields is re-derived and compared at TIR, MLIR translation, MLIR optimization, MLIR lowering, LLVM translation and LLVM optimization/LTO. Runtime guard calls are side-effecting and remain in optimized IR; reject guards branch to a safe return path. `1.175-beta` also emits metadata-only markers before block terminators for verification statements after `return`/`break`/`continue` and preserves generated module-prefixed link symbols for non-root-module closures, closing two paths that previously dropped or mismatched obligations | `NveTirIntegrity.*`, `NveVerificationIR.*`, `CallSiteObligationsSurviveLowering`, `nve_verify_unreachable_clauses`/`_o2`, `nve_verify_closure_nonroot_module`/`_o2`, `NveRejection.ManifestRoundTripAndTamper`, `negative/nve_reject_consistency_*` |
| T9 | Build mode or optimization level changes acceptance, or optimization/LTO removes/weakens a runtime guard | Verification completes before lowering; the same verification result is used for `check`, `build`, `run`, release/debug and `-O0`/`-O2`; V5 manifest persists in optimized IR. `nrq_nve_guard` has side-effecting `OtherReadWriteArgRead` memory effects, `nounwind`, no `willreturn` and `nocapture` metadata arguments, so optimized/LTO IR retains the call even when the predicate folds | `positive/nve_verify_runtime_*`, `positive/nve_contract_consistency_*`, `negative/nve_contract_consistency_*_contradicted`, `negative/nve_runtime_guard_unsupported_construct`, `benchmarks/nve/results-runtime-1.185-beta.json` |
| T10 | Diagnostics hide why a proof failed or mislead a fix | Compile-time failures carry a stable code (`NRQ3050`/`NRQ3051`/`NRQ3052`), location, original expression, proof status, failure category, rule, inferred values, explanation and suggestion; contradicted vs unproven vs unsupported use distinct codes. Runtime failures use deterministic `NRQ3061` with kind, condition text, location, function, context, category, obligation id and optional detail, without operand values/secrets | `NveStaticVerifier.*`, `NveRuntimeMode.*`, diagnostic assertions throughout negative fixtures, `negative/nve_runtime_*` |
| T11 | Programs without `verify` blocks break, gain spurious failures, or pay contract-processing cost | Empty manifest is always emitted and checked; contract collection, scope frames, deferred contract state and entry snapshots are skipped for functions with no clauses; programs without obligations compile and run normally with no runtime NVE behaviour | `positive/nve_verify_no_obligations`, `OrdinaryFunctionRecordsNoContractObligations`, `benchmarks/nve/results.json` |
| T12 | Malformed manifests accepted or compared loosely | `decode_manifest` checks header version (`NVE-MANIFEST-V5`), digest, 25-field count and percent-decoding; `compare_manifests` reports missing/extra/changed; tampered manifests are rejected | `NveVerificationIR.ManifestDetectsTamperingAndMalformedInput`, `CompareManifestsReportsMissingExtraChanged`, `NveRuntimeMode.ManifestV4RoundTripsRuntimeEnforcedState` |
| T13 | An assumed precondition or assumed-dependent proof is presented as proven, or a callee precondition is skipped by its caller | Entry `require` that is unproven is recorded `Unproven` with trust `Assumed` and category `assumed_precondition`; proofs depending on it — including reject proofs — inherit trust `Assumed`; direct call sites discharge function-scope preconditions and record call-site obligations sharing the clause `contract_id`; callee-local preconditions are internal, not caller assumptions; method/receiver and indirect calls are explicitly documented as not discharged at the call site and remain `Assumed` | `AssumedPreconditionPropagatesTrustToDependentProof`, `CallSitePreconditionProvenAndLinkedToClause`, `CallSitePreconditionContradictedAtCaller`, `CallSiteSkipsCalleeLocalPrecondition`, `nve_contract_call_site_local_precondition_fail` |
| T14 | A postcondition or invariant is checked on only one return path or against mutated state using stale entry facts | `ensure` and object invariants are deferred and merged over every applicable successful return path; loop/scoped invariant checks cover base/preservation/break/exit and abrupt exits; `old()` reads an immutable entry snapshot while bare names read the current path state | `PostconditionProvenOnEveryReturnPath`, `PostconditionContradictedOnOneReturnPath`, `ObjectInvariantCheckedOnEveryReturn`, `LoopInvariantBasePreservationAndBreak`, `ScopedInvariantCheckedAtDeclarationAndExit`, `nve_contract_*_fail` |
| T15 | A forbidden state is silently accepted, downgraded to a warning, or admitted as an entry assumption | Rejection subjects are never added to the assumed-precondition fact set; a true forbidden predicate is `Contradicted` category `forbidden_state` (`NRQ3051`); unknown/unsupported predicates fail closed (`NRQ3050`/`NRQ3052`); summary use is blocked unless every reject clause is `Proven`; accepted static rejection leaves state refined with `P=false` and emits zero runtime code | `NveRejection.*`, `negative/nve_reject_unproven`, `negative/nve_reject_mutation_contradicted`, `negative/nve_reject_standalone_contradicted`, `negative/nve_reject_loop_unproven` |
| T16 | Unsupported/negated rejection predicate is inverted into a proof or runtime guard, or a forbidden predicate evaluated after mutation/aliasing uses stale facts | `reject_outcome_for` inverts `Proven`/`Contradicted` only, never `Unsupported`/`Unproven`; predicate wrapper rejects unsupported categories; mutation, alias/pointer writes and branch joins update or invalidate state before rejection checks. In runtime/hybrid mode unresolved forbidden predicates become `RuntimeEnforced`; lowering passes the negated predicate to `nrq_nve_reject_guard`, and a true forbidden predicate emits exactly `NRQ_NVE: Operation rejected.` and returns zero/void on a safe path without terminating or executing the protected operation. `if`/`when` conditional policies and operation-form rejection remain rejected with `NRQ2022` | `NveRejection.UnsupportedFailClosed`, `NveRejection.MutationInvalidatesAndContradicts`, `negative/nve_reject_alias_pointer_write_unproven`, `negative/nve_reject_conditional_unsupported`, `negative/nve_reject_unsupported_external`, `negative/nve_runtime_reject_fail`, `negative/nve_runtime_reject_standalone_fail`, `positive/nve_runtime_reject_event_exact` |
| T17 | Rejection clauses bypass scope, type, async/comptime or pipeline integrity rules | Reject/forbid conditions must be `bool`; placement follows local `require`/`assert` (`FunctionScope`/`Loop`/`ScopedBlock`); `old()`/`result` are rejected in reject clauses (`NRQ3049`); async/comptime blocks (static and runtime/hybrid) are rejected before transforms; obligation kind `reject` and proof state `RuntimeEnforced` round-trip through TIR/MLIR/LLVM under `NVE-MANIFEST-V5` tamper checks (`NRQ3053`) | `negative/nve_reject_{type_not_bool,old_invalid,result_invalid,async_context,comptime_context,consistency_*}`, `NveRejection.*` |

| T18 | Untrusted source reaches a sink directly or indirectly (helpers, cross-module/package calls, containers, aliases, closures, `attempt`/defer, FFI) without sanitization | Origins and parameter deps are tracked across assignments, expressions, containers/builders, pointer targets, closure captures/escape, branch/loop fixed points, `attempt` arms, deferred cleanups and summary instantiation; confirmed modeled flows report advisory `NRQ4100`-`NRQ4110` security warnings by default or `NRQ3060` with source, trace, sink and missing guarantee under `enforce` | `negative/nve_prov_{direct_source_sink,indirect_cross_function,branch_join,loop_fixed_point,alias_pointer_write,container_list_flow,closure_capture_mutation,closure_escape,attempt_fallback,deferred_cleanup,cross_module,ffi_external_flow}`, `positive/nve_advisory_default_*` |
| T19 | Missing/unknown/unmodeled provenance silently erases taint or grants safety | Unknown/unmodeled indirect calls, externals, FFI out-parameters, missing bodies and unmodeled library calls add `Unknown`/`Ffi` and unsatisfiable requirements instead of becoming constants; conservative summaries and joins require all paths safe | `negative/nve_prov_unknown_indirect`, `negative/nve_prov_ffi_external_flow`, `negative/nve_prov_cross_module`, `positive/nve_prov_ffi_sanitized` |
| T20 | Context confusion: an HTML/JS/SQL-identifier sanitizer is reused for a filesystem, shell or SQL-syntax sink | Requirements are per-context; a sanitizer unconditionally satisfies only its registered target context and leaves other contexts governed by transformed input trust | `negative/nve_prov_sanitizer_context_confusion`, `negative/nve_prov_sanitizer_invalidated_by_transform`, `positive/nve_prov_validated_flows` |
| T21 | Validation, normalization, encoding or an arbitrary user function is mistaken for a sanitizer; a later transform invalidates a sanitizer | Only reviewed `sanitize.*` catalog names grant target-context guarantees; transforms set target requirements to `trust_to_req(input.trust)` and clear prior guarantees; user functions are analyzed from their body | `negative/nve_prov_unreviewed_sanitizer`, `negative/nve_prov_sanitizer_invalidated_by_transform`, `positive/nve_prov_cross_module_safe` |
| T22 | Externally influenced SQL becomes executable syntax, or legitimate bound values are wrongly rejected | `Database_exec`/`Database_prepare` are `SqlSyntax \| SqlIdentifier` sinks; concatenated/query-text values fail; `Statement_bind_*` is a safe constant API preserving legitimate user values; `sanitize.sql_identifier` satisfies only identifier context; reviewed DB contracts only, no new driver/runtime | `negative/nve_prov_sql_concatenated`, `negative/nve_prov_sql_unsafe_identifier`, `positive/nve_prov_sql_prepared` |
| T23 | Stale or recursive summaries, closure shape timing or escaping closures hide taint | Summaries are per-declaration, instantiated and applied to actual slots; recursion uses a conservative uncached summary; closure shapes refresh pre-shape summaries and capture values are passed defensively, including escaping closures | `negative/nve_prov_closure_escape`, `negative/nve_prov_closure_capture_mutation`, `positive/nve_prov_validated_flows` |
| T24 | Provenance analysis or policy selection weakens or alters NVE proofs, rejection, manifest integrity or runtime behavior | Phase 6 engine runs after `StaticVerifier`, adds no runtime metadata/TIR obligations/verification-table entries; `NRQ3053`/`NVE-MANIFEST-V5` remain intact. Confirmed modeled flows are advisory `NRQ4100`-`NRQ4110` warnings by default and `NRQ3060` errors under enforce; neither mode alters explicit clauses. `--nve-policy`, `--no-warnings` and warning filters never weaken explicit `verify`/`reject` enforcement. Phase 7 runtime `provenance(label)` is a separate allow-list predicate with no effect on Phase 6 static analysis | `negative/nve_prov_verify_integrity_o2`, `positive/nve_prov_manifest_integrity_o2`, `NveRuntimeMode.CapabilityPolicyAndTrustCategories`, `negative/nve_no_warnings_explicit_guard_still_fails`, `positive/nve_policy_ordinary_no_guards` |
| T25 | Analysis loops or repeated diagnostics make compilation pathological | Loop analysis uses a muted fixed point with cap 24 and one final unmuted pass; summaries are cached (hit counters exposed) and diagnostics deduplicated by location/sink/context; `NIRQOBA_PROVENANCE_STATS=1` measures elapsed time and entries | `ProvenanceEngine::run`, measurements in `reports/nve-1.181-beta.md` |
| T26 | Untrusted data manipulates a URL destination, host, port, path or query, or legitimate dynamic query parameters are over-rejected | `url.from_parts` checks scheme/host/port as `NetworkDestination`, path as `NetworkPath` and query as `NetworkQuery`; HTTP/TLS/socket connect/bind/send-to/resolve check destination host and port; `sanitize.url_path_segment` and `sanitize.url_query_value` grant only their own component; `http.Request_add_query` is a documented safe encoder for dynamic params; `http.send` checks pointer pointee/request-target mutations | `negative/nve_prov_{url_host_flow,url_path_flow,url_query_flow,tls_destination_flow,net_port_flow,http_destination_flow,http_upload_flow,http_request_mutation}`, `positive/nve_prov_{url_dynamic_safe,network_constant_flows}` |
| T27 | Successful parsing/decoding is mistaken for trusted data, or untrusted deserialized data reaches a path/executable sink | JSON, TOML, archive, compression and SPIR-V decoders produce `SerializedData`; free serializers and document accessors preserve pointee provenance; archive extraction and compression/file APIs check filesystem paths; no executable-object deserialization sink exists in the library | `negative/nve_prov_{json_deserialized_flow,toml_deserialized_flow,archive_entry_flow,archive_path_flow,compression_flow,fs_file_read_flow}`, `positive/nve_prov_{json_deserialized_sanitized,toml_deserialized_sanitized}` |
| T28 | Untrusted data enters executable code or is confused with ordinary command arguments | GPU shader compile source/entry are `DynamicCode` sinks and compilation output is `ProcessOutput`; `process.Command_new` remains the only `ProcessProgram` sink; `Command_arg(s)` are ordinary argv data because the runtime invokes directly without a shell; GPU compilation/deserialized shader sources remain tainted | `negative/nve_prov_{gpu_dynamic_code,process_program_flow}`, `positive/nve_prov_{process_argv_safe,gpu_constant_code}` |
| T29 | A component sanitizer is confused across URL contexts or a transform/encoding is mistaken for sanitization; sensitive environment secrets flow into sinks | URL sanitizers are registered only for their single context (`url_query_value` does not satisfy path or destination); `string.to_upper`/other transforms invalidate guarantees; `text_codec.sanitize_utf8`/`valid_utf8`, `url.percent_encode*` and `url.parse*` are transforms; secret-like environment variables carry `Secret` and require context sanitizers; FFI output can only be sanitized by a reviewed context sanitizer | `negative/nve_prov_{url_sanitizer_confusion,url_sanitizer_invalidated,secret_env_flow,ffi_url_query_flow}`, `positive/nve_prov_{ffi_url_sanitized,secret_env_sanitized}` |

| T30 | A runtime/hybrid clause that cannot be proven is silently dropped, weakened or treated as an assumption | Static engine still classifies every runtime/hybrid clause; `Proven` emits no guard, `Contradicted` fails compile time, and `Unproven`/`Unsupported` becomes `RuntimeEnforced`. Lowering emits a mandatory `nrq_nve_guard` call for `require`/`assert` or `nrq_nve_reject_guard` branch for `reject`/`forbid` at the clause point; `NVE-MANIFEST-V5` and TIR marker checks preserve the record through all stages. Runtime `require` is not recorded as an assumed entry precondition and does not create call-site contracts | `NveRuntimeMode.*`, `positive/nve_runtime_guard_static_elimination`, `positive/nve_runtime_guard_nested_early_return`, `negative/nve_runtime_contradicted_static` |
| T31 | A runtime condition side effect runs twice, at the wrong point, or a statically proven clause still evaluates it | TIR lowering evaluates the clause condition expression exactly once and passes its bool result to the guard; proven clauses are eliminated and do not evaluate the condition. Guard lowering happens at the clause point, not at entry or return | `NveRuntimeMode.RuntimeGuardRefinesStateAndEliminatesLaterGuard`, `positive/nve_runtime_guard_side_effect_once`, `positive/nve_runtime_guard_static_elimination` |
| T32 | Optimization or LTO removes, hoists, duplicates or constant-folds away a runtime guard | `nrq_nve_guard` is declared side-effecting (`OtherReadWriteArgRead`), `nounwind`, non-`willreturn`, with `nocapture` metadata arguments; guard calls remain in optimized IR even when the predicate becomes constant. Runtime build links the guard implementation | `RuntimeAttributes.h`, optimized IR fixture `negative/nve_runtime_guard_unsupported_construct`, `benchmarks/nve/results-runtime-1.185-beta.json` |
| T33 | Missing, empty or malformed runtime policy configuration is treated as allow | Policy snapshot is read once under `std::call_once`; missing named allow-lists are empty and named checks deny. Malformed/empty `NIRQOBA_NVE_MAX_GUARDS` or `NIRQOBA_NVE_DEADLINE_MS` latches a configuration error that fails every later guard with `enforcement_error` before predicate category. Absent resource limits mean no limit, not an error | `NveRuntimeMode.*`, `negative/nve_runtime_invalid_config_fail_closed`, `negative/nve_runtime_capability_deny` |
| T34 | Capability/policy/trust/provenance checks can be spoofed by prefix, substring, user function name or case confusion | Named lists are trimmed exact whole-name matches; empty names deny. Runtime calls use the dedicated runtime symbol; user functions with similar names keep their own meaning and cannot spoof the guard category. `provenance(label)` is only an allow-list lookup, not taint tracking | `NveRuntimeMode.UserFunctionsWithSimilarNamesKeepRuntimeGuardCategory`, `negative/nve_runtime_capability_spoof_deny`, `negative/nve_runtime_provenance_deny`, `negative/nve_runtime_policy_deny`, `negative/nve_runtime_trust_boundary_deny` |
| T35 | Guard budget or deadline is bypassed, miscounted or raced | Process-wide guard counter is atomic and incremented on every fatal `nrq_nve_guard` call (including failing calls), never on statically eliminated clauses, helper calls or non-fatal `nrq_nve_reject_guard` checks; exceeds-limit fails `resource_limit`. Deadline uses a monotonic clock started at the first NVE call; `DEADLINE_MS=0` expires guards. Both are checked before predicate evaluation and override predicate category while preserving metadata | `NveRuntimeMode.ResourceCategoryForPolicyHelpers`, `positive/nve_runtime_guard_budget_exact`, `positive/nve_runtime_guard_concurrent`, `negative/nve_runtime_guard_budget_exceeded`, `negative/nve_runtime_concurrent_budget`, `negative/nve_runtime_deadline_exceeded` |
| T36 | Nested-call, early-return, panic or cleanup paths swallow a guard failure, or cleanup runs when fatal enforcement fails | Fatal `require`/`assert` guard writes one deterministic `NRQ3061` line and terminates via `nrq_runtime_fatal` with exit code 70; user `Drop`/cleanup does not run. Failure propagates out of nested calls and across module boundaries without being converted to a normal return. Explicit runtime `reject` does not terminate: the safe rejection path ends borrows, runs deferred cleanups, returns zero/void and never falls through to later statements | `negative/nve_runtime_guard_no_cleanup`, `negative/nve_runtime_nested_fail_propagation`, `negative/nve_runtime_module_boundary_fail`, `positive/nve_runtime_guard_nested_early_return` |
| T37 | A runtime guard is treated as an atomic transaction, allowing a check-use race on shared memory | Documented boundary: guards are clause-point predicates, not operation transactions or locks; a value may change between the guard and a later operation. Operation-form rejection is rejected (`NRQ2022`), not approximated. No universal concurrency or memory-safety claim is made | `docs/nve/SEMANTICS.md` section 12.4, `negative/nve_reject_conditional_unsupported`, `negative/nve_runtime_guard_unsupported_construct` |
| T38 | Runtime diagnostics leak operand values/secrets or omit identity/context | Fatal guard metadata contains only static kind, source condition text, location, function, control-flow context, obligation id and category; runtime appends category/obligation and config/resource detail without runtime operand values. Long/unsafe metadata is sanitized/bounded at lowering. Explicit reject emits exactly `NRQ_NVE: Operation rejected.` with no metadata at all, and the guard takes no operand values | `NveRuntimeMode.*`, `nve_runtime_reject_event_exact`, negative runtime fixtures asserting `NRQ3061` structure and no secret operand output |
| T39 | Async, comptime or invalidly placed runtime/hybrid clauses bypass enforcement | Parser/Sema reject runtime/hybrid `ensure`/`invariant`, conditional/operation-form rejection, `assume` and invalid forms with `NRQ2022`; async/comptime blocks (including runtime/hybrid) are rejected with `NRQ3049` before lowering | `negative/nve_runtime_async_rejected`, `negative/nve_runtime_guard_unsupported_construct`, `NveRuntimeMode.RuntimeClauseRejectsEnsureAndInvariant`, `negative/nve_verify_mode_*` (static-only cases) |
| T40 | Guard overhead or unnecessary metadata is paid for unverified or statically proven code | Unverified programs emit no guard declarations/calls; statically proven runtime/hybrid clauses are eliminated and emit no guard; only unresolved clauses pay the guard call. Benchmark measures executable size, compile time, run time and peak working set for all three paths | `benchmarks/nve/results-runtime-1.185-beta.json`, `positive/nve_runtime_guard_static_elimination`, `positive/nve_verify_no_obligations` |
| T41 | Runtime enforcement is mistaken for Phase 8 memory, secret, capability-effect or termination guarantees | Historically true in `1.185-beta` (Phase 8 boundary documented only). In `1.189-beta`, Phase 8.1 adds intraprocedural memory-safety verification for NVE-enabled functions (see section below), while secret classification/propagation/restricted access/zeroization/lifecycle, least-privilege capabilities/effects and `budget`/`deadline`/`tmr<T>` resource integration remain absent. No universal erasure, termination, liveness or memory-safety claim is made | `docs/nve/ARCHITECTURE.md` Phase 8 boundary, `docs/nve/SEMANTICS.md` section 12.4 and 13, `docs/nve/MEMORY_SAFETY_INTEGRATION.md`, this document's non-goals |
| T42 | Advisory security warnings are mistaken for proof that code is safe, or ignored/hidden without the risk decision reaching the author | Every modeled flow carries `Security warning: NVE protection recommended`, operation-specific risk/recommendation, limits and the exact AI-agent directive in structured fields; no function is labeled verified by a clean advisory build; warnings are excluded from interactive confirmation but visible in human and JSON output | `NveSecurityWarning.*`, `positive/nve_advisory_default_*`, `positive/nve_advisory_json_fields`, `positive/nve_advisory_no_warnings` |
| T43 | `--nve-policy`, manifest `[nve] policy` or warning suppression weakens explicit NVE guarantees or hides errors | Policy and warning flags filter only reporting of modeled provenance findings; explicit compile/runtime verification failures and `NRQ3060` under enforce are never suppressible. Invalid CLI/manifest values fail loudly; clean default builds stay quiet | `NvePolicy.*`, `ParseNvePolicyFlag`, `negative/nve_enforce_no_warnings_still_errors`, `negative/nve_no_warnings_explicit_guard_still_fails`, `negative/nve_policy_invalid_cli_value`, `projects/nve_policy_manifest_*` |
| T44 | Advisory emission or default policy inserts hidden guards, metadata or semantic changes | Provenance analysis is compile-only and policy-independent; ordinary and advisory builds emit zero NVE guard sites, zero verification entries and empty stderr/metadata when no warnings or explicit clauses exist; source is never auto-edited | `positive/nve_policy_ordinary_no_guards`, `positive/nve_advisory_no_warnings`, `positive/nve_policy_explicit_advisory_report`, `compiler/lib/NVE/Provenance.cpp` |
| T45 | Fixed rejection event leaks attacker data or leaves the rejected operation running | `nrq_nve_reject_guard` takes only the allowed flag, writes the compile-time-constant sentence once and branches to a safe return; protected operation and all later statements do not run, no metadata or operand values are available to leak, no duplicate event occurs, and the process stays alive | `positive/nve_runtime_reject_event_exact`, `negative/nve_runtime_reject_fail`, `negative/nve_runtime_reject_standalone_fail`, `NveRuntimeMode.RejectGuardUsesFixedEventAndSafeReturn` |
| T46 | Catalog coverage gaps are hidden, over-claimed or treated as universal security | `NRQ4108` has no shipped auth sink and `NRQ4109` attaches only to modeled sleep APIs; secret detection is name-based for environment lookups; arbitrary loops, allocations, concurrency, native FFI internals and runtime taint are unmodeled. These gaps are documented in the policy contract, status and threat model, never presented as covered | `docs/nve/OPT_IN_POLICY.md`, `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/VERIFICATION_MATRIX.md` |

## Memory-safety threats and limits (Phase 8.1, `1.189-beta`)

Phase 8.1 integrates intraprocedural, flow-sensitive memory-safety checking
with HMMM/CDMM ownership families for NVE-enabled functions only (functions
carrying at least one verify clause), running after `StaticVerifier` and
`ProvenanceEngine` when no earlier diagnostic has failed. Detailed rules and
integration points are in `docs/nve/MEMORY_SAFETY_INTEGRATION.md` and
`docs/nve/SEMANTICS.md` section 13.

### Memory-safety threats and mitigations

| # | Threat / adversarial case | Mitigation / expected outcome | Where enforced |
|---|---|---|---|
| M1 | Constant pointer index past known allocation capacity or fixed array length | `NRQ3051` (`memory_bounds`, `out_of_bounds`, rule `constant_index_out_of_bounds`) | memory verifier |
| M2 | Fixed-array or allocated-pointer index supplied as a runtime parameter | Under `verify runtime`/`verify hybrid` with `static_bound >= 0`, `RuntimeEnforced` guard `index >= 0 && index < static_bound` sharing the lowered index value; `NRQ3061` exit 70 if out of range, passes in range. Static `verify` fails with `NRQ3050` | memory verifier + TIR-bound guard |
| M3 | Negative runtime index (lower-bound violation) | Guard checks `index >= 0` before `index < static_bound` via `tir.binary.bitwise_and`; fails `NRQ3061` exit 70 (`out_of_bounds`) | TIR-bound guard |
| M4 | Nullable pointer dereferenced through a conditional expression | Under `verify runtime`/`verify hybrid`, `RuntimeEnforced` guard `pointer != null` (`null_dereference`); under static `verify`, `NRQ3050` (`nullability_unknown`). Proven storage retains a proven lifetime marker | memory verifier + TIR-bound guard |
| M5 | Unknown element count on raw/borrowed pointer, array view or owned array | `NRQ3050` (`bounds_unknown` or `bounds_runtime_capacity`, `static_bound = -1`) even in runtime/hybrid mode; never runtime-eligible | memory verifier |
| M6 | Two live exclusive pointers aliasing the same place | `NRQ3051` (`memory_aliasing`, `aliasing_violation`, rule `alias_conflict`) unless the existing alias was moved or is the same target being re-bound | memory verifier |
| M7 | Use after free, double free/release, family mismatch, release of borrow or stack local, uninitialized tracked field read, write to read-only storage, use after move | `NRQ3051` with specific failure category (`use_after_free`, `double_free`, `release_family_mismatch`, `release_of_borrow`, `release_of_stack_local`, `uninitialized_read`, `write_to_readonly`, `use_after_move`, `ownership_violation`) | Sema (where caught earlier) / memory verifier |
| M8 | Pointer argument passed to an external/unverified or indirect call | `NRQ3052` (`memory_ownership`, `unverified_call`); pointer state is havoced afterwards so no stale proof survives | memory verifier |
| M9 | Closure capturing a pointer or borrowed reference | `NRQ3052` (`memory_lifetime`, `closure_pointer_capture`) | memory verifier |
| M10 | Side-effecting operand re-evaluated or check-use gap inside a guarded operation | TIR hooks bind each `RuntimeEnforced` guard to the exact lowered pointer/index value used by the deref/index/pointer-member read or write; no duplicate evaluation and no check-use gap for that operation | `compiler/lib/TIR/Builder.cpp` |
| M11 | `RuntimeEnforced` memory obligation silently dropped during lowering | Unbound `RuntimeEnforced` memory obligation triggers an internal compile error and fails compilation; `VerifyObligation` one-to-one invariant and `NVE-MANIFEST-V5` (25 fields) preserve records across stages | TIR verifier + manifest integrity |
| M12 | Optimization/LTO removes a runtime memory guard, or proven path pays guard overhead | `@nve.runtime_guard` lowers to side-effecting, `nounwind`, non-`willreturn` `nrq_nve_guard(i32, ptr, ptr, ptr)` and survives `-O2 --ipo=aggressive`. Statically proven paths emit 0 guard calls (0-byte delta vs unverified in `benchmarks/nve/results-memory-1.189-beta.json`) | runtime ABI + optimizer contract |

### Sema-before-NVE ordering

Sema executes before NVE and already rejects classic memory errors: simple
nullable dereference through a `Name` (`NRQ3015`), use-after-free and double
free in tracked bindings (`NRQ3033`), deallocating a borrowed pointer or stack
local, constant fixed-array out-of-bounds indexing (`NRQ3026`), uninitialized
field reads, returning a local address, and passing borrowed pointers across
FFI boundaries. Any earlier diagnostic prevents `nve::MemorySafetyVerifier`
from running, so Sema diagnostics are never masked by memory obligation
diagnostics.

### Unsupported constructs and unknown-never-safe policy

- **Unsupported constructs:** destructuring declarations, `switch`, `match`,
  `goto`, `fallback`, `resolve`, `task_scope`, stream loops and `timeout`
  blocks are reported as `Unsupported` (`NRQ3052`) when they contain memory
  operations and havoc pointer state. External/unverified and indirect calls
  with pointer arguments, closures capturing pointers/borrows, and nested
  blocks beyond depth 48 are also `Unsupported`.
- **Unknown is never safe:** unknown aliasing, unknown lifetime, unknown bounds
  (`static_bound = -1`) and unknown permissions are never assumed safe or
  merged into proofs. `Unsupported` is a rejection, never a proof. Only
  unproven `memory_nullability` and unproven `memory_bounds` with
  `static_bound >= 0` may become `RuntimeEnforced`, and only inside a
  `verify runtime` or `verify hybrid` function.

### Out of scope and limits

- Phase 8.1 is a safety-checking layer, not a sandbox. It does not claim
  universal memory safety, universal erasure, termination or liveness.
- Not implemented in `1.193-beta` (and still absent after `1.197-beta`
  Phase 8.2, which adds only compile-time secret classification/propagation and
  tests the existing secure allocation/zeroization API): capability/effect
  systems, resource/`budget`/`deadline`/`tmr<T>` integration, NCA/Altair tool
  implementations, source-level unchecked/opt-out scopes and per-module policy
  overrides.
- Not modelled: concurrency data races, union/type-punning aliasing, DMA or
  device memory, inline assembly, and external code that violates its declared
  contract.
- Memory runtime guards share the existing process-wide Phase 7 guard
  budget/deadline policy (`nrq_nve_guard`) and terminate via exit code 70 with
  `NRQ3061` and no user cleanup.
- **Platform and validation status:** Windows x64 is the only qualified
  platform; Linux validation is deferred with steps in `TODO_FOR_LINUX.md`,
  and macOS is out of scope. RelWithDebInfo on Windows x64 passes `Nve` unit
  111/111 (including 9 new tests in `tests/unit/nve_memory_test.cpp`), `nve_*`
  248/248 (231 prior + 17 new `nve_memory_*` fixtures: 7 positive, 10
  negative), and `memory_model` 167/167. Release passes `Nve` unit 111/111
  and `nve_*` 248/248; the full repository regression for `1.189-beta` passes
  1977 total / 1975 passed / 0 failed / 2 skipped (pre-existing PGO toolchain
  skips). Debug is unsupported by design (pinned Release-CRT MLIR SDK).
  Windows x64 `-O2` benchmark (1,000,000 iterations, median of 7,
  `benchmarks/nve/results-memory-1.189-beta.json`): `statically_proven` emits
  0 guard calls (0-byte delta vs unverified, `runtime_enforced=0`);
  `runtime_guarded` emits 1 guard call (+7168 bytes, run ratio 1.3264).

## Secret-handling threats and limits (Phase 8.2, `1.197-beta`)

Phase 8.2 adds explicit compile-time secret classification through
`lib/std/secret.nrqba`, propagates it through the Phase 6 provenance algebra
and checks reviewed disclosure boundaries using `Context::SecretDisclosure`.
Sensitive memory reuses the existing `memory.secure_allocate`,
`memory.secure_zero` and `memory.secure_release` API. Full design rules are
in `docs/nve/SECRET_HANDLING_DESIGN.md`; qualification numbers and exact
commands are in `reports/nve-1.197-beta.md`.

| # | Threat / adversarial case | Mitigation / expected outcome | Evidence |
|---|---|---|---|
| S1 | A classified secret is printed, written to a file, sent over HTTP/TLS/network, exposed in process arguments/environment/stdin or passed to FFI without a reviewed decision | Reviewed catalog sinks carry `Context::SecretDisclosure`; `advisory` emits `NRQ4110` with risk/recommendation/limits/AI-agent directive and no runtime change; `enforce` fails with `NRQ3060` and an explicit-disclosure hint | `nve_secret_*_advisory`, `negative/nve_secret_enforce_rejects`, `Provenance.cpp` |
| S2 | A secret is moved through functions, copies, struct/nested aggregate fields, array elements, lists/containers, pointer aliases, struct returns, closures, branches/loops, `string_builder`, JSON documents, hashing/digest rendering, encoding or serialization to bypass classification | Classification is deep-marked and travels through the existing provenance joins, field-sensitive state, pointer target slots, captures and summaries; transforms preserve the disclosure requirement | `nve_secret_prop_function_advisory`, `nve_secret_aggregate_container_advisory`, `nve_secret_nested_aggregate_advisory`, `nve_secret_alias_advisory`, `nve_secret_closure_advisory`, `nve_secret_branch_loop_advisory`, `nve_secret_serialization_advisory`, `nve_secret_hash_preserves_advisory` |
| S3 | A context-specific sanitizer or transform is mistaken for declassification | `sanitize_value` preserves `SecretDisclosure`; only `secret.declassify` clears secret classification (retaining independent untrusted origins), and `secret.redact` replaces the value with a constant | `nve_secret_sanitize_preserves_advisory`, `nve_secret_declassify_redact_safe` |
| S4 | A caller asserts a value is public without actually declassifying it, or nests it inside an aggregate | `secret.require_public` reports `NRQ3062` independently of policy, warning filters and `--ignore-warnings`; `is_secret_value` checks origin, requirement and nested fields | `negative/nve_secret_require_public_failure`, `negative/nve_secret_nested_require_public_failure`, `negative/nve_secret_require_public_ignore_warnings` |
| S5 | Request/document mutation hides secret provenance before a later sink | Reviewed mutation contracts propagate argument provenance into receiver/field storage (HTTP `Request_set_header`, `Request_add_header`, `Request_add_query`, `Headers_set`, `Headers_add` and headers field mutation); sink checks join pointee and target-storage state | `nve_secret_http_mutation_advisory`, `nve_secret_http_headers_field_advisory` |
| S6 | Unmodeled environment/network/process boundaries bypass classification | `env.get` is modeled as a secret source for names containing `SECRET`, `TOKEN`, `PASSWORD`, `PASSWD`, `CREDENTIAL` or `PRIVATE`; TLS write, process stdin timeout and terminal output APIs are modeled disclosure boundaries. This remains name-based/catalog-based, not value inspection | `nve_secret_env_get_advisory`, `nve_secret_tls_write_advisory`, `nve_secret_process_stdin_timeout_advisory`, `Provenance.cpp` |
| S7 | `--ignore-warnings`, policy settings, JSON output or the fixed rejection event hide or leak secret risk/values | `--ignore-warnings` hides human Warning output only; analysis, JSON records, `NRQ3060`, `NRQ3062` and runtime events stay active. Secret analysis adds no runtime metadata; existing runtime diagnostics/rejection `NRQ_NVE: Operation rejected.` contain no operands or secrets | `nve_secret_ignore_warnings_check`, `nve_secret_ignore_warnings_json`, `negative/nve_secret_ignore_warnings_enforce`, `negative/nve_secret_require_public_ignore_warnings`, `nve_secret_runtime_reject_exact` |
| S8 | Optimization/LTO removes explicit zeroization or secure release | Runtime zeroization uses `SecureZeroMemory` on Windows (Linux: volatile loop + `seq_cst` fence); `secure_release` zeroes allocator-tracked bytes before deallocation; optimized-IR fixtures require `call void @nrq_memory_secure_zero` and `call void @nrq_memory_secure_release` to survive `-O2 --ipo=aggressive`, even when the buffer is not read | `nve_secret_lifecycle_zeroize`, `nve_secret_early_return_cleanup`, `nve_secret_zeroize_dce`, `benchmarks/nve/results-secret-1.197-beta.json` |
| S9 | Secret handling is over-claimed as universal erasure, complete leakage prevention, constant-time protection or runtime taint | Documentation explicitly limits guarantees: copies, aliases, registers, stack spills, allocator caches, temporaries, unmodeled libraries, OS and hardware are outside the erasure claim; no encryption/constant-time/enclave guarantee; classification does not change ownership or automatically zero ordinary values; unknown/native code is not inspected | `docs/nve/SECRET_HANDLING_DESIGN.md`, `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/VERIFICATION_MATRIX.md` |

Platform status for Phase 8.2: Windows x64 (`RelWithDebInfo` and
`Release`) is the only validated target. Native Linux validation is deferred
in `TODO_FOR_LINUX.md`; the Linux secure-zero implementation exists in
`runtime/src/allocator_linux.cpp` but is not claimed as tested. Debug is
unsupported by design (pinned Release-CRT MLIR SDK). NCA and Altair remain
integration-contract documentation only; their implementations are separate
repository work.

## Capability security threats and limits (Phase 8.3, `1.202-beta`)

Phase 8.3 adds opt-in least-privilege capability ceilings (`@capability`),
function requirements (`@requires`), a reviewed operation catalog and
compile-time `Capability` tokens (`acquire`, `use`, `attenuate`,
`revoke`) as a second dimension of the Phase 6 provenance engine. Full design
rules are in `docs/nve/CAPABILITY_SECURITY_DESIGN.md`; qualification
numbers and exact commands are in `reports/nve-1.202-beta.md`.

| # | Threat / adversarial case | Mitigation / expected outcome | Evidence |
|---|---|---|---|
| C1 | A module uses a catalog operation without declaring it in its `@capability` ceiling | Operation authorization reports `NRQ4111` (advisory) or `NRQ3063` (enforce) at the operation site naming operation, capability and ceiling; an unannotated module has an empty ceiling | `negative/nve_capability_missing_ceiling`, `negative/nve_capability_no_ceiling` |
| C2 | A function performs an operation or calls a requiring callee without `@requires` | Rule 2 checks `c ∈ R(f)` for non-entry functions and names the function, operation/callee and missing `@requires`; transitive chains must declare on every intermediate function | `negative/nve_capability_missing_requires`, `negative/nve_capability_transitive_missing`, `negative/nve_capability_unannotated_caller` |
| C3 | A declaration claims authority above the module ceiling | Declaration-within-ceiling check reports the declared requirement and ceiling | `negative/nve_capability_requires_outside_ceiling` |
| C4 | A token is used beyond its guaranteed authority, is revoked/empty/unknown/non-token, or carries a computed capability name | Token authority algebra intersects on joins, narrows on attenuation/revocation, resolves parameter dependencies from actuals and marks non-token/unknown actuals unknown; `use` requires a string literal and inclusion in known authority | `negative/nve_capability_{attenuation_escalation,revoked_use,unknown_token,non_token_use,computed_name,conditional_join}` |
| C5 | Token authority is smuggled through struct fields, containers, returns, closure captures, overwrites or function parameters | Aggregate/field/container/capture provenance tracks token authority with intersection; smuggling with insufficient authority is reported at the use/call site | `negative/nve_capability_{smuggle_struct,smuggle_container,smuggle_return,smuggle_capture,smuggle_overwrite}` |
| C6 | Approval is bypassed via unresolved indirect calls, FFI, closures with requiring bodies or `secret.declassify` | Unresolved indirect calls require `call.unknown`, external C ABI calls require `ffi.call`, resolved closures are analyzed through their summaries/requirements, and `secret.declassify` requires its catalog capability; valid delegation through parameters/returns/generics/cross-module calls is supported | `negative/nve_capability_{indirect_unresolved,ffi_missing,closure_requiring_body,declassify_denied}`, `nve_capability_{delegation_chain,cross_module,generic_propagation,token_flow}` |
| C7 | `main` exemption or policy/warning presentation hides a violation | Only `main` and generated closures/thunks under an exempt entry are exempt; CLI > manifest > default precedence is preserved; `NRQ4111`/advisory vs `NRQ3063`/enforce, `--ignore-warnings` under enforce, and computed-name/diagnostic wording are tested | `nve_capability_main_exemption`, `nve_capability_manifest_cli_{advisory,enforce}`, `negative/nve_capability_{advisory,ignore_warnings_enforce,manifest_cli_enforce}` |
| C8 | Compile-time-only capability analysis inserts runtime cost, or optimization/LTO removes an explicit capability guard | Capability analysis emits no IR, metadata or guard (zero `nrq_nve` counts); explicit `verify runtime { assert capability(...); }` guards survive `-O2 --ipo=aggressive` and allow/deny via the fail-closed `NIRQOBA_NVE_CAPABILITIES` allow-list; ordinary code has zero capability diagnostics and zero IR/metadata delta | `nve_capability_{no_runtime_guard,ordinary_zero_tax,runtime_allow}`, `negative/nve_capability_runtime_deny_optimized` |
| C9 | Capability handling is over-claimed as a sandbox, runtime taint tracking or universal security | Documentation states the compile-time declaration/data-flow model, trivial token representation, catalog trust assumption, conservative FFI/indirect rules and explicit limits; no OS isolation, hardware enforcement, unforgeable tokens or complete attack prevention is claimed | `docs/nve/CAPABILITY_SECURITY_DESIGN.md`, `docs/nve/SEMANTICS.md` section 16, `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/VERIFICATION_MATRIX.md` |

Platform status for Phase 8.3: Windows x64 (`RelWithDebInfo` and
`Release`) is the only validated target. Native Linux validation is deferred
in `TODO_FOR_LINUX.md`; Debug is unsupported by design (pinned Release-CRT
MLIR SDK). NCA and Altair remain integration-contract documentation only.

## Explicit non-goals and limits

- **Static mode never inserts checks; runtime mode checks clause points only.**
  Static-mode unproven conditions and forbidden predicates that cannot be
  proven false are compile-time errors. `verify runtime`/`verify hybrid` and
  `reject runtime`/`reject hybrid` add clause-point guards only for
  `require`, `assert` and `reject`/`forbid`; a guard is a predicate check, not
  an atomic operation transaction, and cannot prevent a check-use race on
  mutable shared state. Runtime/hybrid `ensure`/`invariant`, `assume`,
  conditional `reject/forbid ... if|when` and operation-form `reject` are
  rejected with `NRQ2022`, not approximated. No general policy engine,
  counterexample witness, security proof or universal concurrency guarantee is
  produced. Runtime policy helpers are named allow-list predicates and resource
  limits, not a taint tracker or effect system.
- **Runtime `provenance(label)` is not taint tracking.** It checks an exact
  label against `NIRQOBA_NVE_PROVENANCE`; values carry no runtime provenance
  metadata and no taint propagation is added.
- **Compile-time provenance only, with a reviewed catalog.** Phase 6.1 tracks
  the origins/contexts and real standard-library APIs listed in
  `docs/nve/SEMANTICS.md`. The standard library has no HTML/template/script
  rendering API, no eval/object-deserialization-to-execution API and no
  authentication/credential/permission API; `HtmlText`, `HtmlAttribute`,
  `JavaScript`, `Deserialization` and `AuthBoundary` therefore have no invented
  standard-library sinks and remain available for FFI boundaries and future
  APIs. TLS custom-CA configuration is not modeled as an authentication
  decision. There is no runtime taint enforcement, least-privilege capability/
  effect system, `assume`, or external proof certificate. Runtime capability/
  policy/trust-boundary helpers are deployment allow-list predicates only and
  are not integrated with memory ownership or secret lifecycle. User-defined
  wrappers around sinks are only checked through their bodies or conservative
  unknown behavior; the analysis does not claim a complete security policy
  language.
- **No memory-safety proof in `1.185-beta`; bounded Phase 8.1 and 8.2 integration in `1.189-beta` and `1.197-beta`.**
  Pointer dereferences, dynamic indexing, mutable reference field access,
  object ownership, borrowing, allocation lifetimes and aggregate contents not
  represented as tracked state paths remain unsupported in Phase 5-7 clause
  expressions, and mutation through pointers invalidates local facts
  conservatively. For `1.185-beta`, Phase 7 did not integrate NVE with
  HMMM/CDMM ownership, borrowing, lifetimes, provenance, bounds, aliasing,
  initialization, deallocation or memory-region permissions. In `1.189-beta`,
  Phase 8.1 adds intraprocedural memory-safety verification and TIR-bound
  nullability/static-bounds runtime guards for NVE-enabled functions (see
  "Memory-safety threats and limits" above). In `1.197-beta`, Phase 8.2 adds
  opt-in compile-time secret classification/disclosure analysis and
  `secret.require_public` plus qualification of the existing secure
  allocation/zeroization API (see "Secret-handling threats and limits"
  above). Secret handling is not universal erasure or complete leakage
  prevention: ordinary values are not automatically zeroed or protected from
  copies, registers, spills, allocator caches, temporaries, unmodeled libraries,
  the OS or hardware, and there is no encryption, constant-time or enclave
  guarantee. In `1.202-beta`, Phase 8.3 adds opt-in compile-time
  least-privilege capability ceilings, requirements and tokens (see
  "Capability security threats and limits" above); it is not an OS sandbox,
  runtime taint tracker or unforgeable-token system, and broader effect
  inference plus `budget`/`deadline`/`tmr<T>` resource integration remain
  absent. No universal memory-safety, security, erasure, termination or
  liveness claim is made.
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
- **Windows x64 only.** Linux is not validated for `1.185-beta`, `1.189-beta`
  or `1.193-beta`; macOS is out of scope. `TODO_FOR_LINUX.md` records the
  deferred work. The `1.175-beta` and `1.181-beta` qualifications remain
  historical (91/91 `Nve` unit tests, 143/143 and 231/231 `nve_*` integration
  fixtures respectively at those milestones). Phase 7 `1.185-beta` adds 11
  runtime unit tests (102 `Nve` unit tests total) and 27 `nve_runtime_*`
  integration fixtures (9 positive, 18 negative; 231 `nve_*` total). On Windows
  x64 RelWithDebInfo all 102 unit tests and 231 `nve_*` fixtures pass; Release
  validation passes 102/102 unit tests and 27/27 runtime fixtures; full
  repository regression is recorded in `reports/nve-1.185-beta.md`. Phase 8.1
  `1.189-beta` adds 9 memory unit tests (111 `Nve` unit tests total) and 17
  `nve_memory_*` integration fixtures (7 positive, 10 negative; 248 `nve_*`
  total). On Windows x64 RelWithDebInfo, `Nve` unit 111/111, `nve_*` 248/248
  and `memory_model` 167/167 pass. On Windows x64 Release, `Nve` unit 111/111
  and `nve_*` 248/248 pass; the full repository regression for `1.189-beta`
  passes 1977 total / 1975 passed / 0 failed / 2 skipped (pre-existing PGO
  toolchain skips). Debug is unsupported by design (the pinned MLIR SDK is a
  Release build with the dynamic Release CRT; `scripts/build.ps1` accepts
  only `Release` and `RelWithDebInfo`). No native Linux run has been
  performed for `1.185-beta`, `1.189-beta` or `1.193-beta`. For `1.193-beta`
  on Windows x64 RelWithDebInfo, the unit suite passes 1279/1279, `nve_*`
  269/269, `warning_*` 16/16, `help_warnings` 1/1, `memory_model/` 167/167,
  and the full integration regression (`--skip-memory-model`) passes 1829 of
  1831 discovered cases with 0 failures and 2 pre-existing PGO toolchain skips;
  on Windows x64 Release, `nve_*` passes 269/269. The `1.193-beta`
  platform/validation rows and measured benchmark results are recorded in
  `reports/nve-1.193-beta.md`; unmeasured configurations are not claimed.
  For `1.197-beta`, Windows x64 RelWithDebInfo passes 1284/1284 unit tests,
  full integration 1883 of 1885 discovered with 0 failures and 2 pre-existing
  PGO skips, 167/167 `memory_model/`, and 340/340 targeted post-bump; Release
  passes 1284/1284 unit and 340/340 targeted pre- and post-bump. For
  `1.202-beta`, Windows x64 RelWithDebInfo passes 1290/1290 unit tests, full
  integration 1920/1922 with 0 failures and 2 pre-existing PGO skips, 167/167
  `memory_model/`, and 353/353 `nve_*`; Release qualification is recorded in
  `reports/nve-1.202-beta.md`.
- **Advisory-only findings are not enforcement.** Under the default
  `advisory` policy, a confirmed modeled provenance flow does not block
  compilation and does not insert runtime protection. The warning and its
  AI-agent directive make the risk visible; deciding to accept it belongs to
  the project author/owner. Modeled analysis does not cover unknown library or
  native code, arbitrary loops/allocations/concurrency, authentication sinks
  (`NRQ4108` has no shipped sink), non-sleep resource exhaustion (`NRQ4109`
  attaches only to modeled sleep APIs) or non-name-based secrets. Runtime
  rejection emits only the fixed event and performs a safe return; it is not a
  transactional rollback of effects that already happened before the clause.
- **Residual risk:** a defect in the verifier's modeling of an expression,
  contract scoping/caching, runtime guard lowering/attributes, runtime policy
  snapshot/concurrency primitives or manifest integrity checks is a
  correctness bug, not a designed bypass; unit, integration, adversarial,
  concurrency and integrity tests are the current evidence. Runtime guards are
  evaluated at clause points, so mutable shared state can change after a guard
  passes; callers needing atomic check-use behavior must use other language or
  Phase 8 mechanisms.

## Phase 9 proof-system trust boundaries (`1.212-beta`)

- **What is trusted:** only the small `nirqoba_proof_kernel` library
  (`ProofCrypto`, `ProofIR`, `ProofSerializer`, `ProofChecker`) and the
  minimal CLI wrapper's file/argument handling. The kernel has no compiler,
  LLVM/MLIR, network, model, or generator dependency.
- **What is untrusted:** every certificate, obligation, generator kind,
  claimed proof status, confidence score, AI submission, and cache entry.
  Certificate SHA-256 footers detect corruption/un-rehashed edits only; they
  are not signatures and never establish mathematical validity.
- **Malformed/adversarial input:** canonical UTF-8/percent-encoding and
  integer checks, exact version/field/count checks, structural rule checks,
  iterative depth-bounded parsing/graph traversal, bounded reservations, and
  deterministic resource limits fail closed (`InvalidCertificate` or
  `ResourceLimit`, never `Proven`).
- **AI boundary:** AI candidates are sanitized to untrusted provenance, their
  claims/confidence/requested assumptions are ignored, and all
  candidate-declared assumptions/axioms are stripped; only host allowlists can
  authorize premises, and they remain visible in `TrustReport`. The checker
  works with no AI integration present.
- **Specification gap:** proving a formula does not prove the specification
  matches intent, assumptions are true, or FFI/OS/hardware behavior matches
  the model. Cache integrity hashes are not cryptographic authenticity; the
  standalone verifier always rechecks certificates and never consults cache.
- **Residual risk:** unsupported logic (quantifiers, `Iff`, induction,
  temporal/concurrency, SMT, real arithmetic) fails closed and is not
  approximated. Windows x64 `RelWithDebInfo` is the only qualified platform
  for Phase 9; Linux qualification is deferred and Debug is unsupported.

## Phase 10 translation-validation threats (`1.217-beta`)

- **Untrusted evidence producer:** `nirqoba-tv-gen`, the compiler, and any
  other bundle producer are outside the TCB. A bundle is only a claim; the
  checker re-parses supplied artifact bytes and re-verifies every declared
  dependency. `generator_trusted` is always reported `false`.
- **Stale or substituted artifacts:** evidence is bound to exact SHA-256 and
  size. Supplying bytes with a different digest leaves the descriptor
  unresolved (`Unproven`); claiming an expected digest for mismatched bytes is
  `InvalidCertificate`; a dependency whose output descriptor does not equal
  the consumer's input descriptor is `InvalidCertificate`.
- **Malformed or non-canonical bundles:** strict `NVE-TRANSFORM-V1` parsing
  (UTF-8, canonical percent-encoding, exact field/order/count checks,
  canonical check lists and sorted dependency digests, trailing newline,
  integrity SHA-256 footer, bounded sizes/depth/counts) rejects malformed or
  tampered input as `InvalidCertificate` or `ResourceLimit`; missing evidence
  is `Unproven`. A single-byte flip anywhere in a canonical bundle is
  rejected.
- **Behavior-altering compiler output:** removing or downgrading runtime
  guards/obligations, dropping or hiding exported symbols or the entry point,
  altering manifests/call graphs, retargeting the ABI or writing a foreign
  COFF/PE machine is `Disproven`; constructs outside the supported subset
  (e.g. `fastcc`, unmodeled types) are `Unsupported` and fail closed.
- **Bounded checking:** deterministic limits on bundle/artifact bytes,
  artifact/dependency counts and dependency depth apply to top and dependency
  bundles; exceeding any limit is `ResourceLimit`, never `Proven`. Output is
  deterministic; verification runs in a separate process with no compiler,
  generator or network dependency.
- **Trusted computing base:** only `nirqoba_tv_kernel` (plus reused Phase 9
  proof-kernel crypto/status vocabulary), the `nirqoba-tv-check` CLI argument
  and file handling, and the supported-subset semantics/mandatory check table
  are trusted. Bugs in the checker, OS/compiler toolchain, LLVM/MLIR/linker,
  runtime, hardware, or the validity of the target model remain outside the
  guarantee.
- **Residual risk and non-claims:** manifest header hashes are not recomputed
  for `tir-to-mlir` (decoded obligation records and stage-to-stage manifest
  equality are the contract); the dead-slot-clear helper is not validated in
  isolation; programs outside the strict subset (aggregates/drop-heavy
  helpers, generic/import constructs) fail closed; there is no separately
  serialized Sema artifact. TV proves neither compiler implementation
  correctness, nor source-semantics conformance, nor LLVM/OS/hardware
  correctness; it is not a fully verified compiler. Windows x64
  `RelWithDebInfo` is the only qualified platform; native Linux qualification
  is deferred and Debug is unsupported by design.

## Phase 11 concurrency, progress and constant-time threats (`1.221-beta`)

### Concurrency threats and limits

- **Definite conflicts are model-relative:** `NRQ3065` is reported only for a
  definite race, lock-order cycle or modeled lock-imbalance that the analyzer
  can construct from modeled contexts, accesses and synchronization. It does
  not prove a program free of races, deadlocks or priority inversion, and
  absence of a finding is not universal race or deadlock freedom.
- **Incomplete sharing evidence is unproven:** unknown or indirect calls while
  concurrency is active, unmodeled spawn targets (`launch`/`launch_io`,
  async/worker entries), unsupported atomic operations or synchronization
  primitives, non-constant memory orders and dynamic lock keys yield advisory
  `NRQ4113` (error `NRQ3065` under `enforce`). They never silently pass and
  are never reported race-free.
- **Alias and ownership model:** shared locations are tracked through
  frame-aware pointer/shared aliases, captures and ownership transfer across
  calls and launches. Pointer arithmetic beyond the modeled pointee, unsafe
  casts, FFI-visible memory, allocator reuse, undefined behavior and
  unmodeled aliasing are outside the guarantee. Escaped pointers and
  shared-object references are treated conservatively.
- **Locks and lock order:** `@lock_order` and modeled acquisition sequences
  are checked for cycles across the combined interprocedural graph; a function
  exiting with a modeled lock still held is unproven. Dynamic lock keys and
  unsupported primitives make the lock graph incomplete. Deadlock freedom is
  not claimed when the graph is incomplete, and condition-variable wakeup
  ordering, signal delivery and thread starvation are not modeled.
- **Atomics and memory ordering:** modeled `atomic.*` operations are
  race-free among themselves, mixing atomic and non-atomic access is a
  detected race, and memory orders are validated against the modeled set
  `0..5` with `compare_exchange` success/failure constraints. The verifier
  does not prove general happens-before, weak-memory litmus outcomes,
  consume semantics, compiler/reordering behavior or hardware memory-model
  conformance.
- **Async and scheduling:** async functions lower to state-machine factories;
  the verifier skips generated helpers, analyzes resume bodies with
  per-invocation field keys and treats `await` as a join boundary. Any other
  concurrent entry point, scheduling order or interleaving not represented by
  that model is unproven. Absence of a detected conflict across modeled
  intervals is not a scheduler proof.

### Progress, timing and constant-time threats

- **Termination is structural and partial:** proofs cover simple counted or
  induction loops with constant bounds and direct recursion with a recognized
  decreasing measure toward a base case. Arbitrary termination, mutual
  recursion, dynamic bounds, non-terminating FFI, signal-based exit and
  cancellation are unproven; a bounded test run or `with_timeout` does not
  establish termination. Contradictions (`NRQ3066`) are definite only under
  the modeled loop/recursion/resource/deadline rules.
- **Liveness and timing assumptions:** `@liveness("prop")` is an obligation
  name, not an LTL property. A modeled terminating path with no reachable
  untimed blocking wait is accepted under explicit assumptions that timers,
  clocks and schedulers make progress; timed waits, `with_timeout` and
  non-blocking sync operations are bounded only under those assumptions.
  Untimed blocking waits, dynamic durations, unmodeled blocking calls, launch
  scheduling and async factories are unproven. Deadlines and budgets are
  static lower-bound checks, not real-time guarantees; clock drift, timer
  coalescing, interrupt latency, scheduling jitter and overload are outside
  the model.
- **Constant-time is a source-level taint model:** `@constant_time` tracks
  Phase 8.2 secret classification through assignments, expressions, fields,
  context-sensitive direct calls, returns, launches and closures, clearing at
  `secret.declassify`, `secret.redact` and `secret.require_public`. It
  detects secret-dependent branches, short-circuit conditions, match
  subjects/guards, error propagation, indexes, pointer dereferences/member
  accesses, loop bounds and timed-wait/sleep/`with_timeout` durations.
  Unknown/external/indirect calls with secret data, async factories or calls
  with secret data, variable-latency arithmetic (division, remainder,
  exponentiation), recursion and depth exhaustion are unproven advisories
  `NRQ4115` (error `NRQ3067` under `enforce`). Confidentiality
  (Phase 8.2 disclosure rules) is a separate property and is not established
  or replaced by timing analysis.
- **Hardware and toolchain reality:** the model assumes source-level latency
  behavior for the operations it treats as timing-independent. Compiler
  optimization, code generation, caches, speculative execution, branch
  predictors, variable-latency instructions, interrupts, OS scheduling and
  hardware side channels are outside the verified model. No claim of universal
  constant-time execution or side-channel immunity is made.
- **Safe default and precedence:** unproven/unsupported findings are advisory
  by default, errors under `enforce` via CLI `--nve-policy` > root manifest
  `[nve] policy` > default `advisory`. Detected contradictions are always
  errors and cannot be suppressed by `--ignore-warnings` or policy.
  `--ignore-warnings` only suppresses warning presentation and never converts
  unproven into proven.
- **Pipeline and trusted computing base:** the Sema pipeline runs provenance,
  memory, resource, concurrency, progress and constant-time verifiers in that
  order and skips a later stage once an earlier stage reports an error. The
  TCB is the frontend/AST, Sema-resolved symbols, the three Phase 11 analyzers
  and their documented models. No runtime guard, IR attribute, metadata,
  runtime call, manifest change, proof-certificate state change or guard ABI
  change is added; unannotated code has zero hidden overhead.
- **Residual risk and non-claims:** Phase 11 adds no Phase 11 runtime detector
  or runtime enforcement path, and tests, bounded executions and statistical
  or timing measurements are separate evidence that never upgrade an unproven
  result. Unsupported or unknown constructs never silently pass. Windows x64
  `RelWithDebInfo` remains the only qualified platform; native Linux
  qualification is deferred (see `TODO_FOR_LINUX.md`) and Debug is
  unsupported by design.

## Phase 12 FFI, dependency and ecosystem trust threats (`1.226-beta`)

- **Forged or tampered contracts/metadata:** Both `NVE-FFI-CONTRACT-V1` and
  `NVE-DEP-META-V1` are LF-terminated canonical records with constant-time
  SHA-256 integrity footers. CR/NUL, non-canonical percent-encoding, missing
  fields, unsorted/duplicate entries, and footer mismatches are rejected.
- **Trust-level escalation and non-proof claims:** `checksum`, `signature`, and
  `registry_claim` entries are forced to `verified_by_kernel=0` and rejected
  by the parser if forged to `1`. Requesting `independently_verified` without
  kernel-verified `proof_bundle`/`tv_bundle` evidence fails closed with
  `NRQ3069`.
- **ABI, ownership, and lifetime mismatches:** `validate_abi_compatibility`
  checks calling convention, platform constraint, param count, variadic flag,
  pointer size, and power-of-two alignment. `validate_ownership_contract`
  flags double-release risks, mutable/borrow contradictions, mutable/shared
  aliasing conflicts, out-param `valid_read`, retained `call_duration`
  pointers, and out-of-range callback or lifetime references.
- **Stale and transitive dependency drift:** `verify_dependency_metadata`
  rejects stale versions, SHA-256/size mismatches, and ABI mismatches.
  `compute_invalidation_set` transitively invalidates all dependents when any
  upstream dependency changes.
- **Residual risk and non-claims:** External contracts do not prove the
  external implementation correct. Phase 12 does not claim universal FFI
  safety, dependency security, or supply-chain immunity.
