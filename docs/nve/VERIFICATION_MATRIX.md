# NVE Verification Matrix (`1.178-beta`)

Status legend: **Implemented** = present and tested; **Rejected** = explicitly
rejected with a stable diagnostic; **Partial** = implemented for a documented
subset with the remaining cases conservative/deferred; **Deferred** = designed
but not wired/tested in this milestone; **Not implemented** = out of scope for
this milestone; **Conservative** = supported only in a restricted subset and
otherwise fails closed. Phase 5 rows remain historical/maintained; Phase 6 rows
are marked `1.178-beta`.

## Requirements traceability

| Area | Requirement | Status | Evidence |
|---|---|---|---|
| Phase 0 | Codebase recon/audit of integer, verification, TIR/MLIR/LLVM strata | Implemented | `reports/nve-1.159-beta.md`, `reports/nve-1.163-beta.md` |
| Phase 1 | Strict syntax `verify { require e; assert e; ensure e; invariant e; }` | Implemented | `NveContractVerification.*`, `positive/nve_verify_proven_constants`, `positive/nve_contract_*` |
| Phase 1 | Malformed syntax diagnostics (`NRQ2021`) | Implemented | `nve_verify_syntax_*`, `MalformedVerifyBlocksUseNRQ2021` |
| Phase 1 | Unsupported modes/clauses (`NRQ2022`) | Rejected | `nve_verify_mode_runtime`, `nve_verify_mode_hybrid`, `nve_reject_mode_*`, `nve_reject_conditional_*`, `nve_reject_forbid_in_verify_*`, `UnsupportedClausesUseSingleNRQ2022`, `NveRejection.UnsupportedForms` |
| Phase 1 | Condition type/context checks (`NRQ3049`) | Implemented | `nve_verify_non_bool_condition`, `nve_verify_async_*`, `nve_verify_comptime_function`, placement/`old()` fixtures |
| Phase 1 | `verify` remains contextual keyword | Implemented | `VerifyStaysContextualKeyword`, `positive/nve_verify_identifier_keyword` |
| Phase 2 | Durable obligation records and canonical manifest | Implemented | `NveVerificationIR.*` unit tests (`NVE-MANIFEST-V3`) |
| Phase 2 | TIR table/markers and tamper detection (`NRQ3053`) | Implemented | `NveTirIntegrity.*`, `CallSiteObligationsSurviveLowering` |
| Phase 2 | MLIR ancestor/per-function attributes and integrity checks | Implemented | `positive/nve_verify_runtime_nonevaluation`, `positive/nve_verify_optimized_ir_o2` |
| Phase 2 | LLVM named metadata preserved through optimization | Implemented | `positive/nve_verify_optimized_ir_o2`, `positive/nve_verify_debug_ir` |
| Phase 2 | Programs without obligations carry empty manifest | Implemented | `positive/nve_verify_no_obligations` |
| Phase 2 (`1.175-beta`) | Verify clauses in unreachable code keep `VerifyObligation` markers before terminators and pass TIR table/marker integrity (`NRQ3053`) | Implemented | `positive/nve_verify_unreachable_clauses`, `positive/nve_verify_unreachable_clauses_o2`, `NveTirIntegrity.*` |
| Phase 2 (`1.175-beta`) | Non-root-module closure/thunk declarations retain generated module-prefixed link symbols for obligation pairing | Implemented | `positive/nve_verify_closure_nonroot_module`, `positive/nve_verify_closure_nonroot_module_o2` |
| Phase 3 | Four proof states only, trust recorded separately | Implemented | `ProofStateAndKindNamesRoundTrip`, `FailedObligationDefinition`, all unproven/contradicted/unsupported fixtures |
| Phase 3 | Any non-proven obligation fails compilation (except recorded entry assumption) | Implemented | `ContradictedObligationReportsNRQ3051`, `UnprovenRequireOnUnknownParameter`, `positive/nve_contract_precondition_assumed` |
| Phase 3 | Structured diagnostics | Implemented | `nve_verify_contradicted_assert`, `nve_verify_unproven_parameter`, `nve_verify_unsupported_extern_call` |
| Phase 3 | No runtime evaluation of conditions | Implemented | `nve_verify_runtime_nonevaluation`, runtime fixtures |
| Phase 4 | Preconditions: function `require`, entry assumption, call-site discharge, local-precondition exclusion | Implemented | `nve_contract_precondition_assumed`, `nve_contract_precondition_contradicted_local`, `nve_contract_call_site_*`, `CallSiteSkipsCalleeLocalPrecondition` |
| Phase 4 | Postconditions and return guarantees on every applicable return path | Implemented | `nve_contract_postcondition_multiple_returns`, `nve_contract_postcondition_branch_merge`, `nve_contract_postcondition_contradicted_return` |
| Phase 4 | Mutation-aware contracts, mutable references, aliasing | Implemented/Conservative | `nve_contract_postcondition_mutation`, `nve_contract_postcondition_mutation_fail`, `nve_contract_alias_pointer_write`, `nve_contract_mutable_ref_untouched`, `nve_contract_mutable_ref_unsupported` |
| Phase 4 | Previous-state `old()` for scalar and aggregate paths, shallow snapshot | Implemented/Conservative | `nve_contract_postcondition_old_result`, `nve_contract_postcondition_mutation`, `nve_contract_old_*_invalid`, `PostconditionUsesOldAndPropagatesTrust`, `OldOfStructParameterField`, `OldOfLocalIsUnsupported` unit tests |
| Phase 4 | Loop invariants (base, preservation, break, exit) | Implemented | `nve_contract_loop_invariant`, `nve_contract_loop_invariant_{base,preservation,break}_fail` |
| Phase 4 | Scoped invariants (declaration, exit, abrupt exit) | Implemented | `nve_contract_scoped_invariant`, `nve_contract_scoped_invariant_{exit,break}_fail` |
| Phase 4 | Object-state invariants (entry assumption, all returns, `old()`) | Implemented | `nve_contract_object_invariant`, `nve_contract_object_invariant_return_fail` |
| Phase 4 | Compositional summaries, call propagation, stale/unusable summary handling | Implemented | `nve_contract_call_site_*`, `SummaryCacheReusedAndInvalidated`, `SummaryCacheInvalidationCascadesToDependents`, `nve_contract_call_site_summary_unusable_*` |
| Phase 4 | External/impure calls and overflow in contracts fail closed | Implemented | `nve_contract_external_call_unsupported`, `nve_contract_impure_call_unsupported`, `nve_contract_overflow_postcondition` |
| Phase 4 | Overhead controls and benchmark record | Implemented | `benchmarks/nve/README.md`, `benchmarks/nve/results.json` |
| Phase 5 | Strict static rejection syntax `verify { reject P; }` and `reject { forbid P; }` | Implemented | `NveRejection.*`, `positive/nve_reject_clause_proven`, `positive/nve_reject_control_flow` |
| Phase 5 | Negative-proof semantics: false -> `Proven` + refinement + no runtime code; true -> `forbidden_state`/`NRQ3051`; unknown -> `NRQ3050`; unsupported -> `NRQ3052` | Implemented | `NveRejection.ProvenFalseRefinesStateWithoutRuntimeCode`, `NveRejection.ContradictedForbiddenStateUsesNRQ3051`, `nve_reject_clause_proven`, `nve_reject_unproven`, `nve_reject_unsupported_external` |
| Phase 5 | Reject placement/type/`old()`/`result`/async/comptime checks (`NRQ3049`, `NRQ2021`) | Implemented | `nve_reject_{type_not_bool,old_invalid,result_invalid,async_context,comptime_context,syntax_missing_semicolon,standalone_empty}` |
| Phase 5 | Rejection integrated with branches, early returns, unreachable paths, loops, mutation/aliasing, contracts/trust, summaries | Implemented/Conservative | `positive/nve_reject_{control_flow,loop_proven,mutation_tracks_state,contracts_trust,o0_build_and_run,optimized_ir_o2,debug_ir}`, `negative/nve_reject_{loop_unproven,mutation_contradicted,alias_pointer_write_unproven,standalone_contradicted}` |
| Phase 5 | Reject records survive TIR/MLIR/LLVM under `NVE-MANIFEST-V3`; tamper detection | Implemented | `NveRejection.*`, `NveTirIntegrity.*`, `negative/nve_reject_consistency_{debug,release,o0,o2}` |
| Phase 5 | Runtime/hybrid/conditional/operation-form rejection rejected, never approximated | Rejected | `negative/nve_reject_{mode_runtime,mode_hybrid,conditional_unsupported,forbid_in_verify_unsupported}`, `NveRejection.UnsupportedForms` |
| Phase 5 | Conditions must be `bool`; `old()`/`result` invalid; top-level never assumed; trust inherited | Implemented | `NveRejection.*`, `positive/nve_reject_contracts_trust`, `negative/nve_reject_{type_not_bool,old_invalid,result_invalid}` |
| Phase 5 | Unsupported/unknown never inverted into accepted rejection | Implemented | `NveRejection.UnsupportedFailClosed`, `negative/nve_reject_unsupported_external`, `negative/nve_reject_alias_pointer_write_unproven` |
| Phase 6 (`1.178-beta`) | Compile-time provenance model: 12 origins + `All`, 15 contexts, trust/requirement algebra, joins, traces, sensitive/unknown flags | Implemented | `Provenance.h`, `Provenance.cpp`; direct/indirect/branch/loop/cross-module fixtures |
| Phase 6 (`1.178-beta`) | Source classification: constants, user, network, filesystem, database, environment, external/FFI, secret, serialized, process output, unknown | Implemented for cataloged APIs; `ExternalLibrary` reserved/conservative | Catalog in `Provenance.cpp`; `positive/nve_prov_validated_flows`, `negative/nve_prov_ffi_external_flow`, `negative/nve_prov_unknown_indirect` |
| Phase 6 (`1.178-beta`) | Propagation through assignments, strings, arithmetic, conversions, containers, arguments, returns, closures, references, serialization, cross-module calls | Implemented for catalog/supported AST; Conservative for unknown targets/summaries | `negative/nve_prov_{indirect_cross_function,container_list_flow,alias_pointer_write,closure_capture_mutation,closure_escape,cross_module,loop_fixed_point,branch_join}` |
| Phase 6 (`1.178-beta`) | Context-specific sanitization with explicit pre/postconditions; validation/normalization/escaping/encoding distinction; arbitrary user functions not sanitizers | Implemented for 6 reviewed `sanitize.*` contexts; all other contexts/transforms conservative | `lib/std/sanitize.nrqba`; `negative/nve_prov_{sanitizer_context_confusion,sanitizer_invalidated_by_transform,unreviewed_sanitizer}`; `positive/nve_prov_validated_flows` |
| Phase 6 (`1.178-beta`) | Sensitive sinks: SQL, shell/process, filesystem paths, network destinations, memory index | Implemented (cataloged) | `negative/nve_prov_{direct_source_sink,sql_concatenated,sql_unsafe_identifier,ffi_external_flow,memory_index}`; `positive/nve_prov_sql_prepared` |
| Phase 6 (`1.178-beta`) | Sensitive sinks: HTML/script rendering, network query, deserialization, dynamic code, authentication boundary | Deferred/Partial (context + sanitizer vocabulary exists; no standard-library sink wiring) | `Context` enum and context names in `Provenance.cpp`; documented limitation; not claimed as end-to-end |
| Phase 6 (`1.178-beta`) | Interprocedural propagation across module/package boundaries using verified summaries and explicit external/FFI contracts | Implemented/Conservative | `FunctionSummary`, per-declaration cache, conservative library/external/generic/no-body summaries, recursion guard; `negative/nve_prov_cross_module`, `positive/nve_prov_cross_module_safe` |
| Phase 6 (`1.178-beta`) | SQL protection via existing APIs: prepared parameter binding preferred, SQL syntax/identifier distinction, safe identifier handling, no new driver/runtime | Implemented for existing SQLite APIs | `negative/nve_prov_sql_concatenated`, `negative/nve_prov_sql_unsafe_identifier`, `positive/nve_prov_sql_prepared` |
| Phase 6 (`1.178-beta`) | CFG/aliasing/closure/FFI/`attempt`/defer handling and adversarial erasure resistance | Implemented/Conservative | 20 negative + 6 positive `nve_prov_*` fixtures; unknown/FFI origins never erased |
| Phase 6 (`1.178-beta`) | Compile-time-only execution, no runtime metadata/TIR obligations/manifest entries, NVE proof/rejection and `NRQ3053` integrity preserved | Implemented | `TypeChecker.cpp` placement after `StaticVerifier`; `negative/nve_prov_verify_integrity_o2`, `positive/nve_prov_manifest_integrity_o2` |
| Phase 6 (`1.178-beta`) | Structured `NRQ3060` diagnostics naming source, trace, sink and missing guarantee; deduplication | Implemented | `Diagnostic.h`, `DiagnosticRenderer.cpp`, negative fixture assertions |
| Phase 6 (`1.178-beta`) | Compile-time/memory cost measurement | Implemented (stats line + measured report) | `NIRQOBA_PROVENANCE_STATS=1`, counters in `ProvenanceEngine`, `reports/nve-1.178-beta.md` |
| Constraint | Later-phase features absent | Rejected/absent | No `runtime`/`hybrid`/`assume` accepted; no runtime/hybrid/conditional rejection policy or runtime provenance/taint checks; Phase 6 compile-time analysis only |
| Constraint | HMMM+CDMM, ownership, architecture preserved | Implemented | No changes to memory model; pre-existing tests remain available |
| Constraint | Windows x64 primary; Linux separate; macOS out of scope | Implemented | Windows x64 validation recorded for `1.175-beta` and `1.178-beta`; native Linux validation deferred in `TODO_FOR_LINUX.md`; macOS out of scope |

## Feature coverage matrix

| Feature | Positive | Negative | Notes |
|---|---|---|---|
| Constants and ranges | `positive/nve_verify_proven_constants` | `nve_verify_contradicted_assert` | Integer, unsigned, signed minimum, bitwise, boolean negation |
| Signed boundaries | `nve_verify_proven_constants`, `nve_verify_mixed_signedness` | `nve_verify_unproven_negation_min`, `nve_verify_unproven_overflow_signed` | Signed min constructed as `-9223372036854775807 - 1` |
| Unsigned boundaries | `nve_verify_proven_constants`, `nve_verify_unsigned_and_casts` | `nve_verify_unproven_overflow_unsigned` | `u64` suffix literals |
| Overflow/underflow | Guarded cases | `nve_verify_unproven_overflow_signed/unsigned`, `nve_verify_adversarial_overflow_rewrite` | Any possible wrap fails closed |
| Division by zero | `positive/nve_verify_summary_divzero_guard` | `nve_verify_unproven_division_by_zero`, `nve_verify_unsupported_summary_divzero` | Reason "divisor may be zero" |
| Casts | `nve_verify_unsigned_and_casts` (widening/exact) | `nve_verify_unproven_narrow_cast` | Narrowing with possible truncation unproven |
| Contradictions | — | `nve_verify_contradicted_assert/require/short_circuit/after_mutation` | `NRQ3051`, category `contradicted` |
| Unproven | — | `nve_verify_unproven_parameter`, loop dynamic/invariant, nullability, `.length`, narrow cast | `NRQ3050`, category `insufficient_information` |
| Unsupported | — | extern call, merge propagation, pointer index, fixed array index, shift count, impure summary, `length(arr)` | `NRQ3052`; `unverified_call` / `unsupported_expression` |
| Branches / else refinement | `nve_verify_branches_mutations`, `BranchRefinementAndElseEdge`, `BranchRefinementWithBooleanOperators` | `nve_verify_contradicted_short_circuit` | Negated and `&&` forms |
| Mutation | `nve_verify_branches_mutations`, `MutationInvalidatesEarlierProof` | `nve_verify_contradicted_after_mutation` | Mutation reflected in later obligations |
| State merging | `nve_verify_branches_mutations`, `BranchMergeJoinsValues` | `nve_verify_unsupported_merge_propagation`, `nve_verify_adversarial_assert_after_unsupported` | Unsupported propagates through joins |
| Loops | `nve_verify_loop_guards`, `LoopGuardRefinesBodyAndBreakRefinesExit` | `nve_verify_unproven_loop_dynamic`, `nve_verify_unproven_loop_invariant` | Exact constant-bounded loops proven; dynamic loops conservative |
| Early returns | `nve_verify_branches_mutations`, `EarlyReturnRefinesReachablePath` | — | Fall-through facts include negated guard |
| Unreachable code | `LoopGuardRefinesBodyAndBreakRefinesExit`, `UnreachableBranchIsVacuousButRecorded`, `nve_verify_unreachable_clauses`, `nve_verify_unreachable_clauses_o2` | — | Recorded `reachable=false`, vacuous proof; `1.175-beta` emits metadata-only markers before terminators so clauses after `return`/`break`/`continue` still pass TIR integrity (`NRQ3053`) without runtime code |
| Definite initialization | Existing Sema diagnostics (`NRQ2003` etc.) still apply before verification | `tests/integration/negative/*` pre-existing; probe showed `NRQ2003` | NVE does not weaken Sema initialization checks |
| Bounds / indexing | — | `nve_verify_unsupported_fixed_array_index`, `nve_verify_unsupported_pointer_index` | Index reads unsupported (`unsupported_expression`) |
| Ownership / borrowing | Existing ownership diagnostics unchanged | `nve_verify_unsupported_pointer_index` | No pointer dereference is proven; the ownership model is preserved |
| Function summaries | `nve_verify_function_summaries`, `PureFunctionSummaryProvesCallResults`, `nve_verify_summary_divzero_guard` | `nve_verify_unsupported_impure_summary`, `nve_verify_unsupported_summary_divzero`, `nve_verify_unsupported_summary_overflow` | Pure scalar only; failures propagate categories |
| Optimization/build mode | `nve_verify_runtime_o0/o2`, `nve_verify_debug_ir`, `nve_verify_optimized_ir_o2`, `nve_verify_runtime_debug` | `nve_verify_optimization_o0/o2_contradicted`, `nve_verify_debug_build_contradicted` | Same verification before lowering |
| Diagnostics | Diagnostic format asserted in many negative fixtures | `nve_verify_contradicted_assert`, `nve_verify_unproven_parameter`, `nve_verify_unsupported_extern_call` | Code, location, expression, status, category, inferred, explanation, suggestion |
| Adversarial | — | `nve_verify_adversarial_*` | Algebra rewrite over overflow, unsupported branch merge, unverified builtin |
| IR integrity | `NveTirIntegrity.*`, IR metadata fixtures, `nve_verify_unreachable_clauses(_o2)`, `nve_verify_closure_nonroot_module(_o2)` | `ChangedTableRecordIsRejectedWithNRQ3053`, `MissingMarkerIsRejectedWithNRQ3053`, manifest tamper tests | Tampering detected; unreachable-clause markers and non-root-module closure link symbols preserve obligation pairing in `1.175-beta` |
| Runtime non-evaluation | `nve_verify_runtime_nonevaluation`, runtime fixtures with exact stdout | — | Program output contains only its own prints |
| Empty program (no verify) | `nve_verify_no_obligations` | — | Empty manifest emitted and verified |

| Contracts: preconditions | `nve_contract_precondition_assumed`, `nve_contract_call_site_proven`, `nve_contract_call_site_guarded_assumed`, `nve_contract_call_site_aggregate`, `nve_contract_call_site_dedup_loop`, `nve_contract_call_site_local_precondition` | `nve_contract_precondition_contradicted_local`, `nve_contract_call_site_contradicted`, `nve_contract_call_site_unproven`, `nve_contract_call_site_aggregate_contradicted`, `nve_contract_call_site_local_precondition_fail` | Entry `require` may be trust `Assumed`; call sites must discharge signalable preconditions; callee-local preconditions are internal |
| Contracts: postconditions | `nve_contract_postcondition_old_result`, `nve_contract_postcondition_multiple_returns`, `nve_contract_postcondition_branch_merge`, `nve_contract_postcondition_mutation` | `nve_contract_postcondition_contradicted_return`, `nve_contract_postcondition_mutation_fail`, `nve_contract_postcondition_unsupported_flow`, `nve_contract_ensure_in_loop`, `nve_contract_ensure_nested_scope` | Checked on every applicable successful return; unsupported control flow fails closed |
| `old()` and `result` | `nve_contract_postcondition_old_result`, `nve_contract_postcondition_mutation` (entry snapshot includes assumed precondition) | `nve_contract_old_unknown_local`, `nve_contract_old_result_invalid`, `nve_contract_old_nested_invalid` | Trackable state paths only; no nested `old`, no `result` inside `old`; snapshot is abstract and shallow |
| Mutation, aliasing, mutable references | `nve_contract_postcondition_mutation`, `nve_contract_mutable_ref_untouched` | `nve_contract_postcondition_mutation_fail`, `nve_contract_alias_pointer_write`, `nve_contract_mutable_ref_unsupported` | Pointer writes invalidate address-taken facts; pointer/mutable-ref field access in contracts unsupported |
| Loop invariants | `nve_contract_loop_invariant` | `nve_contract_loop_invariant_base_fail`, `nve_contract_loop_invariant_preservation_fail`, `nve_contract_loop_invariant_continue_fail`, `nve_contract_loop_invariant_break_fail` | Base, preservation, continue, break and exit checked |
| Scoped invariants | `nve_contract_scoped_invariant` | `nve_contract_scoped_invariant_exit_fail`, `nve_contract_scoped_invariant_break_fail` | Checked at declaration, normal exit and abrupt exits |
| Object-state invariants | `nve_contract_object_invariant` | `nve_contract_object_invariant_return_fail` | Method with `self`; assumed at entry, proven at every successful return |
| External/impure calls | ? | `nve_contract_external_call_unsupported`, `nve_contract_impure_call_unsupported` | Contract paths reject external/impure calls (`NRQ3052`) |
| Contract overflow | ? | `nve_contract_overflow_postcondition` | Overflow in a contract expression fails `NRQ3050` category `overflow` |
| Compositional summaries | `nve_contract_call_site_proven`, `nve_contract_call_site_aggregate`, `nve_contract_call_site_dedup_loop`, `nve_contract_call_site_dead_branch` | `nve_contract_call_site_summary_unusable_pre`, `nve_contract_call_site_summary_unusable_post` | Fingerprint-validated cache, dependent invalidation, unusable summaries rejected as proof sources |
| Contract build-mode consistency | `nve_contract_consistency_release`, `nve_contract_consistency_debug`, `nve_contract_consistency_o0`, `nve_contract_consistency_o2` | `nve_contract_consistency_release_contradicted`, `nve_contract_consistency_debug_contradicted`, `nve_contract_consistency_o0_contradicted`, `nve_contract_consistency_o2_contradicted` | Same result before lowering; contract metadata preserved in optimized IR |
| Rejection: proven false / refinement | `nve_reject_clause_proven`, `nve_reject_mutation_tracks_state`, `nve_reject_control_flow`, `nve_reject_loop_proven`, `nve_reject_standalone_*` (positive) | — | Predicate false -> `Proven`, state refined `P=false`, zero runtime code |
| Rejection: contradiction | — | `nve_reject_standalone_contradicted`, `nve_reject_mutation_contradicted`, `nve_reject_clause_proven` (negative) | Predicate true -> `NRQ3051`, category `forbidden_state` |
| Rejection: unproven/unsupported | — | `nve_reject_unproven`, `nve_reject_loop_unproven`, `nve_reject_unsupported_external`, `nve_reject_alias_pointer_write_unproven` | `NRQ3050`/`NRQ3052`; fail closed, never assumed |
| Rejection: contracts/trust/summaries | `nve_reject_contracts_trust` | — | Trust inherited as `Assumed`; summary usable only when all reject clauses proven |
| Rejection: syntax/type/context/policy forms | — | `nve_reject_syntax_missing_semicolon`, `nve_reject_standalone_empty`, `nve_reject_type_not_bool`, `nve_reject_old_invalid`, `nve_reject_result_invalid`, `nve_reject_{async,comptime}_context`, `nve_reject_{mode_runtime,mode_hybrid,conditional_unsupported,forbid_in_verify_unsupported}` | `NRQ2021`/`NRQ2022`/`NRQ3049` with no approximation |
| Rejection: build-mode consistency | `nve_reject_o0_build_and_run`, `nve_reject_optimized_ir_o2`, `nve_reject_debug_ir` | `nve_reject_consistency_{debug,release,o0,o2}` | Manifest V3 records preserved through TIR/MLIR/LLVM |

| Provenance: direct/indirect flow | `positive/nve_prov_validated_flows` | `negative/nve_prov_direct_source_sink`, `negative/nve_prov_indirect_cross_function` | `NRQ3060`; source-to-sink and cross-function summary propagation |
| Provenance: branches/loops | `positive/nve_prov_validated_flows` | `negative/nve_prov_branch_join`, `negative/nve_prov_loop_fixed_point` | Joins AND guarantees; loop fixed point reports once |
| Provenance: aliasing/containers | `positive/nve_prov_validated_flows` | `negative/nve_prov_alias_pointer_write`, `negative/nve_prov_container_list_flow` | Pointer target slots; list append/read |
| Provenance: closures | `positive/nve_prov_validated_flows` | `negative/nve_prov_closure_capture_mutation`, `negative/nve_prov_closure_escape` | By-cell captures and escaping closure shape refresh |
| Provenance: sanitizers | `positive/nve_prov_validated_flows`, `positive/nve_prov_cross_module_safe`, `positive/nve_prov_ffi_sanitized` | `negative/nve_prov_sanitizer_context_confusion`, `negative/nve_prov_sanitizer_invalidated_by_transform`, `negative/nve_prov_unreviewed_sanitizer` | Context-specific; transforms invalidate; user functions are not sanitizers |
| Provenance: SQL | `positive/nve_prov_sql_prepared` | `negative/nve_prov_sql_concatenated`, `negative/nve_prov_sql_unsafe_identifier` | Prepared binding accepted; executable SQL syntax/identifier rejection |
| Provenance: FFI/external/unknown | `positive/nve_prov_ffi_sanitized` | `negative/nve_prov_ffi_external_flow`, `negative/nve_prov_unknown_indirect` | FFI return/out writes; unknown indirect calls conservatively tainted |
| Provenance: modules/packages | `positive/nve_prov_cross_module_safe` | `negative/nve_prov_cross_module` | Cross-module pass-through and sanitizer summaries |
| Provenance: `attempt`/defer/memory index | `positive/nve_prov_attempt_defer_safe` | `negative/nve_prov_attempt_fallback`, `negative/nve_prov_deferred_cleanup`, `negative/nve_prov_memory_index` | Handler/fallback joins, deferred cleanup execution, index context |
| Provenance: NVE manifest/verification integrity | `positive/nve_prov_manifest_integrity_o2` | `negative/nve_prov_verify_integrity_o2` | `NRQ3060` with `NVE-MANIFEST-V3` intact at `-O2` and no `NRQ305*` errors |

## Platform and build validation

| Platform/config | Status |
|---|---|
| Windows x64 MSVC RelWithDebInfo (`check`, `build`, `run`, release/`--debug`, `-O0`, `-O2`) | `1.175-beta`: 91/91 `Nve` unit tests and 143/143 `nve_*` integration fixtures (51 positive, 92 negative), historical. `1.178-beta`: all 26/26 `nve_prov_*` fixtures pass (20 negative, 6 positive), including `-O2` integrity checks; targeted legacy batch 66/66 PASS; see `reports/nve-1.178-beta.md`. Full suite not rerun in this phase. |
| Linux x86_64 | Not validated in `1.178-beta`; native validation is deferred in `TODO_FOR_LINUX.md` |
| macOS | Out of scope / not validated |
| Other architectures | Not validated |

## Proof-state decision summary

| Evaluation result | Proof state | Compilation |
|---|---|---|
| Condition true in incoming state | `Proven` | Continues |
| Condition false in incoming state | `Contradicted` | Fails `NRQ3051` |
| Condition unknown | `Unproven` | Fails `NRQ3050` |
| Unsupported expression/call/value | `Unsupported` | Fails `NRQ3052` |
| Unreachable path | `Proven` (vacuous, `reachable=false`) | Continues, record retained |
| Unproven function-entry `require` | `Unproven`, trust `Assumed`, category `assumed_precondition` | Continues as entry assumption; every call site must discharge it; never counted as a proof |
| Reject predicate proven false | `Proven` (state refined `P=false`, zero runtime code) | Continues |
| Reject predicate proven true | `Contradicted`, category `forbidden_state` | Fails `NRQ3051` |
| Reject predicate unknown | `Unproven` | Fails `NRQ3050` |
| Reject predicate unsupported | `Unsupported` | Fails `NRQ3052` |
| Reject on unreachable path | `Proven` (vacuous, `reachable=false`) | Continues, record retained |
