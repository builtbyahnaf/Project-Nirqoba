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

