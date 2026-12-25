# NVE Verification Matrix (`1.159-beta`)

Status legend: **Implemented** = present and tested; **Rejected** = explicitly
rejected with a stable diagnostic; **Not implemented** = out of scope for this
milestone; **Conservative** = supported only in a restricted subset and otherwise
fails closed.

## Requirements traceability

| Area | Requirement | Status | Evidence |
|---|---|---|---|
| Phase 0 | Codebase recon/audit of integer, verification, TIR/MLIR/LLVM strata | Implemented | `reports/nve-1.159-beta.md` |
| Phase 1 | Strict syntax `verify { require e; assert e; }` | Implemented | `NveStaticVerifier.MultipleClausesKeepStableIdsAndKinds`, `positive/nve_verify_proven_constants` |
| Phase 1 | Malformed syntax diagnostics (`NRQ2021`) | Implemented | `nve_verify_syntax_*`, `MalformedVerifyBlocksUseNRQ2021` |
| Phase 1 | Unsupported modes/clauses (`NRQ2022`) | Rejected | `nve_verify_mode_runtime`, `nve_verify_mode_hybrid`, `nve_verify_clause_ensure`, `nve_verify_clause_reject`, `UnsupportedClausesUseSingleNRQ2022` |
| Phase 1 | Condition type/context checks (`NRQ3049`) | Implemented | `nve_verify_non_bool_condition`, `nve_verify_async_*`, `nve_verify_comptime_function` |
| Phase 1 | `verify` remains contextual keyword | Implemented | `VerifyStaysContextualKeyword`, `positive/nve_verify_identifier_keyword` |
| Phase 2 | Durable obligation records and canonical manifest | Implemented | `NveVerificationIR.*` unit tests |
| Phase 2 | TIR table/markers and tamper detection (`NRQ3053`) | Implemented | `NveTirIntegrity.*` |
| Phase 2 | MLIR ancestor/per-function attributes and integrity checks | Implemented | `positive/nve_verify_runtime_nonevaluation`, `positive/nve_verify_optimized_ir_o2` |
| Phase 2 | LLVM named metadata preserved through optimization | Implemented | `positive/nve_verify_optimized_ir_o2`, `positive/nve_verify_debug_ir` |
| Phase 2 | Programs without obligations carry empty manifest | Implemented | `positive/nve_verify_no_obligations` |
| Phase 3 | Four proof states only | Implemented | `ProofStateAndKindNamesRoundTrip`, `FailedObligationDefinition`, all unproven/contradicted/unsupported fixtures |
| Phase 3 | Any non-proven obligation fails compilation | Implemented | `ContradictedObligationReportsNRQ3051`, `UnprovenRequireOnUnknownParameter` |
| Phase 3 | Structured diagnostics | Implemented | `nve_verify_contradicted_assert`, `nve_verify_unproven_parameter`, `nve_verify_unsupported_extern_call` |
| Phase 3 | No runtime evaluation of conditions | Implemented | `nve_verify_runtime_nonevaluation`, runtime fixtures |
| Constraint | Later-phase features absent | Rejected/absent | No `runtime`/`hybrid`/`reject`/`ensure` accepted; no runtime code |
| Constraint | HMMM+CDMM, ownership, architecture preserved | Implemented | No changes to memory model; all pre-existing tests remain available |
| Constraint | Windows x64 primary; Linux separate; macOS out of scope | Implemented | Windows validation recorded; `TODO_FOR_LINUX.md` updated |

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
| Unreachable code | `LoopGuardRefinesBodyAndBreakRefinesExit`, `UnreachableBranchIsVacuousButRecorded` | — | Recorded `reachable=false`, vacuous proof |
| Definite initialization | Existing Sema diagnostics (`NRQ2003` etc.) still apply before verification | `tests/integration/negative/*` pre-existing; probe showed `NRQ2003` | NVE does not weaken Sema initialization checks |
| Bounds / indexing | — | `nve_verify_unsupported_fixed_array_index`, `nve_verify_unsupported_pointer_index` | Index reads unsupported (`unsupported_expression`) |
| Ownership / borrowing | Existing ownership diagnostics unchanged | `nve_verify_unsupported_pointer_index` | No pointer dereference is proven; the ownership model is preserved |
| Function summaries | `nve_verify_function_summaries`, `PureFunctionSummaryProvesCallResults`, `nve_verify_summary_divzero_guard` | `nve_verify_unsupported_impure_summary`, `nve_verify_unsupported_summary_divzero`, `nve_verify_unsupported_summary_overflow` | Pure scalar only; failures propagate categories |
| Optimization/build mode | `nve_verify_runtime_o0/o2`, `nve_verify_debug_ir`, `nve_verify_optimized_ir_o2`, `nve_verify_runtime_debug` | `nve_verify_optimization_o0/o2_contradicted`, `nve_verify_debug_build_contradicted` | Same verification before lowering |
| Diagnostics | Diagnostic format asserted in many negative fixtures | `nve_verify_contradicted_assert`, `nve_verify_unproven_parameter`, `nve_verify_unsupported_extern_call` | Code, location, expression, status, category, inferred, explanation, suggestion |
| Adversarial | — | `nve_verify_adversarial_*` | Algebra rewrite over overflow, unsupported branch merge, unverified builtin |
| IR integrity | `NveTirIntegrity.*`, IR metadata fixtures | `ChangedTableRecordIsRejectedWithNRQ3053`, `MissingMarkerIsRejectedWithNRQ3053`, manifest tamper tests | Tampering detected |
| Runtime non-evaluation | `nve_verify_runtime_nonevaluation`, runtime fixtures with exact stdout | — | Program output contains only its own prints |
| Empty program (no verify) | `nve_verify_no_obligations` | — | Empty manifest emitted and verified |

## Platform and build validation

| Platform/config | Status |
|---|---|
| Windows x64 MSVC RelWithDebInfo (`check`, `build`, `run`, `-O0`, `-O2`, `--debug`) | Validated (see report) |
| Linux x86_64 | Not validated in this milestone; deferred in `TODO_FOR_LINUX.md` |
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
