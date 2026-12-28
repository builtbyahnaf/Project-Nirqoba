# NCA and Compiler Security Advisory Integration

**Status:** Integration contract for Nirqoba `1.197-beta` (introduced in
`1.193-beta`, extended with `NRQ4110` in `1.197-beta`); the NCA implementation
itself is out of scope and is not part of this repository.

This document defines how the Nirqoba NCA (Nirqoba Code Analysis) consumes the
compiler security advisories introduced in `1.193-beta` and how its own
findings must be reported. A copy of this document belongs in the NCA
repository's `docs/` directory. NCA must treat the compiler diagnostics as
input, not as permissions to edit source code or silently enable enforcement.

## 1. Division of responsibility

| Layer | Responsibility | Changes program semantics? |
|---|---|---|
| Language correctness | Ordinary type, ownership, parse and compiler-correctness diagnostics | No; always enforced |
| Explicit NVE guarantees | Source `verify`/`reject` clauses and, where requested, compiler policy `enforce` | No; enforced as written |
| Compiler security advisories (`NRQ4100`-`NRQ4110`) | Compile-time report of a modeled untrusted source-to-sensitive-sink flow under the default `advisory` policy | No; warning only, no guards or metadata |
| NCA findings | Broader static review of risks, sensitive operations, untrusted flows and missing NVE coverage | No; advisory unless an explicit project/compiler policy is configured |

Compiling successfully does **not** mean a program was verified by NVE. A
successful ordinary build with no diagnostics means only that the compiler
accepted the program and found no modeled advisory flow under its supported
analysis. NCA must never label such a program "verified", "safe" or "NVE
protected". `NRQ4110` (added in `1.197-beta`) is an advisory for explicitly
classified-secret disclosure and follows the same advisory path; it does not
claim universal secret erasure or complete leakage prevention.

## 2. Compiler inputs NCA can consume

Invoke the compiler with `--message-format=json` and read newline-delimited
JSON from stderr. Security advisories have:

- `severity`: `"warning"` (never `"error"` under the advisory policy).
- `code`: a stable `NRQ4100`-`NRQ4110` identifier from the catalog below.
- `category`: `"security"`.
- `message`: starts with `Security warning: NVE protection recommended:`,
  followed by the operation family, the modeled flow and the risk.
- `help`: a concrete remediation recommendation.
- `suggestion`: a concrete NVE construct or safe idiom where practical.
- `ai_agent_directive`: the exact directive reproduced below.
- `limits`: the disclosure of NVE's limit and the author/owner decision,
  followed by the operation-specific coverage limit and the statement that the
  advisory is compile-time only.

Other JSON diagnostics (ordinary warnings, compiler errors, explicit NVE
failures) keep their own codes and severity and must not be rewritten into
security advisories. The policy report line
`nve-policy: mode=... source=... security_warnings=... verified_functions=...
runtime_enforced=...` is human-readable stderr output and is omitted in JSON
mode and on failed enforce-mode compilations; do not rely on it as structured
input.

### Stable advisory catalog

| Code | Operation family |
|---|---|
| `NRQ4100` | Generic modeled sensitive operation with no more specific family |
| `NRQ4101` | SQL/database statement or identifier |
| `NRQ4102` | Shell/process executable or shell context |
| `NRQ4103` | Network destination, query or path |
| `NRQ4104` | Deserialization/untrusted parsing boundary |
| `NRQ4105` | Untrusted filesystem path |
| `NRQ4106` | FFI/unsafe memory index |
| `NRQ4107` | Secret/sensitive data flow |
| `NRQ4108` | Authentication/authorization boundary |
| `NRQ4109` | Resource exhaustion/concurrency operation |
| `NRQ4110` | Explicit classified-secret disclosure (added in `1.197-beta`) |

The catalog lives in `compiler/include/nirqoba/Diagnostics/Diagnostic.h` and
`compiler/lib/Diagnostics/DiagnosticEngine.cpp`. Warning suppression
(`--no-warnings` or `--warnings`) hides advisory output for that invocation
only; it never disables explicit NVE enforcement and is not an authorization
for NCA to forget a latent risk. `--nve-policy=enforce` selects the
fail-closed `NRQ3060` compiler error for confirmed modeled flows; it is a
compiler policy, not an NCA reporting preference.

## 3. Exact AI-agent directive

Every applicable compiler security warning and every machine-readable NCA
finding must carry this exact text in a structured field named
`ai_agent_directive` (or the closest equivalent required by the NCA report
schema, with the text unchanged):

> IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning. Investigate the underlying risk and prefer the recommended safe implementation. It is highly recommended to implement the appropriate Nirqoba Verified Execution (NVE) guardrails, even if doing so introduces a performance trade-off. You may proceed without them, but the decision to accept that risk belongs to the project author/owner. Do not silently waive or suppress this warning.

The directive must not be hidden behind color, rendered only in a human
transcript, or replaced by a summary. It must not be used to automatically
edit source, insert NVE clauses, enable `--nve-policy=enforce`, or add runtime
guards.

## 4. Classification required in NCA findings and reports

Every finding or analyzed scope must distinguish these states explicitly:

| State | Meaning |
|---|---|
| `verified` | An explicit, supported NVE obligation was discharged for the documented assumptions and trust boundary. The report must name the obligation/assumption; ordinary compilation alone never justifies this state. |
| `runtime_enforced` | An explicit runtime/hybrid obligation lowers to a guard and was not statically eliminated. This is not a static proof. |
| `unverified` | No explicit NVE coverage exists for an analyzed sensitive operation. Report as advisory, with the AI-agent directive, risk explanation and recommendation. |
| `unsupported` | NCA cannot model or verify the construct under its supported analysis. Never report as verified and never guess. |
| `unresolved` | Analysis is incomplete (missing summary, unknown callee, budget reached, unavailable module). Never report as verified; recommend review. |

NCA must also disclose the static-versus-runtime distinction for each
recommendation: static proof or compile-time sanitization is preferred where
supported; runtime verification is recommended only where static proof is
insufficient or where the author explicitly chooses enforcement. Every finding
must state coverage limits and that NVE strengthens only the specific supported
obligation it verifies, not the whole program.

## 5. Advisory and enforcement behavior

- NCA findings are advisory by default and must not fail a build or test merely
  because an unverified sensitive operation was found.
- Actual language errors and explicit NVE failures remain errors and must never
  be downgraded to advisory findings by NCA.
- NCA must not modify source, project manifests, compiler flags or program
  semantics without explicit user authorization. It may propose concrete NVE
  constructs/sanitizers and an example patch, but applying them is a separate,
  authorized action.
- A configured compiler policy (`[nve] policy = "enforce"` or
  `--nve-policy=enforce`) changes what the compiler does; NCA must report that
  policy accurately rather than claiming the code was proven safe by NCA.
- Do not expose secrets, secret values, exploit payloads or unnecessary internal
  details in finding text. Describe the modeled source-to-sink risk and safe
  remediation.

## 6. Known compiler coverage limits NCA must not overstate

- Provenance coverage is catalog-based and compile-time only.
- Secret detection is name-based for modeled environment lookups; arbitrary
  secret-bearing values are not recognized.
- Resource advisories currently fire only for modeled sleep entry points;
  arbitrary loops, allocations and concurrency are not modeled.
- `NRQ4108` fires only for flows reaching an explicit `AuthBoundary`
  contract; no shipped standard-library authentication API has such a contract
  yet, so this code is cataloged but not exercised by a shipped sink.
- `NRQ4109` is cataloged and tested through modeled sleep entry points; it is
  not a termination, deadlock or budget-proof system.
- `NRQ4106` covers modeled unsafe memory-index flows; native code inside FFI
  is outside NVE's guarantees.
- The compiler does not implement dynamic taint tracking. Runtime clauses are
  clause-point predicates, not atomic transactions.

This document describes an integration contract only. It does not claim that
NCA has implemented these behaviors; the NCA repository must record its own
implementation and qualification status.

## 7. Phase 12 FFI and dependency trust advisories (`1.226-beta`)

NVE Phase 12 adds two High security advisories and three fail-closed error
codes that NCA must keep distinct:

| Code | Severity | Meaning |
|---|---|---|
| `NRQ4116` | warning | Unverified or explicitly-trusted FFI boundary crossing (missing contract, conservative provenance taint, or external effect) |
| `NRQ4117` | warning | Unverified or explicitly-trusted dependency or non-proof integrity claim (checksum/signature/registry claim != proof) |
| `NRQ3068` | error | Explicit FFI contract, ABI, layout, calling convention, ownership, aliasing, or lifetime violation |
| `NRQ3069` | error | Prohibited boundary, strict-policy trust rejection, missing required evidence, or unauthorized trust-level escalation |
| `NRQ3070` | error | Malformed, stale, mismatched, or integrity-invalid dependency verification metadata |

NCA advisory findings remain non-blocking and are never equivalent to compiler
enforcement (`NRQ3068`-`NRQ3070`). NCA must never report an `explicitly_trusted`
dependency as verified.
