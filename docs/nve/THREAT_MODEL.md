# NVE Threat Model (`1.181-beta`)

This document states what NVE `1.181-beta` protects, what it explicitly does
not protect, and the assumptions behind the static verification, contract and
rejection-policy pipeline plus the Phase 6/6.1 provenance/taint layer. The
protection scope is the NVE Phase 5 milestone (`1.171-beta`), the
`1.175-beta` compiler-correctness maintenance update, NVE Phase 6
(provenance and taint engine) introduced in `1.178-beta`, and NVE Phase 6.1
(standard-library sink coverage closure) in `1.181-beta`.

## Scope

NVE `1.181-beta` is a **strict static verification** release with function
contracts, the Phase 5 **static rejection engine** and the Phase 6
**compile-time provenance and taint engine**. It proves `require`, `assert`,
`ensure`, `invariant` and negative `reject`/`forbid` conditions written in
`verify { ... }` and `reject { ... }` blocks at compile time over a
conservative integer/boolean/nullability/length and tracked-state-path domain,
checks postconditions on every applicable successful return, and rejects
compilation whenever a reachable obligation is not discharged. A rejection
predicate must be **provably false**; a proven-true forbidden predicate is a
compile-time contradiction (`NRQ3051`, category `forbidden_state`).
Function-entry `require` obligations that cannot be established from the body
are recorded as trust `Assumed` and must be discharged by direct callers; they
are never counted as proofs, and rejection clauses never get that exemption.

Phase 6 adds a compile-time-only provenance/taint analysis that classifies
data origins, propagates provenance through the typed AST (branches, loops,
aliases, containers, closures, calls, modules, `attempt`/defer and FFI), and
rejects confirmed source-to-sensitive-sink flows with `NRQ3060` unless a
reviewed sanitizer for the exact sink context is present. It adds no runtime
metadata, runtime checks, TIR obligations or verification-table entries, so
NVE proof/rejection and `NVE-MANIFEST-V3` integrity semantics are unchanged.
There is no runtime enforcement, runtime/hybrid rejection policy, runtime
taint tracking or runtime provenance component.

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
6. **Soundness of provenance acceptance.** A value reaching a sensitive sink
   without the reviewed sanitizer guarantee for that exact context must be
   reported; unknown/missing/unsupported information must never erase taint or
   grant safety.
7. **No provenance overhead in emitted programs.** Provenance facts are
   compiler analysis state only; no runtime metadata, hidden allocation,
   duplicate runtime pass, new TIR obligation or manifest table entry is
   introduced.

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

| T18 | Untrusted source reaches a sink directly or indirectly (helpers, cross-module/package calls, containers, aliases, closures, `attempt`/defer, FFI) without sanitization | Origins and parameter deps are tracked across assignments, expressions, containers/builders, pointer targets, closure captures/escape, branch/loop fixed points, `attempt` arms, deferred cleanups and summary instantiation; confirmed flows report `NRQ3060` with source, trace, sink and missing guarantee | `negative/nve_prov_{direct_source_sink,indirect_cross_function,branch_join,loop_fixed_point,alias_pointer_write,container_list_flow,closure_capture_mutation,closure_escape,attempt_fallback,deferred_cleanup,cross_module,ffi_external_flow}` |
| T19 | Missing/unknown/unmodeled provenance silently erases taint or grants safety | Unknown/unmodeled indirect calls, externals, FFI out-parameters, missing bodies and unmodeled library calls add `Unknown`/`Ffi` and unsatisfiable requirements instead of becoming constants; conservative summaries and joins require all paths safe | `negative/nve_prov_unknown_indirect`, `negative/nve_prov_ffi_external_flow`, `negative/nve_prov_cross_module`, `positive/nve_prov_ffi_sanitized` |
| T20 | Context confusion: an HTML/JS/SQL-identifier sanitizer is reused for a filesystem, shell or SQL-syntax sink | Requirements are per-context; a sanitizer unconditionally satisfies only its registered target context and leaves other contexts governed by transformed input trust | `negative/nve_prov_sanitizer_context_confusion`, `negative/nve_prov_sanitizer_invalidated_by_transform`, `positive/nve_prov_validated_flows` |
| T21 | Validation, normalization, encoding or an arbitrary user function is mistaken for a sanitizer; a later transform invalidates a sanitizer | Only reviewed `sanitize.*` catalog names grant target-context guarantees; transforms set target requirements to `trust_to_req(input.trust)` and clear prior guarantees; user functions are analyzed from their body | `negative/nve_prov_unreviewed_sanitizer`, `negative/nve_prov_sanitizer_invalidated_by_transform`, `positive/nve_prov_cross_module_safe` |
| T22 | Externally influenced SQL becomes executable syntax, or legitimate bound values are wrongly rejected | `Database_exec`/`Database_prepare` are `SqlSyntax \| SqlIdentifier` sinks; concatenated/query-text values fail; `Statement_bind_*` is a safe constant API preserving legitimate user values; `sanitize.sql_identifier` satisfies only identifier context; reviewed DB contracts only, no new driver/runtime | `negative/nve_prov_sql_concatenated`, `negative/nve_prov_sql_unsafe_identifier`, `positive/nve_prov_sql_prepared` |
| T23 | Stale or recursive summaries, closure shape timing or escaping closures hide taint | Summaries are per-declaration, instantiated and applied to actual slots; recursion uses a conservative uncached summary; closure shapes refresh pre-shape summaries and capture values are passed defensively, including escaping closures | `negative/nve_prov_closure_escape`, `negative/nve_prov_closure_capture_mutation`, `positive/nve_prov_validated_flows` |
| T24 | Provenance analysis weakens or alters NVE proofs, rejection, manifest integrity or runtime behavior | Engine runs after `StaticVerifier`, adds no runtime metadata/TIR obligations/verification-table entries; `NRQ3053`/`NVE-MANIFEST-V3` remain intact; violations fail compilation with `NRQ3060` like a rejection | `negative/nve_prov_verify_integrity_o2`, `positive/nve_prov_manifest_integrity_o2` |
| T25 | Analysis loops or repeated diagnostics make compilation pathological | Loop analysis uses a muted fixed point with cap 24 and one final unmuted pass; summaries are cached (hit counters exposed) and diagnostics deduplicated by location/sink/context; `NIRQOBA_PROVENANCE_STATS=1` measures elapsed time and entries | `ProvenanceEngine::run`, measurements in `reports/nve-1.181-beta.md` |
| T26 | Untrusted data manipulates a URL destination, host, port, path or query, or legitimate dynamic query parameters are over-rejected | `url.from_parts` checks scheme/host/port as `NetworkDestination`, path as `NetworkPath` and query as `NetworkQuery`; HTTP/TLS/socket connect/bind/send-to/resolve check destination host and port; `sanitize.url_path_segment` and `sanitize.url_query_value` grant only their own component; `http.Request_add_query` is a documented safe encoder for dynamic params; `http.send` checks pointer pointee/request-target mutations | `negative/nve_prov_{url_host_flow,url_path_flow,url_query_flow,tls_destination_flow,net_port_flow,http_destination_flow,http_upload_flow,http_request_mutation}`, `positive/nve_prov_{url_dynamic_safe,network_constant_flows}` |
| T27 | Successful parsing/decoding is mistaken for trusted data, or untrusted deserialized data reaches a path/executable sink | JSON, TOML, archive, compression and SPIR-V decoders produce `SerializedData`; free serializers and document accessors preserve pointee provenance; archive extraction and compression/file APIs check filesystem paths; no executable-object deserialization sink exists in the library | `negative/nve_prov_{json_deserialized_flow,toml_deserialized_flow,archive_entry_flow,archive_path_flow,compression_flow,fs_file_read_flow}`, `positive/nve_prov_{json_deserialized_sanitized,toml_deserialized_sanitized}` |
| T28 | Untrusted data enters executable code or is confused with ordinary command arguments | GPU shader compile source/entry are `DynamicCode` sinks and compilation output is `ProcessOutput`; `process.Command_new` remains the only `ProcessProgram` sink; `Command_arg(s)` are ordinary argv data because the runtime invokes directly without a shell; GPU compilation/deserialized shader sources remain tainted | `negative/nve_prov_{gpu_dynamic_code,process_program_flow}`, `positive/nve_prov_{process_argv_safe,gpu_constant_code}` |
| T29 | A component sanitizer is confused across URL contexts or a transform/encoding is mistaken for sanitization; sensitive environment secrets flow into sinks | URL sanitizers are registered only for their single context (`url_query_value` does not satisfy path or destination); `string.to_upper`/other transforms invalidate guarantees; `text_codec.sanitize_utf8`/`valid_utf8`, `url.percent_encode*` and `url.parse*` are transforms; secret-like environment variables carry `Secret` and require context sanitizers; FFI output can only be sanitized by a reviewed context sanitizer | `negative/nve_prov_{url_sanitizer_confusion,url_sanitizer_invalidated,secret_env_flow,ffi_url_query_flow}`, `positive/nve_prov_{ffi_url_sanitized,secret_env_sanitized}` |

## Explicit non-goals and limits

- **No runtime enforcement.** NVE `1.181-beta` never inserts checks. A condition
  that cannot be proven statically — and a forbidden predicate that cannot be
  proven false — is a compile-time error, not a runtime check or rejection.
  Provenance analysis is likewise compile-time only: it emits no runtime
  metadata, guards or taint propagation.
- **No runtime, hybrid or conditional rejection policy.** Rejection is static
  only; `reject runtime/hybrid`, `forbid runtime/hybrid`, conditional
  `reject/forbid ... if|when` and operation-form `reject` are rejected with
  `NRQ2022`, not approximated. No policy engine, allow-list/deny-list runtime
  enforcement or counterexample witness is produced.
- **Compile-time provenance only, with a reviewed catalog.** Phase 6.1 tracks
  the origins/contexts and real standard-library APIs listed in
  `docs/nve/SEMANTICS.md`. The standard library has no HTML/template/script
  rendering API, no eval/object-deserialization-to-execution API and no
  authentication/credential/permission API; `HtmlText`, `HtmlAttribute`,
  `JavaScript`, `Deserialization` and `AuthBoundary` therefore have no invented
  standard-library sinks and remain available for FFI boundaries and future
  APIs. TLS custom-CA configuration is not modeled as an authentication
  decision. There is no runtime taint enforcement, security policy/capability/
  effect system, `assume`, or external proof certificate. User-defined
  wrappers around sinks are only checked through their bodies or conservative
  unknown behavior; the analysis does not claim a complete security policy
  language.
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
- **Windows x64 only.** Linux is not validated for `1.181-beta`; macOS is out
  of scope. `TODO_FOR_LINUX.md` records the deferred work. The `1.175-beta`
  Windows x64 qualification remains historical (91/91 `Nve` unit tests and
  143/143 `nve_*` integration fixtures). Phase 6.1 `1.181-beta` carries 61
  `nve_prov_*` integration fixtures (45 negative, 16 positive); all 61 pass on
  Windows x64, the complete NVE unit suite passes 91/91, and the full
  repository suite passes as recorded in `reports/nve-1.181-beta.md`. No
  native Linux run has been performed for `1.181-beta`.
- **Residual risk:** a defect in the verifier's modeling of an expression,
  contract scoping/caching, or the integrity checks is a correctness bug, not a
  designed bypass; unit, integration, adversarial and integrity tests are the
  current evidence.
