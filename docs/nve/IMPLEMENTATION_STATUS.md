# NVE Implementation Status (through `1.289-beta`)

**Reconciliation note (`1.242-beta`, S3):** Earlier revisions of this
heading stopped at `1.212-beta` while later Phase 10-12 sections were appended
below without updating the header or phase table. The current status is:
Phase 12 (FFI, dependencies and ecosystem trust) is complete as recorded in
`reports/nve-1.226-beta.md` (Windows x64 `RelWithDebInfo`: 1487/1487 unit,
14/14 dependency CLI, 8/8 adversarial, 416/416 `nve_` integration);
`1.231-beta` adds S0/S1 sealed immutable state; `1.234-beta` adds S2
explicit runtime capability enforcement and authority isolation; and
`1.242-beta` adds S3 secret ownership, lifecycle and secure memory completion
on the existing HMMM/CDMM ownership model and secure-allocation family.
Historical milestone text and tables below are retained as historical evidence
and are not rewritten.

Latest milestone in this document: **1.289-beta - S12 Deep Security Hardening and Boundary Closure** (see the S12 section at the end). Previous milestone: **1.287-beta - S11 Security Verification and Assurance** (see the S11 section at the end); before that, **1.283-beta - S10 Platform Security and Privilege Boundaries** (see the S10 section at the end), and **1.279-beta - S9 Runtime Resilience
and Fault Tolerance**. Prior NVE milestone
sections remain as recorded: 1.212-beta Phase 9, 1.221-beta Phase 11,
1.226-beta Phase 12, 1.231-beta S0/S1, 1.234-beta S2, 1.242-beta S3, 1.247-beta
S4, 1.254-beta S5, 1.262-beta S6, 1.268-beta S7, 1.276-beta S8 and 1.279-beta S9. The historical
1.202-beta summary below is retained as milestone context.

Historical milestone: **NVE Milestone 1.202-beta** (Phases 0-7, Phase 8.1, the 1.193-beta
compiler-only opt-in policy, security advisory catalog and fixed runtime
rejection event, 1.195-beta per-invocation advisory warning suppression,
Phase 8.2 compile-time secret handling, and Phase 8.3 optional compile-time
capability security), with static verification, contracts, static rejection,
Phase 6/6.1 compile-time provenance, Phase 7 runtime enforcement and Phase 8.1
memory-safety integration maintained.
Branch: `main`. Target: Windows x64 (`x86_64-pc-windows-msvc`).
Version label: `1.155-beta` -> `1.159-beta` (Phases 0-3) -> `1.163-beta` (Phase 4)
-> `1.171-beta` (Phase 5) -> `1.175-beta` (maintenance) -> `1.178-beta`
(Phase 6 provenance and taint engine) -> `1.181-beta` (Phase 6.1 standard-library
sink coverage closure) -> `1.185-beta` (Phase 7 runtime enforcement engine)
-> `1.189-beta` (Phase 8.1 memory-safety integration) -> `1.193-beta`
(opt-in compiler policy, security advisories and runtime rejection event)
-> `1.195-beta` (per-invocation advisory warning suppression) -> `1.197-beta`
(Phase 8.2 secret handling and sensitive-memory qualification) ->
`1.202-beta` (Phase 8.3 capability security).

## Phase summary

| Phase | Scope | Status |
|---|---|---|
| 0 | Codebase recon and audit of existing integer/verification/compiler strata | Complete; findings recorded in `reports/nve-1.159-beta.md` and `docs/nve/ARCHITECTURE.md` |
| 1 | Formal semantics, strict `verify { require ...; assert ...; }` syntax and sema | Complete for strict static subset; unsupported later-phase forms were rejected in Phase 1, with `runtime`/`hybrid` modes added by Phase 7 |
| 2 | Verification IR preserved through AST -> TIR -> MLIR -> LLVM with integrity checks | Complete; manifest is `NVE-MANIFEST-V5` in `1.189-beta` (`NVE-MANIFEST-V4` in Phase 7) with contract metadata, the `reject` obligation kind, `RuntimeEnforced` proof state, eight memory obligation kinds and `static_bound` |
| 3 | Conservative static verification engine and structured diagnostics | Complete for supported subset; documented limitations remain |
| 4 | Contracts, `old()`, scoped/loop/object-state invariants, mutation-aware postconditions, call-site precondition discharge, compositional summaries | Complete for the supported static subset; unsupported forms fail closed |
| 5 | Rejection engine: `verify { reject P; }`, standalone `reject { forbid P; }`, fail-closed negative proofs, `forbidden_state` diagnostics, trust/summary/refinement integration | Complete for the strict static subset; conditional and operation-form rejection remain rejected with `NRQ2022`; runtime/hybrid rejection blocks are added by Phase 7; unsupported forms fail closed |
| Maintenance | `1.175-beta` compiler-correctness fixes: keep `VerifyObligation` markers for verify clauses after terminators; preserve generated link symbols for closures in non-root modules | Complete; TIR no longer drops vacuous obligations or double-qualifies closure symbols, covered by `nve_verify_unreachable_clauses`/`_o2` and closure fixtures |
| 6 | Provenance and taint engine: origins, contexts, propagation, context-specific sanitizers, sensitive sinks, interprocedural summaries, FFI/external handling, SQL protection | Implemented for the reviewed catalog and standard-library APIs; compile-time only and manifest/TIR-integrity preserving. Since `1.193-beta`, modeled flows are advisory security warnings by default (`NRQ4100`-`NRQ4110` since `1.197-beta`) and `NRQ3060` errors only under `--nve-policy=enforce` or manifest `[nve] policy = "enforce"` |
| 6.1 | Standard-library sink coverage closure: URL destination/path/query components, HTTP/TLS/socket destinations, JSON/TOML/archive/compression deserialization sources, process argv versus program, filesystem stream reads, GPU shader dynamic code, URL sanitizers, pointer/borrow sink mutation | Implemented for real APIs in `1.181-beta`. Contexts with no standard-library API (HTML/JS rendering, executable-object deserialization, authentication/credentials) are explicitly documented as unsupported rather than given fake sinks; runtime taint tracking remains not implemented |
| 7 | Runtime enforcement engine: `verify runtime`/`verify hybrid` and `reject runtime`/`reject hybrid` clause-point guards; static elimination; manifest V4; runtime policy/trust/capability/provenance allow-lists, guard budget/deadline; `lib/std/nve.nrqba` helpers | Implemented for `require`, `assert` and `reject`/`forbid` only. In `1.193-beta`, explicit runtime rejection clauses emit only the fixed non-fatal `NRQ_NVE: Operation rejected.` event and return safely; runtime `require`/`assert` guards keep deterministic `NRQ3061` fatal enforcement (exit 70). Runtime/hybrid `ensure`/`invariant`, `assume`, conditional/operation-form rejection and runtime taint tracking remain rejected/absent; guards are clause-point predicates, not atomic transactions |
| 8.1 | Memory-safety integration with HMMM/CDMM ownership: `nve::MemorySafetyVerifier`, eight memory obligation kinds, manifest V5, TIR-bound nullability/static-bounds runtime guards | Implemented for the NVE-enabled subset (NVE unit suite 111 tests; 17 `nve_memory_*` fixtures; Windows x64 RelWithDebInfo and Release-qualified). Contradicted/unproven/unsupported memory obligations fail compilation except runtime-eligible unproven nullability and bounded index in runtime/hybrid mode; no universal memory-safety/erasure/termination/liveness claim |
| 1.193 | Compiler-only opt-in policy (`advisory` default / `enforce`), `--nve-policy` and root manifest `[nve] policy`, dedicated security warning catalog `NRQ4100`-`NRQ4109` with exact AI-agent directive and limits, structured JSON fields, fixed non-fatal runtime rejection event, deserialization sink-context completion, NCA/Altair integration contracts | Implemented and documented in `docs/nve/OPT_IN_POLICY.md`, `docs/nca/INTEGRATION.md`, `docs/altair/INTEGRATION.md` and `reports/nve-1.193-beta.md`. No source-level unchecked scope exists; NCA and Altair implementations themselves remain separate repository work |
| 1.195 | Per-invocation `--ignore-warnings` human warning presentation suppression for `build`, `run`, `check` and `test`; no analysis, warning-recording, JSON, error, enforcement or persistence change | Implemented and documented in `docs/nve/WARNING_SUPPRESSION.md`, `docs/nve/OPT_IN_POLICY.md`, `docs/compiler/cli.md` and `reports/nve-1.195-beta.md`; covered by CLI/renderer unit tests and `ignore_warnings` integration fixtures |
| 8.2 | Secret handling: `lib/std/secret.nrqba` (`classify<T>`, `declassify<T>`, `require_public<T>`, `redact`), `Origin::Secret`, `Context::SecretDisclosure`, deep aggregate/container/alias propagation, reviewed disclosure boundaries, `NRQ4110` advisory (`NRQ3060` under enforce), policy-independent `NRQ3062` guarantee, and qualification of existing `memory.secure_allocate`/`secure_zero`/`secure_release` lifecycle and optimized zeroization survival | Implemented and documented in `docs/nve/SECRET_HANDLING_DESIGN.md`, `docs/nve/SEMANTICS.md` section 15 and `reports/nve-1.197-beta.md`; 32 `nve_secret_*` fixtures (27 positive, 5 negative) pass. Compile-time only: no keyword, runtime metadata/guard, encryption or universal erasure; Linux deferred |
| 8.3 | Capability security: opt-in `@capability` module ceilings, `@requires` function/method requirements, reviewed operation catalog, compile-time `Capability` tokens (`acquire`/`use`/`attenuate`/`revoke`) with delegation, attenuation, revocation and propagation through parameters/returns/aggregates/containers/closures/generics/cross-module calls, conservative FFI/indirect calls, `NRQ4111` advisory / `NRQ3063` enforce | Implemented and documented in `docs/nve/CAPABILITY_SECURITY_DESIGN.md`, `docs/nve/SEMANTICS.md` section 16 and `reports/nve-1.202-beta.md`; 6 `NveCapability` unit tests and 37 `nve_capability_*` fixtures (11 positive, 26 negative) pass. Compile-time only: no keyword, runtime metadata/guard, sandbox or universal security claim; Linux deferred |
| S3 | Secret ownership, lifecycle and secure memory completion: explicit `secret.acquire`/`zero`/`release`/`duplicate` wrappers, `owned secure`/`borrow [mut] secure` resource domains, `NRQ3075`/`NRQ3076` lifecycle/boundary diagnostics, validated Windows/Linux-mirrored secure allocation/zero/release runtime checks, optimized/LTO zeroization retention | Implemented on Windows x86_64 only and documented in `docs/nve/SECRET_HANDLING_DESIGN.md` section 10, `docs/nve/SEMANTICS.md` and `reports/nve-1.242-beta.md`; 85 `nve_secret_*` fixtures (45 positive, 40 negative), focused filter 124/124, `AllocatorTest` 74/74 and `SymbolTableTest` 4/4 pass. Includes S3 gap-review fixes for full-count-only provenance clear, recursive secure-source facts, pointee-only reset/invalidate, validated `memory.secure_duplicate`/`secret.duplicate`, and descendant-aware released secure-field aggregate checks. No parallel ownership or allocator system; no universal erasure, encryption, constant-time execution or runtime taint tracking; Linux runtime source mirrored but unqualified |
| 8.4+ | Resources/`budget`/`deadline`/`tmr<T>`, full resource lifetime accounting, proof certificates | Original Phase 8.4 design (`1.207-beta`) is retained as historical. S9 (`1.279-beta`) adds runtime resilience, deadline/supervision/admission/queue/recovery/authority APIs and `tmr<T>` state/category/cancel/error extensions only; full resource lifetime accounting and proof certificates remain not implemented as documented in `docs/nve/MEMORY_SAFETY_INTEGRATION.md`, `docs/nve/ARCHITECTURE.md` and `docs/nve/RESOURCE_GUARANTEES_DESIGN.md` |

## What is implemented

### Frontend and semantics

- `VerifyStmt`/`VerifyClause` AST nodes (kinds `require`, `assert`, `ensure`,
  `invariant`, `reject`, with standalone-reject flag for
  `reject { forbid ...; }`) plus `OldExpr`/`ResultExpr`; parser `parse_verify`
  accepts the five verify clause kinds with `;` and `parse_reject` accepts a
  standalone `reject { forbid ...; }` block, rejecting empty/malformed forms
  (`NRQ2021`).
- Mode parsing (`1.185-beta`): `verify runtime|hybrid { ... }` and
  `reject runtime|hybrid { forbid ...; }` are accepted for runtime guard
  clauses. Unsupported combinations (`ensure`/`invariant` in runtime/hybrid,
  `assume`, conditional `reject/forbid ... if|when`, operation-form `reject`,
  bare runtime/hybrid rejection without a block, `forbid` inside `verify`) are
  rejected with `NRQ2022` as a single diagnostic with balanced block skipping.
- Contextual `verify` and `reject` keywords (usable as identifiers).
- `check_verify`: `bool` condition check including reject/forbid, rejects
  comptime and async contexts (`NRQ3049`), rejects nested/loop `ensure`,
  classifies `invariant` as object-state (`self` method body), loop (direct
  loop body) or scoped (nested block), rejects function-scope `invariant`
  without `self`, enforces reject/forbid placement like local
  `require`/`assert`, and enforces `old()`/`result` placement and operand
  restrictions (`NRQ3049`) including their invalidity in reject clauses.
- `AstPrinter` and comptime/generic-instantiation paths handle `VerifyStmt` and
  the new contract expressions.

### Verification IR and pipeline

- `compiler/include/nirqoba/NVE/VerificationIR.h` and
  `compiler/lib/NVE/VerificationIR.cpp`: obligation/function records, five proof
  states (including `RuntimeEnforced`), five original obligation kinds plus
  eight Phase 8.1 memory obligation kinds (`MemoryNullability`,
  `MemoryBounds`, `MemoryLifetime`, `MemoryOwnership`, `MemoryAliasing`,
  `MemoryInitialization`, `MemoryDeallocation`, `MemoryPermission`), three
  trust classifications, summary counting, FNV-1a 64-bit digest, percent-encoded
  canonical manifest (`NVE-MANIFEST-V5` in `1.189-beta`: 25 fields, appending
  the eight memory kinds and `static_bound` after the 24-field
  `NVE-MANIFEST-V4` record including `contract_id`, `contract_scope` and
  trust), decoder and manifest comparison.
- TIR: `OpKind::VerifyObligation`, function verification table,
  `tir::Builder` emission with contract metadata, `tir::Printing` inspection
  comments, `tir::Verifier` table/marker/source/contract consistency checks
  (`NRQ3053`), including metadata-only markers for verification statements
  skipped after terminators in `1.175-beta`. Non-root-module closure/thunk
  declarations keep their generated module-prefixed link symbol so lowering
  does not qualify them twice and break obligation pairing.
- `TirToMlir`: per-function `nirqoba.nve_obligations`, always-present module
  `nirqoba.nve_manifest`, no runtime code for static obligations. Runtime
  guard calls lower through the ordinary call path with the `nrq_nve_guard`
  runtime attribute policy.
- `LLVMEmitter`: LLVM named metadata `nirqoba.nve`; runtime guard calls remain
  side-effecting non-`willreturn` calls in LLVM IR.
- `CompilationPipeline`: expected manifest derived from Sema/verification
  results and checked at TIR lowering, MLIR translation, MLIR optimization,
  MLIR lowering, LLVM translation and LLVM optimization/LTO; verbose `nve:`
  summary.

### Static engine

- `compiler/include/nirqoba/NVE/IntegerDomain.h` /
  `compiler/lib/NVE/IntegerDomain.cpp`: portable interval domain for signed and
  unsigned integers (8-64 bits and type bounds), exact arithmetic with
  overflow/underflow/division-by-zero detection, bitwise/shift handling, casts,
  comparisons, three-valued booleans.
- `compiler/include/nirqoba/NVE/StaticVerifier.h` /
  `compiler/lib/NVE/StaticVerifier.cpp`: abstract interpreter over typed AST;
  per-variable ranges/truth/nullability/literal lengths plus path-indexed state
  for struct/`self` fields and fixed-array constant indices; unsupported state;
  assignments/mutation; branches/else refinement/merge; loops with conservative
  widening; early returns; unreachable paths; structured diagnostics
  `NRQ3050`-`NRQ3052`.
- **Preconditions:** function-scope `require` is checked at its declaration
  point; a contradicted requirement fails (`NRQ3051`). An unproven entry
  precondition is recorded as `Unproven` with trust `Assumed`
  (`assumed_precondition`, rule `precondition_assumed`) and becomes a body fact.
  Direct non-method call sites discharge callee function-scope preconditions and
  record `call-site` obligations sharing the callee `contract_id`; repeated
  obligations are deduplicated. Preconditions over callee-local bindings are
  internal and are not call-site contracts. Preconditions are cached per
  declaration. Method/receiver and indirect calls are not discharged at call
  sites; their callee clauses stay recorded as `Assumed`.
- **Postconditions and return guarantees:** `ensure` is deferred and checked at
  every applicable successful return path with `result` bound to that path's
  returned expression. Early/multiple returns, branches (merged states) and
  mutations are all reflected; a postcondition is proven only when every
  applicable return path proves it. Non-returning/failure paths are not
  postcondition return points.
- **`old()`:** a shallow snapshot of the abstract entry state backs
  `old(variable)`, `old(field)` and `old(fixed_array[constant])` without copying
  runtime objects; entry preconditions/object invariants refine the snapshot.
  Nested `old()`, `result` inside `old()`, and non-trackable operands are
  rejected.
- **Invariants:** loop invariants are proven at base, preservation
  (including `continue`), `break` and exit; scoped invariants at declaration,
  normal exit and abrupt exits; object-state invariants (methods with `self`)
  are assumed at entry and proven at every successful return. Unproven
  invariants fail (`NRQ3050`).
- **Mutation, aliasing, external calls:** writes update tracked paths; writes
  through pointers invalidate address-taken facts (`mutation_invalidated`);
  pointer/mutable-reference field access in contracts is unsupported; mutable
  references left untouched are not invalidated; external/impure calls in
  contract paths are unsupported. Overflow in contract expressions is reported
  as `overflow`.
- **Compositional summaries:** pure scalar user-function summaries are keyed by
  symbol and argument ranges, validated by definition/dependency fingerprints,
  and invalidated (with dependents) when an implementation or contract changes.
  A summary is unusable when any contract/invariant is not proven on every
  path, and a summary containing reject clauses is usable only when every
  reject clause is `Proven`; call sites do not rely on an unusable summary.
  Summary results carry return ranges, established contract facts and failure
  reasons.
- **Rejection engine (Phase 5):** `verify { reject P; }` and
  `reject { forbid P; }` require `P` (type `bool`) to be **provably false** at
  the clause point. Predicate false -> `Proven`, state refined with `P=false`,
  zero runtime code; predicate true -> `Contradicted` category
  `forbidden_state` and `NRQ3051`; unknown -> `Unproven` (`NRQ3050`);
  unmodelable/impure/external -> `Unsupported` (`NRQ3052`) preserving the
  underlying category. Reject clauses use the existing abstract interpreter,
  ranges, branch refinement, early returns, loops, mutation/alias
  invalidation, contracts and summaries; unreachable reject clauses are
  vacuous `Proven` (`reachable=false`); accepted proofs depending on assumed
  preconditions inherit trust `Assumed`; reject clauses never receive the
  top-level `require` assumption exemption. Diagnostics use
  `reject obligation '...'` wording and guidance.
- **Overhead controls:** functions without clauses skip contract collection,
  scope frames, deferred contract state and entry snapshots; precondition
  results are cached; summaries are reused across call sites; `old()` uses an
  abstract snapshot rather than an object copy.
- `Diagnostics/Diagnostic.h`: compile-time codes `NRQ2021`, `NRQ2022`,
  `NRQ3049`-`NRQ3053` (including `NRQ3051` category `forbidden_state` for
  rejected forbidden states); runtime guard failures use `NRQ3061` rendered in
  release diagnostics. `--verbose` summary reports
  `obligations= proven= contradicted= unproven= unsupported= runtime_enforced= verified_functions=`.

### Provenance and taint engine (Phase 6, `1.178-beta`; Phase 6.1 `1.181-beta`)

- **Public model** (`compiler/include/nirqoba/NVE/Provenance.h`): origin
  masks (constant, user/network/filesystem/database/environment/external
  library/FFI/secret/serialized/process-output/unknown), 16 sink/render
  contexts (including `NetworkPath`), `TrustFormula`, per-context
  `Requirement`, `ClosureBinding`/`ClosureInfo`, `Provenance`,
  `SinkObligation`, `FunctionSummary`, pimpl `ProvenanceEngine` and
  measurement counters (`functions_analyzed`, `summaries_computed`,
  `summary_cache_hits`, `violations_reported`, `diagnostics_checked`,
  `memory_entries`, `elapsed_milliseconds`).
- **Analysis** (`compiler/lib/NVE/Provenance.cpp`): requirement/trust
  algebra, provenance join, reviewed standard-library/DB/FFI catalog,
  flow-sensitive state with deterministic slots and pointees, assignments,
  expressions, strings/arithmetic/conversions, fields, containers/builders,
  pointer/reference aliasing, closure captures and escaping closures,
  branches/joins, loops (muted fixed point capped at 24 then final pass),
  early returns/goto conservative join, `attempt` inline/grouped handlers,
  `defer` execution at scope exit in reverse order, memory-index checks,
  cross-module/package calls, summaries with per-declaration cache and
  recursion guard (uncached conservative summary), library/external/generic
  template/no-body conservative handling, FFI return/out-parameter/pointer
  writes, and closure shape summary refresh.
- **Phase 6.1 standard-library closure** (`1.181-beta`):
  - **URL/network components:** `url.from_parts` checks scheme/host/port as
    `NetworkDestination`, path as `NetworkPath` and query as `NetworkQuery`;
    `http.get`/`post_text`/`request_create`/`send`/`open*`/`upload_file`,
    TLS `connect*`, TCP/UDP connect/bind/send-to and `net.resolve*` check real
    destination host/port arguments. `http.send(&request)` and other
    pointer/borrow sink arguments join pointee fields and target-storage
    provenance, so mutating `request.target.host` is detected. `http.send`,
    `http.open*` and stream opens are also `NetworkInput` sources.
  - **Dynamic URL parameters:** `http.Request_add_query` remains a documented
    safe encoding boundary because it percent-encodes both name and value. New
    reviewed `sanitize.url_query_value` (`NetworkQuery`) and
    `sanitize.url_path_segment` (`NetworkPath`) sanitizers encode real
    component-specific character sets and do not cross contexts.
  - **Deserialization sources:** JSON parse/stringify helpers, TOML
    parse/load/serializers, archive open/list/reader APIs, compression
    inflate/gzip decoders and SPIR-V/shader-file loaders produce
    `SerializedData`. Free serializers preserve pointee provenance. Archive,
    compression, hash and GPU file APIs check filesystem paths.
  - **Dynamic code and process:** `gpu_shader.compile_glsl_file` and
    `compile_glsl_to_module` are real, catalogued `DynamicCode` sinks (source
    path/entry) producing `ProcessOutput`; `process.Command_arg`/`args` are
    ordinary argv data because the runtime invokes directly without a shell,
    while `process.Command_new` remains the `ProcessProgram` sink and
    `process.Command_run` is a `ProcessOutput` source.
  - **Filesystem/GPU:** `fs.File_read_chunk` is a `FilesystemInput` source and
    `fs.File_open_existing` is a path sink; GPU shader/cache write/load paths
    and hash file paths are filesystem sinks; `is_library_decl` recognizes any
    `/lib/` segment so shipped modules such as `lib/gpu` are catalogued.
  - **Full-suite precision fixes:** compile-time (`comptime`) functions are
    excluded from runtime provenance roots and conservative summaries (they
    have no runtime frame and carry compile-time values), and FFI calls taint
    only explicit `out`/address/pointer arguments rather than every plain value
    lvalue passed to an extern (for example an owned string passed to a C
    `ptr byte` input path). These fixed real false positives in
    `positive/comptime_cross_module` and
    `positive/qa_large_file_text_read_windows` without weakening FFI output or
    memory-index checks.
  - **Sanitizers** (`lib/std/sanitize.nrqba`): eight real implementations:
    `html_text`, `html_attribute`, `js_string`, `sql_identifier`,
    `path_segment`, `shell_argument`, `url_query_value` and
    `url_path_segment`, each registered for exactly one context. Arbitrary
    user functions, transforms, validation (`text_codec.valid_utf8`),
    normalization and encoders (`url.percent_encode*`, `text_codec.sanitize_utf8`)
    never grant sanitizer guarantees; transforms invalidate earlier guarantees
    unless the input was trusted.
- **SQL protection**: existing SQLite APIs only. `Database_exec` and
  `Database_prepare` are `SqlSyntax | SqlIdentifier` sinks;
  `Statement_bind_*` is constant/safe so legitimate bound values pass;
  `Statement_col_*` produces `DatabaseResult`; `sanitize.sql_identifier`
  satisfies only identifier context; concatenated/query-text SQL fails.
  No new database driver or runtime was added.
- **Diagnostics** (`Diagnostic.h`, `DiagnosticRenderer.cpp`): under the default
  advisory policy (`1.193-beta`), confirmed modeled violations are
  `NRQ4100`-`NRQ4110` security warnings with operation-specific explanation,
  recommendation, limits and AI-agent directive, deduplicated by
  location/sink/context; under `--nve-policy=enforce` or manifest
  `[nve] policy = "enforce"`, they remain `NRQ3060` `kProvenanceViolation`
  compile errors with source, transformation trace, sink and missing context
  sanitizer guarantee. `NIRQOBA_PROVENANCE_STATS=1` emits one compile-time
  stderr stats line.
- **Integration** (`TypeChecker.cpp`, `compiler/CMakeLists.txt`): runs
  after `nve::StaticVerifier` inside `run_static_verification`; adds no
  traits, TIR obligations, manifest entries or runtime passes. Then-existing
  `NRQ3053`/`NVE-MANIFEST-V4` integrity checks and Phase 5 proofs/rejections
  are unchanged.

### Runtime enforcement engine (Phase 7, `1.185-beta`)

- **Modes and static elimination:** `verify runtime`/`verify hybrid` accept
  `require`, `assert` and `reject`; `reject runtime`/`reject hybrid` accept
  `forbid`. `ensure`, `invariant`, `assume`, conditional/operation-form
  rejection and `forbid` inside `verify` remain rejected (`NRQ2022`).
  Both runtime and hybrid still run the static engine: `Proven` emits no guard
  (static elimination), `Contradicted` fails compilation with `NRQ3051`,
  `Unproven`/`Unsupported` becomes `RuntimeEnforced`. An accepted/guarded
  clause refines later static checks so subsequent clauses can be proven and
  eliminated. Runtime `require` is not an assumed entry precondition and does
  not create call-site contracts.
- **Guard lowering:** for a `RuntimeEnforced` `require`/`assert` clause,
  `compiler/lib/TIR/Builder.cpp` evaluates the condition exactly once and emits
  `call nrq_nve_guard(passed, metadata, obligation_id, predicate_category)` at
  the clause point. Metadata carries static `kind`, original `condition` text,
  `location`, `function` and control-flow `context`; obligation id is the
  stable `nve-...` identity. No runtime operand values or secrets are passed.
  `compiler/include/nirqoba/Lowering/RuntimeAttributes.h` marks the guard
  side-effecting (`OtherReadWriteArgRead`), `nounwind`, non-`willreturn`, with
  `nocapture` on metadata/id/category arguments, so optimization and LTO keep
  the call even when the predicate folds. For a `RuntimeEnforced` `reject`
  clause (including `reject runtime`/`reject hybrid { forbid ...; }`),
  `1.193-beta` emits `call nve.reject_guard(negated_condition)`, branches to a
  safe return path that ends borrows, discharges deferred cleanups and returns
  zero/void, and lowers to the side-effecting `nrq_nve_reject_guard(i32)` ABI.
  It never passes metadata, never calls the fatal `nrq_nve_guard`, and lets
  the allowed path continue after a labelled join.
- **Runtime policy snapshot:** `runtime/include/nirqoba/runtime/nve.h` and
  `runtime/src/nve_runtime.cpp` read configuration once on the first NVE call
  under `std::call_once` and keep it immutable. Named allow-lists
  `NIRQOBA_NVE_CAPABILITIES`, `NIRQOBA_NVE_POLICIES`,
  `NIRQOBA_NVE_TRUST_BOUNDARIES` and `NIRQOBA_NVE_PROVENANCE` are trimmed
  comma-separated exact whole-name matches; missing lists are empty and named
  checks deny. `NIRQOBA_NVE_MAX_GUARDS` and `NIRQOBA_NVE_DEADLINE_MS` are
  non-negative integers; absent means no limit, malformed/empty latches
  `enforcement_error`. `provenance(label)` is an allow-list predicate, not
  runtime taint tracking.
- **Evaluation order, resources and failure:** guard evaluation first checks
  configuration error, then increments the process-wide atomic guard counter
  and checks the budget, then checks the monotonic deadline started at the
  first NVE call, then checks the predicate. Configuration/resource failures
  override predicate category while preserving clause metadata and obligation
  identity (`resource_limit` for budget/deadline, `enforcement_error` for
  invalid configuration). A failing `require`/`assert` guard prints one
  deterministic `NVE runtime violation: code=NRQ3061 ...` line and terminates
  through `nrq_runtime_fatal` with exit code 70; no user cleanup/`Drop` runs.
  The budget counts every `nrq_nve_guard` call including failing calls, not
  statically eliminated clauses, helper calls or explicit non-fatal
  `nrq_nve_reject_guard` checks. The budget/deadline checks do not apply to
  reject events: a false forbidden predicate emits only the fixed
  `NRQ_NVE: Operation rejected.` line, returns zero to the caller's safe
  rejection path, and does not terminate or consume a guard.
- **Standard-library helpers:** `lib/std/nve.nrqba` exposes `capability(name)`,
  `policy(name)`, `trust_boundary(name)`, `provenance(name)`,
  `deadline_ok()`, `guard_budget_ok()`, `remaining_guards()` and
  `remaining_ms()`. With no limit, ok helpers return true and remaining
  helpers return `-1`; invalid or exhausted state returns false/`0`.
- **Manifest and durability:** `NVE-MANIFEST-V4` records the
  `RuntimeEnforced` proof state (24-field layout unchanged) and is compared at
  all six pipeline points; guard calls and metadata survive TIR/MLIR/LLVM
  optimization. `TirToMlir`/LLVM lowering preserve the guard calls and
  manifest.
- **Benchmarks:** `benchmarks/nve/run_runtime_benchmark.py` and
  `benchmarks/nve/results-runtime-1.185-beta.json` measure unverified,
  statically proven and dynamically guarded paths by counting optimized-IR
  `call void @nrq_nve_guard(` sites: 0/0, 0/0 and 1/1 respectively (1,000,000
  iterations, median of 7 runs, `-O2`, Windows AMD64). Dynamically guarded
  run median is 1.3808x unverified; statically proven is 0.9620x with no guard
  overhead beyond metadata comparison. See `reports/nve-1.185-beta.md` for raw
  numbers and methodology.
- **Limitations:** runtime guards are clause-point predicates, not atomic
  operation transactions; a check-use race remains possible. Runtime/hybrid
  `ensure`/`invariant`, `assume`, conditional/operation-form rejection,
  runtime taint tracking, proof certificates and all Phase 8 memory/secret/
  effect/`budget`/`deadline`/`tmr<T>` integration are absent. No universal
  memory-safety, erasure, termination or liveness claim is made.

### Memory safety verifier (Phase 8.1, `1.189-beta`)

- **Ownership integration.** `compiler/include/nirqoba/NVE/MemorySafety.h` and
  `compiler/lib/NVE/MemorySafety.cpp` implement `nve::MemorySafetyVerifier`.
  It is invoked from `TypeChecker::run_static_verification` after
  `StaticVerifier` and `ProvenanceEngine`, only when no earlier diagnostic
  failed, and analyses only functions that already have a `FunctionVerification`
  record (functions carrying a verify clause). Ordinary programs without verify
  blocks are not analysed and receive no new obligations, metadata or
  diagnostics. The analyzer reuses existing HMMM/CDMM ownership, borrow,
  lifetime and allocation-family state; it adds no competing ownership model,
  allocator or per-object runtime metadata.
- **Obligation kinds and V5 manifest.** `NVE-MANIFEST-V5` appends eight
  memory obligation kinds (`memory_nullability`, `memory_bounds`,
  `memory_lifetime`, `memory_ownership`, `memory_aliasing`,
  `memory_initialization`, `memory_deallocation`, `memory_permission`) and a
  `static_bound` field after the V4 24-field record (25 fields total, previous
  field positions preserved). Memory obligations use `contract_scope="memory"`,
  `trust=Verified`, a stable `contract_id` `nve-<fnv1a64>`, contexts
  `entry`/`/if-then`/`/if-else`/`/while-body`/`/for-body`, and
  `static_bound` (`-1` when unknown). Duplicate emissions for the same kind,
  location and source merge with the worst proof state and maximum bound.
- **Proof states and failure.** `Proven` emits no guard; `Contradicted` fails
  compilation with `NRQ3051`; `Unproven` fails with `NRQ3050`; `Unsupported`
  fails with `NRQ3052`. Only unproven `memory_nullability` (guard
  `pointer != null`, category `null_dereference`) and unproven
  `memory_bounds` with `static_bound >= 0` (guard `index >= 0 && index <
  static_bound`, category `out_of_bounds`) become `RuntimeEnforced`, and only
  in `verify runtime`/`verify hybrid` functions. Static `verify` rejects even
  those with `NRQ3050`. Every other unproven, contradicted or unsupported
  memory obligation is a compile-time error; unknown aliasing, lifetime, bounds
  and permission are never treated as safe.
- **Coverage.** Flow-sensitive intraprocedural analysis over the typed AST
  covering nullability, fixed-array and known-capacity allocation bounds,
  lifetime/liveness and escaping pointers, aliasing via address-of, aggregate
  field initialization, writability/permissions, allocation-family release
  matching and double release, ownership moves, verified-call
  `return_borrow_parameter` summaries, conditional expressions, early returns,
  nested scopes and conservative loops. External/unverified or indirect calls
  with pointer arguments and pointer-capturing closures are `Unsupported`;
  unsupported statements (destructuring, `switch`, `match`, `goto`,
  `fallback`, `resolve`, `task_scope`, stream loops, `timeout`) are rejected
  when they carry memory operations and havoc pointer state. Sema still runs
  first and keeps rejecting classic tracked-binding, borrow-flow and
  simple-nullable-deref errors so its diagnostics are never masked.
- **Runtime guard binding.** TIR Builder emits one `VerifyObligation` marker
  per memory obligation and binds each `RuntimeEnforced` obligation to hooks at
  dereference read/write, index read/write and pointer-base member read/write.
  The guard condition uses the same lowered pointer/index value as the protected
  operation (no duplicate evaluation, no check-use gap for that operation),
  conjoins bounds checks with `tir.binary.bitwise_and`, and calls
  `@nve.runtime_guard` lowering to the existing `nrq_nve_guard(i32, ptr, ptr,
  ptr)` ABI (`NRQ3061`, exit 70, no user cleanup). An unbound
  `RuntimeEnforced` memory obligation is an internal compile error, never a
  silently dropped guard; statically proven paths emit no guard call.
- **Diagnostics and benchmark.** `NIRQOBA_MEMORY_STATS=1` prints
  `NVE-MEMORY-STATS functions=<n> obligations=<n> runtime_enforced=<n> elapsed_ms=<ms>`
  to stderr. `benchmarks/nve/run_memory_benchmark.py` and
  `results-memory-1.189-beta.json` measure unverified, statically proven and
  runtime-guarded paths on Windows x64 `-O2` (1,000,000 iterations, median of
  7): proven 0 guard calls / 0-byte executable delta / run ratio 0.8823;
  runtime-guarded 1 guard call / +7,168 bytes / run ratio 1.3264.

### Opt-in NVE policy and security advisories (1.193-beta)

- **Compiler-only policy** (`compiler/include/nirqoba/NVE/Policy.h`,
  `compiler/lib/NVE/Policy.cpp`): `NvePolicyMode` (`Advisory`, `Enforce`) and
  `NvePolicySource` (`Default`, `Manifest`, `CommandLine`), default
  `advisory`, with strict ASCII case-insensitive mode parsing for
  `advisory`/`enforce`. The policy applies only to modeled provenance
  findings; it adds no source annotation, runtime guard or manifest version
  change and never weakens explicit `verify`/`reject` clauses.
- **Flags and manifest precedence** (`compiler/include/nirqoba/CLI/CommandLine.h`,
  `compiler/lib/CLI/Driver.cpp`, `compiler/lib/Project/Manifest.cpp`):
  `--nve-policy=<mode>` and `--nve-policy <mode>` override the root project
  manifest `[nve] policy = "advisory"|"enforce"`, which overrides the default.
  Invalid CLI values exit 2 (`NRQ5002`: `invalid NVE policy '<x>'; expected
  advisory or enforce`); a missing value reports `missing mode after
  '--nve-policy'`; invalid manifest values fail with `NRQ5011`. Warning
  filters (`--no-warnings`, `--warnings`) remain output-only and never
  suppress enforced errors or explicit NVE failures.
- **Policy report line** (`compiler/lib/Driver/CompilationPipeline.cpp`): after
  a successful compilation, stderr prints
  `nve-policy: mode=<advisory|enforce> source=<default|manifest|command-line>
  security_warnings=<n> verified_functions=<n> runtime_enforced=<n>` when the
  policy is non-default, `--verbose` is set, or a security warning was
  emitted. It is omitted from JSON diagnostics and not printed when enforce
  compilation fails. Clean default builds stay quiet.
- **Security warning catalog** (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`,
  `compiler/lib/Diagnostics/DiagnosticEngine.cpp`): `NRQ4100` generic,
  `NRQ4101` SQL/database, `NRQ4102` shell/process, `NRQ4103`
  network/protocol, `NRQ4104` deserialization/untrusted parsing, `NRQ4105`
  filesystem path, `NRQ4106` FFI/unsafe memory, `NRQ4107`
  secrets/sensitive flows, `NRQ4108` auth boundary, `NRQ4109` resource
  exhaustion/concurrency. All are High-level warnings in category
  `security`, excluded from the interactive High-warning confirmation count
  but filterable by warning flags; they are never errors.
- **Advisory content and classification** (`compiler/lib/NVE/Provenance.cpp`):
  `classify_security_advisory` maps a modeled flow to one operation family in
  the order secret-origin, SQL, process/shell, network, deserialization,
  filesystem, auth boundary, resource, unsafe memory index/FFI, generic. Each
  warning starts with `Security warning: NVE protection recommended`, names
  the operation and modeled flow, explains the risk, and includes a
  recommendation, a concrete suggestion where practical, the operation-specific
  coverage limit, the limits disclosure and the exact AI-agent directive.
  Advisory text states that the warning is compile-time only and adds no
  runtime guard or semantic change. No source is edited automatically.
- **Structured rendering** (`compiler/lib/Diagnostics/DiagnosticRenderer.cpp`):
  `Diagnostic` gains `category`, `ai_agent_directive` and `limits`; human
  output appends `= limits:` and `= ai-agent:` lines (debug style too), JSON
  always emits `severity`, `code`, `file`, `line`, `column`, `message`,
  `help`, `suggestion`, `category`, `ai_agent_directive`, `limits` in that
  order. ANSI styling is opt-in for interactive stderr only (orange header
  `38;5;208`, bold-red directive); plain capture, JSON and `NO_COLOR` stay
  unstyled.
- **Deserialization sink-context completion:** shipped parser/decoder entry
  points now attach `Context::Deserialization` to their untrusted input
  argument: `json.parse`, `json.parse_with_depth`, `tomlsupport.parse`,
  `tomlsupport.parse_with_depth`, `archive.open_archive_bytes`,
  `archive.list_archive_bytes`, `archive.ArchiveReader_from_bytes`,
  `archive.ArchiveReader_create`, `compression.inflate`,
  `compression.inflate_with_limit`, `compression.gzip_decompress`,
  `compression.gzip_decompress_with_limit`,
  `gpu_shader.parse_spirv_words` and `gpu_shader.parse_spirv_bytes`.
  Untrusted bytes reaching these APIs now produce `NRQ4104` advisories (or
  `NRQ3060` under enforce) before downstream sinks.
- **Fixed runtime rejection event** (`runtime/include/nirqoba/runtime/nve.h`,
  `runtime/src/nve_runtime.cpp`,
  `compiler/include/nirqoba/Lowering/RuntimeAttributes.h`,
  `compiler/lib/Lowering/TirToMlir.cpp`): explicit runtime-enforced
  `reject`/`forbid` clauses call `nrq_nve_reject_guard(allowed)`. When the
  forbidden predicate is true it emits exactly `NRQ_NVE: Operation rejected.\n`
  (stderr write loop on POSIX; on Windows stderr via `WriteFile`+`Flush`
  with `OutputDebugStringA` only when no stderr handle exists), returns 0 and
  does not terminate. TIR lowering branches to a safe return that ends borrows,
  runs deferred cleanup and returns zero/void; later statements never execute
  and no metadata is emitted. The entry point is marked side-effecting,
  `nounwind` and `willreturn` (safe-return contract) and does not consume
  guard budget. `require`/`assert` keep fatal `nrq_nve_guard`/`NRQ3061`
  exit 70. Compile-time rejection remains a compiler diagnostic.
- **Coverage gaps documented, not hidden:** `NRQ4108` has no shipped
  authentication sink (cataloged and unit-tested, no active fixture flow);
  `NRQ4109` attaches only to modeled sleep APIs; secret detection is
  name-based for environment lookups; arbitrary loops/allocations/concurrency,
  native FFI internals and dynamic taint tracking remain unmodeled. Phase 8.2
  (`1.197-beta`) adds compile-time secret handling and qualification of the
  existing secure-allocation/zeroization API, but not automatic erasure,
  encryption, constant-time execution, capabilities/effects or proof
  certificates; no universal erasure or complete leakage-prevention claim is
  made.
- **NCA/Altair foundation:** integration contracts are recorded in
  `docs/nca/INTEGRATION.md` and `docs/altair/INTEGRATION.md`. Both tools are
  external repositories; this milestone does not claim their implementations
  are complete. There is no source-level `unchecked` scope; ordinary code is
  accepted without NVE annotations and does not receive runtime instrumentation.

### Secret handling (Phase 8.2, `1.197-beta`)

- **Opt-in API** (`lib/std/secret.nrqba`): `secret.classify<T>(value)` and
  `secret.declassify<T>(value)` are runtime identity functions; `secret.redact`
  builds the constant `"[REDACTED]"`; `secret.require_public<T>(value)` is an
  explicit identity guarantee checked at compile time. There is no keyword,
  storage class, unchecked scope or runtime secret metadata.
- **Provenance and propagation** (`compiler/include/nirqoba/NVE/Provenance.h`,
  `compiler/lib/NVE/Provenance.cpp`): `Origin::Secret` (bit 8) plus
  `Context::SecretDisclosure` (context bit 17, `kContextCount = 18`) with an
  unsatisfiable requirement; `is_secret_value` checks origin, requirement and
  nested fields. `classify` deep-marks reachable aggregate/container fields,
  removes constant-origin trust and propagates through assignments, function
  summaries, cross-module/FFI boundaries, closures, branches/loops, aliases,
  `string_builder`/JSON mutation, serialization and at least one reviewed
  transform; sanitizers other than the explicit `declassify` path preserve
  the disclosure requirement. `env.get` is a secret source for variable names
  containing `SECRET`, `TOKEN`, `PASSWORD`, `PASSWD`, `CREDENTIAL` or
  `PRIVATE` (case-insensitive, name-based only).
- **Disclosure boundaries and mutations:** reviewed catalog sinks include
  console/log output, filesystem/file writes, HTTP request body/header/query
  and send, TLS write, process program/argv/environment/stdin, terminal output
  and FFI/external calls. Pointer/borrow sink arguments join pointee and
  target-storage provenance; HTTP `Request_set_header`, `Request_add_header`,
  `Request_add_query`, `Headers_set`, `Headers_add` and headers-field mutation
  propagate stored secret provenance to receivers. Unmodeled calls stay
  conservative.
- **Policy and diagnostics:** confirmed explicit disclosure is `NRQ4110`
  (High-severity warning, category `security`) under `advisory` with the
  exact existing AI-agent directive, risk/recommendation/suggestion and
  limits; under `enforce` it is `NRQ3060` with an explicit-disclosure hint and
  fails compilation. `require_public` on a still-secret value is `NRQ3062`
  independently of policy and `--ignore-warnings`; it is a source guarantee,
  not an advisory. `--ignore-warnings` remains presentation-only: human warning
  text is hidden, while JSON records, `NRQ3060`, `NRQ3062`, runtime guards and
  the fixed `NRQ_NVE: Operation rejected.` event stay active. Secret analysis
  adds no TIR obligation, manifest entry, guard or executable change.
- **Sensitive memory and zeroization:** reuses `memory.secure_allocate<T>`,
  `memory.secure_zero` and `memory.secure_release` with existing HMMM/CDMM
  ownership/cleanup. Windows uses `SecureZeroMemory`; the Linux runtime uses a
  volatile byte loop plus a `seq_cst` fence (Linux execution not qualified).
  `secure_release` zeroes allocator-tracked bytes before deallocation; ordinary
  `memory.deallocate` is not converted. Optimized `-O2` and
  `-O2 --ipo=aggressive` fixtures (including the dead-store probe) retain
  `nrq_memory_secure_zero`/`nrq_memory_secure_release` calls.
- **S3 storage lifecycle (1.242-beta):** adds explicit
  `secret.acquire`/`secret.zero`/`secret.release`/`secret.duplicate`
  wrappers over the same secure-allocation family, resource-domain pointer
  types (`owned secure T*`, `borrow mut secure T*`, `borrow secure T*`),
  release/move tracking including aggregate fields, `NRQ3075` lifecycle and
  `NRQ3076` boundary diagnostics, and validated runtime allocation, partial
  zero and full-release zeroization. See the S3 section at the end of this
  document.
- **Limits:** no universal secret erasure, complete leakage prevention,
  encryption, constant-time execution or side-channel protection. Copies,
  aliases, registers, stack spills, allocator caches, temporary buffers,
  unmodeled external libraries, OS/syscall behavior and hardware remain
  outside any erasure claim. Classification does not change ownership or
  inject cleanup for ordinary values. See `docs/nve/SECRET_HANDLING_DESIGN.md`
  and `docs/nve/THREAT_MODEL.md`.

### Capability security (Phase 8.3, `1.202-beta`)

- **Opt-in declarations and activation** (`compiler/include/nirqoba/Frontend/Ast.h`, `compiler/lib/Frontend/Parser.cpp`, `compiler/lib/Sema/TypeChecker.cpp`, `GenericInstantiation.cpp`, `TypeChecker.h`):
  `@capability("c", ...)` before `module`/imports/the first declaration sets
  the module authority ceiling; `@requires("c", ...)` before top-level
  functions and class/impl/interface/trait methods sets the callers'
  obligation. Names are non-empty case-sensitive string literals, deduplicated;
  empty/non-string/misplaced annotations are parse errors. Generic instances
  inherit requirements; generated closures/thunks inherit the enclosing
  function's requirements and exemption status. Capability checking is skipped
  entirely unless a non-library program annotates or calls the `capability.*`
  token API; when active, every non-library function is checked and
  unannotated modules have an empty ceiling. `main` and generated
  closure/thunks under an exempt entry are entries.
- **Token API** (`lib/std/capability.nrqba`): opaque `Capability` struct
  (`int tag`) with `acquire(string) -> Capability`, `use(Capability,
  string) -> bool` (constant true), `attenuate(Capability, string) ->
  Capability` and `revoke(Capability) -> Capability` (identity). Trivial
  runtime bodies; checked meaning is static through provenance contracts. No
  capability keyword, storage class or runtime metadata.
- **Catalog, algebra and checking** (`compiler/include/nirqoba/NVE/Provenance.h`, `compiler/lib/NVE/Provenance.cpp`): fixed catalog table
  mapping normalized contract operation names to `fs.read`, `fs.write`,
  `net.connect`, `net.listen`, `process.exec`, `env.read`, `env.write`,
  `db.access`, `secret.declassify`, `dynamic.code` and `ffi.call`;
  `call.unknown` for unresolved indirect calls; resolved closures/function
  references use target summaries/requirements. `Provenance` tracks token
  status, unknown authority, parameter dependencies and guaranteed capability
  sets: token joins intersect authority, parameter dependencies resolve from
  actuals at instantiation (non-token/unknown actual -> unknown), aggregate
  joins intersect token parts only, `attenuate` narrows a filter and
  `revoke` clears authority while keeping token status. Rules check
  declaration-within-ceiling (`R(f) ⊆ C(m)`), catalog operation/call
  authorization within ceiling and `@requires` for non-entry functions,
  string-literal `use` authority, and conservative FFI/indirect calls.
  Cross-module calls, generics and closures/thunks propagate through the
  existing summary/cache machinery. Operation/function names are normalized
  for readable diagnostics; findings are additive and never weaken existing
  provenance, secret, memory or `verify` behavior.
- **Diagnostics and policy** (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticEngine.cpp`): adds
  `NRQ4111` advisory (security catalogue, exact existing AI-agent directive,
  limits) and `NRQ3063` under `enforce`; CLI > manifest > default precedence
  and presentation-only `--ignore-warnings` remain unchanged; existing
  `NRQ3047`, `NRQ3060`-`NRQ3062` and `NRQ4100`-`NRQ4110` are preserved.
- **Runtime, guards and optimization:** capability analysis emits no IR,
  global, metadata, guard or allocation. Explicit `verify runtime { assert
  capability("name"); }` clauses lower through the unchanged
  `nrq_nve_guard` ABI and fail-closed `NIRQOBA_NVE_CAPABILITIES` allow-list;
  `-O2 --ipo=aggressive` fixtures confirm allow/deny guards survive; ordinary
  and compile-time-only capability programs contain zero `nrq_nve` IR.
- **Limits:** compile-time declaration/data-flow model only; tokens are
  trivial runtime values, not unforgeable or memory-protected; catalog trust
  assumption for shipped standard library, FFI only as `ffi.call`,
  unresolved indirect calls as `call.unknown`; ceilings/requirements are
  declaration-level; no OS sandbox, per-call-site narrowing beyond token
  attenuation, global permission registry or cross-process delegation. See
  `docs/nve/CAPABILITY_SECURITY_DESIGN.md`.

### Tests

- Unit suite `tests/unit/nve_test.cpp`: 91 tests in `NveIntegerDomain`,
  `NveVerificationIR`, `NveStaticVerifier`, `NveContractVerification`,
  `NveTirIntegrity` and `NveRejection` suites, wired into
  `tests/CMakeLists.txt`, including contract identities, trust, `old()`/`result`,
  invariants, call-site discharge, summary cache reuse/invalidation,
  dependency cascade, manifest V3 roundtrip/tamper, rejection outcome
  inversion, branch refinement, standalone forbid blocks, mutation/aliasing,
  loops, contracts/trust, summaries, unsupported/conditional forms and
  async/comptime/type/context validation.
- Integration fixtures: 51 positive and 92 negative `nve_*` fixtures (143
  total) under `tests/integration/{positive,negative}` (including 8 positive and
  21 negative `nve_reject_*` fixtures and the two `1.175-beta`
  `nve_verify_unreachable_clauses`/`_o2` fixtures) covering rejection
  proven/unproven/contradicted/unsupported outcomes, standalone reject blocks,
  control flow/early returns/unreachable paths, loops, mutation/aliasing
  invalidation, contracts/trust, summaries, unsupported/conditional modes,
  malformed syntax, type/context/`old()`/`result`, async/comptime, TIR
  markers and then-current `NVE-MANIFEST-V4` consistency at debug/release/`-O0`/`-O2`
  (historical fixtures originally qualified under V3),
  plus all earlier `nve_verify_*` and `nve_contract_*` coverage. The
  `1.175-beta` qualification run passes 91/91 `Nve` unit tests and 143/143
  `nve_*` integration fixtures on Windows x64; those numbers are historical
  for `1.175-beta`.
- Phase 6 (`1.178-beta`): 26 permanent `nve_prov_*` integration fixtures
  covering direct/indirect flows, branch joins, loop fixed point, pointer
  alias writes, list containers, closure capture mutation and escaping
  closures, sanitizer context confusion, unreviewed sanitizers, transform
  invalidation, SQL concatenation/unsafe identifier/prepared binding, FFI
  return/out-parameter, unknown indirect calls, `attempt` fallback, deferred
  cleanup, cross-module flows, memory index, and `-O2` NVE
  manifest/verification integrity.
- Phase 6.1 (`1.181-beta`): 35 additional permanent `nve_prov_*` fixtures
  (25 negative, 10 positive; 61 total: 45 negative, 16 positive) under
  `tests/integration/{negative,positive}` cover URL destination/path/query,
  URL sanitizer context confusion/invalidation, URL cross-module/container/
  closure/FFI flows, HTTP destination/upload/file-path/request-target
  mutation, TLS/socket-port destinations, process program versus argv/output,
  JSON/TOML/archive/compression/deserialization sources and sanitized
  positives, filesystem file-read streams, GPU dynamic code/constant code,
  secret environment flows, sanitized secrets, constant network flows, FFI
  value-argument non-taint and an `-O2` URL query consistency fixture. All 61
  pass (`python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe
  --filter 'nve_prov_' --skip-memory-model` -> 61/61 PASS). The targeted
  standard-library batch matching
  `std_(url|http|tls|net_|process|json|toml|archive|compression|hash|fs_|path_fs)`
  passes 63/63. Complete NVE unit suite at `1.181-beta` was 91/91 PASS. Full
  repository suite and Linux validation results are recorded in
  `reports/nve-1.181-beta.md` (historical).
- Phase 7 (`1.185-beta`): `tests/unit/nve_runtime_test.cpp` adds 11
  `NveRuntimeMode` tests (capability/policy/trust/provenance categories,
  resource category for policy helpers, similarly named user functions, guard
  state refinement/elimination, manifest V4 round-trip, runtime clause rejects
  `ensure`/`invariant`, runtime `require` is not assumed, and related policy
  behavior), wired into `tests/CMakeLists.txt`; total NVE unit tests are now
  102 (91 historical + 11 runtime). Integration adds 27 `nve_runtime_*`
  fixtures (9 positive, 18 negative): guard pass/fail, side-effect-once,
  static elimination, nested/early-return, nested failure propagation, module
  boundary failure, standalone and in-verify rejection, capability/policy/
  trust-boundary/provenance allow/deny, capability spoof deny, invalid
  configuration fail-closed, exact/exceeded guard budget, concurrent guard and
  concurrent budget, deadline exceeded, no cleanup on guard failure,
  unsupported construct, contradicted-static failure and async rejection.
  Total `nve_*` integration fixtures are now 231 (143 historical + 61
  provenance + 27 runtime), and the filtered run
  (`--filter 'nve_' --skip-memory-model`) passes 231/231 on Windows x64
  RelWithDebInfo. Release validation passes the 102-test `Nve` unit suite and
  all 27 runtime fixtures. Final full-repository regression, platform coverage
  and limitations are recorded in `reports/nve-1.185-beta.md`.
- Phase 8.1 (`1.189-beta`): `tests/unit/nve_memory_test.cpp` adds 9
  `NveMemory*` tests (manifest V5 round-trip/kinds/`static_bound`; proven
  allocation zero guards; contradicted allocation bounds `NRQ3051` with
  `static_bound=4`; runtime bounds guard with four guard arguments and
  `ge`/`lt`/`bitwise_and`; static nullable `NRQ3050`; runtime nullable guard
  plus proven zero guard; alias conflict `NRQ3051`; extern pointer argument
  `Unsupported`; closure pointer capture `Unsupported`), wired into
  `tests/CMakeLists.txt`; total NVE unit tests are now 111 (102 historical
  + 9 memory). Integration adds 17 `nve_memory_*` fixtures (7 positive, 10
  negative): proven path zero guards, static-proven allocation, stats,
  runtime bounds pass/fail (including lower-bound failure and allocation
  capacity pass/fail), runtime nullability pass/fail, static nullability
  unproven, pointer bounds contradicted, unknown pointer bound unproven,
  alias conflict, external pointer argument, closure pointer capture and early
  return proven. Total `nve_*` integration fixtures are now 248 (231
  historical + 17 memory). On Windows x64 RelWithDebInfo: `Nve` unit 111/111,
  `nve_*` 248/248 and `memory_model` 167/167 pass. On Windows x64 Release:
  `Nve` unit 111/111 and `nve_*` 248/248 pass. The full repository regression
  passes 1977 total / 1975 passed / 0 failed / 2 skipped (pre-existing PGO
  toolchain skips). Debug is unsupported by design (the pinned MLIR SDK is a
  Release build with the dynamic Release CRT; `scripts/build.ps1` accepts only
  `Release` and `RelWithDebInfo`). Details are recorded in
  `reports/nve-1.189-beta.md`.
- Opt-in policy and advisories (`1.193-beta`): `tests/unit/nve_policy_test.cpp`
  adds 6 `NvePolicy` tests (defaults/names, strict case-insensitive parsing,
  command-line source/exact error, manifest advisory/enforce, absent section,
  invalid manifest `NRQ5011`); `tests/unit/nve_security_warning_test.cpp` adds
  6 `NveSecurityWarning` tests (catalog completeness, structured fields and
  non-error status, human/debug rendering, JSON fields, warning suppression
  independence from errors, opt-in color); `tests/unit/cli_test.cpp` adds
  `ParseNvePolicyFlag`; `tests/unit/nve_runtime_test.cpp` adds
  `RejectGuardUsesFixedEventAndSafeReturn` and updates the existing reject
  guard test to the `nve.reject_guard` TIR contract (1 reject guard, 0 fatal
  guards, two labels, safe return). Integration adds 13 positive
  `nve_advisory_*`/`nve_policy_*` fixtures, `nve_runtime_reject_event_exact`,
  3 negative fixtures (`nve_enforce_no_warnings_still_errors`,
  `nve_policy_invalid_cli_value`,
  `nve_no_warnings_explicit_guard_still_fails`) and 4 project fixtures
  (`nve_policy_manifest_{advisory,enforce,enforce_cli_advisory,invalid}`).
  The 45 negative `nve_prov_*` fixtures are run with `--nve-policy=enforce`;
  all 61 `nve_prov_*` fixtures pass, and the 9 operation-family advisories
  cover `NRQ4100`-`NRQ4107` and `NRQ4109` (no shipped `NRQ4108` sink).
- Phase 8.2 (`1.197-beta`): 32 permanent `nve_secret_*` integration fixtures
  (27 positive, 5 negative) cover classification, function/aggregate/nested/
  container/alias/closure/branch-loop/cross-module/FFI/transform propagation,
  filesystem/network/HTTP mutation/headers/TLS/process/environment/stdin
  disclosure, sanitizer preservation, declassify/redact, ignore-warnings
  check/JSON/enforce/require_public, exact fixed runtime rejection, early-return
  cleanup and optimized zeroization survival. Qualification on Windows x64:
  RelWithDebInfo 1284/1284 unit tests, full integration
  (`--skip-memory-model`) 1885 discovered / 1883 passed / 0 failed / 2 skipped
  (pre-existing PGO toolchain skips), 167/167 `memory_model/`, and 340/340
  targeted post-bump; Release 1284/1284 unit tests and 340/340 targeted pre- and
  post-bump; both post-bump compilers report `Nirqoba version 1.197-beta`; see
  `reports/nve-1.197-beta.md`.
- Phase 8.3 (`1.202-beta`): `tests/unit/nve_capability_test.cpp` adds 6
  `NveCapability` tests (advisory catalog entry, module-ceiling
  deduplication/location, function `@requires` deduplication/location, class
  method `@requires`, malformed annotations, annotations outside allowed
  positions), wired into `tests/CMakeLists.txt`; total unit tests are now
  1290. Integration adds 37 permanent `nve_capability_*` fixtures (11
  positive, 26 negative): authorized catalog/function use, delegation chains,
  cross-module calls, token flow, generic propagation, `main` exemption,
  manifest/CLI precedence, runtime allow/deny guard survival under
  `-O2 --ipo=aggressive`, zero guards/runtime tax for compile-time-only and
  ordinary code; missing ceiling/no ceiling/missing `@requires`/requirement
  outside ceiling/transitive missing/unannotated caller, attenuation
  escalation, revoked/unknown/non-token use, smuggling through struct fields,
  containers, returns, captures and overwrites (including overwrite counts),
  unresolved indirect calls, missing FFI capability, closure requiring body,
  denied `secret.declassify`, advisory vs enforce, `--ignore-warnings`
  under enforce, computed capability name, conditional token join and
  manifest-vs-CLI overrides. Qualification on Windows x64: RelWithDebInfo
  1290/1290 unit tests, 353/353 `nve_*`, 167/167 `memory_model/`, full
  integration (`--skip-memory-model`) 1922 discovered / 1920 passed / 0 failed
  / 2 skipped (pre-existing PGO toolchain skips); Release qualification and
  final version are recorded in `reports/nve-1.202-beta.md`.
- Opt-in policy qualification (`1.193-beta`, Windows x64; Debug unsupported by
  design): on MSVC RelWithDebInfo, 1279/1279 unit tests pass (including
  `NvePolicy` 6, `NveSecurityWarning` 6 and `ParseNvePolicyFlag` 1),
  `nve_*` 269/269, `warning_*` 16/16, `help_warnings` 1/1 and
  `memory_model/` 167/167; the full integration regression
  (`--skip-memory-model`) discovers 1831 cases with 1829 passed, 0 failed and
  2 pre-existing PGO toolchain skips. On MSVC Release, `nve_*` passes 269/269
  and `nirqoba --version` reports `Nirqoba version 1.193-beta`. Native Linux
  validation is deferred in `TODO_FOR_LINUX.md`; no Linux result is claimed.

### Benchmarks and documentation

- `benchmarks/nve/` compile-time and peak-memory harness comparing the
  `1.155-beta` baseline compiler (`1a86180b`) and the previous `1.163-beta`
  record with this milestone on ordinary, verified, contract-heavy and
  call-heavy corpora (median of seven runs and peak working set), with
  historical measurements in `results.json`, milestone measurements in
  `results-1.171-beta.json`, and methodology in its README.
- Required documentation: `docs/nve/ARCHITECTURE.md`, `THREAT_MODEL.md`,
  `SEMANTICS.md`, `IMPLEMENTATION_STATUS.md`, `VERIFICATION_MATRIX.md`,
  `SECRET_HANDLING_DESIGN.md`, `CAPABILITY_SECURITY_DESIGN.md`,
  `OPT_IN_POLICY.md` and `MEMORY_SAFETY_INTEGRATION.md`;
  `TODO_FOR_LINUX.md`, `docs/releases/VERSION_LOG_v2.md`, `docs/TODO.md`;
  phase reports `reports/nve-1.202-beta.md`, `reports/nve-1.197-beta.md`,
  `reports/nve-1.189-beta.md`, `reports/nve-1.185-beta.md` and historical
  `reports/nve-1.181-beta.md`,
  `reports/nve-1.178-beta.md`, `reports/nve-1.171-beta.md` and
  `reports/dependency-closure-1.175-beta.md`. `docs/TODO.md` and
  `docs/compiler/cli.md` contain pre-existing user changes that are preserved
  unstaged; this milestone does not rewrite those hunks.
- Phase 6 compile-time measurements (`NIRQOBA_PROVENANCE_STATS=1`, Windows
  x64 RelWithDebInfo, single `nirqoba check` per file; engine elapsed and
  sampled peak working set via 2 ms polling):
  empty `main` 0.04 ms / ~6.7 MB; direct source-sink fixture 0.33 ms;
  `nve_prov_validated_flows` (12 functions, 7 cache hits) 0.70 ms / ~32.7 MB;
  `sqlite_persistence` project (3 functions, 2 cache hits) 0.91 ms /
  ~24.8 MB; `std_process_altair_orchestration` 4.08 ms / ~42.1 MB;
  synthetic 301-function scaling probe (300 cached calls) 2.7-3.8 ms /
  ~47.1 MB. Whole process wall time for single-file checks was ~60-155 ms,
  dominated by frontend/LLVM/process startup rather than the engine.   These are compile-time-only costs; emitted programs carry no provenance data.
  Phase 6.1 benchmarks ordinary and provenance-heavy compilation against the
  `1.155-beta` baseline and JSON/TOML/URL/network-heavy fixtures; measurements
  and methodology are in `reports/nve-1.181-beta.md` (historical).
- Phase 7 runtime benchmark (`benchmarks/nve/results-runtime-1.185-beta.json`,
  Windows AMD64 `Windows-11-10.0.26300-SP0`, `-O2`, 1,000,000 iterations,
  median of 7 timed runs after warmup): unverified 0 guard call sites / 0 guard
  declarations, 137,216-byte executable, compile median 97.8042 ms, run median
  19.0202 ms, peak working set 10,625,024 bytes; statically proven 0 call
  sites / 0 declarations, 137,216 bytes, compile 108.0217 ms, run 18.2983 ms
  (0.9620x), peak working set 10,637,312 bytes (+12,288); dynamically guarded
  1 call site / 1 declaration, 144,384 bytes (+7,168), compile 102.5722 ms,
  run 26.2635 ms (+7.2433 ms, 1.3808x), peak working set 10,637,312 bytes
  (+12,288). Guard counts are actual optimized-IR `call void @nrq_nve_guard(`
  sites, not declaration/text occurrences.
- Opt-in policy benchmark (`benchmarks/nve_policy/run_benchmark.py`,
  `results-windows-relwithdebinfo-1.193-beta.json`,
  `results-windows-release-1.193-beta.json`,
  `results-windows-release-ipo-aggressive-1.193-beta.json`, Windows AMD64,
  `-O2`, 1,000,000 iterations, median of 7 timed runs after warmup): the
  RelWithDebInfo run recorded ordinary unverified 0 guard sites / 0 manifest
  records / 137,216-byte executable / build median 177.4 ms / run 29.78 ms;
  ordinary advisory 1 `NRQ4105` warning / 0 guard sites / same executable size
  (compile delta also includes `fs` module parsing); statically proven 0 guard
  sites / 1 manifest record / same executable size / run 29.57 ms;
  runtime-enforced 1 guard site / 1 manifest record / 144,384 bytes (+7,168) /
  run 41.00 ms (1.377x); hybrid 1 guard site / 2 manifest records / 144,384
  bytes (+7,168) / run 38.65 ms (1.298x). Release and `--ipo=aggressive`
  result files record their own timings and the same guard/manifest pattern.
  These are single-host measurements, not universal overhead claims.
- Phase 8.1 memory benchmark
  (`benchmarks/nve/results-memory-1.189-beta.json`, Windows AMD64
  `Windows-11-10.0.26300-SP0`, `-O2`, 1,000,000 iterations, median of 7
  timed runs after warmup): unverified 0 guard calls / 0 obligations /
  137,216-byte executable, compile 124.5360 ms, run 25.5743 ms, peak working
  set 10,416,128 bytes; statically proven 0 guard calls / 1 obligation /
  137,216 bytes (delta 0), compile 120.3329 ms, run 22.5637 ms (0.8823x),
  peak 10,407,936 bytes (-8,192); runtime guarded 1 guard call / 1 obligation
  / 144,384 bytes (+7,168), compile 131.2304 ms, run 33.9227 ms (+8.3484 ms,
  1.3264x), peak 10,444,800 bytes (+28,672). Statically proven paths show zero
  guard cost.
- Phase 8.2 secret-handling benchmark (`benchmarks/nve/run_secret_benchmark.py`,
  `benchmarks/nve/results-secret-1.197-beta.json`, Windows AMD64, single host,
  `-O2` and `-O2 --ipo=aggressive`, median of 5 compile runs after warmup and
  7 runtime runs after warmup): separates compile-time ordinary, advisory
  secret-sensitive, explicit compile-analysis and enforce-rejection workloads
  from runtime statically-proven/runtime-enforced guard controls, ordinary
  allocation/release, sensitive allocation/cleanup and explicit zeroization;
  records IR guard/secure-call counts, warnings, executable sizes and peak
  working set. Exact measured values and methodology are in the JSON and
  `benchmarks/nve/README.md`; results are single-host comparisons and the
  timed zeroization delta is not treated as proof (optimized-IR retention is).
- Phase 8.3 capability cost evidence: no separate benchmark is introduced.
  The capability pass is compile-time-only and opt-in; fixtures
  `nve_capability_ordinary_zero_tax` and
  `nve_capability_no_runtime_guard` verify ordinary and compile-time-only
  capability programs emit zero `nrq_nve` IR and no capability diagnostics
  for ordinary code, while explicit `verify runtime { assert capability(...); }`
  guards keep the existing guard costs recorded by the Phase 7/1.193
  benchmarks. No material runtime cost change is claimed or measured for
  ordinary code; single-host compile-time cost is not separately benchmarked.

## Known limitations (Phase 5 scope; not defects against `1.175-beta`)

Phase 6 provenance limitations are listed after the Phase 5 list.

The verifier is deliberately conservative. The following are **not** proven in
this milestone and fail compilation with `NRQ3050`/`NRQ3052`, or are documented
trust assumptions:

- Values derived from function parameters or globals without a proven guard,
  earlier proven requirement, entry precondition or object invariant.
- Dynamic-bound loops and loop-derived equalities beyond exact constant-bound
  loops; loop invariants that cannot be proven fail at base/preservation/break.
- Narrowing casts where truncation is possible; `@Nullable` refinement after
  `p != nullptr` guards; fixed-array `.length` (type error `NRQ3015`);
  `length(arr)` builtin; variable string/owned-array `.length`.
- Dynamic indexing, pointer dereferences, mutable-reference field access and
  pointer/aggregate expressions that are not tracked state paths in contracts;
  mutation through pointers invalidates facts instead of being modelled.
- External/FFI/body-less calls, impure function summaries, builtins not modeled
  by the domain, and calls in contract conditions that cannot be evaluated
  statically.
- Division/overflow in callees or contract expressions that may fail for some
  input range.
- Method/receiver and indirect calls are not discharged at call sites; their
  callee preconditions remain recorded as `Assumed`.
- `old()` only accepts trackable state paths at function entry; nested `old()`,
  `result` inside `old()`, and arbitrary expression copies are rejected.
- Recursive calls are not summarised; summaries are per compilation unit.
- Unreachable paths — including unreachable reject clauses — are vacuous
  (recorded, not an error) by design. Since `1.175-beta`, their metadata-only
  markers are emitted before block terminators after `return`/`break`/
  `continue`, so this remains an internal integrity obligation rather than an
  `NRQ3053` failure.
- Static-mode rejection supports only `verify { reject P; }` and standalone
  `reject { forbid P; }`; runtime/hybrid rejection adds clause-point guards
  for `reject <P>`/`reject runtime|hybrid { forbid P; }` only. Conditional
  `reject/forbid ... if|when` and operation-form rejection remain rejected
  (`NRQ2022`), not modeled; there is no general runtime policy engine,
  counterexample witness or proof certificate.

### Phase 6/6.1 provenance limitations (`1.181-beta`)

- **Catalog-based coverage.** Provenance facts are precise for the reviewed
  standard-library/DB/process/filesystem/network/environment/JSON/TOML/archive/
  compression/GPU/list/builder APIs and the eight `sanitize.*` functions.
  Unmodeled library calls are conservative transforms; unmodeled indirect
  calls and externals/FFI are conservative `Unknown`/`Ffi` producers.
  User-wrapped sinks are enforced through the wrapper's analyzed body or caller
  obligations, not through a declarative annotation syntax.
- **Contexts with no standard-library API.** All 16 contexts exist in the
  model. Real standard-library sinks are wired for SQL syntax/identifier,
  process program, filesystem path, network destination/path/query, dynamic
  code and memory index (and reviewed shell/HTML/JS sanitizers remain
  available for FFI boundaries). The standard library has no HTML, template or
  script-rendering API, no executable-object deserialization API, and no
  authentication/credential/permission API; `HtmlText`, `HtmlAttribute`,
  `JavaScript`, `Deserialization` and `AuthBoundary` therefore have **no
  standard-library sinks**, and no fake APIs or sinks were invented. Parsing
  JSON/TOML/archives/compression/SPIR-V is modeled as untrusted
  `SerializedData` propagation to concrete sinks rather than as a separate
  `Deserialization` sink. TLS custom-CA configuration is not modeled as an
  authentication decision. These are explicit unsupported families, not
  optimistic defaults.
- **Sanitizer coverage.** Reviewed contracts exist for `sanitize.html_text`,
  `html_attribute`, `js_string`, `sql_identifier`, `path_segment`,
  `shell_argument`, `url_query_value` and `url_path_segment`. There is no
  numeric sanitizer, HTML-fragment sanitizer, complete-URL sanitizer or
  declarative custom-sanitizer contract; validation, normalization, UTF-8
  validation and general URL encoding are deliberately not sanitization.
  `http.Request_add_query` is validated by its implementation's percent-
  encoding of both name and value, not by a general-purpose query sink.
- **Conservatism and precision.** Pointer/aggregate aliasing tracks concrete
  slots and otherwise degrades conservatively; closures called indirectly
  without known capture shapes use unknown captures; loops are unrolled to a
  muted fixed point capped at 24 rounds, after which facts are conservative;
  `goto` conservatively joins reachable state; recursive functions use an
  uncached conservative summary; generic templates, library/generated
  functions and declarations without bodies are not analyzed as roots.
  Root functions with unresolved parameter obligations report `"untrusted
  input"`.
- **SQL scope.** Protection covers existing SQLite `Database_exec`/
  `Database_prepare` query text, `Statement_bind_*` safe binding and
  `sanitize.sql_identifier` for identifiers. It does not add a new SQL
  parser/driver, validate database schema contracts, or model other DB APIs
  not in the catalog.
- **No runtime taint enforcement.** Like Phase 5, Phase 6 is compile-time
  only; no dynamic taint tracking exists. Phase 7's runtime
  `provenance("label")` helper is a deployment allow-list predicate checked
  against `NIRQOBA_NVE_PROVENANCE`, not taint propagation or per-value
  provenance metadata.
- **Diagnostics precision.** Violations name origins, transformation trace,
  sink and missing context guarantee, but do not yet include a source-line
  path chain across function boundaries or an independent proof certificate.

### Phase 7 runtime enforcement limitations (`1.185-beta`)

- **Clause-point predicates, not atomic transactions.** A guard checks its
  condition at the clause point. Mutable shared state can change before a later
  operation uses it (check-use race), and the engine does not provide locks,
  atomic sections or operation-form rejection. Runtime concurrency tests cover
  atomic budget accounting and snapshot immutability, not atomic check-use.
- **Limited clause and mode coverage.** `verify runtime`/`verify hybrid` and
  `reject runtime`/`reject hybrid` support `require`, `assert` and
  `reject`/`forbid` only. Runtime/hybrid `ensure`, `invariant` and
  `assume`, conditional or operation-form rejection, and `forbid` in
  `verify` remain rejected (`NRQ2022`). Runtime/hybrid static elimination and
  rejection behavior are shared in both spellings rather than modeled as
  separate policies.
- **Allow-list policy helpers only.** Capability/policy/trust-boundary/
  provenance checks are exact named allow-list predicates plus a process-wide
  guard budget and monotonic deadline. `provenance("label")` is not dynamic
  taint tracking. There is no least-privilege effect system, per-value
  provenance, ownership/borrowing/lifetime check, secret classification/
  propagation/restricted access/zeroization/lifecycle integration, or
  `budget`/`deadline`/`tmr<T>` language construct. Secret-free diagnostics
  report static condition text/metadata and categories, never runtime operand
  values.
- **Process-global resources.** Guard budget and deadline are process-wide, not
  per-function or per-task; the deadline clock starts at the first NVE runtime
  call. Budget counts every guard call including failing calls, not statically
  eliminated clauses or helper calls. Missing named lists deny; absent limits
  mean no limit; malformed/empty limits latch `enforcement_error`.
- **Deterministic fatal failure, no cleanup for `require`/`assert`.** A
  failing `require`/`assert` runtime guard terminates via `nrq_runtime_fatal`
  with exit code 70 and performs no user cleanup/Drop. This is deterministic
  termination, not unwinding or resource reclamation. Explicit runtime
  `reject`/`forbid` clauses instead emit only the fixed
  `NRQ_NVE: Operation rejected.` event, end borrows/run deferred cleanup on the
  safe rejection path, return zero/void and leave the process running; they
  are not fatal `NRQ3061` guards and do not consume the guard budget.
- **No universal safety claim.** Runtime enforcement does not prove memory
  safety, termination, liveness, erasure or absence of all check-use races, and
  Phase 8 integration points are documented only as a compatibility boundary.
  See `docs/nve/SEMANTICS.md` section 12.4 and `docs/nve/THREAT_MODEL.md`.

### Phase 8.1 memory-safety limitations (`1.189-beta`)

- **Bounded intraprocedural model.** Analysis is intraprocedural except for
  existing verified-call summaries (pure/return-borrow summaries and the
  provenance catalog). Interprocedural heap/borrow contracts beyond those are
  not inferred; calls to external/unverified or indirect functions with
  pointer-like arguments are `Unsupported`. Destructuring, `switch`,
  `match`, `goto`, `fallback`, `resolve`, `task_scope`, stream loops and
  `timeout` blocks are unsupported for memory analysis, and closures capturing
  pointers/borrows are rejected as `Unsupported`.
- **Sema ordering.** Sema rejects simple nullable dereference by name,
  tracked use-after-free/double free, stack/borrow deallocation, constant
  fixed-array out-of-range indexing, uninitialized field reads and local-address
  returns before NVE runs, so those programs report Sema diagnostics and the
  memory verifier does not run. The memory verifier is an additional
  flow-sensitive obligation layer for the NVE-enabled subset, not a replacement
  for earlier rules.
- **Runtime eligibility is narrow.** Only unproven nullability and unproven
  bounds with a known `static_bound >= 0` can be runtime-enforced. Unknown
  allocation size, descriptor-backed array capacity, unknown lifetime, unknown
  permission and unknown aliasing remain compile-time errors in every mode.
  Aggregate field initialization tracking covers the `uninit` form and direct
  field assignments, not general definite-assignment dataflow.
- **Guard semantics and shared budget.** A memory guard checks the exact
  value used by the protected dereference/index/member operation, avoiding
  duplicate evaluation and an intra-operation check-use race, but is not an
  atomic transaction across later uses. Memory guards share the process-wide
  Phase 7 guard budget/deadline policy and fail deterministically through
  `nrq_runtime_fatal` exit 70 with no user cleanup.
- **No universal claim.** Phase 8.1 is a safety-checking layer, not a sandbox.
  It does not model concurrency data races, union/type-punning aliasing, DMA or
  device memory, inline assembly, or external code violating its declared
  contract, and makes no universal memory-safety, erasure, termination or
  liveness claim.
- **Platform validation.** Windows x64 is the only qualified platform. Native
  Linux validation for `1.189-beta`, `1.193-beta`, `1.195-beta` and
  `1.197-beta` is deferred because no Linux host or WSL distribution is
  available (`TODO_FOR_LINUX.md`); macOS is out of scope.

### Opt-in policy and advisory limitations (`1.193-beta`)

- **Advisory is not verification.** A successful default build with no
  warnings means only that the compiler accepted the program and its modeled
  chain found no reported flow. It does not label any function or program as
  NVE-verified; only explicit supported obligations can be verified.
- **Policy scope.** `--nve-policy` and `[nve] policy` select only advisory vs
  enforce reporting for compiler-modeled provenance findings. They do not
  control explicit source NVE guarantees, memory verification, runtime guards,
  NCA reporting preferences or NCA's own findings.
- **No source-level opt-out.** There is no `unchecked` scope, annotation or
  per-module bypass; absence of explicit NVE clauses is the ordinary-code path.
  Generated/macro-expanded code that enters provenance analysis shares the
  invocation policy.
- **Catalog coverage gaps.** `NRQ4108` has a cataloged descriptor and generic
  classification branch but no shipped standard-library authentication sink,
  so no active fixture exercises an authentication flow yet. `NRQ4109`
  attaches only to modeled sleep entry points. Secret detection is name-based
  for modeled environment lookups. Unknown/unanalyzed library or native FFI
  internals, arbitrary loops, allocations and concurrency are not covered.
- **Compatibility.** The policy does not change `NVE-MANIFEST-V5` or the
  runtime guard ABI; the fixed rejection event uses the existing runtime
  diagnostic channel and adds no per-value metadata or dynamic taint tracking.
- **NCA/Altair are integration contracts only here.** Their repositories must
  implement and qualify the documented test/report behavior separately.

### Phase 8.2 secret-handling limitations (`1.197-beta`)

- **No universal erasure or complete leakage prevention.** `secret.classify` is
  a compile-time provenance fact, not a storage class. It does not move an
  ordinary value into secure memory, encrypt it, make access constant-time,
  erase copies or inject cleanup. Explicit secure zeroization clears only the
  allocator-tracked bytes; copies, aliases, registers, stack spills, allocator
  caches, temporaries, unmodeled external libraries, the OS and hardware can
  retain or observe secret bytes outside the claim.
- **Catalog- and name-based detection.** Disclosure checking covers reviewed
  catalog sinks and pointer/borrow mutations; arbitrary loops, allocations,
  concurrency, dynamic libraries and native FFI internals are not fully modeled
  and unknown calls remain conservative. `env.get` secret detection examines
  the requested variable name only. Context-specific sanitizers do not clear
  secret classification; only `secret.declassify` does, and it is a reviewed
  source decision rather than proof of safe disclosure.
- **No runtime secret mechanism.** There is no secret-specific runtime guard,
  metadata, dynamic taint tracking, allocation or diagnostic path; the fixed
  runtime reject/fatal events remain unchanged and leak no operands or
  secrets. Classification itself does not provide memory safety; Phase 8.1
  memory verification remains bounded to its documented subset and triggers.
- **No capabilities/resources in this phase.** Least-privilege
  capabilities/effects, first-class `budget`/`deadline`/`tmr<T>`, full resource
  lifetime accounting and proof certificates remain absent.
- **Platform limits.** Windows x64 `RelWithDebInfo`/`Release` is the only
  validated target; the Linux secure-zero implementation exists but native
  Linux execution is deferred in `TODO_FOR_LINUX.md`. Debug is unsupported by
  design. NCA/Altair remain integration contracts only.

### Phase 8.3 capability-security limitations (`1.202-beta`)

- **Not a sandbox or security proof.** Capability ceilings, requirements and
  tokens are compile-time declaration/data-flow facts for modeled
  standard-library operations and explicit annotations. They do not enforce OS
  isolation, protect token memory or make tokens unforgeable at runtime;
  copying a token copies authority in the model. No universal security or
  complete attack-prevention claim is made.
- **Catalog and trust assumptions.** Shipped standard-library functions
  outside the reviewed catalog are assumed pure with respect to capabilities;
  custom FFI code is covered only as `ffi.call`, and unmodeled external code
  is not inspected. Unresolved indirect calls require `call.unknown`
  conservatively.
- **Declaration-level authority.** Ceilings and requirements apply per module
  and function, not per call site; attenuation/revocation narrow tokens but
  there is no finer-grained least-privilege narrowing, global permission
  registry, deploy-time revocation registry or cross-process delegation. Token
  lifetime tracking is lexical data flow only.
- **Runtime enforcement unchanged.** Compile-time capability analysis adds no
  guard, metadata or runtime check; runtime authorization remains limited to
  explicit `verify` clauses and the existing fail-closed
  `NIRQOBA_NVE_CAPABILITIES` allow-list. `verify hybrid` capability
  predicates keep the existing conservative dynamic treatment.
- **Platform limits.** Windows x64 `RelWithDebInfo`/`Release` is the only
  validated target; native Linux validation is deferred in
  `TODO_FOR_LINUX.md`. Debug is unsupported by design. NCA/Altair remain
  integration contracts only.

## Explicitly absent (future NVE phases)

`assume`, runtime/hybrid `ensure` and `invariant`, conditional or
operation-form rejection policies, runtime taint tracking, capability
sandboxing/runtime token enforcement and broad effect inference beyond the
reviewed catalog, machine-checkable proof certificates, verified lowering,
advanced concurrency/termination/liveness reasoning, SMT/theorem proving,
general SMT taint solving, cross-module summary persistence beyond
link-symbol/declaration maps, native Linux validation, any source-level
unchecked/opt-out scope, and the NCA/Altair tool implementations themselves are
absent.

**Phase 8 boundary (`1.202-beta`).** Phase 8.1 (`1.189-beta`) implements
memory-safety verification integrated with HMMM/CDMM ownership, borrowing,
lifetimes, bounds, aliasing, initialization, deallocation and permission checks
for the NVE-enabled subset. Phase 8.2 (`1.197-beta`) adds opt-in compile-time
secret classification/propagation/disclosure checking, the policy-independent
`secret.require_public` guarantee and documentation/tests for the existing
secure-allocation/zeroization lifecycle, as described above. Phase 8.3
(`1.202-beta`) adds opt-in least-privilege capability ceilings, function
requirements, catalog-operation authorization and compile-time capability
tokens with `NRQ4111`/`NRQ3063` findings, as described above. These are
bounded mechanisms; no universal memory-safety, security, erasure, complete
leakage prevention, capability sandboxing, constant-time execution,
termination or liveness claim is made. Still not implemented in
`1.202-beta`: full resource lifetime accounting and first-class `budget`,
`deadline` and `tmr<T>` constructs; automatic erasure of ordinary values;
encryption and side-channel protections. Their exact prerequisites and
integration points are documented in
`docs/nve/MEMORY_SAFETY_INTEGRATION.md`. Phase 7 supplies the clause-point
guards, named allow-list helpers, process-wide guard-call budget and deadline
clock that memory runtime guards reuse. `1.193-beta` added the compiler-only
opt-in policy, security advisories and non-fatal runtime rejection event,
`1.195-beta` added presentation-only `--ignore-warnings`, `1.197-beta`
added secret handling, and `1.202-beta` adds capability security, all without
changing manifest V5 or that ABI. Native Linux validation for `1.185-beta`
through `1.202-beta` is deferred in `TODO_FOR_LINUX.md`; macOS remains out
of scope, and Windows x64 is the only validated target.

## Phase 9 — Proof System & Independent Verification (`1.212-beta`)

Phase 9 adds an independent, small proof verification layer on top of the
Phase 8.4 (`1.207-beta`) baseline without modifying existing compiler NVE
verification or runtime enforcement paths:

- **Obligation bridge (untrusted):** `obligation_from_nve` in
  `compiler/include/nirqoba/NVE/ProofGenerator.h` / `ProofGenerator.cpp`
  maps NVE `Obligation` records to content-derived `ProofObligation` objects
  independent of compiler numeric IDs/pointers.
- **Minimal TCB (`nirqoba_proof_kernel`):** `ProofCrypto`, `ProofIR`,
  `ProofSerializer`, and `ProofChecker` under
  `compiler/include/nirqoba/NVE/Proof*.h` and `compiler/lib/NVE/Proof*.cpp`.
  Implements `NVE-PROOF-V1` deterministic certificates and bundle
  serialization, strict canonical parsing, all supported inference/arithmetic/
  interval/dependency checks, resource limits, and six distinct proof states.
- **Standalone verifier:** `compiler/tools/nirqoba-proof-check/main.cpp` builds
  `nirqoba-proof-check` linked only to `nirqoba_proof_kernel`, with exit codes
  `0/2/3/4/5/6` for the six proof states and `1` for CLI/I/O errors.
- **Dependencies/cache (outside TCB):** `ProofCache`/`DependencyGraph` provide
  dependency fingerprints, selective invalidation, entry integrity checks,
  strict recheck, and fail-closed cache deserialization. The standalone
  verifier never consults the cache.
- **AI boundary (outside TCB):** `AiCandidateAdapter` forces untrusted
  provenance, ignores claimed proof/confidence/requested assumptions, and
  strips all candidate-declared assumptions/axioms; only host allowlists can
  authorize premises. Counterexamples remain unvalidated candidates.
- **Qualification:** 61 proof unit tests, 15 separate-process standalone CLI
  fixtures generated without the compiler/generator, NVE regression suites,
  and reproducible `nirqoba-proof-bench` measurements on Windows x64
  `RelWithDebInfo`. Full evidence and explicit non-claims are in
  `reports/nve-1.212-beta.md`; design is
  `docs/nve/PROOF_SYSTEM_DESIGN.md`. Native Linux qualification remains
  deferred and Debug remains unsupported by design.

## Phase 10: compiler correctness and translation validation (`1.217-beta`)

- **Kernel:** `compiler/include/nirqoba/NVE/TVEvidence.h`,
  `TVSerializer.{h,cpp}`, `TVArtifacts.{h,cpp}`, `TVChecker.{h,cpp}` build
  into the independent `nirqoba_tv_kernel` library. It implements the
  `NVE-TRANSFORM-V1` canonical format, independent parsers for AST/TIR text,
  two-section MLIR, LLVM IR and COFF/PE binaries, the six-transformation
  mandatory check table, dependency-chain verification, status precedence and
  deterministic resource limits. It links the unchanged Phase 9 proof kernel
  for SHA-256 and shared status/exit-code vocabulary.
- **Tools:** `nirqoba-tv-check` is the separate-process checker (linked only
  to TV and proof kernels) supporting `verify`, `hash`, text/JSON reports and
  `--max-bytes`/`--max-artifact-bytes`/`--max-dependencies`/`--max-depth`.
  `nirqoba-tv-gen` is an untrusted bundle producer outside the TCB.
- **Validated boundaries:** `ast-to-tir`, `tir-to-mlir`,
  `mlir-to-llvm-raw`, `llvm-optimize`, `llvm-to-object` and
  `object-to-executable` over Windows x64 COFF/PE artifacts.
- **Tightened ABI check:** for `llvm-optimize`, a pre-optimization module
  that declares a target triple or `nrqoba.target.triple` metadata must agree
  with the post-optimization target; disagreement is `Disproven`.
- **Qualification:** 34 TV unit tests; 58 standalone CLI tests; 69
  compiler-output tests across four fixtures and all six boundaries; 20
  adversarial sweeps (648 checker invocations); 381/381 `nve_` integration
  cases; 61 Phase 9 proof unit tests and 15 proof CLI tests. See
  `reports/nve-1.217-beta.md` and `docs/nve/COMPILER_CORRECTNESS_DESIGN.md`.
- **Limits / non-claims:** translation validation of the supported subset, not
  a fully verified compiler; aggregate/drop-heavy helper inventories,
  `fastcc` and generic/import constructs fail closed; dead-slot-clear helper
  not validated in isolation; no separate Sema artifact; TV manifest header
  hash is not recomputed for `tir-to-mlir`. Native Linux qualification remains
  deferred and Debug remains unsupported by design.

## Phase 11: concurrency, termination and advanced guarantees (`1.221-beta`)

- **Concurrency verifier:** `compiler/include/nirqoba/NVE/ConcurrencyVerifier.h`
  and `compiler/lib/NVE/ConcurrencyVerifier.cpp` model `thread.spawn`
  closures/direct targets, `launch`/`launch_io`, async state machines and
  `task_scope` contexts; frame-aware pointer/shared aliases, captures,
  address-taken locals and ownership transfer; modeled mutex, rwlock, semaphore
  and condvar synchronization; atomic operations with validated memory orders
  and `compare_exchange` failure-order constraints; and an interprocedural
  lock-order graph checked against `@lock_order`. Generated async
  resume/step/drop helpers are skipped, resume bodies use per-invocation
  `machine:`/`machineptr:` keys, `await` joins sibling launches, and
  concurrent entries the verifier cannot model are unproven.
- **Progress verifier:** `ProgressVerifier.h/.cpp` attempts structural
  termination for counted/induction loops with constant bounds and decreasing
  direct recursion, reports literal infinite loops and `@budget("exec", N)`
  trip-count overruns as `NRQ3066`, checks `@liveness("prop")` for untimed
  blocking waits against modeled blocking primitives (with non-blocking sync
  and `atomic.*` management classified as known non-blocking builtins), and
  accumulates constant sleeps/timeouts against `@deadline(ms)`. Async
  factories, mutual recursion, dynamic bounds/durations, unmodeled calls and
  `launch` scheduling are unproven.
- **Constant-time verifier:** `ConstantTimeVerifier.h/.cpp` performs
  context-sensitive taint tracking from `secret.classify`, clearing at
  `declassify`/`redact`/`require_public`, detecting secret-dependent
  branches, short-circuit/match/error conditions, indexes, pointer/member
  accesses, loop bounds and sleep/timed-wait/`with_timeout` durations, and
  reporting variable-latency arithmetic, unknown/indirect/external calls with
  secret data, async factories/calls with secret data, recursion and depth
  exhaustion as unproven.
- **Frontend and diagnostics:** `Ast.h` and `Parser.cpp` add
  `@concurrency`, `@terminates`, `@liveness("prop")` (function only,
  non-empty; module use `NRQ2002`, malformed/empty `NRQ2021`) and
  `@constant_time`. `Diagnostic.h`/`DiagnosticEngine.cpp` define errors
  `NRQ3065`-`NRQ3067` and High security advisories `NRQ4113`-`NRQ4115`.
  `TypeChecker::run_static_verification` runs the three verifiers after
  `ResourceGuaranteesVerifier` in the order provenance, memory, resource,
  concurrency, progress, constant-time, skipping later stages after an earlier
  error, honoring CLI > root manifest `[nve] policy` > default precedence and
  gating optional statistics on `NIRQOBA_CONCURRENCY_STATS`,
  `NIRQOBA_PROGRESS_STATS` and `NIRQOBA_CONSTANT_TIME_STATS`.
- **Tests:** `tests/unit/nve_concurrency_test.cpp` (20 tests,
  `NveConcurrency`), `nve_progress_test.cpp` (22 tests, `NveProgress`) and
  `nve_constant_time_test.cpp` (20 tests, `NveConstantTime`) add 62 unit
  tests wired into `tests/CMakeLists.txt`. Integration coverage adds 14
  positive, 19 negative and 2 policy-precedence project fixtures under
  `tests/integration/{positive,negative,projects}/nve_*`; the filtered
  `nve_(concurrency|progress|constant_time|policy_manifest_phase11)` run
  passes 35/35.
- **Documentation:** design, semantics and limits are in
  `docs/nve/ADVANCED_GUARANTEES_DESIGN.md`, `docs/nve/SEMANTICS.md`,
  `docs/nve/ARCHITECTURE.md`, `docs/nve/THREAT_MODEL.md` and
  `docs/nve/VERIFICATION_MATRIX.md`. Full qualification evidence is in
  `reports/nve-1.221-beta.md`.
- **Benchmarks:** no material performance claim is made. Phase 11 adds only
  opt-in, annotation-gated compile-time analysis and no runtime paths; optional
  `NIRQOBA_*_STATS` environment variables print analyzer statistics.
- **Limits / non-claims:** model-relative detection only; no universal race
  freedom, deadlock freedom, termination, liveness, timing, constant-time
  execution or side-channel immunity is claimed. Unsound inputs and unmodeled
  constructs (unknown/indirect/external calls, unsupported sync/atomics,
  dynamic keys/durations/bounds, mutual recursion, async factory scheduling,
  variable-latency secret operations) are unproven and become errors under
  `enforce`; detected contradictions are always errors. No Phase 11 runtime
  detector, guard, metadata, manifest, guard ABI or proof-certificate change is
  added. Native Linux qualification remains deferred and Debug remains
  unsupported by design.

## Phase 12: FFI, dependencies and ecosystem trust (`1.226-beta`)

- **Standalone trust kernel (`nirqoba_dep_trust_kernel`):**
  `FfiTrust.{h,cpp}`, `FfiContract.{h,cpp}`, and `DependencyMetadata.{h,cpp}`
  implement the five trust levels, non-escalation transitions, external effect
  flags, canonical `NVE-FFI-CONTRACT-V1` contracts with ABI/layout/ownership/
  aliasing/lifetime/callback validation, canonical `NVE-DEP-META-V1` metadata
  with strict integrity verification, non-proof claim rejection, and transitive
  invalidation.
- **Compiler integration:** `FfiTrustVerifier.{h,cpp}` runs after
  `ConstantTimeVerifier` in `TypeChecker::run_static_verification` (gated on
  strict mode, metadata paths, or explicit overrides so ordinary code pays zero
  overhead). Diagnostics add `NRQ3068`-`NRQ3070` (errors) and `NRQ4116`-
  `NRQ4117` (High security advisories).
- **Manifest and CLI:** `Manifest.{h,cpp}` adds `[nve.trust]` and optional
  dependency trust/pin fields; `Driver.cpp` / `CommandLine.h` /
  `CompilationPipeline.{h,cpp}` add `--nve-trust-policy`, `--nve-strict-trust`,
  `--nve-trust-min`, and `--nve-ffi-metadata` with CLI > manifest > default
  precedence.
- **Standalone CLI:** `nirqoba-dep-check` (`verify-contract`, `verify-dep`,
  `invalidate`, `hash`) links only to `nirqoba_dep_trust_kernel` and
  `nirqoba_proof_kernel`.
- **Tests:** 17/17 Phase 12 unit tests (`NveFfiTrust`, `NveFfiContract`,
  `NveDependencyMetadata`, `NveFfiTrustVerifier`), 14/14 CLI tests
  (`tests/dep/run_dep_cli_tests.py`), and 8/8 adversarial mutation checks
  (`tests/dep/run_dep_adversarial_tests.py`).
- **Limits / non-claims:** external contracts never prove the external
  implementation correct; no universal FFI safety, dependency security, or
  supply-chain immunity is claimed. Native Linux qualification remains deferred
  and Debug remains unsupported by design.

## S0/S1: Security foundations and sealed immutable state (`1.231-beta`)

- **Ownership boundaries:** NVE remains the single home for static
  verification, provenance/taint, capability, resource, concurrency,
  constant-time, proof/translation-validation, memory-safety, and FFI/
  dependency trust. `seal` extends the existing ownership/borrow/move/drop
  system and is integrated into `MemorySafetyVerifier`,
  `ProvenanceVerifier`, and `StaticVerifier` as a conservative no-op/state
  operation; no competing verifier or new manifest format was added.
- **Sema and TIR:** `seal` declarations and one-time transitions are tracked in
  the existing symbol table, diagnostics use `NRQ3071` plus `NRQ3043` for
  closure capture, TIR emits a no-runtime `tir.seal` marker with CFG-aware
  verifier checks, and MLIR keeps `nirqoba.sealed_slots` as a function
  attribute. LLVM/optimization/LTO contain no sealed metadata or runtime
  checks. Detailed semantics are in `docs/language/seal.md`; architecture
  boundaries are in `docs/architecture/decisions/0004-sealed-immutable-state.md`.
- **Validation (`1.231-beta`, Windows x64 `RelWithDebInfo`):** 15/15 new
  `seal_` integration cases, 47/47 TIR unit tests, 329/329 NVE-filtered unit
  tests, and focused regressions for readonly/const, closures, generics,
  FFI/extern, list collections, and borrowed returns passed. Sealed and
  non-sealed equivalent programs produced byte-identical LLVM IR and object
  code. A full unit-suite run did not finish within the 295-second command
  window and is not claimed; Linux qualification remains deferred and Debug
  remains unsupported by design.
- **Non-claims:** `seal` is a local-binding guarantee with explicit type and
  FFI boundaries documented in `docs/language/seal.md`. Legacy raw-address
  extraction from ordinary non-sealed immutable borrows remains for standard-
  library compatibility and is not a sealed-state guarantee. No security
  workpaper was created, staged, or committed in this repository.

## S2: Explicit runtime capability enforcement and authority isolation (`1.234-beta`)

- **Two paths, one capability model:** existing `@capability`/`@requires`
  compile-time analysis, tokens, attenuation and revocation remain unchanged and
  zero-overhead. Runtime mediation is selected explicitly through
  `capability.bind`, `capability.use runtime(token, "op", resource[, ttl])`
  (desugaring to `capability.use_runtime`) and mediated stdlib wrappers; there
  is no parallel verifier or capability catalog.
- **Policy:** `[capability] runtime = "optional" | "require"` and
  `--capability-runtime=<optional|require>` with precedence CLI > manifest >
  default `optional`. `require` fails closed on static-only catalog calls,
  FFI boundaries and unresolved indirect calls (`NRQ3072`) and on targets
  without a qualified runtime (`NRQ3073`). Reserved `nrq_cap_*` ABI symbols
  are restricted to shipped libraries (`NRQ3074`).
- **Runtime ABI and registry
  (`runtime/include/nirqoba/runtime/capability.h`,
  `runtime/src/capability_runtime.cpp`):** opaque registry-backed handles,
  operation/resource binding, per-grant and inherited lease expiry, monotonic
  attenuation, authority-root mutation linearized against concurrent revoke,
  non-reusable release tombstones, captured filesystem identity with
  open/verify TOCTOU defense, integer token transport with registry validation,
  and mediated filesystem, environment, network and process operations. The
  deployment allow-list `NIRQOBA_NVE_CAPABILITIES` is read once per process and
  denies absent capabilities without fallback.
- **Standard library and compiler:** `lib/std/capability.nrqba` exposes
  `RuntimeCapability`, `bind`, `use_runtime`, `attenuate_runtime`,
  `revoke_runtime`, `status`, `release`, `runtime_supported` and the
  `runtime_handle`/`from_handle`/`runtime_token`/`from_token` handoff
  bridges. `fs`, `env`, `net` and `process` provide the mediated
  `*_runtime` wrappers. Parser/AST desugar the explicit `use runtime` form;
  Sema opts in the handoff bridges and enforces reserved symbols; provenance
  checks compare runtime operation names against the static capability map.
- **Validation (`1.234-beta`, Windows x64 `RelWithDebInfo`):**
  `nirqoba_capability_runtime_test` 15/15 (registry, forgery, token round-trip,
  fs identity/TOCTOU, env/net/process mediation, leases, attenuation, release
  tombstones, concurrent revoke and attenuated child revocation);
  `NveCapability` unit filter 8/8 (including runtime sugar default/explicit
  TTL desugaring); 24/24 `nve_capability_runtime` integration fixtures
  (12 positive, 12 negative) covering allow-list denial, attenuation, TTL,
  env/net/process/thread handoff, zero overhead, IR preservation at raw and
  `-O2 --ipo=aggressive` output, sugar validation, capability mismatch and
  require-mode unsupported/static-only/FFI/indirect rejection. Benchmark
  findings and full qualification details are in `reports/nve-1.234-beta.md`.
- **Platform and non-claims:** implementation is qualified on Windows x86_64
  only; non-Windows targets report unsupported and fail closed. Enforcement
  covers only the reviewed mediated operation catalog; it is not an OS sandbox
  and does not mediate FFI, device/key storage, network listening, process
  arguments/environment/working-directory/inherited handles, or arbitrary
  filesystem operations. Static-only capability paths remain free of runtime
  guards. No threat-related analysis document was created, copied, staged or
  committed in this repository.

## S3: Secret ownership, lifecycle and secure memory completion (`1.242-beta`)

- **Scope and reuse:** S3 completes explicit storage ownership, lifecycle and
  secure-memory boundaries for classified secrets. It reuses the single
  HMMM/CDMM owned-pointer model, the existing cleanup machinery, the
  `memory.secure_allocate`/`secure_zero`/`secure_release` runtime family and
  the Phase 8.2 provenance engine. No parallel ownership category, storage
  class or allocator is introduced.
- **Explicit storage API (`lib/std/secret.nrqba`):**
  `secret.acquire<T>(bytes) -> owned secure T*` returns zero-initialized
  storage from `memory.secure_allocate` (null on allocation failure);
  `secret.zero<T>(borrow mut secure T*, bytes)` clears a prefix through the
  validated runtime entry point; `secret.release<T>(owned secure T*)` consumes
  the owner through `memory.secure_release`; and
  `secret.duplicate<T>(borrow secure T*, bytes) -> owned secure T*` delegates
  to `memory.secure_duplicate<T>` and creates an explicit independent second
  owner for the requested bytes (null source, zero bytes or failed destination
  allocation returns null; the runtime validates the live secure source and
  rejects oversized counts). Zeroing or releasing one owner never affects the
  other.
- **Domains, ownership and lifecycle:** resource-domain forms are
  `owned secure T*`, `borrow mut secure T*` and `borrow secure T*`. Sema
  tracks explicit release and move state on existing symbols and aggregate
  fields, merging only facts that hold on every branch. It rejects real use
  after release, distinct secure use-after-move, double release, release
  through a borrow, release while a borrow is live, wrong-domain release,
  resizing, implicit duplication and access to a released secure field.
  Explicit field release transfers the pointer out and nulls the slot so
  automatic aggregate drop does not double-release. Local owned secure
  pointers receive lexical cleanup on scope exit and early return.
- **Boundaries and flow:** secure storage cannot cross FFI/variadic/external
  boundaries (`NRQ3076`) and cannot remain owned across an `await`
  (`NRQ3039`); capturing closures passed to `thread.spawn` are rejected
  (`NRQ3015`). Direct secret actuals to capture-free thread closures
  propagate into the closure's disclosure obligation; `secret.declassify`
  remains capability-gated and fails closed under `--capability-runtime=require`
  (`NRQ3072`). Secret origin continues through acquired, duplicated,
  returned, wrapper, generic, aggregate-field, list-container, closure-capture
  and direct thread-closure paths, failing closed with `NRQ3060` under
  `--nve-policy=enforce`.
- **Diagnostics:** `NRQ3075` (`kSecretLifecycleViolation`) reports secure
  lifecycle misuse; `NRQ3076` (`kSecureMemoryViolation`) reports secure
  memory crossing a forbidden boundary or violating its domain. Existing
  `NRQ3060`, `NRQ3039`, `NRQ3015` and `NRQ3072` remain as above.
- **Gap-review remediation:** five confirmed S3 review findings are fixed with
  regression coverage: (1) provenance tracks literal allocation sizes through
  joins, summaries and parameter-dependent effects and clears secure
  classification only for a full literal reset matching the tracked size
  (partial, zero-length, dynamic, oversized and unknown resets preserve
  `Origin::Secret`); (2) secure-source facts recurse through casts, both
  conditional branches, secure pointer/pointee and cleanup domains, producers,
  returns, roots and released fields for FFI/`memory.reallocate`/
  `memory.deallocate`; (3) pointee reset/invalidate no longer fall back to the
  pointer variable slot while non-pointee container mutations such as
  `list.list_clear` keep fallback; (4) duplication uses the validated
  `nrq_memory_secure_duplicate` runtime primitive with compiler
  `memory.secure_duplicate<T>` Sema/verifier/lowering/attribute/memory-safety/
  provenance integration and runtime tests; (5) releasing a secure field
  invalidates containing subaggregates, aggregate-base probing is ignored, and
  moving aggregates or array elements containing a released secure field is
  rejected. Validation: `nve_secret_*` 85/85 (45 positive, 40 negative; 20 new
  fixtures), focused filter 124/124, `AllocatorTest` 74/74, `SymbolTableTest`
  4/4.
- **Runtime validation (`runtime/src/allocator_windows.cpp`, mirrored in
  `runtime/src/allocator_linux.cpp`):** secure allocation rejects
  zero-length, zero/unaligned/overflowing requests with null, leaves no
  registry entry and leaves a selected allocator usable after callback failure.
  `secure_zero` rejects null, overflow, untracked/interior, non-secure,
  shared and concurrently racing pointers or oversized ranges and supports
  partial prefixes. `secure_duplicate` returns null for null source, zero
  bytes or allocation failure (clearing source in-flight state), validates a
  live tracked secure source, rejects interior/non-secure/shared/released/
  oversized sources, copies into an independent tracked owner and leaves the
  source unchanged. `secure_release(nullptr)` is a no-op; release validates
  a live tracked secure allocation, zeroes the full original allocation size
  after partial prefix zeroing, then deallocates. Invalid, shared, non-secure,
  double, racing and non-LIFO stack releases fail closed. The global allocator
  registry lock is not held during the deallocation callback.
- **Validation (`1.242-beta`, Windows x64):** `nve_secret_*` integration
  fixtures: **85/85** (45 positive, 40 negative) passing; focused
  `nve_secret_|nve_capability_runtime|resource_fields|secure_allocation|collections_list`
  filter **124/124**; `tests/unit/allocator_test.cpp`: `AllocatorTest`
  **74/74** passing (including zero/bad-alignment/overflow rejection with
  empty registry, callback failure leaving the allocator usable, release
  zeroing the full buffer after partial prefix zero and secure-duplicate
  bounded/invalid-source/failure tests); `SymbolTableTest` **4/4** including
  released-subaggregate invalidation. Raw and `-O2 --ipo=aggressive` IR retain
  `nrq_memory_secure_zero`/`nrq_memory_secure_duplicate`/
  `nrq_memory_secure_release` for explicit lifecycle, scope-exit,
  early-return and stdlib ownership-transfer paths.
  Reproducible benchmark record:
  `benchmarks/nve/results-secret-1.242-beta.json` (methodology in
  `benchmarks/nve/README.md`); full qualification details are in
  `reports/nve-1.242-beta.md`.
- **Limits and non-claims:** there is no universal erasure. Zeroization and
  release cover only bytes in the tracked secure allocation; copies made
  before/during its life, aliases, compiler values, registers, stack spills,
  temporary buffers, allocator caches, external libraries, OS/syscall behavior
  and hardware remain outside the claim. There is no encryption,
  constant-time execution, side-channel protection, memory encryption or
  runtime taint tracking; `classify` does not move ordinary values into
  secure storage or inject cleanup. Linux runtime source mirrors the checks but
  is not compiled or qualified in this milestone; Windows x86_64 remains the
  only qualified target and Debug remains unsupported by design. Known
  clear-failure limitations: the parser does not accept a resource-domain
  qualifier on a `borrow source` return type; generic `secret.*` wrappers
  over aggregate-owned secure pointer fields can fail with a borrow/lifetime
  `NRQ3015` mismatch; and reinitializing an owned field after explicit
  release is rejected by `NRQ3015`. Direct secret payload flow into a
  capture-free thread closure is tracked, but propagation through a nested
  call inside that closure was not confirmed. No threat-related analysis
  document was created, copied, staged or committed in this repository during
  S3.

## S4: Cryptography and secure communication (`1.247-beta`)

- **Scope and reuse:** S4 establishes the cryptography and secure-communication
  standard-library architecture on reviewed platform providers. Existing SHA-
  256/SHA-512 and incremental hashing, TLS client/HTTP networking, Windows
  Schannel and Linux OpenSSL backends, S3 secret ownership/secure memory and S2
  runtime capability enforcement are preserved and extended; no bespoke
  cryptographic algorithm, second TLS stack or application secure-channel
  protocol is introduced.
- **Provider architecture (`runtime/include/nirqoba/runtime/crypto.h`,
  `runtime/src/{crypto_runtime,crypto_windows,crypto_linux}.cpp`):** one C ABI
  selects the provider at compile time: Windows CNG/BCrypt plus Crypt32
  (`windows-cng`, qualified) or Linux OpenSSL source mirror (`openssl`,
  unqualified). Capability discovery (`provider_info`, capability bits),
  explicit `Invalid`/`Unsupported`/`Provider`/`Entropy` errors and fail-closed
  behavior guarantee no runtime fallback or silent downgrade. Diagnostics never
  expose key bytes, provider handles or internal state. Primitives use
  provider hash/HMAC/random/AEAD/signature operations with explicit algorithm
  and length validation.
- **CSPRNG and randomness (`lib/std/random.nrqba`, `lib/std/crypto.nrqba`):**
  `crypto.random_bytes` (0..1 MiB), `random_nonce` (8..64 bytes),
  `new_aead_nonce` (12 bytes) and `random_u64` call the OS/provider CSPRNG and
  return `EntropyFailure` on provider failure without falling back to clocks,
  counters, cycles, Xoshiro256** or any PRNG. `random.secure_bytes`,
  `random.secure_nonce` and `random.secure_u64` forward to the CSPRNG;
  `random.Rng` and deterministic helpers remain explicitly non-cryptographic
  and unchanged. CSPRNG wrapper tests cover uniqueness, boundaries and
  separation from the ordinary PRNG.
- **Primitives and key lifecycle (`lib/std/crypto.nrqba`):** one-shot
  HMAC-SHA256/512, HKDF-SHA256 (RFC 5869, output 1..8160),
  AES-256-GCM seal/open with 12-byte nonce and 16-byte tag, constant-time
  equality, certificate-chain/hostname verification and RSASSA-PSS/SHA-256
  verification (salt length 32, RSA key >= 2048 bits). `crypto.Key` wraps
  provider-backed handles for generate, import, export, key-bound HMAC/AEAD,
  SHA-256 fingerprint, HKDF derivation, rotation, revocation, expiration TTL,
  destruction and `Drop`. Non-exportable keys stay inside the provider
  boundary; expired/revoked/destroyed keys reject use, export and derivation;
  rotation generates the replacement before revoking the old key; destroy
  waits for in-flight operations before freeing storage; concurrency is covered
  by runtime stress tests. Secret material is not returned by formatting,
  diagnostics or error paths. `secret.copy_bytes` bridges ordinary byte lists
  into S3 secure allocations; NVE treats CSPRNG output and key creation as
  secret sources and preserves secret flow through crypto transforms and
  key-bound methods (`NRQ4110`/`NRQ3060`).
- **Secure communication and TLS (`runtime/include/nirqoba/runtime/net.h`,
  `runtime/src/socket_windows.cpp`, `runtime/src/tls_openssl.cpp`,
  `lib/std/tls.nrqba`):** the existing verified TLS client is retained.
  Policy restricts clients to TLS 1.2..TLS 1.3 with strong suite selection
  (`SCH_USE_STRONG_CRYPTO` via Schannel `TLS_PARAMETERS`; OpenSSL security level
  2, explicit strong cipher list/ciphersuites and no renegotiation).
  Certificate-chain and hostname verification are mandatory; expired,
  untrusted, wrong-host and downgrade attempts are rejected. `tls` exposes
  `min_protocol_version`, `max_protocol_version`, `cipher_policy` and
  `policy_summary`. Runtime-mediated TLS adds the `tls.connect` runtime
  operation mapped to `net.connect`, `nrq_cap_tls_connect` and
  `TlsStream.connect_runtime(authority, host, port, config)` bound to the
  exact `host:port`; authority failures map to `TlsError.AuthorityDenied(code)`
  and certificate verification remains enforced. Timeouts cover connect,
  handshake, read and write; closed/Drop cleanup releases native resources.
- **Verification and signature facilities:** explicit-root certificate
  verification rejects wrong host, expired, untrusted, wrong-root, malformed
  and missing inputs; RSA-PSS verification uses the provider and rejects
  tampered messages/signatures, truncated signatures, malformed or weak
  (<2048-bit) public keys. Valid signature verification is documented as
  integrity/key-possession proof only, not proof that signed content is safe.
  CRL/OCSP revocation is not separately configured by Nirqoba.
- **Validation (`1.247-beta`, Windows x64 `RelWithDebInfo`):**
  `CryptoRuntimeTest` **21/21** passing (provider info, SHA-256/512, HMAC
  vectors including empty inputs, RFC 5869 HKDF + zero salt/info case + 8160
  bound, AES-GCM NIST vectors/tamper/buffer checks, constant-time equality,
  CSPRNG validation/uniqueness, certificate negative fixtures, RSA-PSS vector
  and malformed/weak-key rejection, key generate/import/export/use,
  non-exportable keys, key-bound HMAC/AEAD, derivation and TTL expiry bound,
  immediate expiry, import bounds, rotation, concurrent revoke/destroy and
  destroy waiting for in-flight operations). New integration fixtures:
  `std_crypto_primitives`, `std_crypto_keys`, `std_random_secure`,
  `std_crypto_secure_memory`, `std_crypto_bounds_negative`,
  `std_crypto_rsa_pss`, `std_crypto_certificate_negative`,
  `std_tls_policy`, `nve_capability_runtime_tls`,
  `nve_capability_runtime_tls_verify`, `nve_crypto_random_secret_advisory`,
  `nve_crypto_random_secret_flow`, `nve_crypto_key_export_secret_flow`, plus
  existing `std_tls_api` regression. IR/machine checks
  (`benchmarks/crypto/run_ir_check.py`, `results-ir-1.247-beta.json`) retain
  key generate/HMAC/destroy and secure allocate/zero/release call order in
  `-O2` and `-O2 --ipo=aggressive` IR and machine object relocations.
- **Performance:** `benchmarks/crypto/run_benchmark.py` and
  `results-1.247-beta.json` record measured small-message and large/streaming
  SHA-256, HMAC-SHA256, HKDF-SHA256, AES-256-GCM, CSPRNG, key-bound operations,
  key generate/destroy, RSA-PSS verify and verified local TLS handshake/small
  request timings on Windows x64 `RelWithDebInfo`; numbers are single-host
  records, not portable guarantees. See `reports/nve-1.247-beta.md`.
- **Limits and non-claims:** Windows x86_64 is the only qualified target;
  Linux OpenSSL implementation is source-mirrored and compiled but unqualified
  in this milestone; Debug is unsupported by design. Zeroization is
  best-effort only and does not cover registers, stack spills, compiler
  temporaries, caller lists, provider-internal copies or hardware. There is no
  constant-time execution guarantee for surrounding Nirqoba code, no
  password-hashing API, no application-level secure-channel protocol, no
  automatic memory encryption, no separate CRL/OCSP configuration, and no
  hardware-backed key guarantee beyond provider capabilities. No threat-related
  analysis document was created, copied, staged or committed in this repository
  during S4.

## S5: Structured security auditing and tamper evidence (`1.254-beta`)

- **Scope and reuse:** S5 adds structured security evidence for existing
  runtime decisions without changing enforcement policy, diagnostics or
  application behavior. It reuses the S4 provider for SHA-256, HMAC-SHA256 and
  CSPRNG, S2 runtime-capability mediation, S3 secure-memory lifecycle handling
  and the NVE runtime guard/rejection path. Auditing is evidence only: it never
  grants, denies or alters an operation decision.
- **Schema, canonical serialization and catalog
  (`runtime/include/nirqoba/runtime/audit.h`, `runtime/src/audit_schema.*`,
  `lib/std/audit.nrqba`):** configured sinks write versioned canonical JSON
  Lines records with fixed field order, schema version `v:1`, unique
  sequence-derived IDs, wall-clock and monotonic ordering fields, process
  identity, origin/component/category/event, outcome, reason, operation,
  SHA-256-hashed resource, authority, correlation and optional detail sentinels.
  Strict parsing rejects malformed, non-canonical, reordered, duplicate-ID or
  unsupported-version records. Application events are restricted to `app.*`
  origin/component/category; runtime evidence is available only through the
  internal trusted bridge, so application code cannot impersonate runtime
  records.
- **Actual event coverage:** runtime emitters exist for capability
  bind/attenuate/revoke/release/authorization/operation_failed; secret secure
  allocate/allocate-failure/duplicate/release/zero/copy_rejected; crypto key
  generate/import/rotate/revoke/destroy/export-denied/aead-auth-failure/
  certificate-verify-failure/signature-verify-failure/csprng-failure/
  provider-failure; audit init/recovery/rotation/checkpoint/shutdown;
  runtime.init; and NVE runtime guard/rejection/enforcement-error/resource-limit
  paths. Catalog-only names without a current emitter include
  `capability.operation_denied`, `secret.copy`, `secret.declassify`,
  `secret.access_denied`, `crypto.policy_violation`, all `compiler.*`
  entries, `audit.integrity_failure`, `audit.delivery_failure`,
  `audit.rollback_detected`, `audit.truncation_detected`,
  `runtime.shutdown`, `runtime.provider_failure` and
  `runtime.permission_failure`. Compiler diagnostics are not audited in this
  milestone; the catalog is not a claim of comprehensive instrumented coverage.
- **Integrity, authenticity and independent checkpoints
  (`runtime/src/audit_runtime.cpp`):** each record carries an HMAC-SHA256 tag
  chained over the previous MAC using the active record key; key IDs are
  derived from key material; key and anchor-key rotation retain historical
  verification rings. Verification checks retained archives oldest-to-newest
  followed by the active log, canonical parsing, schema version, chain/MAC
  continuity, unique IDs, key availability and configured-anchor agreement.
  Canonical `v:1` signed checkpoints bind log ID, sequence, chain head,
  record-key ID, timestamp and anchor-key ID and are written through temporary
  file + atomic replace + durability sync. `nrq_audit_export_checkpoint` and
  offline verification support independently held checkpoints. With an anchor
  outside an attacker's control, rollback, truncation, deletion gaps and whole
  log replacement are detectable; without an outside anchor, an attacker who
  controls the host, log, anchor and all keys can rewrite them together. No
  anchor yields an explicit unanchored verification result, not a rollback or
  replacement guarantee.
- **Storage, durability, recovery, retention and backpressure
  (`runtime/src/audit_storage_windows.cpp`,
  `runtime/src/audit_storage_linux.cpp` source mirror):** durable append uses
  an exclusive writer lock, one canonical line per record and a flush before
  reporting persistence success (`SYNC_DURABLE`); `SYNC_NONE` leaves records
  in the OS cache. Configuration validates an existing chain, truncates only an
  incomplete torn tail, emits `audit.recovery` and continues the sequence;
  corrupt interior records, MAC/chain mismatches, duplicate IDs and key failures
  are rejected explicitly. Record limits without archives apply counted
  backpressure; archive retention rotates to `<log>.1`, shifts older archives
  and deletes excess archives, making missing history detectable during
  verification as an explicit gap. Storage, permission, lock, checkpoint-write
  and backpressure failures are surfaced through return codes/status; shutdown
  is best-effort and reports failures via degraded status.
- **Required mode and failure behavior:** mandatory trusted events that cannot
  be delivered increment `dropped_mandatory`; in `required_mode` failed
  delivery fails the calling mediated operation with `NRQ_CAP_ERR_AUDIT`
  (`-11`) and marks the sink degraded. Capability revocation/release remain
  fail-safe before audit delivery. Optional application events fail explicitly
  when unconfigured, closed or backpressured and never change unrelated
  operations.
- **Confidentiality and redaction:** records never contain secret contents, raw
  key material, plaintext or sensitive payloads; keys are copied into runtime
  memory and never logged or printed; application/runtime resources are stored
  only as SHA-256 digests; string fields accept safe printable ASCII without
  whitespace, quotes, backslashes or control characters. Environment
  auto-configuration fails closed on malformed values, missing keys or invalid
  retention combinations without creating a log. `audit.forget_keys()`
  best-effort zeroizes active, historical and pending runtime key copies;
  caller/OS/external copies are outside the guarantee.
- **Capability-mediated API and platform integration:** `audit.configure`
  requires `audit.admin` bound to exact `log_path`; `audit.read` requires
  `audit.read` bound to exact `log_path`; `audit.status` requires
  `audit.read` bound to resource `"status"`. Missing, revoked, expired,
  released or mismatched authorities fail closed and produce capability
  authorization/denial or operation-failed evidence into the active sink
  without recursive audit logging for audit operations themselves. The stdlib
  surface is `lib/std/audit.nrqba`; the runtime surface is the C ABI in
  `runtime/include/nirqoba/runtime/audit.h`.
- **Validation (`1.254-beta`, Windows x64 `RelWithDebInfo`):**
  `scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba` succeeded
  and the rebuilt compiler reports `Nirqoba version 1.254-beta`.
  `Audit` unit filter **61/61** (schema, canonical serialization, storage,
  component instrumentation and runtime adversarial/concurrency/recovery/
  checkpoint/configuration cases), dedicated `nirqoba_audit_env_test`
  **passed**, full `nirqoba_capability_runtime_test` **21/21** (including six
  audit/required-mode cases), and focused integration filter `nve_audit_`
  **4/4**. Adjacent regressions passed: `CryptoRuntimeTest` **21/21**,
  `AllocatorTest` **74/74**, and integration filter
  `nve_secret_|nve_capability_runtime|nve_crypto` **114/114**. All checks were
  run after rebuilding the affected binaries against the current runtime.
- **Performance and storage measurements:** reproducible Windows x64 benchmark
  `benchmarks/audit_s5/benchmark.cpp` and recorded
  `results-1.254-beta.json` report nearest-rank p50/p95/p99 batch latency
  samples: unconfigured trusted emit ~665 ns/event; `SYNC_NONE` generation
  ~9.5 µs/event (~105k events/s, p95 27.0 ms per 2,000 events); durable
  persistence ~533 µs/event (~1.88k events/s, 10 batches); verification
  ~72.9 ms for 5,001 records (~68.6k records/s, p95 77.8 ms); storage growth
  ~608 bytes/record; 4-thread emit ~113k events/s (p95 19.6 ms per 2,000
  events); checkpoint median ~0.99 ms (p95 1.63 ms); export+verify median
  ~5.12 ms (p95 5.78 ms). Numbers are single-host observations, not portable
  guarantees.
- **Limits and non-claims:** Windows x86_64 `RelWithDebInfo` is the only
  qualified target; Linux storage/runtime sources are mirrored but unqualified
  in this milestone; Debug is unsupported by design. Local HMAC chains and
  local anchors do not prevent complete log replacement or tampering by an
  attacker who controls every trust anchor, key and checkpoint. Timestamps are
  not protected against clock manipulation; durability depends on device,
  filesystem and OS flush semantics; key zeroization is best-effort. Coverage
  is limited to the emitters listed above, not all uninstrumented runtime,
  compiler or platform components. No threat-related analysis document was
  created, copied, staged or committed in this repository during S5; see
  `docs/stdlib/audit.md` and `reports/nve-1.254-beta.md`.

## S6: Build, supply-chain and artifact security (`1.262-beta`)

- **Scope and reuse:** S6 adds canonical build evidence, signatures and trust
  stores, verification policy, an authenticated anti-rollback state, a project
  dependency lockfile, compiler `lock`/`sign`/`verify` commands, staged build
  evidence, compiler audit events, installer payload/version checks and
  toolchain/CI verification. It reuses the S4 runtime crypto ABI (SHA-256,
  HMAC-SHA256, RSA-PSS verification) and the S5 audit runtime/catalog; no
  parallel crypto, registry, update service or trust architecture was added.
- **Supply-chain kernel
  (`compiler/include/nirqoba/SupplyChain/*.h`,
  `compiler/lib/SupplyChain/*.cpp`):** zero-LLVM static library
  `nirqoba_supply_chain_kernel` implementing one canonical versioned encoding
  (format header, percent-encoded `key=value` body, SHA-256
  `integrity_sha256` footer, canonical re-serialization check, strict bounds
  and duplicate/unknown-field rejection) for provenance, attestation,
  signature, trust store, policy, lockfile, rollback state and artifact
  manifest documents. `EvidenceIO` applies explicit per-document byte bounds,
  rejects symlinks/reparse points and never includes file contents or key
  bytes in errors.
- **Trust distinctions:** integrity (digests/footers), provenance (build
  records), authenticity (HMAC-SHA256 or RSA-PSS signatures verified against an
  explicit trust store with active/revoked states), reproducibility (emitted as
  `not-verified`) and software safety (not claimed) are documented as separate
  properties. Hashing a compromised compiler's output is explicitly not claimed
  to make it safe; provenance is not authentic until signed or bound by a
  signed attestation.
- **Signatures, policy and rollback:** `hmac-sha256-v1` (CLI signing only, raw
  16..64 byte key file, key bytes never printed/stored) and
  `rsa-pss-sha256-v1` (verify only, DER SPKI hex in trust store). Key ids are
  `<prefix>-` plus the first 16 lowercase hex of SHA-256 of the key material.
  Policy gates required provenance, attestation, signature, lockfile and audit
  plus allowed algorithms and `rollback_mode`. `NIRQOBA-ROLLBACK-V1` is
  HMAC-authenticated per product and rejects lower versions and same-version
  different-digest replacements; missing state is epoch 1 on build and rejected
  on verify. Explicit limitation: restoring an older still-authentic state
  within the same trust domain is not detected.
- **Lockfile and dependency pins:** `nirqoba lock` writes
  `NIRQOBA-LOCK-V1` with deterministic tree digests over `Nirqoba.toml` and
  regular files under `src/`/`lib/` (100000-file and depth-32 bounds, symlink
  rejection). `build` auto-checks an existing `Nirqoba.lock`;
  `verify` auto-checks only when both `Nirqoba.toml` and `Nirqoba.lock` are
  in the current directory; explicit `--lockfile`/`--require-lockfile` and
  policy `require_lockfile` are supported. Manifest dependency version/digest
  pin mismatches report `NRQ3077`.
- **CLI and build integration (`compiler/lib/CLI/Driver.cpp`,
  `compiler/lib/Driver/CompilationPipeline.cpp`):** `nirqoba lock`,
  `nirqoba sign` and `nirqoba verify`; `build` and `verify` accept
  `--provenance`, `--attestation`, `--signature`, `--key-file`,
  `--trust-store`, `--policy`, `--lockfile`, `--require-lockfile`,
  `--rollback-state`, `--product` and `--version`. Build evidence is written
  atomically and staged in the same `ArtifactTransaction` as the object and
  executable, so failed builds, evidence write failures (`NRQ5021`) and audit
  refusals publish nothing. Provenance records the compiler digest, source
  revision/worktree state, build configuration, resolved inputs/tools,
  allowlisted environment value hashes and dependency tree digests;
  `reproducibility` is always `not-verified`.
- **Compiler audit integration (`runtime/include/nirqoba/runtime/audit.h`,
  `runtime/src/audit_{schema,runtime}.cpp`):** new
  `nrq_audit_emit_compiler_event` fixes origin/component/category to
  `compiler`, hashes the resource, auto-configures from
  `NIRQOBA_AUDIT_PATH`/`NIRQOBA_AUDIT_KEY` with an `audit.init` record, and
  fails closed on malformed configuration. Eleven `compiler.*` events are
  emitted; four earlier catalog names remain catalog-only and are not claimed.
  Configured audit refusal surfaces as `NRQ5022` and never silently becomes a
  successful security decision; raw keys and environment values are never
  logged.
- **Windows installer (`windows_installer/`, nested repository):** generated
  payload header pins payload SHA-256 and byte size and is verified for both
  embedded and `--payload` buffers before extraction; per-scope
  `DisplayVersion` policy rejects downgrades and malformed labels with an
  administrator bypass, reinstall/upgrade allowed, uninstall-then-older
  allowed. This is integrity and local policy, not code signing; a full
  installer rebuild/UI run was not part of S6 qualification.
- **Linux installer (`linux_installer/`, nested repository):**
  `NRQBPKG2` 56-byte payload footer with SHA-256 (legacy `NRQBPKG1` fails
  closed), bounded `.nirqoba-installed-version` record, version policy checked
  before extraction and before commit, metadata committed atomically with the
  tree and removed by the uninstaller. Per-root policy; no cross-process rename
  lock. Full Linux engine/UI execution is unqualified (no Linux or WSL on the
  qualification host).
- **Toolchain and CI (`scripts/bootstrap.ps1`, `scripts/verify_toolchain.ps1`,
  `scripts/build.ps1`, `scripts/fetch_llvm_linux.sh`,
  `toolchain/versions.lock.json`, `.github/workflows/*`):**
  `toolchain/versions.lock.json` adds the `llvm_linux` archive pin
  (SHA-256 and byte size) and `scripts/fetch_llvm_linux.sh` verifies and
  extracts it fail-closed. `scripts/bootstrap.ps1` records locally observed
  `inputDigests` in gitignored `toolchain/toolchain.json`;
  `scripts/verify_toolchain.ps1` checks lock/schema, resolved paths, required
  files, version minimums and every digest; `scripts/build.ps1` refuses to
  build with an unverified toolchain (exit `4`). Workflows set top-level
  `permissions: contents: read`, `persist-credentials: false`, use the fetch
  script and verify the toolchain explicitly. Actions remain major-tag
  referenced and apt/pip packages are not hash-pinned; digests are local
  integrity observations, not signatures, and cover only the listed files.
- **Diagnostics:** `NRQ3077` dependency pin violation; `NRQ5017` policy
  violation; `NRQ5018` verification failed; `NRQ5019` lockfile mismatch;
  `NRQ5020` rollback rejected; `NRQ5021` evidence write failed; `NRQ5022`
  audit failed. New-command usage errors report `NRQ5002` and exit `2`;
  verification and evidence failures exit `1`.
- **Validation (`1.262-beta`, Windows x64 `RelWithDebInfo`):** focused
  `SupplyChain` unit filter **29/29**; `CliTest` **32/32**; standalone
  `nirqoba_supply_chain_cli_test.exe` **12 scenarios passed** (lock, sign,
  verify, policy, trust revocation, rollback, audit-failure and offline cases);
  `nirqoba_audit_env_test.exe` **passed**; `InstallerSafetyTest` **9/9**;
  Linux installer Python tooling tests **13/13**, C++ `Sha256` matched Python
  `hashlib` on 15 vectors and the extracted version-policy checks passed under
  MinGW g++ on Windows; toolchain bootstrap/verify passed with 5 recorded input
  digests and 5 tamper fixtures (hash drift, short size, missing digests,
  version mismatch, prefix mismatch) exited `1`; fetch-script mirror tests
  failed closed on wrong SHA-256 and extraction failure with no SDK left;
  `scripts/build.ps1` verified the toolchain before building
  `nirqoba_supply_chain_kernel`. Full installer executables were not rebuilt
  or run end-to-end; Windows installer C++ compile check passed.
- **Limits and non-claims:** Windows x86_64 `RelWithDebInfo` is the only
  qualified compiler target; Linux installers and Linux CI runs are unqualified;
  Debug is unsupported by design. No reproducible-build claim
  (`reproducibility=not-verified`), no software-safety or compiler-trust
  claim from hashing, no anti-rollback claim against an attacker controlling
  state storage or restoring a complete older authentic state, and no claim
  that local trust stores, policies or HMAC keys resist an attacker who can
  rewrite them. Evidence path checks and the rollback state update are not
  atomic against a local attacker able to swap files between check and use.
  Coverage is limited to the eleven emitted `compiler.*` events; the other
  four catalog names remain reserved, and uninstrumented compiler paths produce
  no audit events. No threat-related analysis document was created, copied,
  staged or committed in this repository during S6; see
  `docs/nve/SUPPLY_CHAIN_DESIGN.md`, `docs/compiler/supply-chain-cli.md`,
  `docs/compiler/toolchain-integrity.md`,
  `docs/compiler/installer-integrity.md` and `reports/nve-1.262-beta.md`.


## S7: Execution isolation and process boundary security (`1.268-beta`)

- **Scope and opt-in model:** S7 adds an explicitly opt-in execution-isolation
  boundary for child process trees. Ordinary `nrq_process_*` launches and
  `process.Command.spawn` / `run` are unchanged and incur no isolation work.
  A policy applies only through `nrq_process_spawn_isolated` or the stdlib
  `spawn_isolated` / `run_isolated` wrappers. The policy is copied at spawn
  time; mutating or freeing it does not change a running boundary.
- **Policy model and ABI (`runtime/include/nirqoba/runtime/isolation.h`,
  `runtime/src/isolation_common.cpp`):** opaque policy with secure defaults
  (environment cleared, max processes `1`, 16 MiB per-stream output cap,
  network allowed, no wall/memory/CPU limit, no launch roots). Controls cover
  environment mode, network mode, wall timeout, memory limit, CPU limit,
  process limit, per-stream output cap and filesystem launch roots. Invalid
  shapes return negative `-NRQ_ISO_ERR_*` values. `nrq_isolation_guarantees`
  reports the controls enforced by the current build; `nrq_isolation_available`
  reports implementation presence. `nrq_isolation_process_info` returns
  boundary/accounting state for isolated handles and `-NRQ_ISO_ERR_INVALID` for
  ordinary handles.
- **Fail-closed network deny:** `NRQ_ISO_NETWORK_DENY` is not claimed on
  Windows x64 or the Linux mirror because no qualified OS network-deny primitive
  is implemented. Policy validation and spawn reject it with
  `-NRQ_ISO_ERR_UNSUPPORTED` before launch instead of silently weakening the
  boundary. S2 network capability mediation remains a separate layer.
- **Filesystem launch roots:** roots are lexical absolute paths (relative roots
  resolved against the parent working directory) with read/write bits. They
  reject empty/overlong paths, NUL bytes and `..` traversal, validate prefix
  boundaries and reject symlink/reparse-point components on Windows. They
  constrain launch inputs (executable, working directory, output redirection)
  only and are explicitly not an OS filesystem jail.
- **Windows x64 enforcement (`runtime/src/process_windows.cpp`):** each
  isolated child is created suspended with an explicit handle inheritance list
  (stdio handles only; unrelated inheritable parent handles excluded), assigned
  to a per-child Job Object with `KILL_ON_JOB_CLOSE`, process-limit,
  process/job memory and user-time limits and UI restrictions, then resumed. A
  parent-side watchdog enforces wall-clock timeout; per-stream output caps
  bound captured output; CPU-limit job termination (`STATUS_QUOTA_EXCEEDED`,
  `0xC0000044`) is classified only when a CPU limit was requested. Failed
  launches leave no child running.
- **Linux source mirror (`runtime/src/process_linux.cpp`):** mirrors policy
  validation and enforcement shape using `setsid`, `PR_SET_PDEATHSIG`,
  `PR_SET_NO_NEW_PRIVS`, `setrlimit` (address space, CPU, file size, process
  count), process-group kill, wall/output watchdogs, launch-root checks, audit
  events and boundary info. It is **not compiled, run or qualified** on the
  Windows validation host; no namespace, seccomp or cgroup isolation is
  implemented. Linux isolation is unqualified until tested on Linux.
- **Runtime capability integration (`runtime/src/capability_runtime.cpp`,
  `runtime/include/nirqoba/runtime/capability.h`):** new operation
  `process.run.isolated` mapped to capability `process.exec`.
  `nrq_cap_process_run_isolated` binds the exact program, copies the isolation
  policy, launches through the isolated path and polls the live authority lease
  while the child runs. Revoke, release or expiry during a run terminates the
  isolated tree, emits `runtime.isolation_capability_revoked` and returns the
  negative authority status. No capability handle is inherited by the child.
- **Stdlib (`lib/std/isolation.nrqba`, `lib/std/process.nrqba`):**
  `isolation.Policy`, `IsolationBoundaryInfo`, environment/network/filesystem
  constants, guarantee bits, termination reasons and boundary-flag helpers with
  `info_has`; `process.Command.spawn_isolated` / `run_isolated`, free
  `process.run_isolated` and capability-mediated `process.run_isolated_runtime`;
  `Process.boundary_info`.
- **Audit integration (`runtime/src/audit_schema.cpp`,
  `runtime/src/isolation_internal.h`):** eight `runtime.isolation_*` catalog
  names. Emitted through the trusted runtime audit path on Windows and the
  Linux source mirror: `isolation_policy_denied`, `isolation_launch`
  (transition and success), `isolation_launch_failed`,
  `isolation_limit_exceeded`, `isolation_capability_revoked` and
  `isolation_cleanup`. Reserved catalog-only: `isolation_terminated` and
  `isolation_verification_failure`. In required audit mode, required event
  delivery failure before/after launch fails closed with
  `-NRQ_ISO_ERR_AUDIT`. Environment values and secrets are never logged.
- **FFI/native boundary:** FFI and native code remain trusted in-process code;
  the NVE verifier does not contain untrusted native code. Process isolation is
  the boundary that contains code running in the child, not a sandbox for the
  parent process.
- **Benchmark (`benchmarks/isolation_runtime/`):** Windows x64
  `RelWithDebInfo` null-child spawn+wait recorded in
  `benchmarks/isolation_runtime/results-1.268-beta.json`: ordinary launch mean
  ~25.27 ms, isolated default mean ~30.61 ms, isolated with limits mean
  ~28.99 ms, isolated captured-stdio mean ~30.95 ms; policy create+validate+
  free ~0.000032 ms. Repeat runs showed the isolated delta varying between
  roughly 2.5 ms and 5.3 ms on the test host; process startup dominates.
- **Validation (`1.268-beta`, Windows x64 `RelWithDebInfo`):**
  `IsolationTest` **17/17** (the harness filter is substring-based, so the
  `IsolationTest.` filter also runs two pre-existing `GcIsolationTest` tests:
  19/19 total); `CapabilityRuntimeTest.ProcessRunIsolated` **8/8**
  (capture/binding, fail-closed invalid/unsupported, revoke, revocation audit,
  expiry, release, expired lease and wrong-resource denial); audit isolation
  tests **5/5** (redaction, required-mode fail-closed, failed-launch,
  limit/cleanup and ordinary-spawn no-isolation evidence). Coverage includes
  default validation and fail-closed network deny, environment
  clearing/inheritance and explicit command overrides, output cap and
  per-stream independence, wall timeout, process limit, CPU limit
  classification, memory limit, launch roots (including write-bit and
  reparse-point requirements), boundary info and policy copy, handle-inheritance
  exclusion, failed-launch cleanup and ordinary-path preservation. The Linux mirror was
  not built or run.
- **Limits and non-claims:** Windows x86_64 `RelWithDebInfo` is the only
  qualified platform for S7; Linux enforcement is source-mirrored and
  unqualified. Isolation is not a sandbox against hostile parent native/FFI
  code, not an OS filesystem jail, not network deny, and not namespace/
  seccomp/cgroup isolation. Wall timeout and output caps are runtime-enforced
  and depend on the parent staying alive and scheduled. CPU-limit termination
  latency is OS-dependent (observed several seconds for a 200 ms limit on
  Windows). Capability mediation covers the single mediated isolated launch;
  descendants are governed by the isolation policy only. See
  `docs/nve/EXECUTION_ISOLATION_DESIGN.md`,
  `docs/runtime/execution-isolation.md`, `docs/stdlib/isolation.md` and
  `reports/nve-1.268-beta.md`.

## S8: Secure IPC and inter-process trust (`1.276-beta`)

- **Scope and opt-in model:** S8 adds an explicit local-only authenticated IPC
  layer behind `runtime/include/nirqoba/runtime/ipc.h`. Ordinary process,
  pipe, socket, networking and shared-memory APIs keep their historical
  behavior; callers opt in with an explicit `Trust`, `Server` or `Session`.
  S8 provides authenticated transport, OS-observed peer identity, integrity
  protection, replay/ordering protection, key rotation, session lifecycle,
  capability delegation and audit integration. It does **not** provide
  confidentiality or encryption, and shared memory / zero-copy is explicitly
  evaluated as not implemented.
- **Transport architecture:** the internal `runtime/src/ipc_transport.h`
  contract has two platform backends. Windows x64
  (`ipc_transport_windows.cpp`, qualified) uses local named pipes under
  `\.\pipe\<endpoint_name>` with a current-user-SID plus SYSTEM DACL,
  `PIPE_REJECT_REMOTE_CLIENTS`, first-pipe-instance protection, a pre-created
  next instance and overlapped I/O with cancellation and bounded timeouts.
  The Linux mirror (`ipc_transport_linux.cpp`, **source-only and unqualified**)
  uses `/tmp/nirqoba-ipc-<uid>/` mode `0700`, sockets mode `0600`, `SO_PEERCRED`
  and `/proc/<pid>/exe` hashing. Partial reads/writes, interruption, timeout,
  close/free ownership and abrupt-disconnect cleanup are handled explicitly.
- **Authentication and sessions:** `nrq_ipc_trust_create` copies a required
  32-byte channel key plus optional OS identity pins and
  `NRQ_IPC_TRUST_SAME_USER`; unknown flags and malformed pins are rejected.
  The `Hello`/`Challenge`/`ClientAuth`/`Ready` handshake binds endpoint,
  nonces, both OS identities, timeout and max payload into a canonical
  transcript; both proofs use HMAC-SHA256 with distinct domain prefixes. The
  server/client identity payload must equal the OS-observed identity
  (PID/user/SID or uid/executable SHA-256; unavailable identity fails closed).
  HKDF-SHA256 derives fresh direction keys imported as non-exportable S4
  provider handles; the public 16-byte session ID comes from a domain-separated
  transcript hash. Sessions enforce negotiated timeout (default 60 s, max 24 h),
  max sessions per server (default 16, max 256), status flags, graceful close,
  immediate revoke, expiry, peer-closed and abrupt-disconnect cleanup, and
  never reuse stale session IDs or keys across reconnection.
- **Framing and parser safety:** canonical version-1 big-endian 44-byte header
  (`NRQI`, version, type, flags=0, epoch, u64 sequence, 16-byte session ID,
  u32 payload length, reserved=0), payload up to 65536 bytes and 32-byte
  HMAC-SHA256 tag (max frame 65612 bytes). A bounded `Reader` validates every
  length before allocation, rejects trailing bytes, unknown versions/types,
  non-zero flags/reserved bits and oversized or truncated input. Handshake
  payloads are capped at 2048 bytes; paths at 4096 bytes without NUL;
  endpoint names 8..96 bytes starting `nirqoba-`.
- **Replay, ordering and key rotation:** per-direction strict sequence
  (from 1) and epoch (from 1) guards cover all control and data frames;
  duplicate/stale epochs return `-NRQ_IPC_ERR_REPLAY`, gaps return
  `-NRQ_IPC_ERR_ORDER`, future epochs/malformed states are protocol errors and
  violations fail the session closed. Client-initiated `RekeyInit`/`RekeyAck`
  rotates both direction keys via HKDF-SHA256 from current keys with
  session-bound nonces, increments epoch, keeps sequence monotonic and rejects
  late old-epoch frames. Server sessions reject client rotate as unsupported.
- **Capability delegation:** server sessions attenuate an existing S2
  runtime authority for `fs.read_text` or `fs.write_text` with
  `nrq_cap_attenuate`, store the child handle locally under a fresh CSPRNG
  64-bit identifier (max 64 per session) and serve `DelegRead`/`DelegWrite` via
  `DelegResult` inside receive. Only the identifier crosses the channel; it
  has no authority in another session/process and is released on close, revoke,
  expiry or free. Parent revocation/expiry, operation and exact path checks
  remain enforced by S2. S2 registers `ipc.listen` and `ipc.connect` operations
  with `nrq_cap_ipc_server_create` / `nrq_cap_ipc_connect`; low-level
  `nrq_ipc_*` calls remain unmediated explicit API.
- **S7 isolation integration:** isolated children can connect through the
  explicit trust/capability API without inheriting IPC or capability handles;
  S7 Job Object, environment, launch-root and cleanup behavior is unchanged.
  Parent termination closes its handles and peers observe closure; server and
  payload limits bound IPC resources; channels stay local-only. IPC
  authentication does not sandbox an unrestricted process.
- **Shared memory / zero-copy:** explicitly not implemented. Copy-based bounded
  messages and stdlib-owned byte lists are used; no guarantee bit is claimed.
- **Audit integration:** fifteen `runtime.ipc_*` catalog events are all
  emitted through the trusted S5 runtime path: `ipc_listen`,
  `ipc_connect_attempt`, `ipc_auth_success`, `ipc_auth_failed`,
  `ipc_session_established`, `ipc_integrity_failure`, `ipc_replay_rejected`,
  `ipc_message_rejected`, `ipc_key_rotated`, `ipc_delegation_granted`,
  `ipc_delegation_denied`, `ipc_delegation_used`, `ipc_session_revoked`,
  `ipc_session_closed`, `ipc_session_expired`. Resources are hashed; keys,
  nonces, credentials and payload contents are never logged. Required-mode
  delivery failure fails closed with `-NRQ_IPC_ERR_AUDIT` and is tested.
- **Stdlib and integration:** `lib/std/ipc.nrqba` provides trust constants,
  `Trust`, `Server`, `Session`, messaging, status, peer identity, session ID,
  rotation, revoke/close, delegation and runtime-mediated listen/connect
  wrappers with `Drop` cleanup. Integration fixtures `nve_ipc_stdlib` and
  `nve_ipc_runtime_mediation` pass on Windows x64; the compiler runtime
  operation catalog maps `ipc.listen`/`ipc.connect` and mediated wrappers.
- **Benchmark (`benchmarks/ipc/`):** Windows x64 `RelWithDebInfo` results in
  `results-1.276-beta.json`: header encode+decode ~12.7 ns, frame
  HMAC-SHA256 ~1.73 us (1 KiB), handshake proof ~3.22 us, HKDF derivation
  ~10.3 us, replay guard ~3.6 ns, delegation codec ~1.01 us, handshake p50
  ~0.25 ms / p99 ~1.15 ms, 1 KiB messages ~9.2 us (~108k/s), 64 KiB messages
  ~161 us (~6.2k/s).
- **Validation:** protocol unit tests **7/7**, IPC runtime/adversarial tests
  **15/15**, dedicated required-audit fail-closed executable return code 0,
  integration fixtures 2/2. See `reports/nve-1.276-beta.md` for exact commands
  and results.
- **Limits and non-claims:** Windows x86_64 `RelWithDebInfo` is the only
  qualified platform; Linux transport is uncompiled/unqualified source mirror;
  Debug not qualified. Integrity/authenticity only, no encryption; no shared
  memory/zero-copy; no sandbox claim; OS/admin/SYSTEM or same-user attackers
  with key or process-memory access are inside or can bypass the boundary;
  one outstanding delegated request per session; only two filesystem
  delegation operations; audit is evidence, not policy. See
  `docs/nve/IPC_ARCHITECTURE.md`, `docs/nve/IPC_PROTOCOL.md`,
  `docs/nve/IPC_SESSIONS.md`, `docs/nve/IPC_DELEGATION.md`,
  `docs/runtime/secure-ipc.md`, `docs/stdlib/ipc.md`,
  `benchmarks/ipc/README.md` and `reports/nve-1.276-beta.md`.

## S9: Runtime resilience and fault tolerance (`1.279-beta`)

S9 extends the existing scheduler task, cancel-token, timer and runtime
authority layers instead of adding a parallel task or policy framework. The
public C ABI is `runtime/include/nirqoba/runtime/resilience.h`; implementation
is in `runtime/src/resilience_{deadline,cancel,task,supervisor,admission,queue,recovery}.cpp`
with shared audit/label helpers in `runtime/src/resilience_internal.h` and
scheduler-side task deadline/cancellation integration in `runtime/src/scheduler.cpp`.

- **Deadlines and task lifecycle:** monotonic absolute deadlines with
  `HAS`/no-deadline spelling, saturation at `INT64_MAX`, inheritance and
  narrowing that never extends a parent bound; task identity, synchronized
  status snapshots, sticky reasoned cancellation requests distinct from the
  terminal state, completed-only result bits, deadline watcher arming with
  rollback on arm failure, deadline classification (`TIMED_OUT` / `DEADLINE`)
  and fail-closed inherited-deadline arming during nested spawn.
- **Cancellation scopes:** root/child scopes over existing cancel tokens with
  sticky first reason, parent-first propagation, bound live tasks (max 64 per
  scope, idempotent duplicate bind), parent detach on destroy, and `-STATE`
  refusal while propagation is active or a token waiter is blocked.
- **Supervision:** validated policy bounds (children 1..256, restarts per child
  <= 64, total <= 4096, backoff max <= 600000 ms), restart flags require
  explicit `RESTART_IDEMPOTENT` and a non-null factory, containment cancels
  siblings, bounded per-child/total restart budgets with exponential backoff,
  registry temporary references for concurrent operations, abandoned
  replacement cancellation, gathered shutdown cleanup, and required-audit
  blocked restarts failing closed with `-AUDIT`. Restart counters are attempts,
  not verified recovery, and replacement tasks never inherit authority/secrets.
- **Admission and bounded queue:** explicit admission state machine
  `NORMAL -> DEGRADED -> RECOVERING -> NORMAL` with bounded pending waits,
  degradation waking waiters, rejection counters and required-audit
  fail-closed transitions/rejections; bounded FIFO queue (`1..65536`) with
  cancellation-aware bounded waits, push-only backpressure rejection counting,
  balanced waiters and destroy refusal while waiters remain.
- **Recovery and authority gates:** classification-only recovery plans (never
  auto-retry started/partial/completed/unknown or security-sensitive work;
  explicit cancellation never retried; race/transient retry requires fresh
  task, backoff, audit and authority check for IPC) and live authority checks
  for S2 capability status, S4 key status, S5 audit health, S8 IPC session
  status, S3 secret ownership and S7 isolation boundaries. Denials map to
  stable `NRQ_RESILIENCE_ERR_*` values, hash domain labels through S5 and never
  log handles/secrets/payloads; required-audit failure while emitting a denial
  converts the result to `-AUDIT`.
- **Audit integration:** `runtime/src/audit_schema.cpp` adds 16
  `runtime.resilience_*` names; 14 are emitted by runtime paths and 2
  (`runtime.resilience_corruption_detected`, `runtime.resilience_cleanup`) are
  reserved catalog-only names without fake emitters. Events use the trusted S5
  runtime path, opaque resources and stable operation names.
- **Stdlib and `tmr<T>`:** `lib/std/resilience.nrqba` wraps the ABI with
  `CancelScope`, `Admission`, `Queue`, `Supervisor`, deadlines, task helpers,
  recovery and authority helpers and Drop cleanup. `lib/std/resource.nrqba`
  preserves historical `tmr<T>` statuses `0..6` and adds status `7` cancelled /
  `8` failed, explicit `state`, `category`, `cancel_reason`, `error_code`, and
  active/completed/failed/cancelled/timed-out constructors, predicates,
  accessors and propagation. The checked-in `nve_resilience_tmr` fixture
  exercises the stdlib and `tmr<T>` semantics.
- **Validation (Windows x64 `RelWithDebInfo`):** focused suites
  `ResilienceDeadlineTest` 7/7, `ResilienceTaskTest` 10/10,
  `ResilienceCancelScopeTest` 9/9, `ResilienceSupervisorTest` 12/12,
  `ResilienceAdmissionTest` 8/8, `ResilienceQueueTest` 6/6,
  `ResilienceRecoveryTest` 8/8, `AuditSchemaTest` 7/7,
  `AuditComponentsTest` 11/11 (including three S9 resilience emission tests)
  and dedicated `nirqoba_resilience_authority_test` 9/9; integration
  `nve_resilience_tmr` 1/1; regression `SchedulerTest` 52/52,
  `CancelTest` 23/23 and `NveResource` 23/23; full unit suite 1713/1713 and
  auxiliary CTest targets 6/6. See `reports/nve-1.279-beta.md` for exact
  commands, repeated-run notes and limits.
- **Limits and non-claims:** Windows x86_64 `RelWithDebInfo` only is qualified;
  Linux resilience sources are mirrored in the build list but uncompiled and
  unqualified; Debug not qualified. Cancellation is cooperative, deadlines do
  not preempt arbitrary code or FFI, there is no hard real-time or universal
  termination/liveness claim, recovery plans are classification only and do
  not prove recovery, restarted tasks must explicitly reacquire authority, and
  S9 does not add update/deployment, authorization redesign, application-state
  recovery, distributed orchestration or S7/S8 replacements.



## S10: Platform security and privilege boundaries (`1.283-beta`)

S10 adds an explicit, fail-closed platform-security layer behind
`runtime/include/nirqoba/runtime/platform_security.h`, implemented with
Windows-native calls in `runtime/src/platform_security_{common,windows,file_windows}.cpp`
and integrated into `runtime/src/process_windows.cpp`. It complements S2/S5/S7/S8/S9
rather than replacing them.

- **Platform and guarantees:** `nrq_platform_security_available()` is `1` on
  Windows x64 (qualified) and `0` elsewhere; guarantees report the OS-enforced
  mechanisms actually used (process identity, token duplication, restricted
  token, low integrity, explicit image path, handle inheritance, environment
  filtering, file identity, reparse rejection, secure temp files and restricted
  privileges). The non-Windows backend
  (`runtime/src/platform_security_unsupported.cpp`) is compiled into the Linux
  build list and returns `-NRQ_PLATFORM_ERR_UNSUPPORTED` for every operation
  with zero guarantees and platform name `linux-unsupported`; Linux is not
  compiled or tested for S10 and is unqualified.
- **Policy and fail-closed features:** opaque `NrqPlatformPolicy` with
  `enabled` and `required` masks for restricted token, low integrity, sensitive
  environment stripping, environment clearing, absolute image requirement and
  strict handle list. Effective features are `requested & supported`; unknown
  bits fail with `-POLICY` and required-but-unavailable features fail closed
  with `-UNSUPPORTED` before any child is created.
- **Durable process identity:** PID + creation time + executable path hash +
  image volume/file index/size/content hash + user SID + integrity/elevation
  classification. `nrq_platform_identity_from_process` resolves runtime-owned
  handles through a live registry and rejects exited/unknown/freed handles;
  `nrq_platform_identity_revalidate` rejects PID reuse, image replacement and
  termination without caching decisions.
- **Tokens and privileges:** duplicated owned tokens, restricted-token creation
  with `DISABLE_MAX_PRIVILEGE | LUA_TOKEN` and current-user restricting SID,
  optional low mandatory integrity, query flags/counts, named privilege removal,
  idempotent free that never closes the process's original token.
- **Secure process creation:** `nrq_platform_process_spawn` applies the policy
  over the existing command/stdio/pipe machinery with absolute image
  resolution, reparse/non-regular rejection, environment filtering/clearing,
  explicit handle-list inheritance, optional restricted/low-integrity token and
  applied-feature reporting; failures leave no child.
  `nrq_platform_process_spawn_isolated` combines validated S7 and S10 policies
  in one launch. Ordinary `nrq_process_*` launches are unchanged.
- **Environment and filesystem boundaries:**
  `nrq_platform_environment_name_is_sensitive`/`is_loader` classify names
  without revealing values; `nrq_platform_file_open_secure` rejects traversal,
  device paths, reparse components, directories and non-regular files, opens
  with `FILE_FLAG_OPEN_REPARSE_POINT` and read-only sharing, and returns
  handle-based identity; `nrq_platform_file_open_verified` enforces expected
  identity; temporary files use `CREATE_NEW` and delete-pending
  (`FileDispositionInfo`) so the path cannot be reopened while any handle is
  open and the file is removed when the last handle closes or the process exits;
  `nrq_platform_path_validate` is advisory lexical validation.
- **S2 integration:** operation `process.run.secure` (capability
  `process.exec`) with `nrq_cap_process_run_secure`; mandatory platform policy,
  optional S7 isolation policy, exact-program binding, live lease polling and
  runtime-owned tree termination on revoke/release/expiry. The compiler runtime
  operation catalog recognizes `process.run.isolated` and
  `process.run.secure`.
- **Audit integration:** `runtime/src/audit_schema.cpp` adds 16
  `runtime.platform_*` names. Fourteen are emitted through the trusted S5 path
  with fixed labels/counts/hashed resources and no secrets, SIDs, token contents
  or environment values; `runtime.platform_cleanup` and
  `runtime.platform_corruption_detected` are reserved catalog-only names
  verified not emitted. Required-mode delivery failure blocks token creation,
  secure launch, file open and identity capture with `-AUDIT`.
- **Validation (Windows x64 `RelWithDebInfo`):** `PlatformSecurityTest`
  16/16 (including identity mutation/PID-reuse/exited/freed-handle,
  restricted/low-integrity launch, environment clearing/stripping, combined
  S7+S10 launch, file identity/verified open/reparse rejection, temp-file
  delete-pending and audit/required-audit tests), `CapabilityRuntimeTest`
  31/31 (including two `ProcessRunSecure` tests), `AuditSchemaTest` 8/8,
  `AuditComponentsTest` 11/11, `IsolationTest` 19/19, full unit suite
  1730/1730 and auxiliary CTest targets 6/6. See
  `reports/nve-1.283-beta.md` for exact results, limits and non-claims.
- **Limits and non-claims:** Windows x64 `RelWithDebInfo` only is qualified;
  non-Windows returns unsupported and Linux is not compiled/tested. S10 is not
  a complete sandbox, filesystem jail, network policy or protection against
  administrators, `LocalSystem`, a compromised host/runtime or same-user
  process-memory access. No new S10 benchmark was added. See
  `docs/runtime/platform-security.md` and `reports/nve-1.283-beta.md`.

## S11: Security verification and assurance (`1.287-beta`)

S11 adds an evidence-backed assurance view over the existing NVE verification
records, explicit record-invariant validation and per-function MLIR metadata
checks across the existing compiler pipeline. It adds no parallel verifier, no
new security framework, no runtime monitor and no duplicate analysis pass.

- **Guarantee vocabulary:** `compiler/include/nirqoba/NVE/Assurance.h` and
  `lib/NVE/Assurance.cpp` add `GuaranteeClass` (`compile_time_proven`,
  `compile_time_rejected`, `runtime_enforced`, `assumed_precondition`,
  `external_boundary`, `advisory_unproven`, `unsupported_unqualified`,
  `vacuously_proven`), `guarantee_class_name`, deterministic
  `classify_obligation` precedence and `build_assurance_inventory` /
  `format_assurance_inventory`. Warnings are not enforcement, audit is not
  prevention, assumptions and external trust are never promoted to proofs, and
  passing tests are not universal proof.
- **Verbose assurance inventory:** under `--verbose` the pipeline prints one
  `assurance:` line after the existing `nve:` summary. It is reporting only;
  no code generation, manifest or `--ignore-warnings` behavior changes.
- **Record invariants:** `validate_verification_record` and
  `validate_verification_records` in `VerificationIR.h/.cpp` reject zero or
  duplicate obligation ids, empty/mismatched function symbols, missing source
  expressions, missing contract identity/scope and proven/non-proven
  failure-category disagreement. `encode_manifest`/`decode_manifest` remain
  lossless codecs. The static verifier validates every record it produces and
  fixes `runtime_enforced` summary accumulation; the TIR verifier validates
  records after the existing `NRQ3053` table/marker checks. Invariant
  violations are reported as error `NRQ3078` (rendered with NVE help and never
  suppressed as a warning); `NRQ3053` remains the staging-integrity
  diagnostic.
- **Per-function MLIR checks:** `collect_mlir_nve_obligations` and
  `compare_mlir_nve_obligations` decode `nirqoba.nve_obligations` on functions
  and reject malformed/digest-failing, empty, mixed-function and duplicate
  attributes; `CompilationPipeline` compares them against the static engine's
  per-function records at MLIR translation, the MLIR optimization pipeline and
  the MLIR lowering pipeline, failing with `NRQ3053` on missing, changed or
  unexpected functions. Module-manifest checks stay unchanged.
- **Tests (Windows x64 `RelWithDebInfo`):** `NveAssurance` 15/15,
  `NveMlirObligations` 4/4, integration `nve_assurance_` 5/5 (verbose static,
  verbose runtime, verbose `--ignore-warnings`, `-O2` metadata and
  `--emit=mlir` per-function obligations), full unit suite and auxiliary CTest
  re-run. Exact counts are in `reports/nve-1.287-beta.md`.
- **Limits and non-claims:** Windows x64 `RelWithDebInfo` only is qualified;
  Linux/macOS are not compiled or executed for S11 and remain unqualified.
  Classification is only as precise as the underlying NVE records; S11 adds no
  universal proof, no runtime monitoring, no new benchmark and no replacement
  for S2-S10 runtime/platform guarantees. See
  `docs/nve/SECURITY_ASSURANCE_ARCHITECTURE.md` and
  `reports/nve-1.287-beta.md`.

## S12: Deep security hardening and boundary closure (`1.289-beta`)

S12 closes enforcement, lifecycle and hostile-input gaps across existing
S2-S11 boundaries. It adds no new security framework, runtime monitor,
parallel verifier, replacement crypto provider or universal-hardening claim,
and does not change S11 guarantee classifications.

- **Defaults, policy and audit:** required audit configuration with missing
  required fields fails closed; verification failure clears stale anchor
  status; audit storage rejects reparse targets and bounds read allocation
  failures; key API allocation failures are contained and transient keys are
  wiped. Local audit remains tamper-evident, not independently anchored or
  tamper-proof, and audit events remain evidence rather than enforcement.
- **Platform, capability, crypto and isolation:** per-handle platform file
  operations and token handles are serialized against close/free; null SID
  pointers are guarded; identity and path namespace gaps are closed.
  Capability resource copies and ABI failures are contained and overflowing
  leases are rejected; key rotation inserts the replacement before revoking
  the old key; HKDF/key generation allocation failures are contained; provider
  inputs are bounded and authenticated plaintext is staged separately;
  filesystem isolation requires absolute roots, rejects namespaces and bounds
  launch-root lists.
- **IPC, resilience and runtime:** IPC rejects zero nonces and session
  identifiers, hardens trust material/HMAC key lifetime and connection close,
  and the Linux transport mirror validates endpoint names (source-only,
  unqualified). Concurrent supervisor poll/wait schedules one restart without
  leaking a replacement handle; environment reads retry a bounded number of
  times when a value changes between measurement and copy.
- **Compiler, NVE and supply chain:** non-canonical verification manifests are
  rejected; TV manifests and artifacts reject malformed counts, record widths
  and overflow-prone bounds arithmetic; canonical-writer size bounds are
  enforced and rollback version suffixes are strict; FFI/dependency metadata
  rejects embedded footers, duplicate fields and definitions, truncating
  alignment, oversized input and long lines, bounds file reads and walks every
  AST form. Evidence, scaffold and staging paths use exclusive no-follow
  creation; dependency info and artifacts are written atomically; trailing
  separators are normalized; Windows children inherit only standard handles.
  Supply-chain reads are handle-based and reject device aliases and reparse
  source roots; temporary HMAC key buffers are wiped.
- **Tests (Windows x64 `RelWithDebInfo`):** full unit suite 1768/1768,
  auxiliary CTest 6/6, integration `nve_assurance_` 5/5, existing `nve_`
  regression 508/509 with the one pre-existing unrelated
  `positive/nve_capability_runtime_process` failure from unmodified
  `lib/std/process.nrqba:992` `warning[NRQ4001]`. Exact results are in
  `reports/nve-1.289-beta.md`.
- **Limits and non-claims:** Windows x64 `RelWithDebInfo` only is qualified;
  Linux/macOS sources are uncompiled and unqualified except as noted. S12 is
  not a complete sandbox, filesystem jail, network policy or protection
  against administrators, a compromised host/runtime or same-user process
  memory. No new benchmark was added; S11 classifications remain accurate.
  See `docs/nve/SECURITY_ASSURANCE_ARCHITECTURE.md` and
  `reports/nve-1.289-beta.md`.
