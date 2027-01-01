# NVE Security Assurance Architecture (`1.287-beta`, Phase S11)

This document describes how Nirqoba reports and validates the assurance that
already exists across the compiler's NVE verification records, the TIR and MLIR
pipeline, and the S2-S10 runtime and platform boundaries. It adds vocabulary and
explicit checks over those records; it does not add a second verifier, a new
security framework, a runtime monitor or a general fuzzing platform.

## Scope and non-claims

- A `CompileTimeProven` obligation is proven by the existing static NVE
  analysis for the supported subset at a specific program point. It is not a
  proof of the whole program, of unmodeled code, or of properties outside the
  obligation.
- Passing tests, retained manifests, audit records and compile-time checks are
  evidence, not universal proof. Passing a test suite does not prove universal
  correctness, and an audit event records that something happened; it is not an
  authorization or prevention mechanism.
- Warnings are advisory and never enforcement. An `AdvisoryUnproven` or
  `UnsupportedUnqualified` result is not a guarantee of safety or of unsafety.
- Passing `--ignore-warnings` changes presentation only. It never suppresses
  errors such as a rejected verification, a runtime guard failure, `NRQ3053`
  integrity failures or `NRQ3078` invariant violations.
- No threat model, attack matrix, vulnerability inventory or equivalent
  security workpaper is part of this repository. Ordinary documentation states
  semantics, APIs, guarantees, limits and usage only.

## Guarantee classification vocabulary

The classification API lives in
`compiler/include/nirqoba/NVE/Assurance.h` and
`compiler/lib/NVE/Assurance.cpp`. `classify_obligation` is a deterministic
view over an obligation's proof state, trust classification and reachability:

| Class | Meaning | Enforcement locus |
|---|---|---|
| `compile_time_proven` | The static engine proved the clause cannot be violated at this program point. | Compile-time |
| `compile_time_rejected` | The static engine contradicted the clause; compilation fails with the existing NVE diagnostic. | Compile-time |
| `runtime_enforced` | No static proof; a mandatory runtime guard is emitted and checked. | Runtime |
| `assumed_precondition` | Trusted only as an assumed contract precondition; callers must discharge it. Never a static proof. | Assumption |
| `external_boundary` | The obligation originates at an external/unverified trust boundary. | External trust |
| `advisory_unproven` | Static analysis could not prove it and no guard was requested. Not an enforcement claim. | Advisory |
| `unsupported_unqualified` | Outside the supported static analysis subset. | None |
| `vacuously_proven` | Proven only because the clause is unreachable. | Vacuous |

Classification precedence is fixed and documented in the header:
unreachable -> external trust -> compile-time contradiction -> assumed trust ->
runtime enforcement -> proven -> unsupported -> unproven. In particular a
contradicted clause is rejected even when it is also assumed, external trust
is reported before contradiction, and an unreachable clause is vacuously proven
even when its state or trust would otherwise classify it differently.

## Assurance inventory

`build_assurance_inventory` counts each class over the same
`FunctionVerification` records the compiler already computes, and
`format_assurance_inventory` produces one deterministic line. With
`--verbose`, the compiler prints it immediately after the existing `nve:`
summary:

```
nve: obligations=1 proven=1 contradicted=0 unproven=0 unsupported=0 runtime_enforced=0 verified_functions=1
assurance: proven=1 rejected=0 runtime_enforced=0 assumed=0 external=0 advisory=0 unsupported=0 vacuous=0
```

The line is reporting only. It runs no additional analysis pass, adds no runtime
instrumentation or overhead, and does not alter code generation, the manifest or
`--ignore-warnings` behavior. With `verify runtime { assert ...; }`, the
runtime clause is counted under `runtime_enforced` in both the existing `nve:`
summary and the assurance inventory.

## Verification record invariants and `NRQ3078`

`VerificationIR.h` exposes `validate_verification_record` and
`validate_verification_records` over the durable `FunctionVerification`
record. The rules are:

- a record with obligations must carry a non-empty function symbol;
- obligation ids are one-based and unique within the record;
- every obligation's function symbol is non-empty and equals the record symbol;
- every obligation has a non-empty source expression, contract identity and
  contract scope;
- a `Proven` obligation carries no failure category, and every non-`Proven`
  obligation names one.

`encode_manifest` and `decode_manifest` remain lossless round-trip codecs;
they preserve unusual records rather than rejecting them, and explicit
validation is what reports an invalid record. In the static verifier, records
produced by the engine are validated before lowering; a violation is reported
as error `NRQ3078` naming the function, invariant field and reason, and
compilation fails closed. The TIR verifier validates each record after its
existing table/marker pairing checks: `NRQ3053` remains the table/marker
staging-integrity diagnostic, while `NRQ3078` is the structural and
classification invariant diagnostic. `NRQ3078` is an error rendered with the
same help/suggestion path as other NVE diagnostics and is never treated as a
warning.

## Cross-phase per-function MLIR metadata checks

`TirToMlir` attaches `nirqoba.nve_obligations` to each function that has NVE
obligations and `nirqoba.nve_manifest` to the module. `collect_mlir_nve_obligations`
reads those attributes, decodes each manifest, and rejects malformed or
digest-failing attributes, empty attributes, attributes mixing obligations from
different functions, and duplicate attributes for one function.
`compare_mlir_nve_obligations` compares them against the static engine's
expected per-function records and reports missing, changed or unexpected
functions.

`CompilationPipeline` invokes that comparison in addition to the existing
module-manifest check after MLIR translation, after the MLIR optimization
pipeline (`--emit=mlir`), and after the MLIR lowering pipeline. A mismatch
fails compilation with `NRQ3053` naming the stage and difference. This
complements module-level manifest equality with per-function record equality;
it does not introduce a second analysis or translate anything beyond the
existing lowering.

## Integration with S2-S10 boundaries

S11 classifies and checks the existing verification records and does not
replace or duplicate the S2-S10 runtime layers:

| Phase | Boundary | S11 relation |
|---|---|---|
| S2 | Capability mediation | Explicit verification obligations involving runtime capabilities remain runtime-enforced; capability checks are not proof obligations. |
| S3 | Secret ownership and secure memory | Secret/lifecycle obligations keep their existing states and diagnostics; no new secret runtime metadata is added. |
| S4 | Cryptographic key boundaries | Key operations remain external/runtime boundaries as classified by existing provenance and trust records. |
| S5 | Trusted audit | Audit events are evidence, never proof or authorization; `NRQ3078` remains a compiler diagnostic. |
| S7 | Execution isolation | Isolation policies and runtime limits are enforced by the runtime and are not restated as compile-time proofs. |
| S8 | Secure IPC | Session authentication and replay protection remain runtime/cryptographic guarantees, not NVE obligations. |
| S9 | Resilience and recovery | Failure, cancellation and recovery invariants remain runtime-enforced; S11 adds no recovery behavior. |
| S10 | Platform security | OS-enforced platform policy remains OS/runtime-enforced; S11 does not claim it as compile-time proof. |

## Diagnostics and `--ignore-warnings` boundaries

- `NRQ3078` is an error, emitted for structural/classification record
  violations in the static engine and TIR verifier.
- `--ignore-warnings` remains presentation-only for Warning-severity human
  output. It does not hide errors, rejected verification, runtime guard
  diagnostics or `NRQ3078`, and does not change the verbose assurance line or
  `nve-policy:` reporting.
- The existing advisory fixture with `--verbose --ignore-warnings` still
  reports `security_warnings=1` in `nve-policy:` while hiding the warning
  text, and emits no assurance counts for programs without NVE obligations.

## Verification evidence

The S11 evidence set is recorded in `docs/nve/VERIFICATION_MATRIX.md` and
`reports/nve-1.287-beta.md`. Principal artefacts:

- `tests/unit/nve_assurance_test.cpp`: guarantee class names, classification
  coverage and precedence, inventory counts/format, zero inventory, record
  invariant acceptance and rejection, lossless manifest round-trip,
  `StaticVerifier` runtime-enforced summary, `NRQ3078` renderer behavior and
  TIR verifier emission.
- `tests/unit/nve_mlir_metadata_test.cpp`: per-function attribute collection
  and comparison, missing/extra/changed functions, malformed/empty attributes
  and mixed/duplicate attributes.
- Integration fixtures under `tests/integration/positive/nve_assurance_*`:
  verbose assurance inventory for static and runtime clauses, verbose
  `--ignore-warnings` boundary, optimized `-O2` metadata preservation and
  `--emit=mlir` per-function obligation attributes on lowered `llvm.func`.

## Platform qualification and limits

- Qualified: Windows x86_64 `RelWithDebInfo`.
- Linux and macOS: not compiled or executed for S11 on the Windows host; Linux
  source qualification remains deferred and macOS is out of scope. Debug is
  not separately qualified.
- S11 adds no runtime instrumentation, no monitoring subsystem, no benchmark and
  no runtime cost to ordinary programs; the assurance inventory runs only in
  `--verbose` reporting and the per-function comparison runs only during
  compilation at the existing MLIR stage boundaries.
- Classification is only as precise as the underlying NVE obligation record:
  assumptions, external trust and unsupported subsets are reported as such and
  are not promoted to proofs.
- Malformed MLIR attributes are rejected in the comparison helper, but there is
  no claim that arbitrary host memory corruption or tampered build artefacts
  outside the checked pipeline boundaries are detected.

## Phase S12 boundary closure (`1.289-beta`)

S12 hardens enforcement, lifecycle and hostile-input behavior behind the
existing S2-S11 boundaries. It adds no guarantee class and does not change the
S11 classification vocabulary, precedence or results; existing runtime,
platform and audit guarantees remain at their own enforcement loci.

- **Defaults and failure paths:** required audit configuration with missing
  required fields fails closed instead of becoming advisory; verification
  failure clears stale anchor status; allocation and ABI failures in audit,
  capability and crypto paths are contained; key rotation inserts the
  replacement before revoking the old key; overflowing leases are rejected.
- **Concurrency and lifecycle:** platform file and token handles are
  serialized against close/free; concurrent resilience supervisor poll/wait
  schedules one restart and cannot leak a replacement handle; environment
  reads retry bounded when a value changes between measurement and copy.
- **Boundary validation:** filesystem isolation requires absolute roots,
  rejects namespaces and bounds launch-root lists; IPC rejects zero nonces and
  session identifiers and hardens trust material, HMAC key lifetime and
  connection close; Linux transport endpoint validation is source-only and
  unqualified. S8 integrity/authenticity is not promoted to confidentiality.
- **Compiler, NVE and supply chain:** manifests, TV artifacts and FFI/
  dependency metadata are validated for canonical form, duplicate fields and
  definitions, embedded footers, truncating alignment, conservative bounds and
  bounded reads; every AST form is walked. Driver evidence, scaffold and
  staging outputs use exclusive no-follow creation and atomic replacement;
  Windows children inherit only standard handles with fail-closed attribute
  setup. Supply-chain reads are handle-based and reject device aliases and
  reparse roots.
- **Audit boundary:** local audit files remain tamper-evident, not anchored
  integrity or tamper-proof storage; audit records remain evidence, not
  authorization or prevention. Repairing a gap or clearing a stale status does
  not make audit enforcement.
- **Non-promotion:** compile-time checks, static guarantees, assumptions,
  external trust, runtime enforcement and unsupported subsets keep the S11
  classifications. Hardening tests are evidence of tested behavior, not a
  universal proof, complete sandbox or replacement for S2-S11 guarantees.
- **Evidence and qualification:** Windows x64 `RelWithDebInfo` qualified;
  full unit suite 1768/1768, auxiliary CTest 6/6, integration `nve_assurance_`
  5/5 and existing `nve_` regression 508/509 (one pre-existing unrelated
  `positive/nve_capability_runtime_process` `NRQ4001` failure from unmodified
  `lib/std/process.nrqba:992`). S12 adds no monitoring subsystem, runtime
  instrumentation, new benchmark or language semantics change. See
  `reports/nve-1.289-beta.md` and `docs/nve/VERIFICATION_MATRIX.md`.

## References

- `docs/nve/ARCHITECTURE.md` - compiler/NVE architecture and pipeline.
- `docs/nve/SEMANTICS.md` - language and verification semantics.
- `docs/nve/VERIFICATION_MATRIX.md` - verification evidence matrix.
- `docs/nve/COMPILER_CORRECTNESS_DESIGN.md` - translation validation.
- `docs/nve/WARNING_SUPPRESSION.md` - `--ignore-warnings` boundaries.
- `docs/nve/IMPLEMENTATION_STATUS.md` - milestone status.
