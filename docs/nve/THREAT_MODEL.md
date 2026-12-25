# NVE Threat Model (`1.159-beta`)

This document states what NVE `1.159-beta` protects, what it explicitly does
not protect, and the assumptions behind the static verification pipeline.

## Scope

NVE `1.159-beta` is a **strict static verification** milestone. It proves
`require` and `assert` conditions written in `verify { ... }` blocks at compile
time over a conservative integer/boolean/nullability/length domain, and rejects
compilation whenever a clause is not proven. It has no runtime enforcement,
rejection, provenance or taint components.

## Assets

1. **Soundness of acceptance.** A program that compiles must have every
   `verify` obligation statically proven. No obligation may be dropped,
   weakened, duplicated or rewritten between source analysis and machine code.
2. **Diagnostic integrity.** Failures must report the stable code, original
   location/expression, proof status, failure category, inferred values,
   explanation and actionable guidance without collapsing distinct failure kinds.
3. **Source/runtime equivalence of verification metadata.** The obligation set
   recorded from Sema must be preserved through TIR, MLIR and LLVM IR.
4. **No unintended runtime behaviour.** Verification conditions must never be
   evaluated at runtime or evaluated twice.
5. **Existing language guarantees.** HMMM + CDMM memory management,
   deterministic ownership, and existing compile/runtime diagnostics remain in
   force.

## Trust boundaries and adversaries

| Boundary | Untrusted input | Adversary capability |
|---|---|---|
| Source frontend | `.nrqba` text, including malformed `verify` blocks, huge nesting, weird identifiers, unsupported clauses/modes | Can write arbitrary source, try to smuggle later-phase syntax (`runtime`, `hybrid`, `assume`, `ensure`, `reject`), use `verify` as an identifier, place `verify` in async/comptime functions, or exploit parser recovery |
| Verification engine | Typed AST with expressions the engine does not model (pointers, arrays, aggregates, memory, FFI, impure calls, loops without exact bounds) | Can attempt to obtain a proof from an unsupported expression, a side-effecting call, an unverified function summary, a stale summary, or a branch/loop without sufficient facts |
| Middle-end / backend | TIR, MLIR and LLVM IR produced by the compiler | A compiler defect or pass that drops, reorders or mutates verification table entries/markers/metadata must not silently remove obligations |
| Platform/build | Windows x64 host toolchain, optimization levels (`-O0`, `-O2`), debug/release modes | Configuration-dependent behaviour must not change verification results |

Out of scope as adversaries: a malicious compiler binary, tampered toolchain,
malicious OS/hardware, or a programmer who edits generated IR by hand. The
integrity checks detect internal stage mismatches, not an attacker with full
control of the compiler executable.

## Threats and mitigations

| # | Threat | Mitigation | Evidence |
|---|---|---|---|
| T1 | Unknown or unsupported condition is treated as true | Four proof states only (`Proven`, `Contradicted`, `Unproven`, `Unsupported`); any non-`Proven` obligation produces an error and fails compilation; unsupported never becomes an assumption | `NveStaticVerifier.*`, `negative/nve_verify_unproven_*`, `negative/nve_verify_unsupported_*` |
| T2 | Later-phase syntax silently accepted or approximated | Parser/sema reject `verify runtime`, `verify hybrid`, `ensure`, `reject`, `assume`, `invariant` with `NRQ2022`; block-balance skipping prevents cascading errors | `negative/nve_verify_mode_*`, `negative/nve_verify_clause_*` |
| T3 | Non-boolean, comptime or async contexts bypass verification | `check_verify` rejects non-`bool` conditions and both contexts with `NRQ3049`; async rejection runs on the pre-coroutine AST (including nested blocks) so locals cannot be rewritten before verification | `negative/nve_verify_non_bool_condition`, `nve_verify_async_*`, `nve_verify_comptime_function` |
| T4 | Side effects duplicated or verification conditions executed | The verifier is a pure static analysis over the AST and never calls user functions at runtime or proof time; TIR emits no runtime code for `VerifyObligation`; emitted programs print only their own output | `NveStaticVerifier.ImpureFunctionIsNotSummarized`, `positive/nve_verify_runtime_nonevaluation`, runtime fixtures at `-O0`/`-O2`/debug |
| T5 | Unsupported/unknown value silently widens into a proof through mutation, merges or branches | `VarState` carries unsupported category/reason through assignments, eval and branch joins; conflicting categories erase to generic unsupported; unknown arithmetic yields `Top` with overflow/divzero reasons | `nve_verify_adversarial_assert_after_unsupported`, `nve_verify_unsupported_merge_propagation`, unproven overflow/divzero fixtures |
| T6 | Arithmetic overflow/underflow/division-by-zero hidden by algebra or wrapping | Interval arithmetic checks every representable input; any possible wrap or zero divisor makes the relation unproven with category `overflow` or `division_by_zero`; narrow casts that may truncate are unproven | `NveIntegerDomain.*`, `nve_verify_adversarial_overflow_rewrite`, `nve_verify_unproven_overflow_*`, `nve_verify_unproven_negation_min`, `nve_verify_unproven_narrow_cast` |
| T7 | Function summary lies or is stale after a definition change | Summaries cover only pure scalar user functions with bodies, reject externs/comptime/pointers/aggregates/impure operations, and are validated by definition/dependency fingerprints with dependent invalidation | `nve_verify_unsupported_impure_summary`, `nve_verify_unsupported_extern_call`, `nve_verify_unsupported_summary_*`, unit summary tests |
| T8 | Obligations removed, reordered or altered in TIR/MLIR/LLVM | TIR verifier checks table/marker pairing (`NRQ3053`); canonical manifest with FNV-1a digest and percent-encoded fields is re-derived and compared at TIR, MLIR translation, MLIR optimization, MLIR lowering, LLVM translation and LLVM optimization/LTO | `NveTirIntegrity.*`, `NveVerificationIR.*` |
| T9 | Build mode or optimization level changes acceptance | Verification completes before lowering; the same static result is used for `check`, `build`, `run`, debug/release and `-O0`/`-O2`; manifest persists in optimized IR | `positive/nve_verify_runtime_*`, `positive/nve_verify_optimized_ir_o2`, `positive/nve_verify_debug_ir`, `negative/nve_verify_optimization_*`, `negative/nve_verify_debug_build_contradicted` |
| T10 | Diagnostics hide why a proof failed or mislead a fix | Each failure carries a stable code (`NRQ3050`/`NRQ3051`/`NRQ3052`), location, original expression, proof status, failure category, rule, inferred values, explanation and suggestion; contradicted vs unproven vs unsupported use distinct codes | `NveStaticVerifier.*`, diagnostic assertions throughout negative fixtures |
| T11 | Programs without `verify` blocks break or gain spurious failures | Empty manifest is always emitted and checked; programs without obligations compile and run normally with no runtime NVE behaviour | `positive/nve_verify_no_obligations` |
| T12 | Malformed manifests accepted or compared loosely | `decode_manifest` checks header version, digest, field count and percent-decoding; `compare_manifests` reports missing/extra/changed; tampered manifests are rejected | `NveVerificationIR.ManifestDetectsTamperingAndMalformedInput`, `CompareManifestsReportsMissingExtraChanged` |

## Explicit non-goals and limits

- **No runtime enforcement.** NVE `1.159-beta` never inserts checks. A condition
  that cannot be proven statically is a compile-time error, not a runtime check.
- **No provenance or taint tracking**, security policies, reject clauses,
  contracts, `assume`/`ensure`/`invariant`, or external proof certificates.
- **No memory-safety proof.** Pointer dereferences, indexing, object ownership,
  borrowing, allocation lifetimes and aggregate contents are rejected as
  unsupported in obligations rather than modelled.
- **No cross-function invariant or loop-invariant inference.** Summaries cover
  pure scalar calls with exact ranges; dynamic loops generally leave values
  unknown. Constant-bounded loops with exact iterations can be analysed.
- **Nullability and string/array length support is deliberately narrow.**
  `@Nullable` nullness is not yet refined by guards, fixed-array `.length` is a
  type error (`NRQ3015`), and variable `.length` is unproven; string literal
  `.length` is proven.
- **FFI and external functions are unverified.** Any call with no body is
  `unsupported/unverified_call` unless it is a recognised builtin with an exact
  model.
- **Windows x64 only.** Linux is not validated for this milestone; macOS is out
  of scope. `TODO_FOR_LINUX.md` records the deferred work.
- **Residual risk:** a defect in the verifier's modeling of an expression or in
  the integrity checks is a correctness bug, not a designed bypass; unit,
  integration, adversarial and integrity tests are the current evidence.
